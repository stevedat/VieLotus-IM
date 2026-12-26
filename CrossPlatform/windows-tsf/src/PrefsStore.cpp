// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#include "PrefsStore.h"
#include "TsfGameGuardLogic.h"
#include <aclapi.h>
#include <sddl.h>
#include <atomic>
#include <cstring>

namespace {

const WCHAR c_szPrefsInputMethodVal[]      = L"InputMethod";
const WCHAR c_szPrefsVnEnabledVal[]        = L"VietnameseEnabled";
const WCHAR c_szPrefsSmartBilingualVal[]   = L"SmartBilingual";
const WCHAR c_szPrefsModernOrthoVal[]      = L"ModernOrthography";
const WCHAR c_szPrefsGrammarProfileVal[]   = L"SenFlexProfile";
const WCHAR c_szPrefsMacroEnabledVal[]     = L"MacroEnabled";
const WCHAR c_szPrefsDeveloperModeVal[]    = L"DeveloperMode";
const WCHAR c_szPrefsQuickTelexVal[]       = L"QuickTelex";
const WCHAR c_szPrefsExtendedTelexWVal[]   = L"ExtendedTelexW";
const WCHAR c_szPrefsRelaxedCodaVal[]      = L"RelaxedCoda";
const WCHAR c_szPrefsAutoBypassRemoteVal[] = L"AutoBypassRemoteApps";
const WCHAR c_szPrefsStartWithWindowsVal[] = L"StartWithWindows";
const WCHAR c_szPrefsUiLanguageVal[]       = L"UiLanguage";
const WCHAR c_szPrefsTypingLanguageVal[]   = L"TypingLanguage";
const WCHAR c_szPrefsEnabledLanguagesVal[] = L"EnabledLanguagesMask";
const WCHAR c_szPrefsLatinAutoAccentVal[]  = L"LatinAutoAccent";
const WCHAR c_szPrefsHideUnderlineVal[]    = L"HideUnderline";
const WCHAR c_szPrefsToggleHotkeyModeVal[] = L"ToggleHotkeyMode";
const WCHAR c_szPrefsPerAppLanguageVal[]   = L"PerAppLanguageMemory";
const WCHAR c_szPrefsConflictPolicyVal[]   = L"ConflictPolicy";
const WCHAR c_szPrefsDefaultMigrationVal[] = L"DefaultPrefsMigrationVer";
const WCHAR c_szPrefsUpdatedBySettingsVal[] = L"PrefsUpdatedBySettings";
const WCHAR c_szPrefsSettingsRevisionVal[] = L"SettingsRevision";
const WCHAR c_szPrefsInputMethodRevisionVal[] = L"InputMethodRevision";

std::atomic<uint32_t> g_localPrefsRevision{1};
std::atomic<uint32_t> g_processLocalTypingLanguage{0xFFFFFFFFu};
std::atomic<bool> g_prefsAppContainerAclEnsured{false};

bool GrantAppContainerReadOnRegSubKey(LPCWSTR subKeyPath) {
    if (!subKeyPath || subKeyPath[0] == L'\0') return false;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            subKeyPath,
            0,
            KEY_READ | READ_CONTROL | WRITE_DAC,
            &hKey
        ) != ERROR_SUCCESS || !hKey) {
        return false;
    }

    PSID sidAllApps = nullptr;
    PSID sidRestrictedApps = nullptr;
    BOOL ok1 = ConvertStringSidToSidW(L"S-1-15-2-1", &sidAllApps);
    BOOL ok2 = ConvertStringSidToSidW(L"S-1-15-2-2", &sidRestrictedApps);

    EXPLICIT_ACCESSW ea[2] = {};
    ULONG count = 0;
    auto addSid = [&](PSID sid) {
        if (!sid) return;
        EXPLICIT_ACCESSW &entry = ea[count++];
        entry.grfAccessPermissions = KEY_READ;
        entry.grfAccessMode = GRANT_ACCESS;
        entry.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entry.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
        entry.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);
    };
    if (ok1) addSid(sidAllApps);
    if (ok2) addSid(sidRestrictedApps);

    bool succeeded = false;
    if (count > 0) {
        PACL oldDacl = nullptr;
        PSECURITY_DESCRIPTOR pSD = nullptr;
        DWORD status = GetSecurityInfo(
            hKey,
            SE_REGISTRY_KEY,
            DACL_SECURITY_INFORMATION,
            nullptr,
            nullptr,
            &oldDacl,
            nullptr,
            &pSD
        );
        if (status == ERROR_SUCCESS) {
            PACL newDacl = nullptr;
            status = SetEntriesInAclW(count, ea, oldDacl, &newDacl);
            if (status == ERROR_SUCCESS && newDacl) {
                status = SetSecurityInfo(
                    hKey,
                    SE_REGISTRY_KEY,
                    DACL_SECURITY_INFORMATION,
                    nullptr,
                    nullptr,
                    newDacl,
                    nullptr
                );
                succeeded = (status == ERROR_SUCCESS);
                LocalFree(newDacl);
            }
            if (pSD) LocalFree(pSD);
        }
    }

    if (sidAllApps) LocalFree(sidAllApps);
    if (sidRestrictedApps) LocalFree(sidRestrictedApps);
    RegCloseKey(hKey);
    return succeeded;
}

