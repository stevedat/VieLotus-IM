// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#include "LangBarButton.h"
#include "PrefsStore.h"
#include "VieLotusTIP.h"
#include "WinL10n.h"
#include "WindowsNativeEngine.h"
#include <strsafe.h>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

int ResolveLangBarIconSize() {
    int size = GetSystemMetrics(SM_CXSMICON);
    if (size < 16) size = 16;
    if (size > 64) size = 64;
    return size;
}

// Renders a crisp, DPI-aware, premultiplied 32-bit BGRA rounded-square badge icon ('VI', 'EN', 'ES', ...)
// using pure Win32 GDI (no GDI+ initialization inside arbitrary host processes).
// Ownership of the returned HICON transfers to the caller (Windows Shell calls DestroyIcon).
HICON CreateModeBadgeIcon(uint32_t typingLanguage, bool isBypassed, int size) {
    HDC hScreenDc = GetDC(nullptr);
    if (!hScreenDc) return nullptr;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t *badgePixels = nullptr;
    HBITMAP hbmColor = CreateDIBSection(hScreenDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void **>(&badgePixels), nullptr, 0);
    if (!hbmColor || !badgePixels) {
        if (hbmColor) DeleteObject(hbmColor);
        ReleaseDC(nullptr, hScreenDc);
        return nullptr;
    }

    uint32_t *glyphPixels = nullptr;
    HBITMAP hbmGlyph = CreateDIBSection(hScreenDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void **>(&glyphPixels), nullptr, 0);
    HDC hGlyphDc = CreateCompatibleDC(hScreenDc);
    if (!hbmGlyph || !glyphPixels || !hGlyphDc) {
        if (hGlyphDc) DeleteDC(hGlyphDc);
        if (hbmGlyph) DeleteObject(hbmGlyph);
        DeleteObject(hbmColor);
        ReleaseDC(nullptr, hScreenDc);
        return nullptr;
    }

    // 1. Render antialiased white bold 2-letter code onto black scratch DIB
    std::memset(glyphPixels, 0, static_cast<size_t>(size) * static_cast<size_t>(size) * sizeof(uint32_t));
    HGDIOBJ hOldBmp = SelectObject(hGlyphDc, hbmGlyph);
    const int fontHeight = -static_cast<int>(static_cast<float>(size) * 0.50f + 0.5f);
    HFONT hFont = CreateFontW(
        fontHeight,
        0, 0, 0,
        FW_BOLD,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_TT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_SWISS,
        L"Segoe UI"
    );
    HGDIOBJ hOldFont = hFont ? SelectObject(hGlyphDc, hFont) : nullptr;
    SetBkMode(hGlyphDc, TRANSPARENT);
    SetTextColor(hGlyphDc, RGB(255, 255, 255));
    RECT rcText{0, 0, size, size};
    const WCHAR *code = win_l10n::TypingLanguageCode(typingLanguage);
    DrawTextW(hGlyphDc, code, -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();

    if (hOldFont) SelectObject(hGlyphDc, hOldFont);
    if (hFont) DeleteObject(hFont);
    SelectObject(hGlyphDc, hOldBmp);
    DeleteDC(hGlyphDc);

    // 2. Composite rounded-square badge + antialiased white glyph with exact premultiplied BGRA
    // SenBoard brand Teal (#0B4D43) when active; neutral Slate (#5A5A66) when bypassed/paused.
    const bool isActiveStyle = !isBypassed;
    const float bgR = isActiveStyle ? 11.0f : 90.0f;
    const float bgG = isActiveStyle ? 77.0f : 90.0f;
    const float bgB = isActiveStyle ? 67.0f : 102.0f;

    const float half = static_cast<float>(size) * 0.5f;
    const float inset = (size >= 24) ? 1.0f : 0.5f;
    const float halfExtent = half - inset;
    const float radius = static_cast<float>(size) * 0.24f;

    const size_t maskStride = static_cast<size_t>(((size + 15) / 16) * 2);
    std::vector<uint8_t> maskBits;
    try {
        maskBits.assign(maskStride * static_cast<size_t>(size), 0u);
    } catch (...) {
        DeleteObject(hbmGlyph);
        DeleteObject(hbmColor);
        ReleaseDC(nullptr, hScreenDc);
        return nullptr;
    }

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float px = std::fabs((static_cast<float>(x) + 0.5f) - half) - (halfExtent - radius);
            const float py = std::fabs((static_cast<float>(y) + 0.5f) - half) - (halfExtent - radius);
            const float qx = (px > 0.0f) ? px : 0.0f;
            const float qy = (py > 0.0f) ? py : 0.0f;
            const float insideDist = (px > py) ? px : py;
            const float sdf = std::sqrt(qx * qx + qy * qy) + ((insideDist < 0.0f) ? insideDist : 0.0f) - radius;

            float badgeAlpha = 0.5f - sdf;
            if (badgeAlpha < 0.0f) badgeAlpha = 0.0f;
            if (badgeAlpha > 1.0f) badgeAlpha = 1.0f;

            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x);
            if (badgeAlpha <= 0.0f) {
                badgePixels[idx] = 0u;
                maskBits[static_cast<size_t>(y) * maskStride + static_cast<size_t>(x / 8)] |=
                    static_cast<uint8_t>(0x80u >> (x & 7));
                continue;
            }

            const uint32_t gp = glyphPixels[idx];
            const uint32_t gR = (gp >> 16) & 0xFFu;
            const uint32_t gG = (gp >> 8) & 0xFFu;
            const uint32_t gB = gp & 0xFFu;
            uint32_t gMax = (gR > gG) ? gR : gG;
            if (gB > gMax) gMax = gB;
            const float glyphCov = static_cast<float>(gMax) / 255.0f;

            const float outR = bgR + (255.0f - bgR) * glyphCov;
            const float outG = bgG + (255.0f - bgG) * glyphCov;
            const float outB = bgB + (255.0f - bgB) * glyphCov;

            const uint32_t a = static_cast<uint32_t>(badgeAlpha * 255.0f + 0.5f);
            const uint32_t r = static_cast<uint32_t>(outR + 0.5f);
            const uint32_t g = static_cast<uint32_t>(outG + 0.5f);
            const uint32_t b = static_cast<uint32_t>(outB + 0.5f);
            badgePixels[idx] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }

    DeleteObject(hbmGlyph);

    HBITMAP hbmMask = CreateBitmap(size, size, 1, 1, maskBits.data());

    HICON hIcon = nullptr;
    if (hbmMask) {
        ICONINFO ii{};
        ii.fIcon = TRUE;
        ii.hbmMask = hbmMask;
        ii.hbmColor = hbmColor;
        hIcon = CreateIconIndirect(&ii);
        DeleteObject(hbmMask);
    }

    DeleteObject(hbmColor);
    ReleaseDC(nullptr, hScreenDc);
    return hIcon;
}

