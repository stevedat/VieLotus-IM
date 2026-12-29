/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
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
inline constexpr uint32_t kVkKeyL  = 0x4Cu;
inline constexpr uint32_t kVkKeyS  = 0x53u;

enum class HotkeyKind {
    None = 0,
    ToggleVietnamese = 1,
    OpenSettings = 2
};

enum class ToggleHotkeyMode : uint32_t {
    CtrlSpace = 0,
    Disabled = 1,
    CtrlShiftL = 2,
    AltShiftSpace = 3,
    CtrlShiftSpace = 4
};

inline bool HasMultipleEnabledLanguages(uint32_t enabledLanguagesMask) {
    const uint32_t m = enabledLanguagesMask & 0xFFu;
    return (m != 0u) && ((m & (m - 1u)) != 0u);
}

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
    bool contextReadOnly,
    ToggleHotkeyMode hotkeyMode = ToggleHotkeyMode::CtrlSpace,
    bool isBypassed = false,
    uint32_t enabledLanguagesMask = 0x03u
) {
    (void)isVietnameseMode;
    (void)contextReadOnly;

    if (isBypassed ||
        hotkeyMode == ToggleHotkeyMode::Disabled ||
        !HasMultipleEnabledLanguages(enabledLanguagesMask)) {
        return HotkeyKind::None;
    }

    // Strict modifier matching: never intercept bare Shift+Space (games/fast typing) or Win-chorded combos.
    switch (hotkeyMode) {
    case ToggleHotkeyMode::CtrlSpace:
        if (vk == kVkSpace && hasCtrl && !hasShift && !hasAlt && !hasWin) {
            return HotkeyKind::ToggleVietnamese;
        }
        break;
    case ToggleHotkeyMode::CtrlShiftL:
        if (vk == kVkKeyL && hasCtrl && hasShift && !hasAlt && !hasWin) {
            return HotkeyKind::ToggleVietnamese;
        }
        break;
    case ToggleHotkeyMode::AltShiftSpace:
        if (vk == kVkSpace && !hasCtrl && hasShift && hasAlt && !hasWin) {
            return HotkeyKind::ToggleVietnamese;
        }
        break;
    case ToggleHotkeyMode::CtrlShiftSpace:
        if (vk == kVkSpace && hasCtrl && hasShift && !hasAlt && !hasWin) {
            return HotkeyKind::ToggleVietnamese;
        }
        break;
    case ToggleHotkeyMode::Disabled:
        break;
    }

    // Ctrl+Shift+S is intentionally NEVER intercepted because it collides with global "Save As"
    // in VS Code, Windows 11 Notepad, Office, and creative apps. Settings opens cleanly via
    // the Taskbar [SV] menu or Start Menu.
    return HotkeyKind::None;
}

inline bool IsKeyRepeatLParam(uint64_t lParam) {
    return (lParam & 0x40000000ULL) != 0ULL;
}

inline bool ShouldExecuteHotkeyOnKeyDown(HotkeyKind hotkey, bool isKeyRepeat) {
    return hotkey != HotkeyKind::None && !isKeyRepeat;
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

inline bool ShouldPersistGlobalTypingLanguage(bool perAppLanguageMemory) {
    return !perAppLanguageMemory;
}

inline uint32_t ResolveTypingLanguageAfterReload(
    bool perAppLanguageMemory,
    bool hasProcessLocalLanguage,
    uint32_t processLocalLanguage,
    bool hasPerAppSavedLanguage,
    uint32_t perAppSavedLanguage,
    uint32_t globalLanguage,
    uint32_t enabledLanguagesMask
) {
    const uint32_t clippedMask = enabledLanguagesMask & 0xFFu;
    const uint32_t safeMask = (clippedMask != 0u) ? clippedMask : 0x03u;
    const uint32_t normGlobal = (globalLanguage <= 7u) ? globalLanguage : 0u;
    if (!perAppLanguageMemory) {
        return normGlobal;
    }
    if (hasProcessLocalLanguage && processLocalLanguage <= 7u && (safeMask & (1u << processLocalLanguage)) != 0u) {
        return processLocalLanguage;
    }
    if (hasPerAppSavedLanguage && perAppSavedLanguage <= 7u && (safeMask & (1u << perAppSavedLanguage)) != 0u) {
        return perAppSavedLanguage;
    }
    return normGlobal;
}

inline bool ShouldIncludeContactInFeedbackChannel(bool isPublicGitHubIssue) {
    return !isPublicGitHubIssue;
}

// Windows Taskbar Input Indicator (GUID_LBI_INPUTMODE) menu command IDs & state sync helpers
inline constexpr uint32_t kLangBarCmdVietnamese              = 4101u;
inline constexpr uint32_t kLangBarCmdEnglish                 = 4102u;
inline constexpr uint32_t kLangBarCmdTelex                   = 4103u;
inline constexpr uint32_t kLangBarCmdVni                     = 4104u;
inline constexpr uint32_t kLangBarCmdOpenSettings            = 4105u;
inline constexpr uint32_t kLangBarCmdLangBase                = 4110u; // 4110..4117: VI, EN, ES, PT, FR, DE, ID, IT
inline constexpr uint32_t kLangBarCmdLangMax                 = 4117u;
inline constexpr uint32_t kLangBarCmdNextLanguage            = 4118u;
inline constexpr uint32_t kLangBarCmdSmartBilingual          = 4119u;
inline constexpr uint32_t kLangBarCmdLatinAutoAccent         = 4120u;
inline constexpr uint32_t kLangBarCmdClipboardNfd            = 4121u;
inline constexpr uint32_t kLangBarCmdClipboardTcvn3          = 4122u;
inline constexpr uint32_t kLangBarCmdClipboardVni            = 4123u;
inline constexpr uint32_t kLangBarCmdClipboardStripDiacritics = 4124u;
inline constexpr uint32_t kLangBarCmdClipboardUppercase      = 4125u;
inline constexpr uint32_t kLangBarCmdClipboardLowercase      = 4126u;
inline constexpr uint32_t kLangBarCmdClipboardTitleCase      = 4127u;
inline constexpr uint32_t kLangBarCmdClipboardUnicodeToTcvn3 = 4128u;
inline constexpr uint32_t kLangBarCmdClipboardUnicodeToVni   = 4129u;
inline constexpr uint32_t kLangBarCmdClipboardBase           = 4121u;
inline constexpr uint32_t kLangBarCmdClipboardMax            = 4129u;
inline constexpr uint32_t kLangBarCmdResolveConflict         = 4130u;
inline constexpr uint32_t kLangBarCmdTogglePause             = 4131u;

enum class LangBarMenuAction {
    None = 0,
    SetVietnamese = 1,
    SetEnglish = 2,
    SetTelex = 3,
    SetVni = 4,
    OpenSettings = 5,
    SetTypingLanguage = 6,
    ToggleLatinAutoAccent = 7,
    ConvertClipboardNfd = 8,
    ConvertClipboardTcvn3 = 9,
    ConvertClipboardVni = 10,
    ConvertClipboard = 11,
    ToggleSmartBilingual = 12,
    CycleNextLanguage = 13,
    ResolveConflict = 14,
    TogglePause = 15
};

// Competing hook-based IME conflict policy (UniKey, EVKey, OpenKey, GoTiengViet, etc.)
enum class ConflictPolicy : uint32_t {
    Warn = 0,       // Default: surface 1-click badge/menu warning without silently pausing SenBoard
    AutoYield = 1,  // Automatically pause SenBoard while a competing hook IME is running
    Ignore = 2      // Disable background conflict detection and warnings
};

inline uint32_t NormalizeConflictPolicy(uint32_t policy) {
    return (policy <= 2u) ? policy : 0u;
}

inline uint32_t CycleConflictPolicy(uint32_t policy) {
    return (NormalizeConflictPolicy(policy) + 1u) % 3u;
}

inline bool ShouldDetectCompetingImesInProcess(bool isMediumOrHigherIl) {
    return isMediumOrHigherIl;
}

inline bool ShouldYieldForCompetingIme(
    ConflictPolicy policy,
    bool hasCompetingIme,
    bool hasManualProcessOverride
) {
    return (policy == ConflictPolicy::AutoYield) && hasCompetingIme && !hasManualProcessOverride;
}

// Pure prefix-based recognizer for competing Vietnamese hook IMEs, including renamed portable
// copies (e.g. "UniKeyNT (1).exe", "unikey_x64.exe", "EVKey64_portable.exe", "GoNhanh.exe").
// Strictly excludes VieLotus/SenBoard executables and non-.exe paths.
inline const wchar_t *ResolveConflictingHookImeDisplayNameW(const wchar_t *exeName) {
    if (!exeName || exeName[0] == L'\0') {
        return nullptr;
    }
    const wchar_t *base = exeName;
    for (const wchar_t *p = exeName; *p != L'\0'; ++p) {
        if (*p == L'\\' || *p == L'/') {
            base = p + 1;
        }
    }
    wchar_t lower[128]{};
    size_t len = 0;
    for (; base[len] != L'\0' && len < 127; ++len) {
        wchar_t ch = base[len];
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
        }
        lower[len] = ch;
    }
    lower[len] = L'\0';
    if (len < 5 || lower[len - 4] != L'.' || lower[len - 3] != L'e' ||
        lower[len - 2] != L'x' || lower[len - 1] != L'e') {
        return nullptr;
    }
    auto startsWith = [&](const wchar_t *prefix, size_t plen) -> bool {
        if (len < plen) return false;
        for (size_t i = 0; i < plen; ++i) {
            if (lower[i] != prefix[i]) return false;
        }
        return true;
    };
    if (startsWith(L"vielotus", 8) || startsWith(L"senboard", 8)) {
        return nullptr;
    }
    struct PrefixEntry {
        const wchar_t *prefix;
        size_t len;
        const wchar_t *label;
    };
    static constexpr PrefixEntry kPrefixes[] = {
        { L"unikey",      6, L"UniKey" },
        { L"evkey",       5, L"EVKey" },
        { L"openkey",     7, L"OpenKey" },
        { L"gotiengviet", 11, L"GoTiengViet" },
        { L"vietkey",     7, L"VietKey" },
        { L"vntyper",     7, L"VNTyper" },
        { L"gonhanh",     7, L"GoNhanh" },
        { L"viettelex",   9, L"VietTelex" },
        { L"vikey",       5, L"Vikey" }
    };
    for (const auto &entry : kPrefixes) {
        if (startsWith(entry.prefix, entry.len)) {
            return entry.label;
        }
    }
    return nullptr;
}

