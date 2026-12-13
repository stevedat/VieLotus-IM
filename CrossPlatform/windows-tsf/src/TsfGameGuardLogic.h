/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace vielotus_tsf_guard {

// Standard Windows TSF HRESULT values represented portably (no <windows.h> dependency)
// so unit tests can execute natively on macOS/Linux as well as Windows.
inline constexpr int32_t kTfSAsync       = 0x00040300;
inline constexpr int32_t kTsESynchronous = static_cast<int32_t>(0x80040208u);
inline constexpr int32_t kTfESynchronous = static_cast<int32_t>(0x80040508u);
inline constexpr int32_t kTfELocked      = static_cast<int32_t>(0x80040500u);
inline constexpr uint32_t kVkSpace = 0x20u;
inline constexpr uint32_t kVkKeyS = 0x53u;

enum class HotkeyKind {
    None = 0,
    ToggleVietnamese = 1,
    OpenSettings = 2
};

enum class ShiftEditPlan {
    ApplyFullRange = 0,
    FallbackWin32Edit = 1,
    RefuseNoMutation = 2
};

enum class TsfEditOutcome {
    Succeeded = 0,
    QueuedAsync = 1,
    DeleteRefused = 2,
    Failed = 3
};

inline HotkeyKind ClassifyHotkey(
    uint32_t vk,
    bool hasCtrl,
    bool hasShift,
    bool hasAlt,
    bool hasWin,
    bool isVietnameseMode,
    bool contextReadOnly
) {
    // VI/EN toggle: Ctrl+Space (or Ctrl+Shift+Space).
    // Bare Shift+Space is NEVER intercepted so sprint+jump in games and fast Shift+Space typing pass cleanly.
    // Remains active even when Vietnamese mode is OFF or context is read-only so users can toggle back ON anytime.
    if (vk == kVkSpace && hasCtrl && !hasAlt && !hasWin) {
        return HotkeyKind::ToggleVietnamese;
    }

    // Ctrl+Shift+S is intentionally NEVER intercepted because it collides with global "Save As"
    // in VS Code, Windows 11 Notepad, Office, and creative apps. Settings opens cleanly via
    // the Taskbar [SV] menu or Start Menu.
    (void)hasShift;
    (void)isVietnameseMode;
    (void)contextReadOnly;

    return HotkeyKind::None;
}

inline bool ShouldBypassContextForTyping(
    bool hasContext,
    bool getStatusSucceeded,
    uint32_t dynamicFlags,
    uint32_t readOnlyFlagBit
) {
    if (!hasContext) {
        return true;
    }
    if (getStatusSucceeded && (dynamicFlags & readOnlyFlagBit) != 0u) {
        return true;
    }
    return false;
}

inline ShiftEditPlan PlanRangeShiftEdit(
    int32_t requestedBackspaces,
    int32_t actualShifted,
    bool selectionWasEmpty,
    bool isWin32EditControl,
    bool win32SelectionEmpty,
    uint32_t win32CaretStart
) {
    if (requestedBackspaces <= 0 || !selectionWasEmpty) {
        return ShiftEditPlan::ApplyFullRange;
    }
    if (actualShifted == requestedBackspaces) {
        return ShiftEditPlan::ApplyFullRange;
    }
    // Missing some or all backspaces (actualShifted == 0 OR 0 < actualShifted < requestedBackspaces).
    // Allow Win32 Edit/RichEdit EM_SETSEL fallback only when the control confirms it holds
    // at least requestedBackspaces UTF-16 code units before the caret.
    if (actualShifted >= 0 && actualShifted < requestedBackspaces &&
        isWin32EditControl && win32SelectionEmpty &&
        win32CaretStart >= static_cast<uint32_t>(requestedBackspaces)) {
        return ShiftEditPlan::FallbackWin32Edit;
    }
    return ShiftEditPlan::RefuseNoMutation;
}

inline bool CanClassicWin32EditDelete(
    int32_t requestedBackspaces,
    uint32_t dwStart,
    uint32_t dwEnd
) {
    if (requestedBackspaces <= 0) {
        return true;
    }
    if (dwStart < dwEnd) {
        return true;
    }
    return dwStart >= static_cast<uint32_t>(requestedBackspaces);
}

// Re-validates the Win32 Edit/RichEdit caret immediately before a single atomic
// EM_SETSEL(dwStart - requestedBackspaces, dwEnd) + EM_REPLACESEL fallback,
// guaranteeing zero prior partial deletion if the caret no longer covers requestedBackspaces.
inline bool CanWin32AtomicFallbackReplace(
    int32_t requestedBackspaces,
    uint32_t dwStart,
    uint32_t dwEnd
) {
    return requestedBackspaces > 0 &&
           dwStart == dwEnd &&
           dwStart >= static_cast<uint32_t>(requestedBackspaces);
}

inline TsfEditOutcome ClassifyRequestEditSessionResult(
    bool allocated,
    int32_t hrReq,
    int32_t hrSession,
    bool wasExecuted,
    bool deleteRefused,
    int32_t hrSetText
) {
    if (!allocated || hrReq < 0) {
        return TsfEditOutcome::Failed;
    }
    if (!wasExecuted) {
        // Per Microsoft TSF ITfContext::RequestEditSession with TF_ES_ASYNCDONTCARE:
        // when the document is locked, RequestEditSession returns S_OK and *phrSession == TF_S_ASYNC,
        // meaning DoEditSession has been queued to execute asynchronously once the lock frees.
        if (hrSession == kTfSAsync) {
            return TsfEditOutcome::QueuedAsync;
        }
        return TsfEditOutcome::Failed;
    }
    if (deleteRefused) {
        return TsfEditOutcome::DeleteRefused;
    }
    if (hrSession < 0 || hrSetText < 0) {
        return TsfEditOutcome::Failed;
    }
    return TsfEditOutcome::Succeeded;
}

inline bool ShouldEatKeyAfterEdit(TsfEditOutcome outcome) {
    return outcome == TsfEditOutcome::Succeeded ||
           outcome == TsfEditOutcome::QueuedAsync;
}

// Sync-first ITfComposition::EndComposition retry & ref-release policy.
// EndActiveComposition tries TF_ES_SYNC | TF_ES_READWRITE first so compositionend
// finishes synchronously before non-eaten keys (e.g. Enter/Tab/Arrows in Chromium web
// editors) are dispatched by the host; if the document lock rejects TF_ES_SYNC
// (TS_E_SYNCHRONOUS / TF_E_SYNCHRONOUS / TF_E_LOCKED) without running DoEditSession,
// fall back once to TF_ES_ASYNCDONTCARE | TF_ES_READWRITE.
inline bool ShouldFallbackEndCompositionAsync(
    int32_t hrReq,
    int32_t hrSession,
    bool wasExecuted
) {
    if (wasExecuted) {
        return false;
    }
    if (hrReq >= 0 && hrSession == kTfSAsync) {
        return false;
    }
    return true;
}

inline bool ShouldReleaseCompositionAfterEndAttempt(
    int32_t hrReq,
    int32_t hrSession,
    bool wasExecuted
) {
    if (wasExecuted) {
        return hrReq < 0 || hrSession < 0;
    }
    if (hrReq >= 0 && hrSession == kTfSAsync) {
        return false;
    }
    return true;
}

inline const char *EditOutcomeName(TsfEditOutcome outcome) {
    switch (outcome) {
    case TsfEditOutcome::Succeeded:     return "OK";
    case TsfEditOutcome::QueuedAsync:   return "ASYNC";
    case TsfEditOutcome::DeleteRefused: return "REFUSED";
    case TsfEditOutcome::Failed:        return "FAILED";
    }
    return "UNKNOWN";
}

// Out-of-process Settings launch policy from VieLotusTIP.dll (handles UIPI & AppContainer safely)
enum class SettingsLaunchPlan {
    PostToExistingWindow = 0,
    WakeViaNamedPipe = 1,
    LaunchSettingsExe = 2,
    SkipUnavailable = 3
};

inline SettingsLaunchPlan PlanSettingsLaunch(
    bool hasExistingWindow,
    bool pipeWakeSucceeded,
    bool isAppContainer,
    bool hasSettingsExe
) {
    if (hasExistingWindow) {
        return SettingsLaunchPlan::PostToExistingWindow;
    }
    if (pipeWakeSucceeded) {
        return SettingsLaunchPlan::WakeViaNamedPipe;
    }
    if (!isAppContainer && hasSettingsExe) {
        return SettingsLaunchPlan::LaunchSettingsExe;
    }
    return SettingsLaunchPlan::SkipUnavailable;
}

inline bool ShouldClearManualOverrideOnSettingsRevision(
    uint32_t lastSeenSettingsRev,
    uint32_t currentSettingsRev
) {
    return currentSettingsRev != 0u && currentSettingsRev != lastSeenSettingsRev;
}

inline bool ShouldBumpSettingsRevisionOnSave(
    bool fromSettingsApp,
    bool vnModeChanged
) {
    return fromSettingsApp || vnModeChanged;
}

inline bool ShouldRetainManualProcessOverrideOnUiToggle(
    bool isRemoteProcess,
    bool hasExistingPerAppPref
) {
    return isRemoteProcess || hasExistingPerAppPref;
}

inline bool ResolveVietnameseModeAfterReload(
    bool hasManualProcessOverride,
    bool manualProcessVnMode,
    bool hasPerAppPref,
    bool perAppBypass,
    bool isRemoteProcess,
    bool autoBypassRemoteApps,
    bool globalVnEnabled
) {
    if (hasManualProcessOverride) {
        return manualProcessVnMode;
    }
    if (hasPerAppPref) {
        return perAppBypass ? false : globalVnEnabled;
    }
    if (isRemoteProcess && autoBypassRemoteApps) {
        return false;
    }
    return globalVnEnabled;
}

inline bool ShouldIncludeContactInFeedbackChannel(bool isPublicGitHubIssue) {
    return !isPublicGitHubIssue;
}

// Windows Taskbar Input Indicator (GUID_LBI_INPUTMODE) menu command IDs & state sync helpers
inline constexpr uint32_t kLangBarCmdVietnamese   = 4101u;
inline constexpr uint32_t kLangBarCmdEnglish      = 4102u;
inline constexpr uint32_t kLangBarCmdTelex        = 4103u;
inline constexpr uint32_t kLangBarCmdVni          = 4104u;
inline constexpr uint32_t kLangBarCmdOpenSettings = 4105u;

enum class LangBarMenuAction {
    None = 0,
    SetVietnamese = 1,
    SetEnglish = 2,
    SetTelex = 3,
    SetVni = 4,
    OpenSettings = 5
};

inline LangBarMenuAction ResolveLangBarMenuAction(uint32_t cmdId) {
    switch (cmdId) {
    case kLangBarCmdVietnamese:   return LangBarMenuAction::SetVietnamese;
    case kLangBarCmdEnglish:      return LangBarMenuAction::SetEnglish;
    case kLangBarCmdTelex:        return LangBarMenuAction::SetTelex;
    case kLangBarCmdVni:          return LangBarMenuAction::SetVni;
    case kLangBarCmdOpenSettings: return LangBarMenuAction::OpenSettings;
    default:                      return LangBarMenuAction::None;
    }
}

inline bool ShouldNotifyLangBarUpdate(
    bool prevVietnamese,
    bool prevVni,
    bool nextVietnamese,
    bool nextVni,
    bool forceRefresh
) {
    return forceRefresh || (prevVietnamese != nextVietnamese) || (prevVni != nextVni);
}

// Language Bar icon policy (GUID_LBI_INPUTMODE — sits beside Windows' profile SV lotus icon):
//  - Vietnamese ON  -> Indigo '[V]' rounded-square badge (avoids duplicating the adjacent SV profile logo)
//  - English OFF    -> neutral Slate '[E]' rounded-square badge for instant visual contrast
enum class LangBarIconKind {
    VietnameseIndigoBadge = 0,
    EnglishSlateBadge = 1
};

inline LangBarIconKind ResolveLangBarIconKind(bool isVietnamese) {
    return isVietnamese ? LangBarIconKind::VietnameseIndigoBadge : LangBarIconKind::EnglishSlateBadge;
}

// Windows MSIX (Microsoft Store) vs Classic Win32 installer shortcut & Installed Apps policy:
// MSIX packages already register their own Start Menu app tile and Settings > Installed apps entry
// via AppxManifest.xml; skipping duplicate Win32 Start Menu .lnk & Uninstall entries prevents
// duplicate Sen Viet icons in Start Menu, Windows Search, and Installed Apps.
inline bool ShouldRegisterClassicStartMenuAndUninstall(bool isMsixPackage) {
    return !isMsixPackage;
}

inline bool ShouldRequireWin32UninstallEntryForTipCheck(bool isMsixPackage) {
    return !isMsixPackage;
}

inline bool ShouldCopyBinariesToProgramFilesOnProvision(bool isMsixPackage) {
    return !isMsixPackage;
}

inline bool ShouldPreferLocalPackageTipDll(bool isMsixPackage) {
    return isMsixPackage;
}

inline bool ShouldRequireExactInprocPathMatch(bool isMsixPackage) {
    return isMsixPackage;
}

// ITfInputProcessorProfileMgr::ActivateProfile scope flags are mutually exclusive on Windows
// (TF_IPPMF_FORPROCESS = 0x10000000, TF_IPPMF_FORSESSION = 0x20000000); combining both in one
// call returns E_INVALIDARG and leaves the desktop profile unchanged.
inline constexpr uint32_t kTfIppmfForProcess                   = 0x10000000u;
inline constexpr uint32_t kTfIppmfForSession                   = 0x20000000u;
inline constexpr uint32_t kTfIppmfEnableProfile                = 0x00000002u;
inline constexpr uint32_t kTfIppmfDontCareCurrentInputLanguage = 0x00000004u;

inline constexpr uint32_t kActivateProfileProcessFlags =
    kTfIppmfForProcess | kTfIppmfEnableProfile | kTfIppmfDontCareCurrentInputLanguage;
inline constexpr uint32_t kActivateProfileSessionFlags =
    kTfIppmfForSession | kTfIppmfEnableProfile | kTfIppmfDontCareCurrentInputLanguage;

inline bool AreActivateProfileFlagsValid(uint32_t flags) {
    return !((flags & kTfIppmfForProcess) != 0u && (flags & kTfIppmfForSession) != 0u);
}

// Cross-process Telex <-> VNI profile synchronization policy using a monotonic InputMethodRevision
// counter instead of a single-consumer flag (which previously let the first focused process consume
// the override and allowed a second already-open process with a stale TSF profile to revert Registry).
enum class ProfileSyncAction {
    NoChange = 0,
    AdoptActiveProfileLocally = 1,
    PushRegistryToActiveProfile = 2
};

inline bool HasUnseenInputMethodRevision(
    bool hasInitializedImRevision,
    uint32_t lastSeenImRevision,
    uint32_t currentRegistryImRevision
) {
    return hasInitializedImRevision &&
           currentRegistryImRevision != 0u &&
           currentRegistryImRevision != lastSeenImRevision;
}

inline ProfileSyncAction PlanProfileSync(
    bool hasInitializedImRevision,
    uint32_t lastSeenImRevision,
    uint32_t currentRegistryImRevision,
    bool forcePushToProfile,
    bool selfTipActive,
    bool hasKnownActiveProfileVni,
    bool activeProfileIsVni,
    bool registryIsVni,
    bool inActivateEx,
    bool activeProfileIsNullOrMissing
) {
    if (forcePushToProfile ||
        HasUnseenInputMethodRevision(hasInitializedImRevision, lastSeenImRevision, currentRegistryImRevision)) {
        if (selfTipActive || inActivateEx) {
            return ProfileSyncAction::PushRegistryToActiveProfile;
        }
        return ProfileSyncAction::NoChange;
    }

    if (selfTipActive) {
        if (hasKnownActiveProfileVni) {
            return ProfileSyncAction::AdoptActiveProfileLocally;
        }
        return ProfileSyncAction::NoChange;
    }

    if (inActivateEx && activeProfileIsNullOrMissing) {
        return ProfileSyncAction::PushRegistryToActiveProfile;
    }

    (void)activeProfileIsVni;
    (void)registryIsVni;
    return ProfileSyncAction::NoChange;
}

inline bool ShouldPersistOnProfileActivated(
    bool inProfileSync,
    bool hasPersistedVni,
    bool persistedVni,
    bool activatedProfileIsVni
) {
    return !inProfileSync && (!hasPersistedVni || persistedVni != activatedProfileIsVni);
}

// Desktop Numpad digits (VK_NUMPAD0..VK_NUMPAD9 = 0x60..0x69) always emit literal digits in VNI mode
// instead of acting as VNI tone/vowel modifiers (top-row '0'..'9' remain standard VNI diacritic keys).
inline constexpr uint32_t kVkNumpad0 = 0x60u;
inline constexpr uint32_t kVkNumpad9 = 0x69u;

inline bool IsNumpadDigitVk(uint32_t vkCode) {
    return vkCode >= kVkNumpad0 && vkCode <= kVkNumpad9;
}

inline bool IsVniDigitModifierKey(bool isVniMode, uint32_t vkCode, uint32_t ch) {
    return isVniMode && !IsNumpadDigitVk(vkCode) && ch >= static_cast<uint32_t>('0') && ch <= static_cast<uint32_t>('9');
}

// ============================================================================
// Bidirectional Windows TSF <-> VieLotusSettings Control Panel Sync Policy
// ============================================================================

inline constexpr uint32_t kSettingsSyncHintReload   = 0u;
inline constexpr uint32_t kSettingsSyncHintTipTelex = 1u;
inline constexpr uint32_t kSettingsSyncHintTipVni   = 2u;
inline constexpr uint32_t kSettingsSyncHintTsfTelex = 3u;
inline constexpr uint32_t kSettingsSyncHintTsfVni   = 4u;

enum class SettingsPipeCommand {
    None = 0,
    ShowWindow = 1,
    SyncPrefsOnly = 2,
    SyncTelex = 3,
    SyncVni = 4
};

inline SettingsPipeCommand ParseSettingsPipeCommand(const char *buf, size_t len) {
    if (!buf || len < 4u) {
        return SettingsPipeCommand::None;
    }
    if (buf[0] == 'S' && buf[1] == 'H' && buf[2] == 'O' && buf[3] == 'W') {
        return SettingsPipeCommand::ShowWindow;
    }
    if (buf[0] == 'S' && buf[1] == 'Y' && buf[2] == 'N' && buf[3] == 'C') {
        return SettingsPipeCommand::SyncPrefsOnly;
    }
    if (buf[0] == 'V' && buf[1] == 'N' && buf[2] == 'I' && buf[3] == '0') {
        return SettingsPipeCommand::SyncTelex;
    }
    if (buf[0] == 'V' && buf[1] == 'N' && buf[2] == 'I' && buf[3] == '1') {
        return SettingsPipeCommand::SyncVni;
    }
    return SettingsPipeCommand::None;
}

enum class SettingsSyncTrigger {
    InitialCreate = 0,
    PeriodicOrWindowEvent = 1,
    TsfProfileNotifySink = 2,
    TipCrossProcessHint = 3
};

struct SettingsImSyncInput {
    SettingsSyncTrigger trigger{SettingsSyncTrigger::PeriodicOrWindowEvent};
    bool currentUiIsVni{false};
    bool registryIsVni{false};
    uint32_t lastSeenImRevision{0};
    uint32_t currentRegistryImRevision{0};
    bool hasActiveTsfProfile{false};
    bool activeTsfIsVni{false};
    bool hasLastObservedTsf{false};
    bool lastObservedTsfIsVni{false};
    bool explicitHintIsVni{false};
};

struct SettingsImSyncResult {
    bool nextUiIsVni{false};
    bool uiChanged{false};
    bool shouldPersistToRegistry{false};
    bool shouldSyncProcessProfile{false};
    bool shouldAutoActivateOnCreate{false};
};

inline SettingsImSyncResult ResolveSettingsInputMethodSync(const SettingsImSyncInput &in) {
    SettingsImSyncResult out{};
    out.nextUiIsVni = in.currentUiIsVni;

    if (in.trigger == SettingsSyncTrigger::InitialCreate) {
        if (in.hasActiveTsfProfile) {
            out.nextUiIsVni = in.activeTsfIsVni;
            out.uiChanged = (out.nextUiIsVni != in.currentUiIsVni);
            out.shouldPersistToRegistry = (in.registryIsVni != in.activeTsfIsVni);
            out.shouldSyncProcessProfile = false;
            out.shouldAutoActivateOnCreate = false;
        } else {
            out.nextUiIsVni = in.registryIsVni;
            out.uiChanged = (out.nextUiIsVni != in.currentUiIsVni);
            out.shouldPersistToRegistry = false;
            out.shouldSyncProcessProfile = false;
            out.shouldAutoActivateOnCreate = true;
        }
        return out;
    }

    if (in.trigger == SettingsSyncTrigger::TsfProfileNotifySink) {
        // Prefer the live TSF active profile when available so a stale queued OnActivated
        // message cannot revert a rapid Telex <-> VNI switch made milliseconds later.
        const bool targetVni = in.hasActiveTsfProfile ? in.activeTsfIsVni : in.explicitHintIsVni;
        out.nextUiIsVni = targetVni;
        out.uiChanged = (out.nextUiIsVni != in.currentUiIsVni);
        out.shouldPersistToRegistry = (in.registryIsVni != targetVni);
        out.shouldSyncProcessProfile = false;
        return out;
    }

    if (in.trigger == SettingsSyncTrigger::TipCrossProcessHint) {
        out.nextUiIsVni = in.explicitHintIsVni;
        out.uiChanged = (out.nextUiIsVni != in.currentUiIsVni);
        out.shouldPersistToRegistry = (in.registryIsVni != in.explicitHintIsVni);
        out.shouldSyncProcessProfile = (!in.hasActiveTsfProfile || in.activeTsfIsVni != in.explicitHintIsVni);
        return out;
    }

    // SettingsSyncTrigger::PeriodicOrWindowEvent
    const bool unseenRegRev =
        (in.currentRegistryImRevision != 0u) &&
        (in.currentRegistryImRevision != in.lastSeenImRevision);
    const bool tsfChanged =
        in.hasActiveTsfProfile &&
        (!in.hasLastObservedTsf || (in.activeTsfIsVni != in.lastObservedTsfIsVni));

    if (unseenRegRev && !tsfChanged) {
        out.nextUiIsVni = in.registryIsVni;
        out.uiChanged = (out.nextUiIsVni != in.currentUiIsVni);
        out.shouldPersistToRegistry = false;
        out.shouldSyncProcessProfile = (!in.hasActiveTsfProfile || in.activeTsfIsVni != in.registryIsVni);
        return out;
    }

    if (tsfChanged) {
        out.nextUiIsVni = in.activeTsfIsVni;
        out.uiChanged = (out.nextUiIsVni != in.currentUiIsVni);
        out.shouldPersistToRegistry = (in.registryIsVni != in.activeTsfIsVni);
        out.shouldSyncProcessProfile = false;
        return out;
    }

    if (in.currentRegistryImRevision == 0u && in.registryIsVni != in.currentUiIsVni) {
        out.nextUiIsVni = in.registryIsVni;
        out.uiChanged = true;
    }
    return out;
}

inline bool ShouldAutoActivateOnSettingsCreate(
    bool syncRecommendedAutoActivate,
    bool startWithWindowsEnabled
) {
    return syncRecommendedAutoActivate && startWithWindowsEnabled;
}

// ============================================================================
// Multi-Layout & CJK Hardware Keyboard Guards (Windows TSF)
// ============================================================================

inline bool IsLegacyVietnameseHkl(uintptr_t hkl) {
    return (((hkl >> 16) & 0xFFFFu) == 0x042Au);
}

// CJK hardware IME mode-switch / conversion virtual keys:
// - Japanese (JIS 106/109): VK_KANA (0x15), VK_KANJI (0x19), VK_CONVERT (0x1C),
//   VK_NONCONVERT (0x1D), VK_ACCEPT (0x1E), VK_MODECHANGE (0x1F),
//   VK_OEM_ATTN..VK_OEM_BACKTAB (0xF0..0xF5: Eisuu, Hiragana/Katakana, Hankaku/Zenkaku)
// - Korean (103/106): VK_HANGUL (0x15), VK_JUNJA (0x17), VK_FINAL (0x18), VK_HANJA (0x19)
// - Generic IME sentinel: VK_PROCESSKEY (0xE5)
inline bool IsImeModeSwitchVk(uint32_t vk) {
    return vk == 0x15u || vk == 0x17u || vk == 0x18u || vk == 0x19u ||
           vk == 0x1Cu || vk == 0x1Du || vk == 0x1Eu || vk == 0x1Fu ||
           vk == 0xE5u || (vk >= 0xF0u && vk <= 0xF5u);
}

inline std::string NormalizeKlid8HexLower(std::string_view rawKlid) {
    size_t start = 0;
    size_t end = rawKlid.size();
    while (start < end && (rawKlid[start] == ' ' || rawKlid[start] == '\t' || rawKlid[start] == '\r' || rawKlid[start] == '\n')) {
        ++start;
    }
    while (end > start && (rawKlid[end - 1] == ' ' || rawKlid[end - 1] == '\t' || rawKlid[end - 1] == '\r' || rawKlid[end - 1] == '\n')) {
        --end;
    }
    std::string_view trimmed = rawKlid.substr(start, end - start);
    if (trimmed.size() != 8u) {
        return "";
    }
    std::string out;
    out.reserve(8u);
    for (char c : trimmed) {
        if (c >= '0' && c <= '9') {
            out.push_back(c);
        } else if (c >= 'a' && c <= 'f') {
            out.push_back(c);
        } else if (c >= 'A' && c <= 'F') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            return "";
        }
    }
    return out;
}