void AddTfMenuEntry(ITfMenu *pMenu, UINT uId, DWORD dwFlags, const WCHAR *label) {
    if (!pMenu) return;
    if (dwFlags & TF_LBMENUF_SEPARATOR) {
        pMenu->AddMenuItem(0, TF_LBMENUF_SEPARATOR, nullptr, nullptr, nullptr, 0, nullptr);
        return;
    }
    const ULONG len = label ? static_cast<ULONG>(wcslen(label)) : 0u;
    pMenu->AddMenuItem(uId, dwFlags, nullptr, nullptr, label, len, nullptr);
}

} // namespace

CLangBarItemButton::CLangBarItemButton(
    CVieLotusTIP *pOwner,
    uint32_t initialTypingLanguage,
    uint32_t initialEnabledMask,
    bool initialVni,
    bool initialLatinAutoAccent,
    bool initialBypassed
)
    : m_pOwner(pOwner),
      m_typingLanguage(NormalizeTypingLanguage(initialTypingLanguage)),
      m_enabledLanguagesMask(NormalizeEnabledLanguagesMask(initialEnabledMask)),
      m_isVietnamese(NormalizeTypingLanguage(initialTypingLanguage) == 0u && !initialBypassed),
      m_isVni(initialVni),
      m_latinAutoAccent(initialLatinAutoAccent),
      m_isBypassed(initialBypassed) {
    m_enabledLanguagesMask |= (1u << m_typingLanguage);
    DllAddRef();
}

