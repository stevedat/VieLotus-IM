// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#include "Register.h"
#include "BrokerContract.h"
#include "TsfGameGuardLogic.h"
#include <sddl.h>
#include <strsafe.h>
#include <string>
#include <vector>

#define CLSID_STRLEN 38
#define VI_LANGID 0x042A    // Vietnamese (Vietnam)
#define EN_US_LANGID 0x0409 // English (United States)

#ifndef ILOT_UNINSTALL
#define ILOT_UNINSTALL 0x00000001
#endif

#ifndef SDLOT_APPLYTOCURRENTTHREAD
#define SDLOT_APPLYTOCURRENTTHREAD 0x00000002
#endif

#ifndef TF_PROFILETYPE_INPUTPROCESSOR
#define TF_PROFILETYPE_INPUTPROCESSOR 1
#endif

#ifndef TF_IPPMF_FORPROCESS
#define TF_IPPMF_FORPROCESS 0x10000000
#endif
#ifndef TF_IPPMF_FORSESSION
#define TF_IPPMF_FORSESSION 0x20000000
#endif
#ifndef TF_IPPMF_ENABLEPROFILE
#define TF_IPPMF_ENABLEPROFILE 0x00000002
#endif
#ifndef TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE
#define TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE 0x00000004
#endif

// Explicit Unicode escapes guarantee zero CP1252 mojibake regardless of compiler source charset flags
static const WCHAR c_szSubKeyPrefix[] = L"CLSID\\";
static const WCHAR c_szInprocServer32[] = L"InprocServer32";
static const WCHAR c_szThreadingModel[] = L"ThreadingModel";
static const WCHAR c_szApartment[] = L"Apartment";
static const WCHAR c_szDesc[] = L"SenBoard Text Input Processor";
static const WCHAR c_szProfileDesc[] = L"SenBoard";

// Legacy LayoutOrTip strings (98DC, 98DD, retired dual-profile VNI 8E2A7B45, 0409 English duplicates, and raw 042A layouts)
static const LPCWSTR kLegacyLayoutOrTipStringsToUninstall[] = {
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DC}{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}",
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DC}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}",
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DD}{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}",
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DD}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}",
    L"042A:{C7B08E9D-4762-4C97-8B1F-522197A598DE}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}",
    L"0409:{C7B08E9D-4762-4C97-8B1F-522197A598DC}{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}",
    L"0409:{C7B08E9D-4762-4C97-8B1F-522197A598DC}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}",
    L"0409:{C7B08E9D-4762-4C97-8B1F-522197A598DD}{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}",
    L"0409:{C7B08E9D-4762-4C97-8B1F-522197A598DD}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}",
    L"0409:{C7B08E9D-4762-4C97-8B1F-522197A598DE}{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}",
    L"0409:{C7B08E9D-4762-4C97-8B1F-522197A598DE}{8E2A7B45-5A1F-4B82-9B7C-123456789ABC}",
    L"042A:00000409",
    L"042A:0000042A"
};

// Windows 8/10/11 mandatory TSF capability categories for UWP, WinUI 3, Edge, Notepad, Search, and System Tray
static const GUID kCategoriesToRegister[] = {
    // GUID_TFCAT_TIP_KEYBOARD: {34745C63-B2F0-4784-8B67-5E12C8701A31}
    { 0x34745c63, 0xb2f0, 0x4784, { 0x8b, 0x67, 0x5e, 0x12, 0xc8, 0x70, 0x1a, 0x31 } },
    // GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT: {13A016DF-560B-46CD-947A-4C3AF1E0E35D}
    { 0x13a016df, 0x560b, 0x46cd, { 0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d } },
    // GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT: {25504FB4-7BAB-4BC1-9C69-CF81890F0EF5}
    { 0x25504fb4, 0x7bab, 0x4bc1, { 0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5 } },
    // GUID_TFCAT_TIPCAP_UIELEMENTENABLED: {49D2F9CE-1F5E-11D7-A6D3-00065B84435C}
    { 0x49d2f9ce, 0x1f5e, 0x11d7, { 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c } },
    // GUID_TFCAT_TIPCAP_SECUREMODE: {49D2F9CF-1F5E-11D7-A6D3-00065B84435C}
    { 0x49d2f9cf, 0x1f5e, 0x11d7, { 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c } },
    // GUID_TFCAT_TIPCAP_COMLESS: {364215D9-75BC-11D7-A6EF-00065B84435C}
    { 0x364215d9, 0x75bc, 0x11d7, { 0xa6, 0xef, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c } },
    // GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER: {046B8C80-1647-40F7-9B21-B93B81AABC1B}
    { 0x046b8c80, 0x1647, 0x40f7, { 0x9b, 0x21, 0xb9, 0x3b, 0x81, 0xaa, 0xbc, 0x1b } }
};

static BOOL CLSIDToString(REFGUID refGUID, WCHAR *pszString) {
    return StringFromGUID2(refGUID, pszString, CLSID_STRLEN + 1) != 0;
}

static void WriteRegDwordLocal(HKEY hKey, LPCWSTR valName, DWORD val) {
    RegSetValueExW(hKey, valName, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&val), sizeof(val));
}