bool ReadRegDword(HKEY hKey, LPCWSTR valName, DWORD &outVal) {
    DWORD cbData = sizeof(outVal);
    DWORD dwType = 0;
    LSTATUS st = RegQueryValueExW(
        hKey,
        valName,
        nullptr,
        &dwType,
        reinterpret_cast<LPBYTE>(&outVal),
        &cbData
    );
    return (st == ERROR_SUCCESS && dwType == REG_DWORD);
}

void WriteRegDword(HKEY hKey, LPCWSTR valName, DWORD val) {
    RegSetValueExW(
        hKey,
        valName,
        0,
        REG_DWORD,
        reinterpret_cast<const BYTE *>(&val),
        sizeof(val)
    );
}

void EnsureDefaultPrefsInitializedOnce() {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hKey,
            nullptr
        ) != ERROR_SUCCESS || !hKey) {
        return;
    }

    DWORD migVer = 0;
    if (!ReadRegDword(hKey, c_szPrefsDefaultMigrationVal, migVer) || migVer < 11u) {
        // One-time v2.0.2-r11 baseline initialization:
        // Default = Telex (InputMethod=0) and Dau truoc am OFF (SenFlexProfile=0).
        WriteRegDword(hKey, c_szPrefsDefaultMigrationVal, 11u);
        WriteRegDword(hKey, c_szPrefsInputMethodVal, 0u);
        WriteRegDword(hKey, c_szPrefsGrammarProfileVal, 0u);

        DWORD dummy = 0;
        if (!ReadRegDword(hKey, c_szPrefsVnEnabledVal, dummy)) {
            WriteRegDword(hKey, c_szPrefsVnEnabledVal, 1u);
        }
        if (!ReadRegDword(hKey, c_szPrefsSmartBilingualVal, dummy)) {
            WriteRegDword(hKey, c_szPrefsSmartBilingualVal, 0u);
        }
        if (!ReadRegDword(hKey, c_szPrefsModernOrthoVal, dummy)) {
            WriteRegDword(hKey, c_szPrefsModernOrthoVal, 1u);
        }
        if (!ReadRegDword(hKey, c_szPrefsMacroEnabledVal, dummy)) {
            WriteRegDword(hKey, c_szPrefsMacroEnabledVal, 1u);
        }
        if (!ReadRegDword(hKey, c_szPrefsStartWithWindowsVal, dummy)) {
            WriteRegDword(hKey, c_szPrefsStartWithWindowsVal, 1u);
        }
    }
    if (!ReadRegDword(hKey, c_szPrefsDefaultMigrationVal, migVer) || migVer < 12u) {
        // One-time v2.0.9+ zero-background-process migration:
        // Disable legacy System Tray autostart cleanly while preserving all user typing preferences.
        WriteRegDword(hKey, c_szPrefsDefaultMigrationVal, 12u);
        WriteRegDword(hKey, c_szPrefsStartWithWindowsVal, 0u);
    }
    if (!ReadRegDword(hKey, c_szPrefsDefaultMigrationVal, migVer) || migVer < 13u) {
        // One-time v2.0.10+ Pure TSF auto-start migration:
        // Default StartWithWindows to ON (Auto, Pure TSF login profile, zero background tray daemon).
        WriteRegDword(hKey, c_szPrefsDefaultMigrationVal, 13u);
        WriteRegDword(hKey, c_szPrefsStartWithWindowsVal, 1u);
    }
    if (!ReadRegDword(hKey, c_szPrefsDefaultMigrationVal, migVer) ||
        migVer < vielotus_tsf_guard::kCurrentPrefsMigrationVersion) {
        // One-time v2.0.11+ zero-underline default migration:
        // Default HideUnderline to ON (Direct Mode on normal apps + TF_LS_NONE on mandatory-composition hosts).
        WriteRegDword(hKey, c_szPrefsDefaultMigrationVal, vielotus_tsf_guard::kCurrentPrefsMigrationVersion);
        WriteRegDword(hKey, c_szPrefsHideUnderlineVal, 1u);
    }

    RegCloseKey(hKey);
    EnsurePrefsRegistryAppContainerReadable();
}

} // namespace