// Thin-TIP-DLL-safe competing-IME recognizer using pure Win32 window class & title
// (avoids CreateToolhelp32Snapshot / OpenProcess inside in-process TSF COM DLLs).
// Strictly excludes browser, shell, terminal, and SenBoard/VieLotus windows to avoid false positives.
inline const wchar_t *ResolveConflictingHookImeFromWindowW(
    const wchar_t *className,
    const wchar_t *windowTitle
) {
    auto toLowerCopy = [](const wchar_t *src, wchar_t *dst, size_t cap) -> size_t {
        if (!src || cap == 0) {
            if (cap > 0) dst[0] = L'\0';
            return 0;
        }
        size_t len = 0;
        for (; src[len] != L'\0' && len + 1 < cap; ++len) {
            wchar_t ch = src[len];
            if (ch >= L'A' && ch <= L'Z') {
                ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
            }
            dst[len] = ch;
        }
        dst[len] = L'\0';
        return len;
    };
    auto eqLower = [](const wchar_t *a, size_t aLen, const wchar_t *b, size_t bLen) -> bool {
        if (aLen != bLen) return false;
        for (size_t i = 0; i < aLen; ++i) {
            if (a[i] != b[i]) return false;
        }
        return true;
    };
    auto startsLower = [](const wchar_t *s, size_t sLen, const wchar_t *p, size_t pLen) -> bool {
        if (sLen < pLen) return false;
        for (size_t i = 0; i < pLen; ++i) {
            if (s[i] != p[i]) return false;
        }
        return true;
    };
    auto containsLower = [](const wchar_t *s, size_t sLen, const wchar_t *needle, size_t nLen) -> bool {
        if (nLen == 0 || sLen < nLen) return false;
        for (size_t i = 0; i + nLen <= sLen; ++i) {
            bool match = true;
            for (size_t j = 0; j < nLen; ++j) {
                if (s[i + j] != needle[j]) { match = false; break; }
            }
            if (match) return true;
        }
        return false;
    };

    wchar_t cls[128]{};
    wchar_t title[256]{};
    const size_t clsLen = toLowerCopy(className, cls, 128);
    const size_t titleLen = toLowerCopy(windowTitle, title, 256);
    if (clsLen == 0 && titleLen == 0) {
        return nullptr;
    }

    // Never match SenBoard/VieLotus or common browsers/editors/shell windows
    if (containsLower(cls, clsLen, L"vielotus", 8) || containsLower(cls, clsLen, L"senboard", 8) ||
        containsLower(title, titleLen, L"vielotus", 8) || containsLower(title, titleLen, L"senboard", 8)) {
        return nullptr;
    }
    struct StrEntry { const wchar_t *s; size_t len; };
    static constexpr StrEntry kExcludedClasses[] = {
        { L"chrome_widgetwin_1", 18 },
        { L"chrome_widgetwin_0", 18 },
        { L"mozillawindowclass", 18 },
        { L"cabinetwclass", 13 },
        { L"explorewclass", 13 },
        { L"notepad", 7 },
        { L"consolewindowclass", 18 },
        { L"cascadia_hosting_window_class", 29 },
        { L"applicationframewindow", 22 },
        { L"progman", 7 },
        { L"workerw", 7 },
        { L"shell_traywnd", 13 }
    };
    for (const auto &ex : kExcludedClasses) {
        if (eqLower(cls, clsLen, ex.s, ex.len)) {
            return nullptr;
        }
    }

    struct PrefixEntry {
        const wchar_t *prefix;
        size_t len;
        const wchar_t *label;
    };
    static constexpr PrefixEntry kPrefixes[] = {
        { L"unikey",      6, L"UniKey" },
        { L"evkey",       5, L"EVKey" },
        { L"openkey",     7, L"OpenKey" },
        { L"gotiengviet", 11, L"GoTiengViet" },
        { L"vietkey",     7, L"VietKey" },
        { L"vntyper",     7, L"VNTyper" },
        { L"gonhanh",     7, L"GoNhanh" },
        { L"viettelex",   9, L"VietTelex" },
        { L"vikey",       5, L"Vikey" }
    };

    // 1. Dedicated IME window class match (e.g. UniKeyMainWnd, OpenKey, EVKey...)
    for (const auto &entry : kPrefixes) {
        if (startsLower(cls, clsLen, entry.prefix, entry.len)) {
            return entry.label;
        }
    }

    // 2. Strict window title prefix match on non-browser/non-shell windows
    //    (e.g. #32770 "UniKey 4.6 RC2", "EVKey 5.0.1", "GoTiengViet 2.0").
    //    Require clean token boundary after prefix and reject browser-like " - " suffixes on non-dialog classes.
    const bool isDialogClass = eqLower(cls, clsLen, L"#32770", 6);
    if (!isDialogClass && containsLower(title, titleLen, L" - ", 3)) {
        return nullptr;
    }
    for (const auto &entry : kPrefixes) {
        if (startsLower(title, titleLen, entry.prefix, entry.len)) {
            const wchar_t next = (titleLen > entry.len) ? title[entry.len] : L'\0';
            const bool cleanBoundary =
                (next == L'\0' || next == L' ' || next == L'.' || next == L'-' ||
                 next == L'_' || next == L'v' || (next >= L'0' && next <= L'9') ||
                 (entry.len == 6 && next == L'n')); // UniKeyNT
            if (cleanBoundary) {
                return entry.label;
            }
        }
    }
    return nullptr;
}