static std::wstring ReadExistingPreload1Klid() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Keyboard Layout\\Preload", 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return L"";
    }
    WCHAR buf[32] = {0};
    DWORD cb = sizeof(buf);
    DWORD type = 0;
    std::wstring out;
    if (RegQueryValueExW(hKey, L"1", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &cb) == ERROR_SUCCESS &&
        type == REG_SZ) {
        buf[31] = L'\0';
        out = buf;
    }
    RegCloseKey(hKey);
    return out;
}

static std::string WideAsciiToLowerString(const std::wstring &ws) {
    std::string out;
    out.reserve(ws.size());
    for (wchar_t ch : ws) {
        if (ch >= L'A' && ch <= L'Z') {
            out.push_back(static_cast<char>(ch - L'A' + L'a'));
        } else if (ch <= 127) {
            out.push_back(static_cast<char>(ch));
        } else {
            return "";
        }
    }
    return out;
}

static std::wstring ResolveUserSubstituteKlidW() {
    const std::string resolvedAscii = vielotus_tsf_guard::ResolveSubstituteBaseKlid(
        WideAsciiToLowerString(ReadExistingPreload1Klid())
    );
    return std::wstring(resolvedAscii.begin(), resolvedAscii.end());
}

static HKL ResolveUserSubstituteHklForVi() {
    const std::wstring klidW = ResolveUserSubstituteKlidW();
    HKL hklLoaded = LoadKeyboardLayoutW(klidW.c_str(), KLF_NOTELLSHELL);
    if (hklLoaded) {
        const uintptr_t devWord = (reinterpret_cast<uintptr_t>(hklLoaded) >> 16) & 0xFFFFu;
        if (devWord != 0u && devWord != 0x042Au) {
            return reinterpret_cast<HKL>((devWord << 16) | static_cast<uintptr_t>(VI_LANGID));
        }
    }
    return reinterpret_cast<HKL>(static_cast<ULONG_PTR>(0x0409042A));
}

static bool RegisterComServerForView(const WCHAR *szCLSID, const WCHAR *dllPath, REGSAM wow64View) {
    WCHAR szKey[MAX_PATH];
    StringCchPrintfW(szKey, MAX_PATH, L"SOFTWARE\\Classes\\%s%s", c_szSubKeyPrefix, szCLSID);

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_LOCAL_MACHINE,
            szKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE | wow64View,
            nullptr,
            &hKey,
            nullptr
        ) != ERROR_SUCCESS) {
        return false;
    }

    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE *>(c_szDesc), static_cast<DWORD>(wcslen(c_szDesc) + 1) * sizeof(WCHAR));
    RegCloseKey(hKey);

    StringCchPrintfW(szKey, MAX_PATH, L"SOFTWARE\\Classes\\%s%s\\%s", c_szSubKeyPrefix, szCLSID, c_szInprocServer32);
    HKEY hInprocKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_LOCAL_MACHINE,
            szKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE | wow64View,
            nullptr,
            &hInprocKey,
            nullptr
        ) == ERROR_SUCCESS) {
        RegSetValueExW(hInprocKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE *>(dllPath), static_cast<DWORD>(wcslen(dllPath) + 1) * sizeof(WCHAR));
        RegSetValueExW(hInprocKey, c_szThreadingModel, 0, REG_SZ, reinterpret_cast<const BYTE *>(c_szApartment), static_cast<DWORD>(wcslen(c_szApartment) + 1) * sizeof(WCHAR));
        RegCloseKey(hInprocKey);
    }

    return true;
}

static void WriteSddlSecurityDescriptorRegValue(HKEY hKey, LPCWSTR valueName, LPCWSTR sddl) {
    if (!hKey || !valueName || !sddl) return;
    PSECURITY_DESCRIPTOR pSd = nullptr;
    ULONG sdSize = 0;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &pSd, &sdSize) &&
        pSd != nullptr && sdSize > 0) {
        RegSetValueExW(
            hKey,
            valueName,
            0,
            REG_BINARY,
            reinterpret_cast<const BYTE *>(pSd),
            static_cast<DWORD>(sdSize)
        );
    }
    if (pSd) {
        LocalFree(pSd);
    }
}

