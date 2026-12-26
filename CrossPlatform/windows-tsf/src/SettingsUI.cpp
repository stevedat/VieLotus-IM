// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <objidl.h>
#include <msctf.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <sddl.h>
#include <strsafe.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "SettingsUI.h"
#include "TsfGameGuardLogic.h"
#include "WinL10n.h"
#include "WinRtlLayout.h"
#include "WinUpdater.h"
#include "WindowsNativeEngine.h"
#include "vielotus_win_installer.h"

#ifndef WS_EX_LAYOUTRTL
#define WS_EX_LAYOUTRTL 0x00400000L
#endif
#ifndef WS_EX_NOINHERITLAYOUT
#define WS_EX_NOINHERITLAYOUT 0x00100000L
#endif
#ifndef TPM_LAYOUTRTL
#define TPM_LAYOUTRTL 0x8000L
#endif
#ifndef MB_RTLREADING
#define MB_RTLREADING 0x00100000L
#endif
#ifndef MB_RIGHT
#define MB_RIGHT 0x00080000L
#endif

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

#ifndef PIPE_REJECT_REMOTE_CLIENTS
#define PIPE_REJECT_REMOTE_CLIENTS 0x00000008
#endif

#ifndef TF_PROFILETYPE_INPUTPROCESSOR
#define TF_PROFILETYPE_INPUTPROCESSOR 1
#endif
#ifndef TF_INVALID_COOKIE
#define TF_INVALID_COOKIE ((DWORD)(-1))
#endif

namespace {

using namespace Gdiplus;

static constexpr LANGID kViLangId = 0x042A;
static constexpr UINT_PTR kTimerIdSyncPrefs = 101;
static constexpr UINT kWmVieLotusUpdateCheckDone = WM_APP + 0x60;
static constexpr UINT kWmVieLotusUpdateProgress = WM_APP + 0x61;
static constexpr UINT kWmVieLotusUpdateDownloadDone = WM_APP + 0x62;
static constexpr const wchar_t *kUpdateWndClassName = L"VieLotusUpdateDialogWndClass";

struct AsyncUpdateCheckResult {
    bool ok{false};
    bool updateAvailable{false};
    vielotus_win_updater::WinUpdateManifest manifest{};
    std::string error{};
};

struct AsyncUpdateProgressMsg {
    int percent{0};
    uint64_t downloadedBytes{0};
    uint64_t totalBytes{0};
};

struct AsyncUpdateDownloadResult {
    bool ok{false};
    std::wstring installerPath{};
    std::string error{};
};

struct UpdateCheckThreadCtx {
    HWND targetHwnd{nullptr};
    std::shared_ptr<std::atomic<bool>> cancelFlag{};
};

struct UpdateDownloadThreadCtx {
    HWND targetHwnd{nullptr};
    vielotus_win_updater::WinUpdateManifest manifest{};
    std::shared_ptr<std::atomic<bool>> cancelFlag{};
};

static DWORD WINAPI UpdateCheckThreadProc(LPVOID param) {
    std::unique_ptr<UpdateCheckThreadCtx> ctx(reinterpret_cast<UpdateCheckThreadCtx *>(param));
    if (!ctx || !ctx->targetHwnd) return 0;
    auto *res = new AsyncUpdateCheckResult();
    res->ok = vielotus_win_updater::CheckForWindowsUpdateSync(
        vielotus_win_updater::kCurrentAppVersionUtf8,
        res->manifest,
        res->updateAvailable,
        res->error
    );
    if (ctx->cancelFlag && ctx->cancelFlag->load()) {
        delete res;
        return 0;
    }
    if (!IsWindow(ctx->targetHwnd) ||
        !PostMessageW(ctx->targetHwnd, kWmVieLotusUpdateCheckDone, 0, reinterpret_cast<LPARAM>(res))) {
        delete res;
    }
    return 0;
}

static void StartBackgroundUpdateCheck(HWND targetHwnd, const std::shared_ptr<std::atomic<bool>> &cancelFlag) {
    if (!targetHwnd || !IsWindow(targetHwnd)) return;
    auto *ctx = new UpdateCheckThreadCtx();
    ctx->targetHwnd = targetHwnd;
    ctx->cancelFlag = cancelFlag;
    HANDLE hThread = CreateThread(nullptr, 0, &UpdateCheckThreadProc, ctx, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        delete ctx;
    }
}

static DWORD WINAPI UpdateDownloadThreadProc(LPVOID param) {
    std::unique_ptr<UpdateDownloadThreadCtx> ctx(reinterpret_cast<UpdateDownloadThreadCtx *>(param));
    if (!ctx || !ctx->targetHwnd) return 0;
    auto *res = new AsyncUpdateDownloadResult();
    int lastPostedPct = -1;
    ULONGLONG lastPostTick = 0;
    res->ok = vielotus_win_updater::DownloadAndVerifyWindowsUpdate(
        ctx->manifest,
        ctx->cancelFlag ? ctx->cancelFlag.get() : nullptr,
        [&](int pct, uint64_t downloaded, uint64_t total) {
            if (ctx->cancelFlag && ctx->cancelFlag->load()) return;
            const ULONGLONG now = GetTickCount64();
            if (pct != lastPostedPct || pct >= 100 || (now - lastPostTick) >= 120ULL) {
                lastPostedPct = pct;
                lastPostTick = now;
                auto *prog = new AsyncUpdateProgressMsg{ pct, downloaded, total };
                if (!IsWindow(ctx->targetHwnd) ||
                    !PostMessageW(ctx->targetHwnd, kWmVieLotusUpdateProgress, 0, reinterpret_cast<LPARAM>(prog))) {
                    delete prog;
                }
            }
        },
        res->installerPath,
        res->error
    );
    if (ctx->cancelFlag && ctx->cancelFlag->load()) {
        delete res;
        return 0;
    }
    if (!IsWindow(ctx->targetHwnd) ||
        !PostMessageW(ctx->targetHwnd, kWmVieLotusUpdateDownloadDone, 0, reinterpret_cast<LPARAM>(res))) {
        delete res;
    }
    return 0;
}

static void StartBackgroundUpdateDownload(
    HWND targetHwnd,
    const vielotus_win_updater::WinUpdateManifest &manifest,
    const std::shared_ptr<std::atomic<bool>> &cancelFlag
) {
    if (!targetHwnd || !IsWindow(targetHwnd)) return;
    auto *ctx = new UpdateDownloadThreadCtx();
    ctx->targetHwnd = targetHwnd;
    ctx->manifest = manifest;
    ctx->cancelFlag = cancelFlag;
    HANDLE hThread = CreateThread(nullptr, 0, &UpdateDownloadThreadProc, ctx, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        delete ctx;
    }
}

static std::wstring NormalizeNewlinesForWin32Edit(const std::wstring &input) {
    std::wstring out;
    out.reserve(input.size() + 32u);
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == L'\r') {
            out.push_back(L'\r');
            if (i + 1 < input.size() && input[i + 1] == L'\n') {
                out.push_back(L'\n');
                ++i;
            } else {
                out.push_back(L'\n');
            }
        } else if (input[i] == L'\n') {
            out.push_back(L'\r');
            out.push_back(L'\n');
        } else {
            out.push_back(input[i]);
        }
    }
    return out;
}

// Must stay bit-for-bit identical to Globals.cpp CLSID_VieLotusTIP / GUID_VieLotusProfile*
static const GUID kClsidVieLotusTip = {
    0xc7b08e9d, 0x4762, 0x4c97, { 0x8b, 0x1f, 0x52, 0x21, 0x97, 0xa5, 0x98, 0xde }
};
static const GUID kGuidVieLotusProfileTelex = {
    0x8e2a7b44, 0x5a1f, 0x4b82, { 0x9b, 0x7c, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc }
};
static const GUID kGuidVieLotusProfileVni = {
    0x8e2a7b45, 0x5a1f, 0x4b82, { 0x9b, 0x7c, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc }
};

static HINSTANCE g_settingsInst{nullptr};

static const WCHAR c_szRunSubKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const WCHAR c_szRunValueName[] = L"VieLotusIM";

static HINSTANCE ResolveSettingsInstance(HINSTANCE hInst) {
    if (hInst) return hInst;
    if (g_settingsInst) return g_settingsInst;
    return GetModuleHandleW(nullptr);
}

// ============================================================================
// Named Pipe Wake Server (allows AppContainer / LPAC TIP hosts to wake UI)
// ============================================================================

struct SettingsWakePipeServer {
    HWND targetHwnd{nullptr};
    HANDLE hStopEvent{nullptr};
    HANDLE hThread{nullptr};
};

static bool CreateSettingsWakeSecurityDescriptor(PSECURITY_DESCRIPTOR *outSd) {
    if (!outSd) return false;
    *outSd = nullptr;

    std::wstring userSidStr;
    HANDLE hToken = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken) && hToken) {
        DWORD needed = 0;
        GetTokenInformation(hToken, TokenUser, nullptr, 0, &needed);
        if (needed > 0) {
            std::vector<BYTE> buf(needed);
            if (GetTokenInformation(hToken, TokenUser, buf.data(), needed, &needed)) {
                const TOKEN_USER *tu = reinterpret_cast<const TOKEN_USER *>(buf.data());
                LPWSTR rawSid = nullptr;
                if (tu->User.Sid && ConvertSidToStringSidW(tu->User.Sid, &rawSid) && rawSid) {
                    userSidStr = rawSid;
                    LocalFree(rawSid);
                }
            }
        }
        CloseHandle(hToken);
    }

    // DACL:
    //  - SY (LocalSystem), BA (Built-in Admins), and current User SID get Generic All (GA).
    //  - AC (S-1-15-2-1 ALL APPLICATION PACKAGES) and S-1-15-2-2 (ALL RESTRICTED APPLICATION PACKAGES)
    //    get write+read_attrs+read_control+synchronize ONLY (0x120082 — strictly omitting 0x0004
    //    FILE_CREATE_PIPE_INSTANCE so sandboxed clients cannot squat or spawn pipe instances).
    // SACL:
    //  - Low Mandatory Label (S:(ML;;NW;;;LW)) so Low-IL / AppContainer clients can open the pipe.
    std::wstring sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)";
    if (!userSidStr.empty()) {
        sddl += L"(A;;GA;;;";
        sddl += userSidStr;
        sddl += L")";
    }
    std::wstring sddlFull = sddl + L"(A;;0x120082;;;AC)(A;;0x120082;;;S-1-15-2-2)S:(ML;;NW;;;LW)";

    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddlFull.c_str(), SDDL_REVISION_1, outSd, nullptr)) {
        return true;
    }
    std::wstring sddlCompat = sddl + L"(A;;0x120082;;;AC)S:(ML;;NW;;;LW)";
    return ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddlCompat.c_str(), SDDL_REVISION_1, outSd, nullptr) != FALSE;
}

static DWORD WINAPI SettingsWakePipeThreadProc(LPVOID param) {
    auto *srv = reinterpret_cast<SettingsWakePipeServer *>(param);
    if (!srv || !srv->targetHwnd || !srv->hStopEvent) {
        return 0;
    }

    PSECURITY_DESCRIPTOR pSd = nullptr;
    CreateSettingsWakeSecurityDescriptor(&pSd);

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = pSd;
    sa.bInheritHandle = FALSE;

    HANDLE hOvEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!hOvEvent) {
        if (pSd) LocalFree(pSd);
        return 0;
    }

    const std::wstring pipeName = GetSettingsWakePipeName();
    while (WaitForSingleObject(srv->hStopEvent, 0) == WAIT_TIMEOUT) {
        HANDLE hPipe = CreateNamedPipeW(
            pipeName.c_str(),
            PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            4,
            0,
            64,
            0,
            pSd ? &sa : nullptr
        );
        if (hPipe == INVALID_HANDLE_VALUE) {
            if (WaitForSingleObject(srv->hStopEvent, 250) == WAIT_OBJECT_0) {
                break;
            }
            continue;
        }

        ResetEvent(hOvEvent);
        OVERLAPPED ov{};
        ov.hEvent = hOvEvent;
        BOOL connected = ConnectNamedPipe(hPipe, &ov);
        if (!connected) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                HANDLE waits[2] = { srv->hStopEvent, hOvEvent };
                DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                if (wr == WAIT_OBJECT_0) {
                    CancelIoEx(hPipe, &ov);
                    DWORD canceled = 0;
                    GetOverlappedResult(hPipe, &ov, &canceled, TRUE);
                    CloseHandle(hPipe);
                    break;
                }
                DWORD transferred = 0;
                connected = (wr == WAIT_OBJECT_0 + 1) && GetOverlappedResult(hPipe, &ov, &transferred, FALSE);
            } else if (err == ERROR_PIPE_CONNECTED) {
                connected = TRUE;
            }
        }

        if (connected) {
            char buf[16] = {};
            DWORD bytesRead = 0;
            ResetEvent(hOvEvent);
            OVERLAPPED ovRead{};
            ovRead.hEvent = hOvEvent;
            BOOL readOk = ReadFile(hPipe, buf, sizeof(buf), &bytesRead, &ovRead);
            if (!readOk && GetLastError() == ERROR_IO_PENDING) {
                HANDLE waits[2] = { srv->hStopEvent, hOvEvent };
                DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 250);
                if (wr == WAIT_OBJECT_0 + 1) {
                    readOk = GetOverlappedResult(hPipe, &ovRead, &bytesRead, FALSE);
                } else {
                    CancelIoEx(hPipe, &ovRead);
                    DWORD canceled = 0;
                    GetOverlappedResult(hPipe, &ovRead, &canceled, TRUE);
                }
            }
            if (readOk && IsWindow(srv->targetHwnd)) {
                using vielotus_tsf_guard::SettingsPipeCommand;
                switch (vielotus_tsf_guard::ParseSettingsPipeCommand(buf, static_cast<size_t>(bytesRead))) {
                case SettingsPipeCommand::ShowWindow:
                    PostMessageW(srv->targetHwnd, kWmVieLotusShowSettings, 0, 0);
                    break;
                case SettingsPipeCommand::SyncPrefsOnly:
                    PostMessageW(
                        srv->targetHwnd,
                        kWmVieLotusSyncPrefs,
                        static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintReload),
                        0
                    );
                    break;
                case SettingsPipeCommand::SyncTelex:
                    PostMessageW(
                        srv->targetHwnd,
                        kWmVieLotusSyncPrefs,
                        static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintTipTelex),
                        0
                    );
                    break;
                case SettingsPipeCommand::SyncVni:
                    PostMessageW(
                        srv->targetHwnd,
                        kWmVieLotusSyncPrefs,
                        static_cast<WPARAM>(vielotus_tsf_guard::kSettingsSyncHintTipVni),
                        0
                    );
                    break;
                case SettingsPipeCommand::None:
                    break;
                }
            }
            DisconnectNamedPipe(hPipe);
        }

        CloseHandle(hPipe);
    }

    CloseHandle(hOvEvent);
    if (pSd) LocalFree(pSd);
    return 0;
}

// ============================================================================
// Bento Settings UI & State
// ============================================================================

enum class HitRegion : int {
    None = 0,
    TabSettings,
    TabAbout,
    BtnCheckUpdate,
    BadgeImeConflict,
    PillActiveLanguage,
    BtnManageLanguages,
    BtnClipboardConvert,
    BtnTypingAdvanced,
    CardTelex,
    CardVni,
    BarSenFlex,
    CardGlobalLatinMode,
    TileMacroToggle,
    BtnMacroManage,
    TileDevMode,
    ChipQuickTelex,
    ChipRelaxedCoda,
    TileStartWithWindows,
    TileSmartBilingual,
    TileHideUnderline,
    TileToggleHotkey,
    TilePerAppLanguage,
    BtnClearTestEdit,
    RowFeedback,
    RowWebsite,
    FooterLanguage,
    FooterFeedback
};

struct SettingsDialogInitParams {
    VieLotusActivateProfilesFn onActivateProfiles{nullptr};
};

class SettingsProfileNotifySink final : public ITfActiveLanguageProfileNotifySink {
public:
    explicit SettingsProfileNotifySink(HWND hwndTarget) : m_hwndTarget(hwndTarget) {}

    void Detach() {
        m_hwndTarget = nullptr;
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_POINTER;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfActiveLanguageProfileNotifySink)) {
            *ppvObj = static_cast<ITfActiveLanguageProfileNotifySink *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_cRef));
    }

    STDMETHODIMP_(ULONG) Release() override {
        LONG c = InterlockedDecrement(&m_cRef);
        if (c == 0) {
            delete this;
        }
        return static_cast<ULONG>(c);
    }

    STDMETHODIMP OnActivated(REFCLSID clsid, REFGUID guidProfile, BOOL fActivated) override {
        (void)guidProfile;
        if (fActivated && m_hwndTarget && IsWindow(m_hwndTarget) && IsEqualCLSID(clsid, kClsidVieLotusTip)) {
            PostMessageW(m_hwndTarget, kWmVieLotusSyncPrefs, 0, 0);
        }
        return S_OK;
    }

private:
    LONG m_cRef{1};
    HWND m_hwndTarget{nullptr};
};

struct BentoSettingsState {
    VieLotusWindowsPrefs prefs{};
    int selectedTab{0}; // 0 = Cài đặt, 1 = Thông tin
    HitRegion hoveredRegion{HitRegion::None};
    float dpiScale{1.0f};
    bool isDark{false};
    Image *pAppIcon{nullptr};
    HICON hWndIconBig{nullptr};
    HICON hWndIconSmall{nullptr};
    HWND hTestEdit{nullptr};
    HFONT hEditFont{nullptr};
    HBRUSH hEditBgBrush{nullptr};
    std::wstring conflictImeSummary{};
    ULONGLONG lastConflictScanMs{0};
    uint32_t lastImRevision{0};
    bool hasLastObservedTsf{false};
    bool lastObservedTsfIsVni{false};
    ITfThreadMgr *pThreadMgr{nullptr};
    DWORD profileNotifyCookie{TF_INVALID_COOKIE};
    SettingsProfileNotifySink *profileNotifySink{nullptr};
    VieLotusActivateProfilesFn onActivateProfiles{nullptr};
    SettingsWakePipeServer *wakePipeServer{nullptr};
    bool isMsixPackage{false};
    vielotus_win_updater::WinUpdateStatus updateStatus{vielotus_win_updater::WinUpdateStatus::Idle};
    vielotus_win_updater::WinUpdateManifest updateManifest{};
    std::wstring updateErrorMsg{};
    std::shared_ptr<std::atomic<bool>> updateCancel{std::make_shared<std::atomic<bool>>(false)};
};

static bool IsSenBoardTsfProfileActive() {
    ITfInputProcessorProfiles *pProfiles = nullptr;
    if (FAILED(CoCreateInstance(
            CLSID_TF_InputProcessorProfiles,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_ITfInputProcessorProfiles,
            reinterpret_cast<void **>(&pProfiles)
        )) || !pProfiles) {
        return false;
    }

    bool matched = false;
    ITfInputProcessorProfileMgr *pProfileMgr = nullptr;
    if (SUCCEEDED(pProfiles->QueryInterface(
            IID_ITfInputProcessorProfileMgr,
            reinterpret_cast<void **>(&pProfileMgr)
        )) && pProfileMgr) {
        TF_INPUTPROCESSORPROFILE activeProfile{};
        if (SUCCEEDED(pProfileMgr->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &activeProfile)) &&
            IsEqualCLSID(activeProfile.clsid, kClsidVieLotusTip)) {
            matched = true;
        }
        pProfileMgr->Release();
    }
    pProfiles->Release();
    return matched;
}

static void DisableStartWithWindowsTsfAutostart() {
    SyncStartWithWindowsRegistry(false);

    ITfInputProcessorProfiles *pProfiles = nullptr;
    if (SUCCEEDED(CoCreateInstance(
            CLSID_TF_InputProcessorProfiles,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_ITfInputProcessorProfiles,
            reinterpret_cast<void **>(&pProfiles)
        )) && pProfiles) {
        // Keep the single SenBoard profile enabled for manual Win+Spacebar switching,
        // while disabling automatic sign-in default activation.
        pProfiles->EnableLanguageProfileByDefault(kClsidVieLotusTip, kViLangId, kGuidVieLotusProfileTelex, FALSE);
        pProfiles->EnableLanguageProfileByDefault(kClsidVieLotusTip, kViLangId, kGuidVieLotusProfileVni, FALSE);
        pProfiles->Release();
    }

    HKEY hUserProfile = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Control Panel\\International\\User Profile",
            0,
            KEY_READ | KEY_SET_VALUE,
            &hUserProfile
        ) == ERROR_SUCCESS && hUserProfile) {
        RegDeleteValueW(hUserProfile, L"InputMethodOverride");

        DWORD dwType = 0;
        DWORD cbData = 0;
        if (RegQueryValueExW(hUserProfile, L"Languages", nullptr, &dwType, nullptr, &cbData) == ERROR_SUCCESS &&
            dwType == REG_MULTI_SZ && cbData > sizeof(WCHAR) * 2) {
            std::vector<WCHAR> buf(cbData / sizeof(WCHAR) + 2, L'\0');
            if (RegQueryValueExW(
                    hUserProfile,
                    L"Languages",
                    nullptr,
                    &dwType,
                    reinterpret_cast<LPBYTE>(buf.data()),
                    &cbData
                ) == ERROR_SUCCESS) {
                std::vector<std::wstring> otherLangs;
                std::vector<std::wstring> viLangs;
                const WCHAR *p = buf.data();
                while (*p) {
                    std::wstring lang(p);
                    if (_wcsicmp(lang.c_str(), L"vi-VN") == 0 || _wcsicmp(lang.c_str(), L"vi") == 0) {
                        viLangs.push_back(lang);
                    } else {
                        otherLangs.push_back(lang);
                    }
                    p += lang.size() + 1;
                }
                if (!otherLangs.empty() && !viLangs.empty()) {
                    bool hasEnUs = false;
                    for (const auto &s : otherLangs) {
                        if (_wcsicmp(s.c_str(), L"en-US") == 0) {
                            hasEnUs = true;
                            break;
                        }
                    }
                    std::vector<WCHAR> multiSz;
                    for (const auto &s : otherLangs) {
                        multiSz.insert(multiSz.end(), s.begin(), s.end());
                        multiSz.push_back(L'\0');
                    }
                    for (const auto &s : viLangs) {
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
                    if (hasEnUs) {
                        HMODULE hInputDll = LoadLibraryExW(L"input.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                        if (hInputDll) {
                            using PFN_SetDefaultLayoutOrTip = BOOL(WINAPI *)(LPCWSTR psz, DWORD dwFlags);
                            FARPROC rawSetDef = GetProcAddress(hInputDll, "SetDefaultLayoutOrTip");
                            auto pfnSetDefaultLayoutOrTip =
                                reinterpret_cast<PFN_SetDefaultLayoutOrTip>(reinterpret_cast<void *>(rawSetDef));
                            if (pfnSetDefaultLayoutOrTip) {
                                pfnSetDefaultLayoutOrTip(L"0409:00000409", 0);
                            }
                            FreeLibrary(hInputDll);
                        }
                    }
                }
            }
        }
        RegCloseKey(hUserProfile);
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
}

static void StartSettingsProfileNotifySink(BentoSettingsState *st, HWND hwnd) {
    if (!st || !hwnd || st->profileNotifySink) return;
    ITfThreadMgr *pThreadMgr = nullptr;
    if (FAILED(CoCreateInstance(
            CLSID_TF_ThreadMgr,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_ITfThreadMgr,
            reinterpret_cast<void **>(&pThreadMgr)
        )) || !pThreadMgr) {
        return;
    }

    ITfSource *pSource = nullptr;
    if (SUCCEEDED(pThreadMgr->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&pSource))) && pSource) {
        auto *sink = new (std::nothrow) SettingsProfileNotifySink(hwnd);
        if (sink) {
            DWORD cookie = TF_INVALID_COOKIE;
            if (SUCCEEDED(pSource->AdviseSink(
                    IID_ITfActiveLanguageProfileNotifySink,
                    static_cast<ITfActiveLanguageProfileNotifySink *>(sink),
                    &cookie
                ))) {
                st->pThreadMgr = pThreadMgr;
                st->profileNotifySink = sink;
                st->profileNotifyCookie = cookie;
                pSource->Release();
                return;
            }
            sink->Detach();
            sink->Release();
        }
        pSource->Release();
    }
    pThreadMgr->Release();
}

static void StopSettingsProfileNotifySink(BentoSettingsState *st) {
    if (!st) return;
    if (st->profileNotifySink) {
        st->profileNotifySink->Detach();
    }
    if (st->pThreadMgr) {
        if (st->profileNotifyCookie != TF_INVALID_COOKIE) {
            ITfSource *pSource = nullptr;
            if (SUCCEEDED(st->pThreadMgr->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&pSource))) && pSource) {
                pSource->UnadviseSink(st->profileNotifyCookie);
                pSource->Release();
            }
            st->profileNotifyCookie = TF_INVALID_COOKIE;
        }
        st->pThreadMgr->Release();
        st->pThreadMgr = nullptr;
    }
    if (st->profileNotifySink) {
        st->profileNotifySink->Release();
        st->profileNotifySink = nullptr;
    }
}

static void ApplyWindowRtlLayout(HWND hwnd, bool isRtl) {
    if (!hwnd || !IsWindow(hwnd)) return;
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR targetStyle = isRtl
        ? (exStyle | static_cast<LONG_PTR>(WS_EX_LAYOUTRTL))
        : (exStyle & ~static_cast<LONG_PTR>(WS_EX_LAYOUTRTL));
    if (targetStyle != exStyle) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, targetStyle);
        SetWindowPos(
            hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
        );
    }
}

static void UpdateTestEditCueBanner(BentoSettingsState *st) {
    if (!st || !st->hTestEdit) return;
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
    const uint32_t activeLang = NormalizeTypingLanguage(st->prefs.typingLanguage);
    std::wstring cue;
    switch (activeLang) {
    case 0u:
        if (st->prefs.smartBilingual) {
            cue = st->prefs.isVni
                ? win_l10n::TrKey(
                    uiLang,
                    L"G\u00F5 th\u1EED (VNI): tru7o7ng3 \u2192 tr\u01B0\u1EDFng \u2022 12ha2 \u2192 12h\u00E0 \u2022 window user...",
                    L"Test typing (VI \u2022 VNI): tru7o7ng3 \u2192 tr\u01B0\u1EDFng \u2022 window user...")
                : win_l10n::TrKey(
                    uiLang,
                    L"G\u00F5 th\u1EED (Telex): truowngr \u2192 tr\u01B0\u1EDFng \u2022 12haf \u2192 12h\u00E0 \u2022 window user...",
                    L"Test typing (VI \u2022 Telex): truowngr \u2192 tr\u01B0\u1EDFng \u2022 window user...");
        } else {
            cue = st->prefs.isVni
                ? win_l10n::TrKey(
                    uiLang,
                    L"G\u00F5 th\u1EED (VNI): tru7o7ng3 \u2192 tr\u01B0\u1EDFng \u2022 du9 \u2192 \u0111u...",
                    L"Test typing (VI \u2022 VNI): tru7o7ng3 \u2192 tr\u01B0\u1EDFng \u2022 du9 \u2192 \u0111u...")
                : win_l10n::TrKey(
                    uiLang,
                    L"G\u00F5 th\u1EED (Telex): truowngr \u2192 tr\u01B0\u1EDFng \u2022 dud \u2192 \u0111u...",
                    L"Test typing (VI \u2022 Telex): truowngr \u2192 tr\u01B0\u1EDFng \u2022 dud \u2192 \u0111u...");
        }
        break;
    case 1u: cue = L"Test (EN \u2022 Auto-Fix): dont \u2192 don't \u2022 becuase \u2192 because..."; break;
    case 2u: cue = L"Prueba (ES \u2022 Auto-Accent): espanol \u2192 espa\u00F1ol \u2022 nino \u2192 ni\u00F1o..."; break;
    case 3u: cue = L"Teste (PT \u2022 Auto-Accent): voce \u2192 voc\u00EA \u2022 nao \u2192 n\u00E3o..."; break;
    case 4u: cue = L"Test (FR \u2022 Auto-Accent): etat \u2192 \u00E9tat \u2022 l'etat \u2192 l'\u00E9tat..."; break;
    case 5u: cue = L"Test (DE \u2022 Auto-Accent): uber \u2192 \u00FCber \u2022 fur \u2192 f\u00FCr..."; break;
    case 6u: cue = L"Uji (ID \u2022 Bahasa Indonesia): Ketik normal..."; break;
    case 7u: cue = L"Test (IT \u2022 Auto-Accent): perche \u2192 perch\u00E9 \u2022 citta \u2192 citt\u00E0..."; break;
    default: cue = win_l10n::TrKey(uiLang, L"G\u00F5 th\u1EED...", L"Test typing..."); break;
    }
    SendMessageW(st->hTestEdit, 0x1501, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
}

static void SyncMainSettingsRtlAndTitle(HWND hwnd, BentoSettingsState *st) {
    if (!hwnd || !st || !IsWindow(hwnd)) return;
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
    const bool isRtl = win_l10n::IsRtlUiLanguage(uiLang);
    ApplyWindowRtlLayout(hwnd, isRtl);
    SetWindowTextW(hwnd, L"SenBoard");
    if (st->hTestEdit && IsWindow(st->hTestEdit)) {
        const float s = st->dpiScale;
        SetWindowPos(
            st->hTestEdit,
            nullptr,
            static_cast<int>(110.0f * s),
            static_cast<int>(487.0f * s),
            static_cast<int>(472.0f * s),
            static_cast<int>(20.0f * s),
            SWP_NOZORDER | SWP_NOACTIVATE
        );
    }
}

static void RefreshConflictSummaryThrottled(BentoSettingsState *st, bool force = false);

static vielotus_tsf_guard::SettingsImSyncResult SyncSettingsWithSystemInputMethod(
    HWND hwnd,
    BentoSettingsState *st,
    vielotus_tsf_guard::SettingsSyncTrigger trigger,
    bool explicitHintIsVni = false,
    bool reloadAllPrefs = false
) {
    vielotus_tsf_guard::SettingsImSyncResult result{};
    if (!st) return result;

    const bool oldUiVni = st->prefs.isVni;
    VieLotusWindowsPrefs regPrefs{};
    LoadVieLotusPrefs(regPrefs);
    const uint32_t currentImRev = LoadInputMethodRevision();

    bool otherPrefsChanged = false;
    if (reloadAllPrefs) {
        otherPrefsChanged =
            (regPrefs.vietnameseEnabled != st->prefs.vietnameseEnabled) ||
            (regPrefs.smartBilingual != st->prefs.smartBilingual) ||
            (regPrefs.modernOrthography != st->prefs.modernOrthography) ||
            (regPrefs.senFlex != st->prefs.senFlex) ||
            (regPrefs.macroEnabled != st->prefs.macroEnabled) ||
            (regPrefs.developerMode != st->prefs.developerMode) ||
            (regPrefs.quickTelex != st->prefs.quickTelex) ||
            (regPrefs.extendedTelexW != st->prefs.extendedTelexW) ||
            (regPrefs.relaxedCoda != st->prefs.relaxedCoda) ||
            (regPrefs.autoBypassRemoteApps != st->prefs.autoBypassRemoteApps) ||
            (regPrefs.startWithWindows != st->prefs.startWithWindows) ||
            (regPrefs.uiLanguage != st->prefs.uiLanguage) ||
            (regPrefs.typingLanguage != st->prefs.typingLanguage) ||
            (regPrefs.enabledLanguagesMask != st->prefs.enabledLanguagesMask) ||
            (regPrefs.latinAutoAccent != st->prefs.latinAutoAccent) ||
            (regPrefs.hideUnderline != st->prefs.hideUnderline) ||
            (regPrefs.toggleHotkeyMode != st->prefs.toggleHotkeyMode) ||
            (regPrefs.perAppLanguageMemory != st->prefs.perAppLanguageMemory) ||
            (regPrefs.conflictPolicy != st->prefs.conflictPolicy);
        const win_l10n::UiLang oldLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        const win_l10n::UiLang newLang = win_l10n::ResolveUiLanguage(regPrefs.uiLanguage);
        const uint32_t oldTyping = st->prefs.typingLanguage;
        const bool oldBilingual = st->prefs.smartBilingual;
        const bool keepUiVni = st->prefs.isVni;
        st->prefs = regPrefs;
        st->prefs.isVni = keepUiVni;
        if (oldLang != newLang || oldTyping != st->prefs.typingLanguage || oldBilingual != st->prefs.smartBilingual) {
            UpdateTestEditCueBanner(st);
        }
        if (otherPrefsChanged) {
            RefreshConflictSummaryThrottled(st, true);
        }
        if (oldLang != newLang && hwnd && IsWindow(hwnd)) {
            SyncMainSettingsRtlAndTitle(hwnd, st);
        }
    }

    const bool hasActiveTsf = IsSenBoardTsfProfileActive();

    // Single TSF profile architecture: Registry + explicit TIP hints are the sole source of truth for Telex/VNI.
    bool nextUiVni = oldUiVni;
    if (trigger == vielotus_tsf_guard::SettingsSyncTrigger::TipCrossProcessHint) {
        nextUiVni = explicitHintIsVni;
    } else if (trigger == vielotus_tsf_guard::SettingsSyncTrigger::InitialCreate ||
               reloadAllPrefs ||
               currentImRev != st->lastImRevision) {
        nextUiVni = regPrefs.isVni;
    }

    result.nextUiIsVni = nextUiVni;
    result.uiChanged = (nextUiVni != oldUiVni);
    result.shouldAutoActivateOnCreate =
        (trigger == vielotus_tsf_guard::SettingsSyncTrigger::InitialCreate && !hasActiveTsf);

    st->prefs.isVni = result.nextUiIsVni;
    st->lastImRevision = currentImRev;
    st->hasLastObservedTsf = hasActiveTsf;
    st->lastObservedTsfIsVni = st->prefs.isVni;

    if (result.uiChanged) {
        UpdateTestEditCueBanner(st);
    }
    if ((result.uiChanged || otherPrefsChanged) && hwnd && IsWindow(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return result;
}

static void RefreshConflictSummaryThrottled(BentoSettingsState *st, bool force) {
    if (!st) return;
    if (vielotus_tsf_guard::NormalizeConflictPolicy(st->prefs.conflictPolicy) ==
        static_cast<uint32_t>(vielotus_tsf_guard::ConflictPolicy::Ignore)) {
        st->conflictImeSummary.clear();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (!force && st->lastConflictScanMs != 0ULL && (now - st->lastConflictScanMs) < 5000ULL) {
        return;
    }
    st->lastConflictScanMs = now;
    st->conflictImeSummary = vielotus_win_installer::FormatConflictingImeNames(
        vielotus_win_installer::DetectConflictingHookImes()
    );
}

static void StartSettingsWakePipeServer(BentoSettingsState *st, HWND hwnd) {
    if (!st || !hwnd || st->wakePipeServer) return;
    auto *srv = new SettingsWakePipeServer();
    srv->targetHwnd = hwnd;
    srv->hStopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!srv->hStopEvent) {
        delete srv;
        return;
    }
    srv->hThread = CreateThread(nullptr, 0, &SettingsWakePipeThreadProc, srv, 0, nullptr);
    if (!srv->hThread) {
        CloseHandle(srv->hStopEvent);
        delete srv;
        return;
    }
    st->wakePipeServer = srv;
}

static void StopSettingsWakePipeServer(BentoSettingsState *st) {
    if (!st || !st->wakePipeServer) return;
    SettingsWakePipeServer *srv = st->wakePipeServer;
    st->wakePipeServer = nullptr;
    if (srv->hStopEvent) {
        SetEvent(srv->hStopEvent);
    }
    DWORD waitRes = WAIT_OBJECT_0;
    if (srv->hThread) {
        waitRes = WaitForSingleObject(srv->hThread, 5000);
        CloseHandle(srv->hThread);
        srv->hThread = nullptr;
    }
    if (waitRes == WAIT_OBJECT_0) {
        if (srv->hStopEvent) {
            CloseHandle(srv->hStopEvent);
        }
        delete srv;
    }
}

static HICON LoadEmbeddedAppIcon(int cx, int cy) {
    HINSTANCE inst = ResolveSettingsInstance(nullptr);
    HICON hIco = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(101), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
    if (!hIco) {
        hIco = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
    }
    return hIco;
}

static Image *LoadEmbeddedPngImage(int resourceId) {
    HMODULE hMain = GetModuleHandleW(nullptr);
    HMODULE hInst = ResolveSettingsInstance(nullptr);
    HMODULE hMods[2] = { hInst, hMain };
    for (int i = 0; i < 2; ++i) {
        HMODULE hMod = hMods[i];
        if (!hMod || (i == 1 && hMod == hMods[0])) continue;
        HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
        if (!hRes) continue;
        DWORD sz = SizeofResource(hMod, hRes);
        if (sz == 0) continue;
        HGLOBAL hLoad = LoadResource(hMod, hRes);
        if (!hLoad) continue;
        const void *pData = LockResource(hLoad);
        if (!pData) continue;
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, sz);
        if (!hMem) continue;
        void *pDst = GlobalLock(hMem);
        if (pDst) {
            memcpy(pDst, pData, sz);
            GlobalUnlock(hMem);
            IStream *pStream = nullptr;
            if (SUCCEEDED(CreateStreamOnHGlobal(hMem, TRUE, &pStream)) && pStream) {
                Image *img = Image::FromStream(pStream);
                pStream->Release();
                if (img && img->GetLastStatus() == Ok) {
                    return img;
                }
                delete img;
            }
        } else {
            GlobalFree(hMem);
        }
    }
    return nullptr;
}

static bool IsWindowsDarkMode() {
    HKEY hKey = nullptr;
    DWORD useLight = 1;
    DWORD cb = sizeof(useLight);
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0,
            KEY_READ,
            &hKey
        ) == ERROR_SUCCESS && hKey) {
        RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<LPBYTE>(&useLight), &cb);
        RegCloseKey(hKey);
    }
    return (useLight == 0);
}

