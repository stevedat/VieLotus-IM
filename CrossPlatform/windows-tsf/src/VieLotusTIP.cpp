// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#include "VieLotusTIP.h"
#include "BrokerContract.h"
#include "EditSession.h"
#include "LangBarButton.h"
#include "Register.h"
#include <shellapi.h>
#include <mutex>
#include <vector>

#define VI_LANGID 0x042A
#define EN_US_LANGID 0x0409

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
#ifndef TF_ES_SYNC
#define TF_ES_SYNC 0x00000001
#endif
#ifndef TF_ES_READ
#define TF_ES_READ 0x00000002
#endif
#ifndef TF_ES_READWRITE
#define TF_ES_READWRITE 0x00000006
#endif
#ifndef TF_ES_ASYNCDONTCARE
#define TF_ES_ASYNCDONTCARE 0x80000000
#endif
#ifndef TF_SD_READONLY
#define TF_SD_READONLY 0x00000001
#endif
#ifndef TF_SS_TRANSITORY
#define TF_SS_TRANSITORY 0x00000004
#endif

namespace {

struct VieLotusCApi {
    HMODULE hModule{nullptr};
    bool isValid{false};

    vielotus_session_t (*create_session)(void){nullptr};
    void (*destroy_session)(vielotus_session_t){nullptr};
    void (*reset_session)(vielotus_session_t){nullptr};
    void (*set_input_method)(vielotus_session_t, vielotus_input_method_t){nullptr};
    void (*set_grammar_profile)(vielotus_session_t, int32_t){nullptr};
    void (*set_smart_bilingual)(vielotus_session_t, bool){nullptr};
    void (*set_modern_orthography)(vielotus_session_t, bool){nullptr};
    void (*set_extended_telex_w)(vielotus_session_t, bool){nullptr};
    int32_t (*feed_char)(vielotus_session_t, uint32_t){nullptr};
    int32_t (*feed_backspace)(vielotus_session_t){nullptr};
    int32_t (*commit_word)(vielotus_session_t){nullptr};
    int32_t (*get_last_backspaces)(vielotus_session_t){nullptr};
    const char *(*get_last_text)(vielotus_session_t){nullptr};
    bool (*is_composing)(vielotus_session_t){nullptr};
    void (*append_context)(vielotus_session_t, const char *){nullptr};
    void (*sync_armed_word)(vielotus_session_t, const char *){nullptr};

    VieLotusCApi() {
#if defined(VIELOTUS_EMBEDDED_ENGINE)
        // Always use the statically embedded WindowsNativeEngine so a stale VieLotusCAPI.dll on disk can never override it.
        return;
#else
        WCHAR dllPath[MAX_PATH] = {0};
        if (GetModuleFileNameW(g_hInst, dllPath, MAX_PATH) == 0) {
            return;
        }
        std::wstring dirPath(dllPath);
        size_t lastSlash = dirPath.find_last_of(L"\\/");
        if (lastSlash != std::wstring::npos) {
            dirPath.resize(lastSlash + 1);
        } else {
            dirPath.clear();
        }
        std::wstring capiPath = dirPath + L"VieLotusCAPI.dll";
        std::wstring swiftCorePath = dirPath + L"swiftCore.dll";

        if (GetFileAttributesW(capiPath.c_str()) == INVALID_FILE_ATTRIBUTES ||
            GetFileAttributesW(swiftCorePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return;
        }

        hModule = LoadLibraryExW(
            capiPath.c_str(),
            nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
        );
        if (!hModule) {
            return;
        }

        create_session = reinterpret_cast<decltype(create_session)>(GetProcAddress(hModule, "vielotus_create_session"));
        destroy_session = reinterpret_cast<decltype(destroy_session)>(GetProcAddress(hModule, "vielotus_destroy_session"));
        reset_session = reinterpret_cast<decltype(reset_session)>(GetProcAddress(hModule, "vielotus_reset_session"));
        set_input_method = reinterpret_cast<decltype(set_input_method)>(GetProcAddress(hModule, "vielotus_set_input_method"));
        set_grammar_profile = reinterpret_cast<decltype(set_grammar_profile)>(GetProcAddress(hModule, "vielotus_set_grammar_profile"));
        set_smart_bilingual = reinterpret_cast<decltype(set_smart_bilingual)>(GetProcAddress(hModule, "vielotus_set_smart_bilingual"));
        set_modern_orthography = reinterpret_cast<decltype(set_modern_orthography)>(GetProcAddress(hModule, "vielotus_set_modern_orthography"));
        set_extended_telex_w = reinterpret_cast<decltype(set_extended_telex_w)>(GetProcAddress(hModule, "vielotus_set_extended_telex_w"));
        feed_char = reinterpret_cast<decltype(feed_char)>(GetProcAddress(hModule, "vielotus_feed_char"));
        feed_backspace = reinterpret_cast<decltype(feed_backspace)>(GetProcAddress(hModule, "vielotus_feed_backspace"));
        commit_word = reinterpret_cast<decltype(commit_word)>(GetProcAddress(hModule, "vielotus_commit_word"));
        get_last_backspaces = reinterpret_cast<decltype(get_last_backspaces)>(GetProcAddress(hModule, "vielotus_get_last_backspaces"));
        get_last_text = reinterpret_cast<decltype(get_last_text)>(GetProcAddress(hModule, "vielotus_get_last_text"));
        is_composing = reinterpret_cast<decltype(is_composing)>(GetProcAddress(hModule, "vielotus_is_composing"));
        append_context = reinterpret_cast<decltype(append_context)>(GetProcAddress(hModule, "vielotus_append_context"));
        sync_armed_word = reinterpret_cast<decltype(sync_armed_word)>(GetProcAddress(hModule, "vielotus_sync_armed_word"));

        isValid = create_session && destroy_session && reset_session &&
                  set_input_method && set_grammar_profile && set_smart_bilingual &&
                  set_modern_orthography && feed_char && feed_backspace &&
                  commit_word && get_last_backspaces && get_last_text && is_composing;
#endif
    }
};

    const VieLotusCApi &GetCApi() {
        static VieLotusCApi s_api;
        return s_api;
    }

    struct TipRefGuard {
        CVieLotusTIP *self;
        explicit TipRefGuard(CVieLotusTIP *p) : self(p) {
            if (self) self->AddRef();
        }
        ~TipRefGuard() {
            if (self) self->Release();
        }
        TipRefGuard(const TipRefGuard &) = delete;
        TipRefGuard &operator=(const TipRefGuard &) = delete;
    };

} // namespace

static std::wstring Utf8ToWide(const char *utf8Str) {
    if (!utf8Str || utf8Str[0] == '\0') return L"";
    int numChars = MultiByteToWideChar(CP_UTF8, 0, utf8Str, -1, nullptr, 0);
    if (numChars <= 0) return L"";
    std::wstring result(numChars - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8Str, -1, &result[0], numChars);
    return result;
}

static std::wstring GetCurrentHostExeLowerName() {
    WCHAR exePath[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) {
        return L"";
    }
    const WCHAR *base = exePath;
    for (const WCHAR *p = exePath; *p; ++p) {
        if (*p == L'\\' || *p == L'/') {
            base = p + 1;
        }
    }
    std::wstring lowerName(base);
    for (WCHAR &ch : lowerName) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<WCHAR>(ch + (L'a' - L'A'));
        }
    }
    return lowerName;
}

static bool IsKnownRemoteDesktopExecutable(const std::wstring &lowerExe) {
    static const LPCWSTR kRemoteExes[] = {
        L"mstsc.exe",
        L"msrdc.exe",
        L"anydesk.exe",
        L"teamviewer.exe",
        L"rustdesk.exe",
        L"vmware-remotemks.exe",
        L"vmware-view.exe",
        L"parsec.exe",
        L"wfica32.exe",
        L"moonlight.exe",
        L"vncviewer.exe",
        L"tvnviewer.exe",
        L"nxplayer.exe",
        L"todesk.exe",
        L"virtualboxvm.exe"
    };
    for (LPCWSTR item : kRemoteExes) {
        if (lowerExe == item) {
            return true;
        }
    }
    return false;
}

static bool IsBareModifierOrToggleKey(WPARAM wParam) {
    switch (wParam) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
    case VK_LWIN:
    case VK_RWIN:
    case VK_CAPITAL:
    case VK_NUMLOCK:
    case VK_SCROLL:
        return true;
    default:
        return false;
    }
}

static bool IsNavigationOrLineBreakKey(WPARAM wParam) {
    if (wParam == VK_RETURN || wParam == VK_TAB || wParam == VK_ESCAPE ||
        wParam == VK_CLEAR || wParam == VK_INSERT || wParam == VK_DELETE) {
        return true;
    }
    if (wParam >= VK_PRIOR && wParam <= VK_DOWN) {
        return true;
    }
    if (wParam >= VK_F1 && wParam <= VK_F24) {
        return true;
    }
    return false;
}

static bool IsEngineBoundaryPunctuation(WCHAR ch) {
    if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n') {
        return true;
    }
    switch (ch) {
    case L',': case L';': case L':': case L'!': case L'?':
    case L'"': case L'\'': case L'(': case L')': case L'[':
    case L']': case L'{': case L'}': case L'<': case L'>':
    case L'-': case L'/': case L'\\': case L'.': case L'_':
        return true;
    default:
        return false;
    }
}

static bool IsPrintableNonAlphaVk(WPARAM wParam) {
    return wParam == VK_SPACE ||
           (wParam >= '0' && wParam <= '9') ||
           (wParam >= VK_NUMPAD0 && wParam <= VK_DIVIDE) ||
           (wParam >= VK_OEM_1 && wParam <= VK_OEM_3) ||
           (wParam >= VK_OEM_4 && wParam <= VK_OEM_8) ||
           wParam == VK_OEM_102;
}

enum class PassiveKeyKind {
    None,
    AsciiPrintable,
    NonAsciiOrDeadKey
};

static HKL GetUsQwertyHkl() {
    static HKL s_hklUs = nullptr;
    if (!s_hklUs) {
        s_hklUs = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
        if (!s_hklUs) {
            s_hklUs = reinterpret_cast<HKL>(static_cast<ULONG_PTR>(0x04090409));
        }
    }
    return s_hklUs;
}

static bool IsCurrentThreadLegacyVntcHkl() {
    return vielotus_tsf_guard::IsLegacyVietnameseHkl(reinterpret_cast<uintptr_t>(GetKeyboardLayout(0)));
}

static HKL GetEffectiveTranslationHkl() {
    HKL current = GetKeyboardLayout(0);
    if (!current || vielotus_tsf_guard::IsLegacyVietnameseHkl(reinterpret_cast<uintptr_t>(current))) {
        return GetUsQwertyHkl();
    }
    return current;
}

static PassiveKeyKind TranslatePassiveKey(WPARAM wParam, LPARAM lParam, WCHAR &outCh) {
    outCh = 0;
    if (wParam == VK_SPACE) {
        outCh = L' ';
        return PassiveKeyKind::AsciiPrintable;
    }
    BYTE keyState[256];
    if (!GetKeyboardState(keyState)) {
        return PassiveKeyKind::None;
    }
    WCHAR chBuf[4] = {0};
    // Flag 0x04 (Windows 10 1607+): inspect character using the thread's real keyboard layout
    // (preserving JIS, AZERTY, QWERTZ, UK ISO, Dvorak, Colemak), falling back to US QWERTY
    // (00000409) only when legacy KBDVNTC.DLL (0x042A042A) is active.
    int res = ToUnicodeEx(static_cast<UINT>(wParam), (HIWORD(lParam) & 0xFF), keyState, chBuf, 4, 0x04, GetEffectiveTranslationHkl());
    if (res == 1 && chBuf[0] >= 32 && chBuf[0] <= 126) {
        outCh = chBuf[0];
        return PassiveKeyKind::AsciiPrintable;
    }
    if (res < 0 || (res >= 1 && chBuf[0] > 126)) {
        return PassiveKeyKind::NonAsciiOrDeadKey;
    }
    return PassiveKeyKind::None;
}

CVieLotusTIP::CVieLotusTIP() {
    DllAddRef();
    m_currentExeName = GetCurrentHostExeLowerName();
    m_isRemoteProcess = IsKnownRemoteDesktopExecutable(m_currentExeName);
    std::string exeAsciiLower;
    exeAsciiLower.reserve(m_currentExeName.size());
    for (wchar_t ch : m_currentExeName) {
        if (ch >= L'A' && ch <= L'Z') {
            exeAsciiLower.push_back(static_cast<char>(ch + (L'a' - L'A')));
        } else if (ch > 0 && ch < 128) {
            exeAsciiLower.push_back(static_cast<char>(ch));
        }
    }
    m_isSearchHostProcess = vielotus_tsf_guard::IsAsyncSearchHostExeLower(exeAsciiLower.c_str());
    {
        bool medOrHigher = false;
        HANDLE hTok = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hTok) && hTok) {
            DWORD needed = 0;
            GetTokenInformation(hTok, TokenIntegrityLevel, nullptr, 0, &needed);
            if (needed > 0) {
                std::vector<BYTE> buf(needed);
                if (GetTokenInformation(hTok, TokenIntegrityLevel, buf.data(), needed, &needed)) {
                    const auto *til = reinterpret_cast<const TOKEN_MANDATORY_LABEL *>(buf.data());
                    if (til && til->Label.Sid) {
                        const UCHAR *cnt = GetSidSubAuthorityCount(til->Label.Sid);
                        if (cnt && *cnt > 0) {
                            const DWORD rid = *GetSidSubAuthority(til->Label.Sid, static_cast<DWORD>(*cnt - 1));
                            medOrHigher = (rid >= 0x00002000u); // SECURITY_MANDATORY_MEDIUM_RID
                        }
                    }
                }
            }
            CloseHandle(hTok);
        }
        m_isMediumOrHigherIl = medOrHigher;
    }
}

CVieLotusTIP::~CVieLotusTIP() {
    m_langHud.Destroy();
    UninitLanguageBar();
    CleanSession();
    DllRelease();
}