static void RegisterSettingsBrokerComServer(const std::wstring &settingsExePath) {
    if (settingsExePath.empty()) return;
    const DWORD attrs = GetFileAttributesW(settingsExePath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return;
    }

    const std::wstring localServerCmd = L"\"" + settingsExePath + L"\" --com-server";
    WCHAR szClsidKey[MAX_PATH] = {};
    WCHAR szLocalServerKey[MAX_PATH] = {};
    WCHAR szAppIdKey[MAX_PATH] = {};
    StringCchPrintfW(szClsidKey, MAX_PATH, L"SOFTWARE\\Classes\\CLSID\\%s", vielotus_broker::kClsidSenBoardSettingsBrokerStr);
    StringCchPrintfW(szLocalServerKey, MAX_PATH, L"SOFTWARE\\Classes\\CLSID\\%s\\LocalServer32", vielotus_broker::kClsidSenBoardSettingsBrokerStr);
    StringCchPrintfW(szAppIdKey, MAX_PATH, L"SOFTWARE\\Classes\\AppID\\%s", vielotus_broker::kClsidSenBoardSettingsBrokerStr);
    static const WCHAR kAppIdExeKey[] = L"SOFTWARE\\Classes\\AppID\\VieLotusSettings.exe";

    for (REGSAM view : { static_cast<REGSAM>(KEY_WOW64_64KEY), static_cast<REGSAM>(KEY_WOW64_32KEY) }) {
        HKEY hClsid = nullptr;
        if (RegCreateKeyExW(
                HKEY_LOCAL_MACHINE, szClsidKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                KEY_WRITE | view, nullptr, &hClsid, nullptr) == ERROR_SUCCESS && hClsid) {
            RegSetValueExW(
                hClsid, nullptr, 0, REG_SZ,
                reinterpret_cast<const BYTE *>(vielotus_broker::kSenBoardBrokerDesc),
                static_cast<DWORD>((wcslen(vielotus_broker::kSenBoardBrokerDesc) + 1) * sizeof(WCHAR))
            );
            RegSetValueExW(
                hClsid, L"AppID", 0, REG_SZ,
                reinterpret_cast<const BYTE *>(vielotus_broker::kClsidSenBoardSettingsBrokerStr),
                static_cast<DWORD>((wcslen(vielotus_broker::kClsidSenBoardSettingsBrokerStr) + 1) * sizeof(WCHAR))
            );
            RegCloseKey(hClsid);
        }

        HKEY hLocal = nullptr;
        if (RegCreateKeyExW(
                HKEY_LOCAL_MACHINE, szLocalServerKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                KEY_WRITE | view, nullptr, &hLocal, nullptr) == ERROR_SUCCESS && hLocal) {
            RegSetValueExW(
                hLocal, nullptr, 0, REG_SZ,
                reinterpret_cast<const BYTE *>(localServerCmd.c_str()),
                static_cast<DWORD>((localServerCmd.size() + 1) * sizeof(WCHAR))
            );
            RegCloseKey(hLocal);
        }

        HKEY hAppId = nullptr;
        if (RegCreateKeyExW(
                HKEY_LOCAL_MACHINE, szAppIdKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                KEY_WRITE | view, nullptr, &hAppId, nullptr) == ERROR_SUCCESS && hAppId) {
            RegSetValueExW(
                hAppId, nullptr, 0, REG_SZ,
                reinterpret_cast<const BYTE *>(vielotus_broker::kSenBoardBrokerDesc),
                static_cast<DWORD>((wcslen(vielotus_broker::kSenBoardBrokerDesc) + 1) * sizeof(WCHAR))
            );
            WriteSddlSecurityDescriptorRegValue(hAppId, L"LaunchPermission", vielotus_broker::kSenBoardBrokerLaunchSddl);
            WriteSddlSecurityDescriptorRegValue(hAppId, L"AccessPermission", vielotus_broker::kSenBoardBrokerAccessSddl);
            RegCloseKey(hAppId);
        }

        HKEY hAppIdExe = nullptr;
        if (RegCreateKeyExW(
                HKEY_LOCAL_MACHINE, kAppIdExeKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                KEY_WRITE | view, nullptr, &hAppIdExe, nullptr) == ERROR_SUCCESS && hAppIdExe) {
            RegSetValueExW(
                hAppIdExe, L"AppID", 0, REG_SZ,
                reinterpret_cast<const BYTE *>(vielotus_broker::kClsidSenBoardSettingsBrokerStr),
                static_cast<DWORD>((wcslen(vielotus_broker::kClsidSenBoardSettingsBrokerStr) + 1) * sizeof(WCHAR))
            );
            RegCloseKey(hAppIdExe);
        }
    }
}

static void UnregisterSettingsBrokerComServer() {
    WCHAR szClsidKey[MAX_PATH] = {};
    WCHAR szLocalServerKey[MAX_PATH] = {};
    WCHAR szAppIdKey[MAX_PATH] = {};
    StringCchPrintfW(szClsidKey, MAX_PATH, L"SOFTWARE\\Classes\\CLSID\\%s", vielotus_broker::kClsidSenBoardSettingsBrokerStr);
    StringCchPrintfW(szLocalServerKey, MAX_PATH, L"SOFTWARE\\Classes\\CLSID\\%s\\LocalServer32", vielotus_broker::kClsidSenBoardSettingsBrokerStr);
    StringCchPrintfW(szAppIdKey, MAX_PATH, L"SOFTWARE\\Classes\\AppID\\%s", vielotus_broker::kClsidSenBoardSettingsBrokerStr);
    static const WCHAR kAppIdExeKey[] = L"SOFTWARE\\Classes\\AppID\\VieLotusSettings.exe";

    for (REGSAM view : { static_cast<REGSAM>(KEY_WOW64_64KEY), static_cast<REGSAM>(KEY_WOW64_32KEY) }) {
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, szLocalServerKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, szClsidKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, szAppIdKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kAppIdExeKey, view, 0);
    }
}