CLangBarItemButton::~CLangBarItemButton() {
    if (m_pSink) {
        m_pSink->Release();
        m_pSink = nullptr;
    }
    DllRelease();
}

void CLangBarItemButton::DetachOwner() {
    m_pOwner = nullptr;
}

STDMETHODIMP CLangBarItemButton::QueryInterface(REFIID riid, void **ppvObj) {
    if (!ppvObj) return E_POINTER;
    *ppvObj = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfLangBarItem_Compat) ||
        IsEqualIID(riid, IID_ITfLangBarItemButton_Compat)) {
        *ppvObj = static_cast<ITfLangBarItemButton *>(this);
    } else if (IsEqualIID(riid, IID_ITfSource)) {
        *ppvObj = static_cast<ITfSource *>(this);
    }

    if (*ppvObj) {
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CLangBarItemButton::AddRef() {
    return m_cRef.fetch_add(1, std::memory_order_relaxed) + 1;
}

STDMETHODIMP_(ULONG) CLangBarItemButton::Release() {
    LONG cRef = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
    if (cRef == 0) {
        delete this;
    }
    return cRef;
}

STDMETHODIMP CLangBarItemButton::GetInfo(TF_LANGBARITEMINFO *pInfo) {
    if (!pInfo) return E_INVALIDARG;
    std::memset(pInfo, 0, sizeof(TF_LANGBARITEMINFO));
    pInfo->clsidService = CLSID_VieLotusTIP;
    pInfo->guidItem = GUID_LBI_INPUTMODE_Compat;
    pInfo->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_BTN_MENU | TF_LBI_STYLE_SHOWNINTRAY;
    pInfo->ulSort = 0;
    StringCchCopyW(pInfo->szDescription, ARRAYSIZE(pInfo->szDescription), L"SenBoard Input Mode");
    return S_OK;
}

STDMETHODIMP CLangBarItemButton::GetStatus(DWORD *pdwStatus) {
    if (!pdwStatus) return E_INVALIDARG;
    *pdwStatus = m_status;
    return S_OK;
}

STDMETHODIMP CLangBarItemButton::Show(BOOL fShow) {
    const DWORD nextStatus = fShow
        ? (m_status & ~static_cast<DWORD>(TF_LBI_STATUS_HIDDEN))
        : (m_status | static_cast<DWORD>(TF_LBI_STATUS_HIDDEN));
    if (nextStatus != m_status) {
        m_status = nextStatus;
        if (m_pSink) {
            m_pSink->OnUpdate(TF_LBI_STATUS);
        }
    }
    return S_OK;
}

STDMETHODIMP CLangBarItemButton::GetTooltipString(BSTR *pbstrToolTip) {
    if (!pbstrToolTip) return E_INVALIDARG;
    *pbstrToolTip = nullptr;
    try {
    if (m_pOwner) {
        m_pOwner->SyncPreferencesIfStale(true, false);
    }
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(LoadUiLanguagePref());
    std::wstring tip = L"SenBoard: ";
    tip += win_l10n::TypingLanguageNativeName(m_typingLanguage);
    if (m_typingLanguage == 0u) {
        tip += m_isVni ? L" (VNI)" : L" (Telex)";
    } else if (m_typingLanguage == 1u && m_latinAutoAccent) {
        tip += L" (Auto-Fix)";
    } else if (m_typingLanguage != 6u && m_latinAutoAccent) {
        tip += L" (Auto-Accent)";
    }
    tip += L"\n";
    tip += win_l10n::TrKey(
        uiLang,
        L"B\u1EA5m tr\u00E1i: \u0111\u1ED5i ng\u00F4n ng\u1EEF \u2022 B\u1EA5m ph\u1EA3i: Menu & C\u00E0i \u0111\u1EB7t",
        L"Left-click: switch language \u2022 Right-click: Menu & Settings"
    );
    *pbstrToolTip = SysAllocString(tip.c_str());
    return (*pbstrToolTip != nullptr) ? S_OK : E_OUTOFMEMORY;
    } catch (...) {
        return E_OUTOFMEMORY;
    }
}

template <typename AddItemFn, typename AddSepFn>
static void PopulateLangMenuEntries(
    uint32_t activeLang,
    uint32_t enabledMask,
    bool isVni,
    bool latinAutoAccent,
    win_l10n::UiLang uiLang,
    AddItemFn &&addItem,
    AddSepFn &&addSep
) {
    const uint32_t mask = NormalizeEnabledLanguagesMask(enabledMask) | (1u << NormalizeTypingLanguage(activeLang));
    for (uint32_t i = 0u; i < 8u; ++i) {
        if ((mask & (1u << i)) == 0u) continue;
        addItem(vielotus_tsf_guard::kLangBarCmdLangBase + i, i == activeLang, win_l10n::TypingLanguageNativeName(i));
    }
    addSep();
    if (activeLang == 0u) {
        addItem(vielotus_tsf_guard::kLangBarCmdTelex, !isVni, L"Telex");
        addItem(vielotus_tsf_guard::kLangBarCmdVni, isVni, L"VNI");
        addSep();
    } else if (activeLang != 6u) {
        const wchar_t *toggleLabel = (activeLang == 1u)
            ? win_l10n::StrAutoFixLabel(uiLang)
            : win_l10n::StrAutoAccentLabel(uiLang);
        addItem(vielotus_tsf_guard::kLangBarCmdLatinAutoAccent, latinAutoAccent, toggleLabel);
        addSep();
    }
    const uint32_t clipMask = vielotus_win::WindowsNativeEngine::supportedClipboardModes(
        static_cast<vielotus_win::TypingLanguage>(activeLang)
    );
    (void)clipMask;
    addItem(vielotus_tsf_guard::kLangBarCmdOpenSettings, false, win_l10n::StrOpenSettingsMenu(uiLang));
}

static void AppendWin32ClipboardSubmenu(HMENU hParentMenu, uint32_t activeLang, win_l10n::UiLang uiLang) {
    const uint32_t clipMask = vielotus_win::WindowsNativeEngine::supportedClipboardModes(
        static_cast<vielotus_win::TypingLanguage>(activeLang)
    );
    if (clipMask == 0u) return;
    HMENU hSub = CreatePopupMenu();
    if (!hSub) return;

    bool hasUniGroup = false;
    auto appendEntry = [&](uint32_t bit, UINT cmdId, const wchar_t *label) {
        if ((clipMask & (1u << bit)) != 0u) {
            AppendMenuW(hSub, MF_STRING, cmdId, label);
            return true;
        }
        return false;
    };
    hasUniGroup |= appendEntry(0u, vielotus_tsf_guard::kLangBarCmdClipboardNfd, win_l10n::StrClipboardNfdMenu(uiLang));
    hasUniGroup |= appendEntry(3u, vielotus_tsf_guard::kLangBarCmdClipboardStripDiacritics, win_l10n::StrClipboardStripDiacriticsMenu(uiLang));
    hasUniGroup |= appendEntry(4u, vielotus_tsf_guard::kLangBarCmdClipboardUppercase, win_l10n::StrClipboardUppercaseMenu(uiLang));
    hasUniGroup |= appendEntry(5u, vielotus_tsf_guard::kLangBarCmdClipboardLowercase, win_l10n::StrClipboardLowercaseMenu(uiLang));
    hasUniGroup |= appendEntry(6u, vielotus_tsf_guard::kLangBarCmdClipboardTitleCase, win_l10n::StrClipboardTitleCaseMenu(uiLang));

    const uint32_t legacyMask = (1u << 1) | (1u << 2) | (1u << 7) | (1u << 8);
    if ((clipMask & legacyMask) != 0u) {
        if (hasUniGroup) AppendMenuW(hSub, MF_SEPARATOR, 0, nullptr);
        appendEntry(1u, vielotus_tsf_guard::kLangBarCmdClipboardTcvn3, win_l10n::StrClipboardTcvn3Menu(uiLang));
        appendEntry(2u, vielotus_tsf_guard::kLangBarCmdClipboardVni, win_l10n::StrClipboardVniMenu(uiLang));
        appendEntry(7u, vielotus_tsf_guard::kLangBarCmdClipboardUnicodeToTcvn3, win_l10n::StrClipboardToTcvn3Menu(uiLang));
        appendEntry(8u, vielotus_tsf_guard::kLangBarCmdClipboardUnicodeToVni, win_l10n::StrClipboardToVniMenu(uiLang));
    }

    AppendMenuW(hParentMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSub), win_l10n::StrClipboardSubmenu(uiLang));
    AppendMenuW(hParentMenu, MF_SEPARATOR, 0, nullptr);
}

