/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <strsafe.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include "TsfGameGuardLogic.h"

namespace vielotus_win_installer {

struct ConflictingImeInfo {
    DWORD pid{0};
    std::wstring exeName{};
    std::wstring displayName{};
    bool isElevated{false};
};

struct CloseConflictingImesResult {
    bool allClosed{true};
    bool anyElevatedRemaining{false};
    std::vector<ConflictingImeInfo> remaining{};
};

struct StartupConflictEntry {
    HKEY root{nullptr};
    std::wstring subKey{};
    std::wstring valueName{};
    std::wstring command{};
    std::wstring displayName{};
    bool isShortcutFile{false};
};

inline bool IsCurrentProcessMediumOrHigherIl() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken) || !hToken) {
        return false;
    }
    DWORD isAppContainer = 0;
    DWORD cbAc = sizeof(isAppContainer);
    if (GetTokenInformation(hToken, TokenIsAppContainer, &isAppContainer, cbAc, &cbAc) && isAppContainer != 0) {
        CloseHandle(hToken);
        return false;
    }
    BYTE buf[128]{};
    DWORD cbLen = 0;
    bool mediumOrHigher = true;
    if (GetTokenInformation(hToken, TokenIntegrityLevel, buf, sizeof(buf), &cbLen)) {
        auto *til = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(buf);
        if (til && til->Label.Sid && IsValidSid(til->Label.Sid)) {
            const PUCHAR subCount = GetSidSubAuthorityCount(til->Label.Sid);
            if (subCount && *subCount > 0) {
                const DWORD rid = *GetSidSubAuthority(til->Label.Sid, static_cast<DWORD>(*subCount - 1));
                mediumOrHigher = (rid >= SECURITY_MANDATORY_MEDIUM_RID);
            }
        }
    }
    CloseHandle(hToken);
    return mediumOrHigher;
}

inline bool IsProcessElevatedByPid(DWORD pid) {
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) {
        // ERROR_ACCESS_DENIED usually indicates an elevated/protected process when caller is Medium-IL.
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    HANDLE hToken = nullptr;
    bool elevated = false;
    if (OpenProcessToken(hProc, TOKEN_QUERY, &hToken) && hToken) {
        TOKEN_ELEVATION te{};
        DWORD cb = sizeof(te);
        if (GetTokenInformation(hToken, TokenElevation, &te, sizeof(te), &cb)) {
            elevated = (te.TokenIsElevated != 0);
        }
        CloseHandle(hToken);
    }
    CloseHandle(hProc);
    return elevated;
}

inline const wchar_t *ResolveConflictingImeDisplayName(const std::wstring &lowerExe) {
    return vielotus_tsf_guard::ResolveConflictingHookImeDisplayNameW(lowerExe.c_str());
}

inline std::vector<ConflictingImeInfo> DetectConflictingHookImes() {
    std::vector<ConflictingImeInfo> found;
    if (!vielotus_tsf_guard::ShouldDetectCompetingImesInProcess(IsCurrentProcessMediumOrHigherIl())) {
        return found;
    }
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return found;
    }
    const DWORD selfPid = GetCurrentProcessId();
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (pe.th32ProcessID == selfPid) {
                continue;
            }
            const wchar_t *label = vielotus_tsf_guard::ResolveConflictingHookImeDisplayNameW(pe.szExeFile);
            if (label) {
                const bool elevated = IsProcessElevatedByPid(pe.th32ProcessID);
                found.push_back(ConflictingImeInfo{pe.th32ProcessID, pe.szExeFile, label, elevated});
            }
        } while (Process32NextW(hSnap, &pe));
    }
    CloseHandle(hSnap);
    return found;
}

