// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <objbase.h>
#include <olectl.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <atomic>
#include <new>
#include <string>
#include <vector>
#include "BrokerContract.h"
#include "SettingsUI.h"
#include "PrefsStore.h"
#include "WinL10n.h"
#include "TsfGameGuardLogic.h"
#include "vielotus_win_installer.h"

typedef HRESULT(STDAPICALLTYPE *PFN_DllRegisterServer)(void);
typedef HRESULT(STDAPICALLTYPE *PFN_DllUnregisterServer)(void);
typedef void(CALLBACK *PFN_RundllEntryW)(HWND, HINSTANCE, LPWSTR, int);

static std::wstring GetExecutableDir() {
    WCHAR buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L"";
    for (int i = static_cast<int>(len) - 1; i >= 0; --i) {
        if (buf[i] == L'\\' || buf[i] == L'/') {
            buf[i] = L'\0';
            break;
        }
    }
    return std::wstring(buf);
}

static std::wstring GetProgramFilesInstallDir() {
    WCHAR pf[MAX_PATH] = {};
    if (ExpandEnvironmentStringsW(L"%ProgramW6432%\\VieLotusIM", pf, MAX_PATH) > 0 && pf[0] != L'%') {
        return std::wstring(pf);
    }
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, 0, pf))) {
        std::wstring res(pf);
        res += L"\\VieLotusIM";
        return res;
    }
    return L"C:\\Program Files\\VieLotusIM";
}

static bool AreFilesIdentical(const std::wstring &pathA, const std::wstring &pathB) {
    HANDLE hA = CreateFileW(pathA.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hA == INVALID_HANDLE_VALUE) return false;
    HANDLE hB = CreateFileW(pathB.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hB == INVALID_HANDLE_VALUE) {
        CloseHandle(hA);
        return false;
    }

    LARGE_INTEGER sizeA{}, sizeB{};
    if (!GetFileSizeEx(hA, &sizeA) || !GetFileSizeEx(hB, &sizeB) || sizeA.QuadPart != sizeB.QuadPart || sizeA.QuadPart <= 0) {
        CloseHandle(hA);
        CloseHandle(hB);
        return false;
    }

    bool identical = true;
    BYTE bufA[8192];
    BYTE bufB[8192];
    DWORD readA = 0, readB = 0;
    while (ReadFile(hA, bufA, sizeof(bufA), &readA, nullptr) && ReadFile(hB, bufB, sizeof(bufB), &readB, nullptr)) {
        if (readA != readB) {
            identical = false;
            break;
        }
        if (readA == 0) break;
        if (memcmp(bufA, bufB, readA) != 0) {
            identical = false;
            break;
        }
    }

    CloseHandle(hA);
    CloseHandle(hB);
    return identical;
}

static int RunElevatedSelfCommand(const wchar_t *params, DWORD timeoutMs, DWORD *outShellErr = nullptr) {
    if (outShellErr) *outShellErr = 0;
    WCHAR selfExe[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, selfExe, MAX_PATH) == 0) {
        if (outShellErr) *outShellErr = GetLastError();
        return 10;
    }

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = selfExe;
    sei.lpParameters = params;
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) {
        if (outShellErr) *outShellErr = GetLastError();
        return 11;
    }
    WaitForSingleObject(sei.hProcess, timeoutMs);
    DWORD exitCode = 12;
    GetExitCodeProcess(sei.hProcess, &exitCode);
    CloseHandle(sei.hProcess);
    return static_cast<int>(exitCode);
}

static bool IsTipViewRegisteredAndUpToDate(const std::wstring &localDll, REGSAM wow64View) {
    const bool isMsix = vielotus_win_installer::IsRunningFromMsixPackage();
    const bool requireExactPath = vielotus_tsf_guard::ShouldRequireExactInprocPathMatch(isMsix);
    HKEY hKey = nullptr;
    LSTATUS st = RegOpenKeyExW(
        HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DE}\\InprocServer32",
        0,
        KEY_READ | wow64View,
        &hKey
    );
    if (st == ERROR_SUCCESS && hKey) {
        WCHAR dllPath[MAX_PATH] = {};
        DWORD cb = sizeof(dllPath);
        DWORD type = 0;
        LSTATUS qst = RegQueryValueExW(hKey, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(dllPath), &cb);
        RegCloseKey(hKey);
        if (qst == ERROR_SUCCESS && dllPath[0] != L'\0') {
            DWORD attrs = GetFileAttributesW(dllPath);
            if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                DWORD localAttrs = GetFileAttributesW(localDll.c_str());
                if (localAttrs != INVALID_FILE_ATTRIBUTES && !(localAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
                    if (requireExactPath) {
                        return _wcsicmp(localDll.c_str(), dllPath) == 0;
                    }
                    if (_wcsicmp(localDll.c_str(), dllPath) != 0 && !AreFilesIdentical(localDll, dllPath)) {
                        return false;
                    }
                    return true;
                }
                return !requireExactPath;
            }
        }
    }
    return false;
}