STDMETHODIMP CVieLotusTIP::QueryInterface(REFIID riid, void **ppvObj) {
    if (!ppvObj) return E_POINTER;
    *ppvObj = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfTextInputProcessor) ||
        IsEqualIID(riid, IID_ITfTextInputProcessorEx_Compat)) {
        *ppvObj = static_cast<ITfTextInputProcessorEx *>(this);
    } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
        *ppvObj = static_cast<ITfKeyEventSink *>(this);
    } else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) {
        *ppvObj = static_cast<ITfThreadMgrEventSink *>(this);
    } else if (IsEqualIID(riid, IID_ITfActiveLanguageProfileNotifySink)) {
        *ppvObj = static_cast<ITfActiveLanguageProfileNotifySink *>(this);
    } else if (IsEqualIID(riid, IID_ITfCompositionSink)) {
        *ppvObj = static_cast<ITfCompositionSink *>(this);
    } else if (IsEqualIID(riid, IID_ITfFunctionProvider_Compat)) {
        *ppvObj = static_cast<ITfFunctionProvider *>(this);
    } else if (IsEqualIID(riid, IID_ITfFnConfigure_Compat) || IsEqualIID(riid, IID_ITfFunction_Compat)) {
        *ppvObj = static_cast<ITfFnConfigure *>(this);
    } else if (IsEqualIID(riid, IID_ITfDisplayAttributeProvider_Compat)) {
        *ppvObj = static_cast<ITfDisplayAttributeProvider *>(this);
    }

    if (*ppvObj) {
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CVieLotusTIP::AddRef() {
    return m_cRef.fetch_add(1, std::memory_order_relaxed) + 1;
}

STDMETHODIMP_(ULONG) CVieLotusTIP::Release() {
    LONG cRef = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
    if (cRef == 0) {
        delete this;
    }
    return cRef;
}

namespace {
bool IsRunningInAppContainer();
bool TryInvokeSettingsBroker(uint32_t brokerCmdId);
}

static_assert(
    vielotus_broker::kBrokerCmdSetInputMethodTelex == 13u &&
        vielotus_broker::kBrokerCmdSetInputMethodVni == 14u &&
        vielotus_broker::kBrokerCmdMax >= 14u,
    "BrokerContract.h and TsfGameGuardLogic.h InputMethod DISPIDs must stay aligned"
);

void CVieLotusTIP::ApplyVniMode(bool isVni, bool persistToRegistry) {
    bool changed = (m_isVniMode != isVni);
    m_isVniMode = isVni;
    if (persistToRegistry) {
        const bool isAppContainer = IsRunningInAppContainer();
        const bool directSaved = isAppContainer ? false : SavePersistedVniPreference(m_isVniMode);
        if (vielotus_tsf_guard::ShouldPersistInputMethodViaBroker(isAppContainer, directSaved)) {
            TryInvokeSettingsBroker(vielotus_tsf_guard::ResolveBrokerInputMethodCmdId(m_isVniMode));
        }
    }

#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.setInputMethod(m_isVniMode ? vielotus_win::InputMethod::VNI : vielotus_win::InputMethod::Telex);
    if (changed) {
        m_nativeEngine.reset();
    }
#endif

    const auto &api = GetCApi();
    if (api.isValid && m_session) {
        api.set_input_method(m_session, m_isVniMode ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
        if (changed) {
            api.reset_session(m_session);
            if (api.append_context) {
                api.append_context(m_session, "");
            }
        }
    }
    UpdateLanguageBar(false);
}

#if defined(VIELOTUS_EMBEDDED_ENGINE)
static void ReloadCustomMacrosIfChanged() {
    static std::mutex s_macroMutex;
    static bool s_hasLoadedCustomFile = false;
    static bool s_hasCachedMeta = false;
    static FILETIME s_lastWriteTime{};
    static DWORD s_lastFileSize = 0;

    WCHAR macroPath[MAX_PATH] = {0};
    const DWORD expanded = ExpandEnvironmentStringsW(
        L"%APPDATA%\\VieLotusIM\\macros.json",
        macroPath,
        MAX_PATH
    );
    if (expanded == 0 || expanded >= MAX_PATH || macroPath[0] == L'%') {
        return;
    }

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(macroPath, GetFileExInfoStandard, &fad)) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            std::lock_guard<std::mutex> lock(s_macroMutex);
            if (s_hasLoadedCustomFile) {
                vielotus_win::WindowsNativeEngine::resetDefaultMacros();
                s_hasLoadedCustomFile = false;
            }
            s_hasCachedMeta = false;
        }
        return;
    }
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return;
    }
    constexpr DWORD kMaxMacroFileBytes = 256u * 1024u;
    if (fad.nFileSizeHigh != 0 || fad.nFileSizeLow == 0 || fad.nFileSizeLow > kMaxMacroFileBytes) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(s_macroMutex);
        if (s_hasCachedMeta &&
            CompareFileTime(&fad.ftLastWriteTime, &s_lastWriteTime) == 0 &&
            fad.nFileSizeLow == s_lastFileSize) {
            return;
        }
    }

    HANDLE hFile = CreateFileW(
        macroPath,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (hFile == INVALID_HANDLE_VALUE) {
        return;
    }

    std::string buf(static_cast<size_t>(fad.nFileSizeLow), '\0');
    DWORD totalRead = 0;
    bool readOk = true;
    while (totalRead < fad.nFileSizeLow) {
        DWORD chunk = 0;
        if (!ReadFile(hFile, &buf[totalRead], fad.nFileSizeLow - totalRead, &chunk, nullptr)) {
            readOk = false;
            break;
        }
        if (chunk == 0) {
            break;
        }
        totalRead += chunk;
    }
    CloseHandle(hFile);
    if (!readOk || totalRead == 0) {
        return;
    }
    buf.resize(static_cast<size_t>(totalRead));

    const bool parsedOk = vielotus_win::WindowsNativeEngine::loadMacrosJson(buf.c_str());
    std::lock_guard<std::mutex> lock(s_macroMutex);
    s_lastWriteTime = fad.ftLastWriteTime;
    s_lastFileSize = fad.nFileSizeLow;
    s_hasCachedMeta = true;
    if (parsedOk) {
        s_hasLoadedCustomFile = true;
    }
}
#endif

void CVieLotusTIP::ReloadUserPreferences(bool notifyLangBar) {
    m_lastPrefsRevision = GetLocalPrefsRevision();
    const uint32_t currentSettingsRev = LoadSettingsRevision();
    if (!m_hasInitializedSettingsRevision) {
        m_hasInitializedSettingsRevision = true;
        m_lastSettingsRevision = currentSettingsRev;
    } else if (vielotus_tsf_guard::ShouldClearManualOverrideOnSettingsRevision(
                   m_lastSettingsRevision,
                   currentSettingsRev)) {
        m_lastSettingsRevision = currentSettingsRev;
        m_hasManualProcessOverride = false;
    } else {
        m_lastSettingsRevision = currentSettingsRev;
    }
    VieLotusWindowsPrefs prefs{};
    LoadVieLotusPrefs(prefs);
    m_isVniMode = prefs.isVni;
    m_toggleHotkeyMode = NormalizeToggleHotkeyMode(prefs.toggleHotkeyMode);
    const bool prevPerAppLang = m_perAppLanguageMemory;
    m_perAppLanguageMemory = prefs.perAppLanguageMemory;
    if (!m_perAppLanguageMemory || prevPerAppLang != m_perAppLanguageMemory) {
        ClearProcessLocalTypingLanguage();
        m_lastPrefsRevision = GetLocalPrefsRevision();
    }

    uint32_t processLocalLang = 0u;
    const bool hasProcessLocalLang = m_perAppLanguageMemory && LoadProcessLocalTypingLanguage(processLocalLang);
    uint32_t perAppSavedLang = 0u;
    const bool hasPerAppSavedLang = m_perAppLanguageMemory
        ? LoadPerAppLanguagePreference(m_currentExeName.c_str(), perAppSavedLang)
        : false;
    m_enabledLanguagesMask = NormalizeEnabledLanguagesMask(prefs.enabledLanguagesMask);
    m_typingLanguage = vielotus_tsf_guard::ResolveTypingLanguageAfterReload(
        m_perAppLanguageMemory,
        hasProcessLocalLang,
        processLocalLang,
        hasPerAppSavedLang,
        perAppSavedLang,
        prefs.typingLanguage,
        m_enabledLanguagesMask
    );
    m_enabledLanguagesMask |= (1u << m_typingLanguage);
    m_smartBilingual = prefs.smartBilingual;
    m_latinAutoAccent = prefs.latinAutoAccent;
    m_hideUnderline = prefs.hideUnderline;
    m_conflictPolicy = vielotus_tsf_guard::NormalizeConflictPolicy(prefs.conflictPolicy);
    if (m_conflictPolicy == static_cast<uint32_t>(vielotus_tsf_guard::ConflictPolicy::Ignore)) {
        m_hasCompetingIme = false;
        m_competingImeNames.clear();
        m_autoYieldedForConflict = false;
        m_lastConflictCheckTick = 0;
    }

    bool perAppBypass = false;
    bool hasPerAppPref = LoadPerAppBypassPreference(m_currentExeName.c_str(), perAppBypass);
    const bool activeAllowed = vielotus_tsf_guard::ResolveVietnameseModeAfterReload(
        m_hasManualProcessOverride,
        m_manualProcessVietnameseMode,
        hasPerAppPref,
        perAppBypass,
        m_isRemoteProcess,
        prefs.autoBypassRemoteApps,
        true
    );
    m_autoYieldedForConflict = vielotus_tsf_guard::ShouldYieldForCompetingIme(
        static_cast<vielotus_tsf_guard::ConflictPolicy>(m_conflictPolicy),
        m_hasCompetingIme,
        m_hasManualProcessOverride
    );
    m_isBypassed = !activeAllowed || m_userPausedInProcess || m_autoYieldedForConflict;
    m_isVietnameseMode = (!m_isBypassed && m_typingLanguage == 0u);

#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.setInputMethod(m_isVniMode ? vielotus_win::InputMethod::VNI : vielotus_win::InputMethod::Telex);
    m_nativeEngine.setGrammarProfile(prefs.senFlex ? 1 : 0);
    m_nativeEngine.setSmartBilingual(prefs.smartBilingual);
    m_nativeEngine.setModernOrthography(prefs.modernOrthography);
    m_nativeEngine.setQuickTelex(prefs.quickTelex);
    m_nativeEngine.setExtendedTelexW(prefs.extendedTelexW);
    m_nativeEngine.setRelaxedCoda(prefs.relaxedCoda);
    m_nativeEngine.setMacroEnabled(prefs.macroEnabled);
    m_nativeEngine.setTypingLanguage(
        m_isBypassed
            ? vielotus_win::TypingLanguage::English
            : static_cast<vielotus_win::TypingLanguage>(m_typingLanguage)
    );
    m_nativeEngine.setLatinAutoAccent(m_isBypassed ? false : m_latinAutoAccent);
    if (prefs.macroEnabled) {
        ReloadCustomMacrosIfChanged();
    }
#endif

    const auto &api = GetCApi();
    if (api.isValid && m_session) {
        api.set_input_method(m_session, m_isVniMode ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
        api.set_grammar_profile(m_session, prefs.senFlex ? VIELOTUS_GRAMMAR_SEN_FLEX : VIELOTUS_GRAMMAR_CLASSIC);
        api.set_smart_bilingual(m_session, prefs.smartBilingual);
        api.set_modern_orthography(m_session, prefs.modernOrthography);
        if (api.set_extended_telex_w) {
            api.set_extended_telex_w(m_session, prefs.extendedTelexW);
        }
    }
    UpdateLanguageBar(false, notifyLangBar);
}

bool CVieLotusTIP::SyncPreferencesIfStale(bool forceCheck, bool notifyLangBar) {
    if (!forceCheck) {
        if (IsComposingSession()) {
            return false;
        }
        const ULONGLONG now = GetTickCount64();
        if (m_lastPrefsPollTick != 0 && (now - m_lastPrefsPollTick) < 150ULL) {
            return false;
        }
        m_lastPrefsPollTick = now;
    } else {
        m_lastPrefsPollTick = GetTickCount64();
    }

    const uint32_t localRev = GetLocalPrefsRevision();
    const uint32_t settingsRev = LoadSettingsRevision();
    const uint32_t imRev = LoadInputMethodRevision();
    const bool imChanged = m_hasInitializedImRevision && (imRev != m_lastInputMethodRevision);
    const bool stale =
        !m_hasInitializedSettingsRevision ||
        (localRev != m_lastPrefsRevision) ||
        (settingsRev != m_lastSettingsRevision) ||
        imChanged;
    if (!stale) {
        return false;
    }

    const uint32_t prevLang = m_typingLanguage;
    const bool prevBypassed = m_isBypassed;
    const bool prevVni = m_isVniMode;
    const bool prevHideUnderline = m_hideUnderline;
    ReloadUserPreferences(notifyLangBar);
    if (imChanged) {
        if (notifyLangBar) {
            SyncActiveLanguageProfile();
        } else {
            m_lastInputMethodRevision = LoadInputMethodRevision();
        }
    }
    if (m_typingLanguage != prevLang || m_isBypassed != prevBypassed || m_isVniMode != prevVni || m_hideUnderline != prevHideUnderline) {
        ResetComposingSession();
        ReleaseCompositionRefs();
    }
    return true;
}

void CVieLotusTIP::InitSession() {
    ReloadUserPreferences();

    const auto &api = GetCApi();
    if (api.isValid && !m_session) {
        m_session = api.create_session();
        if (m_session) {
            VieLotusWindowsPrefs prefs{};
            LoadVieLotusPrefs(prefs);
            api.set_input_method(m_session, m_isVniMode ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
            api.set_grammar_profile(m_session, prefs.senFlex ? VIELOTUS_GRAMMAR_SEN_FLEX : VIELOTUS_GRAMMAR_CLASSIC);
            api.set_smart_bilingual(m_session, prefs.smartBilingual);
            api.set_modern_orthography(m_session, prefs.modernOrthography);
            if (api.set_extended_telex_w) {
                api.set_extended_telex_w(m_session, prefs.extendedTelexW);
            }
        }
    }
    SyncActiveLanguageProfile();
}

static void ActivateProfileForProcessAndSession(
    ITfInputProcessorProfiles *pProfiles,
    ITfInputProcessorProfileMgr *pProfileMgr,
    REFGUID targetGuid
) {
    if (!pProfiles) {
        return;
    }
    pProfiles->SetDefaultLanguageProfile(VI_LANGID, CLSID_VieLotusTIP, targetGuid);
    pProfiles->ActivateLanguageProfile(CLSID_VieLotusTIP, VI_LANGID, targetGuid);
    if (pProfileMgr) {
        // TF_IPPMF_FORPROCESS and TF_IPPMF_FORSESSION are mutually exclusive on Windows TSF
        // (combining both in a single call returns E_INVALIDARG); issue two separate calls.
        pProfileMgr->ActivateProfile(
            TF_PROFILETYPE_INPUTPROCESSOR,
            VI_LANGID,
            CLSID_VieLotusTIP,
            targetGuid,
            nullptr,
            static_cast<DWORD>(vielotus_tsf_guard::kActivateProfileProcessFlags)
        );
        pProfileMgr->ActivateProfile(
            TF_PROFILETYPE_INPUTPROCESSOR,
            VI_LANGID,
            CLSID_VieLotusTIP,
            targetGuid,
            nullptr,
            static_cast<DWORD>(vielotus_tsf_guard::kActivateProfileSessionFlags)
        );
    }
}

void CVieLotusTIP::SyncActiveLanguageProfile(bool forcePushToProfile) {
    if (m_inProfileSync) {
        return;
    }
    m_inProfileSync = true;

    bool desiredVni = m_isVniMode;
    const bool hasLegacyOverride = ConsumeSettingsVniOverride(desiredVni);
    if (!hasLegacyOverride) {
        LoadPersistedVniPreference(desiredVni);
    }
    const uint32_t currentImRev = LoadInputMethodRevision();

    // Single TSF profile architecture (GUID_VieLotusProfile = "SenBoard"):
    // Telex/VNI and TypingLanguage are Registry-driven across all processes,
    // never inferred from separate TSF profile GUIDs.
    if (m_isVniMode != desiredVni) {
        ApplyVniMode(desiredVni, false);
    }

    if (m_inActivateEx || forcePushToProfile) {
        ITfInputProcessorProfiles *pProfiles = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void **>(&pProfiles))) && pProfiles) {
            ITfInputProcessorProfileMgr *pProfileMgr = nullptr;
            pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, reinterpret_cast<void **>(&pProfileMgr));

            TF_INPUTPROCESSORPROFILE activeProfile{};
            const bool gotActive = (pProfileMgr != nullptr) &&
                SUCCEEDED(pProfileMgr->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &activeProfile));
            const bool selfSingleProfileActive =
                gotActive &&
                IsEqualCLSID(activeProfile.clsid, CLSID_VieLotusTIP) &&
                IsEqualGUID(activeProfile.guidProfile, GUID_VieLotusProfile);
            const bool activeProfileIsNullOrMissing = !gotActive || IsEqualGUID(activeProfile.clsid, GUID_NULL);
            const bool legacyVniActive =
                gotActive &&
                IsEqualCLSID(activeProfile.clsid, CLSID_VieLotusTIP) &&
                IsEqualGUID(activeProfile.guidProfile, GUID_VieLotusProfileVNI);

            if (legacyVniActive || (m_inActivateEx && activeProfileIsNullOrMissing) || (forcePushToProfile && !selfSingleProfileActive && activeProfileIsNullOrMissing)) {
                ActivateProfileForProcessAndSession(pProfiles, pProfileMgr, GUID_VieLotusProfile);
            }

            if (pProfileMgr) {
                pProfileMgr->Release();
            }
            pProfiles->Release();
        }
    }

    m_hasInitializedImRevision = true;
    m_lastInputMethodRevision = currentImRev;
    m_inProfileSync = false;
}