inline std::wstring ExtractExeNameFromCommandLine(const std::wstring &cmd) {
    size_t i = 0;
    while (i < cmd.size() && (cmd[i] == L' ' || cmd[i] == L'\t')) ++i;
    if (i >= cmd.size()) return L"";
    std::wstring pathPart;
    if (cmd[i] == L'"') {
        size_t endQ = cmd.find(L'"', i + 1);
        pathPart = (endQ != std::wstring::npos) ? cmd.substr(i + 1, endQ - i - 1) : cmd.substr(i + 1);
    } else {
        size_t exePos = cmd.find(L".exe", i);
        size_t exePosUpper = cmd.find(L".EXE", i);
        size_t chosen = (exePos != std::wstring::npos && (exePosUpper == std::wstring::npos || exePos < exePosUpper)) ? exePos : exePosUpper;
        if (chosen != std::wstring::npos) {
            pathPart = cmd.substr(i, (chosen + 4) - i);
        } else {
            size_t sp = cmd.find(L' ', i);
            pathPart = (sp != std::wstring::npos) ? cmd.substr(i, sp - i) : cmd.substr(i);
        }
    }
    size_t slash = pathPart.find_last_of(L"\\/");
    return (slash != std::wstring::npos) ? pathPart.substr(slash + 1) : pathPart;
}