static std::wstring GetAppDirPath() {
    WCHAR path[MAX_PATH] = {0};
    if (GetModuleFileNameW(ResolveSettingsInstance(nullptr), path, MAX_PATH) == 0) return L"";
    std::wstring s(path);
    size_t pos = s.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? s.substr(0, pos + 1) : L"";
}

static void AddRoundRectPath(GraphicsPath &path, RectF r, float radius) {
    if (radius <= 0.5f) {
        path.AddRectangle(r);
        return;
    }
    float d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

static void FillRoundRect(Graphics &g, RectF r, float radius, const Color &fill) {
    GraphicsPath path;
    AddRoundRectPath(path, r, radius);
    SolidBrush brush(fill);
    g.FillPath(&brush, &path);
}

static void DrawRoundRect(Graphics &g, RectF r, float radius, const Color &stroke, float width = 1.0f) {
    GraphicsPath path;
    AddRoundRectPath(path, r, radius);
    Pen pen(stroke, width);
    g.DrawPath(&pen, &path);
}

static void DrawCard(Graphics &g, RectF r, float radius, const Color &fill, const Color &border, float borderWidth = 1.0f) {
    RectF shadowRect(r.X, r.Y + 1.2f, r.Width, r.Height);
    FillRoundRect(g, shadowRect, radius, Color(12, 0, 0, 0));
    FillRoundRect(g, r, radius, fill);
    DrawRoundRect(g, r, radius, border, borderWidth);
}

static bool PtInDipRect(float xDip, float yDip, float rx, float ry, float rw, float rh) {
    return (xDip >= rx && xDip <= (rx + rw) && yDip >= ry && yDip <= (ry + rh));
}

static HitRegion HitTestBentoUI(const BentoSettingsState *st, float xDip, float yDip) {
    if (!st) return HitRegion::None;

    if (PtInDipRect(xDip, yDip, 330.0f, 8.0f, 118.0f, 22.0f)) return HitRegion::BtnCheckUpdate;
    if (PtInDipRect(xDip, yDip, 456.0f, 11.0f, 102.0f, 32.0f)) return HitRegion::TabSettings;
    if (PtInDipRect(xDip, yDip, 558.0f, 11.0f, 102.0f, 32.0f)) return HitRegion::TabAbout;

    if (PtInDipRect(xDip, yDip, 466.0f, 532.0f, 68.0f, 32.0f)) return HitRegion::FooterLanguage;
    if (PtInDipRect(xDip, yDip, 538.0f, 532.0f, 122.0f, 32.0f)) return HitRegion::FooterFeedback;

    if (st->selectedTab == 0) {
        const uint32_t activeLang = NormalizeTypingLanguage(st->prefs.typingLanguage);
        // Group 1 top toolbar (inside grouped surface y=77..111)
        if (PtInDipRect(xDip, yDip, 32.0f, 81.0f, 154.0f, 26.0f)) return HitRegion::PillActiveLanguage;
        if (activeLang == 0u && PtInDipRect(xDip, yDip, 440.0f, 81.0f, 86.0f, 26.0f)) return HitRegion::BtnTypingAdvanced;
        if (PtInDipRect(xDip, yDip, 534.0f, 81.0f, 114.0f, 26.0f)) return HitRegion::BtnManageLanguages;

        // Group 1 middle typing band (y=111..181)
        if (activeLang == 0u) {
            if (PtInDipRect(xDip, yDip, 32.0f, 117.0f, 194.0f, 58.0f)) return HitRegion::CardTelex;
            if (PtInDipRect(xDip, yDip, 226.0f, 117.0f, 194.0f, 58.0f)) return HitRegion::CardVni;
            if (PtInDipRect(xDip, yDip, 434.0f, 111.0f, 226.0f, 70.0f)) return HitRegion::BarSenFlex;
        } else {
            if (PtInDipRect(xDip, yDip, 20.0f, 111.0f, 640.0f, 70.0f)) return HitRegion::CardGlobalLatinMode;
        }

        // Group 1 bottom Smart Bilingual band (y=181..235)
        if (PtInDipRect(xDip, yDip, 20.0f, 181.0f, 640.0f, 54.0f)) return HitRegion::TileSmartBilingual;

        // Section 2 conflict badge
        if (!st->conflictImeSummary.empty() && PtInDipRect(xDip, yDip, 340.0f, 241.0f, 320.0f, 20.0f)) {
            return HitRegion::BadgeImeConflict;
        }

        // Group 2 Left Panel (x=20..334, y=264..468, 3 rows x 68px)
        if (PtInDipRect(xDip, yDip, 194.0f, 282.0f, 76.0f, 30.0f)) return HitRegion::BtnMacroManage;
        if (PtInDipRect(xDip, yDip, 20.0f, 264.0f, 314.0f, 68.0f)) return HitRegion::TileMacroToggle;
        if (PtInDipRect(xDip, yDip, 20.0f, 332.0f, 314.0f, 68.0f)) return HitRegion::TileDevMode;

        if (vielotus_tsf_guard::ShouldShowVietnameseQuickConsonantsTile(activeLang)) {
            if (PtInDipRect(xDip, yDip, 32.0f, 434.0f, 140.0f, 26.0f)) return HitRegion::ChipQuickTelex;
            if (PtInDipRect(xDip, yDip, 182.0f, 434.0f, 140.0f, 26.0f)) return HitRegion::ChipRelaxedCoda;
            if (PtInDipRect(xDip, yDip, 20.0f, 400.0f, 157.0f, 68.0f)) return HitRegion::ChipQuickTelex;
            if (PtInDipRect(xDip, yDip, 177.0f, 400.0f, 157.0f, 68.0f)) return HitRegion::ChipRelaxedCoda;
        }

        // Group 2 Right Panel (x=346..660, y=264..468, 3 rows x 68px)
        if (PtInDipRect(xDip, yDip, 346.0f, 264.0f, 314.0f, 68.0f)) return HitRegion::TileHideUnderline;
        if (PtInDipRect(xDip, yDip, 358.0f, 366.0f, 140.0f, 26.0f)) return HitRegion::TileToggleHotkey;
        if (PtInDipRect(xDip, yDip, 508.0f, 366.0f, 140.0f, 26.0f)) return HitRegion::TilePerAppLanguage;
        if (PtInDipRect(xDip, yDip, 346.0f, 332.0f, 157.0f, 68.0f)) return HitRegion::TileToggleHotkey;
        if (PtInDipRect(xDip, yDip, 503.0f, 332.0f, 157.0f, 68.0f)) return HitRegion::TilePerAppLanguage;
        if (PtInDipRect(xDip, yDip, 346.0f, 400.0f, 314.0f, 68.0f)) return HitRegion::TileStartWithWindows;

        if (PtInDipRect(xDip, yDip, 594.0f, 483.0f, 56.0f, 28.0f)) return HitRegion::BtnClearTestEdit;
    } else {
        if (PtInDipRect(xDip, yDip, 32.0f, 298.0f, 300.0f, 36.0f)) return HitRegion::RowFeedback;
        if (PtInDipRect(xDip, yDip, 344.0f, 298.0f, 304.0f, 36.0f)) return HitRegion::RowWebsite;
    }

    return HitRegion::None;
}

static void DrawPillSwitch(
    Graphics &g,
    float s,
    float canvasW,
    bool isRtl,
    bool isDark,
    float swX,
    float swY,
    bool isOn,
    const Color &accent
) {
    auto M = [&](float rx, float ry, float rw, float rh) -> RectF {
        const auto mr = win_rtl::MirrorRect(rx, ry, rw, rh, canvasW, isRtl);
        return RectF(mr.x, mr.y, mr.w, mr.h);
    };
    const float swW = 36.0f;
    const float swH = 20.0f;
    RectF swTrack = M(swX * s, swY * s, swW * s, swH * s);
    Color trackCol = isOn
        ? accent
        : (isDark ? Color(255, 62, 72, 68) : Color(255, 208, 214, 212));
    FillRoundRect(g, swTrack, 10.0f * s, trackCol);
    const float knobD = 16.0f;
    const float knobX = isOn ? (swX + swW - knobD - 2.0f) : (swX + 2.0f);
    RectF knobRect = M(knobX * s, (swY + 2.0f) * s, knobD * s, knobD * s);
    SolidBrush knobBrush(Color(255, 255, 255, 255));
    g.FillEllipse(&knobBrush, knobRect);
}

static void DrawMultiSelectPill(
    Graphics &g,
    float s,
    float canvasW,
    bool isRtl,
    bool isDark,
    float x,
    float y,
    float w,
    float h,
    const WCHAR *label,
    bool active,
    bool hovered,
    const Color &accent,
    Font &fPill,
    StringFormat &sfCenter
) {
    auto M = [&](float rx, float ry, float rw, float rh) -> RectF {
        const auto mr = win_rtl::MirrorRect(rx, ry, rw, rh, canvasW, isRtl);
        return RectF(mr.x, mr.y, mr.w, mr.h);
    };
    RectF chipRect = M(x * s, y * s, w * s, h * s);
    Color cFill = active
        ? (isDark ? Color(255, 22, 54, 47) : Color(255, 229, 242, 238))
        : (hovered
            ? (isDark ? Color(255, 42, 50, 48) : Color(255, 236, 240, 239))
            : (isDark ? Color(255, 34, 41, 39) : Color(255, 244, 246, 245)));
    Color cBorder = active
        ? Color(isDark ? 190 : 140, accent.GetR(), accent.GetG(), accent.GetB())
        : (isDark ? Color(255, 58, 68, 65) : Color(255, 218, 224, 222));
    FillRoundRect(g, chipRect, 6.5f * s, cFill);
    DrawRoundRect(g, chipRect, 6.5f * s, cBorder, 1.0f * s);
    SolidBrush cText(active ? accent : (isDark ? Color(255, 165, 175, 172) : Color(255, 96, 104, 102)));
    std::wstring text = active ? (std::wstring(L"\u2713 ") + label) : std::wstring(label);
    g.DrawString(text.c_str(), -1, &fPill, chipRect, &sfCenter, &cText);
}

static void DrawGroupedInspectorRow(
    Graphics &g,
    float s,
    float canvasW,
    bool isRtl,
    bool isDark,
    float x,
    float y,
    float w,
    float h,
    bool isActive,
    bool isHovered,
    const Color &accent,
    const WCHAR *iconGlyph,
    const WCHAR *title,
    const WCHAR *subtitle,
    const WCHAR *actionBtnText,
    bool actionBtnHovered,
    bool showToggleSwitch,
    Font &fTitle,
    Font &fSub,
    Font &fPill,
    StringFormat &sfLeft,
    StringFormat &sfCenter
) {
    auto M = [&](float rx, float ry, float rw, float rh) -> RectF {
        const auto mr = win_rtl::MirrorRect(rx, ry, rw, rh, canvasW, isRtl);
        return RectF(mr.x, mr.y, mr.w, mr.h);
    };
    if (isHovered) {
        SolidBrush hovBrush(isDark ? Color(255, 36, 44, 41) : Color(255, 248, 250, 249));
        g.FillRectangle(&hovBrush, M(x * s, y * s, w * s, h * s));
    }

    RectF iconBox = M((x + 12.0f) * s, (y + (h - 24.0f) * 0.5f) * s, 24.0f * s, 24.0f * s);
    Color iconBg = isActive
        ? Color(isDark ? 48 : 30, accent.GetR(), accent.GetG(), accent.GetB())
        : (isDark ? Color(255, 40, 48, 45) : Color(255, 240, 242, 241));
    FillRoundRect(g, iconBox, 6.5f * s, iconBg);
    SolidBrush iconBrush(isActive ? accent : (isDark ? Color(255, 152, 162, 159) : Color(255, 110, 118, 116)));
    g.DrawString(iconGlyph, -1, &fPill, iconBox, &sfCenter, &iconBrush);

    const float btnW = (actionBtnText && actionBtnText[0] != L'\0') ? 74.0f : 0.0f;
    float rightReserve = showToggleSwitch ? (btnW > 0.0f ? (btnW + 64.0f) : 56.0f) : (btnW > 0.0f ? (btnW + 20.0f) : 16.0f);
    SolidBrush primaryBrush(isDark ? Color(255, 242, 245, 244) : Color(255, 24, 28, 27));
    SolidBrush secBrush(isDark ? Color(255, 154, 165, 162) : Color(255, 104, 112, 110));

    RectF titleRect = M((x + 44.0f) * s, (y + 14.0f) * s, (w - 48.0f - rightReserve) * s, 20.0f * s);
    g.DrawString(title, -1, &fTitle, titleRect, &sfLeft, &primaryBrush);

    RectF subRect = M((x + 44.0f) * s, (y + 35.0f) * s, (w - 48.0f - (showToggleSwitch ? 56.0f : 16.0f)) * s, 18.0f * s);
    g.DrawString(subtitle, -1, &fSub, subRect, &sfLeft, &secBrush);

    if (btnW > 0.0f) {
        float btnX = showToggleSwitch ? (x + w - btnW - 56.0f) : (x + w - btnW - 12.0f);
        RectF btnRect = M(btnX * s, (y + (h - 24.0f) * 0.5f) * s, btnW * s, 24.0f * s);
        Color btnBg = actionBtnHovered
            ? (isDark ? Color(255, 48, 58, 55) : Color(255, 234, 240, 238))
            : (isDark ? Color(255, 38, 46, 44) : Color(255, 246, 247, 246));
        FillRoundRect(g, btnRect, 6.5f * s, btnBg);
        DrawRoundRect(g, btnRect, 6.5f * s, isDark ? Color(255, 62, 74, 70) : Color(255, 216, 222, 220), 1.0f * s);
        g.DrawString(actionBtnText, -1, &fPill, btnRect, &sfCenter, &primaryBrush);
    }

    if (showToggleSwitch) {
        DrawPillSwitch(g, s, canvasW, isRtl, isDark, x + w - 48.0f, y + (h - 20.0f) * 0.5f, isActive, accent);
    }
}

static void RenderBentoSettingsUI(HWND hwnd, HDC hdc, BentoSettingsState *st) {
    if (!st) return;

    RECT rcClient{};
    GetClientRect(hwnd, &rcClient);
    int width = rcClient.right - rcClient.left;
    int height = rcClient.bottom - rcClient.top;
    if (width <= 0 || height <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    if (!memDC) return;
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, width, height);
    if (!memBmp) {
        DeleteDC(memDC);
        return;
    }
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

        float s = st->dpiScale;
        float canvasW = static_cast<float>(width);
        bool isDark = st->isDark;
        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        const bool isRtl = win_l10n::IsRtlUiLanguage(uiLang);
        auto M = [&](float rx, float ry, float rw, float rh) -> RectF {
            const auto mr = win_rtl::MirrorRect(rx, ry, rw, rh, canvasW, isRtl);
            return RectF(mr.x, mr.y, mr.w, mr.h);
        };
        const INT rtlStrFlag = isRtl ? StringFormatFlagsDirectionRightToLeft : 0;
        const uint32_t activeLang = NormalizeTypingLanguage(st->prefs.typingLanguage);
        const uint32_t enabledMask = NormalizeEnabledLanguagesMask(st->prefs.enabledLanguagesMask) | (1u << activeLang);
        int enabledCount = 0;
        for (uint32_t b = 0u; b < 8u; ++b) {
            if ((enabledMask & (1u << b)) != 0u) ++enabledCount;
        }

        FontFamily ffSans(L"Segoe UI");
        FontFamily ffMono(L"Consolas");

        Font fBrand(&ffSans, 14.0f * s, FontStyleBold, UnitPixel);
        Font fVersion(&ffSans, 9.5f * s, FontStyleBold, UnitPixel);
        Font fHeaderSub(&ffSans, 10.5f * s, FontStyleRegular, UnitPixel);
        Font fTab(&ffSans, 11.5f * s, FontStyleBold, UnitPixel);
        Font fSecHdr(&ffSans, 10.0f * s, FontStyleBold, UnitPixel);
        Font fSecRight(&ffSans, 10.5f * s, FontStyleBold, UnitPixel);
        Font fCardTitle(&ffSans, 12.0f * s, FontStyleBold, UnitPixel);
        Font fTileTitle(&ffSans, 11.5f * s, FontStyleBold, UnitPixel);
        Font fBodyBold(&ffSans, 11.5f * s, FontStyleBold, UnitPixel);
        Font fSub(&ffSans, 10.5f * s, FontStyleRegular, UnitPixel);
        Font fPill(&ffSans, 9.5f * s, FontStyleBold, UnitPixel);
        Font fMonoBadge(&ffMono, 9.5f * s, FontStyleBold, UnitPixel);
        Font fFooter(&ffSans, 10.0f * s, FontStyleRegular, UnitPixel);
        Font fFooterBold(&ffSans, 10.0f * s, FontStyleBold, UnitPixel);

        StringFormat sfLeft;
        sfLeft.SetAlignment(StringAlignmentNear);
        sfLeft.SetLineAlignment(StringAlignmentCenter);
        sfLeft.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);
        sfLeft.SetTrimming(StringTrimmingEllipsisCharacter);

        StringFormat sfWrap;
        sfWrap.SetAlignment(StringAlignmentNear);
        sfWrap.SetLineAlignment(StringAlignmentNear);
        if (isRtl) sfWrap.SetFormatFlags(StringFormatFlagsDirectionRightToLeft);

        StringFormat sfRight;
        sfRight.SetAlignment(StringAlignmentFar);
        sfRight.SetLineAlignment(StringAlignmentCenter);
        sfRight.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);
        sfRight.SetTrimming(StringTrimmingEllipsisCharacter);

        StringFormat sfCenter;
        sfCenter.SetAlignment(StringAlignmentCenter);
        sfCenter.SetLineAlignment(StringAlignmentCenter);
        sfCenter.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);
        sfCenter.SetTrimming(StringTrimmingEllipsisCharacter);

        Color canvasCol = isDark ? Color(255, 21, 25, 24) : Color(255, 246, 247, 246);
        Color barCol = isDark ? Color(255, 28, 33, 31) : Color(255, 255, 255, 255);
        Color cardCol = isDark ? Color(255, 30, 36, 34) : Color(255, 255, 255, 255);
        Color cardBorderCol = isDark ? Color(255, 44, 54, 50) : Color(255, 226, 230, 228);
        Color divCol = isDark ? Color(255, 40, 49, 46) : Color(255, 229, 233, 231);
        Color fgPrimary = isDark ? Color(255, 242, 245, 244) : Color(255, 24, 28, 27);
        Color fgSecondary = isDark ? Color(255, 154, 165, 162) : Color(255, 104, 112, 110);
        Color blueCol = isDark ? Color(255, 118, 223, 184) : Color(255, 11, 77, 67);
        Color indigoCol = blueCol;

        SolidBrush bgBrush(canvasCol);
        g.FillRectangle(&bgBrush, 0, 0, width, height);

        SolidBrush barBrush(barCol);
        g.FillRectangle(&barBrush, 0.0f, 0.0f, static_cast<float>(width), 54.0f * s);
        Pen divPen(divCol, 1.0f * s);
        g.DrawLine(&divPen, 0.0f, 54.0f * s, static_cast<float>(width), 54.0f * s);

        RectF iconRect = M(20.0f * s, 9.0f * s, 36.0f * s, 36.0f * s);
        if (st->pAppIcon && st->pAppIcon->GetLastStatus() == Ok) {
            g.DrawImage(st->pAppIcon, iconRect);
        } else if (st->hWndIconBig) {
            HDC hIconDc = g.GetHDC();
            DrawIconEx(
                hIconDc,
                static_cast<int>(iconRect.X),
                static_cast<int>(iconRect.Y),
                st->hWndIconBig,
                static_cast<int>(36.0f * s),
                static_cast<int>(36.0f * s),
                0,
                nullptr,
                DI_NORMAL
            );
            g.ReleaseHDC(hIconDc);
        } else {
            FillRoundRect(g, iconRect, 8.0f * s, Color(255, 219, 39, 119));
            SolidBrush wBr(Color(255, 255, 255, 255));
            g.DrawString(L"SV", -1, &fBrand, iconRect, &sfCenter, &wBr);
        }

        SolidBrush primaryBrush(fgPrimary);
        SolidBrush secondaryBrush(fgSecondary);
        SolidBrush blueBrush(blueCol);

        RectF brandRect = M(64.0f * s, 8.0f * s, 90.0f * s, 20.0f * s);
        g.DrawString(L"SenBoard", -1, &fBrand, brandRect, &sfLeft, &primaryBrush);

        RectF verPill = M(155.0f * s, 10.0f * s, 48.0f * s, 17.0f * s);
        FillRoundRect(g, verPill, 8.5f * s, Color(isDark ? 55 : 36, blueCol.GetR(), blueCol.GetG(), blueCol.GetB()));
        g.DrawString(L"v2.1.7", -1, &fVersion, verPill, &sfCenter, &blueBrush);

        RectF modePill = M(208.0f * s, 10.0f * s, 128.0f * s, 17.0f * s);
        FillRoundRect(g, modePill, 8.5f * s, isDark ? Color(255, 28, 54, 42) : Color(255, 232, 250, 238));
        SolidBrush greenTextBrush(isDark ? Color(255, 74, 222, 128) : Color(255, 22, 163, 74));
        std::wstring headerModeText;
        if (activeLang == 0u) {
            headerModeText = st->prefs.isVni
                ? win_l10n::TrKey(uiLang, L"\u25CF \u0110ang b\u1EADt: Chu\u1EA9n VNI", L"\u25CF Active: VNI")
                : win_l10n::TrKey(uiLang, L"\u25CF \u0110ang b\u1EADt: Chu\u1EA9n Telex", L"\u25CF Active: Telex");
        } else if (activeLang == 1u) {
            headerModeText = st->prefs.latinAutoAccent
                ? L"\u25CF EN \u2022 Auto-Fix"
                : win_l10n::TrKey(uiLang, L"\u25CF EN \u2022 T\u1EAFt", L"\u25CF EN \u2022 Off");
        } else if (activeLang == 6u) {
            headerModeText = win_l10n::TrKey(uiLang, L"\u25CF ID \u2022 G\u00F5 thu\u1EA7n", L"\u25CF ID \u2022 Clean");
        } else {
            headerModeText = L"\u25CF ";
            headerModeText += win_l10n::TypingLanguageCode(activeLang);
            headerModeText += st->prefs.latinAutoAccent
                ? L" \u2022 Auto-Accent"
                : win_l10n::TrKey(uiLang, L" \u2022 T\u1EAFt", L" \u2022 Off");
        }
        g.DrawString(headerModeText.c_str(), -1, &fVersion, modePill, &sfCenter, &greenTextBrush);

        {
            RectF updPill = M(340.0f * s, 10.0f * s, 110.0f * s, 17.0f * s);
            bool updHovered = (st->hoveredRegion == HitRegion::BtnCheckUpdate);
            const bool useInAppUpdater = vielotus_tsf_guard::ShouldUseInAppSelfUpdaterOnWindows(st->isMsixPackage);
            Color updFill = updHovered
                ? (isDark ? Color(255, 54, 54, 70) : Color(255, 228, 230, 238))
                : (isDark ? Color(255, 42, 42, 54) : Color(255, 236, 236, 242));
            Color updTextCol = fgSecondary;
            std::wstring updLabel = L"Microsoft Store \u2197";

            if (useInAppUpdater) {
                using vielotus_win_updater::WinUpdateStatus;
                switch (st->updateStatus) {
                case WinUpdateStatus::Checking:
                    updLabel = win_l10n::StrUpdateChecking(uiLang);
                    break;
                case WinUpdateStatus::UpToDate:
                    updFill = updHovered
                        ? (isDark ? Color(255, 32, 64, 50) : Color(255, 214, 245, 226))
                        : (isDark ? Color(255, 24, 52, 42) : Color(255, 232, 250, 238));
                    updTextCol = isDark ? Color(255, 74, 222, 128) : Color(255, 22, 163, 74);
                    updLabel = win_l10n::StrUpdateUpToDate(uiLang);
                    break;
                case WinUpdateStatus::UpdateAvailable:
                case WinUpdateStatus::Downloading:
                case WinUpdateStatus::Verifying:
                case WinUpdateStatus::Installing: {
                    updFill = updHovered
                        ? (isDark ? Color(255, 34, 197, 94) : Color(255, 21, 128, 61))
                        : (isDark ? Color(255, 22, 163, 74) : Color(255, 22, 163, 74));
                    updTextCol = Color(255, 255, 255, 255);
                    std::wstring verW = vielotus_win_updater::Utf8ToWideString(st->updateManifest.version);
                    updLabel = std::wstring(win_l10n::TrKey(uiLang, L"\u2193 C\u1EADp nh\u1EADt", L"\u2193 Update"));
                    if (!verW.empty()) {
                        updLabel += L" v" + verW;
                    }
                    break;
                }
                case WinUpdateStatus::Error:
                    updFill = updHovered
                        ? (isDark ? Color(255, 78, 52, 28) : Color(255, 254, 228, 196))
                        : (isDark ? Color(255, 62, 42, 24) : Color(255, 255, 243, 224));
                    updTextCol = isDark ? Color(255, 251, 146, 60) : Color(255, 194, 65, 12);
                    updLabel = win_l10n::StrUpdateRetry(uiLang);
                    break;
                case WinUpdateStatus::Idle:
                default:
                    updLabel = win_l10n::StrUpdateCheck(uiLang);
                    break;
                }
            }
            FillRoundRect(g, updPill, 8.5f * s, updFill);
            SolidBrush updBrush(updTextCol);
            g.DrawString(updLabel.c_str(), -1, &fVersion, updPill, &sfCenter, &updBrush);
        }

        RectF subBrandRect = M(64.0f * s, 29.0f * s, 386.0f * s, 17.0f * s);
        g.DrawString(
            win_l10n::TrKey(
                uiLang,
                L"SenBoard \u2022 Native TSF \u2022 100% Offline",
                L"SenBoard \u2022 Native TSF \u2022 100% Offline"
            ),
            -1, &fHeaderSub, subBrandRect, &sfLeft, &secondaryBrush
        );

        RectF segBg = M(456.0f * s, 11.0f * s, 204.0f * s, 32.0f * s);
        FillRoundRect(g, segBg, 8.5f * s, isDark ? Color(255, 42, 42, 54) : Color(255, 235, 235, 240));

        RectF tab0Rect = M(459.0f * s, 14.0f * s, 98.0f * s, 26.0f * s);
        RectF tab1Rect = M(559.0f * s, 14.0f * s, 98.0f * s, 26.0f * s);
        RectF activeTabRect = (st->selectedTab == 0) ? tab0Rect : tab1Rect;
        DrawCard(
            g, activeTabRect, 6.5f * s,
            isDark ? Color(255, 58, 58, 74) : Color(255, 255, 255, 255),
            isDark ? Color(255, 82, 82, 104) : Color(35, 0, 0, 0),
            0.8f * s
        );

        SolidBrush tab0Brush(st->selectedTab == 0 ? blueCol : fgSecondary);
        SolidBrush tab1Brush(st->selectedTab == 1 ? blueCol : fgSecondary);
        g.DrawString(win_l10n::StrTabSettings(uiLang), -1, &fTab, tab0Rect, &sfCenter, &tab0Brush);
        g.DrawString(win_l10n::StrTabAbout(uiLang), -1, &fTab, tab1Rect, &sfCenter, &tab1Brush);

        if (st->selectedTab == 0) {
            Pen hairlinePen(divCol, 1.0f * s);

            // Section 1 heading (sentence case, calm inspector label)
            g.DrawString(
                win_l10n::StrSectionLanguageTyping(uiLang),
                -1, &fSecRight, M(22.0f * s, 58.0f * s, 360.0f * s, 16.0f * s), &sfLeft, &secondaryBrush
            );

            // =========================================================================
            // GROUP 1: Single Grouped Native Surface (Toolbar + Typing + Smart Bilingual)
            // =========================================================================
            RectF grp1Rect = M(20.0f * s, 77.0f * s, 640.0f * s, 158.0f * s);
            FillRoundRect(g, RectF(grp1Rect.X, grp1Rect.Y + 1.0f * s, grp1Rect.Width, grp1Rect.Height), 12.0f * s, Color(10, 0, 0, 0));
            FillRoundRect(g, grp1Rect, 12.0f * s, cardCol);
            {
                GraphicsPath grp1Path;
                AddRoundRectPath(grp1Path, grp1Rect, 12.0f * s);
                g.SetClip(&grp1Path);

                // Band 1: Active language selector & right utility actions (y=77..111)
                RectF langModePill = M(32.0f * s, 82.0f * s, 154.0f * s, 24.0f * s);
                FillRoundRect(
                    g, langModePill, 6.5f * s,
                    st->hoveredRegion == HitRegion::PillActiveLanguage
                        ? Color(isDark ? 68 : 34, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : Color(isDark ? 42 : 18, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                );
                DrawRoundRect(g, langModePill, 6.5f * s, Color(isDark ? 120 : 88, blueCol.GetR(), blueCol.GetG(), blueCol.GetB()), 1.0f * s);
                std::wstring activeLangLabel = std::wstring(win_l10n::TypingLanguageCode(activeLang))
                    + L" \u2022 " + win_l10n::TypingLanguageNativeName(activeLang) + L" \u25BE";
                g.DrawString(activeLangLabel.c_str(), -1, &fPill, langModePill, &sfCenter, &blueBrush);

                if (activeLang == 0u) {
                    const bool customAdv = (!st->prefs.modernOrthography || st->prefs.extendedTelexW);
                    const bool advHovered = (st->hoveredRegion == HitRegion::BtnTypingAdvanced);
                    RectF advBtn = M(440.0f * s, 82.0f * s, 86.0f * s, 24.0f * s);
                    Color advFill = customAdv
                        ? Color(advHovered ? 64 : 42, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : (advHovered
                            ? (isDark ? Color(255, 48, 58, 55) : Color(255, 234, 240, 238))
                            : (isDark ? Color(255, 38, 46, 44) : Color(255, 246, 247, 246)));
                    Color advBorder = customAdv
                        ? Color(140, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : cardBorderCol;
                    FillRoundRect(g, advBtn, 6.5f * s, advFill);
                    DrawRoundRect(g, advBtn, 6.5f * s, advBorder, 1.0f * s);
                    SolidBrush advTextBrush(customAdv ? blueCol : fgPrimary);
                    const wchar_t *advLabel = customAdv
                        ? win_l10n::TrKey(uiLang, L"\u2022 N\u00E2ng cao \u25BE", L"\u2022 Advanced \u25BE")
                        : win_l10n::TrKey(uiLang, L"N\u00E2ng cao \u25BE", L"Advanced \u25BE");
                    g.DrawString(advLabel, -1, &fPill, advBtn, &sfCenter, &advTextBrush);
                }

                RectF manageBtn = M(534.0f * s, 82.0f * s, 114.0f * s, 24.0f * s);
                FillRoundRect(
                    g, manageBtn, 6.5f * s,
                    st->hoveredRegion == HitRegion::BtnManageLanguages
                        ? (isDark ? Color(255, 48, 58, 55) : Color(255, 234, 240, 238))
                        : (isDark ? Color(255, 38, 46, 44) : Color(255, 246, 247, 246))
                );
                DrawRoundRect(g, manageBtn, 6.5f * s, cardBorderCol, 1.0f * s);
                g.DrawString(win_l10n::StrManageLanguages(uiLang), -1, &fPill, manageBtn, &sfCenter, &primaryBrush);

                // Hairline separator 1
                g.DrawLine(&hairlinePen, 20.0f * s, 111.0f * s, 660.0f * s, 111.0f * s);

                // Band 2: Typing Method Segmented Well + Tone-First (y=111..181)
                if (activeLang == 0u) {
                    // Paired segmented well for Telex / VNI
                    RectF segWell = M(32.0f * s, 120.0f * s, 388.0f * s, 52.0f * s);
                    FillRoundRect(g, segWell, 9.0f * s, isDark ? Color(255, 22, 27, 25) : Color(255, 241, 244, 243));

                    auto drawTypingSegment = [&](float sx, bool selected, bool hovered, const WCHAR *title, const WCHAR *monoHint) {
                        RectF segR = M(sx * s, 123.0f * s, 190.0f * s, 46.0f * s);
                        if (selected) {
                            FillRoundRect(g, segR, 7.0f * s, isDark ? Color(255, 35, 45, 42) : Color(255, 255, 255, 255));
                            DrawRoundRect(g, segR, 7.0f * s, Color(isDark ? 190 : 165, blueCol.GetR(), blueCol.GetG(), blueCol.GetB()), 1.4f * s);
                        } else if (hovered) {
                            FillRoundRect(g, segR, 7.0f * s, isDark ? Color(255, 31, 38, 36) : Color(255, 248, 250, 249));
                        }
                        std::wstring head = selected ? (std::wstring(L"\u2713 ") + title) : std::wstring(title);
                        SolidBrush headBr(selected ? blueCol : fgPrimary);
                        g.DrawString(head.c_str(), -1, &fCardTitle, M((sx + 10.0f) * s, 126.0f * s, 170.0f * s, 20.0f * s), &sfLeft, &headBr);
                        g.DrawString(monoHint, -1, &fMonoBadge, M((sx + 10.0f) * s, 147.0f * s, 170.0f * s, 17.0f * s), &sfLeft, &secondaryBrush);
                    };

                    drawTypingSegment(
                        35.0f,
                        !st->prefs.isVni,
                        st->hoveredRegion == HitRegion::CardTelex,
                        win_l10n::TrKey(uiLang, L"Telex", L"Telex"),
                        L"s f r x j w \u00B7 vieetj \u2192 vi\u1EC7t"
                    );
                    drawTypingSegment(
                        227.0f,
                        st->prefs.isVni,
                        st->hoveredRegion == HitRegion::CardVni,
                        win_l10n::TrKey(uiLang, L"VNI", L"VNI"),
                        L"1\u20135, 6\u20139 \u00B7 viet65 \u2192 vi\u1EC7t"
                    );

                    // Vertical hairline between paired method and independent Tone-First toggle
                    RectF vSep = M(434.0f * s, 121.0f * s, 1.0f * s, 50.0f * s);
                    g.DrawLine(&hairlinePen, vSep.X, vSep.Y, vSep.X, vSep.Y + vSep.Height);

                    // Right ~38%: Tone-First independent toggle
                    if (st->hoveredRegion == HitRegion::BarSenFlex) {
                        SolidBrush hovBr(isDark ? Color(255, 36, 44, 41) : Color(255, 248, 250, 249));
                        g.FillRectangle(&hovBr, M(435.0f * s, 111.0f * s, 225.0f * s, 70.0f * s));
                    }
                    g.DrawString(
                        win_l10n::TrKey(uiLang, L"D\u1EA5u tr\u01B0\u1EDBc \u00E2m", L"Tone-First"),
                        -1, &fTileTitle, M(448.0f * s, 125.0f * s, 152.0f * s, 20.0f * s), &sfLeft, &primaryBrush
                    );
                    g.DrawString(
                        L"rrung \u2192 r\u1EE7ng",
                        -1, &fMonoBadge, M(448.0f * s, 147.0f * s, 152.0f * s, 17.0f * s), &sfLeft, &secondaryBrush
                    );
                    DrawPillSwitch(g, s, canvasW, isRtl, isDark, 612.0f, 136.0f, st->prefs.senFlex, blueCol);
                } else {
                    const bool supportsAutoFix = (activeLang != 6u);
                    const wchar_t *cardTitle = (activeLang == 1u)
                        ? win_l10n::StrAutoFixLabel(uiLang)
                        : ((activeLang == 6u) ? L"Bahasa Indonesia" : win_l10n::StrAutoAccentLabel(uiLang));
                    const wchar_t *cardSub = (activeLang == 6u)
                        ? win_l10n::StrIndonesianCleanSub(uiLang)
                        : win_l10n::StrLatinAutoAccentExamples(activeLang);
                    DrawGroupedInspectorRow(
                        g, s, canvasW, isRtl, isDark,
                        20.0f, 111.0f, 640.0f, 70.0f,
                        supportsAutoFix ? st->prefs.latinAutoAccent : true,
                        st->hoveredRegion == HitRegion::CardGlobalLatinMode,
                        blueCol,
                        win_l10n::TypingLanguageCode(activeLang),
                        cardTitle,
                        cardSub,
                        nullptr,
                        false,
                        supportsAutoFix,
                        fCardTitle, fSub, fPill, sfLeft, sfCenter
                    );
                }

                // Hairline separator 2
                g.DrawLine(&hairlinePen, 20.0f * s, 181.0f * s, 660.0f * s, 181.0f * s);

                // Band 3: Full-width soft Emerald Smart Bilingual band (y=181..235)
                const bool biOn = st->prefs.smartBilingual;
                const bool biHov = (st->hoveredRegion == HitRegion::TileSmartBilingual);
                Color biBg = biOn
                    ? (isDark
                        ? (biHov ? Color(255, 24, 52, 46) : Color(255, 20, 44, 39))
                        : (biHov ? Color(255, 232, 244, 240) : Color(255, 239, 247, 244)))
                    : (biHov
                        ? (isDark ? Color(255, 36, 44, 41) : Color(255, 248, 250, 249))
                        : cardCol);
                SolidBrush biBgBrush(biBg);
                g.FillRectangle(&biBgBrush, M(20.0f * s, 181.0f * s, 640.0f * s, 54.0f * s));

                RectF biIcon = M(32.0f * s, 195.0f * s, 26.0f * s, 26.0f * s);
                FillRoundRect(
                    g, biIcon, 7.0f * s,
                    biOn
                        ? Color(isDark ? 65 : 36, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : (isDark ? Color(255, 42, 50, 47) : Color(255, 238, 241, 240))
                );
                SolidBrush biIconBr(biOn ? blueCol : fgSecondary);
                g.DrawString(L"Bi", -1, &fPill, biIcon, &sfCenter, &biIconBr);

                g.DrawString(
                    win_l10n::StrSmartBilingualTitle(uiLang),
                    -1, &fTileTitle, M(66.0f * s, 189.0f * s, 196.0f * s, 20.0f * s), &sfLeft, &primaryBrush
                );
                RectF recPill = M(264.0f * s, 190.0f * s, 96.0f * s, 18.0f * s);
                FillRoundRect(
                    g, recPill, 9.0f * s,
                    biOn
                        ? Color(isDark ? 55 : 28, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : (isDark ? Color(255, 42, 50, 47) : Color(255, 236, 240, 239))
                );
                g.DrawString(
                    biOn
                        ? win_l10n::TrKey(uiLang, L"\u0110ang b\u1EADt", L"On")
                        : win_l10n::TrKey(uiLang, L"Anh\u2013Vi\u1EC7t", L"EN\u2013VI"),
                    -1, &fVersion, recPill, &sfCenter, biOn ? &blueBrush : &secondaryBrush
                );
                g.DrawString(
                    biOn ? win_l10n::StrSmartBilingualOnSub(uiLang) : win_l10n::StrSmartBilingualOffSub(uiLang),
                    -1, &fSub, M(66.0f * s, 210.0f * s, 530.0f * s, 17.0f * s), &sfLeft, &secondaryBrush
                );
                DrawPillSwitch(g, s, canvasW, isRtl, isDark, 612.0f, 198.0f, biOn, blueCol);

                g.ResetClip();
            }
            DrawRoundRect(g, grp1Rect, 12.0f * s, cardBorderCol, 1.0f * s);

            // Section 2 heading + optional semantic amber conflict badge
            g.DrawString(
                win_l10n::StrSectionUtilities(uiLang),
                -1, &fSecRight, M(22.0f * s, 243.0f * s, 316.0f * s, 16.0f * s), &sfLeft, &secondaryBrush
            );
            if (!st->conflictImeSummary.empty()) {
                bool hov = (st->hoveredRegion == HitRegion::BadgeImeConflict);
                Color warnBg = st->isDark
                    ? (hov ? Color(90, 255, 180, 0) : Color(60, 255, 165, 0))
                    : (hov ? Color(255, 238, 198) : Color(255, 246, 224));
                Color warnBorder = st->isDark ? Color(200, 255, 185, 45) : Color(217, 119, 6);
                Color warnText = st->isDark ? Color(255, 214, 92) : Color(161, 78, 0);
                RectF badgeRect = M(340.0f * s, 241.0f * s, 320.0f * s, 20.0f * s);
                FillRoundRect(g, badgeRect, 6.0f * s, warnBg);
                DrawRoundRect(g, badgeRect, 6.0f * s, warnBorder, 1.0f);
                SolidBrush warnBrush(warnText);
                StringFormat sfWarn;
                sfWarn.SetAlignment(StringAlignmentCenter);
                sfWarn.SetLineAlignment(StringAlignmentCenter);
                sfWarn.SetTrimming(StringTrimmingEllipsisCharacter);
                sfWarn.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);
                const bool isAutoYield = (vielotus_tsf_guard::NormalizeConflictPolicy(st->prefs.conflictPolicy) ==
                                          static_cast<uint32_t>(vielotus_tsf_guard::ConflictPolicy::AutoYield));
                std::wstring warnMsg = win_l10n::ReplacePlaceholders(
                    isAutoYield
                        ? win_l10n::TrKey(
                              uiLang,
                              L"\u26A0 \u0110ang t\u1EA1m nh\u01B0\u1EDDng {0} \u2014 B\u1EA5m x\u1EED l\u00FD",
                              L"\u26A0 Yielding to {0} \u2014 Click to resolve"
                          )
                        : win_l10n::TrKey(
                              uiLang,
                              L"\u26A0 \u0110ang ch\u1EA1y {0} \u2014 B\u1EA5m \u0111\u1EC3 t\u1EAFt",
                              L"\u26A0 {0} running \u2014 Click to close"
                          ),
                    st->conflictImeSummary
                );
                g.DrawString(
                    warnMsg.c_str(), -1, &fSecRight,
                    M(346.0f * s, 241.0f * s, 308.0f * s, 20.0f * s), &sfWarn, &warnBrush
                );
            }

            // =========================================================================
            // GROUP 2 LEFT PANEL: Gõ tắt & Mẫu câu | Chế độ Code | Tốc gõ phụ âm
            // =========================================================================
            RectF leftPanel = M(20.0f * s, 264.0f * s, 314.0f * s, 204.0f * s);
            FillRoundRect(g, RectF(leftPanel.X, leftPanel.Y + 1.0f * s, leftPanel.Width, leftPanel.Height), 12.0f * s, Color(10, 0, 0, 0));
            FillRoundRect(g, leftPanel, 12.0f * s, cardCol);
            {
                GraphicsPath leftPath;
                AddRoundRectPath(leftPath, leftPanel, 12.0f * s);
                g.SetClip(&leftPath);

                // Row 1: Text Shortcuts (explicit Manage button + Switch)
                DrawGroupedInspectorRow(
                    g, s, canvasW, isRtl, isDark,
                    20.0f, 264.0f, 314.0f, 68.0f,
                    st->prefs.macroEnabled,
                    st->hoveredRegion == HitRegion::TileMacroToggle || st->hoveredRegion == HitRegion::BtnMacroManage,
                    blueCol,
                    L"GT",
                    win_l10n::TrKey(uiLang, L"G\u00F5 t\u1EAFt & M\u1EABu c\u00E2u", L"Text Shortcuts"),
                    st->prefs.macroEnabled
                        ? win_l10n::TrKey(uiLang, L"\u0110ang b\u1EADt \u2022 T\u1EF1 bung vi\u1EBFt t\u1EAFt", L"On \u2022 Auto-expand")
                        : win_l10n::TrKey(uiLang, L"\u0110ang t\u1EAFt \u2022 B\u1EA5m \u0111\u1EC3 b\u1EADt", L"Off \u2022 Click to enable"),
                    win_l10n::TrKey(uiLang, L"Qu\u1EA3n l\u00FD", L"Manage"),
                    st->hoveredRegion == HitRegion::BtnMacroManage,
                    true,
                    fTileTitle, fSub, fPill, sfLeft, sfCenter
                );
                g.DrawLine(&hairlinePen, 20.0f * s, 332.0f * s, 334.0f * s, 332.0f * s);

                // Row 2: Code / IDE Mode
                DrawGroupedInspectorRow(
                    g, s, canvasW, isRtl, isDark,
                    20.0f, 332.0f, 314.0f, 68.0f,
                    st->prefs.developerMode,
                    st->hoveredRegion == HitRegion::TileDevMode,
                    blueCol,
                    L"<>",
                    win_l10n::TrKey(uiLang, L"Ch\u1EBF \u0111\u1ED9 Code / IDE", L"Code / IDE Mode"),
                    st->prefs.developerMode
                        ? win_l10n::TrKey(uiLang, L"T\u1EF1 ng\u1EAFt d\u1EA5u trong `code` & CLI", L"Pause tones in `code` & CLI")
                        : win_l10n::TrKey(uiLang, L"G\u00F5 \u0111a ng\u00F4n ng\u1EEF ti\u00EAu chu\u1EA9n", L"Standard multilingual typing"),
                    nullptr,
                    false,
                    true,
                    fTileTitle, fSub, fPill, sfLeft, sfCenter
                );
                g.DrawLine(&hairlinePen, 20.0f * s, 400.0f * s, 334.0f * s, 400.0f * s);

                // Row 3: Quick Consonants (multi-select Emerald checkmark pills)
                const bool showQuickConsonants = vielotus_tsf_guard::ShouldShowVietnameseQuickConsonantsTile(activeLang);
                const bool anyConsonantActive = showQuickConsonants && (st->prefs.quickTelex || st->prefs.relaxedCoda);
                RectF qcIcon = M(32.0f * s, 408.0f * s, 20.0f * s, 20.0f * s);
                FillRoundRect(
                    g, qcIcon, 5.5f * s,
                    anyConsonantActive
                        ? Color(isDark ? 48 : 30, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : (isDark ? Color(255, 40, 48, 45) : Color(255, 240, 242, 241))
                );
                SolidBrush qcIconBr(anyConsonantActive ? blueCol : fgSecondary);
                g.DrawString(L"\u26A1", -1, &fVersion, qcIcon, &sfCenter, &qcIconBr);

                g.DrawString(
                    win_l10n::TrKey(uiLang, L"T\u1ED1c g\u00F5 ph\u1EE5 \u00E2m", L"Quick Consonants"),
                    -1, &fTileTitle, M(58.0f * s, 408.0f * s, 224.0f * s, 20.0f * s), &sfLeft,
                    showQuickConsonants ? &primaryBrush : &secondaryBrush
                );
                RectF viTagRect = M(294.0f * s, 409.0f * s, 28.0f * s, 17.0f * s);
                FillRoundRect(g, viTagRect, 8.5f * s, isDark ? Color(255, 40, 48, 45) : Color(255, 238, 241, 240));
                g.DrawString(L"VI", -1, &fVersion, viTagRect, &sfCenter, &secondaryBrush);

                if (showQuickConsonants) {
                    DrawMultiSelectPill(
                        g, s, canvasW, isRtl, isDark,
                        32.0f, 435.0f, 140.0f, 23.0f,
                        win_l10n::TrKey(uiLang, L"\u0110\u1EA7u (cc/gg/qq)", L"Initial (cc/gg/qq)"),
                        st->prefs.quickTelex,
                        st->hoveredRegion == HitRegion::ChipQuickTelex,
                        blueCol, fPill, sfCenter
                    );
                    DrawMultiSelectPill(
                        g, s, canvasW, isRtl, isDark,
                        182.0f, 435.0f, 140.0f, 23.0f,
                        win_l10n::TrKey(uiLang, L"Cu\u1ED1i (-g/-h/-k)", L"Final (-g/-h/-k)"),
                        st->prefs.relaxedCoda,
                        st->hoveredRegion == HitRegion::ChipRelaxedCoda,
                        blueCol, fPill, sfCenter
                    );
                } else {
                    g.DrawString(
                        win_l10n::TrKey(uiLang, L"Ch\u1EC9 \u00E1p d\u1EE5ng khi g\u00F5 Ti\u1EBFng Vi\u1EC7t", L"Applies to Vietnamese typing only"),
                        -1, &fSub, M(32.0f * s, 436.0f * s, 290.0f * s, 18.0f * s), &sfLeft, &secondaryBrush
                    );
                }

                g.ResetClip();
            }
            DrawRoundRect(g, leftPanel, 12.0f * s, cardBorderCol, 1.0f * s);

            // =========================================================================
            // GROUP 2 RIGHT PANEL: Ẩn gạch chân | Phím tắt & theo app | Khởi động
            // =========================================================================
            RectF rightPanel = M(346.0f * s, 264.0f * s, 314.0f * s, 204.0f * s);
            FillRoundRect(g, RectF(rightPanel.X, rightPanel.Y + 1.0f * s, rightPanel.Width, rightPanel.Height), 12.0f * s, Color(10, 0, 0, 0));
            FillRoundRect(g, rightPanel, 12.0f * s, cardCol);
            {
                GraphicsPath rightPath;
                AddRoundRectPath(rightPath, rightPanel, 12.0f * s);
                g.SetClip(&rightPath);

                // Row 1: Hide Underline (Direct Mode / TSF)
                const wchar_t *hideUlSub = nullptr;
                if (activeLang == 0u) {
                    hideUlSub = st->prefs.hideUnderline
                        ? win_l10n::TrKey(uiLang, L"Direct Mode \u2022 Kh\u00F4ng g\u1EA1ch ch\u00E2n", L"Direct Mode \u2022 Zero underline")
                        : win_l10n::TrKey(uiLang, L"G\u1EA1ch ch\u00E2n TSF truy\u1EC1n th\u1ED1ng", L"Traditional TSF underline");
                } else {
                    hideUlSub = st->prefs.hideUnderline
                        ? win_l10n::TrKey(uiLang, L"Ti\u1EBFng Vi\u1EC7t \u2022 Direct Mode", L"Vietnamese \u2022 Direct Mode")
                        : win_l10n::TrKey(uiLang, L"Ti\u1EBFng Vi\u1EC7t \u2022 TSF m\u1EB7c \u0111\u1ECBnh", L"Vietnamese \u2022 Standard TSF");
                }
                DrawGroupedInspectorRow(
                    g, s, canvasW, isRtl, isDark,
                    346.0f, 264.0f, 314.0f, 68.0f,
                    st->prefs.hideUnderline,
                    st->hoveredRegion == HitRegion::TileHideUnderline,
                    blueCol,
                    L"Aa",
                    win_l10n::TrKey(uiLang, L"\u1EA8n g\u1EA1ch ch\u00E2n khi g\u00F5", L"Hide Underline"),
                    hideUlSub,
                    nullptr,
                    false,
                    true,
                    fTileTitle, fSub, fPill, sfLeft, sfCenter
                );
                g.DrawLine(&hairlinePen, 346.0f * s, 332.0f * s, 660.0f * s, 332.0f * s);

                // Row 2: Hotkey & Per-App Memory (2 inline multi-select Emerald pills)
                const bool hotkeyEnabled = (st->prefs.toggleHotkeyMode != 1u) && (enabledCount > 1);
                const bool anySysPillActive = hotkeyEnabled || st->prefs.perAppLanguageMemory;
                RectF hkIcon = M(358.0f * s, 340.0f * s, 20.0f * s, 20.0f * s);
                FillRoundRect(
                    g, hkIcon, 5.5f * s,
                    anySysPillActive
                        ? Color(isDark ? 48 : 30, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                        : (isDark ? Color(255, 40, 48, 45) : Color(255, 240, 242, 241))
                );
                SolidBrush hkIconBr(anySysPillActive ? blueCol : fgSecondary);
                g.DrawString(L"HK", -1, &fVersion, hkIcon, &sfCenter, &hkIconBr);

                g.DrawString(
                    win_l10n::TrKey(uiLang, L"Ph\u00EDm t\u1EAFt & theo \u1EE9ng d\u1EE5ng", L"Shortcut & per-app"),
                    -1, &fTileTitle, M(384.0f * s, 340.0f * s, 262.0f * s, 20.0f * s), &sfLeft, &primaryBrush
                );
                std::wstring hotkeyPillText = std::wstring(win_l10n::StrToggleHotkeyPill(uiLang, st->prefs.toggleHotkeyMode)) + L" \u25BE";
                DrawMultiSelectPill(
                    g, s, canvasW, isRtl, isDark,
                    358.0f, 367.0f, 140.0f, 23.0f,
                    hotkeyPillText.c_str(),
                    hotkeyEnabled,
                    st->hoveredRegion == HitRegion::TileToggleHotkey,
                    blueCol, fPill, sfCenter
                );
                DrawMultiSelectPill(
                    g, s, canvasW, isRtl, isDark,
                    508.0f, 367.0f, 140.0f, 23.0f,
                    win_l10n::TrKey(uiLang, L"Nh\u1EDB theo app", L"Per-app"),
                    st->prefs.perAppLanguageMemory,
                    st->hoveredRegion == HitRegion::TilePerAppLanguage,
                    blueCol, fPill, sfCenter
                );
                g.DrawLine(&hairlinePen, 346.0f * s, 400.0f * s, 660.0f * s, 400.0f * s);

                // Row 3: Launch with Windows
                DrawGroupedInspectorRow(
                    g, s, canvasW, isRtl, isDark,
                    346.0f, 400.0f, 314.0f, 68.0f,
                    st->prefs.startWithWindows,
                    st->hoveredRegion == HitRegion::TileStartWithWindows,
                    blueCol,
                    L"\u21BB",
                    win_l10n::TrKey(uiLang, L"Kh\u1EDFi \u0111\u1ED9ng c\u00F9ng Windows", L"Launch with Windows"),
                    st->prefs.startWithWindows
                        ? win_l10n::TrKey(uiLang, L"T\u1EF1 \u0111\u1ED9ng s\u1EB5n s\u00E0ng \u2022 Thu\u1EA7n TSF", L"Auto-ready on sign-in \u2022 Pure TSF")
                        : win_l10n::TrKey(uiLang, L"\u0110ang t\u1EAFt \u2022 B\u1EA5m \u0111\u1EC3 b\u1EADt", L"Off \u2022 Click to enable"),
                    nullptr,
                    false,
                    true,
                    fTileTitle, fSub, fPill, sfLeft, sfCenter
                );

                g.ResetClip();
            }
            DrawRoundRect(g, rightPanel, 12.0f * s, cardBorderCol, 1.0f * s);

            // =========================================================================
            // LIVE SCRATCHPAD (y=478..518, aligned with hTestEdit at y=487)
            // =========================================================================
            RectF stripRect = M(20.0f * s, 478.0f * s, 640.0f * s, 40.0f * s);
            DrawCard(
                g, stripRect, 10.0f * s,
                cardCol,
                cardBorderCol,
                1.0f * s
            );

            g.DrawString(
                win_l10n::TrKey(uiLang, L"\u2726 Th\u1EED g\u00F5:", L"\u2726 Test:"),
                -1, &fBodyBold, M(32.0f * s, 478.0f * s, 76.0f * s, 40.0f * s), &sfLeft, &blueBrush
            );
            if (!st->hTestEdit) {
                g.DrawString(
                    st->prefs.isVni
                        ? L"tru7o7ng3 \u2192 tr\u01B0\u1EDFng \u2022 12ha2 \u2192 12h\u00E0 \u2022 window user"
                        : L"truowngr \u2192 tr\u01B0\u1EDFng \u2022 12haf \u2192 12h\u00E0 \u2022 window user",
                    -1, &fSub, M(110.0f * s, 478.0f * s, 476.0f * s, 40.0f * s), &sfLeft, &secondaryBrush
                );
            }

            RectF clearBtn = M(594.0f * s, 485.0f * s, 56.0f * s, 26.0f * s);
            FillRoundRect(
                g, clearBtn, 6.5f * s,
                st->hoveredRegion == HitRegion::BtnClearTestEdit
                    ? (isDark ? Color(255, 48, 58, 55) : Color(255, 234, 240, 238))
                    : (isDark ? Color(255, 38, 46, 44) : Color(255, 244, 246, 245))
            );
            DrawRoundRect(g, clearBtn, 6.5f * s, cardBorderCol, 1.0f * s);
            g.DrawString(win_l10n::TrKey(uiLang, L"Xo\u00E1 th\u1EED", L"Clear"), -1, &fPill, clearBtn, &sfCenter, &secondaryBrush);
        } else {
            SolidBrush indigoBrush(indigoCol);
            Color greenCol = isDark ? Color(255, 74, 222, 128) : Color(255, 22, 163, 74);
            SolidBrush greenBrush(greenCol);
            SolidBrush whiteTextBrush(Color(255, 255, 255, 255));

            DrawCard(g, M(20.0f * s, 68.0f * s, 640.0f * s, 88.0f * s), 10.0f * s, cardCol, cardBorderCol);
            g.DrawString(
                win_l10n::TrKey(uiLang, L"\u2726 S\u1EE8 M\u1EC6NH SENBOARD", L"\u2726 SENBOARD MISSION"),
                -1, &fSecHdr, M(34.0f * s, 77.0f * s, 220.0f * s, 18.0f * s), &sfLeft, &indigoBrush
            );
            g.DrawString(
                win_l10n::TrKey(
                    uiLang,
                    L"SenBoard \u2022 Native TSF \u2022 100% Offline",
                    L"SenBoard \u2022 Native TSF \u2022 100% Offline"
                ),
                -1, &fSub, M(280.0f * s, 77.0f * s, 366.0f * s, 18.0f * s), &sfRight, &secondaryBrush
            );
            g.DrawString(
                win_l10n::StrAboutTagline(uiLang),
                -1, &fTileTitle, M(34.0f * s, 102.0f * s, 612.0f * s, 44.0f * s), &sfWrap, &primaryBrush
            );

            DrawCard(
                g, M(20.0f * s, 168.0f * s, 314.0f * s, 104.0f * s), 10.0f * s,
                cardCol,
                Color(120, greenCol.GetR(), greenCol.GetG(), greenCol.GetB()), 1.1f * s
            );
            g.DrawString(
                win_l10n::TrKey(uiLang, L"Quy\u1EC1n ri\u00EAng t\u01B0 & An to\u00E0n", L"Privacy & Security"),
                -1, &fTileTitle, M(34.0f * s, 180.0f * s, 168.0f * s, 20.0f * s), &sfLeft, &primaryBrush
            );
            RectF privacyBadge = M(208.0f * s, 181.0f * s, 112.0f * s, 18.0f * s);
            FillRoundRect(g, privacyBadge, 9.0f * s, Color(isDark ? 55 : 36, greenCol.GetR(), greenCol.GetG(), greenCol.GetB()));
            g.DrawString(
                win_l10n::TrKey(uiLang, L"100% NGO\u1EA0I TUY\u1EBEN", L"100% OFFLINE"),
                -1, &fPill, privacyBadge, &sfCenter, &greenBrush
            );
            g.DrawString(
                win_l10n::TrKey(
                    uiLang,
                    L"Thu\u1EA7n chu\u1EA9n Windows TSF, kh\u00F4ng ch\u1EA1y ti\u1EBFn tr\u00ECnh n\u1EC1n, kh\u00F4ng thu th\u1EADp ph\u00EDm b\u1EA5m hay g\u1EEDi d\u1EEF li\u1EC7u ra m\u1EA1ng.",
                    L"Pure Windows TSF with no background daemon, zero keylogging, and no network telemetry."
                ),
                -1, &fSub, M(34.0f * s, 209.0f * s, 286.0f * s, 54.0f * s), &sfWrap, &secondaryBrush
            );

            DrawCard(
                g, M(346.0f * s, 168.0f * s, 314.0f * s, 104.0f * s), 10.0f * s,
                cardCol,
                Color(120, blueCol.GetR(), blueCol.GetG(), blueCol.GetB()), 1.1f * s
            );
            g.DrawString(
                win_l10n::TrKey(uiLang, L"\u0110a n\u1EC1n t\u1EA3ng", L"Cross-Platform"),
                -1, &fTileTitle, M(360.0f * s, 180.0f * s, 184.0f * s, 20.0f * s), &sfLeft, &primaryBrush
            );
            RectF platformBadge = M(554.0f * s, 181.0f * s, 92.0f * s, 18.0f * s);
            FillRoundRect(g, platformBadge, 9.0f * s, Color(isDark ? 55 : 36, blueCol.GetR(), blueCol.GetG(), blueCol.GetB()));
            g.DrawString(L"SENBOARD", -1, &fPill, platformBadge, &sfCenter, &blueBrush);
            g.DrawString(
                win_l10n::TrKey(
                    uiLang,
                    L"Tr\u1EA3i nghi\u1EC7m g\u00F5 \u0111a ng\u00F4n ng\u1EEF \u0111\u1ED3ng nh\u1EA5t tr\u00EAn macOS, Windows, Linux, iOS v\u00E0 Android v\u1EDBi l\u00F5i SenBoard thu\u1EA7n b\u1EA3n \u0111\u1ECBa.",
                    L"Consistent multilingual typing across macOS, Windows, Linux, iOS, and Android with the native SenBoard engine."
                ),
                -1, &fSub, M(360.0f * s, 209.0f * s, 286.0f * s, 54.0f * s), &sfWrap, &secondaryBrush
            );

            DrawCard(g, M(20.0f * s, 284.0f * s, 640.0f * s, 64.0f * s), 10.0f * s, cardCol, cardBorderCol);

            SolidBrush ctaTextBrush(isDark ? Color(255, 11, 46, 39) : Color(255, 255, 255, 255));
            auto drawLinkBtn = [&](float bx, float bw, const WCHAR *label, bool hovered, bool primaryCta) {
                RectF btnR = M(bx * s, 298.0f * s, bw * s, 36.0f * s);
                if (primaryCta) {
                    FillRoundRect(g, btnR, 8.0f * s, hovered ? (isDark ? Color(255, 92, 198, 160) : Color(255, 15, 104, 90)) : blueCol);
                    g.DrawString(label, -1, &fBodyBold, btnR, &sfCenter, &ctaTextBrush);
                } else {
                    FillRoundRect(
                        g, btnR, 8.0f * s,
                        hovered
                            ? (isDark ? Color(255, 58, 58, 76) : Color(255, 236, 238, 248))
                            : (isDark ? Color(255, 46, 46, 60) : Color(255, 245, 245, 249))
                    );
                    DrawRoundRect(g, btnR, 8.0f * s, isDark ? Color(255, 72, 72, 92) : Color(255, 222, 222, 228), 1.0f * s);
                    g.DrawString(label, -1, &fSub, btnR, &sfCenter, &primaryBrush);
                }
            };

            drawLinkBtn(32.0f, 300.0f, win_l10n::StrFeedbackLabel(uiLang), st->hoveredRegion == HitRegion::RowFeedback, true);
            drawLinkBtn(344.0f, 304.0f, L"senboard.app \u2197", st->hoveredRegion == HitRegion::RowWebsite, false);
        }

        g.FillRectangle(&barBrush, 0.0f, 528.0f * s, static_cast<float>(width), 40.0f * s);
        g.DrawLine(&divPen, 0.0f, 528.0f * s, static_cast<float>(width), 528.0f * s);

        SolidBrush greenDotBrush(Color(255, 34, 197, 94));
        g.FillEllipse(&greenDotBrush, M(20.0f * s, 545.0f * s, 6.5f * s, 6.5f * s));
        wchar_t footerSummary[128]{};
        if (enabledCount <= 1) {
            std::swprintf(
                footerSummary, 128, L"%s \u2022 1 %s",
                win_l10n::TypingLanguageNativeName(activeLang),
                win_l10n::TrKey(uiLang, L"ng\u00F4n ng\u1EEF", L"language")
            );
        } else {
            const wchar_t *hotkeyFooterLabel = win_l10n::StrToggleHotkeyPill(uiLang, st->prefs.toggleHotkeyMode);
            std::swprintf(
                footerSummary, 128, L"%s \u2022 %d %s \u2022 %s",
                win_l10n::TypingLanguageNativeName(activeLang),
                enabledCount,
                win_l10n::TrKey(uiLang, L"ng\u00F4n ng\u1EEF", L"languages"),
                hotkeyFooterLabel
            );
        }
        g.DrawString(
            footerSummary,
            -1, &fFooter, M(32.0f * s, 528.0f * s, 428.0f * s, 40.0f * s), &sfLeft, &secondaryBrush
        );

        RectF langPill = M(468.0f * s, 535.0f * s, 64.0f * s, 26.0f * s);
        FillRoundRect(
            g, langPill, 13.0f * s,
            st->hoveredRegion == HitRegion::FooterLanguage
                ? (isDark ? Color(255, 58, 58, 76) : Color(255, 232, 234, 244))
                : (isDark ? Color(255, 42, 42, 54) : Color(255, 242, 242, 247))
        );
        DrawRoundRect(g, langPill, 13.0f * s, isDark ? Color(255, 70, 70, 88) : Color(255, 214, 214, 224), 1.0f * s);
        std::wstring langLabel = std::wstring(win_l10n::LanguageShortLabel(st->prefs.uiLanguage)) + L" \u25BE";
        g.DrawString(langLabel.c_str(), -1, &fFooterBold, langPill, &sfCenter, &primaryBrush);

        RectF fbPill = M(540.0f * s, 535.0f * s, 120.0f * s, 26.0f * s);
        FillRoundRect(
            g, fbPill, 13.0f * s,
            st->hoveredRegion == HitRegion::FooterFeedback
                ? Color(isDark ? 85 : 55, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
                : Color(isDark ? 55 : 32, blueCol.GetR(), blueCol.GetG(), blueCol.GetB())
        );
        DrawRoundRect(g, fbPill, 13.0f * s, Color(140, blueCol.GetR(), blueCol.GetG(), blueCol.GetB()), 1.0f * s);
        g.DrawString(win_l10n::StrFeedbackLabel(uiLang), -1, &fFooterBold, fbPill, &sfCenter, &blueBrush);
    }

    const DWORD prevLayout = SetLayout(hdc, 0);
    BitBlt(hdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
    if (prevLayout != GDI_ERROR) {
        SetLayout(hdc, prevLayout);
    }
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static void OpenMicrosoftStorePage(HWND hwnd) {
    HINSTANCE res = ShellExecuteW(
        hwnd,
        L"open",
        L"ms-windows-store://pdp/?productid=9PF5K64GXXSH",
        nullptr,
        nullptr,
        SW_SHOWNORMAL
    );
    if (reinterpret_cast<INT_PTR>(res) <= 32) {
        ShellExecuteW(
            hwnd,
            L"open",
            L"https://apps.microsoft.com/detail/9PF5K64GXXSH",
            nullptr,
            nullptr,
            SW_SHOWNORMAL
        );
    }
}

static std::wstring GetAppDataMacrosPath() {
    WCHAR appData[MAX_PATH] = {};
    if (ExpandEnvironmentStringsW(L"%APPDATA%\\VieLotusIM", appData, MAX_PATH) > 0) {
        CreateDirectoryW(appData, nullptr);
        vielotus_win_installer::GrantAppContainerReadExecuteAcl(appData);
        return std::wstring(appData) + L"\\macros.json";
    }
    return L"";
}

static bool ReadUtf8FileLimited(const std::wstring &path, size_t maxBytes, std::string &outUtf8) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hFile, &sz) || sz.QuadPart <= 0 || static_cast<size_t>(sz.QuadPart) > maxBytes) {
        CloseHandle(hFile);
        return false;
    }
    outUtf8.resize(static_cast<size_t>(sz.QuadPart));
    DWORD readBytes = 0;
    BOOL ok = ReadFile(hFile, &outUtf8[0], static_cast<DWORD>(outUtf8.size()), &readBytes, nullptr);
    CloseHandle(hFile);
    if (!ok) return false;
    outUtf8.resize(readBytes);
    if (outUtf8.size() >= 3 &&
        static_cast<unsigned char>(outUtf8[0]) == 0xEF &&
        static_cast<unsigned char>(outUtf8[1]) == 0xBB &&
        static_cast<unsigned char>(outUtf8[2]) == 0xBF) {
        outUtf8.erase(0, 3);
    }
    return true;
}

static bool WriteUtf8FileAtomicWithAcl(const std::wstring &path, const std::string &content) {
    std::wstring tmpPath = path + L".tmp";
    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = content.empty()
        ? TRUE
        : WriteFile(hFile, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    FlushFileBuffers(hFile);
    CloseHandle(hFile);
    if (!ok || written != content.size()) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    vielotus_win_installer::GrantAppContainerReadExecuteAcl(path);
    return true;
}

static void AppendJsonEscaped(std::string &out, const std::string &raw) {
    out.push_back('"');
    for (unsigned char c : raw) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[7];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

static std::string TrimAsciiCopy(const std::string &s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

static void PopulateWindowsDefaultMacros(std::map<std::string, std::string> &m) {
    m["sg"] = "S\xC3\xA0i G\xC3\xB2n";
    m["hn"] = "H\xC3\xA0 N\xE1\xBB\x99i";
    m["dn"] = "\xC4\x90\xC3\xA0 N\xE1\xBA\xB5ng";
    m["hcm"] = "H\xE1\xBB\x93 Ch\xC3\xAD Minh";
    m["tphcm"] = "TP. H\xE1\xBB\x93 Ch\xC3\xAD Minh";
    m["dc"] = "\xC4\x91\xC6\xB0\xE1\xBB\xA3" "c";
    m["ko"] = "kh\xC3\xB4ng";
    m["vs"] = "v\xE1\xBB\x9Bi";
}

// Parses either flat `{ "k": "v" }` or `.senviet.json` v1/v2 (`macros.vi` + `preferences.smartBilingual`) into `outMap`.
static bool ExtractMacroMapFromJson(
    const std::string &json,
    std::map<std::string, std::string> &outMap,
    bool &outIsSyncPackage,
    std::string &outSourcePlatform,
    bool *outHasSmartBilingual = nullptr,
    bool *outSmartBilingual = nullptr,
    bool *outHasExtendedTelexW = nullptr,
    bool *outExtendedTelexW = nullptr,
    bool *outHasModernOrthography = nullptr,
    bool *outModernOrthography = nullptr
) {
    outMap.clear();
    outIsSyncPackage = false;
    outSourcePlatform = "unknown";
    if (outHasSmartBilingual) *outHasSmartBilingual = false;
    if (outHasExtendedTelexW) *outHasExtendedTelexW = false;
    if (outHasModernOrthography) *outHasModernOrthography = false;
    size_t pos = 0;
    const size_t len = json.size();
    auto skipWs = [&]() {
        while (pos < len && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
    };
    auto appendCp = [&](std::string &out, uint32_t cp) {
        if (cp < 0x80) out.push_back(static_cast<char>(cp));
        else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    };
    auto parseHex4 = [&](uint32_t &v) -> bool {
        if (pos + 4 > len) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            char h = json[pos++];
            v <<= 4;
            if (h >= '0' && h <= '9') v |= static_cast<uint32_t>(h - '0');
            else if (h >= 'a' && h <= 'f') v |= static_cast<uint32_t>(10 + h - 'a');
            else if (h >= 'A' && h <= 'F') v |= static_cast<uint32_t>(10 + h - 'A');
            else return false;
        }
        return true;
    };
    auto parseStr = [&](std::string &out) -> bool {
        out.clear();
        skipWs();
        if (pos >= len || json[pos] != '"') return false;
        ++pos;
        while (pos < len) {
            unsigned char c = static_cast<unsigned char>(json[pos++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c == '\\') {
                if (pos >= len) return false;
                char esc = json[pos++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t u1 = 0;
                    if (!parseHex4(u1)) return false;
                    if (u1 >= 0xD800 && u1 <= 0xDBFF) {
                        if (pos + 2 > len || json[pos] != '\\' || json[pos + 1] != 'u') return false;
                        pos += 2;
                        uint32_t u2 = 0;
                        if (!parseHex4(u2) || u2 < 0xDC00 || u2 > 0xDFFF) return false;
                        appendCp(out, 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00)));
                    } else {
                        appendCp(out, u1);
                    }
                    break;
                }
                default: return false;
                }
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        return false;
    };
    auto skipVal = [&](auto &self, int depth) -> bool {
        if (depth > 16) return false;
        skipWs();
        if (pos >= len) return false;
        char c = json[pos];
        if (c == '"') { std::string s; return parseStr(s); }
        if (c == '{' || c == '[') {
            char closeCh = (c == '{') ? '}' : ']';
            ++pos;
            skipWs();
            if (pos < len && json[pos] == closeCh) { ++pos; return true; }
            while (pos < len) {
                if (c == '{') {
                    std::string k;
                    if (!parseStr(k)) return false;
                    skipWs();
                    if (pos >= len || json[pos] != ':') return false;
                    ++pos;
                }
                if (!self(self, depth + 1)) return false;
                skipWs();
                if (pos >= len) return false;
                if (json[pos] == ',') { ++pos; continue; }
                if (json[pos] == closeCh) { ++pos; return true; }
                return false;
            }
            return false;
        }
        if (pos + 4 <= len && std::strncmp(&json[pos], "true", 4) == 0) { pos += 4; return true; }
        if (pos + 5 <= len && std::strncmp(&json[pos], "false", 5) == 0) { pos += 5; return true; }
        if (pos + 4 <= len && std::strncmp(&json[pos], "null", 4) == 0) { pos += 4; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            if (json[pos] == '-') ++pos;
            while (pos < len && ((json[pos] >= '0' && json[pos] <= '9') || json[pos] == '.' || json[pos] == 'e' || json[pos] == 'E' || json[pos] == '+' || json[pos] == '-')) ++pos;
            return true;
        }
        return false;
    };
    auto parseStrMap = [&](std::map<std::string, std::string> &dest) -> bool {
        skipWs();
        if (pos >= len || json[pos] != '{') return false;
        ++pos;
        skipWs();
        if (pos < len && json[pos] == '}') { ++pos; return true; }
        while (pos < len) {
            std::string k, v;
            if (!parseStr(k)) return false;
            skipWs();
            if (pos >= len || json[pos] != ':') return false;
            ++pos;
            if (!parseStr(v)) return false;
            std::string ck = TrimAsciiCopy(k);
            std::string cv = TrimAsciiCopy(v);
            if (!ck.empty() && !cv.empty()) dest[ck] = cv;
            skipWs();
            if (pos >= len) return false;
            if (json[pos] == ',') { ++pos; continue; }
            if (json[pos] == '}') { ++pos; return true; }
            return false;
        }
        return false;
    };

    skipWs();
    if (pos >= len || json[pos] != '{') return false;
    ++pos;
    skipWs();
    if (pos < len && json[pos] == '}') return true;

    std::map<std::string, std::string> flatMap, viMap;
    bool sawMacros = false;
    bool sawSchema = false;
    long long schemaVer = 1;
    while (pos < len) {
        std::string k;
        if (!parseStr(k)) return false;
        skipWs();
        if (pos >= len || json[pos] != ':') return false;
        ++pos;
        skipWs();
        if (pos >= len) return false;
        if (k == "schemaVersion" && (json[pos] >= '0' && json[pos] <= '9')) {
            size_t st = pos;
            while (pos < len && json[pos] >= '0' && json[pos] <= '9') ++pos;
            schemaVer = std::strtoll(json.substr(st, pos - st).c_str(), nullptr, 10);
            sawSchema = true;
        } else if (k == "sourcePlatform" && json[pos] == '"') {
            if (!parseStr(outSourcePlatform)) return false;
        } else if (k == "macros" && json[pos] == '{') {
            sawMacros = true;
            outIsSyncPackage = true;
            ++pos;
            skipWs();
            if (pos < len && json[pos] == '}') { ++pos; }
            else {
                while (pos < len) {
                    std::string lk;
                    if (!parseStr(lk)) return false;
                    skipWs();
                    if (pos >= len || json[pos] != ':') return false;
                    ++pos;
                    if (lk == "vi") {
                        if (!parseStrMap(viMap)) return false;
                    } else {
                        if (!skipVal(skipVal, 2)) return false;
                    }
                    skipWs();
                    if (pos >= len) return false;
                    if (json[pos] == ',') { ++pos; continue; }
                    if (json[pos] == '}') { ++pos; break; }
                    return false;
                }
            }
        } else if (k == "preferences" && json[pos] == '{') {
            outIsSyncPackage = true;
            ++pos;
            skipWs();
            if (pos < len && json[pos] == '}') { ++pos; }
            else {
                while (pos < len) {
                    std::string pk;
                    if (!parseStr(pk)) return false;
                    skipWs();
                    if (pos >= len || json[pos] != ':') return false;
                    ++pos;
                    skipWs();
                    if (pk == "smartBilingual" && pos + 4 <= len && std::strncmp(&json[pos], "true", 4) == 0 &&
                        (pos + 4 == len || json[pos + 4] == ',' || json[pos + 4] == '}' || json[pos + 4] == ' ' || json[pos + 4] == '\t' || json[pos + 4] == '\r' || json[pos + 4] == '\n')) {
                        pos += 4;
                        if (outHasSmartBilingual) *outHasSmartBilingual = true;
                        if (outSmartBilingual) *outSmartBilingual = true;
                    } else if (pk == "smartBilingual" && pos + 5 <= len && std::strncmp(&json[pos], "false", 5) == 0 &&
                        (pos + 5 == len || json[pos + 5] == ',' || json[pos + 5] == '}' || json[pos + 5] == ' ' || json[pos + 5] == '\t' || json[pos + 5] == '\r' || json[pos + 5] == '\n')) {
                        pos += 5;
                        if (outHasSmartBilingual) *outHasSmartBilingual = true;
                        if (outSmartBilingual) *outSmartBilingual = false;
                    } else if (pk == "extendedTelexW" && pos + 4 <= len && std::strncmp(&json[pos], "true", 4) == 0 &&
                        (pos + 4 == len || json[pos + 4] == ',' || json[pos + 4] == '}' || json[pos + 4] == ' ' || json[pos + 4] == '\t' || json[pos + 4] == '\r' || json[pos + 4] == '\n')) {
                        pos += 4;
                        if (outHasExtendedTelexW) *outHasExtendedTelexW = true;
                        if (outExtendedTelexW) *outExtendedTelexW = true;
                    } else if (pk == "extendedTelexW" && pos + 5 <= len && std::strncmp(&json[pos], "false", 5) == 0 &&
                        (pos + 5 == len || json[pos + 5] == ',' || json[pos + 5] == '}' || json[pos + 5] == ' ' || json[pos + 5] == '\t' || json[pos + 5] == '\r' || json[pos + 5] == '\n')) {
                        pos += 5;
                        if (outHasExtendedTelexW) *outHasExtendedTelexW = true;
                        if (outExtendedTelexW) *outExtendedTelexW = false;
                    } else if (pk == "modernOrthography" && pos + 4 <= len && std::strncmp(&json[pos], "true", 4) == 0 &&
                        (pos + 4 == len || json[pos + 4] == ',' || json[pos + 4] == '}' || json[pos + 4] == ' ' || json[pos + 4] == '\t' || json[pos + 4] == '\r' || json[pos + 4] == '\n')) {
                        pos += 4;
                        if (outHasModernOrthography) *outHasModernOrthography = true;
                        if (outModernOrthography) *outModernOrthography = true;
                    } else if (pk == "modernOrthography" && pos + 5 <= len && std::strncmp(&json[pos], "false", 5) == 0 &&
                        (pos + 5 == len || json[pos + 5] == ',' || json[pos + 5] == '}' || json[pos + 5] == ' ' || json[pos + 5] == '\t' || json[pos + 5] == '\r' || json[pos + 5] == '\n')) {
                        pos += 5;
                        if (outHasModernOrthography) *outHasModernOrthography = true;
                        if (outModernOrthography) *outModernOrthography = false;
                    } else {
                        if (!skipVal(skipVal, 2)) return false;
                    }
                    skipWs();
                    if (pos >= len) return false;
                    if (json[pos] == ',') { ++pos; continue; }
                    if (json[pos] == '}') { ++pos; break; }
                    return false;
                }
            }
        } else if (json[pos] == '"') {
            std::string v;
            if (!parseStr(v)) return false;
            std::string ck = TrimAsciiCopy(k);
            std::string cv = TrimAsciiCopy(v);
            if (!ck.empty() && !cv.empty()) flatMap[ck] = cv;
        } else {
            if (!skipVal(skipVal, 1)) return false;
        }
        skipWs();
        if (pos >= len) return false;
        if (json[pos] == ',') { ++pos; continue; }
        if (json[pos] == '}') {
            if (sawSchema && schemaVer != 1 && schemaVer != 2) return false;
            outMap = sawMacros ? viMap : flatMap;
            return true;
        }
        return false;
    }
    return false;
}

static void OpenMacroJsonInNotepad(HWND hwnd) {
    WCHAR appData[MAX_PATH] = {};
    if (ExpandEnvironmentStringsW(L"%APPDATA%\\VieLotusIM", appData, MAX_PATH) > 0) {
        CreateDirectoryW(appData, nullptr);
        vielotus_win_installer::GrantAppContainerReadExecuteAcl(appData);
        std::wstring macroPath = std::wstring(appData) + L"\\macros.json";
        if (GetFileAttributesW(macroPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            HANDLE hFile = CreateFileW(macroPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hFile != INVALID_HANDLE_VALUE) {
                const char *defaultJson = "{\r\n  \"ks\": \"Kh\xC3\xA1" "ch s\xE1\xBA\xA1n\",\r\n  \"vn\": \"Vi\xE1\xBB\x87t Nam\",\r\n  \"tphcm\": \"TP. H\xE1\xBB\x93 Ch\xC3\xAD Minh\",\r\n  \"ko\": \"kh\xC3\xB4ng\",\r\n  \"dc\": \"\xC4\x91\xC6\xB0\xE1\xBB\xA3" "c\"\r\n}\r\n";
                DWORD written = 0;
                WriteFile(hFile, defaultJson, static_cast<DWORD>(strlen(defaultJson)), &written, nullptr);
                CloseHandle(hFile);
            }
        }
        vielotus_win_installer::GrantAppContainerReadExecuteAcl(macroPath);
        ShellExecuteW(hwnd, L"open", L"notepad.exe", macroPath.c_str(), nullptr, SW_SHOWNORMAL);
    }
}

static UINT MsgBoxRtlFlags(win_l10n::UiLang uiLang) {
    return win_l10n::IsRtlUiLanguage(uiLang) ? (MB_RTLREADING | MB_RIGHT) : 0u;
}

static void ImportSenVietSyncJson(HWND hwnd, VieLotusWindowsPrefs &prefs) {
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
    const UINT rtlFlags = MsgBoxRtlFlags(uiLang);
    WCHAR fileBuf[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"SenBoard / UniKey / EVKey (*.json;*.senviet.json;*.txt)\0*.json;*.senviet.json;*.txt\0UniKey / EVKey (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return;

    std::string rawJson;
    if (!ReadUtf8FileLimited(fileBuf, 2 * 1024 * 1024, rawJson)) {
        MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"Kh\u00F4ng th\u1EC3 \u0111\u1ECDc t\u1EC7p \u0111\u00E3 ch\u1ECDn.", L"Could not read selected file."), L"SenBoard", MB_OK | MB_ICONERROR | rtlFlags);
        return;
    }

    std::map<std::string, std::string> incoming;
    bool isSyncPkg = false;
    std::string srcPlatform;
    bool hasSmartBilingual = false;
    bool importedSmartBilingual = true;
    bool hasExtendedTelexW = false;
    bool importedExtendedTelexW = false;
    bool hasModernOrthography = false;
    bool importedModernOrthography = true;
    const std::wstring chosenPath(fileBuf);
    const bool isTxtFile = (chosenPath.size() >= 4 &&
        _wcsicmp(chosenPath.c_str() + chosenPath.size() - 4, L".txt") == 0);
    bool parsedOk = false;
    if (isTxtFile) {
        parsedOk = (vielotus_tsf_guard::ParseUniKeyMacroText(rawJson, incoming) > 0);
        srcPlatform = "unikey/evkey txt";
    } else {
        parsedOk = ExtractMacroMapFromJson(rawJson, incoming, isSyncPkg, srcPlatform, &hasSmartBilingual, &importedSmartBilingual, &hasExtendedTelexW, &importedExtendedTelexW, &hasModernOrthography, &importedModernOrthography);
    }
    if (!parsedOk) {
        MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"T\u1EC7p sao l\u01B0u SenBoard ho\u1EB7c b\u1EA3ng g\u00F5 t\u1EAFt UniKey/EVKey kh\u00F4ng h\u1EE3p l\u1EC7.", L"Invalid SenBoard backup or UniKey/EVKey shortcut file."), L"SenBoard", MB_OK | MB_ICONWARNING | rtlFlags);
        return;
    }

    std::wstring macroPath = GetAppDataMacrosPath();
    std::map<std::string, std::string> merged;
    std::string existingRaw;
    if (!macroPath.empty() && ReadUtf8FileLimited(macroPath, 256 * 1024, existingRaw)) {
        bool dummyPkg = false;
        std::string dummySrc;
        ExtractMacroMapFromJson(existingRaw, merged, dummyPkg, dummySrc);
    } else {
        PopulateWindowsDefaultMacros(merged);
    }
    for (const auto &kv : incoming) {
        merged[kv.first] = kv.second;
    }

    std::string outJson = "{\r\n";
    size_t idx = 0;
    for (const auto &kv : merged) {
        outJson += "  ";
        AppendJsonEscaped(outJson, kv.first);
        outJson += ": ";
        AppendJsonEscaped(outJson, kv.second);
        outJson += (++idx < merged.size()) ? ",\r\n" : "\r\n";
    }
    outJson += "}\r\n";

    if (macroPath.empty() || !WriteUtf8FileAtomicWithAcl(macroPath, outJson)) {
        MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"Kh\u00F4ng th\u1EC3 l\u01B0u macros.json.", L"Failed to write macros.json."), L"SenBoard", MB_OK | MB_ICONERROR | rtlFlags);
        return;
    }
    if (isSyncPkg && hasSmartBilingual) {
        prefs.smartBilingual = importedSmartBilingual;
    }
    if (isSyncPkg && hasExtendedTelexW) {
        prefs.extendedTelexW = importedExtendedTelexW;
    }
    if (isSyncPkg && hasModernOrthography) {
        prefs.modernOrthography = importedModernOrthography;
    }
    SaveVieLotusPrefs(prefs, true);
    InvalidateRect(hwnd, nullptr, FALSE);

    WCHAR msg[256] = {};
    StringCchPrintfW(
        msg, ARRAYSIZE(msg),
        win_l10n::TrKey(
            uiLang,
            L"\u0110\u00E3 g\u1ED9p %u m\u1EE5c g\u00F5 t\u1EAFt (t\u1ED5ng %u m\u1EE5c).",
            L"Merged %u shortcuts (%u total entries)."
        ),
        static_cast<unsigned>(incoming.size()),
        static_cast<unsigned>(merged.size())
    );
    MessageBoxW(hwnd, msg, L"SenBoard", MB_OK | MB_ICONINFORMATION | rtlFlags);
}

static void ExportSenVietSyncJson(HWND hwnd, const VieLotusWindowsPrefs &prefs) {
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
    const UINT rtlFlags = MsgBoxRtlFlags(uiLang);
    WCHAR fileBuf[MAX_PATH] = L"SenBoard-Sync.json";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"SenBoard Backup (*.json)\0*.json\0UniKey / EVKey (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return;

    std::wstring macroPath = GetAppDataMacrosPath();
    std::map<std::string, std::string> viMap;
    std::string existingRaw;
    if (!macroPath.empty() && ReadUtf8FileLimited(macroPath, 256 * 1024, existingRaw)) {
        bool dummyPkg = false;
        std::string dummySrc;
        if (!ExtractMacroMapFromJson(existingRaw, viMap, dummyPkg, dummySrc)) {
            PopulateWindowsDefaultMacros(viMap);
        }
    } else {
        PopulateWindowsDefaultMacros(viMap);
    }

    const std::wstring outPathStr(fileBuf);
    const bool exportAsTxt = (ofn.nFilterIndex == 2) ||
        (outPathStr.size() >= 4 && _wcsicmp(outPathStr.c_str() + outPathStr.size() - 4, L".txt") == 0);
    if (exportAsTxt) {
        const std::string txtOut = vielotus_tsf_guard::FormatUniKeyMacroText(viMap);
        HANDLE hTxt = CreateFileW(fileBuf, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hTxt == INVALID_HANDLE_VALUE) {
            MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"Kh\u00F4ng th\u1EC3 ghi t\u1EC7p g\u00F5 t\u1EAFt .txt.", L"Failed to save .txt macro file."), L"SenBoard", MB_OK | MB_ICONERROR | rtlFlags);
            return;
        }
        DWORD writtenTxt = 0;
        BOOL okTxt = WriteFile(hTxt, txtOut.data(), static_cast<DWORD>(txtOut.size()), &writtenTxt, nullptr);
        CloseHandle(hTxt);
        if (!okTxt || writtenTxt != txtOut.size()) {
            MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"L\u1ED7i khi ghi t\u1EC7p g\u00F5 t\u1EAFt .txt.", L"Error writing .txt macro file."), L"SenBoard", MB_OK | MB_ICONERROR | rtlFlags);
            return;
        }
        MessageBoxW(
            hwnd,
            win_l10n::TrKey(uiLang, L"\u0110\u00E3 xu\u1EA5t b\u1EA3ng g\u00F5 t\u1EAFt UniKey/EVKey (.txt).", L"Exported UniKey/EVKey shortcut table (.txt)."),
            L"SenBoard",
            MB_OK | MB_ICONINFORMATION | rtlFlags
        );
        return;
    }

    long long epoch = static_cast<long long>(std::time(nullptr));
    std::string pkg;
    pkg.reserve(4096);
    pkg += "{\n";
    pkg += "  \"exportedAtEpochSeconds\": " + std::to_string(epoch) + ",\n";
    pkg += "  \"macros\": {\n";
    pkg += "    \"de\": {},\n    \"en\": {},\n    \"es\": {},\n    \"fr\": {},\n    \"id\": {},\n    \"it\": {},\n    \"pt\": {},\n";
    pkg += "    \"vi\": {";
    if (!viMap.empty()) {
        pkg += "\n";
        size_t i = 0;
        for (const auto &kv : viMap) {
            pkg += "      ";
            AppendJsonEscaped(pkg, kv.first);
            pkg += ": ";
            AppendJsonEscaped(pkg, kv.second);
            pkg += (++i < viMap.size()) ? ",\n" : "\n";
        }
        pkg += "    }\n";
    } else {
        pkg += "}\n";
    }
    pkg += "  },\n";
    pkg += "  \"memoryReminder\": {\n";
    pkg += "    \"anchorEpochSeconds\": 0,\n    \"companionStyle\": \"photo_avatar\",\n    \"counterMode\": \"none\",\n";
    pkg += "    \"enabled\": false,\n    \"icon\": \"\xF0\x9F\x93\x8C\",\n    \"idleDelaySeconds\": 5,\n    \"motionMode\": \"static_bar\",\n    \"showPhotoAvatar\": true,\n    \"text\": \"\"\n  },\n";
    static const char *const kLangCodes[8] = { "vi", "en", "es", "pt", "fr", "de", "id", "it" };
    static const char *const kUiCodes[16] = {
        "auto", "vi", "en", "es", "pt", "fr", "de", "id",
        "it", "zh-hans", "zh-hant", "ja", "ko", "th", "ar", "ru"
    };
    const char *activeTypingCode = kLangCodes[NormalizeTypingLanguage(prefs.typingLanguage)];
    const char *activeUiCode = kUiCodes[win_l10n::NormalizeUiLanguagePref(prefs.uiLanguage)];
    pkg += "  \"preferences\": {\n";
    pkg += "    \"autoCap\": true,\n";
    pkg += std::string("    \"autoCorrect\": ") + (prefs.latinAutoAccent ? "true" : "false") + ",\n";
    pkg += "    \"autoDarkTheme\": true,\n";
    pkg += std::string("    \"defaultTypingLanguage\": \"") + activeTypingCode + "\",\n";
    pkg += "    \"genZMode\": false,\n    \"glideTyping\": false,\n    \"hapticEnabled\": false,\n";
    pkg += std::string("    \"inputMethod\": \"") + (prefs.isVni ? "vni" : "telex") + "\",\n";
    pkg += std::string("    \"macroEnabled\": ") + (prefs.macroEnabled ? "true" : "false") + ",\n";
    pkg += "    \"periodShortcut\": true,\n    \"showCommaKey\": false,\n    \"showNumberRow\": false,\n";
    pkg += std::string("    \"extendedTelexW\": ") + (prefs.extendedTelexW ? "true" : "false") + ",\n";
    pkg += std::string("    \"modernOrthography\": ") + (prefs.modernOrthography ? "true" : "false") + ",\n";
    pkg += std::string("    \"smartBilingual\": ") + (prefs.smartBilingual ? "true" : "false") + ",\n";
    pkg += "    \"themeKey\": \"system_auto\",\n";
    pkg += std::string("    \"uiLanguage\": \"") + activeUiCode + "\",\n";
    pkg += "    \"wordSuggestions\": true\n  },\n";
    pkg += "  \"quickPhrases\": {\n    \"de\": [],\n    \"en\": [],\n    \"es\": [],\n    \"fr\": [],\n    \"id\": [],\n    \"it\": [],\n    \"pt\": [],\n    \"vi\": []\n  },\n";
    pkg += "  \"schemaVersion\": 2,\n";
    pkg += "  \"sourcePlatform\": \"windows\"\n";
    pkg += "}\n";

    HANDLE hOut = CreateFileW(fileBuf, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hOut == INVALID_HANDLE_VALUE) {
        MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"Kh\u00F4ng th\u1EC3 ghi t\u1EC7p sao l\u01B0u SenBoard.", L"Failed to save SenBoard backup file."), L"SenBoard", MB_OK | MB_ICONERROR | rtlFlags);
        return;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(hOut, pkg.data(), static_cast<DWORD>(pkg.size()), &written, nullptr);
    CloseHandle(hOut);
    if (!ok || written != pkg.size()) {
        MessageBoxW(hwnd, win_l10n::TrKey(uiLang, L"L\u1ED7i khi ghi t\u1EC7p \u0111\u1ED3ng b\u1ED9.", L"Error writing sync file."), L"SenBoard", MB_OK | MB_ICONERROR | rtlFlags);
        return;
    }
    MessageBoxW(
        hwnd,
        win_l10n::TrKey(uiLang, L"\u0110\u00E3 xu\u1EA5t t\u1EC7p \u0111\u1ED3ng b\u1ED9 SenBoard cho Mobile / Desktop.", L"Exported SenBoard sync file for Mobile / Desktop."),
        L"SenBoard",
        MB_OK | MB_ICONINFORMATION | rtlFlags
    );
}