void EnsurePrefsRegistryAppContainerReadable() {
    if (g_prefsAppContainerAclEnsured.load(std::memory_order_relaxed)) {
        return;
    }
    if (GrantAppContainerReadOnRegSubKey(kVieLotusPrefsSubKey)) {
        GrantAppContainerReadOnRegSubKey(kVieLotusPrefsAppBypassSubKey);
        GrantAppContainerReadOnRegSubKey(kVieLotusPrefsAppLanguageSubKey);
        g_prefsAppContainerAclEnsured.store(true, std::memory_order_relaxed);
    }
}

uint32_t GetLocalPrefsRevision() {
    return g_localPrefsRevision.load(std::memory_order_relaxed);
}

uint32_t LoadSettingsRevision() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return 0u;
    }
    DWORD dwVal = 0;
    const bool ok = ReadRegDword(hKey, c_szPrefsSettingsRevisionVal, dwVal);
    RegCloseKey(hKey);
    return ok ? static_cast<uint32_t>(dwVal) : 0u;
}

uint32_t LoadInputMethodRevision() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return 0u;
    }
    DWORD dwVal = 0;
    const bool ok = ReadRegDword(hKey, c_szPrefsInputMethodRevisionVal, dwVal);
    RegCloseKey(hKey);
    return ok ? static_cast<uint32_t>(dwVal) : 0u;
}

uint32_t LoadUiLanguagePref() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return 0u;
    }
    DWORD dwVal = 0;
    const bool ok = ReadRegDword(hKey, c_szPrefsUiLanguageVal, dwVal);
    RegCloseKey(hKey);
    return (ok && dwVal <= 8u) ? static_cast<uint32_t>(dwVal) : 0u;
}

bool LoadPersistedVniPreference(bool &outIsVni) {
    EnsureDefaultPrefsInitializedOnce();
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return false;
    }
    DWORD dwVal = 0;
    bool ok = ReadRegDword(hKey, c_szPrefsInputMethodVal, dwVal);
    RegCloseKey(hKey);
    if (ok) {
        outIsVni = (dwVal == 1);
    }
    return ok;
}