inline std::vector<StartupConflictEntry> DetectConflictingStartupEntries() {
    std::vector<StartupConflictEntry> found;
    auto scanRunKey = [&](HKEY root, const wchar_t *subKey, REGSAM wowFlag) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, subKey, 0, KEY_READ | wowFlag, &hKey) != ERROR_SUCCESS || !hKey) {
            return;
        }
        WCHAR valName[512]{};
        WCHAR valData[2048]{};
        for (DWORD idx = 0; ; ++idx) {
            DWORD nameLen = static_cast<DWORD>(sizeof(valName) / sizeof(valName[0]));
            DWORD dataLen = static_cast<DWORD>(sizeof(valData));
            DWORD type = 0;
            LSTATUS st = RegEnumValueW(hKey, idx, valName, &nameLen, nullptr, &type, reinterpret_cast<LPBYTE>(valData), &dataLen);
            if (st != ERROR_SUCCESS) break;
            if (type != REG_SZ && type != REG_EXPAND_SZ) continue;
            valData[(sizeof(valData) / sizeof(valData[0])) - 1] = L'\0';
            std::wstring exe = ExtractExeNameFromCommandLine(valData);
            const wchar_t *label = vielotus_tsf_guard::ResolveConflictingHookImeDisplayNameW(exe.c_str());
            if (label) {
                found.push_back(StartupConflictEntry{root, subKey, valName, valData, label, false});
            }
        }
        RegCloseKey(hKey);
    };
    scanRunKey(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0);
    scanRunKey(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", KEY_WOW64_64KEY);
    scanRunKey(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", KEY_WOW64_32KEY);

    auto scanStartupFolder = [&](int csidl) {
        WCHAR dir[MAX_PATH]{};
        if (!SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, dir))) return;
        std::wstring pattern = std::wstring(dir) + L"\\*.lnk";
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return;
        do {
            std::wstring fname(fd.cFileName);
            std::wstring pseudoExe = fname.substr(0, fname.size() >= 4 ? fname.size() - 4 : fname.size()) + L".exe";
            const wchar_t *label = vielotus_tsf_guard::ResolveConflictingHookImeDisplayNameW(pseudoExe.c_str());
            if (label) {
                found.push_back(StartupConflictEntry{
                    nullptr, dir, fname, std::wstring(dir) + L"\\" + fname, label, true
                });
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    };
    scanStartupFolder(CSIDL_STARTUP);
    scanStartupFolder(CSIDL_COMMON_STARTUP);
    return found;
}

inline std::wstring FormatConflictingStartupNames(const std::vector<StartupConflictEntry> &items) {
    std::vector<std::wstring> uniqueNames;
    for (const auto &item : items) {
        bool dup = false;
        for (const auto &u : uniqueNames) {
            if (u == item.displayName) {
                dup = true;
                break;
            }
        }
        if (!dup) uniqueNames.push_back(item.displayName);
    }
    std::wstring joined;
    for (size_t i = 0; i < uniqueNames.size(); ++i) {
        if (i > 0) joined += L", ";
        joined += uniqueNames[i];
    }
    return joined;
}

inline std::wstring FormatConflictingImeNames(const std::vector<ConflictingImeInfo> &items) {
    std::vector<std::wstring> uniqueNames;
    for (const auto &item : items) {
        bool dup = false;
        for (const auto &u : uniqueNames) {
            if (u == item.displayName) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            uniqueNames.push_back(item.displayName);
        }
    }
    std::wstring joined;
    for (size_t i = 0; i < uniqueNames.size(); ++i) {
        if (i > 0) joined += L", ";
        joined += uniqueNames[i];
    }
    return joined;
}

inline bool IsAnyConflictingImeElevated(const std::vector<ConflictingImeInfo> &items) {
    for (const auto &item : items) {
        if (item.isElevated) return true;
    }
    return false;
}

inline CloseConflictingImesResult CloseConflictingHookImesDetailed(const std::vector<ConflictingImeInfo> &items) {
    CloseConflictingImesResult result{};
    if (items.empty()) {
        return result;
    }
    struct EnumCtx {
        const std::vector<ConflictingImeInfo> *list;
        static BOOL CALLBACK EnumProc(HWND hwnd, LPARAM lp) {
            auto *c = reinterpret_cast<EnumCtx *>(lp);
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            for (const auto &item : *(c->list)) {
                if (item.pid == pid) {
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    break;
                }
            }
            return TRUE;
        }
    } ctx{&items};

    // Gracefully request closure via WM_CLOSE only (never force-kill another user's IME silently).
    EnumWindows(&EnumCtx::EnumProc, reinterpret_cast<LPARAM>(&ctx));

    for (int attempt = 0; attempt < 10; ++attempt) {
        Sleep(100);
        auto current = DetectConflictingHookImes();
        result.remaining.clear();
        for (const auto &item : items) {
            for (const auto &cur : current) {
                if (cur.pid == item.pid) {
                    result.remaining.push_back(cur);
                    break;
                }
            }
        }
        if (result.remaining.empty()) {
            result.allClosed = true;
            result.anyElevatedRemaining = false;
            return result;
        }
    }
    result.allClosed = false;
    result.anyElevatedRemaining = IsAnyConflictingImeElevated(result.remaining);
    return result;
}

inline bool CloseConflictingHookImes(const std::vector<ConflictingImeInfo> &items) {
    return CloseConflictingHookImesDetailed(items).allClosed;
}

inline bool GrantAppContainerReadExecuteAcl(const std::wstring &targetPath) {
    if (targetPath.empty()) return false;
    PSID sidAllApps = nullptr;
    PSID sidRestrictedApps = nullptr;
    BOOL ok1 = ConvertStringSidToSidW(L"S-1-15-2-1", &sidAllApps);
    BOOL ok2 = ConvertStringSidToSidW(L"S-1-15-2-2", &sidRestrictedApps);

    EXPLICIT_ACCESSW ea[2] = {};
    ULONG count = 0;
    auto addSid = [&](PSID sid) {
        if (!sid) return;
        EXPLICIT_ACCESSW &entry = ea[count++];
        entry.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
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
        std::wstring mutablePath = targetPath;
        DWORD status = GetNamedSecurityInfoW(
            mutablePath.c_str(),
            SE_FILE_OBJECT,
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
                status = SetNamedSecurityInfoW(
                    mutablePath.data(),
                    SE_FILE_OBJECT,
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
    return succeeded;
}

static constexpr const wchar_t *kUninstallRegSubKey =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\VieLotusIM";
static constexpr const wchar_t *kInnoUninstallRegSubKey =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{C7B08E9D-4762-4C97-8B1F-522197A598DE}_is1";
static constexpr const wchar_t *kNsisUninstallRegSubKey =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SenBoard_VieLotusIM";
static constexpr const wchar_t *kLegacyInnoUninstallRegSubKey =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{8E2A7B44-5A1F-4B82-9B7C-123456789ABC}_is1";
static constexpr const wchar_t *kTipClsidInprocSubKey =
    L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DE}\\InprocServer32";
static constexpr const wchar_t *kTipClsidRootSubKey =
    L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DE}";
static constexpr const wchar_t *kLegacyTipClsidInprocSubKey =
    L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DC}\\InprocServer32";
static constexpr const wchar_t *kLegacyTipClsidRootSubKey =
    L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DC}";
static constexpr const wchar_t *kLegacy2TipClsidInprocSubKey =
    L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DD}\\InprocServer32";