void CVieLotusTIP::ResetComposingSession() {
    m_lastWin32EditHwnd = nullptr;
    m_lastWin32EditCaret = 0xFFFFFFFFu;
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.reset();
#endif
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        api.reset_session(m_session);
        if (api.append_context) {
            api.append_context(m_session, "");
        }
    }
}

void CVieLotusTIP::ClearWordStateSession() {
    m_lastWin32EditHwnd = nullptr;
    m_lastWin32EditCaret = 0xFFFFFFFFu;
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.clearWordState();
#endif
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        api.reset_session(m_session);
    }
}

void CVieLotusTIP::SyncSurroundingContextSession(const std::wstring &precedingText) {
    if (precedingText.empty()) {
        return;
    }
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, precedingText.data(), static_cast<int>(precedingText.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) {
        return;
    }
    std::string utf8Buf(static_cast<size_t>(utf8Len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, precedingText.data(), static_cast<int>(precedingText.size()), &utf8Buf[0], utf8Len, nullptr, nullptr);
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.syncSurroundingContext(utf8Buf.c_str());
#endif
    const auto &api = GetCApi();
    if (m_session && api.isValid && api.sync_armed_word) {
        api.sync_armed_word(m_session, utf8Buf.c_str());
    }
}

bool CVieLotusTIP::IsComposingSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.is_composing(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.isComposing();
#else
    return false;
#endif
}

bool CVieLotusTIP::HasActiveWordSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.is_composing(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.hasActiveWord();
#else
    return false;
#endif
}

bool CVieLotusTIP::WillRestoreOnTelexDigitSession() const {
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    if (!m_session) {
        return m_nativeEngine.willRestoreOnTelexDigit();
    }
#endif
    return false;
}

bool CVieLotusTIP::HasLatinPendingUndoSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return false;
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.hasLatinPendingUndo();
#else
    return false;
#endif
}

bool CVieLotusTIP::WillLatinBoundaryReplaceSession(uint32_t codePoint) const {
    if (m_session) {
        return false;
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.willLatinBoundaryReplace(codePoint);
#else
    (void)codePoint;
    return false;
#endif
}

int32_t CVieLotusTIP::FeedCharSession(uint32_t codePoint) {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.feed_char(m_session, codePoint);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.feedChar(codePoint);
#else
    return VIELOTUS_ACTION_PASSTHROUGH;
#endif
}

int32_t CVieLotusTIP::FeedBackspaceSession() {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.feed_backspace(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.feedBackspace();
#else
    return VIELOTUS_ACTION_PASSTHROUGH;
#endif
}

int32_t CVieLotusTIP::CommitWordSession() {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.commit_word(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.commitWord();
#else
    return VIELOTUS_ACTION_PASSTHROUGH;
#endif
}

int32_t CVieLotusTIP::GetLastBackspacesSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.get_last_backspaces(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.getLastBackspaces();
#else
    return 0;
#endif
}

const char *CVieLotusTIP::GetLastTextSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.get_last_text(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.getLastTextUtf8();
#else
    return "";
#endif
}

int32_t CVieLotusTIP::GetLastCommitDiffBackspacesSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.get_last_backspaces(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.getLastCommitDiffBackspaces();
#else
    return 0;
#endif
}

const char *CVieLotusTIP::GetLastCommitDiffTextSession() const {
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        return api.get_last_text(m_session);
    }
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    return m_nativeEngine.getLastCommitDiffTextUtf8();
#else
    return "";
#endif
}

void CVieLotusTIP::ReleaseCompositionRefs() {
    if (m_pComposition) {
        m_pComposition->Release();
        m_pComposition = nullptr;
    }
    if (m_pCompositionContext) {
        m_pCompositionContext->Release();
        m_pCompositionContext = nullptr;
    }
}

namespace {

bool IsClassicWin32EditControl(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    WCHAR clsName[64] = {0};
    if (GetClassNameW(hwnd, clsName, 64) <= 0) return false;
    return _wcsicmp(clsName, L"edit") == 0;
}

bool IsTargetContextReadOnly(ITfContext *pic) {
    TF_STATUS status{};
    const bool hasContext = (pic != nullptr);
    const bool gotStatus = hasContext && SUCCEEDED(pic->GetStatus(&status));
    if (vielotus_tsf_guard::ShouldBypassContextForTyping(
            hasContext,
            gotStatus,
            static_cast<uint32_t>(status.dwDynamicFlags),
            static_cast<uint32_t>(TF_SD_READONLY)
        )) {
        return true;
    }
    HWND hFocus = GetFocus();
    if (IsClassicWin32EditControl(hFocus) &&
        ((GetWindowLongW(hFocus, GWL_STYLE) & ES_READONLY) != 0)) {
        return true;
    }
    return false;
}

bool IsWin32EditPasswordFocused() {
    HWND hFocus = GetFocus();
    if (!IsClassicWin32EditControl(hFocus)) {
        return false;
    }
    const uint32_t style = static_cast<uint32_t>(GetWindowLongW(hFocus, GWL_STYLE));
    const uint32_t pwChar = static_cast<uint32_t>(SendMessageW(hFocus, EM_GETPASSWORDCHAR, 0, 0));
    return vielotus_tsf_guard::IsWin32EditPasswordStyle(style, pwChar);
}


} // namespace

void CVieLotusTIP::SyncWin32EditCaretBeforeKey() {
    if (!IsComposingSession() && !HasActiveWordSession()) {
        return;
    }
    HWND hFocus = GetFocus();
    if (!IsClassicWin32EditControl(hFocus)) {
        return;
    }
    DWORD dwStart = 0, dwEnd = 0;
    SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&dwStart), reinterpret_cast<LPARAM>(&dwEnd));
    if (dwStart != dwEnd ||
        (m_lastWin32EditHwnd == hFocus &&
         m_lastWin32EditCaret != 0xFFFFFFFFu &&
         dwStart != m_lastWin32EditCaret)) {
        ResetComposingSession();
    }
}

bool CVieLotusTIP::TryRehydrateWin32EditBeforeFeed(uint32_t codePoint) {
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    if (HasActiveWordSession() || m_session != nullptr) {
        return false;
    }
    HWND hFocus = GetFocus();
    if (!IsClassicWin32EditControl(hFocus)) {
        return false;
    }
    DWORD dwStart = 0, dwEnd = 0;
    SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&dwStart), reinterpret_cast<LPARAM>(&dwEnd));
    if (dwStart != dwEnd || dwStart == 0 || dwStart > 2048) {
        return false;
    }

    WCHAR buf[2052] = {0};
    LRESULT copied = SendMessageW(hFocus, WM_GETTEXT, static_cast<WPARAM>(dwStart + 2), reinterpret_cast<LPARAM>(buf));
    if (copied < static_cast<LRESULT>(dwStart) || copied >= 2052) {
        return false;
    }

    const WCHAR prevImmediate = buf[dwStart - 1];
    if ((prevImmediate >= L'0' && prevImmediate <= L'9') ||
        prevImmediate == L'/' || prevImmediate == L'_' || prevImmediate == L'\\') {
        const DWORD sliceStart = (dwStart > 32) ? (dwStart - 32) : 0;
        std::wstring slice(buf + sliceStart, buf + dwStart);
        SyncSurroundingContextSession(slice);
        return false;
    }

    const WCHAR chAfter = buf[dwStart];
    const bool boundaryAfter =
        (chAfter == L'\0' || chAfter == L' ' || chAfter == L'\t' ||
         chAfter == L'\r' || chAfter == L'\n' || chAfter == L'.' ||
         chAfter == L',' || chAfter == L'!' || chAfter == L'?' ||
         chAfter == L';' || chAfter == L':' || chAfter == L')' ||
         chAfter == L']' || chAfter == L'}');
    if (!boundaryAfter) {
        return false;
    }

    DWORD tokStart = dwStart;
    while (tokStart > 0 && (dwStart - tokStart) < 8) {
        WCHAR c = buf[tokStart - 1];
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c > 0x7F) {
            --tokStart;
        } else {
            break;
        }
    }
    const int wordLen = static_cast<int>(dwStart - tokStart);
    if (wordLen < 1 || wordLen > 6) {
        return false;
    }
    if (tokStart > 0) {
        const WCHAR prevCh = buf[tokStart - 1];
        const bool cleanBefore =
            (prevCh == L' ' || prevCh == L'\t' || prevCh == L'\r' || prevCh == L'\n' ||
             prevCh == L'(' || prevCh == L'[' || prevCh == L'{' || prevCh == L'"' ||
             (prevCh >= L'0' && prevCh <= L'9'));
        if (!cleanBefore) {
            return false;
        }
    }
    return m_nativeEngine.tryRehydrateAndFeed(buf + tokStart, wordLen, codePoint);
#else
    (void)codePoint;
    return false;
#endif
}

void CVieLotusTIP::EndActiveComposition(ITfContext *pic) {
    if (!m_pComposition) {
        ReleaseCompositionRefs();
        return;
    }
    ITfContext *targetCtx = pic ? pic : m_pCompositionContext;
    if (!targetCtx) {
        ReleaseCompositionRefs();
        return;
    }
    targetCtx->AddRef();
    CEditSession *pEdit = new (std::nothrow) CEditSession(
        targetCtx,
        0,
        L"",
        true,
        false,
        &m_pComposition,
        &m_pCompositionContext,
        static_cast<ITfCompositionSink *>(this),
        false,
        TF_INVALID_GUIDATOM,
        &m_isActive
    );
    HRESULT hrReq = E_OUTOFMEMORY;
    HRESULT hrSession = E_OUTOFMEMORY;
    bool wasExecuted = false;
    bool usedAsyncFallback = false;
    if (pEdit) {
        // Prefer a synchronous edit session so ITfComposition::EndComposition finishes
        // before non-eaten keys (e.g. Enter/Tab/Arrows in Chromium web editors) reach the host.
        // If the document lock rejects TF_ES_SYNC (TS_E_SYNCHRONOUS / TF_E_SYNCHRONOUS / TF_E_LOCKED)
        // without running DoEditSession, fall back once to TF_ES_ASYNCDONTCARE | TF_ES_READWRITE.
        hrSession = S_OK;
        hrReq = targetCtx->RequestEditSession(
            m_tfClientId,
            pEdit,
            TF_ES_SYNC | TF_ES_READWRITE,
            &hrSession
        );
        wasExecuted = pEdit->WasExecuted();
        if (vielotus_tsf_guard::ShouldFallbackEndCompositionAsync(
                static_cast<int32_t>(hrReq),
                static_cast<int32_t>(hrSession),
                wasExecuted
            )) {
            usedAsyncFallback = true;
            hrSession = S_OK;
            hrReq = targetCtx->RequestEditSession(
                m_tfClientId,
                pEdit,
                TF_ES_ASYNCDONTCARE | TF_ES_READWRITE,
                &hrSession
            );
            wasExecuted = pEdit->WasExecuted();
        }
        if (vielotus_tsf_guard::ShouldReleaseCompositionAfterEndAttempt(
                static_cast<int32_t>(hrReq),
                static_cast<int32_t>(hrSession),
                wasExecuted
            )) {
            ReleaseCompositionRefs();
        }
        pEdit->Release();
    } else {
        ReleaseCompositionRefs();
    }
    (void)usedAsyncFallback;
    targetCtx->Release();
}

