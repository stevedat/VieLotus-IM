/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <cstdint>
#include <string>

struct VieLotusWindowsPrefs {
    bool isVni{false};
    bool vietnameseEnabled{true};
    bool smartBilingual{false};
    bool modernOrthography{true};
    bool senFlex{false};
    bool macroEnabled{true};
    bool developerMode{false};
    bool quickTelex{false};
    bool extendedTelexW{false};
    bool relaxedCoda{false};
    bool autoBypassRemoteApps{false};
    bool startWithWindows{true};
    uint32_t uiLanguage{0};          // 0=Auto, 1=vi, 2=en, 3=es, 4=pt, 5=fr, 6=de, 7=id, 8=it, 9=zh-hans, 10=zh-hant, 11=ja, 12=ko, 13=th, 14=ar, 15=ru
    uint32_t typingLanguage{0};      // 0=VI, 1=EN, 2=ES, 3=PT, 4=FR, 5=DE, 6=ID, 7=IT
    uint32_t enabledLanguagesMask{0x03u}; // Bitmask 0..7 (default VI+EN)
    bool latinAutoAccent{true};
    bool hideUnderline{true};
    uint32_t toggleHotkeyMode{0};     // 0=Ctrl+Space, 1=Disabled, 2=Ctrl+Shift+L, 3=Alt+Shift+Space, 4=Ctrl+Shift+Space
    bool perAppLanguageMemory{false}; // Remember typing language per host .exe
    uint32_t conflictPolicy{0};       // 0=Warn, 1=AutoYield, 2=Ignore (competing hook IMEs like UniKey/EVKey)
};

inline uint32_t NormalizeToggleHotkeyMode(uint32_t mode) {
    return (mode <= 4u) ? mode : 0u;
}

inline uint32_t NormalizeTypingLanguage(uint32_t langId) {
    return (langId <= 7u) ? langId : 0u;
}

inline uint32_t NormalizeEnabledLanguagesMask(uint32_t mask) {
    const uint32_t clipped = mask & 0xFFu;
    return (clipped != 0u) ? clipped : 0x03u;
}

inline uint32_t CycleNextEnabledLanguage(uint32_t currentLangId, uint32_t mask) {
    const uint32_t safeMask = NormalizeEnabledLanguagesMask(mask);
    const uint32_t cur = NormalizeTypingLanguage(currentLangId);
    for (uint32_t offset = 1u; offset <= 8u; ++offset) {
        const uint32_t cand = (cur + offset) & 7u;
        if ((safeMask & (1u << cand)) != 0u) {
            return cand;
        }
    }
    return cur;
}

inline constexpr UINT kWmVieLotusActivateProfiles = WM_USER + 100;
inline constexpr UINT kWmVieLotusShowSettings     = WM_USER + 101;
inline constexpr UINT kWmVieLotusSyncPrefs        = WM_USER + 102;
inline constexpr UINT kWmVieLotusQuitTray         = WM_USER + 199;
inline constexpr UINT kWmVieLotusTrayCallback     = WM_USER + 200;

inline constexpr const wchar_t *kSettingsWndClassName = L"VieLotusBentoSettingsWndClass";
inline constexpr const wchar_t *kFeedbackWndClassName = L"VieLotusFeedbackDialogWndClass";

inline constexpr const wchar_t *kVieLotusPrefsSubKey = L"Software\\VieLotusIM";
inline constexpr const wchar_t *kVieLotusPrefsAppBypassSubKey = L"Software\\VieLotusIM\\AppBypass";
inline constexpr const wchar_t *kVieLotusPrefsAppLanguageSubKey = L"Software\\VieLotusIM\\AppLanguage";

// LayoutOrTip strings for input.dll!InstallLayoutOrTip (042A Vietnamese ONLY — never pollute 0409 English)
inline constexpr const wchar_t *kTipTelexLayoutString =
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DE}{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}";
inline constexpr const wchar_t *kTipVniLayoutString =
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DE}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}";

void EnsurePrefsRegistryAppContainerReadable();
bool LoadPersistedVniPreference(bool &outIsVni);
bool SavePersistedVniPreference(bool isVni);
bool ConsumeSettingsVniOverride(bool &outIsVni);
void LoadVieLotusPrefs(VieLotusWindowsPrefs &outPrefs);
void SaveVieLotusPrefs(const VieLotusWindowsPrefs &prefs, bool fromSettingsApp = false);
bool LoadPerAppBypassPreference(const wchar_t *exeName, bool &outBypass);
void SavePerAppBypassPreference(const wchar_t *exeName, bool bypass, bool bumpSettingsRevision = false);
void ClearPerAppBypassPreference(const wchar_t *exeName, bool bumpSettingsRevision = true);
bool LoadPerAppLanguagePreference(const wchar_t *exeName, uint32_t &outLang);
void SavePerAppLanguagePreference(const wchar_t *exeName, uint32_t lang);
bool LoadProcessLocalTypingLanguage(uint32_t &outLang);
void StoreProcessLocalTypingLanguage(uint32_t lang);
void ClearProcessLocalTypingLanguage();
void BumpSettingsRevision();
uint32_t GetLocalPrefsRevision();
uint32_t LoadSettingsRevision();
uint32_t LoadInputMethodRevision();
uint32_t LoadUiLanguagePref();

std::wstring GetSettingsWakePipeName();
bool TryWakeSettingsViaNamedPipe(DWORD waitMs = 50);
void NotifySettingsWindowInputMethodChanged(bool isVni);