static constexpr const wchar_t *kLegacy2TipClsidRootSubKey =
    L"SOFTWARE\\Classes\\CLSID\\{C7B08E9D-4762-4C97-8B1F-522197A598DD}";

inline std::wstring GetInstallDir() {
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

inline bool IsProcessElevated() {
    BOOL isMember = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(
            &ntAuthority, 2,
            SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS,
            0, 0, 0, 0, 0, 0,
            &adminGroup)) {
        if (!CheckTokenMembership(nullptr, adminGroup, &isMember)) {
            isMember = FALSE;
        }
        FreeSid(adminGroup);
    }
    return isMember != FALSE;
}

inline bool HasValidUninstallStringInKey(HKEY hRoot, const wchar_t *subKey) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            hRoot,
            subKey,
            0,
            KEY_READ | KEY_WOW64_64KEY,
            &hKey
        ) != ERROR_SUCCESS || !hKey) {
        return false;
    }
    WCHAR uninstallCmd[MAX_PATH * 2] = {};
    DWORD cb = sizeof(uninstallCmd);
    DWORD type = 0;
    const bool ok = (RegQueryValueExW(hKey, L"UninstallString", nullptr, &type, reinterpret_cast<LPBYTE>(uninstallCmd), &cb) == ERROR_SUCCESS &&
                     uninstallCmd[0] != L'\0');
    RegCloseKey(hKey);
    return ok;
}

inline bool IsUninstallEntryRegistered() {
    if (HasValidUninstallStringInKey(HKEY_LOCAL_MACHINE, kInnoUninstallRegSubKey) ||
        HasValidUninstallStringInKey(HKEY_LOCAL_MACHINE, kNsisUninstallRegSubKey)) {
        return true;
    }
    if (!HasValidUninstallStringInKey(HKEY_LOCAL_MACHINE, kUninstallRegSubKey)) {
        return false;
    }
    std::wstring uninstExe = GetInstallDir() + L"\\Uninstall-VieLotusIM.exe";
    DWORD attrs = GetFileAttributesW(uninstExe.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY));
}

inline void CloseRunningSettingsAndTrayWindow() {
    HWND hFb = FindWindowW(L"VieLotusFeedbackDialogWndClass", nullptr);
    if (hFb && IsWindow(hFb)) {
        SendMessageTimeoutW(hFb, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, 1500, nullptr);
    }
    HWND hWnd = FindWindowW(L"VieLotusBentoSettingsWndClass", nullptr);
    if (hWnd && IsWindow(hWnd)) {
        SendMessageTimeoutW(hWnd, WM_USER + 199, 0, 0, SMTO_ABORTIFHUNG, 2000, nullptr);
        Sleep(150);
    }
}

inline void CreateShortcutLink(
    const std::wstring &shortcutPath,
    const std::wstring &targetPath,
    const std::wstring &arguments,
    const std::wstring &workingDir,
    const std::wstring &description,
    const std::wstring &iconPath = L""
) {
    IShellLinkW *pLink = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&pLink))) && pLink) {
        pLink->SetPath(targetPath.c_str());
        if (!arguments.empty()) {
            pLink->SetArguments(arguments.c_str());
        }
        if (!workingDir.empty()) {
            pLink->SetWorkingDirectory(workingDir.c_str());
        }
        if (!description.empty()) {
            pLink->SetDescription(description.c_str());
        }
        if (!iconPath.empty() && GetFileAttributesW(iconPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            pLink->SetIconLocation(iconPath.c_str(), 0);
        } else {
            pLink->SetIconLocation(targetPath.c_str(), 0);
        }

        IPersistFile *pPersist = nullptr;
        if (SUCCEEDED(pLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&pPersist))) && pPersist) {
            pPersist->Save(shortcutPath.c_str(), TRUE);
            pPersist->Release();
        }
        pLink->Release();
    }
}