static void AppendTfClipboardSubmenu(ITfMenu *pMenu, uint32_t activeLang, win_l10n::UiLang uiLang) {
    if (!pMenu) return;
    const uint32_t clipMask = vielotus_win::WindowsNativeEngine::supportedClipboardModes(
        static_cast<vielotus_win::TypingLanguage>(activeLang)
    );
    if (clipMask == 0u) return;

    const wchar_t *subTitle = win_l10n::StrClipboardSubmenu(uiLang);
    ITfMenu *pSubMenu = nullptr;
    const ULONG subLen = subTitle ? static_cast<ULONG>(wcslen(subTitle)) : 0u;
    const HRESULT hrSub = pMenu->AddMenuItem(0, TF_LBMENUF_SUBMENU, nullptr, nullptr, subTitle, subLen, &pSubMenu);
    ITfMenu *targetMenu = (SUCCEEDED(hrSub) && pSubMenu != nullptr) ? pSubMenu : pMenu;

    bool hasUniGroup = false;
    auto appendTf = [&](uint32_t bit, UINT cmdId, const wchar_t *label) {
        if ((clipMask & (1u << bit)) != 0u) {
            AddTfMenuEntry(targetMenu, cmdId, 0u, label);
            return true;
        }
        return false;
    };
    hasUniGroup |= appendTf(0u, vielotus_tsf_guard::kLangBarCmdClipboardNfd, win_l10n::StrClipboardNfdMenu(uiLang));
    hasUniGroup |= appendTf(3u, vielotus_tsf_guard::kLangBarCmdClipboardStripDiacritics, win_l10n::StrClipboardStripDiacriticsMenu(uiLang));
    hasUniGroup |= appendTf(4u, vielotus_tsf_guard::kLangBarCmdClipboardUppercase, win_l10n::StrClipboardUppercaseMenu(uiLang));
    hasUniGroup |= appendTf(5u, vielotus_tsf_guard::kLangBarCmdClipboardLowercase, win_l10n::StrClipboardLowercaseMenu(uiLang));
    hasUniGroup |= appendTf(6u, vielotus_tsf_guard::kLangBarCmdClipboardTitleCase, win_l10n::StrClipboardTitleCaseMenu(uiLang));

    const uint32_t legacyMask = (1u << 1) | (1u << 2) | (1u << 7) | (1u << 8);
    if ((clipMask & legacyMask) != 0u) {
        if (hasUniGroup) AddTfMenuEntry(targetMenu, 0u, TF_LBMENUF_SEPARATOR, nullptr);
        appendTf(1u, vielotus_tsf_guard::kLangBarCmdClipboardTcvn3, win_l10n::StrClipboardTcvn3Menu(uiLang));
        appendTf(2u, vielotus_tsf_guard::kLangBarCmdClipboardVni, win_l10n::StrClipboardVniMenu(uiLang));
        appendTf(7u, vielotus_tsf_guard::kLangBarCmdClipboardUnicodeToTcvn3, win_l10n::StrClipboardToTcvn3Menu(uiLang));
        appendTf(8u, vielotus_tsf_guard::kLangBarCmdClipboardUnicodeToVni, win_l10n::StrClipboardToVniMenu(uiLang));
    }

    if (pSubMenu) {
        pSubMenu->Release();
    }
    AddTfMenuEntry(pMenu, 0, TF_LBMENUF_SEPARATOR, nullptr);
}