inline bool IsLegacyVietnameseKlid(std::string_view rawKlid) {
    const std::string norm = NormalizeKlid8HexLower(rawKlid);
    return norm == "0000042a" || norm == "d001042a";
}

// Preserves the user's existing HKCU\Keyboard Layout\Preload\1 whenever it is a valid
// non-Vietnamese KLID (US, Japanese JIS, Korean, Chinese, German, French, UK, Russian, etc.).
inline bool ShouldPreserveExistingPreload1(std::string_view existingPreload1) {
    const std::string norm = NormalizeKlid8HexLower(existingPreload1);
    if (norm.empty()) {
        return false;
    }
    return norm != "0000042a" && norm != "d001042a";
}

inline uint16_t ParseHex16(std::string_view fourHex) {
    uint16_t value = 0;
    for (char c : fourHex) {
        value = static_cast<uint16_t>(value << 4);
        if (c >= '0' && c <= '9') {
            value = static_cast<uint16_t>(value | static_cast<uint16_t>(c - '0'));
        } else if (c >= 'a' && c <= 'f') {
            value = static_cast<uint16_t>(value | static_cast<uint16_t>(10 + (c - 'a')));
        }
    }
    return value;
}

// Returns true for Windows primary language IDs whose hardware keyboard layout emits ASCII
// Latin letters 'a'..'z' (Latin/European layouts, plus Japanese KBDJPN.DLL & Korean KBDKOR.DLL).
inline bool IsLatinCapableBasePrimaryLangId(uint16_t primaryLangId) {
    switch (primaryLangId) {
        case 0x05u: // Czech
        case 0x06u: // Danish
        case 0x07u: // German (QWERTZ)
        case 0x09u: // English (US, UK, CA, AU, Dvorak, US-Intl, Colemak)
        case 0x0Au: // Spanish
        case 0x0Bu: // Finnish
        case 0x0Cu: // French (AZERTY, BE, CA, CH)
        case 0x0Eu: // Hungarian
        case 0x0Fu: // Icelandic
        case 0x10u: // Italian
        case 0x11u: // Japanese (KBDJPN.DLL — JIS 106/109 Latin + JIS symbols)
        case 0x12u: // Korean (KBDKOR.DLL — Korean 103/106 Latin)
        case 0x13u: // Dutch / Belgian
        case 0x14u: // Norwegian
        case 0x15u: // Polish
        case 0x16u: // Portuguese (BR, PT)
        case 0x18u: // Romanian
        case 0x1Au: // Croatian / Bosnian
        case 0x1Bu: // Slovak
        case 0x1Cu: // Albanian
        case 0x1Du: // Swedish
        case 0x1Fu: // Turkish
        case 0x24u: // Slovenian
        case 0x25u: // Estonian
        case 0x26u: // Latvian
        case 0x27u: // Lithuanian
            return true;
        default:
            return false;
    }
}