vielotus_tsf_guard::TsfEditOutcome CVieLotusTIP::ExecuteEditSession(
    ITfContext *pic,
    int32_t backspaces,
    const std::wstring &text,
    bool bCommit
) {
    using vielotus_tsf_guard::TsfEditOutcome;

    m_lastEditShifted = 0;
    m_lastEditSetTextHr = S_OK;
    if (!pic) {
        m_lastEditSetTextHr = E_INVALIDARG;
        return TsfEditOutcome::Failed;
    }

    HWND hFocus = GetFocus();
    if (IsClassicWin32EditControl(hFocus)) {
        if (m_pComposition) {
            EndActiveComposition(pic);
        }
        if ((GetWindowLongW(hFocus, GWL_STYLE) & ES_READONLY) != 0) {
            m_lastEditSetTextHr = TS_E_READONLY;
            return TsfEditOutcome::Failed;
        }
        DWORD dwStart = 0, dwEnd = 0;
        SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&dwStart), reinterpret_cast<LPARAM>(&dwEnd));
        if (!vielotus_tsf_guard::CanClassicWin32EditDelete(
                backspaces,
                static_cast<uint32_t>(dwStart),
                static_cast<uint32_t>(dwEnd)
            )) {
            m_lastEditShifted = 0;
            m_lastEditSetTextHr = S_FALSE;
            return TsfEditOutcome::DeleteRefused;
        }
        if (dwStart < dwEnd) {
            SendMessageW(hFocus, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
            m_lastEditShifted = 0;
            m_lastEditSetTextHr = S_OK;
        } else {
            const DWORD reqBs = (backspaces > 0) ? static_cast<DWORD>(backspaces) : 0;
            if (reqBs > 0) {
                SendMessageW(
                    hFocus,
                    EM_SETSEL,
                    static_cast<WPARAM>(dwStart - reqBs),
                    static_cast<LPARAM>(dwEnd)
                );
            }
            if (reqBs > 0 || !text.empty()) {
                SendMessageW(hFocus, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
            }
            m_lastEditShifted = -static_cast<LONG>(reqBs);
            m_lastEditSetTextHr = S_OK;
        }
        DWORD afterStart = 0, afterEnd = 0;
        SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&afterStart), reinterpret_cast<LPARAM>(&afterEnd));
        m_lastWin32EditHwnd = hFocus;
        m_lastWin32EditCaret = (afterStart == afterEnd) ? afterStart : 0xFFFFFFFFu;
        return TsfEditOutcome::Succeeded;
    }

    TF_STATUS ctxStatus{};
    const bool isCuasTransitory =
        SUCCEEDED(pic->GetStatus(&ctxStatus)) &&
        vielotus_tsf_guard::IsCuasTransitoryContext(
            static_cast<uint32_t>(ctxStatus.dwDynamicFlags),
            static_cast<uint32_t>(ctxStatus.dwStaticFlags)
        );
    const auto compPlan = vielotus_tsf_guard::PlanCompositionModeForTyping(
        m_hideUnderline,
        m_isSearchHostProcess || isCuasTransitory,
        bCommit,
        HasActiveWordSession()
    );
    const TfGuidAtom displayAttrAtom = compPlan.suppressCompositionUnderline
        ? EnsureDisplayAttributeGuidAtom()
        : TF_INVALID_GUIDATOM;
    const bool allowClearSelRetry = (backspaces > 0 && !compPlan.keepComposition);
    CEditSession *pEdit = new (std::nothrow) CEditSession(
        pic,
        backspaces,
        text,
        bCommit,
        compPlan.keepComposition,
        &m_pComposition,
        &m_pCompositionContext,
        static_cast<ITfCompositionSink *>(this),
        compPlan.checkInputScopeAutoGuard,
        displayAttrAtom,
        &m_isActive,
        allowClearSelRetry,
        isCuasTransitory
    );
    if (!pEdit) {
        m_lastEditSetTextHr = E_OUTOFMEMORY;
        return TsfEditOutcome::Failed;
    }

    HRESULT hrSession = S_OK;
    HRESULT hrReq = pic->RequestEditSession(m_tfClientId, pEdit, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
    if (!pEdit->WasExecuted()) {
        // Prevent any async-deferred DoEditSession from taking the 2-step selection-clear branch
        // after ReplaceText() has already returned.
        pEdit->DisableClearSelectionRetry();
    }
    if (pEdit->WasExecuted() && pEdit->ClearedSelectionPendingRetry() &&
        SUCCEEDED(hrReq) && SUCCEEDED(hrSession) && SUCCEEDED(pEdit->GetSetTextHr())) {
        pEdit->Release();
        pEdit = new (std::nothrow) CEditSession(
            pic,
            backspaces,
            text,
            bCommit,
            compPlan.keepComposition,
            &m_pComposition,
            &m_pCompositionContext,
            static_cast<ITfCompositionSink *>(this),
            compPlan.checkInputScopeAutoGuard,
            displayAttrAtom,
            &m_isActive,
            false,
            isCuasTransitory
        );
        if (!pEdit) {
            m_lastEditSetTextHr = E_OUTOFMEMORY;
            return TsfEditOutcome::Failed;
        }
        hrSession = S_OK;
        hrReq = pic->RequestEditSession(m_tfClientId, pEdit, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
    }
    const bool wasExecuted = pEdit->WasExecuted();
    const bool deleteRefused = pEdit->WasDeleteRefused();
    const bool detectedSensitiveScope = pEdit->WasSensitiveInputScope();
    const HRESULT hrSetText = pEdit->GetSetTextHr();
    const LONG actualShifted = pEdit->GetActualShifted();
    pEdit->Release();

    if (wasExecuted && detectedSensitiveScope) {
        m_isSensitiveInputScope = true;
    }

    const TsfEditOutcome outcome = vielotus_tsf_guard::ClassifyRequestEditSessionResult(
        true,
        static_cast<int32_t>(hrReq),
        static_cast<int32_t>(hrSession),
        wasExecuted,
        deleteRefused,
        static_cast<int32_t>(hrSetText)
    );

    if (wasExecuted) {
        m_lastEditShifted = actualShifted;
        m_lastEditSetTextHr = FAILED(hrSession) ? hrSession : hrSetText;
    } else if (FAILED(hrReq)) {
        m_lastEditSetTextHr = hrReq;
    } else {
        m_lastEditSetTextHr = hrSession;
    }
    return outcome;
}

void CVieLotusTIP::ApplyEditOutcome(vielotus_tsf_guard::TsfEditOutcome outcome, BOOL *pfEaten) {
    if (vielotus_tsf_guard::ShouldEatKeyAfterEdit(outcome)) {
        *pfEaten = TRUE;
    } else {
        ResetComposingSession();
        ReleaseCompositionRefs();
        *pfEaten = FALSE;
    }
}

namespace {

bool IsRunningInAppContainer() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken) || !hToken) {
        return false;
    }
    DWORD isAppContainer = 0;
    DWORD retLen = 0;
    const BOOL ok = GetTokenInformation(
        hToken,
        static_cast<TOKEN_INFORMATION_CLASS>(29), // TokenIsAppContainer (Windows 8+)
        &isAppContainer,
        sizeof(isAppContainer),
        &retLen
    );
    CloseHandle(hToken);
    return (ok != FALSE) && (isAppContainer != 0);
}

bool FindSettingsExecutablePath(std::wstring &outPath) {
    outPath.clear();
    WCHAR pf[MAX_PATH] = {};
    if (ExpandEnvironmentStringsW(L"%ProgramW6432%\\VieLotusIM\\VieLotusSettings.exe", pf, MAX_PATH) > 0 &&
        pf[0] != L'%' &&
        GetFileAttributesW(pf) != INVALID_FILE_ATTRIBUTES) {
        outPath = pf;
        return true;
    }
    const WCHAR *fallbackPf = L"C:\\Program Files\\VieLotusIM\\VieLotusSettings.exe";
    if (GetFileAttributesW(fallbackPf) != INVALID_FILE_ATTRIBUTES) {
        outPath = fallbackPf;
        return true;
    }
    WCHAR dllPath[MAX_PATH] = {};
    if (g_hInst && GetModuleFileNameW(g_hInst, dllPath, MAX_PATH) > 0) {
        std::wstring dir(dllPath);
        size_t pos = dir.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            std::wstring candidate = dir.substr(0, pos + 1) + L"VieLotusSettings.exe";
            if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                outPath = candidate;
                return true;
            }
        }
    }
    return false;
}

bool TryInvokeSettingsBroker(uint32_t brokerCmdId) {
    if (brokerCmdId == vielotus_broker::kBrokerCmdOpenSettings) {
        AllowSetForegroundWindow(ASFW_ANY);
    }
    IDispatch *pDisp = nullptr;
    const HRESULT hrCo = CoCreateInstance(
        vielotus_broker::kClsidSenBoardSettingsBroker,
        nullptr,
        CLSCTX_LOCAL_SERVER,
        IID_IDispatch,
        reinterpret_cast<void **>(&pDisp)
    );
    if (FAILED(hrCo) || !pDisp) {
        return false;
    }
    DISPPARAMS dp{};
    const HRESULT hrInvoke = pDisp->Invoke(
        static_cast<DISPID>(brokerCmdId),
        IID_NULL,
        LOCALE_USER_DEFAULT,
        DISPATCH_METHOD,
        &dp,
        nullptr,
        nullptr,
        nullptr
    );
    pDisp->Release();
    return SUCCEEDED(hrInvoke);
}

} // namespace

void CVieLotusTIP::InitLanguageBar() {
    if (!m_pThreadMgr || m_pLangBarButton) {
        return;
    }
    ITfLangBarItemMgr *pLangBarMgr = nullptr;
    if (FAILED(m_pThreadMgr->QueryInterface(IID_ITfLangBarItemMgr_Compat, reinterpret_cast<void **>(&pLangBarMgr))) || !pLangBarMgr) {
        return;
    }
    CLangBarItemButton *pButton = new (std::nothrow) CLangBarItemButton(
        this,
        m_typingLanguage,
        m_enabledLanguagesMask,
        m_isVniMode,
        m_smartBilingual,
        m_latinAutoAccent,
        m_isBypassed,
        m_toggleHotkeyMode
    );
    if (pButton) {
        if (SUCCEEDED(pLangBarMgr->AddItem(static_cast<ITfLangBarItem *>(pButton)))) {
            m_pLangBarButton = pButton;
            m_pLangBarButton->Show(TRUE);
        } else {
            pButton->DetachOwner();
            pButton->Release();
        }
    }
    pLangBarMgr->Release();
}

void CVieLotusTIP::UninitLanguageBar() {
    if (!m_pLangBarButton) {
        return;
    }
    m_pLangBarButton->DetachOwner();
    if (m_pThreadMgr) {
        ITfLangBarItemMgr *pLangBarMgr = nullptr;
        if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfLangBarItemMgr_Compat, reinterpret_cast<void **>(&pLangBarMgr))) && pLangBarMgr) {
            pLangBarMgr->RemoveItem(static_cast<ITfLangBarItem *>(m_pLangBarButton));
            pLangBarMgr->Release();
        }
    }
    m_pLangBarButton->Release();
    m_pLangBarButton = nullptr;
}

void CVieLotusTIP::UpdateLanguageBar(bool forceNotify, bool notifySink) {
    if (m_pLangBarButton) {
        m_pLangBarButton->UpdateState(
            m_typingLanguage,
            m_enabledLanguagesMask,
            m_isVniMode,
            m_smartBilingual,
            m_latinAutoAccent,
            m_isBypassed,
            m_toggleHotkeyMode,
            forceNotify,
            notifySink
        );
    }
}

HWND CVieLotusTIP::GetFocusedContextWindow() const {
    HWND hwnd = nullptr;
    if (m_pThreadMgr) {
        ITfDocumentMgr *pDocMgr = nullptr;
        if (SUCCEEDED(m_pThreadMgr->GetFocus(&pDocMgr)) && pDocMgr) {
            ITfContext *pContext = nullptr;
            if (SUCCEEDED(pDocMgr->GetTop(&pContext)) && pContext) {
                ITfContextView *pView = nullptr;
                if (SUCCEEDED(pContext->GetActiveView(&pView)) && pView) {
                    pView->GetWnd(&hwnd);
                    pView->Release();
                }
                pContext->Release();
            }
            pDocMgr->Release();
        }
    }
    if (!hwnd) {
        HWND hFg = GetForegroundWindow();
        if (hFg && GetWindowThreadProcessId(hFg, nullptr) == GetCurrentThreadId()) {
            hwnd = hFg;
        }
    }
    return hwnd;
}

void CVieLotusTIP::SetVietnameseModeFromUi(bool enable, ITfContext *pic) {
    if (enable) {
        SetTypingLanguageFromUi(0u, pic);
    } else {
        const uint32_t nextLang = (m_typingLanguage != 0u) ? m_typingLanguage : 1u;
        SetTypingLanguageFromUi(nextLang, pic);
    }
}

void CVieLotusTIP::ToggleVietnameseModeFromUi(ITfContext *pic) {
    CycleNextLanguageFromUi(pic);
}