static void ShowMacroManageMenu(HWND hwnd, VieLotusWindowsPrefs &prefs) {
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
    const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(uiLang) ? TPM_LAYOUTRTL : 0u;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) {
        OpenMacroJsonInNotepad(hwnd);
        return;
    }
    AppendMenuW(hMenu, MF_STRING, 1, win_l10n::TrKey(uiLang, L"M\u1EDF macros.json (Notepad)", L"Open macros.json (Notepad)"));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 2, win_l10n::TrKey(uiLang, L"Nh\u1EADp t\u1EEB Mobile...", L"Import from Mobile..."));
    AppendMenuW(hMenu, MF_STRING, 3, win_l10n::TrKey(uiLang, L"Xu\u1EA5t sang Mobile...", L"Export for Mobile..."));

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | rtlMenuFlag, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd == 1) {
        OpenMacroJsonInNotepad(hwnd);
    } else if (cmd == 2) {
        ImportSenVietSyncJson(hwnd, prefs);
    } else if (cmd == 3) {
        ExportSenVietSyncJson(hwnd, prefs);
    }
}

static void ShowTypingAdvancedMenu(HWND hwnd, VieLotusWindowsPrefs &prefs) {
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
    const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(uiLang) ? TPM_LAYOUTRTL : 0u;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(
        hMenu,
        MF_STRING | MF_DISABLED | MF_GRAYED,
        0,
        win_l10n::TrKey(
            uiLang,
            L"V\u1ECB tr\u00ED d\u1EA5u thanh (Telex & VNI)",
            L"Tone placement (Telex & VNI)"
        )
    );
    AppendMenuW(
        hMenu,
        MF_STRING,
        1,
        win_l10n::TrKey(
            uiLang,
            L"ho\u00E0, kho\u1EBB, tu\u00FD (m\u1EB7c \u0111\u1ECBnh)",
            L"ho\u00E0, kho\u1EBB, tu\u00FD (default)"
        )
    );
    AppendMenuW(
        hMenu,
        MF_STRING,
        2,
        L"h\u00F2a, kh\u1ECFe, t\u00FAy"
    );
    CheckMenuRadioItem(hMenu, 1, 2, prefs.modernOrthography ? 1 : 2, MF_BYCOMMAND);

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(
        hMenu,
        MF_STRING | (prefs.extendedTelexW ? MF_CHECKED : MF_UNCHECKED),
        3,
        win_l10n::TrKey(
            uiLang,
            L"Telex m\u1EDF r\u1ED9ng (w \u2192 \u01B0 sau ph\u1EE5 \u00E2m)",
            L"Extended Telex (w \u2192 \u01B0 after consonant)"
        )
    );
    AppendMenuW(
        hMenu,
        MF_STRING | MF_DISABLED | MF_GRAYED,
        0,
        win_l10n::TrKey(
            uiLang,
            L"Ch\u1EC9 Telex \u2022 tw \u2192 t\u01B0 \u2022 trwongf \u2192 tr\u01B0\u1EDDng \u2022 ddwocj/ddwjoc \u2192 \u0111\u01B0\u1EE3c (ww hu\u1EF7)",
            L"Telex only \u2022 tw \u2192 t\u01B0 \u2022 trwongf \u2192 tr\u01B0\u1EDDng \u2022 ddwocj/ddwjoc \u2192 \u0111\u01B0\u1EE3c (ww cancels)"
        )
    );

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(
        hMenu,
        MF_STRING | MF_DISABLED | MF_GRAYED,
        0,
        win_l10n::TrKey(
            uiLang,
            L"Khi ph\u00E1t hi\u1EC7n b\u1ED9 g\u00F5 kh\u00E1c (UniKey, EVKey...)",
            L"When another IME is running (UniKey, EVKey...)"
        )
    );
    AppendMenuW(
        hMenu,
        MF_STRING,
        10,
        win_l10n::TrKey(
            uiLang,
            L"C\u1EA3nh b\u00E1o & n\u00FAt t\u1EAFt nhanh (m\u1EB7c \u0111\u1ECBnh)",
            L"Warn with quick-close action (default)"
        )
    );
    AppendMenuW(
        hMenu,
        MF_STRING,
        11,
        win_l10n::TrKey(
            uiLang,
            L"T\u1EF1 t\u1EA1m nh\u01B0\u1EDDng SenBoard",
            L"Auto-yield (pause SenBoard automatically)"
        )
    );
    AppendMenuW(
        hMenu,
        MF_STRING,
        12,
        win_l10n::TrKey(
            uiLang,
            L"T\u1EAFt c\u1EA3nh b\u00E1o xung \u0111\u1ED9t",
            L"Ignore competing IMEs"
        )
    );
    const UINT curPolicyCmd = 10u + vielotus_tsf_guard::NormalizeConflictPolicy(prefs.conflictPolicy);
    CheckMenuRadioItem(hMenu, 10, 12, curPolicyCmd, MF_BYCOMMAND);

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | rtlMenuFlag, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd == 1 && !prefs.modernOrthography) {
        prefs.modernOrthography = true;
        SaveVieLotusPrefs(prefs, true);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd == 2 && prefs.modernOrthography) {
        prefs.modernOrthography = false;
        SaveVieLotusPrefs(prefs, true);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd == 3) {
        prefs.extendedTelexW = !prefs.extendedTelexW;
        SaveVieLotusPrefs(prefs, true);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (cmd >= 10 && cmd <= 12) {
        const uint32_t newPolicy = static_cast<uint32_t>(cmd - 10);
        if (prefs.conflictPolicy != newPolicy) {
            prefs.conflictPolicy = newPolicy;
            SaveVieLotusPrefs(prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
}

// ============================================================================
// Native Win32/GDI+ Feedback & Bug Report Dialog (Out-of-process safe)
// ============================================================================

enum class FeedbackHit {
    None = 0,
    BtnClose,
    CatWordBug,
    CatAppCompat,
    CatFeatureReq,
    CatGeneral,
    BarDiagToggle,
    BtnCopyReport,
    BtnSendEmail,
    BtnCreateIssue
};

struct FeedbackDialogState {
    VieLotusWindowsPrefs prefs{};
    std::wstring cachedDiagnostics{};
    bool isDark{false};
    float dpiScale{1.0f};
    int category{0}; // 0=WordBug, 1=AppCompat, 2=FeatureReq, 3=General
    bool includeDiagnostics{true};
    bool copiedBanner{false};
    FeedbackHit hovered{FeedbackHit::None};
    Image *pAppIcon{nullptr};
    HFONT hEditFont{nullptr};
    HBRUSH hEditBgBrush{nullptr};
    HWND hEditRaw{nullptr};
    HWND hEditActual{nullptr};
    HWND hEditExpected{nullptr};
    HWND hEditApp{nullptr};
    HWND hEditContact{nullptr};
    HWND hEditNotes{nullptr};
};

static std::wstring GetEditControlText(HWND hEdit) {
    if (!hEdit) return L"";
    int len = GetWindowTextLengthW(hEdit);
    if (len <= 0) return L"";
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hEdit, &buf[0], len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

static std::wstring GetWindowsDiagnosticsSummary(const VieLotusWindowsPrefs &prefs) {
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    const wchar_t *arch = L"x64";
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
        arch = L"ARM64";
    } else if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL) {
        arch = L"x86";
    }

    DWORD buildNum = 0;
    HKEY hVer = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ | KEY_WOW64_64KEY, &hVer) == ERROR_SUCCESS && hVer) {
        WCHAR buildStr[32] = {};
        DWORD cb = sizeof(buildStr);
        if (RegQueryValueExW(hVer, L"CurrentBuildNumber", nullptr, nullptr, reinterpret_cast<LPBYTE>(buildStr), &cb) == ERROR_SUCCESS) {
            buildNum = static_cast<DWORD>(_wtoi(buildStr));
        }
        RegCloseKey(hVer);
    }

    const uint32_t diagLang = NormalizeTypingLanguage(prefs.typingLanguage);
    const wchar_t *diagModeLabel = (diagLang == 0u)
        ? (prefs.isVni
            ? win_l10n::TrKey(uiLang, L"Chu\u1EA9n VNI", L"VNI")
            : win_l10n::TrKey(uiLang, L"Chu\u1EA9n Telex", L"Telex"))
        : win_l10n::TypingLanguageCode(diagLang);

    WCHAR summary[256] = {};
    StringCchPrintfW(
        summary,
        ARRAYSIZE(summary),
        win_l10n::TrKey(
            uiLang,
            L"SenBoard v2.1.7 \u2022 Windows %s (Build %lu, %s) \u2022 %s \u2022 D\u1EA5u tr\u01B0\u1EDBc \u00E2m: %s \u2022 G\u00F5 t\u1EAFt: %s",
            L"SenBoard v2.1.7 \u2022 Windows %s (Build %lu, %s) \u2022 %s \u2022 Tone-First: %s \u2022 Macros: %s"
        ),
        (buildNum >= 22000) ? L"11" : L"10",
        static_cast<unsigned long>(buildNum),
        arch,
        diagModeLabel,
        prefs.senFlex
            ? win_l10n::TrKey(uiLang, L"B\u1EACT", L"ON")
            : win_l10n::TrKey(uiLang, L"T\u1EAET", L"OFF"),
        prefs.macroEnabled
            ? win_l10n::TrKey(uiLang, L"B\u1EACT", L"ON")
            : win_l10n::TrKey(uiLang, L"T\u1EAET", L"OFF")
    );
    std::wstring out(summary);
    auto conflicts = vielotus_win_installer::DetectConflictingHookImes();
    if (!conflicts.empty()) {
        out += win_l10n::TrKey(uiLang, L" \u2022 C\u1EA3nh b\u00E1o xung \u0111\u1ED9t: ", L" \u2022 Conflict: ");
        out += vielotus_win_installer::FormatConflictingImeNames(conflicts);
    }
    return out;
}