bool SavePersistedVniPreference(bool isVni) {
    bool startWithWindowsEnabled = true;
    bool savedInputMethod = false;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hKey,
            nullptr
        ) == ERROR_SUCCESS && hKey) {
        DWORD startWithWinVal = 1u;
        if (ReadRegDword(hKey, c_szPrefsStartWithWindowsVal, startWithWinVal)) {
            startWithWindowsEnabled = (startWithWinVal != 0u);
        }
        DWORD existingMigVer = 0u;
        ReadRegDword(hKey, c_szPrefsDefaultMigrationVal, existingMigVer);
        WriteRegDword(
            hKey,
            c_szPrefsDefaultMigrationVal,
            vielotus_tsf_guard::ResolveNextPrefsMigrationVersion(static_cast<uint32_t>(existingMigVer))
        );
        const DWORD imVal = isVni ? 1u : 0u;
        savedInputMethod = (RegSetValueExW(
            hKey,
            c_szPrefsInputMethodVal,
            0,
            REG_DWORD,
            reinterpret_cast<const BYTE *>(&imVal),
            sizeof(imVal)
        ) == ERROR_SUCCESS);
        if (savedInputMethod) {
            DWORD curImRev = 0;
            ReadRegDword(hKey, c_szPrefsInputMethodRevisionVal, curImRev);
            DWORD nextImRev = (curImRev == 0xFFFFFFFFu) ? 1u : (curImRev + 1u);
            WriteRegDword(hKey, c_szPrefsInputMethodRevisionVal, nextImRev);
            WriteRegDword(hKey, c_szPrefsUpdatedBySettingsVal, 0u);
        }
        RegCloseKey(hKey);
    }

    if (!savedInputMethod) {
        return false;
    }

    // Keep Windows User Profile InputMethodOverride (when StartWithWindows is ON) synced to the single SenBoard profile
    LPCWSTR preferredTipString = kTipTelexLayoutString;
    if (startWithWindowsEnabled) {
        HKEY hUserProfile = nullptr;
        if (RegOpenKeyExW(
                HKEY_CURRENT_USER,
                L"Control Panel\\International\\User Profile",
                0,
                KEY_SET_VALUE,
                &hUserProfile
            ) == ERROR_SUCCESS && hUserProfile) {
            RegSetValueExW(
                hUserProfile,
                L"InputMethodOverride",
                0,
                REG_SZ,
                reinterpret_cast<const BYTE *>(preferredTipString),
                static_cast<DWORD>((wcslen(preferredTipString) + 1) * sizeof(WCHAR))
            );
            RegCloseKey(hUserProfile);
        }
    }
    HKEY hViKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Control Panel\\International\\User Profile\\vi-VN",
            0,
            KEY_SET_VALUE,
            &hViKey
        ) == ERROR_SUCCESS && hViKey) {
        RegDeleteValueW(hViKey, kTipVniLayoutString);
        WriteRegDword(hViKey, kTipTelexLayoutString, 1u);
        RegCloseKey(hViKey);
    }

    g_localPrefsRevision.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool ConsumeSettingsVniOverride(bool &outIsVni) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsSubKey,
            0,
            KEY_READ | KEY_WRITE,
            &hKey
        ) != ERROR_SUCCESS || !hKey) {
        return false;
    }
    DWORD updated = 0;
    bool hasOverride = ReadRegDword(hKey, c_szPrefsUpdatedBySettingsVal, updated) && (updated != 0);
    if (hasOverride) {
        WriteRegDword(hKey, c_szPrefsUpdatedBySettingsVal, 0u);
        DWORD curImRev = 0;
        ReadRegDword(hKey, c_szPrefsInputMethodRevisionVal, curImRev);
        DWORD nextImRev = (curImRev == 0xFFFFFFFFu) ? 1u : (curImRev + 1u);
        WriteRegDword(hKey, c_szPrefsInputMethodRevisionVal, nextImRev);
        DWORD dwVal = 0;
        if (ReadRegDword(hKey, c_szPrefsInputMethodVal, dwVal)) {
            outIsVni = (dwVal == 1);
        }
    }
    RegCloseKey(hKey);
    return hasOverride;
}