inline bool IsRunningFromMsixPackage() {
    if (HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll")) {
        using PFN_GetCurrentPackageFullName = LONG(WINAPI *)(UINT32 *, PWSTR);
        FARPROC rawFn = GetProcAddress(hKernel32, "GetCurrentPackageFullName");
        auto pfnGetPkg = reinterpret_cast<PFN_GetCurrentPackageFullName>(reinterpret_cast<void *>(rawFn));
        if (pfnGetPkg) {
            UINT32 len = 0;
            const LONG rc = pfnGetPkg(&len, nullptr);
            if (rc == ERROR_INSUFFICIENT_BUFFER || (rc == ERROR_SUCCESS && len > 0)) {
                return true;
            }
        }
    }
    WCHAR selfPath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, selfPath, MAX_PATH) > 0) {
        std::wstring lower(selfPath);
        for (WCHAR &ch : lower) {
            if (ch >= L'A' && ch <= L'Z') {
                ch = static_cast<WCHAR>(ch + (L'a' - L'A'));
            }
        }
        if (lower.find(L"\\windowsapps\\") != std::wstring::npos) {
            return true;
        }
    }
    return false;
}

inline void RemoveClassicStartMenuAndDesktopShortcuts() {
    WCHAR commonProgs[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_PROGRAMS, nullptr, 0, commonProgs)) && commonProgs[0] != L'\0') {
        std::wstring legacyDir = std::wstring(commonProgs) + L"\\Sen Vi\u1EC7t (VieLotusIM)";
        DeleteFileW((legacyDir + L"\\C\u00E0i \u0111\u1EB7t Sen Vi\u1EC7t (VieLotusIM).lnk").c_str());
        DeleteFileW((legacyDir + L"\\G\u1EE1 c\u00E0i \u0111\u1EB7t Sen Vi\u1EC7t (VieLotusIM).lnk").c_str());
        RemoveDirectoryW(legacyDir.c_str());
        DeleteFileW((std::wstring(commonProgs) + L"\\Sen Vi\u1EC7t (VieLotusIM).lnk").c_str());

        std::wstring groupDir = std::wstring(commonProgs) + L"\\SenBoard";
        DeleteFileW((groupDir + L"\\C\u00E0i \u0111\u1EB7t SenBoard (VieLotus).lnk").c_str());
        DeleteFileW((groupDir + L"\\G\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard.lnk").c_str());
        RemoveDirectoryW(groupDir.c_str());
        DeleteFileW((std::wstring(commonProgs) + L"\\SenBoard.lnk").c_str());
    }
    WCHAR commonDesktop[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_DESKTOPDIRECTORY, nullptr, 0, commonDesktop)) && commonDesktop[0] != L'\0') {
        DeleteFileW((std::wstring(commonDesktop) + L"\\Sen Vi\u1EC7t (VieLotusIM).lnk").c_str());
        DeleteFileW((std::wstring(commonDesktop) + L"\\SenBoard.lnk").c_str());
    }
}