static std::wstring BuildFeedbackReportMarkdown(FeedbackDialogState *st, bool includeContact) {
    if (!st) return L"";
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
    const wchar_t *catNames[4] = {
        win_l10n::TrKey(uiLang, L"L\u1ED7i g\u00F5 t\u1EEB / Song ng\u1EEF", L"Word / Bilingual Bug"),
        win_l10n::TrKey(uiLang, L"T\u01B0\u01A1ng th\u00EDch App / Web", L"App / Web Compat"),
        win_l10n::TrKey(uiLang, L"\u0110\u1EC1 xu\u1EA5t t\u00EDnh n\u0103ng", L"Feature Request"),
        win_l10n::TrKey(uiLang, L"G\u00F3p \u00FD chung", L"General Feedback")
    };
    int catIdx = (st->category >= 0 && st->category < 4) ? st->category : 0;

    std::wstring raw = GetEditControlText(st->hEditRaw);
    std::wstring actual = GetEditControlText(st->hEditActual);
    std::wstring expected = GetEditControlText(st->hEditExpected);
    std::wstring app = GetEditControlText(st->hEditApp);
    std::wstring contact = includeContact ? GetEditControlText(st->hEditContact) : L"";
    std::wstring notes = GetEditControlText(st->hEditNotes);

    std::wstring md = L"### [SenBoard Windows] ";
    md += catNames[catIdx];
    md += L"\r\n\r\n";

    if (!raw.empty() || !actual.empty() || !expected.empty()) {
        const wchar_t *emptyVal = win_l10n::TrKey(uiLang, L"(tr\u1ED1ng)", L"(empty)");
        md += win_l10n::TrKey(uiLang, L"- **Ph\u00EDm \u0111\u00E3 g\u00F5 (Raw):** `", L"- **Typed Keys (Raw):** `") + (raw.empty() ? emptyVal : raw) + L"`\r\n";
        md += win_l10n::TrKey(uiLang, L"- **SenBoard hi\u1EC7n ra:** `", L"- **Actual Output:** `") + (actual.empty() ? emptyVal : actual) + L"`\r\n";
        md += win_l10n::TrKey(uiLang, L"- **Mong mu\u1ED1n \u0111\u00FAng:** `", L"- **Expected Output:** `") + (expected.empty() ? emptyVal : expected) + L"`\r\n";
    }
    if (!app.empty()) {
        md += win_l10n::TrKey(uiLang, L"- **\u1EE8ng d\u1EE5ng / Ch\u1EE7 \u0111\u1EC1:** ", L"- **App / Topic:** ") + app + L"\r\n";
    }
    if (includeContact && !contact.empty()) {
        md += win_l10n::TrKey(uiLang, L"- **Li\u00EAn h\u1EC7 ph\u1EA3n h\u1ED3i:** ", L"- **Contact:** ") + contact + L"\r\n";
    }
    if (!notes.empty()) {
        md += win_l10n::TrKey(uiLang, L"\r\n**M\u00F4 t\u1EA3 chi ti\u1EBFt:**\r\n", L"\r\n**Details:**\r\n") + notes + L"\r\n";
    }
    if (st->includeDiagnostics) {
        const std::wstring &diag = st->cachedDiagnostics.empty()
            ? GetWindowsDiagnosticsSummary(st->prefs)
            : st->cachedDiagnostics;
        md += win_l10n::TrKey(uiLang, L"\r\n---\r\n**C\u1EA5u h\u00ECnh k\u1EF9 thu\u1EADt:** `", L"\r\n---\r\n**Diagnostics:** `") + diag + L"`\r\n";
    }
    return md;
}