static bool IsTipRegisteredAndUpToDate(const std::wstring &localDll, const std::wstring &localDll32) {
    const bool isMsix = vielotus_win_installer::IsRunningFromMsixPackage();
    if (vielotus_tsf_guard::ShouldRequireWin32UninstallEntryForTipCheck(isMsix) &&
        !vielotus_win_installer::IsUninstallEntryRegistered()) {
        return false;
    }
    if (!IsTipViewRegisteredAndUpToDate(localDll, KEY_WOW64_64KEY)) {
        return false;
    }
    DWORD local32Attrs = GetFileAttributesW(localDll32.c_str());
    if (local32Attrs != INVALID_FILE_ATTRIBUTES && !(local32Attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        if (!IsTipViewRegisteredAndUpToDate(localDll32, KEY_WOW64_32KEY)) {
            return false;
        }
    }
    return true;
}

static bool DeployDllWithHotReplace(const std::wstring &srcDir, const std::wstring &dstDir, const wchar_t *baseName) {
    std::wstring srcDll = srcDir + L"\\" + baseName + L".dll";
    std::wstring dstDll = dstDir + L"\\" + baseName + L".dll";
    std::wstring oldDll = dstDir + L"\\" + baseName + L".old.dll";

    DeleteFileW(oldDll.c_str());
    for (int i = 1; i <= 99; ++i) {
        WCHAR slot[MAX_PATH] = {};
        StringCchPrintfW(slot, MAX_PATH, L"%s\\%s.old.%d.dll", dstDir.c_str(), baseName, i);
        DeleteFileW(slot);
    }

    if (!srcDir.empty() && _wcsicmp(srcDir.c_str(), dstDir.c_str()) != 0) {
        DWORD srcAttrs = GetFileAttributesW(srcDll.c_str());
        if (srcAttrs == INVALID_FILE_ATTRIBUTES || (srcAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
            return false;
        }
        if (CopyFileW(srcDll.c_str(), dstDll.c_str(), FALSE)) {
            return true;
        }
        for (int i = 1; i <= 99; ++i) {
            WCHAR slot[MAX_PATH] = {};
            StringCchPrintfW(slot, MAX_PATH, L"%s\\%s.old.%d.dll", dstDir.c_str(), baseName, i);
            DeleteFileW(slot);
            if (MoveFileExW(dstDll.c_str(), slot, MOVEFILE_REPLACE_EXISTING)) {
                break;
            }
        }
        return (CopyFileW(srcDll.c_str(), dstDll.c_str(), FALSE) != FALSE);
    }

    DWORD dstAttrs = GetFileAttributesW(dstDll.c_str());
    return (dstAttrs != INVALID_FILE_ATTRIBUTES && !(dstAttrs & FILE_ATTRIBUTE_DIRECTORY));
}

static void CopyDirectoryPngAssets(const std::wstring &srcAssetsDir, const std::wstring &dstAssetsDir) {
    CreateDirectoryW(dstAssetsDir.c_str(), nullptr);
    std::wstring pattern = srcAssetsDir + L"\\*.png";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            std::wstring srcFile = srcAssetsDir + L"\\" + fd.cFileName;
            std::wstring dstFile = dstAssetsDir + L"\\" + fd.cFileName;
            CopyFileW(srcFile.c_str(), dstFile.c_str(), FALSE);
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

static int PerformElevatedMsixTipProvisioning() {
    vielotus_win_installer::CloseRunningSettingsAndTrayWindow();

    const bool isMsix = vielotus_win_installer::IsRunningFromMsixPackage();
    std::wstring srcDir = GetExecutableDir();
    std::wstring dstDir = GetProgramFilesInstallDir();

    if (!vielotus_tsf_guard::ShouldCopyBinariesToProgramFilesOnProvision(isMsix)) {
        // Microsoft Store (MSIX) builds are code-integrity signed in-place under WindowsApps\<PackageFullName>
        // via AppxSignature.p7x / CodeIntegrity.cat. Never copy unsigned PE binaries out of WindowsApps to
        // Program Files, which strips catalog trust and triggers Smart App Control 0xc0e90002 (Event 3077).
        if (srcDir.empty()) return 1;
        std::wstring srcDll = srcDir + L"\\VieLotusTIP.dll";
        DWORD srcAttrs = GetFileAttributesW(srcDll.c_str());
        if (srcAttrs == INVALID_FILE_ATTRIBUTES || (srcAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
            return 2;
        }

        if (!dstDir.empty()) {
            DeleteFileW((dstDir + L"\\VieLotusCAPI.dll").c_str());
            DeleteFileW((dstDir + L"\\VieLotusTIP.dll").c_str());
            DeleteFileW((dstDir + L"\\VieLotusTIP32.dll").c_str());
            DeleteFileW((dstDir + L"\\VieLotusSettings.exe").c_str());
            DeleteFileW((dstDir + L"\\Uninstall-VieLotusIM.exe").c_str());
        }

        HRESULT hr = E_FAIL;
        HMODULE hDll = LoadLibraryW(srcDll.c_str());
        if (hDll) {
            FARPROC rawReg = GetProcAddress(hDll, "DllRegisterServer");
            auto pfnReg = reinterpret_cast<PFN_DllRegisterServer>(reinterpret_cast<void *>(rawReg));
            hr = pfnReg ? pfnReg() : E_FAIL;

            FARPROC rawAct = GetProcAddress(hDll, "ActivateUserProfilesW");
            auto pfnAct = reinterpret_cast<PFN_RundllEntryW>(reinterpret_cast<void *>(rawAct));
            if (pfnAct) {
                pfnAct(nullptr, hDll, const_cast<LPWSTR>(L""), SW_HIDE);
            }
            FreeLibrary(hDll);
        }

        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        vielotus_win_installer::RegisterWindowsInstalledAppAndShortcuts(dstDir, true);
        if (SUCCEEDED(hrCo)) {
            CoUninitialize();
        }

        return SUCCEEDED(hr) ? 0 : 3;
    }

    if (dstDir.empty()) return 1;

    CreateDirectoryW(dstDir.c_str(), nullptr);

    // Remove any obsolete VieLotusCAPI.dll from older builds so it can never shadow the embedded engine
    DeleteFileW((dstDir + L"\\VieLotusCAPI.dll").c_str());

    std::wstring dstDll = dstDir + L"\\VieLotusTIP.dll";
    std::wstring dstDll32 = dstDir + L"\\VieLotusTIP32.dll";
    if (!DeployDllWithHotReplace(srcDir, dstDir, L"VieLotusTIP")) {
        return 2;
    }
    // Also deploy 32-bit WOW64 TIP DLL (VieLotusTIP32.dll) when bundled alongside VieLotusSettings.exe
    const bool hasDll32 = DeployDllWithHotReplace(srcDir, dstDir, L"VieLotusTIP32");

    if (!srcDir.empty() && _wcsicmp(srcDir.c_str(), dstDir.c_str()) != 0) {
        WCHAR selfExe[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, selfExe, MAX_PATH) > 0) {
            std::wstring dstExe = dstDir + L"\\VieLotusSettings.exe";
            if (!CopyFileW(selfExe, dstExe.c_str(), FALSE)) {
                std::wstring oldExe = dstDir + L"\\VieLotusSettings.old.exe";
                DeleteFileW(oldExe.c_str());
                MoveFileExW(dstExe.c_str(), oldExe.c_str(), MOVEFILE_REPLACE_EXISTING);
                CopyFileW(selfExe, dstExe.c_str(), FALSE);
            }
        }
        std::wstring srcIco = srcDir + L"\\VieLotusIM.ico";
        std::wstring dstIco = dstDir + L"\\VieLotusIM.ico";
        CopyFileW(srcIco.c_str(), dstIco.c_str(), FALSE);
        CopyDirectoryPngAssets(srcDir + L"\\Assets", dstDir + L"\\assets");
    }

    // Grant AppContainer Read & Execute permissions using native Win32 Security APIs so UWP / WinUI 3 / Edge / Windows 11 Search can load VieLotusTIP.dll
    vielotus_win_installer::GrantAppContainerReadExecuteAcl(dstDir);
    vielotus_win_installer::GrantAppContainerReadExecuteAcl(dstDll);
    if (hasDll32) {
        vielotus_win_installer::GrantAppContainerReadExecuteAcl(dstDll32);
    }

    HRESULT hr = E_FAIL;
    HMODULE hDll = LoadLibraryW(dstDll.c_str());
    if (hDll) {
        FARPROC rawReg = GetProcAddress(hDll, "DllRegisterServer");
        auto pfnReg = reinterpret_cast<PFN_DllRegisterServer>(reinterpret_cast<void *>(rawReg));
        hr = pfnReg ? pfnReg() : E_FAIL;

        FARPROC rawAct = GetProcAddress(hDll, "ActivateUserProfilesW");
        auto pfnAct = reinterpret_cast<PFN_RundllEntryW>(reinterpret_cast<void *>(rawAct));
        if (pfnAct) {
            pfnAct(nullptr, hDll, const_cast<LPWSTR>(L""), SW_HIDE);
        }
        FreeLibrary(hDll);
    }

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    vielotus_win_installer::RegisterWindowsInstalledAppAndShortcuts(
        dstDir,
        !vielotus_tsf_guard::ShouldRegisterClassicStartMenuAndUninstall(isMsix)
    );
    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }

    return SUCCEEDED(hr) ? 0 : 3;
}

static std::wstring ResolveExistingTipDllPath() {
    std::wstring exeDir = GetExecutableDir();
    std::wstring localDll = exeDir.empty() ? L"" : (exeDir + L"\\VieLotusTIP.dll");
    std::wstring pfDll = GetProgramFilesInstallDir() + L"\\VieLotusTIP.dll";
    const bool isMsix = vielotus_win_installer::IsRunningFromMsixPackage();
    if (vielotus_tsf_guard::ShouldPreferLocalPackageTipDll(isMsix)) {
        DWORD localAttrs = localDll.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(localDll.c_str());
        if (localAttrs != INVALID_FILE_ATTRIBUTES && !(localAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
            return localDll;
        }
    }
    DWORD pfAttrs = GetFileAttributesW(pfDll.c_str());
    if (pfAttrs != INVALID_FILE_ATTRIBUTES && !(pfAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return pfDll;
    }
    DWORD localAttrs = localDll.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(localDll.c_str());
    if (localAttrs != INVALID_FILE_ATTRIBUTES && !(localAttrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return localDll;
    }
    return L"";
}

static void InvokeTipActivateUserProfiles(bool forceLangListSync) {
    (void)forceLangListSync;
    std::wstring dllPath = ResolveExistingTipDllPath();
    if (dllPath.empty()) return;
    HMODULE hDll = LoadLibraryW(dllPath.c_str());
    if (!hDll) return;
    FARPROC rawAct = GetProcAddress(hDll, "ActivateUserProfilesW");
    auto pfnAct = reinterpret_cast<PFN_RundllEntryW>(reinterpret_cast<void *>(rawAct));
    if (pfnAct) {
        pfnAct(nullptr, hDll, const_cast<LPWSTR>(L""), SW_HIDE);
    }
    FreeLibrary(hDll);
}

static void InvokeTipDeactivateUserProfiles() {
    std::wstring dllPath = ResolveExistingTipDllPath();
    if (dllPath.empty()) return;
    HMODULE hDll = LoadLibraryW(dllPath.c_str());
    if (!hDll) return;
    FARPROC rawDeact = GetProcAddress(hDll, "DeactivateUserProfilesW");
    auto pfnDeact = reinterpret_cast<PFN_RundllEntryW>(reinterpret_cast<void *>(rawDeact));
    if (pfnDeact) {
        pfnDeact(nullptr, hDll, const_cast<LPWSTR>(L""), SW_HIDE);
    }
    FreeLibrary(hDll);
}

static int PerformElevatedInnoTsfRegistration() {
    vielotus_win_installer::CloseRunningSettingsAndTrayWindow();

    std::wstring targetDir = GetExecutableDir();
    if (targetDir.empty() ||
        GetFileAttributesW((targetDir + L"\\VieLotusTIP.dll").c_str()) == INVALID_FILE_ATTRIBUTES) {
        targetDir = GetProgramFilesInstallDir();
    }
    if (targetDir.empty()) {
        return 1;
    }

    // Remove any obsolete VieLotusCAPI.dll or legacy standalone uninstaller so Installed Apps shows only Inno's entry
    DeleteFileW((targetDir + L"\\VieLotusCAPI.dll").c_str());
    DeleteFileW((targetDir + L"\\Uninstall-VieLotusIM.exe").c_str());
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, vielotus_win_installer::kUninstallRegSubKey, KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, vielotus_win_installer::kLegacyInnoUninstallRegSubKey, KEY_WOW64_64KEY, 0);

    std::wstring dstDll = targetDir + L"\\VieLotusTIP.dll";
    std::wstring dstDll32 = targetDir + L"\\VieLotusTIP32.dll";
    vielotus_win_installer::GrantAppContainerReadExecuteAcl(targetDir);
    vielotus_win_installer::GrantAppContainerReadExecuteAcl(dstDll);
    if (GetFileAttributesW(dstDll32.c_str()) != INVALID_FILE_ATTRIBUTES) {
        vielotus_win_installer::GrantAppContainerReadExecuteAcl(dstDll32);
    }

    HRESULT hr = E_FAIL;
    HMODULE hDll = LoadLibraryW(dstDll.c_str());
    if (hDll) {
        FARPROC rawReg = GetProcAddress(hDll, "DllRegisterServer");
        auto pfnReg = reinterpret_cast<PFN_DllRegisterServer>(reinterpret_cast<void *>(rawReg));
        hr = pfnReg ? pfnReg() : E_FAIL;
        FreeLibrary(hDll);
    }
    return SUCCEEDED(hr) ? 0 : 3;
}

static void EnablePerMonitorDpiAwareness() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        typedef BOOL(WINAPI *PFN_SetProcessDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
        FARPROC rawDpi = GetProcAddress(hUser32, "SetProcessDpiAwarenessContext");
        auto pfn = reinterpret_cast<PFN_SetProcessDpiAwarenessContext>(reinterpret_cast<void *>(rawDpi));
        if (pfn) {
            pfn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }
}

static bool IsSetupExecutableInvocation(const std::wstring &cmdLine) {
    if (cmdLine.find(L"--settings") != std::wstring::npos || cmdLine.find(L"/settings") != std::wstring::npos ||
        cmdLine.find(L"--startup") != std::wstring::npos || cmdLine.find(L"/startup") != std::wstring::npos ||
        cmdLine.find(L"--tray") != std::wstring::npos || cmdLine.find(L"/tray") != std::wstring::npos) {
        return false;
    }
    if (cmdLine.find(L"--setup") != std::wstring::npos || cmdLine.find(L"/setup") != std::wstring::npos) {
        return true;
    }
    WCHAR exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) {
        return false;
    }
    const WCHAR *base = exePath;
    for (const WCHAR *p = exePath; *p; ++p) {
        if (*p == L'\\' || *p == L'/') {
            base = p + 1;
        }
    }
    std::wstring lowerBase(base);
    for (WCHAR &ch : lowerBase) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<WCHAR>(ch + (L'a' - L'A'));
        }
    }
    return (lowerBase.find(L"setup") != std::wstring::npos ||
            lowerBase.find(L"install") != std::wstring::npos) &&
           lowerBase.find(L"uninstall") == std::wstring::npos;
}

namespace {

enum {
    IDC_WIZ_BTN_INSTALL = 4001,
    IDC_WIZ_BTN_CANCEL  = 4002,
    IDC_WIZ_CHK_OPEN_UI = 4003,
    IDC_WIZ_EDIT_LOG    = 4004
};

struct SetupWizardState {
    HWND hWnd{nullptr};
    HWND hTitle{nullptr};
    HWND hSubTitle{nullptr};
    HWND hLogEdit{nullptr};
    HWND hChkOpenSettings{nullptr};
    HWND hBtnInstall{nullptr};
    HWND hBtnCancel{nullptr};
    HFONT hTitleFont{nullptr};
    HFONT hBodyFont{nullptr};
    HFONT hMonoFont{nullptr};
    bool installCompleted{false};
    bool openSettingsAfterFinish{true};
    bool userFinishedOk{false};
};

static void AppendWizardLog(HWND hEdit, const wchar_t *text) {
    if (!hEdit || !text) return;
    int len = GetWindowTextLengthW(hEdit);
    SendMessageW(hEdit, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
    SendMessageW(hEdit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text));
    SendMessageW(hEdit, EM_SCROLLCARET, 0, 0);
    UpdateWindow(hEdit);
}

static void ResetWinLangListCleanStamp() {
    HKEY hPrefs = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\VieLotusIM",
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE,
            nullptr,
            &hPrefs,
            nullptr
        ) == ERROR_SUCCESS && hPrefs) {
        DWORD zero = 0;
        RegSetValueExW(hPrefs, L"WinLangListCleanVer", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&zero), sizeof(zero));
        RegCloseKey(hPrefs);
    }
}