void CVieLotusTIP::RefreshCompetingImeStatus(bool forceCheck) {
    if (!vielotus_tsf_guard::ShouldDetectCompetingImesInProcess(m_isMediumOrHigherIl)) {
        return;
    }
    const uint32_t normPolicy = vielotus_tsf_guard::NormalizeConflictPolicy(m_conflictPolicy);
    if (normPolicy == static_cast<uint32_t>(vielotus_tsf_guard::ConflictPolicy::Ignore)) {
        if (m_hasCompetingIme || m_autoYieldedForConflict || !m_competingImeNames.empty()) {
            m_hasCompetingIme = false;
            m_competingImeNames.clear();
            m_autoYieldedForConflict = false;
            m_lastConflictCheckTick = 0;
            ReloadUserPreferences(true);
        }
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (!forceCheck && m_lastConflictCheckTick != 0 && (now - m_lastConflictCheckTick) < 5000ULL) {
        return;
    }
    m_lastConflictCheckTick = now;

    struct EnumImeCtx {
        DWORD selfPid;
        std::vector<std::wstring> names;
        static BOOL CALLBACK Proc(HWND hwnd, LPARAM lp) {
            auto *ctx = reinterpret_cast<EnumImeCtx *>(lp);
            if (!ctx) return FALSE;
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == 0 || pid == ctx->selfPid) return TRUE;
            WCHAR cls[128] = {};
            WCHAR title[256] = {};
            GetClassNameW(hwnd, cls, 128);
            GetWindowTextW(hwnd, title, 256);
            const wchar_t *label = vielotus_tsf_guard::ResolveConflictingHookImeFromWindowW(cls, title);
            if (label) {
                for (const auto &u : ctx->names) {
                    if (u == label) return TRUE;
                }
                ctx->names.emplace_back(label);
            }
            return TRUE;
        }
    };
    EnumImeCtx enumCtx{ GetCurrentProcessId(), {} };
    EnumWindows(&EnumImeCtx::Proc, reinterpret_cast<LPARAM>(&enumCtx));
    const bool hasNow = !enumCtx.names.empty();
    std::wstring namesNow;
    for (size_t i = 0; i < enumCtx.names.size(); ++i) {
        if (i > 0) namesNow += L", ";
        namesNow += enumCtx.names[i];
    }
    const bool prevHas = m_hasCompetingIme;
    const std::wstring prevNames = m_competingImeNames;
    const bool prevAutoYield = m_autoYieldedForConflict;
    const bool prevBypassed = m_isBypassed;

    m_hasCompetingIme = hasNow;
    m_competingImeNames = namesNow;
    m_autoYieldedForConflict = vielotus_tsf_guard::ShouldYieldForCompetingIme(
        static_cast<vielotus_tsf_guard::ConflictPolicy>(normPolicy),
        m_hasCompetingIme,
        m_hasManualProcessOverride
    );

    if (m_autoYieldedForConflict != prevAutoYield || m_hasCompetingIme != prevHas || m_competingImeNames != prevNames) {
        VieLotusWindowsPrefs prefs{};
        LoadVieLotusPrefs(prefs);
        bool perAppBypass = false;
        const bool hasPerAppPref = LoadPerAppBypassPreference(m_currentExeName.c_str(), perAppBypass);
        const bool activeAllowed = vielotus_tsf_guard::ResolveVietnameseModeAfterReload(
            m_hasManualProcessOverride,
            m_manualProcessVietnameseMode,
            hasPerAppPref,
            perAppBypass,
            m_isRemoteProcess,
            prefs.autoBypassRemoteApps,
            true
        );
        m_isBypassed = !activeAllowed || m_userPausedInProcess || m_autoYieldedForConflict;
        m_isVietnameseMode = (!m_isBypassed && m_typingLanguage == 0u);
#if defined(VIELOTUS_EMBEDDED_ENGINE)
        m_nativeEngine.setTypingLanguage(
            m_isBypassed
                ? vielotus_win::TypingLanguage::English
                : static_cast<vielotus_win::TypingLanguage>(m_typingLanguage)
        );
        m_nativeEngine.setLatinAutoAccent(m_isBypassed ? false : m_latinAutoAccent);
#endif
        if (m_isBypassed && !prevBypassed) {
            ResetComposingSession();
            ReleaseCompositionRefs();
        }
        UpdateLanguageBar(true, true);
    }
}

void CVieLotusTIP::TogglePauseInProcessFromUi(ITfContext *pic) {
    if (m_userPausedInProcess) {
        m_userPausedInProcess = false;
        if (m_autoYieldedForConflict) {
            m_hasManualProcessOverride = true;
            m_manualProcessVietnameseMode = true;
            m_autoYieldedForConflict = false;
        }
    } else if (m_autoYieldedForConflict) {
        m_hasManualProcessOverride = true;
        m_manualProcessVietnameseMode = true;
        m_autoYieldedForConflict = false;
    } else {
        m_userPausedInProcess = true;
    }
    ReloadUserPreferences(true);
    ResetComposingSession();
    if (pic) {
        EndActiveComposition(pic);
    } else if (m_pComposition) {
        EndActiveComposition(nullptr);
    } else {
        ReleaseCompositionRefs();
    }
    UpdateLanguageBar(true, true);
}

void CVieLotusTIP::SetTypingLanguageFromUi(uint32_t typingLanguage, ITfContext *pic) {
    const uint32_t normLang = NormalizeTypingLanguage(typingLanguage);
    const bool wasPausedOrYielded = m_userPausedInProcess || m_autoYieldedForConflict;
    m_typingLanguage = normLang;
    m_userPausedInProcess = false;
    m_autoYieldedForConflict = false;
    m_isBypassed = false;
    m_isVietnameseMode = (normLang == 0u);

    VieLotusWindowsPrefs prefs{};
    LoadVieLotusPrefs(prefs);
    bool existingPerAppBypass = false;
    const bool hasPerAppPref = LoadPerAppBypassPreference(m_currentExeName.c_str(), existingPerAppBypass);
    if (wasPausedOrYielded ||
        (normLang == 0u && vielotus_tsf_guard::ShouldRetainManualProcessOverrideOnUiToggle(m_isRemoteProcess, hasPerAppPref))) {
        m_hasManualProcessOverride = true;
        m_manualProcessVietnameseMode = true;
        if (normLang == 0u && hasPerAppPref) {
            SavePerAppBypassPreference(m_currentExeName.c_str(), false);
        }
    } else {
        m_hasManualProcessOverride = false;
    }

    if (vielotus_tsf_guard::ShouldPersistGlobalTypingLanguage(m_perAppLanguageMemory)) {
        ClearProcessLocalTypingLanguage();
        prefs.typingLanguage = normLang;
        prefs.vietnameseEnabled = (normLang == 0u);
        prefs.enabledLanguagesMask = NormalizeEnabledLanguagesMask(prefs.enabledLanguagesMask) | (1u << normLang);
        m_enabledLanguagesMask = prefs.enabledLanguagesMask;
        SaveVieLotusPrefs(prefs);
        m_lastSettingsRevision = LoadSettingsRevision();
        m_hasInitializedSettingsRevision = true;
        m_lastPrefsRevision = GetLocalPrefsRevision();
    } else {
        StoreProcessLocalTypingLanguage(normLang);
        m_lastPrefsRevision = GetLocalPrefsRevision();
        m_enabledLanguagesMask = NormalizeEnabledLanguagesMask(prefs.enabledLanguagesMask) | (1u << normLang);
        if (!IsRunningInAppContainer()) {
            SavePerAppLanguagePreference(m_currentExeName.c_str(), normLang);
        }
    }

#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.setTypingLanguage(static_cast<vielotus_win::TypingLanguage>(normLang));
    m_nativeEngine.setLatinAutoAccent(m_latinAutoAccent);
#endif

    ResetComposingSession();
    if (pic) {
        EndActiveComposition(pic);
    } else if (m_pComposition) {
        EndActiveComposition(nullptr);
    } else {
        ReleaseCompositionRefs();
    }
    UpdateLanguageBar(true);
    m_lastPrefsPollTick = GetTickCount64();

    HWND hSettings = FindWindowW(kSettingsWndClassName, nullptr);
    if (hSettings && IsWindow(hSettings)) {
        PostMessageW(hSettings, kWmVieLotusSyncPrefs, 0, 0);
    }
}

void CVieLotusTIP::CycleNextLanguageFromUi(ITfContext *pic, bool showHud) {
    const uint32_t nextLang = CycleNextEnabledLanguage(m_typingLanguage, m_enabledLanguagesMask);
    SetTypingLanguageFromUi(nextLang, pic);
    if (showHud && !m_isBypassed) {
        m_langHud.Show(
            GetFocusedContextWindow(),
            m_typingLanguage,
            m_isVniMode,
            m_smartBilingual,
            m_latinAutoAccent,
            m_toggleHotkeyMode,
            LoadUiLanguagePref()
        );
    }
}

void CVieLotusTIP::SetSmartBilingualFromUi(bool enabled) {
    ResetComposingSession();
    m_smartBilingual = enabled;
    VieLotusWindowsPrefs prefs{};
    LoadVieLotusPrefs(prefs);
    prefs.smartBilingual = enabled;
    SaveVieLotusPrefs(prefs, true);
    m_lastSettingsRevision = LoadSettingsRevision();
    m_hasInitializedSettingsRevision = true;
    m_lastPrefsRevision = GetLocalPrefsRevision();
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.setSmartBilingual(enabled);
#endif
    const auto &api = GetCApi();
    if (api.isValid && m_session) {
        api.set_smart_bilingual(m_session, enabled);
    }
    UpdateLanguageBar(true);
    m_lastPrefsPollTick = GetTickCount64();

    HWND hSettings = FindWindowW(kSettingsWndClassName, nullptr);
    if (hSettings && IsWindow(hSettings)) {
        PostMessageW(hSettings, kWmVieLotusSyncPrefs, 0, 0);
    }
}

void CVieLotusTIP::SetLatinAutoAccentFromUi(bool enabled) {
    m_latinAutoAccent = enabled;
    VieLotusWindowsPrefs prefs{};
    LoadVieLotusPrefs(prefs);
    prefs.latinAutoAccent = enabled;
    SaveVieLotusPrefs(prefs, true);
    m_lastSettingsRevision = LoadSettingsRevision();
    m_hasInitializedSettingsRevision = true;
    m_lastPrefsRevision = GetLocalPrefsRevision();
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.setLatinAutoAccent(enabled);
#endif
    UpdateLanguageBar(true);
    m_lastPrefsPollTick = GetTickCount64();

    HWND hSettings = FindWindowW(kSettingsWndClassName, nullptr);
    if (hSettings && IsWindow(hSettings)) {
        PostMessageW(hSettings, kWmVieLotusSyncPrefs, 0, 0);
    }
}

void CVieLotusTIP::ConvertClipboardFromUi(uint32_t charsetMode) {
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    const auto activeLang = static_cast<vielotus_win::TypingLanguage>(m_typingLanguage);
    if ((vielotus_win::WindowsNativeEngine::supportedClipboardModes(activeLang) & (1u << charsetMode)) == 0u) {
        return;
    }
    const uint32_t brokerCmd = vielotus_tsf_guard::ResolveBrokerClipboardCmdId(charsetMode);
    if (brokerCmd != 0u && TryInvokeSettingsBroker(brokerCmd)) {
        return;
    }
    if (IsRunningInAppContainer()) {
        return;
    }
    std::wstring settingsExe;
    if (!FindSettingsExecutablePath(settingsExe)) {
        return;
    }
    const WCHAR *param = nullptr;
    switch (charsetMode) {
    case 0u: param = L"--convert-clipboard-nfd"; break;
    case 1u: param = L"--convert-clipboard-tcvn3"; break;
    case 2u: param = L"--convert-clipboard-vni"; break;
    case 3u: param = L"--convert-clipboard-strip"; break;
    case 4u: param = L"--convert-clipboard-upper"; break;
    case 5u: param = L"--convert-clipboard-lower"; break;
    case 6u: param = L"--convert-clipboard-title"; break;
    case 7u: param = L"--convert-clipboard-to-tcvn3"; break;
    case 8u: param = L"--convert-clipboard-to-vni"; break;
    default: return;
    }
    ShellExecuteW(
        nullptr,
        L"open",
        settingsExe.c_str(),
        param,
        nullptr,
        SW_HIDE
    );
#else
    (void)charsetMode;
#endif
}

void CVieLotusTIP::OpenSettingsWindowFromTip() {
    ResetComposingSession();
    if (m_pComposition) {
        EndActiveComposition(nullptr);
    } else {
        ReleaseCompositionRefs();
    }

    HWND hExisting = FindWindowW(kSettingsWndClassName, nullptr);
    const bool hasExistingWindow = (hExisting != nullptr && IsWindow(hExisting) != FALSE);
    bool pipeWakeSucceeded = false;
    if (!hasExistingWindow) {
        pipeWakeSucceeded = TryWakeSettingsViaNamedPipe(50);
    }
    const bool isAppContainer = IsRunningInAppContainer();
    std::wstring settingsExe;
    const bool hasSettingsExe =
        (!hasExistingWindow && !pipeWakeSucceeded && !isAppContainer && FindSettingsExecutablePath(settingsExe));
    // Prefer direct ShellExecuteW on Win32 desktop hosts so the launched Settings window inherits
    // the user's foreground activation immediately (avoiding rpcss background-activation focus lock).
    // Reserve the COM LocalServer32 broker for AppContainer / UWP hosts (or as a fallback).
    bool comBrokerSucceeded = false;
    if (!hasExistingWindow && !pipeWakeSucceeded && (isAppContainer || !hasSettingsExe)) {
        comBrokerSucceeded = TryInvokeSettingsBroker(vielotus_broker::kBrokerCmdOpenSettings);
    }

    const auto plan = vielotus_tsf_guard::PlanSettingsLaunchWithBroker(
        hasExistingWindow,
        pipeWakeSucceeded,
        comBrokerSucceeded,
        isAppContainer,
        hasSettingsExe
    );

    switch (plan) {
    case vielotus_tsf_guard::BrokerLaunchAction::PostToExistingWindow: {
        DWORD targetPid = 0;
        if (GetWindowThreadProcessId(hExisting, &targetPid) != 0 && targetPid != 0) {
            AllowSetForegroundWindow(targetPid);
        }
        // VieLotusSettings.exe allows kWmVieLotusShowSettings across compatible UIPI and brings itself to front.
        if (!PostMessageW(hExisting, kWmVieLotusShowSettings, 0, 0)) {
            if (!TryWakeSettingsViaNamedPipe(50)) {
                TryInvokeSettingsBroker(vielotus_broker::kBrokerCmdOpenSettings);
            }
        }
        break;
    }
    case vielotus_tsf_guard::BrokerLaunchAction::WakeViaNamedPipe:
    case vielotus_tsf_guard::BrokerLaunchAction::ActivateComBroker:
        break;
    case vielotus_tsf_guard::BrokerLaunchAction::LaunchSettingsExe: {
        AllowSetForegroundWindow(ASFW_ANY);
        HINSTANCE hExec = ShellExecuteW(
            nullptr,
            L"open",
            settingsExe.c_str(),
            L"--settings",
            nullptr,
            SW_SHOWNORMAL
        );
        if (reinterpret_cast<INT_PTR>(hExec) <= 32) {
            TryInvokeSettingsBroker(vielotus_broker::kBrokerCmdOpenSettings);
        }
        break;
    }
    case vielotus_tsf_guard::BrokerLaunchAction::SkipUnavailable:
        break;
    }
}