inline uint32_t ResolveLangBarClipboardCharsetMode(uint32_t cmdId) {
    if (cmdId >= kLangBarCmdClipboardBase && cmdId <= kLangBarCmdClipboardMax) {
        return cmdId - kLangBarCmdClipboardBase;
    }
    return 0xFFFFFFFFu;
}

inline LangBarMenuAction ResolveLangBarMenuAction(uint32_t cmdId) {
    if (cmdId >= kLangBarCmdLangBase && cmdId <= kLangBarCmdLangMax) {
        return LangBarMenuAction::SetTypingLanguage;
    }
    switch (cmdId) {
    case kLangBarCmdVietnamese:      return LangBarMenuAction::SetVietnamese;
    case kLangBarCmdEnglish:         return LangBarMenuAction::SetEnglish;
    case kLangBarCmdTelex:           return LangBarMenuAction::SetTelex;
    case kLangBarCmdVni:             return LangBarMenuAction::SetVni;
    case kLangBarCmdOpenSettings:    return LangBarMenuAction::OpenSettings;
    case kLangBarCmdNextLanguage:    return LangBarMenuAction::CycleNextLanguage;
    case kLangBarCmdSmartBilingual:  return LangBarMenuAction::ToggleSmartBilingual;
    case kLangBarCmdLatinAutoAccent: return LangBarMenuAction::ToggleLatinAutoAccent;
    case kLangBarCmdClipboardNfd:    return LangBarMenuAction::ConvertClipboardNfd;
    case kLangBarCmdClipboardTcvn3:  return LangBarMenuAction::ConvertClipboardTcvn3;
    case kLangBarCmdClipboardVni:    return LangBarMenuAction::ConvertClipboardVni;
    case kLangBarCmdResolveConflict: return LangBarMenuAction::ResolveConflict;
    case kLangBarCmdTogglePause:     return LangBarMenuAction::TogglePause;
    default:
        if (cmdId >= kLangBarCmdClipboardBase && cmdId <= kLangBarCmdClipboardMax) {
            return LangBarMenuAction::ConvertClipboard;
        }
        return LangBarMenuAction::None;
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

enum class BrokerLaunchAction {
    PostToExistingWindow = 0,
    WakeViaNamedPipe = 1,
    ActivateComBroker = 2,
    LaunchSettingsExe = 3,
    SkipUnavailable = 4
};

inline BrokerLaunchAction PlanSettingsLaunchWithBroker(
    bool hasExistingWindow,
    bool pipeWakeSucceeded,
    bool comBrokerSucceeded,
    bool isAppContainer,
    bool hasSettingsExe
) {
    if (hasExistingWindow) {
        return BrokerLaunchAction::PostToExistingWindow;
    }
    if (pipeWakeSucceeded) {
        return BrokerLaunchAction::WakeViaNamedPipe;
    }
    if (comBrokerSucceeded) {
        return BrokerLaunchAction::ActivateComBroker;
    }
    if (!isAppContainer && hasSettingsExe) {
        return BrokerLaunchAction::LaunchSettingsExe;
    }
    return BrokerLaunchAction::SkipUnavailable;
}

inline uint32_t ResolveBrokerClipboardCmdId(uint32_t charsetMode) {
    switch (charsetMode) {
    case 0u: return 2u;  // kBrokerCmdConvertClipboardNfd
    case 1u: return 3u;  // kBrokerCmdConvertClipboardTcvn3
    case 2u: return 4u;  // kBrokerCmdConvertClipboardVni
    case 3u: return 6u;  // kBrokerCmdConvertClipboardStripDiacritics
    case 4u: return 7u;  // kBrokerCmdConvertClipboardUppercase
    case 5u: return 8u;  // kBrokerCmdConvertClipboardLowercase
    case 6u: return 9u;  // kBrokerCmdConvertClipboardTitleCase
    case 7u: return 10u; // kBrokerCmdConvertClipboardUnicodeToTcvn3
    case 8u: return 11u; // kBrokerCmdConvertClipboardUnicodeToVni
    default: return 0u;
    }
}

inline uint32_t ResolveBrokerClipboardCharsetMode(uint32_t brokerCmdId) {
    switch (brokerCmdId) {
    case 2u:  return 0u;
    case 3u:  return 1u;
    case 4u:  return 2u;
    case 6u:  return 3u;
    case 7u:  return 4u;
    case 8u:  return 5u;
    case 9u:  return 6u;
    case 10u: return 7u;
    case 11u: return 8u;
    default:  return 0xFFFFFFFFu;
    }
}

inline uint32_t ResolveBrokerInputMethodCmdId(bool isVni) {
    return isVni ? 14u : 13u; // kBrokerCmdSetInputMethodVni / kBrokerCmdSetInputMethodTelex
}

inline bool TryDecodeBrokerInputMethodCmd(uint32_t brokerCmdId, bool &outIsVni) {
    if (brokerCmdId == 13u) { // kBrokerCmdSetInputMethodTelex
        outIsVni = false;
        return true;
    }
    if (brokerCmdId == 14u) { // kBrokerCmdSetInputMethodVni
        outIsVni = true;
        return true;
    }
    return false;
}

inline bool ShouldPersistInputMethodViaBroker(bool isAppContainer, bool directWriteSucceeded) {
    return isAppContainer || !directWriteSucceeded;
}

inline bool ShouldForceCompositionForInputScope(int32_t inputScope) {
    // Only force ITfComposition for incremental async search scopes (IS_SEARCH_INCREMENTAL = 52).
    // Standard URL omnibox (IS_URL = 1) and web search boxes (IS_SEARCH = 50) stay in Direct Mode
    // (0% underline) when Hide Underline is ON, using 2-step Pure-TSF autocomplete clear when
    // inline autocomplete highlights a reversed selection mid-word.
    return inputScope == 52; // IS_SEARCH_INCREMENTAL
}

inline bool IsInlineAutocompleteInputScope(int32_t inputScope) {
    // Browser address bars (Chrome/Edge/Brave/Opera/Vivaldi/CocCoc/Arc/Firefox -> IS_URL = 1)
    // and search boxes (IS_SEARCH = 50, IS_SEARCH_INCREMENTAL = 52) may inject a reversed
    // inline autocomplete selection {end, start} after the caret while typing in Direct Mode.
    return inputScope == 1 || inputScope == 50 || inputScope == 52;
}

// Windows <inputscope.h> InputScope values for sensitive / structured non-prose fields
// (Password, PIN, Email, Digits, Number, Telephone). Mirrors Linux IBus/Fcitx5 content-purpose
// bypass while intentionally keeping IS_URL (1) and IS_SEARCH (50/52) active for address-bar searches.
inline bool IsSensitiveInputScope(int32_t inputScope) {
    switch (inputScope) {
    case 4:  // IS_EMAIL_USERNAME
    case 5:  // IS_EMAIL_SMTPEMAILADDRESS
    case 28: // IS_DIGITS
    case 29: // IS_NUMBER
    case 31: // IS_PASSWORD
    case 32: // IS_TELEPHONE_FULLTELEPHONENUMBER
    case 33: // IS_TELEPHONE_COUNTRYCODE
    case 34: // IS_TELEPHONE_AREACODE
    case 35: // IS_TELEPHONE_LOCALNUMBER
    case 63: // IS_NUMERIC_PASSWORD
    case 64: // IS_NUMERIC_PIN
    case 65: // IS_ALPHANUMERIC_PIN
        return true;
    default:
        return false;
    }
}

// Win32 classic Edit control password detection (ES_PASSWORD = 0x0020 or non-zero EM_GETPASSWORDCHAR).
inline bool IsWin32EditPasswordStyle(uint32_t windowStyle, uint32_t passwordChar) {
    return ((windowStyle & 0x0020u) != 0u) || (passwordChar != 0u);
}

inline bool ShouldBypassSensitiveField(bool isPasswordWin32Edit, bool isSensitiveInputScope) {
    return isPasswordWin32Edit || isSensitiveInputScope;
}

// Chromium's OmniboxViewViews sets a reversed inline autocomplete selection {end, start} when
// no ITfComposition is active. Calling ShiftStart(-bs) + SetText(out) in one edit session causes
// TSFTextStore::CommitTextAndEndCompositionIfAny -> Textfield::ExtendSelectionAndDelete(bs, 0)
// to shift the wrong boundary on reversed selections, leaving both the leading base character and
// trailing autocomplete character(s) behind (e.g. "d" + "d" -> "dđ0", "gõ la" + "f" -> "gõ laàe").
// Clearing ONLY [selStart, selEnd] with an empty SetText("") in Edit Session #1 triggers
// Chromium's forward SetEditableSelectionRange + ExtendSelectionAndDelete(0, 0) path and sets
// just_deleted_text_ = true (preventing autocomplete re-injection), so Edit Session #2 executes
// cleanly on a collapsed caret with zero underline.
inline bool ShouldUseTwoStepAutocompleteClear(
    int32_t requestedBackspaces,
    bool selectionWasEmpty,
    bool keepComposition,
    bool allowClearSelectionRetry,
    int32_t inputScope,
    int32_t probePreSelectionShift
) {
    return requestedBackspaces > 0 &&
           !selectionWasEmpty &&
           !keepComposition &&
           allowClearSelectionRetry &&
           IsInlineAutocompleteInputScope(inputScope) &&
           probePreSelectionShift == requestedBackspaces;
}

// Windows CUAS (Cicero Unaware Application Support — IMM32 bridge for non-TSF-aware Win32 apps
// such as Python IDLE / Tkinter TkChild, python.exe, conhost, Java Swing/AWT, PuTTY, mintty,
// Scintilla/Notepad++, legacy Qt/wxPython/Delphi) exposes a transitory text store with
// TS_SS_TRANSITORY (0x4), WITHOUT TS_SS_NOHIDDENTEXT (0x8), and WITHOUT
// TS_SD_INPUTPANEMANUALDISPLAYENABLE (0x40) (Chromium's native TSFTextStore sets
// stat=0xC [TS_SS_TRANSITORY|TS_SS_NOHIDDENTEXT] and dyn=0x40).
// CUAS transitory stores immediately commit & empty any text written outside an active
// ITfComposition, causing ShiftStart(-bs) to return 0 (REFUSED) on every diacritic key.
inline bool IsCuasTransitoryContext(uint32_t dwDynamicFlags, uint32_t dwStaticFlags) {
    constexpr uint32_t kTsSsTransitory = 0x4u;
    constexpr uint32_t kTsSsNoHiddenText = 0x8u;
    constexpr uint32_t kTsSdInputPaneManualDisplay = 0x40u;
    return (dwStaticFlags & kTsSsTransitory) != 0u &&
           (dwStaticFlags & kTsSsNoHiddenText) == 0u &&
           (dwDynamicFlags & kTsSdInputPaneManualDisplay) == 0u;
}

// When a CUAS transitory host (conhost.exe / Tkinter TkChild) truncates a commit-time
// 2-word retroactive Smart Bilingual replacement (e.g., bs=8, text="last turn ",
// actualShifted=4 because "lát " was already flushed outside the active ITfComposition),
// extract ONLY the second word + trailing boundary delimiter ("turn ") so the active
// composition word is still restored & committed cleanly without a REFUSED failure.
// Strictly rejects non-CUAS hosts, non-commit edits, multi-word macros (>1 internal space),
// or prefix lengths incompatible with the unreachable backspace delta.
inline bool TryClampCuasTwoWordRetroCommit(
    bool isCuasTransitory,
    bool isCommit,
    bool selectionWasEmpty,
    int32_t requestedBackspaces,
    int32_t actualShifted,
    const wchar_t *insertText,
    size_t insertLen,
    size_t &outSecondWordStartOffset
) {
    outSecondWordStartOffset = 0u;
    if (!isCuasTransitory || !isCommit || !selectionWasEmpty) {
        return false;
    }
    if (requestedBackspaces <= 0 || actualShifted <= 0 || actualShifted >= requestedBackspaces) {
        return false;
    }
    if (!insertText || insertLen < 3u) {
        return false;
    }
    const wchar_t lastCh = insertText[insertLen - 1u];
    const bool hasTrailingDelim =
        (lastCh >= 32 && lastCh <= 126) &&
        !((lastCh >= L'a' && lastCh <= L'z') ||
          (lastCh >= L'A' && lastCh <= L'Z') ||
          (lastCh >= L'0' && lastCh <= L'9'));
    const size_t bodyLen = hasTrailingDelim ? (insertLen - 1u) : insertLen;
    if (bodyLen < 3u) {
        return false;
    }
    size_t sepIdx = bodyLen;
    size_t spaceCount = 0u;
    for (size_t i = 0u; i < bodyLen; ++i) {
        if (insertText[i] == L' ') {
            ++spaceCount;
            sepIdx = i;
        }
    }
    if (spaceCount != 1u || sepIdx == 0u || sepIdx + 1u >= bodyLen) {
        return false;
    }
    const int32_t unreachableBs = requestedBackspaces - actualShifted;
    const int32_t firstPartWithSpace = static_cast<int32_t>(sepIdx + 1u);
    const int32_t diff = (firstPartWithSpace >= unreachableBs)
        ? (firstPartWithSpace - unreachableBs)
        : (unreachableBs - firstPartWithSpace);
    if (diff > 2) {
        return false;
    }
    outSecondWordStartOffset = sepIdx + 1u;
    return true;
}

enum class CuasCompEditStatus {
    Apply = 0,
    Refuse = 1
};

// Pure CUAS (TS_SS_TRANSITORY) composition replacement calculator.
// Computes the complete replacement buffer to write atomically into ITfComposition::GetRange()
// (matching Microsoft SampleIME / Google Mozc / Rime WeaselTSF) so character #1 is never written
// through a pre-StartComposition GetSelection() range and ITfComposition::ShiftStart is never
// called backward on CUAS (preventing "rừng" -> "ừng" / "rồi" -> "ồi" on Tkinter TkChild).
//
// Rules:
//  - requestedBackspaces <= existingLen: keep prefix [0, existingLen - requestedBackspaces) and
//    append insertText[0..insertLen).
//  - requestedBackspaces > existingLen: allow ONLY the strict 2-word retroactive commit clamp via
//    TryClampCuasTwoWordRetroCommit (when the first word was already committed outside CUAS).
//    Otherwise return Refuse with zero mutation.
inline CuasCompEditStatus ComputeCuasCompositionReplacement(
    const wchar_t *existingText,
    size_t existingLen,
    int32_t requestedBackspaces,
    const wchar_t *insertText,
    size_t insertLen,
    bool isCommit,
    wchar_t *outBuf,
    size_t outCap,
    size_t &outLen,
    int32_t &outEffectiveBackspaces
) {
    outLen = 0u;
    outEffectiveBackspaces = 0;
    if (!outBuf || outCap == 0u) {
        return CuasCompEditStatus::Refuse;
    }
    if ((existingLen > 0u && !existingText) || (insertLen > 0u && !insertText)) {
        return CuasCompEditStatus::Refuse;
    }

    const int32_t reqBs = (requestedBackspaces > 0) ? requestedBackspaces : 0;
    size_t keepPrefixLen = existingLen;
    const wchar_t *appendPtr = insertText;
    size_t appendLen = insertLen;
    int32_t effBs = reqBs;

    if (static_cast<size_t>(reqBs) <= existingLen) {
        keepPrefixLen = existingLen - static_cast<size_t>(reqBs);
    } else {
        size_t secondWordStart = 0u;
        const int32_t existingI32 = (existingLen > 0x7FFFFFFFu)
            ? 0x7FFFFFFF
            : static_cast<int32_t>(existingLen);
        if (!TryClampCuasTwoWordRetroCommit(
                true,
                isCommit,
                true,
                reqBs,
                existingI32,
                insertText,
                insertLen,
                secondWordStart
            )) {
            outEffectiveBackspaces = existingI32;
            return CuasCompEditStatus::Refuse;
        }
        keepPrefixLen = 0u;
        appendPtr = insertText + secondWordStart;
        appendLen = insertLen - secondWordStart;
        effBs = existingI32;
    }

    if (keepPrefixLen + appendLen > outCap) {
        outEffectiveBackspaces = effBs;
        return CuasCompEditStatus::Refuse;
    }

    for (size_t i = 0u; i < keepPrefixLen; ++i) {
        outBuf[i] = existingText[i];
    }
    for (size_t i = 0u; i < appendLen; ++i) {
        outBuf[keepPrefixLen + i] = appendPtr[i];
    }
    outLen = keepPrefixLen + appendLen;
    outEffectiveBackspaces = effBs;
    return CuasCompEditStatus::Apply;
}

inline bool IsAsyncSearchHostExeLower(const char *exeNameLower) {
    if (!exeNameLower || exeNameLower[0] == '\0') {
        return false;
    }
    auto eqAscii = [](const char *a, const char *b) -> bool {
        while (*a != '\0' && *b != '\0') {
            char ca = *a;
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
            if (ca != *b) return false;
            ++a;
            ++b;
        }
        return *a == '\0' && *b == '\0';
    };
    // Hosts that require an active ITfComposition even when Hide Underline (Direct Mode) is enabled:
    //  - Windows Search / Start Menu async XAML stores
    //  - Classic Windows Console (conhost.exe / openconsole.exe) whose CUAS/IMM32 store clears
    //    uncommitted text when ITfComposition is omitted (causing ShiftStart to return 0 / REFUSED)
    //  - Canvas/grid spreadsheet hosts (NidoOffice Univer DocIMEInputController, Microsoft Excel)
    //    that ignore non-composition ExtendSelectionAndDelete mutations
    return eqAscii(exeNameLower, "searchhost.exe") ||
           eqAscii(exeNameLower, "searchapp.exe") ||
           eqAscii(exeNameLower, "startmenuexperiencehost.exe") ||
           eqAscii(exeNameLower, "shellexperiencehost.exe") ||
           eqAscii(exeNameLower, "conhost.exe") ||
           eqAscii(exeNameLower, "openconsole.exe") ||
           eqAscii(exeNameLower, "nidooffice.exe") ||
           eqAscii(exeNameLower, "excel.exe");
}

struct CompositionModePlan {
    bool keepComposition{false};
    bool checkInputScopeAutoGuard{false};
    bool suppressCompositionUnderline{false};
};

inline CompositionModePlan PlanCompositionModeForTyping(
    bool hideUnderline,
    bool isAsyncSearchHost,
    bool isCommit,
    bool hasActiveWord
) {
    if (isCommit || !hasActiveWord) {
        return { false, false, false };
    }
    if (!hideUnderline) {
        return { true, false, false };
    }
    if (isAsyncSearchHost) {
        // Keep ITfComposition active for canvas/grid/search/console hosts, while attaching
        // a TF_LS_NONE display attribute (via ITfDisplayAttributeProvider) to suppress underline.
        return { true, false, true };
    }
    return { false, true, true };
}

// CUAS / TS_SS_TRANSITORY hosts (such as conhost.exe / ConsoleWindowClass) immediately commit
// any text written via ITfRange::SetText outside an active ITfComposition to the app (WM_CHAR),
// leaving character #1 unreachable to ShiftStart on the very next key (breaking dd->đ, uoc+w->ươc,
// un+s->ún, o+j->ọ). Starting ITfComposition on the caret/replacement range BEFORE SetText matches
// Microsoft's canonical TSF SampleIME order and keeps char #1 inside the composition buffer.
inline bool ShouldStartCompositionBeforeSetText(
    bool hasActiveComposition,
    bool effectiveKeepComposition,
    bool hasInsertText
) {
    return !hasActiveComposition && effectiveKeepComposition && hasInsertText;
}

// Microsoft Word (_WwG) and strict TSF hosts return TF_E_RANGE_NOT_COVERED (0x80040507)
// if ITfRange::SetText mutates outside the active ITfComposition span (e.g., cross-word
// retroactive Smart Bilingual phrase restore "lát turn" -> "last turn ").
inline constexpr int32_t kTfERangeNotCovered = static_cast<int32_t>(0x80040507u);

inline bool ShouldRetrySetTextAfterEndingComposition(
    int32_t hrSetText,
    bool hasActiveComposition
) {
    return hasActiveComposition && (hrSetText == kTfERangeNotCovered);
}

// Office apps (PowerPoint / Word) push/pop transient background RICHEDIT60W contexts for the
// floating Mini-Toolbar while focus remains on the active slide/document context. Ignore
// Push/Pop events for unrelated contexts so active syllable composition is not wiped mid-word.
inline bool ShouldResetCompositionOnPushContext(
    bool hasActiveCompContext,
    bool focusTopMatchesCompContext,
    bool hasFocusTopContext,
    bool pushedMatchesFocusTop
) {
    if (hasActiveCompContext && focusTopMatchesCompContext && !pushedMatchesFocusTop) {
        return false;
    }
    return !hasFocusTopContext || pushedMatchesFocusTop;
}

inline bool ShouldResetCompositionOnPopContext(
    bool hasActiveCompContext,
    bool poppedMatchesCompContext,
    bool hasFocusTopContext,
    bool poppedMatchesFocusTop
) {
    if (hasActiveCompContext) {
        return poppedMatchesCompContext;
    }
    return !hasFocusTopContext || poppedMatchesFocusTop;
}

// Language-aware UI visibility: Vietnamese-only Quick Consonants ("Tốc gõ phụ âm nhanh":
// Initial cc/gg/qq & Final -g/-h/-k) must be hidden & non-interactive whenever typing in
// non-Vietnamese languages (EN/ES/PT/FR/DE/ID/IT).
inline bool ShouldShowVietnameseQuickConsonantsTile(uint32_t typingLanguage) {
    return typingLanguage == 0u;
}

// Preferences migration floor — never downgrade DefaultPrefsMigrationVer on secondary saves
// (e.g. SavePersistedVniPreference), otherwise user toggles like HideUnderline=OFF get overwritten.
inline constexpr uint32_t kCurrentPrefsMigrationVersion = 14u;

inline uint32_t ResolveNextPrefsMigrationVersion(uint32_t existingVersion) {
    return (existingVersion > kCurrentPrefsMigrationVersion)
        ? existingVersion
        : kCurrentPrefsMigrationVersion;
}

// Cap clipboard charset conversion input (2M UTF-16 code units = 4 MB) so giant clipboard
// blobs from external apps can never trigger OOM spikes in VieLotusSettings.exe.
inline constexpr size_t kMaxClipboardConvertWideChars = 2u * 1024u * 1024u;

inline bool IsClipboardConvertSizeSafe(size_t wideCharCount) {
    return wideCharCount > 0u && wideCharCount <= kMaxClipboardConvertWideChars;
}

// ============================================================================
// In-App Self-Updater Policy, SemVer, HTTPS Host Allowlist & SHA-256 Helpers
// ============================================================================

// Microsoft Store (MSIX) builds must use Store-managed updates (Store policy 10.2.x);
// direct Win32 Setup installs use the On-Demand In-App Self-Updater in VieLotusSettings.exe.
inline bool ShouldUseInAppSelfUpdaterOnWindows(bool isMsixPackage) {
    return !isMsixPackage;
}

inline int CompareSemVer(const char *remote, const char *local) {
    auto parseNextPart = [](const char *&p) -> int {
        if (!p || *p == '\0' || *p == '-' || *p == '+') return 0;
        if (*p == '.') ++p;
        int val = 0;
        while (*p >= '0' && *p <= '9') {
            if (val < 1000000) {
                val = val * 10 + (*p - '0');
            }
            ++p;
        }
        return val;
    };
    auto trimPrefix = [](const char *s) -> const char * {
        if (!s) return "";
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
        if (*s == 'v' || *s == 'V') ++s;
        return s;
    };
    const char *rp = trimPrefix(remote);
    const char *lp = trimPrefix(local);
    for (int i = 0; i < 4; ++i) {
        const int rv = parseNextPart(rp);
        const int lv = parseNextPart(lp);
        if (rv != lv) {
            return (rv > lv) ? 1 : -1;
        }
    }
    return 0;
}

inline bool IsSenBoardWebUrl(const char *url) {
    if (!url) {
        return false;
    }
    static constexpr const char kScheme[] = "https://";
    for (size_t i = 0; i < 8u; ++i) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        if (c != kScheme[i]) return false;
    }
    const char *hostStart = url + 8;
    const char *hostEnd = hostStart;
    while (*hostEnd != '\0' && *hostEnd != '/' && *hostEnd != '?' && *hostEnd != '#') {
        if (*hostEnd == '@' || *hostEnd == ':' || static_cast<unsigned char>(*hostEnd) <= 0x20u) {
            return false;
        }
        ++hostEnd;
    }
    const size_t hostLen = static_cast<size_t>(hostEnd - hostStart);
    static constexpr const char kSenBoardHost[] = "senboard.app";
    if (hostLen != sizeof(kSenBoardHost) - 1u) {
        return false;
    }
    for (size_t i = 0; i < hostLen; ++i) {
        char c = hostStart[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        if (c != kSenBoardHost[i]) return false;
    }
    // Reject whitespace or control characters anywhere in path/query/fragment.
    for (const char *p = hostEnd; *p != '\0'; ++p) {
        if (static_cast<unsigned char>(*p) <= 0x20u) {
            return false;
        }
    }
    return true;
}

// Rewrites any GitHub / GitHub Pages URL (such as auto-generated
// "Full Changelog: https://github.com/.../compare/..." or
// "https://stevedat.github.io/...") inside release notes to the unified
// SenBoard support URL so update dialogs never link back to GitHub.
inline size_t SanitizeReleaseNotesBuffer(
    const char *raw,
    size_t rawLen,
    char *outBuf,
    size_t outCap,
    const char *replacementUrl = "https://senboard.app/support#windows"
) {
    if (!outBuf || outCap == 0u) {
        return 0u;
    }
    if (!raw || rawLen == 0u) {
        outBuf[0] = '\0';
        return 0u;
    }
    if (!replacementUrl) {
        replacementUrl = "https://senboard.app/support#windows";
    }

    auto toLowerAscii = [](char c) -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
    };
    auto startsWithICase = [&](const char *p, const char *end, const char *lit) -> bool {
        while (*lit != '\0') {
            if (p >= end || toLowerAscii(*p) != toLowerAscii(*lit)) {
                return false;
            }
            ++p;
            ++lit;
        }
        return true;
    };
    auto isUrlStop = [](char c) -> bool {
        const unsigned char uc = static_cast<unsigned char>(c);
        return uc <= 0x20u || c == ')' || c == ']' || c == '>' || c == '<' ||
               c == '"' || c == '\'' || c == '`';
    };
    auto isTrailingPunct = [](char c) -> bool {
        return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?';
    };
    auto hostMatchesSuffix = [&](const char *hStart, const char *hEnd, const char *suffix) -> bool {
        size_t sLen = 0u;
        while (suffix[sLen] != '\0') ++sLen;
        const size_t hLen = static_cast<size_t>(hEnd - hStart);
        if (hLen < sLen) return false;
        if (hLen > sLen && hStart[hLen - sLen - 1u] != '.') return false;
        const char *tail = hEnd - sLen;
        for (size_t i = 0u; i < sLen; ++i) {
            if (toLowerAscii(tail[i]) != suffix[i]) return false;
        }
        return true;
    };
    auto isGitHubHost = [&](const char *hStart, const char *hEnd) -> bool {
        return hostMatchesSuffix(hStart, hEnd, "github.com") ||
               hostMatchesSuffix(hStart, hEnd, "github.io") ||
               hostMatchesSuffix(hStart, hEnd, "githubusercontent.com");
    };
    auto isWordCharBefore = [](const char *base, const char *pos) -> bool {
        if (pos <= base) return false;
        const char c = *(pos - 1);
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == '/';
    };

    size_t w = 0u;
    const size_t maxWrite = outCap - 1u;
    auto pushChar = [&](char c) {
        if (w < maxWrite) {
            outBuf[w++] = c;
        }
    };
    auto pushStr = [&](const char *s) {
        while (*s != '\0' && w < maxWrite) {
            outBuf[w++] = *s++;
        }
    };

    const char *const rawEnd = raw + rawLen;
    const char *p = raw;
    while (p < rawEnd && w < maxWrite) {
        size_t schemeLen = 0u;
        if (startsWithICase(p, rawEnd, "https://")) {
            schemeLen = 8u;
        } else if (startsWithICase(p, rawEnd, "http://")) {
            schemeLen = 7u;
        }
        if (schemeLen > 0u) {
            const char *hostStart = p + schemeLen;
            const char *hostEnd = hostStart;
            while (hostEnd < rawEnd && !isUrlStop(*hostEnd) &&
                   *hostEnd != '/' && *hostEnd != '?' && *hostEnd != '#' && *hostEnd != ':') {
                ++hostEnd;
            }
            if (isGitHubHost(hostStart, hostEnd)) {
                const char *urlEnd = hostEnd;
                while (urlEnd < rawEnd && !isUrlStop(*urlEnd)) {
                    ++urlEnd;
                }
                while (urlEnd > hostEnd && isTrailingPunct(*(urlEnd - 1))) {
                    --urlEnd;
                }
                pushStr(replacementUrl);
                p = urlEnd;
                continue;
            }
        } else if (!isWordCharBefore(raw, p) &&
                   (startsWithICase(p, rawEnd, "stevedat.github.io") ||
                    startsWithICase(p, rawEnd, "github.com/stevedat"))) {
            const char *urlEnd = p;
            while (urlEnd < rawEnd && !isUrlStop(*urlEnd)) {
                ++urlEnd;
            }
            while (urlEnd > p && isTrailingPunct(*(urlEnd - 1))) {
                --urlEnd;
            }
            pushStr(replacementUrl);
            p = urlEnd;
            continue;
        }
        pushChar(*p++);
    }
    outBuf[w] = '\0';
    return w;
}

inline bool IsAllowedUpdateHttpsUrl(const char *url) {
    if (!url) return false;
    // Must begin with literal "https://"
    static constexpr const char kScheme[] = "https://";
    for (size_t i = 0; i < 8u; ++i) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        if (c != kScheme[i]) return false;
    }
    const char *hostStart = url + 8;
    const char *p = hostStart;
    while (*p != '\0' && *p != '/' && *p != '?' && *p != '#' && *p != ':' && *p != '@') {
        ++p;
    }
    if (*p == '@') {
        // Reject userinfo tricks like https://senboard.app@evil.com/
        return false;
    }
    const size_t hostLen = static_cast<size_t>(p - hostStart);
    if (hostLen == 0u || hostLen > 128u) return false;

    auto eqHost = [&](const char *allowed) -> bool {
        size_t i = 0;
        for (; i < hostLen && allowed[i] != '\0'; ++i) {
            char c = hostStart[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
            if (c != allowed[i]) return false;
        }
        return (i == hostLen && allowed[i] == '\0');
    };

    return eqHost("senboard.app") ||
           eqHost("github.com") ||
           eqHost("api.github.com") ||
           eqHost("objects.githubusercontent.com") ||
           eqHost("release-assets.githubusercontent.com");
}

inline bool ExtractHexSha256(const char *raw, char outHex[65]) {
    if (!outHex) return false;
    outHex[0] = '\0';
    if (!raw) return false;
    const char *p = raw;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    // Strip optional "sha256:" prefix (case-insensitive)
    static constexpr const char kPref[] = "sha256:";
    bool hasPref = true;
    for (size_t i = 0; i < 7u; ++i) {
        char c = p[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        if (c != kPref[i]) {
            hasPref = false;
            break;
        }
    }
    if (hasPref) p += 7;

    for (size_t i = 0; i < 64u; ++i) {
        char c = p[i];
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c + ('a' - 'A'));
        const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!isHex) {
            outHex[0] = '\0';
            return false;
        }
        outHex[i] = c;
    }
    const char tail = p[64];
    if (tail != '\0' && tail != ' ' && tail != '\t' && tail != '\r' && tail != '\n') {
        outHex[0] = '\0';
        return false;
    }
    outHex[64] = '\0';
    return true;
}