void LoadVieLotusPrefs(VieLotusWindowsPrefs &outPrefs) {
    EnsureDefaultPrefsInitializedOnce();
    outPrefs = VieLotusWindowsPrefs{};
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return;
    }
    DWORD dwVal = 0;
    if (ReadRegDword(hKey, c_szPrefsInputMethodVal, dwVal)) {
        outPrefs.isVni = (dwVal == 1);
    }
    if (ReadRegDword(hKey, c_szPrefsVnEnabledVal, dwVal)) {
        outPrefs.vietnameseEnabled = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsSmartBilingualVal, dwVal)) {
        outPrefs.smartBilingual = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsModernOrthoVal, dwVal)) {
        outPrefs.modernOrthography = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsGrammarProfileVal, dwVal)) {
        outPrefs.senFlex = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsMacroEnabledVal, dwVal)) {
        outPrefs.macroEnabled = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsDeveloperModeVal, dwVal)) {
        outPrefs.developerMode = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsQuickTelexVal, dwVal)) {
        outPrefs.quickTelex = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsExtendedTelexWVal, dwVal)) {
        outPrefs.extendedTelexW = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsRelaxedCodaVal, dwVal)) {
        outPrefs.relaxedCoda = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsAutoBypassRemoteVal, dwVal)) {
        outPrefs.autoBypassRemoteApps = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsStartWithWindowsVal, dwVal)) {
        outPrefs.startWithWindows = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsUiLanguageVal, dwVal)) {
        outPrefs.uiLanguage = (dwVal <= 15u) ? static_cast<uint32_t>(dwVal) : 0u;
    }
    bool hasTypingLang = ReadRegDword(hKey, c_szPrefsTypingLanguageVal, dwVal);
    if (hasTypingLang) {
        outPrefs.typingLanguage = NormalizeTypingLanguage(static_cast<uint32_t>(dwVal));
    } else {
        outPrefs.typingLanguage = outPrefs.vietnameseEnabled ? 0u : 1u;
    }
    if (ReadRegDword(hKey, c_szPrefsEnabledLanguagesVal, dwVal)) {
        outPrefs.enabledLanguagesMask = NormalizeEnabledLanguagesMask(static_cast<uint32_t>(dwVal));
    }
    outPrefs.enabledLanguagesMask |= (1u << outPrefs.typingLanguage);
    if (ReadRegDword(hKey, c_szPrefsLatinAutoAccentVal, dwVal)) {
        outPrefs.latinAutoAccent = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsHideUnderlineVal, dwVal)) {
        outPrefs.hideUnderline = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsToggleHotkeyModeVal, dwVal)) {
        outPrefs.toggleHotkeyMode = NormalizeToggleHotkeyMode(static_cast<uint32_t>(dwVal));
    }
    if (ReadRegDword(hKey, c_szPrefsPerAppLanguageVal, dwVal)) {
        outPrefs.perAppLanguageMemory = (dwVal != 0);
    }
    if (ReadRegDword(hKey, c_szPrefsConflictPolicyVal, dwVal)) {
        outPrefs.conflictPolicy = vielotus_tsf_guard::NormalizeConflictPolicy(static_cast<uint32_t>(dwVal));
    }
    outPrefs.vietnameseEnabled = (outPrefs.typingLanguage == 0u);
    RegCloseKey(hKey);
}