STDMETHODIMP CLangBarItemButton::OnClick(TfLBIClick click, POINT pt, const RECT *prcArea) {
    if (!m_pOwner) return S_OK;
    AddRef();
    try {
    m_pOwner->SyncPreferencesIfStale(true, true);

    if (click == TF_LBI_CLK_LEFT) {
        if (m_pOwner) {
            m_pOwner->CycleNextLanguageFromUi(nullptr);
        }
        Release();
        return S_OK;
    }

    if (click == TF_LBI_CLK_RIGHT && m_pOwner) {
        HWND hwndOwner = m_pOwner->GetFocusedContextWindow();
        if (!hwndOwner || !IsWindow(hwndOwner)) {
            hwndOwner = GetForegroundWindow();
        }
        if (!hwndOwner || !IsWindow(hwndOwner)) {
            Release();
            return S_OK;
        }

        HMENU hMenu = CreatePopupMenu();
        if (!hMenu) {
            Release();
            return S_OK;
        }

        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(LoadUiLanguagePref());
        const uint32_t activeLang = m_pOwner->GetTypingLanguage();
        PopulateLangMenuEntries(
            activeLang,
            m_pOwner->GetEnabledLanguagesMask(),
            m_pOwner->IsVniMode(),
            m_pOwner->IsLatinAutoAccent(),
            uiLang,
            [hMenu, activeLang, uiLang](UINT cmdId, bool checked, const wchar_t *label) {
                if (cmdId == vielotus_tsf_guard::kLangBarCmdOpenSettings) {
                    AppendWin32ClipboardSubmenu(hMenu, activeLang, uiLang);
                }
                AppendMenuW(hMenu, MF_STRING | (checked ? MF_CHECKED : MF_UNCHECKED), cmdId, label);
            },
            [hMenu]() {
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            }
        );

        int x = pt.x;
        int y = pt.y;
        if (x == 0 && y == 0 && prcArea) {
            x = prcArea->left;
            y = prcArea->top;
        }

        const UINT rtlMenuFlag = win_l10n::IsRtlUiLanguage(uiLang) ? TPM_LAYOUTRTL : 0u;
        SetForegroundWindow(hwndOwner);
        UINT wID = static_cast<UINT>(TrackPopupMenuEx(
            hMenu,
            TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | rtlMenuFlag,
            x, y, hwndOwner, nullptr
        ));
        PostMessageW(hwndOwner, WM_NULL, 0, 0);
        DestroyMenu(hMenu);

        if (wID != 0 && m_pOwner) {
            m_pOwner->HandleLangBarMenuSelect(wID);
        }
    }
    } catch (...) {
    }
    Release();
    return S_OK;
}