inline bool ParseSha256ForAsset(const char *checksumsText, const char *assetName, char outHex[65]) {
    if (!outHex) return false;
    outHex[0] = '\0';
    if (!checksumsText || !assetName || assetName[0] == '\0') return false;

    const char *p = checksumsText;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (*p == '\0') break;
        const char *lineStart = p;
        while (*p != '\0' && *p != '\r' && *p != '\n') ++p;
        const char *lineEnd = p;
        if (*lineStart == '#') continue;

        char candHash[65]{};
        if (static_cast<size_t>(lineEnd - lineStart) < 66u) continue;
        if (!ExtractHexSha256(lineStart, candHash)) continue;

        const char *namePtr = lineStart + 64;
        while (namePtr < lineEnd && (*namePtr == ' ' || *namePtr == '\t' || *namePtr == '*')) ++namePtr;
        if (namePtr + 2 <= lineEnd && namePtr[0] == '.' && (namePtr[1] == '/' || namePtr[1] == '\\')) {
            namePtr += 2;
        }
        const char *baseStart = namePtr;
        for (const char *q = namePtr; q < lineEnd; ++q) {
            if (*q == '/' || *q == '\\') baseStart = q + 1;
        }
        const char *baseEnd = lineEnd;
        while (baseEnd > baseStart && (baseEnd[-1] == ' ' || baseEnd[-1] == '\t')) --baseEnd;

        const size_t baseLen = static_cast<size_t>(baseEnd - baseStart);
        size_t targetLen = 0;
        while (assetName[targetLen] != '\0') ++targetLen;
        if (baseLen == targetLen) {
            bool eq = true;
            for (size_t i = 0; i < targetLen; ++i) {
                if (baseStart[i] != assetName[i]) {
                    eq = false;
                    break;
                }
            }
            if (eq) {
                for (size_t i = 0; i <= 64u; ++i) outHex[i] = candHash[i];
                return true;
            }
        }
    }
    return false;
}