void CVieLotusTIP::OpenResolveConflictsFromTip() {
    ResetComposingSession();
    if (m_pComposition) {
        EndActiveComposition(nullptr);
    } else {
        ReleaseCompositionRefs();
    }
    const bool isAppContainer = IsRunningInAppContainer();
    std::wstring settingsExe;
    if (!isAppContainer && FindSettingsExecutablePath(settingsExe)) {
        AllowSetForegroundWindow(ASFW_ANY);
        HINSTANCE hExec = ShellExecuteW(
            nullptr,
            L"open",
            settingsExe.c_str(),
            L"--resolve-conflicts",
            nullptr,
            SW_SHOWNORMAL
        );
        if (reinterpret_cast<INT_PTR>(hExec) > 32) {
            return;
        }
    }
    TryInvokeSettingsBroker(vielotus_broker::kBrokerCmdResolveConflicts);
}

void CVieLotusTIP::HandleLangBarMenuSelect(UINT wID) {
    using vielotus_tsf_guard::LangBarMenuAction;
    switch (vielotus_tsf_guard::ResolveLangBarMenuAction(static_cast<uint32_t>(wID))) {
    case LangBarMenuAction::ResolveConflict:
        OpenResolveConflictsFromTip();
        break;
    case LangBarMenuAction::TogglePause:
        TogglePauseInProcessFromUi(nullptr);
        break;
    case LangBarMenuAction::SetVietnamese:
        SetTypingLanguageFromUi(0u, nullptr);
        break;
    case LangBarMenuAction::SetEnglish:
        SetTypingLanguageFromUi(1u, nullptr);
        break;
    case LangBarMenuAction::SetTypingLanguage:
        SetTypingLanguageFromUi(static_cast<uint32_t>(wID) - vielotus_tsf_guard::kLangBarCmdLangBase, nullptr);
        break;
    case LangBarMenuAction::CycleNextLanguage:
        CycleNextLanguageFromUi(nullptr, false);
        break;
    case LangBarMenuAction::ToggleSmartBilingual:
        SetSmartBilingualFromUi(!m_smartBilingual);
        break;
    case LangBarMenuAction::ToggleLatinAutoAccent:
        SetLatinAutoAccentFromUi(!m_latinAutoAccent);
        break;
    case LangBarMenuAction::ConvertClipboardNfd:
        ConvertClipboardFromUi(0u);
        break;
    case LangBarMenuAction::ConvertClipboardTcvn3:
        ConvertClipboardFromUi(1u);
        break;
    case LangBarMenuAction::ConvertClipboardVni:
        ConvertClipboardFromUi(2u);
        break;
    case LangBarMenuAction::ConvertClipboard: {
        const uint32_t mode = vielotus_tsf_guard::ResolveLangBarClipboardCharsetMode(static_cast<uint32_t>(wID));
        if (mode != 0xFFFFFFFFu) {
            ConvertClipboardFromUi(mode);
        }
        break;
    }
    case LangBarMenuAction::SetTelex:
        ApplyVniMode(false, true);
        m_lastInputMethodRevision = LoadInputMethodRevision();
        m_hasInitializedImRevision = true;
        m_lastPrefsPollTick = GetTickCount64();
        NotifySettingsWindowInputMethodChanged(false);
        UpdateLanguageBar(true);
        break;
    case LangBarMenuAction::SetVni:
        ApplyVniMode(true, true);
        m_lastInputMethodRevision = LoadInputMethodRevision();
        m_hasInitializedImRevision = true;
        m_lastPrefsPollTick = GetTickCount64();
        NotifySettingsWindowInputMethodChanged(true);
        UpdateLanguageBar(true);
        break;
    case LangBarMenuAction::OpenSettings:
        OpenSettingsWindowFromTip();
        break;
    case LangBarMenuAction::None:
        break;
    }
}

void CVieLotusTIP::CleanSession() {
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    m_nativeEngine.reset();
#endif
    const auto &api = GetCApi();
    if (m_session && api.isValid) {
        api.destroy_session(m_session);
        m_session = nullptr;
    }
    ReleaseCompositionRefs();
}

STDMETHODIMP CVieLotusTIP::Activate(ITfThreadMgr *ptim, TfClientId tid) {
    return ActivateEx(ptim, tid, 0);
}

STDMETHODIMP CVieLotusTIP::ActivateEx(ITfThreadMgr *ptim, TfClientId tid, DWORD dwFlags) {
    (void)dwFlags;
    if (!ptim) return E_INVALIDARG;
    TipRefGuard refGuard(this);
    try {
    if (m_pThreadMgr) {
        Deactivate();
    }

    m_pThreadMgr = ptim;
    m_pThreadMgr->AddRef();
    m_tfClientId = tid;
    m_isActive = true;

    m_inActivateEx = true;
    InitSession();
    RefreshCompetingImeStatus(false);
    m_inActivateEx = false;
    EnsureDisplayAttributeGuidAtom();

    // 1. Advise KeyEventSink
    ITfKeystrokeMgr *pKeystrokeMgr = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void **>(&pKeystrokeMgr)))) {
        pKeystrokeMgr->AdviseKeyEventSink(m_tfClientId, static_cast<ITfKeyEventSink *>(this), TRUE);
        pKeystrokeMgr->Release();
    }

    // 2. Advise ThreadMgrEventSink & ActiveLanguageProfileNotifySink
    ITfSource *pSource = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&pSource)))) {
        pSource->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink *>(this), &m_dwThreadMgrEventSinkCookie);
        pSource->AdviseSink(IID_ITfActiveLanguageProfileNotifySink, static_cast<ITfActiveLanguageProfileNotifySink *>(this), &m_dwProfileNotifySinkCookie);
        pSource->Release();
    }

    // 3. Register Taskbar Input Indicator button (GUID_LBI_INPUTMODE — fail-safe)
    InitLanguageBar();

    // 4. Advise ITfFunctionProvider (ITfFnConfigure for Windows Settings -> Keyboard options)
    ITfSourceSingle *pSourceSingle = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfSourceSingle_Compat, reinterpret_cast<void **>(&pSourceSingle))) && pSourceSingle) {
        if (SUCCEEDED(pSourceSingle->AdviseSingleSink(
                m_tfClientId,
                IID_ITfFunctionProvider_Compat,
                static_cast<ITfFunctionProvider *>(this)))) {
            m_advisedFunctionProvider = true;
        }
        pSourceSingle->Release();
    }

    return S_OK;
    } catch (...) {
        m_inActivateEx = false;
        Deactivate();
        return E_FAIL;
    }
}