void SaveVieLotusPrefs(const VieLotusWindowsPrefs &prefs, bool fromSettingsApp) {
    VieLotusWindowsPrefs normalized = prefs;
    if (fromSettingsApp || prefs.typingLanguage <= 7u) {
        normalized.typingLanguage = NormalizeTypingLanguage(prefs.typingLanguage);
    }
    if (!prefs.vietnameseEnabled && normalized.typingLanguage == 0u && !fromSettingsApp) {
        normalized.typingLanguage = 1u;
    }
    normalized.vietnameseEnabled = (normalized.typingLanguage == 0u);
    normalized.enabledLanguagesMask = NormalizeEnabledLanguagesMask(prefs.enabledLanguagesMask) | (1u << normalized.typingLanguage);
    normalized.uiLanguage = (prefs.uiLanguage <= 15u) ? prefs.uiLanguage : 0u;
    normalized.toggleHotkeyMode = NormalizeToggleHotkeyMode(prefs.toggleHotkeyMode);
    normalized.conflictPolicy = vielotus_tsf_guard::NormalizeConflictPolicy(prefs.conflictPolicy);

    bool inputMethodChanged = false;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hKey,
            nullptr
        ) == ERROR_SUCCESS && hKey) {
        DWORD prevInputMethod = 0;
        const bool hadPrevInputMethod = ReadRegDword(hKey, c_szPrefsInputMethodVal, prevInputMethod);
        inputMethodChanged = !hadPrevInputMethod || ((prevInputMethod == 1u) != normalized.isVni);

        DWORD prevVnEnabled = 1u;
        const bool hadPrevVnEnabled = ReadRegDword(hKey, c_szPrefsVnEnabledVal, prevVnEnabled);
        DWORD prevTypingLang = 0u;
        const bool hadPrevTypingLang = ReadRegDword(hKey, c_szPrefsTypingLanguageVal, prevTypingLang);
        const bool vnModeChanged = !hadPrevVnEnabled ||
                                   ((prevVnEnabled != 0u) != normalized.vietnameseEnabled) ||
                                   !hadPrevTypingLang ||
                                   (prevTypingLang != normalized.typingLanguage);

        DWORD existingMigVer = 0u;
        ReadRegDword(hKey, c_szPrefsDefaultMigrationVal, existingMigVer);
        WriteRegDword(
            hKey,
            c_szPrefsDefaultMigrationVal,
            vielotus_tsf_guard::ResolveNextPrefsMigrationVersion(static_cast<uint32_t>(existingMigVer))
        );
        WriteRegDword(hKey, c_szPrefsInputMethodVal, normalized.isVni ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsVnEnabledVal, normalized.vietnameseEnabled ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsSmartBilingualVal, normalized.smartBilingual ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsModernOrthoVal, normalized.modernOrthography ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsGrammarProfileVal, normalized.senFlex ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsMacroEnabledVal, normalized.macroEnabled ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsDeveloperModeVal, normalized.developerMode ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsQuickTelexVal, normalized.quickTelex ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsExtendedTelexWVal, normalized.extendedTelexW ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsRelaxedCodaVal, normalized.relaxedCoda ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsAutoBypassRemoteVal, normalized.autoBypassRemoteApps ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsStartWithWindowsVal, normalized.startWithWindows ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsUiLanguageVal, normalized.uiLanguage);
        WriteRegDword(hKey, c_szPrefsTypingLanguageVal, normalized.typingLanguage);
        WriteRegDword(hKey, c_szPrefsEnabledLanguagesVal, normalized.enabledLanguagesMask);
        WriteRegDword(hKey, c_szPrefsLatinAutoAccentVal, normalized.latinAutoAccent ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsHideUnderlineVal, normalized.hideUnderline ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsToggleHotkeyModeVal, normalized.toggleHotkeyMode);
        WriteRegDword(hKey, c_szPrefsPerAppLanguageVal, normalized.perAppLanguageMemory ? 1u : 0u);
        WriteRegDword(hKey, c_szPrefsConflictPolicyVal, normalized.conflictPolicy);
        if (vielotus_tsf_guard::ShouldBumpSettingsRevisionOnSave(fromSettingsApp, vnModeChanged)) {
            DWORD curRev = 0;
            ReadRegDword(hKey, c_szPrefsSettingsRevisionVal, curRev);
            DWORD nextRev = (curRev == 0xFFFFFFFFu) ? 1u : (curRev + 1u);
            WriteRegDword(hKey, c_szPrefsSettingsRevisionVal, nextRev);
        }
        RegCloseKey(hKey);
        EnsurePrefsRegistryAppContainerReadable();
    }
    if (fromSettingsApp || inputMethodChanged) {
        SavePersistedVniPreference(normalized.isVni);
    } else {
        g_localPrefsRevision.fetch_add(1, std::memory_order_relaxed);
    }
}