static void ExecuteWizardInstallSteps(SetupWizardState *st) {
    if (!st || !st->hWnd) return;
    EnableWindow(st->hBtnInstall, FALSE);
    EnableWindow(st->hBtnCancel, FALSE);
    SetWindowTextW(st->hBtnInstall, L"\u0110ang c\u00E0i \u0111\u1EB7t...");
    SetWindowTextW(st->hLogEdit, L"");

    AppendWizardLog(st->hLogEdit, L"[1/4] Chu\u1EA9n b\u1ECB th\u01B0 m\u1EE5c C:\\Program Files\\VieLotusIM v\u00E0 ki\u1EC3m tra quy\u1EC1n Qu\u1EA3n tr\u1ECB (Administrator)...\r\n");

    ResetWinLangListCleanStamp();

    int provRes = 1;
    DWORD shellErr = 0;
    if (vielotus_win_installer::IsProcessElevated()) {
        provRes = PerformElevatedMsixTipProvisioning();
    } else {
        provRes = RunElevatedSelfCommand(L"--install-msix-ime", 45000, &shellErr);
    }

    if (provRes != 0) {
        WCHAR errBuf[256] = {};
        StringCchPrintfW(
            errBuf,
            256,
            L"\u2717 L\u1ED6I (code=%d, win32=%lu): Kh\u00F4ng th\u1EC3 c\u00E0i \u0111\u1EB7t t\u1EC7p h\u1EC7 th\u1ED1ng (Vui l\u00F2ng ch\u1EA5p nh\u1EADn h\u1ED9p tho\u1EA1i UAC Yes).\r\n",
            provRes,
            static_cast<unsigned long>(shellErr)
        );
        AppendWizardLog(st->hLogEdit, errBuf);
        SetWindowTextW(st->hBtnInstall, L"Th\u1EED l\u1EA1i C\u00E0i \u0111\u1EB7t");
        EnableWindow(st->hBtnInstall, TRUE);
        EnableWindow(st->hBtnCancel, TRUE);
        return;
    }

    AppendWizardLog(st->hLogEdit, L"[2/4] \u2713 \u0110\u00E3 tri\u1EC3n khai VieLotusTIP.dll (Pure TSF 64-bit) & VieLotusSettings.exe.\r\n");
    AppendWizardLog(st->hLogEdit, L"[3/4] \u2713 \u0110\u00E3 \u0111\u0103ng k\u00FD Windows Installed Apps (Add/Remove Programs) & Start Menu.\r\n");

    VieLotusWindowsPrefs wizPrefs{};
    LoadVieLotusPrefs(wizPrefs);
    std::wstring conflictLog;
    RunConflictResolutionPrompt(st->hWnd, wizPrefs.uiLanguage, true, &conflictLog);
    if (!conflictLog.empty()) {
        AppendWizardLog(st->hLogEdit, conflictLog.c_str());
    }

    AppendWizardLog(st->hLogEdit, L"[4/4] \u0110ang d\u1ECDn d\u1EB9p b\u00E0n ph\u00EDm th\u1EEBa v\u00E0 k\u00EDch ho\u1EA1t TSF \"SenBoard\" cho phi\u00EAn ng\u01B0\u1EDDi d\u00F9ng...\r\n");

    ResetWinLangListCleanStamp();

    std::wstring pfDll = GetProgramFilesInstallDir() + L"\\VieLotusTIP.dll";
    HMODULE hDll = LoadLibraryW(pfDll.c_str());
    if (hDll) {
        FARPROC rawAct = GetProcAddress(hDll, "ActivateUserProfilesW");
        auto pfnAct = reinterpret_cast<PFN_RundllEntryW>(reinterpret_cast<void *>(rawAct));
        if (pfnAct) {
            pfnAct(st->hWnd, hDll, const_cast<LPWSTR>(L""), SW_HIDE);
        }
        FreeLibrary(hDll);
    }

    AppendWizardLog(st->hLogEdit, L"\r\n\u2728 C\u00C0I \u0110\u1EB6T HO\u00C0N T\u1EA4T 100%! SenBoard (Telex / VNI) \u0111\u00E3 s\u1EB5n s\u00E0ng tr\u00EAn m\u1ECDi \u1EE9ng d\u1EE5ng Windows.\r\n");
    st->installCompleted = true;
    SetWindowTextW(st->hBtnInstall, L"Ho\u00E0n t\u1EA5t \u2713");
    EnableWindow(st->hBtnInstall, TRUE);
    SetFocus(st->hBtnInstall);
}