STDMETHODIMP CVieLotusTIP::Deactivate() {
    TipRefGuard refGuard(this);
    m_isActive = false;
    if (!m_pThreadMgr) return S_OK;
    try {

    // Remove Language Bar button & FunctionProvider before releasing m_pThreadMgr so no COM ref keeps VieLotusTIP.dll pinned
    if (m_advisedFunctionProvider) {
        ITfSourceSingle *pSourceSingle = nullptr;
        if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfSourceSingle_Compat, reinterpret_cast<void **>(&pSourceSingle))) && pSourceSingle) {
            pSourceSingle->UnadviseSingleSink(m_tfClientId, IID_ITfFunctionProvider_Compat);
            pSourceSingle->Release();
        }
        m_advisedFunctionProvider = false;
    }
    m_langHud.Destroy();
    UninitLanguageBar();

    // 1. Unadvise KeyEventSink
    ITfKeystrokeMgr *pKeystrokeMgr = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void **>(&pKeystrokeMgr)))) {
        pKeystrokeMgr->UnadviseKeyEventSink(m_tfClientId);
        pKeystrokeMgr->Release();
    }

    // 2. Unadvise ThreadMgrEventSink & ActiveLanguageProfileNotifySink
    ITfSource *pSource = nullptr;
    if (SUCCEEDED(m_pThreadMgr->QueryInterface(IID_ITfSource, reinterpret_cast<void **>(&pSource)))) {
        if (m_dwThreadMgrEventSinkCookie != TF_INVALID_COOKIE) {
            pSource->UnadviseSink(m_dwThreadMgrEventSinkCookie);
            m_dwThreadMgrEventSinkCookie = TF_INVALID_COOKIE;
        }
        if (m_dwProfileNotifySinkCookie != TF_INVALID_COOKIE) {
            pSource->UnadviseSink(m_dwProfileNotifySinkCookie);
            m_dwProfileNotifySinkCookie = TF_INVALID_COOKIE;
        }
        pSource->Release();
    }

    CleanSession();
    m_isSensitiveInputScope = false;

    m_pThreadMgr->Release();
    m_pThreadMgr = nullptr;
    m_tfClientId = TF_CLIENTID_NULL;

    return S_OK;
    } catch (...) {
        CleanSession();
        if (m_pThreadMgr) {
            m_pThreadMgr->Release();
            m_pThreadMgr = nullptr;
        }
        m_tfClientId = TF_CLIENTID_NULL;
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnSetFocus(BOOL fForeground) {
    TipRefGuard refGuard(this);
    try {
    if (fForeground) {
        ReloadUserPreferences();
        RefreshCompetingImeStatus(false);
        SyncActiveLanguageProfile();
        UpdateLanguageBar(true);
        if (m_pThreadMgr) {
            ITfDocumentMgr *pFocusDim = nullptr;
            if (SUCCEEDED(m_pThreadMgr->GetFocus(&pFocusDim)) && pFocusDim) {
                RefreshSensitiveInputScopeForDocument(pFocusDim);
                pFocusDim->Release();
            } else {
                m_isSensitiveInputScope = false;
            }
        }
    } else {
        m_isSensitiveInputScope = false;
    }
    ReleaseCompositionRefs();
    ResetComposingSession();
    return S_OK;
    } catch (...) {
        ReleaseCompositionRefs();
        ResetComposingSession();
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) {
    if (!pfEaten) return E_POINTER;
    *pfEaten = FALSE;
    TipRefGuard refGuard(this);
    try {


    SyncPreferencesIfStale(false, true);

    const bool hasCtrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool hasShift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool hasAlt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool hasWin = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
    const bool contextReadOnly = IsTargetContextReadOnly(pic);

    const auto hotkey = vielotus_tsf_guard::ClassifyHotkey(
        static_cast<uint32_t>(wParam),
        hasCtrl,
        hasShift,
        hasAlt,
        hasWin,
        m_isVietnameseMode,
        contextReadOnly,
        static_cast<vielotus_tsf_guard::ToggleHotkeyMode>(m_toggleHotkeyMode),
        m_isBypassed,
        m_enabledLanguagesMask
    );
    if (hotkey != vielotus_tsf_guard::HotkeyKind::None) {
        *pfEaten = TRUE;
        return S_OK;
    }

    if (m_isBypassed) return S_OK;

    const bool contextSensitive = vielotus_tsf_guard::ShouldBypassSensitiveField(
        IsWin32EditPasswordFocused(),
        m_isSensitiveInputScope
    );
    if (contextReadOnly || contextSensitive) {
        if (IsComposingSession() || HasActiveWordSession()) {
            ResetComposingSession();
            ReleaseCompositionRefs();
        }
        return S_OK;
    }

    // Bare modifier / lock keys (Shift, Ctrl, Alt, Win, CapsLock, NumLock, ScrollLock) -> touch nothing
    if (IsBareModifierOrToggleKey(wParam)) {
        return S_OK;
    }

    // Non-Vietnamese Global Keyboard mode (EN, ES, PT, FR, DE, ID, IT):
    // Pass through 100% of typing keys untouched; only intercept a boundary key when
    // it triggers Auto-Fix/Auto-Accent/Macro replacement, or Backspace for 1-step undo.
    if (m_typingLanguage != 0u) {
        if (hasCtrl || hasAlt || hasWin) {
            const bool isPlainCtrl = hasCtrl && !hasAlt && !hasWin;
            if (isPlainCtrl && (wParam == 'A' || wParam == 'V' || wParam == 'X' ||
                                wParam == 'Z' || wParam == 'Y' || wParam == 'L')) {
                ResetComposingSession();
            }
            return S_OK;
        }
        if (IsNavigationOrLineBreakKey(wParam)) {
            ResetComposingSession();
            EndActiveComposition(pic);
            return S_OK;
        }
        if (wParam == VK_BACK) {
            if (HasLatinPendingUndoSession()) {
                *pfEaten = TRUE;
            } else {
                FeedBackspaceSession();
            }
            return S_OK;
        }
        if ((wParam >= 'A' && wParam <= 'Z') || IsPrintableNonAlphaVk(wParam)) {
            WCHAR ch = 0;
            if (TranslatePassiveKey(wParam, lParam, ch) == PassiveKeyKind::AsciiPrintable) {
                if (WillLatinBoundaryReplaceSession(static_cast<uint32_t>(ch))) {
                    *pfEaten = TRUE;
                    return S_OK;
                }
                FeedCharSession(static_cast<uint32_t>(ch));
                return S_OK;
            }
            ResetComposingSession();
            return S_OK;
        }
        return S_OK;
    }

    // Modifier combinations (Ctrl, Alt, Win) -> never eat (avoid VK_PROCESSKEY), sync session/context
    if (hasCtrl || hasAlt || hasWin) {
        const bool isPlainCtrl = hasCtrl && !hasAlt && !hasWin;
        if (isPlainCtrl && (wParam == 'A' || wParam == 'V' || wParam == 'X' ||
                            wParam == 'Z' || wParam == 'Y' || wParam == 'L')) {
            ResetComposingSession();
        } else if (!isPlainCtrl && !hasCtrl) {
            ResetComposingSession();
        } else {
            // AltGr (Ctrl+Alt+<key>) or non-destructive Ctrl+<key> (e.g. Ctrl+C, Ctrl+S):
            // end current composing word while preserving sentence context.
            ClearWordStateSession();
        }
        EndActiveComposition(pic);
        return S_OK;
    }

    // Navigation / Enter / Tab / Escape / Delete / Insert / Function keys, and CJK IME switch keys
    // (JIS Kana/Kanji/Convert/NonConvert/Hankaku-Zenkaku/Eisu, Korean Hangul/Hanja) -> never eat,
    // end active composition cleanly and reset session so OS / CJK IME switch works seamlessly.
    if (IsNavigationOrLineBreakKey(wParam) || vielotus_tsf_guard::IsImeModeSwitchVk(static_cast<uint32_t>(wParam))) {
        ResetComposingSession();
        EndActiveComposition(pic);
        return S_OK;
    }

    SyncWin32EditCaretBeforeKey();

    const bool isComposing = IsComposingSession();
    const bool hasActiveWord = HasActiveWordSession();

    // Backspace: eat when composing (including post-space re-arm); passively clear delimiter flags when idle
    if (wParam == VK_BACK) {
        if (isComposing) {
            *pfEaten = TRUE;
        } else {
            ClearWordStateSession();
            EndActiveComposition(pic);
            FeedCharSession(static_cast<uint32_t>(L' '));
        }
        return S_OK;
    }

    // Eat candidate alphabetic typing keys
    // Note: Profile synchronization runs on focus change (`OnSetFocus`) and taskbar switch (`OnActivated`),
    // never on the keystroke path (`OnTestKeyDown`), avoiding Registry and COM overhead during typing.
    if (wParam >= 'A' && wParam <= 'Z') {
        *pfEaten = TRUE;
        return S_OK;
    }

    // Printable non-alphabetic keys (Space, '0'..'9', shifted symbols '!'..')', OEM punctuation, Numpad)
    if (IsPrintableNonAlphaVk(wParam)) {
        WCHAR ch = 0;
        const PassiveKeyKind kind = TranslatePassiveKey(wParam, lParam, ch);
        if (kind == PassiveKeyKind::AsciiPrintable) {
            if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z')) {
                *pfEaten = TRUE;
                return S_OK;
            }
            const bool isNumpadDigit = vielotus_tsf_guard::IsNumpadDigitVk(static_cast<uint32_t>(wParam));
            // If the current thread's HKL still uses legacy KBDVNTC.DLL (0x042A042A),
            // eat all non-space printable ASCII keys so Windows TranslateMessage never maps
            // '1'..'0' or '['/']'/'=' to 'ă','â','ê','ô','̀','̉','̃','́','̣','đ','ư','ơ','₫'.
            if (wParam != VK_SPACE && !isNumpadDigit && IsCurrentThreadLegacyVntcHkl()) {
                *pfEaten = TRUE;
                return S_OK;
            }
            if (hasActiveWord) {
                if (m_isVniMode && isNumpadDigit) {
                    // Numpad 0-9 in VNI always commits active word and passes through as a literal digit
                    ClearWordStateSession();
                    EndActiveComposition(pic);
                    FeedCharSession(static_cast<uint32_t>(ch));
                    return S_OK;
                }
                const bool isVniDigit = vielotus_tsf_guard::IsVniDigitModifierKey(
                    m_isVniMode,
                    static_cast<uint32_t>(wParam),
                    static_cast<uint32_t>(ch)
                );
                const bool isTelexDigitRestore = (!m_isVniMode && ch >= L'0' && ch <= L'9' && WillRestoreOnTelexDigitSession());
                const bool isBoundary = IsEngineBoundaryPunctuation(ch);
                if (isVniDigit || isBoundary || isTelexDigitRestore || m_session != nullptr) {
                    *pfEaten = TRUE;
                    return S_OK;
                }
                // Non-boundary symbol/digit in Telex mode (e.g. '2' in "v2", '@' in "user@"):
                // passively clear word state & update m_afterDigit without eating the keystroke.
                FeedCharSession(static_cast<uint32_t>(ch));
                EndActiveComposition(pic);
                return S_OK;
            }
            // Idle (!hasActiveWord): if in VNI mode on a classic Win32 Edit control, eat top-row VNI digits '0'..'9'
            // so OnKeyDown can attempt post-navigation word rehydration (or insert the literal digit).
            if (vielotus_tsf_guard::IsVniDigitModifierKey(
                    m_isVniMode,
                    static_cast<uint32_t>(wParam),
                    static_cast<uint32_t>(ch)
                ) && IsClassicWin32EditControl(GetFocus())) {
                *pfEaten = TRUE;
                return S_OK;
            }
            // Otherwise passively track leading '/', digits '0'..'9', and tech delimiters '_', '\'
            // while leaving *pfEaten = FALSE so the host app receives the native key event untouched.
            FeedCharSession(static_cast<uint32_t>(ch));
            return S_OK;
        } else if (kind == PassiveKeyKind::NonAsciiOrDeadKey && (hasActiveWord || isComposing)) {
            ClearWordStateSession();
            if (hasActiveWord) {
                EndActiveComposition(pic);
            }
            return S_OK;
        }
    }

    return S_OK;
    } catch (...) {
        ReleaseCompositionRefs();
        ResetComposingSession();
        *pfEaten = FALSE;
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) {
    if (!pfEaten) return E_POINTER;
    *pfEaten = FALSE;
    TipRefGuard refGuard(this);
    try {


    SyncPreferencesIfStale(false, true);

    const bool hasCtrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool hasShift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool hasAlt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool hasWin = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
    const bool contextReadOnly = IsTargetContextReadOnly(pic);

    const auto hotkey = vielotus_tsf_guard::ClassifyHotkey(
        static_cast<uint32_t>(wParam),
        hasCtrl,
        hasShift,
        hasAlt,
        hasWin,
        m_isVietnameseMode,
        contextReadOnly,
        static_cast<vielotus_tsf_guard::ToggleHotkeyMode>(m_toggleHotkeyMode),
        m_isBypassed,
        m_enabledLanguagesMask
    );

    // Hotkey toggle: active language switch hotkey when enabled and not bypassed; eat repeats without re-toggling
    if (hotkey == vielotus_tsf_guard::HotkeyKind::ToggleVietnamese) {
        const bool isKeyRepeat = vielotus_tsf_guard::IsKeyRepeatLParam(static_cast<uint64_t>(lParam));
        if (vielotus_tsf_guard::ShouldExecuteHotkeyOnKeyDown(hotkey, isKeyRepeat)) {
            SyncPreferencesIfStale(true, true);
            CycleNextLanguageFromUi(pic, true);
        }
        *pfEaten = TRUE;
        return S_OK;
    }

    // Hotkey: Ctrl + Shift + S -> Open SenBoard Settings Window
    if (hotkey == vielotus_tsf_guard::HotkeyKind::OpenSettings) {
        OpenSettingsWindowFromTip();
        *pfEaten = TRUE;
        return S_OK;
    }

    if (m_isBypassed) {
        if (m_pComposition) {
            if (pic) {
                EndActiveComposition(pic);
            } else {
                ReleaseCompositionRefs();
            }
        }
        return S_OK;
    }

    const bool contextSensitive = vielotus_tsf_guard::ShouldBypassSensitiveField(
        IsWin32EditPasswordFocused(),
        m_isSensitiveInputScope
    );
    if (contextSensitive) {
        if (IsComposingSession() || HasActiveWordSession()) {
            ResetComposingSession();
            ReleaseCompositionRefs();
        }
        if (m_pComposition) {
            if (pic) {
                EndActiveComposition(pic);
            } else {
                ReleaseCompositionRefs();
            }
        }
        return S_OK;
    }

    if (m_typingLanguage != 0u) {
        if (contextReadOnly || !pic || IsBareModifierOrToggleKey(wParam) || hasCtrl || hasAlt || hasWin) {
            return S_OK;
        }
        if (IsNavigationOrLineBreakKey(wParam)) {
            ResetComposingSession();
            EndActiveComposition(pic);
            return S_OK;
        }
        if (wParam == VK_BACK) {
            if (HasLatinPendingUndoSession()) {
                const int32_t action = FeedBackspaceSession();
                if (action == VIELOTUS_ACTION_REPLACE) {
                    const int32_t bs = GetLastBackspacesSession();
                    const char *replacement = GetLastTextSession();
                    const auto outcome = ExecuteEditSession(pic, bs, Utf8ToWide(replacement), false);
                    ApplyEditOutcome(outcome, pfEaten);
                }
            }
            return S_OK;
        }
        BYTE keyState[256];
        if (!GetKeyboardState(keyState)) {
            return S_OK;
        }
        WCHAR chBuf[4] = {0};
        int toAsciiRes = ToUnicodeEx(static_cast<UINT>(wParam), HIWORD(lParam) & 0xFF, keyState, chBuf, 4, 0, GetUsQwertyHkl());
        if (toAsciiRes == 1 && chBuf[0] >= 32 && chBuf[0] <= 126) {
            const uint32_t codePoint = static_cast<uint32_t>(chBuf[0]);
            const int32_t action = FeedCharSession(codePoint);
            if (action == VIELOTUS_ACTION_COMMIT) {
                const char *committed = GetLastCommitDiffTextSession();
                const int32_t bs = GetLastCommitDiffBackspacesSession();
                std::wstring wCommitted = Utf8ToWide(committed);
                wCommitted += chBuf[0];
                const auto outcome = ExecuteEditSession(pic, bs, wCommitted, true);
                ApplyEditOutcome(outcome, pfEaten);
            }
        }
        return S_OK;
    }

    if (contextReadOnly || !pic) {
        if (IsComposingSession() || HasActiveWordSession()) {
            ResetComposingSession();
            ReleaseCompositionRefs();
        }
        return S_OK;
    }

    if (IsBareModifierOrToggleKey(wParam)) {
        return S_OK;
    }

    // Modifiers -> sync session/context and pass through
    if (hasCtrl || hasAlt || hasWin) {
        const bool isPlainCtrl = hasCtrl && !hasAlt && !hasWin;
        if (isPlainCtrl && (wParam == 'A' || wParam == 'V' || wParam == 'X' ||
                            wParam == 'Z' || wParam == 'Y' || wParam == 'L')) {
            ResetComposingSession();
        } else if (!isPlainCtrl && !hasCtrl) {
            ResetComposingSession();
        } else {
            ClearWordStateSession();
        }
        EndActiveComposition(pic);
        return S_OK;
    }

    SyncWin32EditCaretBeforeKey();

    // Backspace handling
    if (wParam == VK_BACK) {
        if (IsComposingSession()) {
            int32_t action = FeedBackspaceSession();
            if (action == VIELOTUS_ACTION_RESET) {
                ClearWordStateSession();
                const auto outcome = ExecuteEditSession(pic, 1, L"", false);
                ApplyEditOutcome(outcome, pfEaten);
            } else {
                int32_t bs = GetLastBackspacesSession();
                const char *replacement = GetLastTextSession();
                std::wstring wText = Utf8ToWide(replacement);
                const auto outcome = ExecuteEditSession(pic, bs, wText, false);
                ApplyEditOutcome(outcome, pfEaten);
            }
            return S_OK;
        }
        return S_OK;
    }

    // Navigation / Enter / Escape / Tab / Delete / Function keys, and CJK IME switch keys ->
    // reset full session, end composition cleanly, and let host / OS handle key.
    if (IsNavigationOrLineBreakKey(wParam) || vielotus_tsf_guard::IsImeModeSwitchVk(static_cast<uint32_t>(wParam))) {
        ResetComposingSession();
        EndActiveComposition(pic);
        return S_OK;
    }

    // Translate virtual key to character using the thread's real keyboard layout (preserving JIS,
    // AZERTY, QWERTZ, UK ISO, Dvorak, Colemak), falling back to US QWERTY (00000409) only when
    // legacy KBDVNTC.DLL (0x042A042A) is active.
    BYTE keyState[256];
    if (!GetKeyboardState(keyState)) {
        return S_OK;
    }
    WCHAR chBuf[4] = {0};
    int toAsciiRes = ToUnicodeEx(static_cast<UINT>(wParam), HIWORD(lParam) & 0xFF, keyState, chBuf, 4, 0, GetEffectiveTranslationHkl());

    if (toAsciiRes == 1 && chBuf[0] >= 32 && chBuf[0] <= 126) {
        uint32_t codePoint = static_cast<uint32_t>(chBuf[0]);
        int32_t action = TryRehydrateWin32EditBeforeFeed(codePoint)
            ? VIELOTUS_ACTION_REPLACE
            : FeedCharSession(codePoint);

        if (action == VIELOTUS_ACTION_COMMIT) {
            const char *committed = GetLastCommitDiffTextSession();
            int32_t bs = GetLastCommitDiffBackspacesSession();
            std::wstring wCommitted = Utf8ToWide(committed);
            wCommitted += chBuf[0]; // Append boundary key
            const auto outcome = ExecuteEditSession(pic, bs, wCommitted, true);
            ApplyEditOutcome(outcome, pfEaten);
            return S_OK;
        } else if (action == VIELOTUS_ACTION_REPLACE) {
            int32_t bs = GetLastBackspacesSession();
            const char *replacement = GetLastTextSession();
            std::wstring wText = Utf8ToWide(replacement);
            const auto outcome = ExecuteEditSession(pic, bs, wText, false);
            ApplyEditOutcome(outcome, pfEaten);
            return S_OK;
        } else {
            // CONSUMED or PASS_THROUGH after OnTestKeyDown ate the key: insert character directly
            std::wstring wText(1, chBuf[0]);
            const auto outcome = ExecuteEditSession(pic, 0, wText, !IsComposingSession());
            ApplyEditOutcome(outcome, pfEaten);
            return S_OK;
        }
    } else if (toAsciiRes > 0) {
        // Non-ASCII character produced by an eaten key (e.g. non-Latin keyboard layout on 'A'..'Z'):
        // clear Vietnamese word state and insert the translated UTF-16 sequence so the character is never swallowed.
        ClearWordStateSession();
        std::wstring wText(chBuf, static_cast<size_t>(toAsciiRes));
        const auto outcome = ExecuteEditSession(pic, 0, wText, true);
        ApplyEditOutcome(outcome, pfEaten);
        return S_OK;
    }

    return S_OK;
    } catch (...) {
        ReleaseCompositionRefs();
        ResetComposingSession();
        *pfEaten = FALSE;
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) {
    (void)pic;
    (void)wParam;
    (void)lParam;
    if (pfEaten) *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP CVieLotusTIP::OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) {
    (void)pic;
    (void)wParam;
    (void)lParam;
    if (pfEaten) *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP CVieLotusTIP::OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten) {
    (void)pic;
    (void)rguid;
    if (pfEaten) *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP CVieLotusTIP::OnInitDocumentMgr(ITfDocumentMgr *pdim) {
    (void)pdim;
    return S_OK;
}

STDMETHODIMP CVieLotusTIP::OnUninitDocumentMgr(ITfDocumentMgr *pdim) {
    (void)pdim;
    return S_OK;
}

void CVieLotusTIP::RefreshSensitiveInputScopeForContext(ITfContext *pic) {
    m_isSensitiveInputScope = false;
    if (!pic || !m_isActive || m_tfClientId == TF_CLIENTID_NULL) {
        return;
    }
    CInputScopeProbeSession *pProbe = new (std::nothrow) CInputScopeProbeSession(pic, &m_isActive);
    if (!pProbe) {
        return;
    }
    HRESULT hrSession = S_OK;
    HRESULT hrReq = pic->RequestEditSession(
        m_tfClientId,
        pProbe,
        TF_ES_SYNC | TF_ES_READ,
        &hrSession
    );
    if (SUCCEEDED(hrReq) && SUCCEEDED(hrSession) && pProbe->WasExecuted()) {
        m_isSensitiveInputScope = pProbe->IsSensitiveScope();
    }
    pProbe->Release();
}

void CVieLotusTIP::RefreshSensitiveInputScopeForDocument(ITfDocumentMgr *pdim) {
    m_isSensitiveInputScope = false;
    if (!pdim) {
        return;
    }
    ITfContext *pTop = nullptr;
    if (SUCCEEDED(pdim->GetTop(&pTop)) && pTop) {
        RefreshSensitiveInputScopeForContext(pTop);
        pTop->Release();
    }
}

STDMETHODIMP CVieLotusTIP::OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus) {
    TipRefGuard refGuard(this);
    try {
    if (pdimFocus != nullptr && pdimFocus == pdimPrevFocus) {
        if (SyncPreferencesIfStale(true, true)) {
            SyncActiveLanguageProfile();
        }
        RefreshSensitiveInputScopeForDocument(pdimFocus);
        return S_OK;
    }
    if (pdimFocus != nullptr) {
        if (SyncPreferencesIfStale(true, true)) {
            SyncActiveLanguageProfile();
        }
        RefreshCompetingImeStatus(false);
        UpdateLanguageBar(false);
        RefreshSensitiveInputScopeForDocument(pdimFocus);
    } else {
        m_isSensitiveInputScope = false;
    }
    ReleaseCompositionRefs();
    ResetComposingSession();
    return S_OK;
    } catch (...) {
        m_isSensitiveInputScope = false;
        ReleaseCompositionRefs();
        ResetComposingSession();
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnPushContext(ITfContext *pic) {
    TipRefGuard refGuard(this);
    try {
    ITfContext *pFocusTop = nullptr;
    if (m_pThreadMgr) {
        ITfDocumentMgr *pFocusDim = nullptr;
        if (SUCCEEDED(m_pThreadMgr->GetFocus(&pFocusDim)) && pFocusDim) {
            pFocusDim->GetTop(&pFocusTop);
            pFocusDim->Release();
        }
    }
    const bool isFocusedTop = (pFocusTop != nullptr && pic == pFocusTop);
    const bool shouldReset = vielotus_tsf_guard::ShouldResetCompositionOnPushContext(
        m_pCompositionContext != nullptr,
        (m_pCompositionContext != nullptr && pFocusTop == m_pCompositionContext),
        pFocusTop != nullptr,
        isFocusedTop
    );
    if (pFocusTop) {
        pFocusTop->Release();
    }
    if (isFocusedTop) {
        RefreshSensitiveInputScopeForContext(pic);
    }
    if (shouldReset) {
        ReleaseCompositionRefs();
        ResetComposingSession();
    }
    return S_OK;
    } catch (...) {
        ReleaseCompositionRefs();
        ResetComposingSession();
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnPopContext(ITfContext *pic) {
    TipRefGuard refGuard(this);
    try {
    ITfContext *pFocusTop = nullptr;
    if (m_pThreadMgr) {
        ITfDocumentMgr *pFocusDim = nullptr;
        if (SUCCEEDED(m_pThreadMgr->GetFocus(&pFocusDim)) && pFocusDim) {
            pFocusDim->GetTop(&pFocusTop);
            pFocusDim->Release();
        }
    }
    const bool poppingFocusedTop = (pFocusTop != nullptr && pic == pFocusTop);
    const bool shouldReset = vielotus_tsf_guard::ShouldResetCompositionOnPopContext(
        m_pCompositionContext != nullptr,
        (m_pCompositionContext != nullptr && pic == m_pCompositionContext),
        pFocusTop != nullptr,
        poppingFocusedTop
    );
    if (pFocusTop && !poppingFocusedTop) {
        RefreshSensitiveInputScopeForContext(pFocusTop);
    } else {
        m_isSensitiveInputScope = false;
    }
    if (pFocusTop) {
        pFocusTop->Release();
    }
    if (shouldReset) {
        ReleaseCompositionRefs();
        ResetComposingSession();
    }
    return S_OK;
    } catch (...) {
        ReleaseCompositionRefs();
        ResetComposingSession();
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnActivated(REFCLSID clsid, REFGUID guidProfile, BOOL fActivated) {
    (void)guidProfile;
    TipRefGuard refGuard(this);
    try {
    if (fActivated && IsEqualCLSID(clsid, CLSID_VieLotusTIP)) {
        ReloadUserPreferences(true);
        RefreshCompetingImeStatus(false);
        m_lastInputMethodRevision = LoadInputMethodRevision();
        m_hasInitializedImRevision = true;
        m_lastPrefsPollTick = GetTickCount64();
        UpdateLanguageBar(true);
    }
    return S_OK;
    } catch (...) {
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition *pComposition) {
    (void)ecWrite;
    TipRefGuard refGuard(this);
    try {
    if (m_pComposition && (!pComposition || m_pComposition == pComposition)) {
        ReleaseCompositionRefs();
        ClearWordStateSession();
    }
    return S_OK;
    } catch (...) {
        ReleaseCompositionRefs();
        ClearWordStateSession();
        return S_OK;
    }
}

STDMETHODIMP CVieLotusTIP::GetType(GUID *pguid) {
    if (!pguid) return E_INVALIDARG;
    *pguid = CLSID_VieLotusTIP;
    return S_OK;
}

STDMETHODIMP CVieLotusTIP::GetDescription(BSTR *pbstrDesc) {
    if (!pbstrDesc) return E_INVALIDARG;
    *pbstrDesc = SysAllocString(L"SenBoard");
    return (*pbstrDesc != nullptr) ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CVieLotusTIP::GetFunction(REFGUID rguid, REFIID riid, IUnknown **ppunk) {
    if (!ppunk) return E_INVALIDARG;
    *ppunk = nullptr;
    if ((IsEqualGUID(rguid, GUID_NULL) || IsEqualGUID(rguid, CLSID_VieLotusTIP)) &&
        (IsEqualIID(riid, IID_ITfFnConfigure_Compat) ||
         IsEqualIID(riid, IID_ITfFunction_Compat) ||
         IsEqualIID(riid, IID_IUnknown))) {
        ITfFnConfigure *pFn = static_cast<ITfFnConfigure *>(this);
        pFn->AddRef();
        *ppunk = static_cast<IUnknown *>(pFn);
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP CVieLotusTIP::GetDisplayName(BSTR *pbstrName) {
    if (!pbstrName) return E_INVALIDARG;
    *pbstrName = SysAllocString(L"SenBoard Settings");
    return (*pbstrName != nullptr) ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CVieLotusTIP::Show(HWND hwndParent, LANGID langid, REFGUID rguidProfile) {
    (void)hwndParent;
    (void)langid;
    (void)rguidProfile;
    TipRefGuard refGuard(this);
    try {
        OpenSettingsWindowFromTip();
        return S_OK;
    } catch (...) {
        return E_FAIL;
    }
}

namespace {

TF_DISPLAYATTRIBUTE MakeNoUnderlineDisplayAttribute() {
    TF_DISPLAYATTRIBUTE attr{};
    attr.crText.type = TF_CT_NONE;
    attr.crBk.type = TF_CT_NONE;
    attr.lsStyle = TF_LS_NONE;
    attr.fBoldLine = FALSE;
    attr.crLine.type = TF_CT_NONE;
    attr.bAttr = TF_ATTR_INPUT;
    return attr;
}

class CDisplayAttributeInfoNoUnderline final : public ITfDisplayAttributeInfo {
public:
    CDisplayAttributeInfoNoUnderline() : m_attr(MakeNoUnderlineDisplayAttribute()) {
        DllAddRef();
    }
    ~CDisplayAttributeInfoNoUnderline() {
        DllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_POINTER;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDisplayAttributeInfo_Compat)) {
            *ppvObj = static_cast<ITfDisplayAttributeInfo *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(m_cRef.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    STDMETHODIMP_(ULONG) Release() override {
        LONG cRef = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
        if (cRef == 0) {
            delete this;
        }
        return static_cast<ULONG>(cRef);
    }

    STDMETHODIMP GetGUID(GUID *pguid) override {
        if (!pguid) return E_INVALIDARG;
        *pguid = GUID_VieLotusDisplayAttrNoUnderline;
        return S_OK;
    }

    STDMETHODIMP GetDescription(BSTR *pbstrDesc) override {
        if (!pbstrDesc) return E_INVALIDARG;
        *pbstrDesc = SysAllocString(L"SenBoard No-Underline Composition");
        return (*pbstrDesc != nullptr) ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE *pda) override {
        if (!pda) return E_INVALIDARG;
        *pda = m_attr;
        return S_OK;
    }

    STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE *pda) override {
        if (!pda) return E_INVALIDARG;
        m_attr = *pda;
        return S_OK;
    }

    STDMETHODIMP Reset() override {
        m_attr = MakeNoUnderlineDisplayAttribute();
        return S_OK;
    }

private:
    std::atomic<LONG> m_cRef{1};
    TF_DISPLAYATTRIBUTE m_attr;
};

class CEnumDisplayAttributeInfo final : public IEnumTfDisplayAttributeInfo {
public:
    explicit CEnumDisplayAttributeInfo(ULONG index = 0) : m_index(index) {
        DllAddRef();
    }
    ~CEnumDisplayAttributeInfo() {
        DllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override {
        if (!ppvObj) return E_POINTER;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumTfDisplayAttributeInfo_Compat)) {
            *ppvObj = static_cast<IEnumTfDisplayAttributeInfo *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(m_cRef.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    STDMETHODIMP_(ULONG) Release() override {
        LONG cRef = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
        if (cRef == 0) {
            delete this;
        }
        return static_cast<ULONG>(cRef);
    }

    STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo **ppEnum) override {
        if (!ppEnum) return E_INVALIDARG;
        *ppEnum = new (std::nothrow) CEnumDisplayAttributeInfo(m_index);
        return (*ppEnum != nullptr) ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHODIMP Next(ULONG ulCount, ITfDisplayAttributeInfo **rgInfo, ULONG *pcFetched) override {
        if (ulCount == 0) {
            if (pcFetched) *pcFetched = 0;
            return S_OK;
        }
        if (!rgInfo) return E_INVALIDARG;
        if (ulCount > 1 && !pcFetched) return E_INVALIDARG;

        ULONG fetched = 0;
        while (fetched < ulCount && m_index < kItemCount) {
            ITfDisplayAttributeInfo *pInfo = new (std::nothrow) CDisplayAttributeInfoNoUnderline();
            if (!pInfo) {
                for (ULONG i = 0; i < fetched; ++i) {
                    rgInfo[i]->Release();
                    rgInfo[i] = nullptr;
                }
                if (pcFetched) *pcFetched = 0;
                return E_OUTOFMEMORY;
            }
            rgInfo[fetched++] = pInfo;
            ++m_index;
        }
        if (pcFetched) {
            *pcFetched = fetched;
        }
        return (fetched == ulCount) ? S_OK : S_FALSE;
    }

    STDMETHODIMP Reset() override {
        m_index = 0;
        return S_OK;
    }

    STDMETHODIMP Skip(ULONG ulCount) override {
        const ULONG remaining = (m_index < kItemCount) ? (kItemCount - m_index) : 0;
        if (ulCount <= remaining) {
            m_index += ulCount;
            return S_OK;
        }
        m_index = kItemCount;
        return S_FALSE;
    }

private:
    static constexpr ULONG kItemCount = 1;
    std::atomic<LONG> m_cRef{1};
    ULONG m_index{0};
};

} // namespace

TfGuidAtom CVieLotusTIP::EnsureDisplayAttributeGuidAtom() {
    if (m_gaDisplayAttrNoUnderline != TF_INVALID_GUIDATOM) {
        return m_gaDisplayAttrNoUnderline;
    }
    ITfCategoryMgr *pCategoryMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(
            CLSID_TF_CategoryMgr,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_ITfCategoryMgr,
            reinterpret_cast<void **>(&pCategoryMgr))) && pCategoryMgr) {
        TfGuidAtom atom = TF_INVALID_GUIDATOM;
        if (SUCCEEDED(pCategoryMgr->RegisterGUID(GUID_VieLotusDisplayAttrNoUnderline, &atom)) &&
            atom != TF_INVALID_GUIDATOM) {
            m_gaDisplayAttrNoUnderline = atom;
        }
        pCategoryMgr->Release();
    }
    return m_gaDisplayAttrNoUnderline;
}

STDMETHODIMP CVieLotusTIP::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo **ppEnum) {
    if (!ppEnum) return E_INVALIDARG;
    *ppEnum = new (std::nothrow) CEnumDisplayAttributeInfo(0);
    return (*ppEnum != nullptr) ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CVieLotusTIP::GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo **ppInfo) {
    if (!ppInfo) return E_INVALIDARG;
    *ppInfo = nullptr;
    if (IsEqualGUID(guid, GUID_VieLotusDisplayAttrNoUnderline)) {
        *ppInfo = new (std::nothrow) CDisplayAttributeInfoNoUnderline();
        return (*ppInfo != nullptr) ? S_OK : E_OUTOFMEMORY;
    }
    return E_INVALIDARG;
}