HRESULT RegisterServer() {
    WCHAR szCLSID[CLSID_STRLEN + 1];
    if (!CLSIDToString(CLSID_VieLotusTIP, szCLSID)) {
        return E_FAIL;
    }

    WCHAR szFilePath[MAX_PATH] = {0};
    if (GetModuleFileNameW(g_hInst, szFilePath, MAX_PATH) == 0) {
        return E_FAIL;
    }

#if defined(_WIN64)
    if (!RegisterComServerForView(szCLSID, szFilePath, KEY_WOW64_64KEY)) {
        return E_FAIL;
    }
    // Also register the sibling 32-bit (x86) TIP DLL under WOW6432Node so 32-bit apps
    // (e.g. 32-bit Zalo PC, Steam, legacy Win32 apps) can load VieLotusTIP32.dll in-process.
    // Note: HKLM\SOFTWARE\Microsoft\CTF\TIP is a WOW64 Shared registry key on Windows,
    // so only SOFTWARE\Classes\CLSID\{CLSID} needs separate 64-bit and 32-bit views.
    std::wstring dllDir(szFilePath);
    size_t slashPos = dllDir.find_last_of(L"\\/");
    if (slashPos != std::wstring::npos) {
        const std::wstring baseDir = dllDir.substr(0, slashPos + 1);
        const std::wstring dll32Path = baseDir + L"VieLotusTIP32.dll";
        DWORD attrs32 = GetFileAttributesW(dll32Path.c_str());
        if (attrs32 != INVALID_FILE_ATTRIBUTES && !(attrs32 & FILE_ATTRIBUTE_DIRECTORY)) {
            RegisterComServerForView(szCLSID, dll32Path.c_str(), KEY_WOW64_32KEY);
        }
        RegisterSettingsBrokerComServer(baseDir + L"VieLotusSettings.exe");
    }
#else
    if (!RegisterComServerForView(szCLSID, szFilePath, KEY_WOW64_32KEY)) {
        return E_FAIL;
    }
    std::wstring dllDir(szFilePath);
    size_t slashPos = dllDir.find_last_of(L"\\/");
    if (slashPos != std::wstring::npos) {
        RegisterSettingsBrokerComServer(dllDir.substr(0, slashPos + 1) + L"VieLotusSettings.exe");
    }
#endif

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    RegisterCategories();
    RegisterProfiles();
    ActivateUserProfiles();
    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }

    return S_OK;
}

HRESULT UnregisterServer() {
    WCHAR szCLSID[CLSID_STRLEN + 1];
    if (!CLSIDToString(CLSID_VieLotusTIP, szCLSID)) {
        return E_FAIL;
    }

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    DeactivateUserProfiles();
    UnregisterCategories();
    UnregisterProfiles();
    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }

    WCHAR szInprocKey[MAX_PATH];
    WCHAR szRootKey[MAX_PATH];
    StringCchPrintfW(szInprocKey, MAX_PATH, L"SOFTWARE\\Classes\\%s%s\\%s", c_szSubKeyPrefix, szCLSID, c_szInprocServer32);
    StringCchPrintfW(szRootKey, MAX_PATH, L"SOFTWARE\\Classes\\%s%s", c_szSubKeyPrefix, szCLSID);
    for (REGSAM view : { static_cast<REGSAM>(KEY_WOW64_64KEY), static_cast<REGSAM>(KEY_WOW64_32KEY) }) {
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, szInprocKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, szRootKey, view, 0);
    }
    UnregisterSettingsBrokerComServer();

    return S_OK;
}

static void CleanupLegacyClsid98DC() {
    HMODULE hInputDll = LoadLibraryExW(L"input.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (hInputDll) {
        using PFN_InstallLayoutOrTip = BOOL(WINAPI *)(LPCWSTR psz, DWORD dwFlags);
        using PFN_InstallLayoutOrTipUserReg = BOOL(WINAPI *)(LPCWSTR pszUserReg, LPCWSTR pszSystemReg, LPCWSTR pszSoftwareReg, LPCWSTR psz, DWORD dwFlags);
        FARPROC rawUserReg = GetProcAddress(hInputDll, "InstallLayoutOrTipUserReg");
        auto pfnUserReg = reinterpret_cast<PFN_InstallLayoutOrTipUserReg>(reinterpret_cast<void *>(rawUserReg));
        if (pfnUserReg) {
            for (LPCWSTR tip : kLegacyLayoutOrTipStringsToUninstall) {
                pfnUserReg(nullptr, nullptr, nullptr, tip, ILOT_UNINSTALL);
            }
        }
        FARPROC rawInstall = GetProcAddress(hInputDll, "InstallLayoutOrTip");
        auto pfnInstall = reinterpret_cast<PFN_InstallLayoutOrTip>(reinterpret_cast<void *>(rawInstall));
        if (pfnInstall) {
            for (LPCWSTR tip : kLegacyLayoutOrTipStringsToUninstall) {
                pfnInstall(tip, ILOT_UNINSTALL);
            }
        }
        FreeLibrary(hInputDll);
    }

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const GUID kLegacyClsids[] = { CLSID_VieLotusTIP_Legacy, CLSID_VieLotusTIP_Legacy2 };
    const LANGID kLangs[] = { VI_LANGID, EN_US_LANGID };

    ITfInputProcessorProfiles *pProfiles = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void **>(&pProfiles))) && pProfiles) {
        ITfInputProcessorProfileMgr *pProfileMgr = nullptr;
        if (SUCCEEDED(pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&pProfileMgr))) && pProfileMgr) {
            for (const GUID &legClsid : kLegacyClsids) {
                for (LANGID lid : kLangs) {
                    pProfileMgr->UnregisterProfile(legClsid, lid, GUID_VieLotusProfile, 0);
                    pProfileMgr->UnregisterProfile(legClsid, lid, GUID_VieLotusProfileVNI, 0);
                }
            }
            pProfileMgr->Release();
        }
        for (const GUID &legClsid : kLegacyClsids) {
            pProfiles->Unregister(legClsid);
        }
        pProfiles->Release();
    }

    ITfCategoryMgr *pCategoryMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, reinterpret_cast<void **>(&pCategoryMgr))) && pCategoryMgr) {
        for (const GUID &legClsid : kLegacyClsids) {
            for (const auto &cat : kCategoriesToRegister) {
                pCategoryMgr->UnregisterCategory(legClsid, cat, legClsid);
            }
        }
        pCategoryMgr->Release();
    }

    // Remove legacy 0409 (English) profiles and retired dual-profile VNI GUID from current CLSID
    ITfInputProcessorProfiles *pCurProfiles = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void **>(&pCurProfiles))) && pCurProfiles) {
        ITfInputProcessorProfileMgr *pCurMgr = nullptr;
        if (SUCCEEDED(pCurProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&pCurMgr))) && pCurMgr) {
            pCurMgr->UnregisterProfile(CLSID_VieLotusTIP, EN_US_LANGID, GUID_VieLotusProfile, 0);
            pCurMgr->UnregisterProfile(CLSID_VieLotusTIP, EN_US_LANGID, GUID_VieLotusProfileVNI, 0);
            pCurMgr->UnregisterProfile(CLSID_VieLotusTIP, VI_LANGID, GUID_VieLotusProfileVNI, 0);
            pCurMgr->Release();
        }
        pCurProfiles->Release();
    }

    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }

    for (REGSAM view : { static_cast<REGSAM>(KEY_WOW64_64KEY), static_cast<REGSAM>(KEY_WOW64_32KEY) }) {
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DC}\\InprocServer32", view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DC}", view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DD}\\InprocServer32", view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DD}", view, 0);
    }
}