static LRESULT CALLBACK SetupWizardWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SetupWizardState *st = reinterpret_cast<SetupWizardState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = reinterpret_cast<SetupWizardState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hWnd = hwnd;

        HDC hdc = GetDC(hwnd);
        int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
        ReleaseDC(hwnd, hdc);
        float s = static_cast<float>(dpiY) / 96.0f;

        st->hTitleFont = CreateFontW(-MulDiv(15, dpiY, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        st->hBodyFont = CreateFontW(-MulDiv(10, dpiY, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        st->hMonoFont = CreateFontW(-MulDiv(9, dpiY, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

        int pad = static_cast<int>(18 * s);
        int w = static_cast<int>(540 * s);

        st->hTitle = CreateWindowExW(
            0, L"STATIC",
            L"Tr\u00ECnh C\u00E0i \u0110\u1EB7t SenBoard v2.1.8",
            WS_CHILD | WS_VISIBLE,
            pad, pad, w, static_cast<int>(28 * s),
            hwnd, nullptr, cs->hInstance, nullptr
        );
        SendMessageW(st->hTitle, WM_SETFONT, reinterpret_cast<WPARAM>(st->hTitleFont), TRUE);

        st->hSubTitle = CreateWindowExW(
            0, L"STATIC",
            L"B\u1ED9 g\u00F5 th\u1EBF h\u1EC7 m\u1EDBi (Pure TSF 64-bit \u2022 Song ng\u1EEF Anh-Vi\u1EC7t Th\u00F4ng minh)\r\n"
            L"Th\u01B0 m\u1EE5c \u0111\u00EDch: C:\\Program Files\\VieLotusIM",
            WS_CHILD | WS_VISIBLE,
            pad, pad + static_cast<int>(32 * s), w, static_cast<int>(40 * s),
            hwnd, nullptr, cs->hInstance, nullptr
        );
        SendMessageW(st->hSubTitle, WM_SETFONT, reinterpret_cast<WPARAM>(st->hBodyFont), TRUE);

        st->hLogEdit = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT",
            L"Nh\u1EA5n \"C\u00E0i \u0111\u1EB7t ngay\" \u0111\u1EC3 c\u00E0i \u0111\u1EB7t ho\u1EB7c c\u1EADp nh\u1EADt SenBoard v\u00E0o Windows:\r\n"
            L"  \u2022 C\u00E0i \u0111\u1EB7t nh\u00E2n VieLotusTIP.dll v\u00E0o C:\\Program Files\\VieLotusIM\r\n"
            L"  \u2022 D\u1ECDn s\u1EA1ch b\u00E0n ph\u00EDm VIE-US / ENG th\u1EEBa tr\u00EAn thanh Win + Spacebar\r\n"
            L"  \u2022 K\u00EDch ho\u1EA1t b\u1ED9 g\u00F5 \"SenBoard\" (1 profile duy nh\u1EA5t) tr\u00EAn to\u00E0n b\u1ED9 \u1EE9ng d\u1EE5ng\r\n"
            L"  \u2022 \u0110\u0103ng k\u00FD v\u00E0o Windows Installed Apps (h\u1ED7 tr\u1EE3 G\u1EE1 c\u00E0i \u0111\u1EB7t ch\u00EDnh th\u1ED1ng)\r\n",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
            pad, pad + static_cast<int>(78 * s), w, static_cast<int>(165 * s),
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_WIZ_EDIT_LOG)), cs->hInstance, nullptr
        );
        SendMessageW(st->hLogEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->hMonoFont), TRUE);

        st->hChkOpenSettings = CreateWindowExW(
            0, L"BUTTON",
            L"M\u1EDF B\u1EA3ng \u0110i\u1EC1u Khi\u1EC3n SenBoard sau khi c\u00E0i \u0111\u1EB7t ho\u00E0n t\u1EA5t",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            pad, pad + static_cast<int>(254 * s), w, static_cast<int>(24 * s),
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_WIZ_CHK_OPEN_UI)), cs->hInstance, nullptr
        );
        SendMessageW(st->hChkOpenSettings, WM_SETFONT, reinterpret_cast<WPARAM>(st->hBodyFont), TRUE);
        SendMessageW(st->hChkOpenSettings, BM_SETCHECK, BST_CHECKED, 0);

        int btnW = static_cast<int>(150 * s);
        int btnH = static_cast<int>(36 * s);
        int btnY = pad + static_cast<int>(290 * s);

        st->hBtnInstall = CreateWindowExW(
            0, L"BUTTON",
            L"C\u00E0i \u0111\u1EB7t ngay",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
            pad + w - btnW * 2 - static_cast<int>(10 * s), btnY, btnW, btnH,
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_WIZ_BTN_INSTALL)), cs->hInstance, nullptr
        );
        SendMessageW(st->hBtnInstall, WM_SETFONT, reinterpret_cast<WPARAM>(st->hBodyFont), TRUE);

        st->hBtnCancel = CreateWindowExW(
            0, L"BUTTON",
            L"\u0110\u00F3ng",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            pad + w - btnW, btnY, btnW, btnH,
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_WIZ_BTN_CANCEL)), cs->hInstance, nullptr
        );
        SendMessageW(st->hBtnCancel, WM_SETFONT, reinterpret_cast<WPARAM>(st->hBodyFont), TRUE);
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_WIZ_BTN_INSTALL && st) {
            if (!st->installCompleted) {
                ExecuteWizardInstallSteps(st);
            } else {
                st->openSettingsAfterFinish = (SendMessageW(st->hChkOpenSettings, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->userFinishedOk = true;
                DestroyWindow(hwnd);
            }
            return 0;
        }
        if (id == IDC_WIZ_BTN_CANCEL && st) {
            st->userFinishedOk = false;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st) {
            if (st->hTitleFont) DeleteObject(st->hTitleFont);
            if (st->hBodyFont) DeleteObject(st->hBodyFont);
            if (st->hMonoFont) DeleteObject(st->hMonoFont);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool RunInteractiveSetupWizard(HINSTANCE hInstance, bool &outOpenSettings) {
    outOpenSettings = false;
    SetupWizardState st{};

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = SetupWizardWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW);
    wc.lpszClassName = L"VieLotusSetupWizardWndClass";
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);

    HDC hdc = GetDC(nullptr);
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    ReleaseDC(nullptr, hdc);

    int clientW = MulDiv(576, dpiY, 96);
    int clientH = MulDiv(346, dpiY, 96);
    DWORD dwStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
    RECT rc = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rc, dwStyle, FALSE, WS_EX_APPWINDOW);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    int posX = (screenW > winW) ? (screenW - winW) / 2 : 80;
    int posY = (screenH > winH) ? (screenH - winH) / 2 : 80;

    HWND hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        L"VieLotusSetupWizardWndClass",
        L"Tr\u00ECnh C\u00E0i \u0110\u1EB7t SenBoard v2.1.8",
        dwStyle,
        posX, posY, winW, winH,
        nullptr, nullptr, hInstance, &st
    );
    if (!hwnd) return false;

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    outOpenSettings = st.userFinishedOk && st.openSettingsAfterFinish;
    return st.userFinishedOk;
}