// ============================================================================
// Multi-Layout & CJK Hardware Keyboard Guards (Windows TSF)
// ============================================================================

inline bool IsLegacyVietnameseHkl(uintptr_t hkl) {
    return (((hkl >> 16) & 0xFFFFu) == 0x042Au);
}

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

inline bool IsLatinCapableBasePrimaryLangId(uint16_t primaryLangId) {
    switch (primaryLangId) {
        case 0x05u: case 0x06u: case 0x07u: case 0x09u: case 0x0Au: case 0x0Bu:
        case 0x0Cu: case 0x0Eu: case 0x0Fu: case 0x10u: case 0x11u: case 0x12u:
        case 0x13u: case 0x14u: case 0x15u: case 0x16u: case 0x18u: case 0x1Au:
        case 0x1Bu: case 0x1Cu: case 0x1Du: case 0x1Fu: case 0x24u: case 0x25u:
        case 0x26u: case 0x27u:
            return true;
        default:
            return false;
    }
}

inline std::string ResolveSubstituteBaseKlid(std::string_view existingPreload1) {
    const std::string norm = NormalizeKlid8HexLower(existingPreload1);
    if (norm.empty() || norm == "0000042a" || norm == "d001042a") {
        return "00000409";
    }
    const std::string low4 = norm.substr(4, 4);
    const uint16_t langId = ParseHex16(low4);
    const uint16_t primaryLangId = static_cast<uint16_t>(langId & 0x03FFu);
    if (norm[0] == 'e') {
        if (langId == 0x0411u) return "00000411";
        if (langId == 0x0412u) return "00000412";
        return "00000409";
    }
    if (!IsLatinCapableBasePrimaryLangId(primaryLangId)) {
        return "00000409";
    }
    return norm;
}