HRESULT RegisterProfiles() {
    CleanupLegacyClsid98DC();

    WCHAR szFilePath[MAX_PATH] = {0};
    GetModuleFileNameW(g_hInst, szFilePath, MAX_PATH);
    ULONG cchFile = static_cast<ULONG>(wcslen(szFilePath));

    ITfInputProcessorProfiles *pProfiles = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void **>(&pProfiles));
    if (SUCCEEDED(hr) && pProfiles) {
        hr = pProfiles->Register(CLSID_VieLotusTIP);
        if (SUCCEEDED(hr)) {
            pProfiles->AddLanguageProfile(
                CLSID_VieLotusTIP,
                VI_LANGID,
                GUID_VieLotusProfile,
                c_szProfileDesc,
                static_cast<ULONG>(wcslen(c_szProfileDesc)),
                szFilePath,
                cchFile,
                0
            );
            pProfiles->EnableLanguageProfile(CLSID_VieLotusTIP, VI_LANGID, GUID_VieLotusProfile, TRUE);
            pProfiles->EnableLanguageProfileByDefault(CLSID_VieLotusTIP, VI_LANGID, GUID_VieLotusProfile, TRUE);
        }

        ITfInputProcessorProfileMgr *pProfileMgr = nullptr;
        if (SUCCEEDED(pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&pProfileMgr))) && pProfileMgr) {
            HKL hklSubstitute = ResolveUserSubstituteHklForVi();
            pProfileMgr->UnregisterProfile(CLSID_VieLotusTIP, VI_LANGID, GUID_VieLotusProfileVNI, 0);
            pProfileMgr->UnregisterProfile(CLSID_VieLotusTIP, EN_US_LANGID, GUID_VieLotusProfileVNI, 0);
            pProfileMgr->RegisterProfile(
                CLSID_VieLotusTIP,
                VI_LANGID,
                GUID_VieLotusProfile,
                c_szProfileDesc,
                static_cast<ULONG>(wcslen(c_szProfileDesc)),
                szFilePath,
                cchFile,
                0,
                hklSubstitute,
                0,
                TRUE,
                0
            );
            pProfileMgr->Release();
        }

        pProfiles->Release();
    }
    return hr;
}