STDMETHODIMP CLangBarItemButton::InitMenu(ITfMenu *pMenu) {
    if (!pMenu) return E_INVALIDARG;
    try {
    if (m_pOwner) {
        m_pOwner->SyncPreferencesIfStale(true, false);
    }

    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(LoadUiLanguagePref());
    const uint32_t activeLang = m_pOwner ? m_pOwner->GetTypingLanguage() : m_typingLanguage;
    const uint32_t enabledMask = m_pOwner ? m_pOwner->GetEnabledLanguagesMask() : m_enabledLanguagesMask;
    const bool isVni = m_pOwner ? m_pOwner->IsVniMode() : m_isVni;
    const bool latinAutoAccent = m_pOwner ? m_pOwner->IsLatinAutoAccent() : m_latinAutoAccent;

    PopulateLangMenuEntries(
        activeLang,
        enabledMask,
        isVni,
        latinAutoAccent,
        uiLang,
        [pMenu, activeLang, uiLang](UINT cmdId, bool checked, const wchar_t *label) {
            if (cmdId == vielotus_tsf_guard::kLangBarCmdOpenSettings) {
                AppendTfClipboardSubmenu(pMenu, activeLang, uiLang);
            }
            AddTfMenuEntry(pMenu, cmdId, checked ? TF_LBMENUF_RADIOCHECKED : 0u, label);
        },
        [pMenu]() {
            AddTfMenuEntry(pMenu, 0, TF_LBMENUF_SEPARATOR, nullptr);
        }
    );

    return S_OK;
    } catch (...) {
        return E_FAIL;
    }
}