constexpr UINT kWmBrokerCommand = WM_APP + 0x51;
constexpr UINT_PTR kTimerBrokerIdleExit = 0x5101u;
constexpr WCHAR kBrokerHostWndClassName[] = L"VieLotusBrokerHostWndClass";

struct BrokerHostState {
    HWND hwnd{nullptr};
    bool settingsDialogActive{false};
    bool openSettingsRequested{false};
};

void InitBrokerComSecurity() {
    PSECURITY_DESCRIPTOR pSelfRelSd = nullptr;
    ULONG sdSize = 0;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            vielotus_broker::kSenBoardBrokerAccessSddl,
            SDDL_REVISION_1,
            &pSelfRelSd,
            &sdSize) ||
        pSelfRelSd == nullptr) {
        return;
    }

    // CoInitializeSecurity requires an ABSOLUTE security descriptor; passing the self-relative SD
    // returned by ConvertStringSecurityDescriptorToSecurityDescriptorW fails with E_INVALIDARG.
    DWORD absSdSize = 0, daclSize = 0, saclSize = 0, ownerSize = 0, groupSize = 0;
    MakeAbsoluteSD(
        pSelfRelSd,
        nullptr, &absSdSize,
        nullptr, &daclSize,
        nullptr, &saclSize,
        nullptr, &ownerSize,
        nullptr, &groupSize
    );
    if (absSdSize > 0) {
        std::vector<BYTE> absSdBuf(absSdSize);
        std::vector<BYTE> daclBuf(daclSize);
        std::vector<BYTE> saclBuf(saclSize);
        std::vector<BYTE> ownerBuf(ownerSize);
        std::vector<BYTE> groupBuf(groupSize);
        if (MakeAbsoluteSD(
                pSelfRelSd,
                reinterpret_cast<PSECURITY_DESCRIPTOR>(absSdBuf.data()), &absSdSize,
                daclSize > 0 ? reinterpret_cast<PACL>(daclBuf.data()) : nullptr, &daclSize,
                saclSize > 0 ? reinterpret_cast<PACL>(saclBuf.data()) : nullptr, &saclSize,
                ownerSize > 0 ? reinterpret_cast<PSID>(ownerBuf.data()) : nullptr, &ownerSize,
                groupSize > 0 ? reinterpret_cast<PSID>(groupBuf.data()) : nullptr, &groupSize)) {
            CoInitializeSecurity(
                reinterpret_cast<PSECURITY_DESCRIPTOR>(absSdBuf.data()),
                -1,
                nullptr,
                nullptr,
                RPC_C_AUTHN_LEVEL_DEFAULT,
                RPC_C_IMP_LEVEL_IDENTIFY,
                nullptr,
                EOAC_NONE,
                nullptr
            );
        }
    }
    LocalFree(pSelfRelSd);
}