// ============================================================================
// Portable UniKey / EVKey / ibus-bamboo `.txt` Macro Table Parser & Formatter
// ============================================================================
inline std::string DecodeUniKeyMacroBytesToUtf8(std::string_view rawBytes) {
    auto appendUtf8 = [](std::string &out, uint32_t cp) {
        if (cp < 0x80u) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp < 0x10000u) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    };

    if (rawBytes.size() >= 2 &&
        ((static_cast<unsigned char>(rawBytes[0]) == 0xFFu && static_cast<unsigned char>(rawBytes[1]) == 0xFEu) ||
         (static_cast<unsigned char>(rawBytes[0]) == 0xFEu && static_cast<unsigned char>(rawBytes[1]) == 0xFFu))) {
        const bool isLe = (static_cast<unsigned char>(rawBytes[0]) == 0xFFu);
        std::string utf8;
        utf8.reserve(rawBytes.size());
        size_t pos = 2;
        while (pos + 1 < rawBytes.size()) {
            const uint8_t b0 = static_cast<unsigned char>(rawBytes[pos]);
            const uint8_t b1 = static_cast<unsigned char>(rawBytes[pos + 1]);
            const uint16_t u1 = isLe ? static_cast<uint16_t>(b0 | (b1 << 8)) : static_cast<uint16_t>((b0 << 8) | b1);
            pos += 2;
            uint32_t cp = u1;
            if (u1 >= 0xD800u && u1 <= 0xDBFFu && pos + 1 < rawBytes.size()) {
                const uint8_t c0 = static_cast<unsigned char>(rawBytes[pos]);
                const uint8_t c1 = static_cast<unsigned char>(rawBytes[pos + 1]);
                const uint16_t u2 = isLe ? static_cast<uint16_t>(c0 | (c1 << 8)) : static_cast<uint16_t>((c0 << 8) | c1);
                if (u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                    cp = 0x10000u + ((static_cast<uint32_t>(u1 - 0xD800u) << 10) | static_cast<uint32_t>(u2 - 0xDC00u));
                    pos += 2;
                }
            }
            appendUtf8(utf8, cp);
        }
        return utf8;
    }

    if (rawBytes.size() >= 3 &&
        static_cast<unsigned char>(rawBytes[0]) == 0xEFu &&
        static_cast<unsigned char>(rawBytes[1]) == 0xBBu &&
        static_cast<unsigned char>(rawBytes[2]) == 0xBFu) {
        return std::string(rawBytes.substr(3));
    }
    return std::string(rawBytes);
}