bool LoadPerAppBypassPreference(const wchar_t *exeName, bool &outBypass) {
    if (!exeName || exeName[0] == L'\0') return false;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsAppBypassSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return false;
    }
    DWORD dwVal = 0;
    bool ok = ReadRegDword(hKey, exeName, dwVal);
    RegCloseKey(hKey);
    if (ok) {
        outBypass = (dwVal != 0);
    }
    return ok;
}

void BumpSettingsRevision() {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hKey,
            nullptr
        ) == ERROR_SUCCESS && hKey) {
        DWORD curRev = 0;
        ReadRegDword(hKey, c_szPrefsSettingsRevisionVal, curRev);
        DWORD nextRev = (curRev == 0xFFFFFFFFu) ? 1u : (curRev + 1u);
        WriteRegDword(hKey, c_szPrefsSettingsRevisionVal, nextRev);
        RegCloseKey(hKey);
    }
    g_localPrefsRevision.fetch_add(1, std::memory_order_relaxed);
}

void SavePerAppBypassPreference(const wchar_t *exeName, bool bypass, bool bumpSettingsRevision) {
    if (!exeName || exeName[0] == L'\0') return;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsAppBypassSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hKey,
            nullptr
        ) == ERROR_SUCCESS && hKey) {
        DWORD existingVal = 0;
        const bool alreadyPresent = ReadRegDword(hKey, exeName, existingVal);
        bool allowWrite = alreadyPresent;
        if (!allowWrite) {
            DWORD valueCount = 0;
            if (RegQueryInfoKeyW(
                    hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                    &valueCount, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                allowWrite = (valueCount < 128u);
            }
        }
        if (allowWrite) {
            WriteRegDword(hKey, exeName, bypass ? 1u : 0u);
        }
        RegCloseKey(hKey);
    }
    if (bumpSettingsRevision) {
        BumpSettingsRevision();
    } else {
        g_localPrefsRevision.fetch_add(1, std::memory_order_relaxed);
    }
}

void ClearPerAppBypassPreference(const wchar_t *exeName, bool bumpSettingsRevision) {
    if (!exeName || exeName[0] == L'\0') return;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsAppBypassSubKey,
            0,
            KEY_SET_VALUE,
            &hKey
        ) == ERROR_SUCCESS && hKey) {
        RegDeleteValueW(hKey, exeName);
        RegCloseKey(hKey);
    }
    if (bumpSettingsRevision) {
        BumpSettingsRevision();
    } else {
        g_localPrefsRevision.fetch_add(1, std::memory_order_relaxed);
    }
}

bool LoadPerAppLanguagePreference(const wchar_t *exeName, uint32_t &outLang) {
    if (!exeName || exeName[0] == L'\0') return false;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsAppLanguageSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return false;
    }
    DWORD dwVal = 0;
    const bool ok = ReadRegDword(hKey, exeName, dwVal);
    RegCloseKey(hKey);
    if (ok && dwVal <= 7u) {
        outLang = static_cast<uint32_t>(dwVal);
        return true;
    }
    return false;
}