inline void RegisterWindowsInstalledAppAndShortcuts(const std::wstring &installDir, bool isMsixPackage = false) {
    std::wstring uninstallerExe = installDir + L"\\Uninstall-VieLotusIM.exe";
    std::wstring settingsExe = installDir + L"\\VieLotusSettings.exe";
    std::wstring icoFile = installDir + L"\\VieLotusIM.ico";
    std::wstring assetsDir = installDir + L"\\assets";
    CreateDirectoryW(assetsDir.c_str(), nullptr);

    if (isMsixPackage) {
        // Microsoft Store (MSIX) already registers its own Start Menu app tile and Settings > Installed apps
        // entry via AppxManifest.xml. Clean up any legacy classic Win32 shortcuts/uninstall keys to prevent
        // duplicate Sen Viet icons in Start Menu, Windows Search, and Installed Apps.
        DeleteFileW(uninstallerExe.c_str());
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kUninstallRegSubKey, KEY_WOW64_64KEY, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kInnoUninstallRegSubKey, KEY_WOW64_64KEY, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacyInnoUninstallRegSubKey, KEY_WOW64_64KEY, 0);
        RemoveClassicStartMenuAndDesktopShortcuts();
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
        return;
    }

    WCHAR selfPath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, selfPath, MAX_PATH) > 0) {
        CopyFileW(selfPath, uninstallerExe.c_str(), FALSE);
        if (GetFileAttributesW(settingsExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
            CopyFileW(selfPath, settingsExe.c_str(), FALSE);
        }
    }

    std::wstring iconExe = (GetFileAttributesW(settingsExe.c_str()) != INVALID_FILE_ATTRIBUTES)
                               ? settingsExe
                               : uninstallerExe;
    std::wstring displayIcon = (GetFileAttributesW(icoFile.c_str()) != INVALID_FILE_ATTRIBUTES)
                                   ? icoFile
                                   : (iconExe + L",0");
    std::wstring uninstallCmd = L"\"" + uninstallerExe + L"\" --uninstall";
    std::wstring quietUninstallCmd = L"\"" + uninstallerExe + L"\" --uninstall --quiet";
    std::wstring modifyCmd = L"\"" + iconExe + L"\" --settings";

    // Remove any Inno Setup uninstall keys if present to avoid duplicate entries in Installed Apps
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kInnoUninstallRegSubKey, KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacyInnoUninstallRegSubKey, KEY_WOW64_64KEY, 0);

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_LOCAL_MACHINE,
            kUninstallRegSubKey,
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE | KEY_WOW64_64KEY,
            nullptr,
            &hKey,
            nullptr
        ) == ERROR_SUCCESS && hKey) {
        static const WCHAR kDisplayName[] = L"SenBoard";
        static const WCHAR kDisplayVersion[] = L"2.1.8";
        static const WCHAR kPublisher[] = L"SenBoard";
        static const WCHAR kUrlInfo[] = L"https://senboard.app";

        RegSetValueExW(hKey, L"DisplayName", 0, REG_SZ, reinterpret_cast<const BYTE *>(kDisplayName), static_cast<DWORD>(sizeof(kDisplayName)));
        RegSetValueExW(hKey, L"DisplayVersion", 0, REG_SZ, reinterpret_cast<const BYTE *>(kDisplayVersion), static_cast<DWORD>(sizeof(kDisplayVersion)));
        RegSetValueExW(hKey, L"Publisher", 0, REG_SZ, reinterpret_cast<const BYTE *>(kPublisher), static_cast<DWORD>(sizeof(kPublisher)));
        RegSetValueExW(hKey, L"URLInfoAbout", 0, REG_SZ, reinterpret_cast<const BYTE *>(kUrlInfo), static_cast<DWORD>(sizeof(kUrlInfo)));
        RegSetValueExW(hKey, L"DisplayIcon", 0, REG_SZ, reinterpret_cast<const BYTE *>(displayIcon.c_str()), static_cast<DWORD>((displayIcon.size() + 1) * sizeof(WCHAR)));
        RegSetValueExW(hKey, L"InstallLocation", 0, REG_SZ, reinterpret_cast<const BYTE *>(installDir.c_str()), static_cast<DWORD>((installDir.size() + 1) * sizeof(WCHAR)));
        RegSetValueExW(hKey, L"UninstallString", 0, REG_SZ, reinterpret_cast<const BYTE *>(uninstallCmd.c_str()), static_cast<DWORD>((uninstallCmd.size() + 1) * sizeof(WCHAR)));
        RegSetValueExW(hKey, L"QuietUninstallString", 0, REG_SZ, reinterpret_cast<const BYTE *>(quietUninstallCmd.c_str()), static_cast<DWORD>((quietUninstallCmd.size() + 1) * sizeof(WCHAR)));
        RegSetValueExW(hKey, L"ModifyPath", 0, REG_SZ, reinterpret_cast<const BYTE *>(modifyCmd.c_str()), static_cast<DWORD>((modifyCmd.size() + 1) * sizeof(WCHAR)));

        DWORD one = 1;
        DWORD estimatedSizeKb = 9600;
        RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&one), sizeof(one));
        RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&one), sizeof(one));
        RegSetValueExW(hKey, L"EstimatedSize", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&estimatedSizeKb), sizeof(estimatedSizeKb));

        SYSTEMTIME st{};
        GetLocalTime(&st);
        WCHAR dateBuf[16] = {};
        StringCchPrintfW(dateBuf, 16, L"%04u%02u%02u", st.wYear, st.wMonth, st.wDay);
        RegSetValueExW(hKey, L"InstallDate", 0, REG_SZ, reinterpret_cast<const BYTE *>(dateBuf), static_cast<DWORD>((wcslen(dateBuf) + 1) * sizeof(WCHAR)));

        RegCloseKey(hKey);
    }

    // Create Start Menu Program Group & Shortcuts
    WCHAR commonProgs[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_PROGRAMS, nullptr, 0, commonProgs)) && commonProgs[0] != L'\0') {
        std::wstring groupDir = std::wstring(commonProgs) + L"\\SenBoard";
        CreateDirectoryW(groupDir.c_str(), nullptr);
        CreateShortcutLink(
            groupDir + L"\\C\u00E0i \u0111\u1EB7t SenBoard.lnk",
            iconExe,
            L"--settings",
            installDir,
            L"M\u1EDF b\u1EA3ng \u0111i\u1EC1u khi\u1EC3n SenBoard",
            icoFile
        );
        CreateShortcutLink(
            groupDir + L"\\G\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard.lnk",
            uninstallerExe,
            L"--uninstall",
            installDir,
            L"G\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard",
            icoFile
        );
        CreateShortcutLink(
            std::wstring(commonProgs) + L"\\SenBoard.lnk",
            iconExe,
            L"--settings",
            installDir,
            L"M\u1EDF b\u1EA3ng \u0111i\u1EC1u khi\u1EC3n SenBoard",
            icoFile
        );
    }

    WCHAR commonDesktop[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_DESKTOPDIRECTORY, nullptr, 0, commonDesktop)) && commonDesktop[0] != L'\0') {
        CreateShortcutLink(
            std::wstring(commonDesktop) + L"\\SenBoard.lnk",
            iconExe,
            L"--settings",
            installDir,
            L"M\u1EDF b\u1EA3ng \u0111i\u1EC1u khi\u1EC3n SenBoard",
            icoFile
        );
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

inline void UnregisterTsfAndCleanUserProfileState(const std::wstring &installDir) {
    CloseRunningSettingsAndTrayWindow();

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // 1. Switch current keyboard layout back to US English (0x04090409)
    HKL hklUS = LoadKeyboardLayoutW(L"00000409", KLF_ACTIVATE);
    if (hklUS) {
        ActivateKeyboardLayout(hklUS, KLF_SETFORPROCESS);
    }

    // 2. Unregister TSF profiles and COM server
    std::wstring tipDll = installDir + L"\\VieLotusTIP.dll";
    HMODULE hDll = LoadLibraryW(tipDll.c_str());
    if (hDll) {
        using PFN_RundllEntryW = void(CALLBACK *)(HWND, HINSTANCE, LPWSTR, int);
        using PFN_DllUnregisterServer = HRESULT(STDAPICALLTYPE *)(void);
        FARPROC rawDeact = GetProcAddress(hDll, "DeactivateUserProfilesW");
        auto pfnDeact = reinterpret_cast<PFN_RundllEntryW>(reinterpret_cast<void *>(rawDeact));
        if (pfnDeact) {
            pfnDeact(nullptr, hDll, const_cast<LPWSTR>(L""), SW_HIDE);
        }
        FARPROC rawUnreg = GetProcAddress(hDll, "DllUnregisterServer");
        auto pfnUnreg = reinterpret_cast<PFN_DllUnregisterServer>(reinterpret_cast<void *>(rawUnreg));
        if (pfnUnreg) {
            pfnUnreg();
        }
        FreeLibrary(hDll);
    }

    // 3. Clean up HKLM (both 64-bit native & 32-bit WOW6432Node) & HKCU Registry entries
    for (REGSAM view : { static_cast<REGSAM>(KEY_WOW64_64KEY), static_cast<REGSAM>(KEY_WOW64_32KEY) }) {
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kTipClsidInprocSubKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kTipClsidRootSubKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacyTipClsidInprocSubKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacyTipClsidRootSubKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacy2TipClsidInprocSubKey, view, 0);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacy2TipClsidRootSubKey, view, 0);
    }
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kUninstallRegSubKey, KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kLegacyInnoUninstallRegSubKey, KEY_WOW64_64KEY, 0);

    HKEY hSubKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Keyboard Layout\\Substitutes", 0, KEY_SET_VALUE, &hSubKey) == ERROR_SUCCESS && hSubKey) {
        RegDeleteValueW(hSubKey, L"0000042a");
        RegDeleteValueW(hSubKey, L"0000042A");
        RegDeleteValueW(hSubKey, L"d001042a");
        RegDeleteValueW(hSubKey, L"d001042A");
        RegCloseKey(hSubKey);
    }
    HKEY hRunKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hRunKey) == ERROR_SUCCESS && hRunKey) {
        RegDeleteValueW(hRunKey, L"VieLotusIM");
        RegCloseKey(hRunKey);
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\VieLotusIM\\AppBypass");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\VieLotusIM");

    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }
}