static_assert(
    vielotus_broker::kBrokerCmdSetInputMethodTelex == 13u &&
        vielotus_broker::kBrokerCmdSetInputMethodVni == 14u &&
        vielotus_broker::kBrokerCmdMax >= 14u,
    "BrokerContract.h and TsfGameGuardLogic.h InputMethod DISPIDs must stay aligned"
);

LRESULT CALLBACK BrokerHostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *st = reinterpret_cast<BrokerHostState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = reinterpret_cast<BrokerHostState *>(cs ? cs->lpCreateParams : nullptr);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        return 0;
    }
    case kWmBrokerCommand: {
        if (!st) return 0;
        const uint32_t cmdId = static_cast<uint32_t>(wParam);
        bool brokerIsVni = false;
        if (cmdId == vielotus_broker::kBrokerCmdOpenSettings) {
            KillTimer(hwnd, kTimerBrokerIdleExit);
            HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
            if (hExisting && IsWindow(hExisting)) {
                PostMessageW(hExisting, kWmVieLotusShowSettings, 0, 0);
            } else {
                st->openSettingsRequested = true;
                if (!st->settingsDialogActive) {
                    PostQuitMessage(0);
                }
            }
        } else if (vielotus_tsf_guard::TryDecodeBrokerInputMethodCmd(cmdId, brokerIsVni)) {
            HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
            if (hExisting && IsWindow(hExisting)) {
                const WPARAM hint = brokerIsVni
                    ? static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintTipVni)
                    : static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintTipTelex);
                PostMessageW(hExisting, kWmVieLotusSyncPrefs, hint, 0);
            }
            if (!st->settingsDialogActive && !st->openSettingsRequested) {
                SetTimer(hwnd, kTimerBrokerIdleExit, 1500, nullptr);
            }
        } else if (cmdId == vielotus_broker::kBrokerCmdSyncPrefs) {
            HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
            if (hExisting && IsWindow(hExisting)) {
                PostMessageW(hExisting, kWmVieLotusSyncPrefs, 0, 0);
            }
        } else if (cmdId == vielotus_broker::kBrokerCmdResolveConflicts) {
            KillTimer(hwnd, kTimerBrokerIdleExit);
            VieLotusWindowsPrefs prefs{};
            LoadVieLotusPrefs(prefs);
            RunConflictResolutionPrompt(nullptr, prefs.uiLanguage, false);
            if (!st->settingsDialogActive && !st->openSettingsRequested) {
                SetTimer(hwnd, kTimerBrokerIdleExit, 1500, nullptr);
            }
        } else {
            const uint32_t charsetMode = vielotus_tsf_guard::ResolveBrokerClipboardCharsetMode(cmdId);
            if (charsetMode != 0xFFFFFFFFu) {
                VieLotusWindowsPrefs prefs{};
                LoadVieLotusPrefs(prefs);
                ConvertWindowsClipboardCharset(nullptr, charsetMode, prefs.typingLanguage);
                if (!st->settingsDialogActive && !st->openSettingsRequested) {
                    SetTimer(hwnd, kTimerBrokerIdleExit, 1500, nullptr);
                }
            }
        }
        return 0;
    }
    case WM_TIMER: {
        if (wParam == kTimerBrokerIdleExit) {
            KillTimer(hwnd, kTimerBrokerIdleExit);
            if (st && !st->settingsDialogActive && !st->openSettingsRequested) {
                PostQuitMessage(0);
            }
            return 0;
        }
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

class CSenBoardBrokerDispatch final : public IDispatch {
public:
    explicit CSenBoardBrokerDispatch(HWND hwndHost) : m_hwndHost(hwndHost) {}

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_POINTER;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch)) {
            *ppvObj = static_cast<IDispatch *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(m_cRef.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    STDMETHODIMP_(ULONG) Release() override {
        const LONG c = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
        if (c == 0) {
            delete this;
        }
        return static_cast<ULONG>(c);
    }

    STDMETHODIMP GetTypeInfoCount(UINT *pctinfo) override {
        if (!pctinfo) return E_POINTER;
        *pctinfo = 0;
        return S_OK;
    }

    STDMETHODIMP GetTypeInfo(UINT iTInfo, LCID lcid, ITypeInfo **ppTInfo) override {
        (void)iTInfo;
        (void)lcid;
        if (ppTInfo) *ppTInfo = nullptr;
        return E_NOTIMPL;
    }

    STDMETHODIMP GetIDsOfNames(
        REFIID riid,
        LPOLESTR *rgszNames,
        UINT cNames,
        LCID lcid,
        DISPID *rgDispId
    ) override {
        (void)riid;
        (void)rgszNames;
        (void)cNames;
        (void)lcid;
        (void)rgDispId;
        return DISP_E_UNKNOWNNAME;
    }

    STDMETHODIMP Invoke(
        DISPID dispIdMember,
        REFIID riid,
        LCID lcid,
        WORD wFlags,
        DISPPARAMS *pDispParams,
        VARIANT *pVarResult,
        EXCEPINFO *pExcepInfo,
        UINT *puArgErr
    ) override {
        (void)riid;
        (void)lcid;
        (void)wFlags;
        (void)pDispParams;
        (void)pVarResult;
        (void)pExcepInfo;
        (void)puArgErr;
        if (dispIdMember < static_cast<DISPID>(vielotus_broker::kBrokerCmdOpenSettings) ||
            dispIdMember > static_cast<DISPID>(vielotus_broker::kBrokerCmdMax)) {
            return DISP_E_MEMBERNOTFOUND;
        }
        bool brokerIsVni = false;
        if (vielotus_tsf_guard::TryDecodeBrokerInputMethodCmd(static_cast<uint32_t>(dispIdMember), brokerIsVni)) {
            try {
                // Persist synchronously on the STA broker thread so AppContainer callers observe the
                // updated InputMethod and monotonic InputMethodRevision immediately after Invoke returns.
                if (!SavePersistedVniPreference(brokerIsVni)) {
                    return E_FAIL;
                }
                if (m_hwndHost && IsWindow(m_hwndHost)) {
                    PostMessageW(m_hwndHost, kWmBrokerCommand, static_cast<WPARAM>(dispIdMember), 0);
                }
                return S_OK;
            } catch (...) {
                return E_FAIL;
            }
        }
        if (m_hwndHost && IsWindow(m_hwndHost)) {
            PostMessageW(m_hwndHost, kWmBrokerCommand, static_cast<WPARAM>(dispIdMember), 0);
        }
        return S_OK;
    }

private:
    std::atomic<LONG> m_cRef{1};
    HWND m_hwndHost{nullptr};
};

class CSenBoardBrokerFactory final : public IClassFactory {
public:
    explicit CSenBoardBrokerFactory(HWND hwndHost) : m_hwndHost(hwndHost) {}

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_POINTER;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppvObj = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(m_cRef.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    STDMETHODIMP_(ULONG) Release() override {
        const LONG c = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
        if (c == 0) {
            delete this;
        }
        return static_cast<ULONG>(c);
    }

    STDMETHODIMP CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_POINTER;
        *ppvObj = nullptr;
        if (pUnkOuter != nullptr) {
            return CLASS_E_NOAGGREGATION;
        }
        auto *pObj = new (std::nothrow) CSenBoardBrokerDispatch(m_hwndHost);
        if (!pObj) return E_OUTOFMEMORY;
        const HRESULT hr = pObj->QueryInterface(riid, ppvObj);
        pObj->Release();
        return hr;
    }

    STDMETHODIMP LockServer(BOOL fLock) override {
        (void)fLock;
        return S_OK;
    }

private:
    std::atomic<LONG> m_cRef{1};
    HWND m_hwndHost{nullptr};
};

HWND CreateBrokerHostWindow(HINSTANCE hInstance, BrokerHostState *state) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = BrokerHostWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kBrokerHostWndClassName;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0,
        kBrokerHostWndClassName,
        L"",
        0,
        0, 0, 0, 0,
        HWND_MESSAGE,
        nullptr,
        hInstance,
        state
    );
    if (state) {
        state->hwnd = hwnd;
    }
    return hwnd;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)nCmdShow;
    EnablePerMonitorDpiAwareness();
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);

    std::wstring cmdLine = lpCmdLine ? lpCmdLine : L"";
    if (cmdLine.find(L"--uninstall") != std::wstring::npos || cmdLine.find(L"/uninstall") != std::wstring::npos) {
        bool quiet = (cmdLine.find(L"--quiet") != std::wstring::npos ||
                      cmdLine.find(L"/quiet") != std::wstring::npos ||
                      cmdLine.find(L"/S") != std::wstring::npos);
        return vielotus_win_installer::RunFullUninstallFlow(quiet);
    }
    if (cmdLine.find(L"--unregister-tsf") != std::wstring::npos || cmdLine.find(L"/unregister-tsf") != std::wstring::npos) {
        return vielotus_win_installer::RunInnoTsfUnregisterOnly();
    }
    if (cmdLine.find(L"--register-tsf") != std::wstring::npos || cmdLine.find(L"/register-tsf") != std::wstring::npos) {
        return PerformElevatedInnoTsfRegistration();
    }
    if (cmdLine.find(L"--install-msix-ime") != std::wstring::npos) {
        return PerformElevatedMsixTipProvisioning();
    }
    if (cmdLine.find(L"--silent") != std::wstring::npos ||
        cmdLine.find(L"/silent") != std::wstring::npos ||
        cmdLine.find(L"/SILENT") != std::wstring::npos ||
        cmdLine.find(L"/verysilent") != std::wstring::npos ||
        cmdLine.find(L"/VERYSILENT") != std::wstring::npos ||
        cmdLine.find(L"--quiet") != std::wstring::npos ||
        cmdLine.find(L"/quiet") != std::wstring::npos ||
        cmdLine.find(L"/S") != std::wstring::npos) {
        int rc = 0;
        if (vielotus_win_installer::IsProcessElevated()) {
            rc = PerformElevatedMsixTipProvisioning();
        } else {
            rc = RunElevatedSelfCommand(L"--install-msix-ime", 60000);
        }
        if (rc == 0) {
            ResetWinLangListCleanStamp();
            InvokeTipActivateUserProfiles(true);
        }
        return rc;
    }

    const bool isStartupMode = (cmdLine.find(L"--startup") != std::wstring::npos ||
                                cmdLine.find(L"/startup") != std::wstring::npos ||
                                cmdLine.find(L"--tray") != std::wstring::npos ||
                                cmdLine.find(L"/tray") != std::wstring::npos);
    const bool isExplicitSettings = (cmdLine.find(L"--settings") != std::wstring::npos ||
                                     cmdLine.find(L"/settings") != std::wstring::npos);
    const bool isActivateCmd = (cmdLine.find(L"--activate") != std::wstring::npos ||
                                cmdLine.find(L"/activate") != std::wstring::npos);
    const bool isDeactivateCmd = (cmdLine.find(L"--deactivate") != std::wstring::npos ||
                                  cmdLine.find(L"/deactivate") != std::wstring::npos);
    const bool isCheckConflictsCmd = (cmdLine.find(L"--check-conflicts") != std::wstring::npos ||
                                      cmdLine.find(L"/check-conflicts") != std::wstring::npos);
    const bool isResolveConflictsCmd = (cmdLine.find(L"--resolve-conflicts") != std::wstring::npos ||
                                        cmdLine.find(L"/resolve-conflicts") != std::wstring::npos);
    const bool isCloseConflictsElevatedCmd = (cmdLine.find(L"--close-conflicts-elevated") != std::wstring::npos ||
                                              cmdLine.find(L"/close-conflicts-elevated") != std::wstring::npos);
    int clipConvertMode = -1;
    if (cmdLine.find(L"--convert-clipboard-nfd") != std::wstring::npos) {
        clipConvertMode = 0;
    } else if (cmdLine.find(L"--convert-clipboard-tcvn3") != std::wstring::npos) {
        clipConvertMode = 1;
    } else if (cmdLine.find(L"--convert-clipboard-vni") != std::wstring::npos) {
        clipConvertMode = 2;
    } else if (cmdLine.find(L"--convert-clipboard-strip") != std::wstring::npos) {
        clipConvertMode = 3;
    } else if (cmdLine.find(L"--convert-clipboard-upper") != std::wstring::npos) {
        clipConvertMode = 4;
    } else if (cmdLine.find(L"--convert-clipboard-lower") != std::wstring::npos) {
        clipConvertMode = 5;
    } else if (cmdLine.find(L"--convert-clipboard-title") != std::wstring::npos) {
        clipConvertMode = 6;
    } else if (cmdLine.find(L"--convert-clipboard-to-tcvn3") != std::wstring::npos) {
        clipConvertMode = 7;
    } else if (cmdLine.find(L"--convert-clipboard-to-vni") != std::wstring::npos) {
        clipConvertMode = 8;
    }

    if (isActivateCmd) {
        InvokeTipActivateUserProfiles(true);
        return 0;
    }
    if (isDeactivateCmd) {
        InvokeTipDeactivateUserProfiles();
        return 0;
    }
    if (isCloseConflictsElevatedCmd) {
        auto conflicts = vielotus_win_installer::DetectConflictingHookImes();
        auto res = vielotus_win_installer::CloseConflictingHookImesDetailed(conflicts);
        return res.allClosed ? 0 : 1;
    }
    if (isCheckConflictsCmd) {
        VieLotusWindowsPrefs prefs{};
        LoadVieLotusPrefs(prefs);
        if (vielotus_tsf_guard::NormalizeConflictPolicy(prefs.conflictPolicy) !=
            static_cast<uint32_t>(vielotus_tsf_guard::ConflictPolicy::Ignore)) {
            RunConflictResolutionPrompt(nullptr, prefs.uiLanguage, true);
        }
        return 0;
    }
    if (isResolveConflictsCmd) {
        VieLotusWindowsPrefs prefs{};
        LoadVieLotusPrefs(prefs);
        RunConflictResolutionPrompt(nullptr, prefs.uiLanguage, false);
        return 0;
    }
    if (clipConvertMode >= 0) {
        VieLotusWindowsPrefs prefs{};
        LoadVieLotusPrefs(prefs);
        ConvertWindowsClipboardCharset(nullptr, static_cast<uint32_t>(clipConvertMode), prefs.typingLanguage);
        return 0;
    }

    // Zero-background-process UX: legacy --startup / --tray launches clean up any stale Run entry and exit immediately.
    if (isStartupMode) {
        SyncStartWithWindowsRegistry(false);
        return 0;
    }

    // On-demand COM LocalServer32 broker mode (launched by rpcss for AppContainer / UWP / Win32 requests).
    const bool isComServerMode = (cmdLine.find(L"--com-server") != std::wstring::npos ||
                                  cmdLine.find(L"-Embedding") != std::wstring::npos ||
                                  cmdLine.find(L"/Embedding") != std::wstring::npos);
    if (isComServerMode) {
        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        InitBrokerComSecurity();

        BrokerHostState brokerState{};
        HWND hBrokerHost = CreateBrokerHostWindow(hInstance, &brokerState);
        if (hBrokerHost) {
            SetTimer(hBrokerHost, kTimerBrokerIdleExit, 10000, nullptr);
        }

        DWORD brokerCookie = 0;
        auto *pFactory = new (std::nothrow) CSenBoardBrokerFactory(hBrokerHost);
        if (pFactory) {
            CoRegisterClassObject(
                vielotus_broker::kClsidSenBoardSettingsBroker,
                pFactory,
                CLSCTX_LOCAL_SERVER,
                REGCLS_MULTIPLEUSE,
                &brokerCookie
            );
        }

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (brokerState.openSettingsRequested) {
            // Drain any duplicate WM_QUIT posted by racing broker commands/timers before entering UI loop.
            MSG quitMsg{};
            while (PeekMessageW(&quitMsg, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)) {}
            brokerState.settingsDialogActive = true;
            ShowVieLotusSettingsDialog(hInstance, nullptr, false, &InvokeTipActivateUserProfiles);
        }

        if (brokerCookie != 0) {
            CoRevokeClassObject(brokerCookie);
        }
        if (pFactory) {
            pFactory->Release();
        }
        if (hBrokerHost) {
            DestroyWindow(hBrokerHost);
        }
        if (SUCCEEDED(hrCo)) {
            CoUninitialize();
        }
        return 0;
    }

    // If invoked as VieLotus-Setup-*.exe (or with --setup), run the interactive Setup Wizard UI
    if (IsSetupExecutableInvocation(cmdLine)) {
        bool openSettings = false;
        if (!RunInteractiveSetupWizard(hInstance, openSettings)) {
            return 0;
        }
        SyncStartWithWindowsRegistry(false);
        if (!openSettings) {
            return 0;
        }
        std::wstring installedExe = GetProgramFilesInstallDir() + L"\\VieLotusSettings.exe";
        if (GetFileAttributesW(installedExe.c_str()) != INVALID_FILE_ATTRIBUTES) {
            ShellExecuteW(
                nullptr,
                L"open",
                installedExe.c_str(),
                L"--settings",
                GetProgramFilesInstallDir().c_str(),
                SW_SHOWNORMAL
            );
            return 0;
        }
    }

    // Fast-path single-instance wake for ALL interactive launches (<5ms, zero UAC, zero DLL load).
    if (WakeExistingSettingsWindow()) {
        return 0;
    }

    std::wstring exeDir = GetExecutableDir();
    std::wstring localDll = exeDir + L"\\VieLotusTIP.dll";
    std::wstring localDll32 = exeDir + L"\\VieLotusTIP32.dll";

    // Auto-provision MSIX package updates on interactive Store launch (never during --settings).
    if (!isExplicitSettings && !IsTipRegisteredAndUpToDate(localDll, localDll32)) {
        if (vielotus_win_installer::IsProcessElevated()) {
            PerformElevatedMsixTipProvisioning();
        } else {
            RunElevatedSelfCommand(L"--install-msix-ime", 30000);
        }
    }

    if (ResolveExistingTipDllPath().empty()) {
        VieLotusWindowsPrefs prefs{};
        LoadVieLotusPrefs(prefs);
        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
        MessageBoxW(
            nullptr,
            win_l10n::TrKey(
                uiLang,
                L"Kh\u00F4ng t\u00ECm th\u1EA5y t\u1EC7p nh\u00E2n b\u1ED9 g\u00F5 VieLotusTIP.dll.",
                L"Could not find VieLotusTIP.dll."
            ),
            L"SenBoard",
            MB_ICONERROR | MB_OK
        );
        return 1;
    }

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    InitBrokerComSecurity();
    BrokerHostState brokerState{};
    brokerState.settingsDialogActive = true;
    HWND hBrokerHost = CreateBrokerHostWindow(hInstance, &brokerState);
    DWORD brokerCookie = 0;
    auto *pFactory = new (std::nothrow) CSenBoardBrokerFactory(hBrokerHost);
    if (pFactory) {
        CoRegisterClassObject(
            vielotus_broker::kClsidSenBoardSettingsBroker,
            pFactory,
            CLSCTX_LOCAL_SERVER,
            REGCLS_MULTIPLEUSE,
            &brokerCookie
        );
    }

    ShowVieLotusSettingsDialog(hInstance, nullptr, false, &InvokeTipActivateUserProfiles);

    if (brokerCookie != 0) {
        CoRevokeClassObject(brokerCookie);
    }
    if (pFactory) {
        pFactory->Release();
    }
    if (hBrokerHost) {
        DestroyWindow(hBrokerHost);
    }
    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }
    return 0;
}