// Resolves the physical base KLID to bind under Keyboard Layout\Substitutes\0000042a
// so Vietnamese Telex/VNI typing matches the user's physical keyboard (JIS, AZERTY, QWERTZ,
// UK ISO, Dvorak, US-Intl, Korean) while safely falling back to US QWERTY ("00000409") for
// legacy KBDVNTC ("0000042a"), Chinese ANSI layouts ("00000804"/"00000404"), and non-Latin
// hardware layouts (e.g. Russian/Arabic/Thai) whose unshifted keys do not emit ASCII Latin.
inline std::string ResolveSubstituteBaseKlid(std::string_view existingPreload1) {
    const std::string norm = NormalizeKlid8HexLower(existingPreload1);
    if (norm.empty() || norm == "0000042a" || norm == "d001042a") {
        return "00000409";
    }
    const std::string low4 = norm.substr(4, 4);
    const uint16_t langId = ParseHex16(low4);
    const uint16_t primaryLangId = static_cast<uint16_t>(langId & 0x03FFu);

    // IMM32 IME KLIDs (e0xxYYYY): map Japanese/Korean to their underlying physical layout DLL;
    // Chinese (0x04) and other IMEs use standard US-ANSI physical keys -> 00000409.
    if (norm[0] == 'e') {
        if (langId == 0x0411u) {
            return "00000411";
        }
        if (langId == 0x0412u) {
            return "00000412";
        }
        return "00000409";
    }

    // Legacy/non-Latin hardware layouts (Chinese 0x04 -> US ANSI, Russian, Arabic, Thai, Greek, etc.)
    if (!IsLatinCapableBasePrimaryLangId(primaryLangId)) {
        return "00000409";
    }

    return norm;
}

} // namespace vielotus_tsf_guard