static void EnsureVietnameseUserProfileLanguage() {
    LPCWSTR preferredTipString = kTipTelexLayoutString;

    HKEY hUserProfile = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Control Panel\\International\\User Profile",
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hUserProfile,
            nullptr
        ) == ERROR_SUCCESS && hUserProfile) {
        DWORD dwType = 0;
        DWORD cbData = 0;
        std::vector<std::wstring> otherLangs;

        if (RegQueryValueExW(hUserProfile, L"Languages", nullptr, &dwType, nullptr, &cbData) == ERROR_SUCCESS &&
            (dwType == REG_MULTI_SZ || dwType == REG_SZ) && cbData >= sizeof(WCHAR)) {
            std::vector<WCHAR> buf((cbData / sizeof(WCHAR)) + 2, L'\0');
            if (RegQueryValueExW(hUserProfile, L"Languages", nullptr, &dwType, reinterpret_cast<LPBYTE>(buf.data()), &cbData) == ERROR_SUCCESS) {
                const WCHAR *p = buf.data();
                const WCHAR *end = buf.data() + (cbData / sizeof(WCHAR));
                while (p < end && *p != L'\0') {
                    std::wstring entry(p);
                    if (!entry.empty()) {
                        if (_wcsicmp(entry.c_str(), L"vi-VN") != 0 && _wcsicmp(entry.c_str(), L"vi") != 0) {
                            otherLangs.push_back(entry);
                        }
                    }
                    p += entry.size() + 1;
                }
            }
        }

        // Put vi-VN FIRST so Windows 10/11 defaults all newly opened and existing app windows to Vietnamese (Sen Việt)
        std::vector<std::wstring> langs;
        langs.push_back(L"vi-VN");
        if (otherLangs.empty()) {
            langs.push_back(L"en-US");
        } else {
            for (const auto &s : otherLangs) {
                langs.push_back(s);
            }
        }
        std::vector<WCHAR> multiSz;
        for (const auto &s : langs) {
            multiSz.insert(multiSz.end(), s.begin(), s.end());
            multiSz.push_back(L'\0');
        }
        multiSz.push_back(L'\0');
        RegSetValueExW(
            hUserProfile,
            L"Languages",
            0,
            REG_MULTI_SZ,
            reinterpret_cast<const BYTE *>(multiSz.data()),
            static_cast<DWORD>(multiSz.size() * sizeof(WCHAR))
        );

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

    HKEY hViKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Control Panel\\International\\User Profile\\vi-VN",
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hViKey,
            nullptr
        ) == ERROR_SUCCESS && hViKey) {
        DWORD dwType = 0;
        DWORD cbData = 0;
        if (RegQueryValueExW(hViKey, L"CachedLanguageName", nullptr, &dwType, nullptr, &cbData) != ERROR_SUCCESS) {
            static const WCHAR kCachedName[] = L"@Winlangdb.dll,-1481";
            RegSetValueExW(
                hViKey,
                L"CachedLanguageName",
                0,
                REG_SZ,
                reinterpret_cast<const BYTE *>(kCachedName),
                static_cast<DWORD>(sizeof(kCachedName))
            );
        }
        WriteRegDwordLocal(hViKey, L"TransientLangId", VI_LANGID);
        RegDeleteValueW(hViKey, L"042A:00000409");
        RegDeleteValueW(hViKey, L"042a:00000409");
        RegDeleteValueW(hViKey, L"042A:0000042A");
        RegDeleteValueW(hViKey, L"042a:0000042a");
        for (LPCWSTR tip : kLegacyLayoutOrTipStringsToUninstall) {
            RegDeleteValueW(hViKey, tip);
        }
        WriteRegDwordLocal(hViKey, kTipTelexLayoutString, 1u);
        RegCloseKey(hViKey);
    }

    HKEY hEnKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Control Panel\\International\\User Profile\\en-US",
            0,
            KEY_SET_VALUE,
            &hEnKey
        ) == ERROR_SUCCESS && hEnKey) {
        for (LPCWSTR tip : kLegacyLayoutOrTipStringsToUninstall) {
            RegDeleteValueW(hEnKey, tip);
        }
        RegCloseKey(hEnKey);
    }

    const std::wstring existingPreload1 = ReadExistingPreload1Klid();
    const std::string existingPreload1Ascii = WideAsciiToLowerString(existingPreload1);
    const std::string subKlidAscii = vielotus_tsf_guard::ResolveSubstituteBaseKlid(existingPreload1Ascii);
    const std::wstring subKlidW(subKlidAscii.begin(), subKlidAscii.end());
    const DWORD subKlidBytes = static_cast<DWORD>((subKlidW.size() + 1) * sizeof(WCHAR));

    HKEY hSubKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Keyboard Layout\\Substitutes",
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE,
            nullptr,
            &hSubKey,
            nullptr
        ) == ERROR_SUCCESS && hSubKey) {
        RegSetValueExW(hSubKey, L"0000042a", 0, REG_SZ, reinterpret_cast<const BYTE *>(subKlidW.c_str()), subKlidBytes);
        RegSetValueExW(hSubKey, L"d001042a", 0, REG_SZ, reinterpret_cast<const BYTE *>(subKlidW.c_str()), subKlidBytes);
        RegCloseKey(hSubKey);
    }

    HKEY hPreloadKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Keyboard Layout\\Preload",
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            nullptr,
            &hPreloadKey,
            nullptr
        ) == ERROR_SUCCESS && hPreloadKey) {
        std::wstring effectivePreload1 = existingPreload1;
        if (!vielotus_tsf_guard::ShouldPreserveExistingPreload1(existingPreload1Ascii)) {
            effectivePreload1 = subKlidW;
            RegSetValueExW(hPreloadKey, L"1", 0, REG_SZ, reinterpret_cast<const BYTE *>(subKlidW.c_str()), subKlidBytes);
        }
        WCHAR preload2[32] = {0};
        DWORD cb2 = sizeof(preload2);
        if (RegQueryValueExW(hPreloadKey, L"2", nullptr, nullptr, reinterpret_cast<LPBYTE>(preload2), &cb2) == ERROR_SUCCESS) {
            if (_wcsicmp(preload2, L"0000042a") == 0 ||
                (!effectivePreload1.empty() && _wcsicmp(preload2, effectivePreload1.c_str()) == 0)) {
                RegDeleteValueW(hPreloadKey, L"2");
            }
        }
        RegCloseKey(hPreloadKey);
    }
}