void SavePerAppLanguagePreference(const wchar_t *exeName, uint32_t lang) {
    if (!exeName || exeName[0] == L'\0') return;
    const uint32_t normLang = NormalizeTypingLanguage(lang);
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            kVieLotusPrefsAppLanguageSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hKey,
            nullptr
        ) == ERROR_SUCCESS && hKey) {
        DWORD existingVal = 0;
        const bool alreadyPresent = ReadRegDword(hKey, exeName, existingVal);
        bool allowWrite = alreadyPresent;
        if (!allowWrite) {
            DWORD valueCount = 0;
            if (RegQueryInfoKeyW(
                    hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                    &valueCount, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                allowWrite = (valueCount < 128u);
            }
        }
        if (allowWrite) {
            WriteRegDword(hKey, exeName, normLang);
        }
        RegCloseKey(hKey);
        GrantAppContainerReadOnRegSubKey(kVieLotusPrefsAppLanguageSubKey);
    }
}

bool LoadProcessLocalTypingLanguage(uint32_t &outLang) {
    const uint32_t val = g_processLocalTypingLanguage.load(std::memory_order_acquire);
    if (val <= 7u) {
        outLang = val;
        return true;
    }
    return false;
}

void StoreProcessLocalTypingLanguage(uint32_t lang) {
    const uint32_t normLang = NormalizeTypingLanguage(lang);
    g_processLocalTypingLanguage.store(normLang, std::memory_order_release);
    g_localPrefsRevision.fetch_add(1u, std::memory_order_release);
}

void ClearProcessLocalTypingLanguage() {
    const uint32_t prev = g_processLocalTypingLanguage.exchange(0xFFFFFFFFu, std::memory_order_acq_rel);
    if (prev <= 7u) {
        g_localPrefsRevision.fetch_add(1u, std::memory_order_release);
    }
}

std::wstring GetSettingsWakePipeName() {
    DWORD sessionId = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &sessionId)) {
        sessionId = 0;
    }
    return L"\\\\.\\pipe\\VieLotusIM_Settings_S" + std::to_wstring(static_cast<unsigned long>(sessionId));
}

static bool TrySendSettingsPipeCommand(const char cmd[4], DWORD waitMs) {
    const std::wstring pipeName = GetSettingsWakePipeName();
    const DWORD desiredAccess = FILE_WRITE_DATA | SYNCHRONIZE;
    HANDLE hPipe = CreateFileW(
        pipeName.c_str(),
        desiredAccess,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );
    if (hPipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY) {
        if (WaitNamedPipeW(pipeName.c_str(), waitMs)) {
            hPipe = CreateFileW(
                pipeName.c_str(),
                desiredAccess,
                0,
                nullptr,
                OPEN_EXISTING,
                0,
                nullptr
            );
        }
    }
    if (hPipe == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    const BOOL ok = WriteFile(hPipe, cmd, 4u, &written, nullptr);
    CloseHandle(hPipe);
    return (ok != FALSE) && (written == 4u);
}

bool TryWakeSettingsViaNamedPipe(DWORD waitMs) {
    static const char kCmdShow[4] = {'S', 'H', 'O', 'W'};
    return TrySendSettingsPipeCommand(kCmdShow, waitMs);
}

void NotifySettingsWindowInputMethodChanged(bool isVni) {
    const WPARAM hint = isVni
        ? static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintTipVni)
        : static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintTipTelex);
    HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
    if (hExisting && IsWindow(hExisting)) {
        if (PostMessageW(hExisting, kWmVieLotusSyncPrefs, hint, 0)) {
            return;
        }
    }
    // Fallback for AppContainer / UIPI-isolated hosts (Windows 11 Notepad, Edge, Search, Store)
    // where FindWindowW returns NULL or PostMessageW is filtered by UIPI.
    // When VieLotusSettings.exe is not running, CreateFileW fails in microseconds with ERROR_FILE_NOT_FOUND.
    static const char kCmdTelex[4] = {'V', 'N', 'I', '0'};
    static const char kCmdVni[4]   = {'V', 'N', 'I', '1'};
    TrySendSettingsPipeCommand(isVni ? kCmdVni : kCmdTelex, 15);
}