inline size_t ParseUniKeyMacroText(
    std::string_view rawBytes,
    std::map<std::string, std::string> &outMacros
) {
    const std::string utf8 = DecodeUniKeyMacroBytesToUtf8(rawBytes);
    auto trimWs = [](std::string_view sv) -> std::string_view {
        size_t s = 0;
        while (s < sv.size() && (sv[s] == ' ' || sv[s] == '\t' || sv[s] == '\r' || sv[s] == '\n')) ++s;
        size_t e = sv.size();
        while (e > s && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) --e;
        return sv.substr(s, e - s);
    };

    size_t imported = 0;
    size_t pos = 0;
    while (pos <= utf8.size()) {
        size_t nl = utf8.find('\n', pos);
        if (nl == std::string::npos) nl = utf8.size();
        std::string_view line = trimWs(std::string_view(utf8).substr(pos, nl - pos));
        pos = (nl == utf8.size()) ? (utf8.size() + 1) : (nl + 1);

        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }
        size_t sep = std::string_view::npos;
        for (char c : { ':', '=', '\t' }) {
            const size_t idx = line.find(c);
            if (idx != std::string_view::npos && idx > 0 && (sep == std::string_view::npos || idx < sep)) {
                sep = idx;
            }
        }
        if (sep == std::string_view::npos) continue;

        std::string_view rawKey = trimWs(line.substr(0, sep));
        std::string_view rawVal = trimWs(line.substr(sep + 1));
        if (rawKey.empty() || rawVal.empty()) continue;

        std::string lowerKey;
        lowerKey.reserve(rawKey.size());
        for (char ch : rawKey) {
            if (ch >= 'A' && ch <= 'Z') {
                lowerKey.push_back(static_cast<char>(ch - 'A' + 'a'));
            } else {
                lowerKey.push_back(ch);
            }
        }
        outMacros[lowerKey] = std::string(rawVal);
        ++imported;
    }
    return imported;
}

inline std::string FormatUniKeyMacroText(const std::map<std::string, std::string> &macros) {
    std::string out = "#DO NOT DELETE THIS LINE*** version=1 ***\r\n";
    for (const auto &kv : macros) {
        if (!kv.first.empty() && !kv.second.empty()) {
            out += kv.first;
            out.push_back(':');
            out += kv.second;
            out += "\r\n";
        }
    }
    return out;
}

} // namespace vielotus_tsf_guard