inline int RunInnoTsfUnregisterOnly() {
    std::wstring installDir = GetInstallDir();
    WCHAR exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        std::wstring s(exePath);
        size_t pos = s.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            std::wstring siblingDir = s.substr(0, pos);
            if (GetFileAttributesW((siblingDir + L"\\VieLotusTIP.dll").c_str()) != INVALID_FILE_ATTRIBUTES) {
                installDir = siblingDir;
            }
        }
    }
    UnregisterTsfAndCleanUserProfileState(installDir);
    DeleteFileW((installDir + L"\\Uninstall-VieLotusIM.exe").c_str());
    return 0;
}

inline int RunFullUninstallFlow(bool quiet) {
    if (!IsProcessElevated()) {
        WCHAR selfPath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, selfPath, MAX_PATH) == 0) return 1;
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"runas";
        sei.lpFile = selfPath;
        sei.lpParameters = quiet ? L"--uninstall --quiet" : L"--uninstall";
        sei.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&sei) && sei.hProcess) {
            WaitForSingleObject(sei.hProcess, 60000);
            DWORD exitCode = 0;
            GetExitCodeProcess(sei.hProcess, &exitCode);
            CloseHandle(sei.hProcess);
            return static_cast<int>(exitCode);
        }
        return 1;
    }

    if (!quiet) {
        int ans = MessageBoxW(
            nullptr,
            L"B\u1EA1n c\u00F3 ch\u1EAFc ch\u1EAFn mu\u1ED1n g\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard kh\u1ECFi m\u00E1y t\u00EDnh kh\u00F4ng?",
            L"G\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard",
            MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2 | MB_SETFOREGROUND
        );
        if (ans != IDYES) {
            return 0;
        }
    }

    std::wstring installDir = GetInstallDir();
    UnregisterTsfAndCleanUserProfileState(installDir);

    // 4. Remove Start Menu & Desktop shortcuts
    RemoveClassicStartMenuAndDesktopShortcuts();

    // 5. Delete files in C:\Program Files\VieLotusIM (or schedule reboot removal for any locked DLL)
    std::wstring pattern = installDir + L"\\*";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring fullPath = installDir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                std::wstring subPattern = fullPath + L"\\*";
                WIN32_FIND_DATAW subFd{};
                HANDLE hSub = FindFirstFileW(subPattern.c_str(), &subFd);
                if (hSub != INVALID_HANDLE_VALUE) {
                    do {
                        if (wcscmp(subFd.cFileName, L".") == 0 || wcscmp(subFd.cFileName, L"..") == 0) continue;
                        std::wstring subFile = fullPath + L"\\" + subFd.cFileName;
                        if (!DeleteFileW(subFile.c_str())) {
                            MoveFileExW(subFile.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                        }
                    } while (FindNextFileW(hSub, &subFd));
                    FindClose(hSub);
                }
                if (!RemoveDirectoryW(fullPath.c_str())) {
                    MoveFileExW(fullPath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                }
            } else {
                if (!DeleteFileW(fullPath.c_str())) {
                    MoveFileExW(fullPath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
                }
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    if (!RemoveDirectoryW(installDir.c_str())) {
        MoveFileExW(installDir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }

    if (!quiet) {
        MessageBoxW(
            nullptr,
            L"\u0110\u00E3 g\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard kh\u1ECFi h\u1EC7 th\u1ED1ng th\u00E0nh c\u00F4ng.",
            L"G\u1EE1 c\u00E0i \u0111\u1EB7t SenBoard",
            MB_ICONINFORMATION | MB_OK | MB_SETFOREGROUND
        );
    }
    return 0;
}

} // namespace vielotus_win_installer