static std::wstring BuildFeedbackIssueTitle(FeedbackDialogState *st) {
    if (!st) return L"[Windows] SenBoard Feedback";
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
    const wchar_t *catShort[4] = {
        win_l10n::TrKey(uiLang, L"[Windows][L\u1ED7i g\u00F5 t\u1EEB] ", L"[Windows][Word Bug] "),
        win_l10n::TrKey(uiLang, L"[Windows][T\u01B0\u01A1ng th\u00EDch App] ", L"[Windows][App Compat] "),
        win_l10n::TrKey(uiLang, L"[Windows][\u0110\u1EC1 xu\u1EA5t] ", L"[Windows][Feature Request] "),
        win_l10n::TrKey(uiLang, L"[Windows][G\u00F3p \u00FD] ", L"[Windows][Feedback] ")
    };
    int catIdx = (st->category >= 0 && st->category < 4) ? st->category : 0;
    std::wstring raw = GetEditControlText(st->hEditRaw);
    std::wstring expected = GetEditControlText(st->hEditExpected);
    std::wstring app = GetEditControlText(st->hEditApp);

    std::wstring title = catShort[catIdx];
    if (!raw.empty() && !expected.empty()) {
        title += win_l10n::ReplacePlaceholders(
            win_l10n::TrKey(uiLang, L"G\u00F5 '{0}' mong mu\u1ED1n '{1}'", L"Typed '{0}' expected '{1}'"),
            raw,
            expected
        );
    } else if (!app.empty()) {
        title += app;
    } else {
        title += win_l10n::TrKey(
            uiLang,
            L"B\u00E1o c\u00E1o t\u1EEB ng\u01B0\u1EDDi d\u00F9ng SenBoard v2.1.7",
            L"User report from SenBoard v2.1.7"
        );
    }
    return title;
}

static bool CopyWideTextToClipboard(HWND hwnd, const std::wstring &text) {
    if (!OpenClipboard(hwnd)) return false;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(WCHAR);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void *ptr = GlobalLock(hMem);
    if (ptr) {
        memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(hMem);
    }
    SetClipboardData(CF_UNICODETEXT, hMem);
    CloseClipboard();
    return true;
}