HRESULT ActivateUserProfiles(bool forceLangListSync) {
    CleanupLegacyClsid98DC();

    const GUID &preferredGuid = GUID_VieLotusProfile;
    LPCWSTR preferredTipString = kTipTelexLayoutString;

    (void)forceLangListSync;
    EnsurePrefsRegistryAppContainerReadable();
    EnsureVietnameseUserProfileLanguage();

    HMODULE hInputDll = LoadLibraryExW(L"input.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (hInputDll) {
        using PFN_InstallLayoutOrTip = BOOL(WINAPI *)(LPCWSTR psz, DWORD dwFlags);
        using PFN_InstallLayoutOrTipUserReg = BOOL(WINAPI *)(LPCWSTR pszUserReg, LPCWSTR pszSystemReg, LPCWSTR pszSoftwareReg, LPCWSTR psz, DWORD dwFlags);
        using PFN_SetDefaultLayoutOrTip = BOOL(WINAPI *)(LPCWSTR psz, DWORD dwFlags);
        FARPROC rawUserReg = GetProcAddress(hInputDll, "InstallLayoutOrTipUserReg");
        auto pfnInstallLayoutOrTipUserReg = reinterpret_cast<PFN_InstallLayoutOrTipUserReg>(reinterpret_cast<void *>(rawUserReg));
        if (pfnInstallLayoutOrTipUserReg) {
            for (LPCWSTR tip : kLegacyLayoutOrTipStringsToUninstall) {
                pfnInstallLayoutOrTipUserReg(nullptr, nullptr, nullptr, tip, ILOT_UNINSTALL);
            }
            pfnInstallLayoutOrTipUserReg(nullptr, nullptr, nullptr, preferredTipString, 0);
        }
        FARPROC rawInstall = GetProcAddress(hInputDll, "InstallLayoutOrTip");
        auto pfnInstallLayoutOrTip = reinterpret_cast<PFN_InstallLayoutOrTip>(reinterpret_cast<void *>(rawInstall));
        if (pfnInstallLayoutOrTip) {
            for (LPCWSTR tip : kLegacyLayoutOrTipStringsToUninstall) {
                pfnInstallLayoutOrTip(tip, ILOT_UNINSTALL);
            }
            pfnInstallLayoutOrTip(preferredTipString, 0);
        }
        FARPROC rawSetDef = GetProcAddress(hInputDll, "SetDefaultLayoutOrTip");
        auto pfnSetDefaultLayoutOrTip = reinterpret_cast<PFN_SetDefaultLayoutOrTip>(reinterpret_cast<void *>(rawSetDef));
        if (pfnSetDefaultLayoutOrTip) {
            pfnSetDefaultLayoutOrTip(preferredTipString, 0);
            pfnSetDefaultLayoutOrTip(preferredTipString, SDLOT_APPLYTOCURRENTTHREAD);
        }
        FreeLibrary(hInputDll);
    }

    // Re-assert User Profile vi-VN & InputMethodOverride after input.dll ILOT_UNINSTALL sweeps
    // so Windows 10/11 reliably restores SenBoard as the active input method across reboots.
    EnsureVietnameseUserProfileLanguage();

    HKL hklViUs = LoadKeyboardLayoutW(L"0000042a", KLF_SUBSTITUTE_OK | KLF_ACTIVATE | KLF_SETFORPROCESS);
    if (!hklViUs) {
        hklViUs = ResolveUserSubstituteHklForVi();
    }

    ITfInputProcessorProfiles *pProfiles = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void **>(&pProfiles));
    if (SUCCEEDED(hr) && pProfiles) {
        ITfInputProcessorProfileMgr *pProfileMgr = nullptr;
        pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&pProfileMgr));

        pProfiles->EnableLanguageProfile(CLSID_VieLotusTIP, VI_LANGID, GUID_VieLotusProfileVNI, FALSE);
        pProfiles->EnableLanguageProfileByDefault(CLSID_VieLotusTIP, VI_LANGID, GUID_VieLotusProfileVNI, FALSE);
        pProfiles->EnableLanguageProfile(CLSID_VieLotusTIP, VI_LANGID, preferredGuid, TRUE);
        pProfiles->EnableLanguageProfileByDefault(CLSID_VieLotusTIP, VI_LANGID, preferredGuid, TRUE);
        pProfiles->SetDefaultLanguageProfile(VI_LANGID, CLSID_VieLotusTIP, preferredGuid);
        pProfiles->ChangeCurrentLanguage(VI_LANGID);
        pProfiles->ActivateLanguageProfile(CLSID_VieLotusTIP, VI_LANGID, preferredGuid);

        if (pProfileMgr) {
            pProfileMgr->ActivateProfile(
                TF_PROFILETYPE_INPUTPROCESSOR,
                VI_LANGID,
                CLSID_VieLotusTIP,
                preferredGuid,
                nullptr,
                TF_IPPMF_FORPROCESS | TF_IPPMF_ENABLEPROFILE | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE
            );
            pProfileMgr->ActivateProfile(
                TF_PROFILETYPE_INPUTPROCESSOR,
                VI_LANGID,
                CLSID_VieLotusTIP,
                preferredGuid,
                nullptr,
                TF_IPPMF_FORSESSION | TF_IPPMF_ENABLEPROFILE | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE
            );
            pProfileMgr->Release();
        }
        pProfiles->Release();
    }

    if (hklViUs) {
        ActivateKeyboardLayout(hklViUs, KLF_SETFORPROCESS);
    }
    HKL hklLegacyVntc = reinterpret_cast<HKL>(static_cast<ULONG_PTR>(0x042A042A));
    if (hklViUs != hklLegacyVntc) {
        UnloadKeyboardLayout(hklLegacyVntc);
    }

    DWORD_PTR dwRes = 0;
    SendMessageTimeoutW(
        HWND_BROADCAST,
        WM_SETTINGCHANGE,
        0,
        reinterpret_cast<LPARAM>(L"intl"),
        SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG,
        150,
        &dwRes
    );

    return hr;
}