STDMETHODIMP CLangBarItemButton::OnMenuSelect(UINT wID) {
    try {
    if (m_pOwner) {
        m_pOwner->HandleLangBarMenuSelect(wID);
    }
    return S_OK;
    } catch (...) {
        return E_FAIL;
    }
}

STDMETHODIMP CLangBarItemButton::GetIcon(HICON *phIcon) {
    if (!phIcon) return E_INVALIDARG;
    *phIcon = nullptr;
    try {
    if (m_pOwner) {
        m_pOwner->SyncPreferencesIfStale(true, false);
    }
    const int size = ResolveLangBarIconSize();
    *phIcon = CreateModeBadgeIcon(m_typingLanguage, m_isBypassed, size);
    return (*phIcon != nullptr) ? S_OK : E_FAIL;
    } catch (...) {
        *phIcon = nullptr;
        return E_FAIL;
    }
}

STDMETHODIMP CLangBarItemButton::GetText(BSTR *pbstrText) {
    if (!pbstrText) return E_INVALIDARG;
    *pbstrText = nullptr;
    try {
    if (m_pOwner) {
        m_pOwner->SyncPreferencesIfStale(true, false);
    }
    const WCHAR *txt = win_l10n::TypingLanguageNativeName(m_typingLanguage);
    *pbstrText = SysAllocString(txt);
    return (*pbstrText != nullptr) ? S_OK : E_OUTOFMEMORY;
    } catch (...) {
        return E_OUTOFMEMORY;
    }
}

STDMETHODIMP CLangBarItemButton::AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) {
    if (!punk || !pdwCookie) return E_INVALIDARG;
    *pdwCookie = 0;

    if (!IsEqualIID(riid, IID_ITfLangBarItemSink_Compat)) {
        return CONNECT_E_CANNOTCONNECT;
    }
    if (m_pSink != nullptr) {
        return CONNECT_E_ADVISELIMIT;
    }

    HRESULT hr = punk->QueryInterface(IID_ITfLangBarItemSink_Compat, reinterpret_cast<void **>(&m_pSink));
    if (FAILED(hr) || !m_pSink) {
        m_pSink = nullptr;
        return E_NOINTERFACE;
    }
    *pdwCookie = kSinkCookie;
    return S_OK;
}

STDMETHODIMP CLangBarItemButton::UnadviseSink(DWORD dwCookie) {
    if (dwCookie != kSinkCookie || !m_pSink) {
        return CONNECT_E_NOCONNECTION;
    }
    m_pSink->Release();
    m_pSink = nullptr;
    return S_OK;
}

void CLangBarItemButton::UpdateState(
    uint32_t typingLanguage,
    uint32_t enabledMask,
    bool isVni,
    bool latinAutoAccent,
    bool isBypassed,
    bool forceNotify,
    bool notifySink
) {
    const uint32_t normLang = NormalizeTypingLanguage(typingLanguage);
    const uint32_t normMask = NormalizeEnabledLanguagesMask(enabledMask) | (1u << normLang);
    const bool normVn = (normLang == 0u && !isBypassed);
    const bool changed = forceNotify ||
                         (m_typingLanguage != normLang) ||
                         (m_enabledLanguagesMask != normMask) ||
                         (m_isVni != isVni) ||
                         (m_latinAutoAccent != latinAutoAccent) ||
                         (m_isBypassed != isBypassed) ||
                         (m_isVietnamese != normVn);
    m_typingLanguage = normLang;
    m_enabledLanguagesMask = normMask;
    m_isVietnamese = normVn;
    m_isVni = isVni;
    m_latinAutoAccent = latinAutoAccent;
    m_isBypassed = isBypassed;
    if (notifySink && changed && m_pSink) {
        m_pSink->OnUpdate(TF_LBI_ICON | TF_LBI_TOOLTIP | TF_LBI_TEXT | TF_LBI_STATUS);
    }
}