static std::wstring UrlEncodeWideToUtf8W(const std::wstring &input) {
    if (input.empty()) return L"";
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, input.c_str(), static_cast<int>(input.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) return L"";
    std::string utf8(static_cast<size_t>(utf8Len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, input.c_str(), static_cast<int>(input.size()), &utf8[0], utf8Len, nullptr, nullptr);

    static const wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    out.reserve(utf8.size() * 3);
    for (unsigned char c : utf8) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<wchar_t>(c));
        } else {
            out.push_back(L'%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

static void LaunchBoundedReportUrl(
    HWND hwnd,
    win_l10n::UiLang uiLang,
    const std::wstring &urlPrefixWithTitle,
    const std::wstring &encodedTitle,
    const std::wstring &markdownBody
) {
    static constexpr size_t kMaxShellUrlChars = 1800u;
    std::wstring url = urlPrefixWithTitle + encodedTitle + L"&body=" + UrlEncodeWideToUtf8W(markdownBody);
    if (url.size() > kMaxShellUrlChars) {
        const wchar_t *kFallbackNote = win_l10n::TrKey(
            uiLang,
            L"N\u1ED9i dung b\u00E1o c\u00E1o \u0111\u1EA7y \u0111\u1EE7 \u0111\u00E3 \u0111\u01B0\u1EE3c sao ch\u00E9p v\u00E0o Clipboard. Vui l\u00F2ng d\u00E1n (Ctrl+V) v\u00E0o \u0111\u00E2y.",
            L"Full report copied to Clipboard. Please paste (Ctrl+V) here."
        );
        const std::wstring fallbackSuffix = L"&body=" + UrlEncodeWideToUtf8W(kFallbackNote);
        std::wstring boundedTitle = encodedTitle;
        const size_t overhead = urlPrefixWithTitle.size() + fallbackSuffix.size();
        if (overhead < kMaxShellUrlChars && boundedTitle.size() > (kMaxShellUrlChars - overhead)) {
            size_t cut = kMaxShellUrlChars - overhead;
            // Never split a percent-encoded triplet (%XX) at the truncation boundary.
            if (cut >= 1 && boundedTitle[cut - 1] == L'%') {
                cut -= 1;
            } else if (cut >= 2 && boundedTitle[cut - 2] == L'%') {
                cut -= 2;
            }
            boundedTitle.resize(cut);
        } else if (overhead >= kMaxShellUrlChars) {
            boundedTitle.clear();
        }
        url = urlPrefixWithTitle + boundedTitle + fallbackSuffix;
    }
    ShellExecuteW(hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static FeedbackHit HitTestFeedbackUI(const FeedbackDialogState *st, float x, float y) {
    (void)st;
    if (PtInDipRect(x, y, 560.0f, 16.0f, 60.0f, 28.0f)) return FeedbackHit::BtnClose;
    if (PtInDipRect(x, y, 20.0f, 60.0f, 144.0f, 46.0f)) return FeedbackHit::CatWordBug;
    if (PtInDipRect(x, y, 172.0f, 60.0f, 144.0f, 46.0f)) return FeedbackHit::CatAppCompat;
    if (PtInDipRect(x, y, 324.0f, 60.0f, 144.0f, 46.0f)) return FeedbackHit::CatFeatureReq;
    if (PtInDipRect(x, y, 476.0f, 60.0f, 144.0f, 46.0f)) return FeedbackHit::CatGeneral;
    if (PtInDipRect(x, y, 20.0f, 354.0f, 600.0f, 40.0f)) return FeedbackHit::BarDiagToggle;
    if (PtInDipRect(x, y, 20.0f, 422.0f, 186.0f, 34.0f)) return FeedbackHit::BtnCopyReport;
    if (PtInDipRect(x, y, 214.0f, 422.0f, 194.0f, 34.0f)) return FeedbackHit::BtnSendEmail;
    if (PtInDipRect(x, y, 416.0f, 422.0f, 204.0f, 34.0f)) return FeedbackHit::BtnCreateIssue;
    return FeedbackHit::None;
}

static void RenderFeedbackDialogUI(HWND hwnd, HDC hdc, FeedbackDialogState *st) {
    if (!st) return;
    RECT rcClient{};
    GetClientRect(hwnd, &rcClient);
    int width = rcClient.right - rcClient.left;
    int height = rcClient.bottom - rcClient.top;
    if (width <= 0 || height <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    if (!memDC) return;
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, width, height);
    if (!memBmp) {
        DeleteDC(memDC);
        return;
    }
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

        float s = st->dpiScale;
        float canvasW = static_cast<float>(width);
        bool isDark = st->isDark;
        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        const bool isRtl = win_l10n::IsRtlUiLanguage(uiLang);
        auto M = [&](float rx, float ry, float rw, float rh) -> RectF {
            const auto mr = win_rtl::MirrorRect(rx, ry, rw, rh, canvasW, isRtl);
            return RectF(mr.x, mr.y, mr.w, mr.h);
        };
        const INT rtlStrFlag = isRtl ? StringFormatFlagsDirectionRightToLeft : 0;

        Color bgColor       = isDark ? Color(255, 22, 22, 29)    : Color(255, 245, 246, 250);
        Color cardBg        = isDark ? Color(255, 34, 34, 44)    : Color(255, 255, 255, 255);
        Color cardHoverBg   = isDark ? Color(255, 42, 42, 54)    : Color(255, 249, 250, 253);
        Color cardBorder    = isDark ? Color(255, 58, 58, 74)    : Color(255, 224, 226, 234);
        Color primaryText   = isDark ? Color(255, 245, 245, 247) : Color(255, 26, 26, 30);
        Color secondaryText = isDark ? Color(255, 162, 162, 174) : Color(255, 108, 108, 118);
        Color blueCol       = isDark ? Color(255, 118, 223, 184) : Color(255, 11, 77, 67);
        Color greenCol      = Color(255, 48, 209, 88);

        SolidBrush bgBrush(bgColor);
        g.FillRectangle(&bgBrush, 0, 0, width, height);

        FontFamily fontFamily(L"Segoe UI");
        Font fTitle(&fontFamily, 14.0f * s, FontStyleBold, UnitPixel);
        Font fSub(&fontFamily, 11.0f * s, FontStyleRegular, UnitPixel);
        Font fCatTitle(&fontFamily, 11.5f * s, FontStyleBold, UnitPixel);
        Font fCatSub(&fontFamily, 10.0f * s, FontStyleRegular, UnitPixel);
        Font fLabel(&fontFamily, 11.0f * s, FontStyleBold, UnitPixel);
        Font fBtn(&fontFamily, 11.5f * s, FontStyleBold, UnitPixel);

        SolidBrush primaryBrush(primaryText);
        SolidBrush secondaryBrush(secondaryText);
        SolidBrush blueBrush(blueCol);
        SolidBrush greenBrush(greenCol);
        SolidBrush whiteBrush(Color(255, 255, 255, 255));

        StringFormat sfLeft;
        sfLeft.SetAlignment(StringAlignmentNear);
        sfLeft.SetLineAlignment(StringAlignmentCenter);
        sfLeft.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);

        StringFormat sfCenter;
        sfCenter.SetAlignment(StringAlignmentCenter);
        sfCenter.SetLineAlignment(StringAlignmentCenter);
        sfCenter.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);

        RectF iconRect = M(20.0f * s, 14.0f * s, 34.0f * s, 34.0f * s);
        if (st->pAppIcon && st->pAppIcon->GetLastStatus() == Ok) {
            g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.DrawImage(st->pAppIcon, iconRect);
        } else {
            FillRoundRect(g, iconRect, 8.0f * s, Color(255, 232, 93, 117));
            g.DrawString(L"SV", -1, &fCatTitle, iconRect, &sfCenter, &whiteBrush);
        }

        g.DrawString(win_l10n::TrKey(uiLang, L"G\u00F3p \u00FD & B\u00E1o l\u1ED7i nhanh", L"Quick Feedback & Bug Report"), -1, &fTitle, M(62.0f * s, 12.0f * s, 480.0f * s, 20.0f * s), &sfLeft, &primaryBrush);
        g.DrawString(
            win_l10n::TrKey(
                uiLang,
                L"\u00DD ki\u1EBFn c\u1EE7a b\u1EA1n gi\u00FAp SenBoard ho\u00E0n thi\u1EC7n m\u1ED7i ng\u00E0y \u2014 g\u1EEDi b\u00E1o c\u00E1o trong 10 gi\u00E2y.",
                L"Your feedback helps SenBoard improve every day \u2014 submit a report in seconds."
            ),
            -1, &fSub, M(62.0f * s, 32.0f * s, 490.0f * s, 18.0f * s), &sfLeft, &secondaryBrush
        );

        RectF closeRect = M(560.0f * s, 16.0f * s, 60.0f * s, 28.0f * s);
        FillRoundRect(g, closeRect, 8.0f * s, st->hovered == FeedbackHit::BtnClose ? cardHoverBg : cardBg);
        DrawRoundRect(g, closeRect, 8.0f * s, cardBorder, 1.0f * s);
        g.DrawString(win_l10n::TrKey(uiLang, L"\u0110\u00F3ng", L"Close"), -1, &fLabel, closeRect, &sfCenter, &primaryBrush);

        const wchar_t *catTitles[4] = {
            win_l10n::TrKey(uiLang, L"L\u1ED7i g\u00F5 t\u1EEB / Song ng\u1EEF", L"Word / Bilingual Bug"),
            win_l10n::TrKey(uiLang, L"T\u01B0\u01A1ng th\u00EDch App / Web", L"App / Web Compat"),
            win_l10n::TrKey(uiLang, L"\u0110\u1EC1 xu\u1EA5t t\u00EDnh n\u0103ng", L"Feature Request"),
            win_l10n::TrKey(uiLang, L"G\u00F3p \u00FD chung", L"General Feedback")
        };
        const wchar_t *catSubs[4] = {
            win_l10n::TrKey(uiLang, L"Sai d\u1EA5u, kh\u00F4i ph\u1EE5c t\u1EEB", L"Wrong tone, auto-restore"),
            win_l10n::TrKey(uiLang, L"Nh\u1EA3y con tr\u1ECF, l\u1EB7p ch\u1EEF", L"Cursor jump, doubled keys"),
            win_l10n::TrKey(uiLang, L"\u00DD t\u01B0\u1EDFng, ph\u00EDm t\u1EAFt, t\u1EEB \u0111i\u1EC3n", L"Ideas, shortcuts, dictionary"),
            win_l10n::TrKey(uiLang, L"C\u1EA3m nh\u1EADn & h\u1ED7 tr\u1EE3", L"Thoughts & support")
        };
        FeedbackHit catHits[4] = {
            FeedbackHit::CatWordBug,
            FeedbackHit::CatAppCompat,
            FeedbackHit::CatFeatureReq,
            FeedbackHit::CatGeneral
        };
        for (int i = 0; i < 4; ++i) {
            float cx = (20.0f + i * 152.0f) * s;
            RectF cRect = M(cx, 60.0f * s, 144.0f * s, 46.0f * s);
            bool sel = (st->category == i);
            bool hov = (st->hovered == catHits[i]);
            Color fill = sel ? (isDark ? Color(255, 22, 46, 82) : Color(255, 232, 244, 255))
                             : (hov ? cardHoverBg : cardBg);
            FillRoundRect(g, cRect, 9.0f * s, fill);
            DrawRoundRect(g, cRect, 9.0f * s, sel ? blueCol : cardBorder, (sel ? 1.8f : 1.0f) * s);
            g.DrawString(catTitles[i], -1, &fCatTitle, M(cx + 8.0f * s, 65.0f * s, 128.0f * s, 18.0f * s), &sfLeft, sel ? &blueBrush : &primaryBrush);
            g.DrawString(catSubs[i], -1, &fCatSub, M(cx + 8.0f * s, 84.0f * s, 128.0f * s, 16.0f * s), &sfLeft, &secondaryBrush);
        }

        g.DrawString(win_l10n::TrKey(uiLang, L"1. Ph\u00EDm \u0111\u00E3 g\u00F5 (Raw):", L"1. Typed Keys (Raw):"), -1, &fLabel, M(20.0f * s, 114.0f * s, 194.0f * s, 18.0f * s), &sfLeft, &primaryBrush);
        FillRoundRect(g, M(20.0f * s, 134.0f * s, 194.0f * s, 32.0f * s), 7.0f * s, cardBg);
        DrawRoundRect(g, M(20.0f * s, 134.0f * s, 194.0f * s, 32.0f * s), 7.0f * s, cardBorder, 1.0f * s);

        g.DrawString(win_l10n::TrKey(uiLang, L"2. SenBoard hi\u1EC7n ra:", L"2. Actual Output:"), -1, &fLabel, M(223.0f * s, 114.0f * s, 194.0f * s, 18.0f * s), &sfLeft, &primaryBrush);
        FillRoundRect(g, M(223.0f * s, 134.0f * s, 194.0f * s, 32.0f * s), 7.0f * s, cardBg);
        DrawRoundRect(g, M(223.0f * s, 134.0f * s, 194.0f * s, 32.0f * s), 7.0f * s, cardBorder, 1.0f * s);

        g.DrawString(win_l10n::TrKey(uiLang, L"3. Mong mu\u1ED1n \u0111\u00FAng:", L"3. Expected Output:"), -1, &fLabel, M(426.0f * s, 114.0f * s, 194.0f * s, 18.0f * s), &sfLeft, &primaryBrush);
        FillRoundRect(g, M(426.0f * s, 134.0f * s, 194.0f * s, 32.0f * s), 7.0f * s, cardBg);
        DrawRoundRect(g, M(426.0f * s, 134.0f * s, 194.0f * s, 32.0f * s), 7.0f * s, cardBorder, 1.0f * s);

        g.DrawString(win_l10n::TrKey(uiLang, L"\u1EE8ng d\u1EE5ng / Tr\u00ECnh duy\u1EC7t g\u1EB7p l\u1ED7i (ho\u1EB7c Ch\u1EE7 \u0111\u1EC1):", L"App / Browser or Topic (Optional):"), -1, &fLabel, M(20.0f * s, 174.0f * s, 295.0f * s, 18.0f * s), &sfLeft, &primaryBrush);
        FillRoundRect(g, M(20.0f * s, 194.0f * s, 295.0f * s, 32.0f * s), 7.0f * s, cardBg);
        DrawRoundRect(g, M(20.0f * s, 194.0f * s, 295.0f * s, 32.0f * s), 7.0f * s, cardBorder, 1.0f * s);

        g.DrawString(win_l10n::TrKey(uiLang, L"Email / Li\u00EAn h\u1EC7 (Tu\u1EF3 ch\u1ECDn):", L"Contact Email (Optional):"), -1, &fLabel, M(325.0f * s, 174.0f * s, 295.0f * s, 18.0f * s), &sfLeft, &primaryBrush);
        FillRoundRect(g, M(325.0f * s, 194.0f * s, 295.0f * s, 32.0f * s), 7.0f * s, cardBg);
        DrawRoundRect(g, M(325.0f * s, 194.0f * s, 295.0f * s, 32.0f * s), 7.0f * s, cardBorder, 1.0f * s);

        g.DrawString(win_l10n::TrKey(uiLang, L"M\u00F4 t\u1EA3 chi ti\u1EBFt / C\u00E1c b\u01B0\u1EDBc t\u00E1i hi\u1EC7n:", L"Details / Steps to Reproduce:"), -1, &fLabel, M(20.0f * s, 232.0f * s, 600.0f * s, 18.0f * s), &sfLeft, &primaryBrush);
        FillRoundRect(g, M(20.0f * s, 252.0f * s, 600.0f * s, 94.0f * s), 7.0f * s, cardBg);
        DrawRoundRect(g, M(20.0f * s, 252.0f * s, 600.0f * s, 94.0f * s), 7.0f * s, cardBorder, 1.0f * s);

        RectF diagRect = M(20.0f * s, 354.0f * s, 600.0f * s, 40.0f * s);
        FillRoundRect(g, diagRect, 8.0f * s, st->hovered == FeedbackHit::BarDiagToggle ? cardHoverBg : cardBg);
        DrawRoundRect(g, diagRect, 8.0f * s, cardBorder, 1.0f * s);
        g.DrawString(
            win_l10n::TrKey(
                uiLang,
                L"\u0110\u00EDnh k\u00E8m c\u1EA5u h\u00ECnh k\u1EF9 thu\u1EADt (phi\u00EAn b\u1EA3n Windows, CPU, ki\u1EC3u g\u00F5 \u2014 kh\u00F4ng ch\u1EE9a d\u1EEF li\u1EC7u c\u00E1 nh\u00E2n)",
                L"Attach anonymous diagnostics (Windows version, CPU, IME settings \u2014 no personal data)"
            ),
            -1, &fLabel, M(32.0f * s, 356.0f * s, 520.0f * s, 18.0f * s), &sfLeft, &primaryBrush
        );
        // Use cached summary computed once in WM_CREATE — never call process enumeration inside WM_PAINT.
        g.DrawString(st->cachedDiagnostics.c_str(), -1, &fCatSub, M(32.0f * s, 374.0f * s, 520.0f * s, 16.0f * s), &sfLeft, &secondaryBrush);
        {
            float swW = 36.0f, swH = 20.0f, swX = 568.0f, swY = 364.0f;
            RectF swTrack = M(swX * s, swY * s, swW * s, swH * s);
            Color trackCol = st->includeDiagnostics ? greenCol : (isDark ? Color(255, 68, 68, 84) : Color(255, 212, 212, 220));
            FillRoundRect(g, swTrack, 10.0f * s, trackCol);
            float knobD = 16.0f;
            float knobX = st->includeDiagnostics ? (swX + swW - knobD - 2.0f) : (swX + 2.0f);
            g.FillEllipse(&whiteBrush, M(knobX * s, (swY + 2.0f) * s, knobD * s, knobD * s));
        }

        if (st->copiedBanner) {
            g.DrawString(
                win_l10n::TrKey(
                    uiLang,
                    L"\u2713 \u0110\u00E3 sao ch\u00E9p b\u00E1o c\u00E1o v\u00E0o Clipboard! B\u1EA1n c\u00F3 th\u1EC3 d\u00E1n (Ctrl+V) ngay v\u00E0o Email / senboard.app.",
                    L"\u2713 Report copied to Clipboard! Paste (Ctrl+V) directly into Email / senboard.app."
                ),
                -1, &fLabel, M(20.0f * s, 398.0f * s, 600.0f * s, 20.0f * s), &sfLeft, &greenBrush
            );
        } else {
            g.DrawString(
                win_l10n::TrKey(
                    uiLang,
                    L"M\u1EB9o: Khi b\u1EA5m Email / senboard.app, n\u1ED9i dung b\u00E1o c\u00E1o c\u0169ng t\u1EF1 \u0111\u1ED9ng \u0111\u01B0\u1EE3c sao ch\u00E9p v\u00E0o Clipboard.",
                    L"Tip: Clicking Email / senboard.app also copies your formatted report to the Clipboard."
                ),
                -1, &fCatSub, M(20.0f * s, 398.0f * s, 600.0f * s, 20.0f * s), &sfLeft, &secondaryBrush
            );
        }

        SolidBrush fbCtaText(isDark ? Color(255, 11, 46, 39) : Color(255, 255, 255, 255));
        RectF bCopy = M(20.0f * s, 422.0f * s, 186.0f * s, 34.0f * s);
        FillRoundRect(g, bCopy, 8.0f * s, st->hovered == FeedbackHit::BtnCopyReport ? cardHoverBg : cardBg);
        DrawRoundRect(g, bCopy, 8.0f * s, cardBorder, 1.0f * s);
        g.DrawString(win_l10n::TrKey(uiLang, L"Sao ch\u00E9p B\u00E1o c\u00E1o", L"Copy Report"), -1, &fBtn, bCopy, &sfCenter, &primaryBrush);

        RectF bEmail = M(214.0f * s, 422.0f * s, 194.0f * s, 34.0f * s);
        FillRoundRect(g, bEmail, 8.0f * s, st->hovered == FeedbackHit::BtnSendEmail ? cardHoverBg : cardBg);
        DrawRoundRect(g, bEmail, 8.0f * s, cardBorder, 1.0f * s);
        g.DrawString(win_l10n::TrKey(uiLang, L"G\u1EEDi qua Email \u2197", L"Send Email \u2197"), -1, &fBtn, bEmail, &sfCenter, &primaryBrush);

        RectF bIssue = M(416.0f * s, 422.0f * s, 204.0f * s, 34.0f * s);
        FillRoundRect(
            g, bIssue, 8.0f * s,
            st->hovered == FeedbackHit::BtnCreateIssue ? (isDark ? Color(255, 92, 198, 160) : Color(255, 15, 104, 90)) : blueCol
        );
        g.DrawString(L"senboard.app \u2197", -1, &fBtn, bIssue, &sfCenter, &fbCtaText);
    }

    const DWORD prevLayout = SetLayout(hdc, 0);
    BitBlt(hdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
    if (prevLayout != GDI_ERROR) {
        SetLayout(hdc, prevLayout);
    }
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static LRESULT CALLBACK VieLotusFeedbackWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    try {
    auto *st = reinterpret_cast<FeedbackDialogState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = reinterpret_cast<FeedbackDialogState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        HDC hdc = GetDC(hwnd);
        int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
        if (hdc) ReleaseDC(hwnd, hdc);
        st->dpiScale = (dpiY > 0) ? (static_cast<float>(dpiY) / 96.0f) : 1.0f;
        st->isDark = IsWindowsDarkMode();
        st->pAppIcon = LoadEmbeddedPngImage(102);
        st->cachedDiagnostics = GetWindowsDiagnosticsSummary(st->prefs);

        DWORD cornerPref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        BOOL darkTitle = st->isDark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20, &darkTitle, sizeof(darkTitle));

        float s = st->dpiScale;
        HINSTANCE hAppInst = ResolveSettingsInstance(nullptr);
        st->hEditBgBrush = CreateSolidBrush(st->isDark ? RGB(34, 34, 44) : RGB(255, 255, 255));
        st->hEditFont = CreateFontW(
            -static_cast<int>(12.0f * s + 0.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
        );

        auto createField = [&](int xDip, int yDip, int wDip, int hDip, int id, const wchar_t *cue, DWORD extraStyle = ES_AUTOHSCROLL, DWORD exStyle = 0) -> HWND {
            HWND hEd = CreateWindowExW(
                exStyle, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | extraStyle,
                static_cast<int>(xDip * s), static_cast<int>(yDip * s),
                static_cast<int>(wDip * s), static_cast<int>(hDip * s),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hAppInst, nullptr
            );
            if (hEd) {
                if (st->hEditFont) SendMessageW(hEd, WM_SETFONT, reinterpret_cast<WPARAM>(st->hEditFont), TRUE);
                if (cue && cue[0]) SendMessageW(hEd, 0x1501 /* EM_SETCUEBANNER */, TRUE, reinterpret_cast<LPARAM>(cue));
            }
            return hEd;
        };

        const win_l10n::UiLang fbLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        const DWORD ltrChildExStyle = win_l10n::IsRtlUiLanguage(fbLang) ? static_cast<DWORD>(WS_EX_NOINHERITLAYOUT) : 0u;
        st->hEditRaw      = createField(26, 141, 182, 20, 2101, win_l10n::TrKey(fbLang, L"VD: truowngr, 12haf...", L"e.g. truowngr, 12haf..."), ES_AUTOHSCROLL, ltrChildExStyle);
        st->hEditActual   = createField(229, 141, 182, 20, 2102, win_l10n::TrKey(fbLang, L"VD: truowngr, 12haf...", L"e.g. truowngr, 12haf..."), ES_AUTOHSCROLL, ltrChildExStyle);
        st->hEditExpected = createField(432, 141, 182, 20, 2103, win_l10n::TrKey(fbLang, L"VD: tr\u01B0\u1EDFng, 12h\u00E0...", L"e.g. tr\u01B0\u1EDFng, 12h\u00E0..."), ES_AUTOHSCROLL, ltrChildExStyle);
        st->hEditApp      = createField(26, 201, 283, 20, 2104, win_l10n::TrKey(fbLang, L"VD: Chrome, Zalo PC, Word, VS Code...", L"e.g. Chrome, Zalo PC, Word, VS Code..."));
        st->hEditContact  = createField(331, 201, 283, 20, 2105, win_l10n::TrKey(fbLang, L"Email li\u00EAn h\u1EC7 (\u0111\u1EC3 nh\u1EADn ph\u1EA3n h\u1ED3i)...", L"Contact email (for follow-up)..."), ES_AUTOHSCROLL, ltrChildExStyle);
        st->hEditNotes    = createField(
            26, 258, 588, 82, 2106,
            win_l10n::TrKey(
                fbLang,
                L"M\u00F4 t\u1EA3 th\u00EAm t\u00ECnh hu\u1ED1ng g\u1EB7p l\u1ED7i ho\u1EB7c \u00FD t\u01B0\u1EDFng c\u1EA3i ti\u1EBFn c\u1EE7a b\u1EA1n...",
                L"Describe what happened or share your feature idea..."
            ),
            ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL
        );

        if (st->hEditRaw) SetFocus(st->hEditRaw);
        return 0;
    }

    case WM_CTLCOLOREDIT: {
        if (st && st->hEditBgBrush) {
            HDC hdcEdit = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdcEdit, st->isDark ? RGB(245, 245, 247) : RGB(26, 26, 30));
            SetBkColor(hdcEdit, st->isDark ? RGB(34, 34, 44) : RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(st->hEditBgBrush);
        }
        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RenderFeedbackDialogUI(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (!st) break;
        float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) / st->dpiScale;
        float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) / st->dpiScale;
        FeedbackHit hit = HitTestFeedbackUI(st, xDip, yDip);
        if (hit != st->hovered) {
            st->hovered = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SETCURSOR: {
        if (st && LOWORD(lParam) == HTCLIENT && st->hovered != FeedbackHit::None) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); // IDC_HAND
            return TRUE;
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        if (!st) break;
        float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) / st->dpiScale;
        float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) / st->dpiScale;
        FeedbackHit hit = HitTestFeedbackUI(st, xDip, yDip);

        switch (hit) {
        case FeedbackHit::BtnClose:
            DestroyWindow(hwnd);
            break;
        case FeedbackHit::CatWordBug:
            st->category = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case FeedbackHit::CatAppCompat:
            st->category = 1;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case FeedbackHit::CatFeatureReq:
            st->category = 2;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case FeedbackHit::CatGeneral:
            st->category = 3;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case FeedbackHit::BarDiagToggle:
            st->includeDiagnostics = !st->includeDiagnostics;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case FeedbackHit::BtnCopyReport: {
            std::wstring md = BuildFeedbackReportMarkdown(st, true);
            CopyWideTextToClipboard(hwnd, md);
            st->copiedBanner = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        }
        case FeedbackHit::BtnSendEmail: {
            const bool includeContact = vielotus_tsf_guard::ShouldIncludeContactInFeedbackChannel(false);
            const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
            std::wstring md = BuildFeedbackReportMarkdown(st, includeContact);
            std::wstring title = BuildFeedbackIssueTitle(st);
            CopyWideTextToClipboard(hwnd, md);
            st->copiedBanner = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            LaunchBoundedReportUrl(
                hwnd,
                uiLang,
                L"mailto:support@youpersona.com?subject=",
                UrlEncodeWideToUtf8W(title),
                md
            );
            break;
        }
        case FeedbackHit::BtnCreateIssue: {
            std::wstring md = BuildFeedbackReportMarkdown(st, true);
            CopyWideTextToClipboard(hwnd, md);
            st->copiedBanner = true;
            InvalidateRect(hwnd, nullptr, FALSE);
            static const wchar_t *kKindSlugs[4] = {
                L"word_bug", L"app_compat", L"feature_request", L"general_feedback"
            };
            int catIdx = (st->category >= 0 && st->category < 4) ? st->category : 0;
            std::wstring url = L"https://senboard.app/feedback?platform=windows&v=2.1.7&im=";
            url += st->prefs.isVni ? L"vni" : L"telex";
            url += L"&bilingual=";
            url += st->prefs.smartBilingual ? L"1" : L"0";
            url += L"&kind=";
            url += kKindSlugs[catIdx];
            std::wstring raw = GetEditControlText(st->hEditRaw);
            std::wstring actual = GetEditControlText(st->hEditActual);
            std::wstring expected = GetEditControlText(st->hEditExpected);
            std::wstring app = GetEditControlText(st->hEditApp);
            std::wstring notes = GetEditControlText(st->hEditNotes);
            std::wstring contact = GetEditControlText(st->hEditContact);
            auto appendParam = [&](const wchar_t *key, const std::wstring &val, size_t maxChars) {
                if (val.empty()) return;
                std::wstring clipped = (val.size() > maxChars) ? val.substr(0, maxChars) : val;
                std::wstring enc = UrlEncodeWideToUtf8W(clipped);
                if (url.size() + wcslen(key) + enc.size() + 2 < 1900) {
                    url += L"&";
                    url += key;
                    url += L"=";
                    url += enc;
                }
            };
            appendParam(L"keys", raw, 80);
            appendParam(L"actual", actual, 80);
            appendParam(L"expected", expected, 80);
            appendParam(L"app", app, 120);
            appendParam(L"email", contact, 120);
            appendParam(L"message", notes, 700);
            ShellExecuteW(hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        default:
            break;
        }
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st) {
            delete st->pAppIcon;
            st->pAppIcon = nullptr;
            if (st->hEditFont) { DeleteObject(st->hEditFont); st->hEditFont = nullptr; }
            if (st->hEditBgBrush) { DeleteObject(st->hEditBgBrush); st->hEditBgBrush = nullptr; }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
    } catch (...) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

// ============================================================================
// In-App Software Update Dialog (Win32 Direct Install Only — Non-MSIX)
// ============================================================================

enum class UpdateHit : int {
    None = 0,
    BtnReleasePage,
    BtnSecondary,
    BtnPrimary
};

struct UpdateDialogState {
    VieLotusWindowsPrefs prefs{};
    vielotus_win_updater::WinUpdateStatus status{vielotus_win_updater::WinUpdateStatus::Idle};
    vielotus_win_updater::WinUpdateManifest manifest{};
    std::wstring errorMsg{};
    int downloadPercent{0};
    uint64_t downloadedBytes{0};
    uint64_t totalBytes{0};
    bool installerLaunched{false};
    float dpiScale{1.0f};
    bool isDark{false};
    UpdateHit hovered{UpdateHit::None};
    Image *pAppIcon{nullptr};
    HWND hNotesEdit{nullptr};
    HFONT hNotesFont{nullptr};
    HBRUSH hNotesBgBrush{nullptr};
    std::shared_ptr<std::atomic<bool>> cancelFlag{std::make_shared<std::atomic<bool>>(false)};
};

static UpdateHit HitTestUpdateUI(const UpdateDialogState *st, float x, float y) {
    (void)st;
    if (PtInDipRect(x, y, 20.0f, 346.0f, 156.0f, 36.0f)) return UpdateHit::BtnReleasePage;
    if (PtInDipRect(x, y, 276.0f, 346.0f, 104.0f, 36.0f)) return UpdateHit::BtnSecondary;
    if (PtInDipRect(x, y, 388.0f, 346.0f, 132.0f, 36.0f)) return UpdateHit::BtnPrimary;
    return UpdateHit::None;
}

static void SyncUpdateDialogNotesEdit(UpdateDialogState *st) {
    if (!st || !st->hNotesEdit || !IsWindow(st->hNotesEdit)) return;
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);

    std::wstring notesW;
    if (!st->manifest.releaseNotes.empty()) {
        notesW = vielotus_win_updater::Utf8ToWideString(st->manifest.releaseNotes);
    } else if (st->status == vielotus_win_updater::WinUpdateStatus::Checking) {
        notesW = win_l10n::TrKey(
            uiLang,
            L"\u0110ang t\u1EA3i th\u00F4ng tin phi\u00EAn b\u1EA3n m\u1EDBi t\u1EEB senboard.app...",
            L"Fetching latest release information from senboard.app..."
        );
    } else if (st->status == vielotus_win_updater::WinUpdateStatus::UpToDate) {
        notesW = win_l10n::TrKey(
            uiLang,
            L"SenBoard hi\u1EC7n \u0111ang \u1EDF phi\u00EAn b\u1EA3n m\u1EDBi nh\u1EA5t (v2.1.7).\n\nB\u1EA1n c\u00F3 th\u1EC3 b\u1EA5m \"Ki\u1EC3m tra l\u1EA1i\" b\u1EA5t c\u1EE9 l\u00FAc n\u00E0o \u0111\u1EC3 ki\u1EC3m tra b\u1EA3n ph\u00E1t h\u00E0nh m\u1EDBi.",
            L"SenBoard is already up to date (v2.1.7).\n\nYou can click \"Check Again\" anytime to check for new releases."
        );
    } else if (st->status == vielotus_win_updater::WinUpdateStatus::Error) {
        notesW = st->errorMsg.empty()
            ? std::wstring(win_l10n::TrKey(
                  uiLang,
                  L"Kh\u00F4ng th\u1EC3 k\u1EBFt n\u1ED1i m\u00E1y ch\u1EE7 c\u1EADp nh\u1EADt. Vui l\u00F2ng ki\u1EC3m tra m\u1EA1ng v\u00E0 th\u1EED l\u1EA1i, ho\u1EB7c m\u1EDF Trang ph\u00E1t h\u00E0nh.",
                  L"Could not reach the update server. Check your internet connection and retry, or open the Release Page."
              ))
            : st->errorMsg;
    } else {
        notesW = win_l10n::TrKey(
            uiLang,
            L"C\u1EA3i thi\u1EC7n hi\u1EC7u n\u0103ng v\u00E0 \u0111\u1ED9 \u1ED5n \u0111\u1ECBnh c\u1EE7a SenBoard tr\u00EAn Windows.",
            L"Performance and stability improvements for SenBoard on Windows."
        );
    }
    std::wstring normalized = NormalizeNewlinesForWin32Edit(notesW);
    SetWindowTextW(st->hNotesEdit, normalized.c_str());
}

static void RenderUpdateDialogUI(HWND hwnd, HDC hdc, UpdateDialogState *st) {
    if (!st) return;
    RECT rcClient{};
    GetClientRect(hwnd, &rcClient);
    int width = rcClient.right - rcClient.left;
    int height = rcClient.bottom - rcClient.top;
    if (width <= 0 || height <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    if (!memDC) return;
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, width, height);
    if (!memBmp) {
        DeleteDC(memDC);
        return;
    }
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

    {
        Graphics g(memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

        float s = st->dpiScale;
        float canvasW = static_cast<float>(width);
        bool isDark = st->isDark;
        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        const bool isRtl = win_l10n::IsRtlUiLanguage(uiLang);
        auto M = [&](float rx, float ry, float rw, float rh) -> RectF {
            const auto mr = win_rtl::MirrorRect(rx, ry, rw, rh, canvasW, isRtl);
            return RectF(mr.x, mr.y, mr.w, mr.h);
        };
        const INT rtlStrFlag = isRtl ? StringFormatFlagsDirectionRightToLeft : 0;
        using vielotus_win_updater::WinUpdateStatus;

        Color bgColor       = isDark ? Color(255, 22, 22, 29)    : Color(255, 245, 246, 250);
        Color cardBg        = isDark ? Color(255, 34, 34, 44)    : Color(255, 255, 255, 255);
        Color cardHoverBg   = isDark ? Color(255, 44, 44, 58)    : Color(255, 248, 250, 252);
        Color cardBorder    = isDark ? Color(255, 58, 58, 74)    : Color(255, 224, 226, 234);
        Color primaryText   = isDark ? Color(255, 245, 245, 247) : Color(255, 26, 26, 30);
        Color secondaryText = isDark ? Color(255, 162, 162, 174) : Color(255, 108, 108, 118);
        Color accentCol     = isDark ? Color(255, 118, 223, 184) : Color(255, 11, 77, 67);
        Color greenCol      = isDark ? Color(255, 74, 222, 128)  : Color(255, 22, 163, 74);
        Color warnCol       = isDark ? Color(255, 251, 146, 60)  : Color(255, 194, 65, 12);

        SolidBrush bgBrush(bgColor);
        g.FillRectangle(&bgBrush, 0, 0, width, height);

        FontFamily ffSans(L"Segoe UI");
        Font fTitle(&ffSans, 14.5f * s, FontStyleBold, UnitPixel);
        Font fSub(&ffSans, 11.0f * s, FontStyleRegular, UnitPixel);
        Font fBadge(&ffSans, 9.5f * s, FontStyleBold, UnitPixel);
        Font fLabel(&ffSans, 11.0f * s, FontStyleBold, UnitPixel);
        Font fBtn(&ffSans, 11.5f * s, FontStyleBold, UnitPixel);

        SolidBrush primaryBrush(primaryText);
        SolidBrush secondaryBrush(secondaryText);
        SolidBrush greenBrush(greenCol);
        SolidBrush warnBrush(warnCol);
        SolidBrush whiteBrush(Color(255, 255, 255, 255));
        SolidBrush ctaTextBrush(isDark ? Color(255, 11, 46, 39) : Color(255, 255, 255, 255));

        StringFormat sfLeft;
        sfLeft.SetAlignment(StringAlignmentNear);
        sfLeft.SetLineAlignment(StringAlignmentCenter);
        sfLeft.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);
        sfLeft.SetTrimming(StringTrimmingEllipsisCharacter);

        StringFormat sfCenter;
        sfCenter.SetAlignment(StringAlignmentCenter);
        sfCenter.SetLineAlignment(StringAlignmentCenter);
        sfCenter.SetFormatFlags(StringFormatFlagsNoWrap | rtlStrFlag);
        sfCenter.SetTrimming(StringTrimmingEllipsisCharacter);

        // Header Icon & Title
        RectF iconRect = M(20.0f * s, 16.0f * s, 36.0f * s, 36.0f * s);
        if (st->pAppIcon && st->pAppIcon->GetLastStatus() == Ok) {
            g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.DrawImage(st->pAppIcon, iconRect);
        } else {
            FillRoundRect(g, iconRect, 8.0f * s, Color(255, 219, 39, 119));
            g.DrawString(L"SV", -1, &fTitle, iconRect, &sfCenter, &whiteBrush);
        }

        g.DrawString(
            win_l10n::StrUpdateDialogTitle(uiLang),
            -1, &fTitle, M(66.0f * s, 14.0f * s, 296.0f * s, 21.0f * s), &sfLeft, &primaryBrush
        );

        // SHA-256 Verified badge on top right
        RectF secBadge = M(372.0f * s, 16.0f * s, 148.0f * s, 20.0f * s);
        FillRoundRect(g, secBadge, 10.0f * s, isDark ? Color(255, 24, 52, 42) : Color(255, 232, 250, 238));
        g.DrawString(
            win_l10n::TrKey(uiLang, L"\u2713 X\u00E1c th\u1EF1c SHA-256", L"\u2713 SHA-256 Verified"),
            -1, &fBadge, secBadge, &sfCenter, &greenBrush
        );

        std::wstring subLine;
        SolidBrush *subBrush = &secondaryBrush;
        const std::wstring newVerW = vielotus_win_updater::Utf8ToWideString(st->manifest.version);
        if (st->status == WinUpdateStatus::UpdateAvailable ||
            st->status == WinUpdateStatus::Downloading ||
            st->status == WinUpdateStatus::Verifying ||
            st->status == WinUpdateStatus::Installing) {
            subLine = std::wstring(L"v") + vielotus_win_updater::kCurrentAppVersionWide + L"  \u2192  v" + newVerW;
            if (!st->manifest.assetName.empty()) {
                subLine += L"  \u2022  " + vielotus_win_updater::Utf8ToWideString(st->manifest.assetName);
            }
            subBrush = &greenBrush;
        } else if (st->status == WinUpdateStatus::Checking) {
            subLine = win_l10n::TrKey(
                uiLang,
                L"\u0110ang ki\u1EC3m tra phi\u00EAn b\u1EA3n m\u1EDBi t\u1EEB senboard.app...",
                L"Checking senboard.app for updates..."
            );
        } else if (st->status == WinUpdateStatus::UpToDate) {
            subLine = win_l10n::TrKey(
                uiLang,
                L"B\u1EA1n \u0111ang d\u00F9ng phi\u00EAn b\u1EA3n m\u1EDBi nh\u1EA5t (v2.1.7).",
                L"You are running the latest version (v2.1.7)."
            );
            subBrush = &greenBrush;
        } else if (st->status == WinUpdateStatus::Error) {
            subLine = st->errorMsg.empty()
                ? std::wstring(win_l10n::StrUpdateRetry(uiLang))
                : st->errorMsg;
            subBrush = &warnBrush;
        } else {
            subLine = std::wstring(L"SenBoard v") + vielotus_win_updater::kCurrentAppVersionWide;
        }
        g.DrawString(subLine.c_str(), -1, &fSub, M(66.0f * s, 36.0f * s, 454.0f * s, 18.0f * s), &sfLeft, subBrush);

        // Release Notes Card
        g.DrawString(
            win_l10n::TrKey(uiLang, L"Ghi ch\u00FA ph\u00E1t h\u00E0nh (Release Notes):", L"Release Notes:"),
            -1, &fLabel, M(20.0f * s, 66.0f * s, 500.0f * s, 18.0f * s), &sfLeft, &primaryBrush
        );
        RectF notesCard = M(20.0f * s, 88.0f * s, 500.0f * s, 188.0f * s);
        DrawCard(g, notesCard, 10.0f * s, cardBg, cardBorder, 1.0f * s);

        // Progress Bar + Status Line
        RectF trackRect = M(20.0f * s, 290.0f * s, 500.0f * s, 10.0f * s);
        FillRoundRect(g, trackRect, 5.0f * s, isDark ? Color(255, 46, 46, 60) : Color(255, 226, 229, 236));
        int pct = st->downloadPercent;
        if (st->status == WinUpdateStatus::Verifying || st->status == WinUpdateStatus::Installing) pct = 100;
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        if (pct > 0 && (st->status == WinUpdateStatus::Downloading ||
                        st->status == WinUpdateStatus::Verifying ||
                        st->status == WinUpdateStatus::Installing)) {
            float fillW = (500.0f * static_cast<float>(pct) / 100.0f);
            if (fillW < 10.0f) fillW = 10.0f;
            FillRoundRect(g, M(20.0f * s, 290.0f * s, fillW * s, 10.0f * s), 5.0f * s, greenCol);
        }

        std::wstring statusText;
        SolidBrush *statusBrush = &secondaryBrush;
        if (st->status == WinUpdateStatus::Downloading) {
            WCHAR buf[160] = {};
            if (st->totalBytes > 0) {
                double dlMb = static_cast<double>(st->downloadedBytes) / (1024.0 * 1024.0);
                double totMb = static_cast<double>(st->totalBytes) / (1024.0 * 1024.0);
                std::swprintf(
                    buf,
                    sizeof(buf) / sizeof(buf[0]),
                    win_l10n::TrKey(
                        uiLang,
                        L"\u0110ang t\u1EA3i b\u1EA3n c\u00E0i \u0111\u1EB7t... %d%% (%.1f / %.1f MB)",
                        L"Downloading installer... %d%% (%.1f / %.1f MB)"
                    ),
                    pct, dlMb, totMb
                );
            } else {
                double dlMb = static_cast<double>(st->downloadedBytes) / (1024.0 * 1024.0);
                std::swprintf(
                    buf,
                    sizeof(buf) / sizeof(buf[0]),
                    win_l10n::TrKey(
                        uiLang,
                        L"\u0110ang t\u1EA3i b\u1EA3n c\u00E0i \u0111\u1EB7t... %.1f MB",
                        L"Downloading installer... %.1f MB"
                    ),
                    dlMb
                );
            }
            statusText = buf;
            statusBrush = &primaryBrush;
        } else if (st->status == WinUpdateStatus::Verifying) {
            statusText = win_l10n::TrKey(
                uiLang,
                L"\u0110ang x\u00E1c th\u1EF1c to\u00E0n v\u1EB9n SHA-256...",
                L"Verifying SHA-256 integrity..."
            );
            statusBrush = &greenBrush;
        } else if (st->status == WinUpdateStatus::Installing) {
            statusText = win_l10n::TrKey(
                uiLang,
                L"\u0110ang kh\u1EDFi ch\u1EA1y tr\u00ECnh c\u00E0i \u0111\u1EB7t (UAC)...",
                L"Launching verified installer..."
            );
            statusBrush = &greenBrush;
        } else if (!st->errorMsg.empty() && st->status == WinUpdateStatus::Error) {
            statusText = st->errorMsg;
            statusBrush = &warnBrush;
        } else if (!st->errorMsg.empty()) {
            statusText = st->errorMsg;
            statusBrush = &warnBrush;
        } else {
            statusText = win_l10n::TrKey(
                uiLang,
                L"T\u1EC7p c\u00E0i \u0111\u1EB7t \u0111\u01B0\u1EE3c t\u1EA3i qua HTTPS v\u00E0 ki\u1EC3m tra SHA-256 tr\u01B0\u1EDBc khi ch\u1EA1y.",
                L"Installer is downloaded over HTTPS and SHA-256 verified before launching."
            );
        }
        g.DrawString(statusText.c_str(), -1, &fSub, M(20.0f * s, 306.0f * s, 500.0f * s, 20.0f * s), &sfLeft, statusBrush);

        // Footer Buttons
        RectF bRel = M(20.0f * s, 346.0f * s, 156.0f * s, 36.0f * s);
        FillRoundRect(g, bRel, 8.0f * s, st->hovered == UpdateHit::BtnReleasePage ? cardHoverBg : cardBg);
        DrawRoundRect(g, bRel, 8.0f * s, cardBorder, 1.0f * s);
        g.DrawString(
            win_l10n::TrKey(uiLang, L"Trang ph\u00E1t h\u00E0nh \u2197", L"Release Page \u2197"),
            -1, &fBtn, bRel, &sfCenter, &primaryBrush
        );

        const bool isBusy = (st->status == WinUpdateStatus::Downloading ||
                             st->status == WinUpdateStatus::Verifying ||
                             st->status == WinUpdateStatus::Installing);
        RectF bSec = M(276.0f * s, 346.0f * s, 104.0f * s, 36.0f * s);
        FillRoundRect(g, bSec, 8.0f * s, st->hovered == UpdateHit::BtnSecondary ? cardHoverBg : cardBg);
        DrawRoundRect(g, bSec, 8.0f * s, cardBorder, 1.0f * s);
        const wchar_t *secLabel = isBusy
            ? win_l10n::TrKey(uiLang, L"H\u1EE7y", L"Cancel")
            : ((st->status == WinUpdateStatus::UpdateAvailable)
                   ? win_l10n::StrUpdateLaterBtn(uiLang)
                   : win_l10n::TrKey(uiLang, L"\u0110\u00F3ng", L"Close"));
        g.DrawString(secLabel, -1, &fBtn, bSec, &sfCenter, &primaryBrush);

        const bool primaryDisabled = isBusy || (st->status == WinUpdateStatus::Checking);
        RectF bPri = M(388.0f * s, 346.0f * s, 132.0f * s, 36.0f * s);
        Color priBg = primaryDisabled
            ? (isDark ? Color(255, 52, 52, 66) : Color(255, 210, 214, 222))
            : ((st->hovered == UpdateHit::BtnPrimary)
                   ? (isDark ? Color(255, 92, 198, 160) : Color(255, 15, 104, 90))
                   : accentCol);
        FillRoundRect(g, bPri, 8.0f * s, priBg);
        const wchar_t *priLabel = win_l10n::StrUpdateNowBtn(uiLang);
        if (st->status == WinUpdateStatus::Checking) {
            priLabel = win_l10n::StrUpdateChecking(uiLang);
        } else if (isBusy) {
            priLabel = win_l10n::TrKey(uiLang, L"\u0110ang t\u1EA3i...", L"Downloading...");
        } else if (st->status != WinUpdateStatus::UpdateAvailable) {
            priLabel = win_l10n::TrKey(uiLang, L"Ki\u1EC3m tra l\u1EA1i", L"Check Again");
        }
        g.DrawString(priLabel, -1, &fBtn, bPri, &sfCenter, primaryDisabled ? &secondaryBrush : &ctaTextBrush);
    }

    const DWORD prevLayout = SetLayout(hdc, 0);
    BitBlt(hdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
    if (prevLayout != GDI_ERROR) {
        SetLayout(hdc, prevLayout);
    }
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static LRESULT CALLBACK VieLotusUpdateWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    try {
    auto *st = reinterpret_cast<UpdateDialogState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = reinterpret_cast<UpdateDialogState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        HDC hdc = GetDC(hwnd);
        int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
        if (hdc) ReleaseDC(hwnd, hdc);
        st->dpiScale = (dpiY > 0) ? (static_cast<float>(dpiY) / 96.0f) : 1.0f;
        st->isDark = IsWindowsDarkMode();
        st->pAppIcon = LoadEmbeddedPngImage(102);

        DWORD cornerPref = 2;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        BOOL darkTitle = st->isDark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20, &darkTitle, sizeof(darkTitle));

        float s = st->dpiScale;
        st->hNotesBgBrush = CreateSolidBrush(st->isDark ? RGB(34, 34, 44) : RGB(255, 255, 255));
        st->hNotesFont = CreateFontW(
            -static_cast<int>(12.0f * s + 0.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
        );
        const win_l10n::UiLang updLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        const DWORD notesExStyle = win_l10n::IsRtlUiLanguage(updLang) ? static_cast<DWORD>(WS_EX_NOINHERITLAYOUT) : 0u;
        st->hNotesEdit = CreateWindowExW(
            notesExStyle, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
            static_cast<int>(30.0f * s), static_cast<int>(96.0f * s),
            static_cast<int>(480.0f * s), static_cast<int>(172.0f * s),
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(2201)), ResolveSettingsInstance(nullptr), nullptr
        );
        if (st->hNotesEdit && st->hNotesFont) {
            SendMessageW(st->hNotesEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->hNotesFont), TRUE);
        }

        if (st->status == vielotus_win_updater::WinUpdateStatus::Idle ||
            st->status == vielotus_win_updater::WinUpdateStatus::Error ||
            st->status == vielotus_win_updater::WinUpdateStatus::Checking) {
            st->status = vielotus_win_updater::WinUpdateStatus::Checking;
            st->errorMsg.clear();
            st->cancelFlag = std::make_shared<std::atomic<bool>>(false);
            StartBackgroundUpdateCheck(hwnd, st->cancelFlag);
        }
        SyncUpdateDialogNotesEdit(st);
        return 0;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        if (st && st->hNotesBgBrush && reinterpret_cast<HWND>(lParam) == st->hNotesEdit) {
            HDC hdcEdit = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdcEdit, st->isDark ? RGB(236, 236, 242) : RGB(32, 32, 38));
            SetBkColor(hdcEdit, st->isDark ? RGB(34, 34, 44) : RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(st->hNotesBgBrush);
        }
        break;
    }

    case kWmVieLotusUpdateCheckDone: {
        std::unique_ptr<AsyncUpdateCheckResult> res(reinterpret_cast<AsyncUpdateCheckResult *>(lParam));
        if (!st || !res) return 0;
        if (st->status != vielotus_win_updater::WinUpdateStatus::Checking) return 0;
        if (res->ok) {
            st->manifest = res->manifest;
            st->errorMsg.clear();
            st->status = res->updateAvailable
                ? vielotus_win_updater::WinUpdateStatus::UpdateAvailable
                : vielotus_win_updater::WinUpdateStatus::UpToDate;
        } else {
            st->status = vielotus_win_updater::WinUpdateStatus::Error;
            st->errorMsg = vielotus_win_updater::Utf8ToWideString(res->error);
        }
        SyncUpdateDialogNotesEdit(st);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case kWmVieLotusUpdateProgress: {
        std::unique_ptr<AsyncUpdateProgressMsg> prog(reinterpret_cast<AsyncUpdateProgressMsg *>(lParam));
        if (!st || !prog) return 0;
        if (st->status == vielotus_win_updater::WinUpdateStatus::Downloading) {
            st->downloadPercent = prog->percent;
            st->downloadedBytes = prog->downloadedBytes;
            st->totalBytes = prog->totalBytes;
            if (prog->percent >= 100) {
                st->status = vielotus_win_updater::WinUpdateStatus::Verifying;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case kWmVieLotusUpdateDownloadDone: {
        std::unique_ptr<AsyncUpdateDownloadResult> res(reinterpret_cast<AsyncUpdateDownloadResult *>(lParam));
        if (!st || !res) return 0;
        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
        if (res->ok && !res->installerPath.empty()) {
            st->status = vielotus_win_updater::WinUpdateStatus::Installing;
            st->downloadPercent = 100;
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
            if (vielotus_win_updater::LaunchVerifiedWindowsInstaller(res->installerPath, hwnd)) {
                st->installerLaunched = true;
                DestroyWindow(hwnd);
                return 0;
            }
            st->status = vielotus_win_updater::WinUpdateStatus::UpdateAvailable;
            st->errorMsg = win_l10n::TrKey(
                uiLang,
                L"Kh\u00F4ng th\u1EC3 ch\u1EA1y tr\u00ECnh c\u00E0i \u0111\u1EB7t (ho\u1EB7c \u0111\u00E3 h\u1EE7y quy\u1EC1n UAC). B\u1EA5m C\u1EADp nh\u1EADt ngay \u0111\u1EC3 th\u1EED l\u1EA1i.",
                L"Installer launch was cancelled or blocked by UAC. Click Update Now to retry."
            );
        } else {
            st->status = vielotus_win_updater::WinUpdateStatus::UpdateAvailable;
            st->downloadPercent = 0;
            st->errorMsg = vielotus_win_updater::Utf8ToWideString(res->error);
            if (st->errorMsg.empty()) {
                st->errorMsg = win_l10n::TrKey(
                    uiLang,
                    L"T\u1EA3i xu\u1ED1ng ho\u1EB7c x\u00E1c th\u1EF1c SHA-256 th\u1EA5t b\u1EA1i.",
                    L"Download or SHA-256 verification failed."
                );
            }
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RenderUpdateDialogUI(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (!st) break;
        float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) / st->dpiScale;
        float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) / st->dpiScale;
        UpdateHit hit = HitTestUpdateUI(st, xDip, yDip);
        if (hit != st->hovered) {
            st->hovered = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SETCURSOR: {
        if (st && LOWORD(lParam) == HTCLIENT && st->hovered != UpdateHit::None) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
            return TRUE;
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        if (!st) break;
        float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) / st->dpiScale;
        float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) / st->dpiScale;
        UpdateHit hit = HitTestUpdateUI(st, xDip, yDip);
        using vielotus_win_updater::WinUpdateStatus;
        switch (hit) {
        case UpdateHit::BtnReleasePage: {
            std::wstring relUrl = L"https://senboard.app/support#windows";
            if (!st->manifest.releasePageUrl.empty() &&
                vielotus_tsf_guard::IsSenBoardWebUrl(st->manifest.releasePageUrl.c_str())) {
                relUrl = vielotus_win_updater::Utf8ToWideString(st->manifest.releasePageUrl);
            }
            ShellExecuteW(hwnd, L"open", relUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case UpdateHit::BtnSecondary: {
            const bool isBusy = (st->status == WinUpdateStatus::Downloading ||
                                 st->status == WinUpdateStatus::Verifying ||
                                 st->status == WinUpdateStatus::Installing);
            if (isBusy) {
                if (st->cancelFlag) st->cancelFlag->store(true);
                st->status = WinUpdateStatus::UpdateAvailable;
                st->downloadPercent = 0;
                st->errorMsg.clear();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else {
                DestroyWindow(hwnd);
            }
            break;
        }
        case UpdateHit::BtnPrimary: {
            if (st->status == WinUpdateStatus::UpdateAvailable) {
                st->status = WinUpdateStatus::Downloading;
                st->downloadPercent = 0;
                st->downloadedBytes = 0;
                st->totalBytes = 0;
                st->errorMsg.clear();
                st->cancelFlag = std::make_shared<std::atomic<bool>>(false);
                InvalidateRect(hwnd, nullptr, FALSE);
                StartBackgroundUpdateDownload(hwnd, st->manifest, st->cancelFlag);
            } else if (st->status == WinUpdateStatus::Idle ||
                       st->status == WinUpdateStatus::UpToDate ||
                       st->status == WinUpdateStatus::Error) {
                st->status = WinUpdateStatus::Checking;
                st->errorMsg.clear();
                st->cancelFlag = std::make_shared<std::atomic<bool>>(false);
                SyncUpdateDialogNotesEdit(st);
                InvalidateRect(hwnd, nullptr, FALSE);
                StartBackgroundUpdateCheck(hwnd, st->cancelFlag);
            }
            break;
        }
        default:
            break;
        }
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            if (st && st->cancelFlag) st->cancelFlag->store(true);
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_CLOSE:
        if (st && st->cancelFlag) st->cancelFlag->store(true);
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st) {
            if (st->cancelFlag) st->cancelFlag->store(true);
            delete st->pAppIcon;
            st->pAppIcon = nullptr;
            if (st->hNotesFont) { DeleteObject(st->hNotesFont); st->hNotesFont = nullptr; }
            if (st->hNotesBgBrush) { DeleteObject(st->hNotesBgBrush); st->hNotesBgBrush = nullptr; }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
    } catch (...) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static void ShowVieLotusUpdateDialog(HINSTANCE hInstance, HWND hwndParent, BentoSettingsState *parentState) {
    if (!parentState) return;
    if (hInstance) g_settingsInst = hInstance;
    HINSTANCE appInst = ResolveSettingsInstance(hInstance);

    HWND hExisting = FindWindowW(kUpdateWndClassName, nullptr);
    if (hExisting && IsWindow(hExisting)) {
        BringSettingsWindowToFront(hExisting);
        return;
    }

    WNDCLASSEXW existingWc{};
    existingWc.cbSize = sizeof(existingWc);
    if (!GetClassInfoExW(appInst, kUpdateWndClassName, &existingWc)) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = VieLotusUpdateWndProc;
        wc.hInstance = appInst;
        wc.hIcon = LoadEmbeddedAppIcon(32, 32);
        wc.hIconSm = LoadEmbeddedAppIcon(16, 16);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kUpdateWndClassName;
        RegisterClassExW(&wc);
    }

    HDC hdc = GetDC(nullptr);
    int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (hdc) ReleaseDC(nullptr, hdc);

    int clientW = MulDiv(540, dpiY, 96);
    int clientH = MulDiv(404, dpiY, 96);

    DWORD dwStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_VISIBLE;
    DWORD dwExStyle = WS_EX_DLGMODALFRAME | WS_EX_APPWINDOW;
    RECT rcWnd = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcWnd, dwStyle, FALSE, dwExStyle);

    int wndW = rcWnd.right - rcWnd.left;
    int wndH = rcWnd.bottom - rcWnd.top;
    int posX = (screenW > wndW) ? ((screenW - wndW) / 2) : 120;
    int posY = (screenH > wndH) ? ((screenH - wndH) / 2) : 120;

    UpdateDialogState updState{};
    updState.prefs = parentState->prefs;
    updState.status = parentState->updateStatus;
    updState.manifest = parentState->updateManifest;
    updState.errorMsg = parentState->updateErrorMsg;

    if (hwndParent && IsWindow(hwndParent)) {
        EnableWindow(hwndParent, FALSE);
    }

    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(parentState->prefs.uiLanguage);
    if (win_l10n::IsRtlUiLanguage(uiLang)) {
        dwExStyle |= WS_EX_LAYOUTRTL;
    }
    HWND hwndUpd = CreateWindowExW(
        dwExStyle,
        kUpdateWndClassName,
        win_l10n::StrUpdateDialogTitle(uiLang),
        dwStyle,
        posX, posY, wndW, wndH,
        hwndParent, nullptr, appInst, &updState
    );
    if (hwndUpd) {
        BringSettingsWindowToFront(hwndUpd);
        UpdateWindow(hwndUpd);

        MSG msg{};
        while (IsWindow(hwndUpd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwndUpd, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }

    if (hwndParent && IsWindow(hwndParent)) {
        EnableWindow(hwndParent, TRUE);
        parentState->updateStatus = updState.status;
        parentState->updateManifest = updState.manifest;
        parentState->updateErrorMsg = updState.errorMsg;
        if (updState.installerLaunched) {
            PostMessageW(hwndParent, WM_CLOSE, 0, 0);
        } else {
            InvalidateRect(hwndParent, nullptr, FALSE);
            SetForegroundWindow(hwndParent);
        }
    }
}

static LRESULT CALLBACK VieLotusSettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    try {
    auto *st = reinterpret_cast<BentoSettingsState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = new BentoSettingsState();
        if (cs && cs->lpCreateParams) {
            const auto *init = reinterpret_cast<const SettingsDialogInitParams *>(cs->lpCreateParams);
            st->onActivateProfiles = init->onActivateProfiles;
        }
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        HDC hdc = GetDC(hwnd);
        int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
        if (hdc) ReleaseDC(hwnd, hdc);
        st->dpiScale = (dpiY > 0) ? (static_cast<float>(dpiY) / 96.0f) : 1.0f;
        st->isDark = IsWindowsDarkMode();

        // Allow desktop TIP hosts running at lower integrity or compatible UIPI contexts
        // to wake this Settings window via PostMessageW. (AppContainer hosts also use the Named Pipe server.)
        if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
            using PFN_ChangeWindowMessageFilterEx = BOOL(WINAPI *)(HWND, UINT, DWORD, PCHANGEFILTERSTRUCT);
            FARPROC rawFilter = GetProcAddress(hUser32, "ChangeWindowMessageFilterEx");
            auto pfnFilter = reinterpret_cast<PFN_ChangeWindowMessageFilterEx>(reinterpret_cast<void *>(rawFilter));
            if (pfnFilter) {
                constexpr DWORD kMsgFltAllow = 1; // MSGFLT_ALLOW
                pfnFilter(hwnd, kWmVieLotusShowSettings, kMsgFltAllow, nullptr);
                pfnFilter(hwnd, kWmVieLotusActivateProfiles, kMsgFltAllow, nullptr);
                pfnFilter(hwnd, kWmVieLotusSyncPrefs, kMsgFltAllow, nullptr);
            }
        }

        LoadVieLotusPrefs(st->prefs);
        // Zero-background-process UX: always clean up any legacy HKCU\...\Run\VieLotusIM autostart value.
        SyncStartWithWindowsRegistry(false);

        st->pAppIcon = LoadEmbeddedPngImage(102);
        st->hWndIconBig = LoadEmbeddedAppIcon(32, 32);
        st->hWndIconSmall = LoadEmbeddedAppIcon(16, 16);

        std::wstring dir = GetAppDirPath();
        if (!dir.empty()) {
            std::wstring iconPng = dir + L"assets\\app-icon-128x128.png";
            std::wstring icoFile = dir + L"VieLotusIM.ico";
            if (!st->pAppIcon || st->pAppIcon->GetLastStatus() != Ok) {
                delete st->pAppIcon;
                st->pAppIcon = nullptr;
                if (GetFileAttributesW(iconPng.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    st->pAppIcon = Image::FromFile(iconPng.c_str());
                } else if (GetFileAttributesW(icoFile.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    st->pAppIcon = Image::FromFile(icoFile.c_str());
                }
            }
            if (!st->hWndIconBig) {
                st->hWndIconBig = static_cast<HICON>(LoadImageW(nullptr, icoFile.c_str(), IMAGE_ICON, 32, 32, LR_LOADFROMFILE));
            }
            if (!st->hWndIconSmall) {
                st->hWndIconSmall = static_cast<HICON>(LoadImageW(nullptr, icoFile.c_str(), IMAGE_ICON, 16, 16, LR_LOADFROMFILE));
            }
        }
        if (st->hWndIconBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(st->hWndIconBig));
        if (st->hWndIconSmall) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(st->hWndIconSmall));

        DWORD cornerPref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        BOOL darkTitle = st->isDark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkTitle, sizeof(darkTitle));

        float s = st->dpiScale;
        st->hEditBgBrush = CreateSolidBrush(st->isDark ? RGB(30, 36, 34) : RGB(255, 255, 255));
        st->hEditFont = CreateFontW(
            -static_cast<int>(13.0f * s + 0.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
        );
        st->hTestEdit = CreateWindowExW(
            WS_EX_NOINHERITLAYOUT, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            static_cast<int>(110.0f * s),
            static_cast<int>(487.0f * s),
            static_cast<int>(472.0f * s),
            static_cast<int>(20.0f * s),
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(1001)), ResolveSettingsInstance(nullptr), nullptr
        );
        if (st->hTestEdit) {
            if (st->hEditFont) {
                SendMessageW(st->hTestEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->hEditFont), TRUE);
            }
        }
        const auto initSync = SyncSettingsWithSystemInputMethod(
            hwnd,
            st,
            vielotus_tsf_guard::SettingsSyncTrigger::InitialCreate
        );
        SyncMainSettingsRtlAndTitle(hwnd, st);
        UpdateTestEditCueBanner(st);
        RefreshConflictSummaryThrottled(st, true);
        StartSettingsProfileNotifySink(st, hwnd);
        if (vielotus_tsf_guard::ShouldAutoActivateOnSettingsCreate(
                initSync.shouldAutoActivateOnCreate,
                st->prefs.startWithWindows
            ) && st->onActivateProfiles) {
            st->onActivateProfiles(false);
            st->hasLastObservedTsf = IsSenBoardTsfProfileActive();
            st->lastObservedTsfIsVni = st->prefs.isVni;
        }
        StartSettingsWakePipeServer(st, hwnd);
        st->isMsixPackage = vielotus_win_installer::IsRunningFromMsixPackage();
        if (vielotus_tsf_guard::ShouldUseInAppSelfUpdaterOnWindows(st->isMsixPackage)) {
            st->updateStatus = vielotus_win_updater::WinUpdateStatus::Checking;
            StartBackgroundUpdateCheck(hwnd, st->updateCancel);
        }
        SetTimer(hwnd, kTimerIdSyncPrefs, 300, nullptr);
        if (st->hTestEdit && IsWindowVisible(hwnd)) {
            SetFocus(st->hTestEdit);
        }
        return 0;
    }

    case kWmVieLotusUpdateCheckDone: {
        std::unique_ptr<AsyncUpdateCheckResult> res(reinterpret_cast<AsyncUpdateCheckResult *>(lParam));
        if (st && res) {
            if (res->ok) {
                st->updateManifest = res->manifest;
                st->updateErrorMsg.clear();
                st->updateStatus = res->updateAvailable
                    ? vielotus_win_updater::WinUpdateStatus::UpdateAvailable
                    : vielotus_win_updater::WinUpdateStatus::UpToDate;
            } else {
                st->updateStatus = vielotus_win_updater::WinUpdateStatus::Error;
                st->updateErrorMsg = vielotus_win_updater::Utf8ToWideString(res->error);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_CTLCOLOREDIT: {
        if (st && st->hEditBgBrush && reinterpret_cast<HWND>(lParam) == st->hTestEdit) {
            HDC hdcEdit = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdcEdit, st->isDark ? RGB(245, 245, 247) : RGB(28, 28, 30));
            SetBkColor(hdcEdit, st->isDark ? RGB(35, 35, 46) : RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(st->hEditBgBrush);
        }
        break;
    }

    case kWmVieLotusActivateProfiles: {
        if (st) {
            SyncSettingsWithSystemInputMethod(
                hwnd,
                st,
                vielotus_tsf_guard::SettingsSyncTrigger::PeriodicOrWindowEvent,
                false,
                true
            );
            if (IsWindowVisible(hwnd)) {
                RefreshConflictSummaryThrottled(st, false);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->onActivateProfiles) st->onActivateProfiles(false);
            if (st->hTestEdit && st->selectedTab == 0 && IsWindowVisible(hwnd)) {
                SetFocus(st->hTestEdit);
            }
        }
        return 0;
    }

    case kWmVieLotusShowSettings: {
        BringSettingsWindowToFront(hwnd);
        if (st) {
            SyncSettingsWithSystemInputMethod(
                hwnd,
                st,
                vielotus_tsf_guard::SettingsSyncTrigger::PeriodicOrWindowEvent,
                false,
                true
            );
            RefreshConflictSummaryThrottled(st, false);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit && st->selectedTab == 0) {
                SetFocus(st->hTestEdit);
            }
        }
        return 0;
    }

    case kWmVieLotusSyncPrefs: {
        if (st) {
            const uint32_t hint = static_cast<uint32_t>(wParam);
            if (hint == vielotus_tsf_guard::kSettingsSyncHintTipTelex) {
                SyncSettingsWithSystemInputMethod(
                    hwnd, st, vielotus_tsf_guard::SettingsSyncTrigger::TipCrossProcessHint, false, false
                );
            } else if (hint == vielotus_tsf_guard::kSettingsSyncHintTipVni) {
                SyncSettingsWithSystemInputMethod(
                    hwnd, st, vielotus_tsf_guard::SettingsSyncTrigger::TipCrossProcessHint, true, false
                );
            } else if (hint == vielotus_tsf_guard::kSettingsSyncHintTsfTelex) {
                SyncSettingsWithSystemInputMethod(
                    hwnd, st, vielotus_tsf_guard::SettingsSyncTrigger::TsfProfileNotifySink, false, false
                );
            } else if (hint == vielotus_tsf_guard::kSettingsSyncHintTsfVni) {
                SyncSettingsWithSystemInputMethod(
                    hwnd, st, vielotus_tsf_guard::SettingsSyncTrigger::TsfProfileNotifySink, true, false
                );
            } else {
                SyncSettingsWithSystemInputMethod(
                    hwnd, st, vielotus_tsf_guard::SettingsSyncTrigger::PeriodicOrWindowEvent, false, true
                );
            }
        }
        return 0;
    }

    case WM_TIMER: {
        if (wParam == kTimerIdSyncPrefs && st && IsWindowVisible(hwnd) && !IsIconic(hwnd)) {
            SyncSettingsWithSystemInputMethod(
                hwnd,
                st,
                vielotus_tsf_guard::SettingsSyncTrigger::PeriodicOrWindowEvent,
                false,
                true
            );
            return 0;
        }
        break;
    }

    case kWmVieLotusQuitTray: {
        DestroyWindow(hwnd);
        return 0;
    }

    case WM_ACTIVATE:
    case WM_INPUTLANGCHANGE:
    case WM_SETTINGCHANGE: {
        if (st) {
            bool oldDark = st->isDark;
            std::wstring oldConflicts = st->conflictImeSummary;
            SyncSettingsWithSystemInputMethod(
                hwnd,
                st,
                vielotus_tsf_guard::SettingsSyncTrigger::PeriodicOrWindowEvent,
                false,
                true
            );
            if (msg == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && IsWindowVisible(hwnd)) {
                RefreshConflictSummaryThrottled(st, false);
            }
            st->isDark = IsWindowsDarkMode();
            if (st->isDark != oldDark) {
                if (st->hEditBgBrush) DeleteObject(st->hEditBgBrush);
                st->hEditBgBrush = CreateSolidBrush(st->isDark ? RGB(30, 36, 34) : RGB(255, 255, 255));
                BOOL darkTitle = st->isDark ? TRUE : FALSE;
                DwmSetWindowAttribute(hwnd, 20, &darkTitle, sizeof(darkTitle));
            }
            if (st->isDark != oldDark || st->conflictImeSummary != oldConflicts) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RenderBentoSettingsUI(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (!st) break;
        float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) / st->dpiScale;
        float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) / st->dpiScale;
        HitRegion hit = HitTestBentoUI(st, xDip, yDip);
        if (hit != st->hoveredRegion) {
            st->hoveredRegion = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SETCURSOR: {
        if (st && LOWORD(lParam) == HTCLIENT && st->hoveredRegion != HitRegion::None) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); // IDC_HAND
            return TRUE;
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        if (!st) break;
        float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) / st->dpiScale;
        float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) / st->dpiScale;
        HitRegion hit = HitTestBentoUI(st, xDip, yDip);

        switch (hit) {
        case HitRegion::TabSettings:
            if (st->selectedTab != 0) {
                st->selectedTab = 0;
                if (st->hTestEdit) ShowWindow(st->hTestEdit, SW_SHOW);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case HitRegion::TabAbout:
            if (st->selectedTab != 1) {
                st->selectedTab = 1;
                if (st->hTestEdit) ShowWindow(st->hTestEdit, SW_HIDE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case HitRegion::BtnCheckUpdate:
            if (vielotus_tsf_guard::ShouldUseInAppSelfUpdaterOnWindows(st->isMsixPackage)) {
                ShowVieLotusUpdateDialog(ResolveSettingsInstance(nullptr), hwnd, st);
            } else {
                OpenMicrosoftStorePage(hwnd);
            }
            break;
        case HitRegion::BadgeImeConflict: {
            if (RunConflictResolutionPrompt(hwnd, st->prefs.uiLanguage, true)) {
                if (st->onActivateProfiles) st->onActivateProfiles(true);
            }
            RefreshConflictSummaryThrottled(st, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) SetFocus(st->hTestEdit);
            break;
        }
        case HitRegion::BtnTypingAdvanced:
            ShowTypingAdvancedMenu(hwnd, st->prefs);
            RefreshConflictSummaryThrottled(st, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) SetFocus(st->hTestEdit);
            break;
        case HitRegion::CardTelex:
            st->prefs.isVni = false;
            SaveVieLotusPrefs(st->prefs, true);
            st->lastImRevision = LoadInputMethodRevision();
            if (st->onActivateProfiles && !IsSenBoardTsfProfileActive()) st->onActivateProfiles(true);
            st->hasLastObservedTsf = IsSenBoardTsfProfileActive();
            st->lastObservedTsfIsVni = false;
            UpdateTestEditCueBanner(st);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) SetFocus(hwnd);
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::CardVni:
            st->prefs.isVni = true;
            SaveVieLotusPrefs(st->prefs, true);
            st->lastImRevision = LoadInputMethodRevision();
            if (st->onActivateProfiles && !IsSenBoardTsfProfileActive()) st->onActivateProfiles(true);
            st->hasLastObservedTsf = IsSenBoardTsfProfileActive();
            st->lastObservedTsfIsVni = true;
            UpdateTestEditCueBanner(st);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) SetFocus(hwnd);
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::BarSenFlex:
            st->prefs.senFlex = !st->prefs.senFlex;
            SaveVieLotusPrefs(st->prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case HitRegion::TileMacroToggle:
            st->prefs.macroEnabled = !st->prefs.macroEnabled;
            SaveVieLotusPrefs(st->prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case HitRegion::BtnMacroManage:
            ShowMacroManageMenu(hwnd, st->prefs);
            break;
        case HitRegion::TileDevMode:
            st->prefs.developerMode = !st->prefs.developerMode;
            SaveVieLotusPrefs(st->prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case HitRegion::ChipQuickTelex:
            if (!vielotus_tsf_guard::ShouldShowVietnameseQuickConsonantsTile(NormalizeTypingLanguage(st->prefs.typingLanguage))) {
                break;
            }
            st->prefs.quickTelex = !st->prefs.quickTelex;
            SaveVieLotusPrefs(st->prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case HitRegion::ChipRelaxedCoda:
            if (!vielotus_tsf_guard::ShouldShowVietnameseQuickConsonantsTile(NormalizeTypingLanguage(st->prefs.typingLanguage))) {
                break;
            }
            st->prefs.relaxedCoda = !st->prefs.relaxedCoda;
            SaveVieLotusPrefs(st->prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case HitRegion::TileStartWithWindows:
            st->prefs.startWithWindows = !st->prefs.startWithWindows;
            SaveVieLotusPrefs(st->prefs, true);
            if (st->prefs.startWithWindows) {
                SyncStartWithWindowsRegistry(false);
                if (st->onActivateProfiles) st->onActivateProfiles(true);
            } else {
                DisableStartWithWindowsTsfAutostart();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case HitRegion::TileSmartBilingual:
            st->prefs.smartBilingual = !st->prefs.smartBilingual;
            SaveVieLotusPrefs(st->prefs, true);
            st->lastImRevision = LoadInputMethodRevision();
            UpdateTestEditCueBanner(st);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) SetFocus(hwnd);
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::TileHideUnderline:
            st->prefs.hideUnderline = !st->prefs.hideUnderline;
            SaveVieLotusPrefs(st->prefs, true);
            st->lastImRevision = LoadInputMethodRevision();
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) SetFocus(hwnd);
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::TileToggleHotkey: {
            if (HMENU hMenu = CreatePopupMenu()) {
                const auto uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
                const uint32_t curMode = NormalizeToggleHotkeyMode(st->prefs.toggleHotkeyMode);
                const struct { uint32_t mode; UINT cmdId; const wchar_t *label; } opts[] = {
                    { 0u, 300u, L"Ctrl+Space" },
                    { 2u, 302u, L"Ctrl+Shift+L" },
                    { 3u, 303u, L"Alt+Shift+Space" },
                    { 4u, 304u, L"Ctrl+Shift+Space" },
                    { 1u, 301u, win_l10n::StrToggleHotkeyOff(uiLang) },
                };
                for (const auto &opt : opts) {
                    AppendMenuW(
                        hMenu,
                        MF_STRING | (curMode == opt.mode ? (MF_CHECKED | MFT_RADIOCHECK) : MF_UNCHECKED),
                        opt.cmdId,
                        opt.label
                    );
                }
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(
                    hMenu,
                    MF_STRING | MF_GRAYED | MF_DISABLED,
                    0,
                    win_l10n::TrKey(
                        uiLang,
                        L"Win+Space: \u0111\u1ED5i b\u00E0n ph\u00EDm Windows \u2022 IDE d\u00F9ng Ctrl+Shift+L",
                        L"Win+Space: Windows keyboard \u2022 Use Ctrl+Shift+L in IDEs"
                    )
                );
                POINT ptScreen{ static_cast<LONG>(358.0f * st->dpiScale), static_cast<LONG>(392.0f * st->dpiScale) };
                ClientToScreen(hwnd, &ptScreen);
                const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(uiLang) ? TPM_LAYOUTRTL : 0u;
                UINT cmd = static_cast<UINT>(TrackPopupMenuEx(hMenu, TPM_NONOTIFY | TPM_RETURNCMD | rtlMenuFlag, ptScreen.x, ptScreen.y, hwnd, nullptr));
                DestroyMenu(hMenu);
                if (cmd >= 300u && cmd <= 304u) {
                    const uint32_t nextMode = cmd - 300u;
                    if (nextMode != st->prefs.toggleHotkeyMode) {
                        st->prefs.toggleHotkeyMode = nextMode;
                        SaveVieLotusPrefs(st->prefs, true);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            }
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) SetFocus(hwnd);
                SetFocus(st->hTestEdit);
            }
            break;
        }
        case HitRegion::TilePerAppLanguage:
            st->prefs.perAppLanguageMemory = !st->prefs.perAppLanguageMemory;
            SaveVieLotusPrefs(st->prefs, true);
            InvalidateRect(hwnd, nullptr, FALSE);
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) SetFocus(hwnd);
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::PillActiveLanguage: {
            if (HMENU hMenu = CreatePopupMenu()) {
                const uint32_t activeLang = NormalizeTypingLanguage(st->prefs.typingLanguage);
                const uint32_t mask = NormalizeEnabledLanguagesMask(st->prefs.enabledLanguagesMask) | (1u << activeLang);
                for (uint32_t i = 0u; i < 8u; ++i) {
                    if ((mask & (1u << i)) == 0u) continue;
                    AppendMenuW(
                        hMenu,
                        MF_STRING | (i == activeLang ? (MF_CHECKED | MFT_RADIOCHECK) : MF_UNCHECKED),
                        100u + i,
                        win_l10n::TypingLanguageNativeName(i)
                    );
                }
                POINT ptScreen{ static_cast<LONG>(32.0f * st->dpiScale), static_cast<LONG>(107.0f * st->dpiScale) };
                ClientToScreen(hwnd, &ptScreen);
                const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(win_l10n::ResolveUiLanguage(st->prefs.uiLanguage)) ? TPM_LAYOUTRTL : 0u;
                UINT cmd = static_cast<UINT>(TrackPopupMenuEx(hMenu, TPM_NONOTIFY | TPM_RETURNCMD | rtlMenuFlag, ptScreen.x, ptScreen.y, hwnd, nullptr));
                DestroyMenu(hMenu);
                if (cmd >= 100u && cmd <= 107u) {
                    st->prefs.typingLanguage = cmd - 100u;
                    st->prefs.vietnameseEnabled = (st->prefs.typingLanguage == 0u);
                    st->prefs.enabledLanguagesMask = mask | (1u << st->prefs.typingLanguage);
                    if (!vielotus_tsf_guard::ShouldShowVietnameseQuickConsonantsTile(st->prefs.typingLanguage) &&
                        (st->hoveredRegion == HitRegion::ChipQuickTelex || st->hoveredRegion == HitRegion::ChipRelaxedCoda)) {
                        st->hoveredRegion = HitRegion::None;
                    }
                    SaveVieLotusPrefs(st->prefs, true);
                    st->lastImRevision = LoadInputMethodRevision();
                    if (st->onActivateProfiles && !IsSenBoardTsfProfileActive()) st->onActivateProfiles(true);
                    UpdateTestEditCueBanner(st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) {
                    SetFocus(hwnd);
                }
                SetFocus(st->hTestEdit);
            }
            break;
        }
        case HitRegion::BtnManageLanguages: {
            if (HMENU hMenu = CreatePopupMenu()) {
                const uint32_t activeLang = NormalizeTypingLanguage(st->prefs.typingLanguage);
                const uint32_t mask = NormalizeEnabledLanguagesMask(st->prefs.enabledLanguagesMask) | (1u << activeLang);
                for (uint32_t i = 0u; i < 8u; ++i) {
                    AppendMenuW(
                        hMenu,
                        MF_STRING | ((mask & (1u << i)) != 0u ? MF_CHECKED : MF_UNCHECKED),
                        200u + i,
                        win_l10n::TypingLanguageNativeName(i)
                    );
                }
                POINT ptScreen{ static_cast<LONG>(534.0f * st->dpiScale), static_cast<LONG>(107.0f * st->dpiScale) };
                ClientToScreen(hwnd, &ptScreen);
                const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(win_l10n::ResolveUiLanguage(st->prefs.uiLanguage)) ? TPM_LAYOUTRTL : 0u;
                UINT cmd = static_cast<UINT>(TrackPopupMenuEx(hMenu, TPM_NONOTIFY | TPM_RETURNCMD | rtlMenuFlag, ptScreen.x, ptScreen.y, hwnd, nullptr));
                DestroyMenu(hMenu);
                if (cmd >= 200u && cmd <= 207u) {
                    const uint32_t bit = (1u << (cmd - 200u));
                    uint32_t nextMask = (mask & bit) ? (mask & ~bit) : (mask | bit);
                    if (nextMask != 0u) {
                        st->prefs.enabledLanguagesMask = nextMask;
                        if ((nextMask & (1u << st->prefs.typingLanguage)) == 0u) {
                            st->prefs.typingLanguage = CycleNextEnabledLanguage(st->prefs.typingLanguage, nextMask);
                            st->prefs.vietnameseEnabled = (st->prefs.typingLanguage == 0u);
                        }
                        SaveVieLotusPrefs(st->prefs, true);
                        st->lastImRevision = LoadInputMethodRevision();
                        UpdateTestEditCueBanner(st);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            }
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) {
                    SetFocus(hwnd);
                }
                SetFocus(st->hTestEdit);
            }
            break;
        }
        case HitRegion::BtnClipboardConvert: {
            const uint32_t activeLang = NormalizeTypingLanguage(st->prefs.typingLanguage);
            const uint32_t clipMask = vielotus_win::WindowsNativeEngine::supportedClipboardModes(
                static_cast<vielotus_win::TypingLanguage>(activeLang)
            );
            if (clipMask != 0u) {
                if (HMENU hMenu = CreatePopupMenu()) {
                    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
                    bool hasUniGroup = false;
                    auto addClip = [&](uint32_t bit, UINT cmdId, const wchar_t *label) {
                        if ((clipMask & (1u << bit)) != 0u) {
                            AppendMenuW(hMenu, MF_STRING, cmdId, label);
                            return true;
                        }
                        return false;
                    };
                    hasUniGroup |= addClip(0u, 301u, win_l10n::StrClipboardNfdMenu(uiLang));
                    hasUniGroup |= addClip(3u, 304u, win_l10n::StrClipboardStripDiacriticsMenu(uiLang));
                    hasUniGroup |= addClip(4u, 305u, win_l10n::StrClipboardUppercaseMenu(uiLang));
                    hasUniGroup |= addClip(5u, 306u, win_l10n::StrClipboardLowercaseMenu(uiLang));
                    hasUniGroup |= addClip(6u, 307u, win_l10n::StrClipboardTitleCaseMenu(uiLang));
                    const uint32_t legacyMask = (1u << 1) | (1u << 2) | (1u << 7) | (1u << 8);
                    if ((clipMask & legacyMask) != 0u) {
                        if (hasUniGroup) AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                        addClip(1u, 302u, win_l10n::StrClipboardTcvn3Menu(uiLang));
                        addClip(2u, 303u, win_l10n::StrClipboardVniMenu(uiLang));
                        addClip(7u, 308u, win_l10n::StrClipboardToTcvn3Menu(uiLang));
                        addClip(8u, 309u, win_l10n::StrClipboardToVniMenu(uiLang));
                    }
                    POINT ptScreen{ static_cast<LONG>(408.0f * st->dpiScale), static_cast<LONG>(107.0f * st->dpiScale) };
                    ClientToScreen(hwnd, &ptScreen);
                    const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(uiLang) ? TPM_LAYOUTRTL : 0u;
                    UINT cmd = static_cast<UINT>(TrackPopupMenuEx(hMenu, TPM_NONOTIFY | TPM_RETURNCMD | rtlMenuFlag, ptScreen.x, ptScreen.y, hwnd, nullptr));
                    DestroyMenu(hMenu);
                    if (cmd >= 301u && cmd <= 309u) {
                        ConvertWindowsClipboardCharset(hwnd, cmd - 301u, activeLang);
                    }
                }
            }
            if (st->hTestEdit) SetFocus(st->hTestEdit);
            break;
        }
        case HitRegion::CardGlobalLatinMode:
            if (NormalizeTypingLanguage(st->prefs.typingLanguage) != 6u) {
                st->prefs.latinAutoAccent = !st->prefs.latinAutoAccent;
                SaveVieLotusPrefs(st->prefs, true);
                st->lastImRevision = LoadInputMethodRevision();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (st->hTestEdit) {
                if (GetFocus() == st->hTestEdit) {
                    SetFocus(hwnd);
                }
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::BtnClearTestEdit:
            if (st->hTestEdit) {
                SetWindowTextW(st->hTestEdit, L"");
                SetFocus(st->hTestEdit);
            }
            break;
        case HitRegion::RowWebsite:
            ShellExecuteW(hwnd, L"open", L"https://senboard.app", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case HitRegion::FooterLanguage: {
            if (HMENU hLangMenu = CreatePopupMenu()) {
                const win_l10n::UiLang resolved = win_l10n::ResolveUiLanguage(st->prefs.uiLanguage);
                const uint32_t cur = win_l10n::NormalizeUiLanguagePref(st->prefs.uiLanguage);
                for (uint32_t opt = 0u; opt <= win_l10n::kMaxUiLanguagePref; ++opt) {
                    AppendMenuW(
                        hLangMenu,
                        MF_STRING | (cur == opt ? (MF_CHECKED | MFT_RADIOCHECK) : MF_UNCHECKED),
                        opt + 1u,
                        win_l10n::LanguageOptionTitle(opt, resolved)
                    );
                }
                POINT ptScreen{
                    static_cast<LONG>(500.0f * st->dpiScale),
                    static_cast<LONG>(462.0f * st->dpiScale)
                };
                ClientToScreen(hwnd, &ptScreen);
                const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(resolved) ? TPM_LAYOUTRTL : 0u;
                UINT cmd = static_cast<UINT>(TrackPopupMenuEx(
                    hLangMenu,
                    TPM_NONOTIFY | TPM_RETURNCMD | TPM_CENTERALIGN | TPM_BOTTOMALIGN | rtlMenuFlag,
                    ptScreen.x, ptScreen.y, hwnd, nullptr
                ));
                DestroyMenu(hLangMenu);
                if (cmd >= 1u && cmd <= (win_l10n::kMaxUiLanguagePref + 1u)) {
                    st->prefs.uiLanguage = cmd - 1u;
                    SaveVieLotusPrefs(st->prefs, true);
                    SyncMainSettingsRtlAndTitle(hwnd, st);
                    UpdateTestEditCueBanner(st);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            break;
        }
        case HitRegion::RowFeedback:
        case HitRegion::FooterFeedback:
            ShowVieLotusFeedbackDialog(ResolveSettingsInstance(nullptr), hwnd, st->prefs);
            break;
        default:
            break;
        }
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, kTimerIdSyncPrefs);
        if (st) {
            if (st->updateCancel) st->updateCancel->store(true);
            StopSettingsProfileNotifySink(st);
            StopSettingsWakePipeServer(st);
            delete st->pAppIcon;
            if (st->hWndIconBig) DestroyIcon(st->hWndIconBig);
            if (st->hWndIconSmall) DestroyIcon(st->hWndIconSmall);
            if (st->hEditFont) DeleteObject(st->hEditFont);
            if (st->hEditBgBrush) DeleteObject(st->hEditBgBrush);
            delete st;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
    } catch (...) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace

bool ConvertWindowsClipboardCharset(HWND hwndOwner, uint32_t charsetMode, uint32_t typingLanguage) {
    const auto lang = static_cast<vielotus_win::TypingLanguage>(NormalizeTypingLanguage(typingLanguage));
    const auto mode = static_cast<vielotus_win::ClipboardCharsetMode>(charsetMode);
    if ((vielotus_win::WindowsNativeEngine::supportedClipboardModes(lang) & (1u << charsetMode)) == 0u) {
        return false;
    }
    if (!OpenClipboard(hwndOwner)) return false;
    bool changed = false;
    try {
        HANDLE hData = GetClipboardData(CF_UNICODETEXT);
        if (hData) {
            const WCHAR *pWide = static_cast<const WCHAR *>(GlobalLock(hData));
            if (pWide) {
                const SIZE_T maxUnits = GlobalSize(hData) / sizeof(WCHAR);
                size_t wideLen = 0u;
                while (wideLen < maxUnits && pWide[wideLen] != L'\0') {
                    ++wideLen;
                    if (wideLen > vielotus_tsf_guard::kMaxClipboardConvertWideChars) {
                        break;
                    }
                }
                std::string utf8In;
                if (vielotus_tsf_guard::IsClipboardConvertSizeSafe(wideLen)) {
                    const int wideLenInt = static_cast<int>(wideLen);
                    int needed = WideCharToMultiByte(CP_UTF8, 0, pWide, wideLenInt, nullptr, 0, nullptr, nullptr);
                    if (needed > 0) {
                        utf8In.resize(static_cast<size_t>(needed));
                        WideCharToMultiByte(CP_UTF8, 0, pWide, wideLenInt, &utf8In[0], needed, nullptr, nullptr);
                    }
                }
                GlobalUnlock(hData);
                if (!utf8In.empty()) {
                    std::vector<char> outBuf(utf8In.size() * 4u + 64u, '\0');
                    int32_t outLen = 0;
                    if (vielotus_win::WindowsNativeEngine::convertClipboardUtf8(
                            utf8In.c_str(), mode, lang, outBuf.data(), static_cast<int32_t>(outBuf.size()), &outLen) &&
                        outLen > 0) {
                        int wideOutLen = MultiByteToWideChar(CP_UTF8, 0, outBuf.data(), outLen, nullptr, 0);
                        if (wideOutLen > 0) {
                            HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(wideOutLen + 1) * sizeof(WCHAR));
                            if (hMem) {
                                WCHAR *pDst = static_cast<WCHAR *>(GlobalLock(hMem));
                                if (pDst) {
                                    MultiByteToWideChar(CP_UTF8, 0, outBuf.data(), outLen, pDst, wideOutLen);
                                    pDst[wideOutLen] = L'\0';
                                    GlobalUnlock(hMem);
                                    EmptyClipboard();
                                    if (SetClipboardData(CF_UNICODETEXT, hMem)) {
                                        changed = true;
                                    } else {
                                        GlobalFree(hMem);
                                    }
                                } else {
                                    GlobalFree(hMem);
                                }
                            }
                        }
                    }
                }
            }
        }
    } catch (...) {
        changed = false;
    }
    CloseClipboard();
    return changed;
}

bool RunConflictResolutionPrompt(
    HWND hwnd,
    uint32_t uiLanguage,
    bool silentWhenClean,
    std::wstring *outLogLine
) {
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(uiLanguage);
    const UINT rtlMsgFlags = MsgBoxRtlFlags(uiLang);
    const wchar_t *msgTitle = win_l10n::TrKey(
        uiLang,
        L"SenBoard \u2014 Tr\u00E1nh xung \u0111\u1ED9t b\u1ED9 g\u00F5",
        L"SenBoard \u2014 Resolve IME Conflict"
    );

    auto conflicts = vielotus_win_installer::DetectConflictingHookImes();
    auto startupEntries = vielotus_win_installer::DetectConflictingStartupEntries();
    const std::wstring startupNames = vielotus_win_installer::FormatConflictingStartupNames(startupEntries);

    if (conflicts.empty()) {
        if (!silentWhenClean) {
            if (!startupNames.empty()) {
                std::wstring info = win_l10n::ReplacePlaceholders(
                    win_l10n::TrKey(
                        uiLang,
                        L"Hi\u1EC7n kh\u00F4ng c\u00F3 b\u1ED9 g\u00F5 xung \u0111\u1ED9t n\u00E0o \u0111ang ch\u1EA1y.\n\nL\u01B0u \u00FD: {0} \u0111ang \u0111\u01B0\u1EE3c \u0111\u1EB7t t\u1EF1 kh\u1EDFi \u0111\u1ED9ng c\u00F9ng Windows. B\u1EA1n c\u00F3 th\u1EC3 t\u1EAFt trong Task Manager \u2192 Startup apps n\u1EBFu ch\u1EC9 mu\u1ED1n d\u00F9ng SenBoard.",
                        L"No competing IME is currently running.\n\nNote: {0} is registered to start with Windows. You can disable it in Task Manager \u2192 Startup apps if you want to use only SenBoard."
                    ),
                    startupNames
                );
                MessageBoxW(hwnd, info.c_str(), msgTitle, MB_OK | MB_ICONINFORMATION | rtlMsgFlags);
            } else {
                MessageBoxW(
                    hwnd,
                    win_l10n::TrKey(
                        uiLang,
                        L"Kh\u00F4ng ph\u00E1t hi\u1EC7n b\u1ED9 g\u00F5 xung \u0111\u1ED9t n\u00E0o \u0111ang ch\u1EA1y.",
                        L"No competing hook-based IME is currently running."
                    ),
                    msgTitle,
                    MB_OK | MB_ICONINFORMATION | rtlMsgFlags
                );
            }
        }
        return false;
    }

    const std::wstring names = vielotus_win_installer::FormatConflictingImeNames(conflicts);
    if (outLogLine) {
        *outLogLine = L"[!] Ph\u00E1t hi\u1EC7n b\u1ED9 g\u00F5 kh\u00E1c (" + names +
                      L") \u0111ang ch\u1EA1y n\u1EC1n c\u00F3 th\u1EC3 g\u00E2y xung \u0111\u1ED9t ph\u00EDm v\u1EDBi SenBoard.\r\n";
    }

    std::wstring prompt = win_l10n::ReplacePlaceholders(
        win_l10n::TrKey(
            uiLang,
            L"Ph\u00E1t hi\u1EC7n b\u1ED9 g\u00F5 kh\u00E1c ({0}) \u0111ang ch\u1EA1y n\u1EC1n. Hai b\u1ED9 g\u00F5 b\u1EADt c\u00F9ng l\u00FAc c\u00F3 th\u1EC3 g\u00E2y l\u1EB7p ch\u1EEF ho\u1EB7c m\u1EA5t d\u1EA5u.\n\nB\u1EA1n c\u00F3 mu\u1ED1n \u0111\u00F3ng {1} an to\u00E0n ngay b\u00E2y gi\u1EDD kh\u00F4ng?",
            L"Another IME ({0}) is running in the background. Running two Vietnamese IMEs together may cause doubled characters or dropped diacritics.\n\nClose {1} safely now?"
        ),
        names,
        names
    );
    if (vielotus_win_installer::IsAnyConflictingImeElevated(conflicts) &&
        !vielotus_win_installer::IsProcessElevated()) {
        prompt += win_l10n::TrKey(
            uiLang,
            L"\n\n(L\u01B0u \u00FD: ti\u1EBFn tr\u00ECnh n\u00E0y \u0111ang ch\u1EA1y quy\u1EC1n Administrator n\u00EAn c\u00F3 th\u1EC3 c\u1EA7n x\u00E1c nh\u1EADn UAC.)",
            L"\n\n(Note: this process is running as Administrator and may require UAC confirmation.)"
        );
    }
    if (!startupNames.empty()) {
        prompt += win_l10n::ReplacePlaceholders(
            win_l10n::TrKey(
                uiLang,
                L"\n\nM\u1EB9o: {0} c\u0169ng \u0111ang t\u1EF1 kh\u1EDFi \u0111\u1ED9ng c\u00F9ng Windows (t\u1EAFt trong Task Manager \u2192 Startup apps n\u1EBFu mu\u1ED1n).",
                L"\n\nTip: {0} is also set to start with Windows (disable in Task Manager \u2192 Startup apps if desired)."
            ),
            startupNames
        );
    }

    if (MessageBoxW(hwnd, prompt.c_str(), msgTitle, MB_YESNO | MB_ICONWARNING | rtlMsgFlags) != IDYES) {
        return false;
    }

    auto res = vielotus_win_installer::CloseConflictingHookImesDetailed(conflicts);
    if (!res.allClosed && res.anyElevatedRemaining && !vielotus_win_installer::IsProcessElevated()) {
        const std::wstring remNames = vielotus_win_installer::FormatConflictingImeNames(res.remaining);
        std::wstring elevPrompt = win_l10n::ReplacePlaceholders(
            win_l10n::TrKey(
                uiLang,
                L"{0} \u0111ang ch\u1EA1y v\u1EDBi quy\u1EC1n Administrator n\u00EAn Windows ch\u1EB7n l\u1EC7nh \u0111\u00F3ng th\u00F4ng th\u01B0\u1EDDng.\n\nC\u1EA5p quy\u1EC1n Administrator (UAC) \u0111\u1EC3 g\u1EEDi y\u00EAu c\u1EA7u \u0111\u00F3ng {1} an to\u00E0n?",
                L"{0} is running as Administrator, so Windows blocked the standard close request.\n\nGrant Administrator permission (UAC) to send a safe close request to {1}?"
            ),
            remNames,
            remNames
        );
        if (MessageBoxW(hwnd, elevPrompt.c_str(), msgTitle, MB_YESNO | MB_ICONWARNING | rtlMsgFlags) == IDYES) {
            WCHAR selfExe[MAX_PATH] = {};
            if (GetModuleFileNameW(nullptr, selfExe, MAX_PATH) > 0) {
                SHELLEXECUTEINFOW sei{};
                sei.cbSize = sizeof(sei);
                sei.fMask = SEE_MASK_NOCLOSEPROCESS;
                sei.lpVerb = L"runas";
                sei.lpFile = selfExe;
                sei.lpParameters = L"--close-conflicts-elevated";
                sei.nShow = SW_HIDE;
                if (ShellExecuteExW(&sei) && sei.hProcess) {
                    WaitForSingleObject(sei.hProcess, 15000);
                    CloseHandle(sei.hProcess);
                }
            }
            res.remaining = vielotus_win_installer::DetectConflictingHookImes();
            res.allClosed = res.remaining.empty();
            res.anyElevatedRemaining = vielotus_win_installer::IsAnyConflictingImeElevated(res.remaining);
        }
    }

    if (res.allClosed) {
        if (outLogLine) {
            *outLogLine += L"    \u2713 \u0110\u00E3 \u0111\u00F3ng " + names + L" an to\u00E0n.\r\n";
        }
        return true;
    }

    const std::wstring remNames = vielotus_win_installer::FormatConflictingImeNames(res.remaining);
    if (outLogLine) {
        *outLogLine += L"    [!] Vui l\u00F2ng tho\u00E1t " + remNames +
                       L" t\u1EEB khay h\u1EC7 th\u1ED1ng (System Tray) \u0111\u1EC3 tr\u00E1nh xung \u0111\u1ED9t.\r\n";
    }
    std::wstring info = win_l10n::ReplacePlaceholders(
        win_l10n::TrKey(
            uiLang,
            L"Kh\u00F4ng th\u1EC3 t\u1EF1 \u0111\u1ED9ng \u0111\u00F3ng {0}. Vui l\u00F2ng nh\u1EA5p chu\u1ED9t ph\u1EA3i v\u00E0o bi\u1EC3u t\u01B0\u1EE3ng {1} \u1EDF khay h\u1EC7 th\u1ED1ng (System Tray) v\u00E0 ch\u1ECDn Tho\u00E1t.",
            L"Could not close {0} automatically. Please right-click the {1} icon in the System Tray and choose Exit."
        ),
        remNames,
        remNames
    );
    MessageBoxW(hwnd, info.c_str(), msgTitle, MB_OK | MB_ICONINFORMATION | rtlMsgFlags);
    return true;
}

void SyncStartWithWindowsRegistry(bool enable) {
    (void)enable;
    HKEY hRun = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            c_szRunSubKey,
            0,
            KEY_SET_VALUE,
            &hRun
        ) != ERROR_SUCCESS || !hRun) {
        return;
    }
    // Zero-background-process UX: always remove any legacy HKCU\...\Run\VieLotusIM startup entry.
    RegDeleteValueW(hRun, c_szRunValueName);
    RegCloseKey(hRun);
}

void BringSettingsWindowToFront(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    HWND hFg = GetForegroundWindow();
    const DWORD curTid = GetCurrentThreadId();
    const DWORD fgTid = (hFg && IsWindow(hFg)) ? GetWindowThreadProcessId(hFg, nullptr) : 0;
    const bool attached = (fgTid != 0 && fgTid != curTid) ? (AttachThreadInput(fgTid, curTid, TRUE) != FALSE) : false;

    ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOWNORMAL);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);

    if (attached) {
        AttachThreadInput(fgTid, curTid, FALSE);
    }
}

bool WakeExistingSettingsWindow() {
    HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
    if (!hExisting || !IsWindow(hExisting)) {
        return false;
    }
    DWORD targetPid = 0;
    if (GetWindowThreadProcessId(hExisting, &targetPid) != 0 && targetPid != 0) {
        AllowSetForegroundWindow(targetPid);
    }
    return (PostMessageW(hExisting, kWmVieLotusShowSettings, 0, 0) != FALSE);
}

void ShowVieLotusFeedbackDialog(HINSTANCE hInstance, HWND hwndParent, const VieLotusWindowsPrefs &prefs) {
    if (hInstance) {
        g_settingsInst = hInstance;
    }
    HINSTANCE appInst = ResolveSettingsInstance(hInstance);

    HWND hExisting = FindWindowW(kFeedbackWndClassName, nullptr);
    if (hExisting && IsWindow(hExisting)) {
        BringSettingsWindowToFront(hExisting);
        return;
    }

    WNDCLASSEXW existingWc{};
    existingWc.cbSize = sizeof(existingWc);
    if (!GetClassInfoExW(appInst, kFeedbackWndClassName, &existingWc)) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = VieLotusFeedbackWndProc;
        wc.hInstance = appInst;
        wc.hIcon = LoadEmbeddedAppIcon(32, 32);
        wc.hIconSm = LoadEmbeddedAppIcon(16, 16);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kFeedbackWndClassName;
        RegisterClassExW(&wc);
    }

    HDC hdc = GetDC(nullptr);
    int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (hdc) ReleaseDC(nullptr, hdc);

    int clientW = MulDiv(640, dpiY, 96);
    int clientH = MulDiv(468, dpiY, 96);

    DWORD dwStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_VISIBLE;
    DWORD dwExStyle = WS_EX_DLGMODALFRAME | WS_EX_APPWINDOW;
    RECT rcWnd = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcWnd, dwStyle, FALSE, dwExStyle);

    int wndW = rcWnd.right - rcWnd.left;
    int wndH = rcWnd.bottom - rcWnd.top;
    int posX = (screenW > wndW) ? ((screenW - wndW) / 2) : 120;
    int posY = (screenH > wndH) ? ((screenH - wndH) / 2) : 120;

    FeedbackDialogState fbState{};
    fbState.prefs = prefs;

    if (hwndParent && IsWindow(hwndParent)) {
        EnableWindow(hwndParent, FALSE);
    }

    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(prefs.uiLanguage);
    if (win_l10n::IsRtlUiLanguage(uiLang)) {
        dwExStyle |= WS_EX_LAYOUTRTL;
    }
    HWND hwndFb = CreateWindowExW(
        dwExStyle,
        kFeedbackWndClassName,
        win_l10n::TrKey(
            uiLang,
            L"G\u00F3p \u00FD & B\u00E1o l\u1ED7i \u2014 SenBoard",
            L"Feedback & Bugs \u2014 SenBoard"
        ),
        dwStyle,
        posX, posY, wndW, wndH,
        hwndParent, nullptr, appInst, &fbState
    );
    if (hwndFb) {
        BringSettingsWindowToFront(hwndFb);
        UpdateWindow(hwndFb);

        MSG msg{};
        while (IsWindow(hwndFb) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwndFb, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }

    if (hwndParent && IsWindow(hwndParent)) {
        EnableWindow(hwndParent, TRUE);
        SetForegroundWindow(hwndParent);
    }
}

void ShowVieLotusSettingsDialog(
    HINSTANCE hInstance,
    HWND hwndParent,
    bool startHiddenInTray,
    VieLotusActivateProfilesFn onActivateProfiles
) {
    if (hInstance) {
        g_settingsInst = hInstance;
    }
    if (startHiddenInTray) {
        // Zero-background-process UX: never spawn a hidden tray window.
        SyncStartWithWindowsRegistry(false);
        return;
    }
    HINSTANCE appInst = ResolveSettingsInstance(hInstance);

    HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
    if (hExisting && IsWindow(hExisting)) {
        WakeExistingSettingsWindow();
        return;
    }

    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken = 0;
    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

    HICON hClassIconBig = LoadEmbeddedAppIcon(32, 32);
    HICON hClassIconSm  = LoadEmbeddedAppIcon(16, 16);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = VieLotusSettingsWndProc;
    wc.hInstance = appInst;
    wc.hIcon = hClassIconBig;
    wc.hIconSm = hClassIconSm;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // IDC_ARROW
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kSettingsWndClassName;
    RegisterClassExW(&wc);

    HDC hdc = GetDC(nullptr);
    int dpiY = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (hdc) ReleaseDC(nullptr, hdc);

    int clientW = MulDiv(680, dpiY, 96);
    int clientH = MulDiv(568, dpiY, 96);

    VieLotusWindowsPrefs initPrefs{};
    LoadVieLotusPrefs(initPrefs);
    const win_l10n::UiLang initLang = win_l10n::ResolveUiLanguage(initPrefs.uiLanguage);
    DWORD dwStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_VISIBLE;
    DWORD dwExStyle = WS_EX_APPWINDOW | (win_l10n::IsRtlUiLanguage(initLang) ? static_cast<DWORD>(WS_EX_LAYOUTRTL) : 0u);
    RECT rcWnd = { 0, 0, clientW, clientH };
    AdjustWindowRectEx(&rcWnd, dwStyle, FALSE, dwExStyle);

    int wndW = rcWnd.right - rcWnd.left;
    int wndH = rcWnd.bottom - rcWnd.top;
    RECT rcWork = { 0, 0, screenW, screenH };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0);
    int workW = rcWork.right - rcWork.left;
    int workH = rcWork.bottom - rcWork.top;
    int posX = rcWork.left + ((workW > wndW) ? ((workW - wndW) / 2) : 0);
    int posY = rcWork.top + ((workH > wndH) ? ((workH - wndH) / 2) : 0);
    if (posX < rcWork.left) posX = rcWork.left;
    if (posY < rcWork.top) posY = rcWork.top;

    SettingsDialogInitParams initParams{};
    initParams.onActivateProfiles = onActivateProfiles;

    HWND hwnd = CreateWindowExW(
        dwExStyle,
        kSettingsWndClassName,
        L"SenBoard",
        dwStyle,
        posX, posY, wndW, wndH,
        hwndParent, nullptr, appInst, &initParams
    );
    if (hwnd) {
        BringSettingsWindowToFront(hwnd);
        UpdateWindow(hwnd);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    UnregisterClassW(kSettingsWndClassName, appInst);
    if (hClassIconBig) DestroyIcon(hClassIconBig);
    if (hClassIconSm) DestroyIcon(hClassIconSm);

    if (gdiplusToken) {
        GdiplusShutdown(gdiplusToken);
    }
}