HRESULT DeactivateUserProfiles() {
    CleanupLegacyClsid98DC();

    HMODULE hInputDll = LoadLibraryExW(L"input.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (hInputDll) {
        using PFN_InstallLayoutOrTip = BOOL(WINAPI *)(LPCWSTR psz, DWORD dwFlags);
        using PFN_InstallLayoutOrTipUserReg = BOOL(WINAPI *)(LPCWSTR pszUserReg, LPCWSTR pszSystemReg, LPCWSTR pszSoftwareReg, LPCWSTR psz, DWORD dwFlags);
        FARPROC rawUserReg = GetProcAddress(hInputDll, "InstallLayoutOrTipUserReg");
        auto pfnUserReg = reinterpret_cast<PFN_InstallLayoutOrTipUserReg>(reinterpret_cast<void *>(rawUserReg));
        if (pfnUserReg) {
            pfnUserReg(nullptr, nullptr, nullptr, kTipTelexLayoutString, ILOT_UNINSTALL);
            pfnUserReg(nullptr, nullptr, nullptr, kTipVniLayoutString, ILOT_UNINSTALL);
        }
        FARPROC rawInstall = GetProcAddress(hInputDll, "InstallLayoutOrTip");
        auto pfnInstallLayoutOrTip = reinterpret_cast<PFN_InstallLayoutOrTip>(reinterpret_cast<void *>(rawInstall));
        if (pfnInstallLayoutOrTip) {
            pfnInstallLayoutOrTip(kTipTelexLayoutString, ILOT_UNINSTALL);
            pfnInstallLayoutOrTip(kTipVniLayoutString, ILOT_UNINSTALL);
        }
        FreeLibrary(hInputDll);
    }
    HKEY hUserProfile = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile", 0, KEY_SET_VALUE, &hUserProfile) == ERROR_SUCCESS && hUserProfile) {
        RegDeleteValueW(hUserProfile, L"InputMethodOverride");
        RegCloseKey(hUserProfile);
    }
    HKEY hViKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile\\vi-VN", 0, KEY_SET_VALUE, &hViKey) == ERROR_SUCCESS && hViKey) {
        RegDeleteValueW(hViKey, kTipTelexLayoutString);
        RegDeleteValueW(hViKey, kTipVniLayoutString);
        RegCloseKey(hViKey);
    }
    HKEY hPrefsKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVieLotusPrefsSubKey, 0, KEY_SET_VALUE, &hPrefsKey) == ERROR_SUCCESS && hPrefsKey) {
        WriteRegDwordLocal(hPrefsKey, L"WinLangListCleanVer", 0u);
        RegCloseKey(hPrefsKey);
    }
    return S_OK;
}

HRESULT UnregisterProfiles() {
    const LANGID kLangs[] = { VI_LANGID, EN_US_LANGID };
    ITfInputProcessorProfiles *pProfiles = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void **>(&pProfiles));
    if (SUCCEEDED(hr) && pProfiles) {
        ITfInputProcessorProfileMgr *pProfileMgr = nullptr;
        if (SUCCEEDED(pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&pProfileMgr))) && pProfileMgr) {
            for (LANGID lid : kLangs) {
                pProfileMgr->UnregisterProfile(CLSID_VieLotusTIP, lid, GUID_VieLotusProfile, 0);
                pProfileMgr->UnregisterProfile(CLSID_VieLotusTIP, lid, GUID_VieLotusProfileVNI, 0);
            }
            pProfileMgr->Release();
        }
        pProfiles->Unregister(CLSID_VieLotusTIP);
        pProfiles->Release();
    }
    return hr;
}

HRESULT RegisterCategories() {
    ITfCategoryMgr *pCategoryMgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, reinterpret_cast<void **>(&pCategoryMgr));
    if (SUCCEEDED(hr) && pCategoryMgr) {
        for (const auto &cat : kCategoriesToRegister) {
            pCategoryMgr->RegisterCategory(CLSID_VieLotusTIP, cat, CLSID_VieLotusTIP);
        }
        pCategoryMgr->Release();
    }
    static const CLSID kClsidDisplayAttrMgr = {
        0x3ce74de4, 0x53d3, 0x4d74, { 0x8b, 0x83, 0x43, 0x1b, 0x38, 0x28, 0xba, 0x53 }
    };
    static const IID kIidDisplayAttrMgr = {
        0x8ded7393, 0x5db1, 0x475c, { 0x9e, 0x71, 0xa3, 0x91, 0x11, 0xb0, 0xff, 0x67 }
    };
    ITfDisplayAttributeMgr *pDisplayAttrMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(
            kClsidDisplayAttrMgr,
            nullptr,
            CLSCTX_INPROC_SERVER,
            kIidDisplayAttrMgr,
            reinterpret_cast<void **>(&pDisplayAttrMgr))) && pDisplayAttrMgr) {
        pDisplayAttrMgr->OnUpdateInfo();
        pDisplayAttrMgr->Release();
    }
    return hr;
}

HRESULT UnregisterCategories() {
    ITfCategoryMgr *pCategoryMgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, reinterpret_cast<void **>(&pCategoryMgr));
    if (SUCCEEDED(hr) && pCategoryMgr) {
        for (const auto &cat : kCategoriesToRegister) {
            pCategoryMgr->UnregisterCategory(CLSID_VieLotusTIP, cat, CLSID_VieLotusTIP);
        }
        pCategoryMgr->Release();
    }
    return hr;
}
