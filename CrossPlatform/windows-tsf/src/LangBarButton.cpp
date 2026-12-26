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
    bool initialSmartBilingual,
    bool initialLatinAutoAccent,
    bool initialBypassed,
    uint32_t initialToggleHotkeyMode
)
    : m_pOwner(pOwner),
      m_typingLanguage(NormalizeTypingLanguage(initialTypingLanguage)),
      m_enabledLanguagesMask(NormalizeEnabledLanguagesMask(initialEnabledMask)),
      m_toggleHotkeyMode(NormalizeToggleHotkeyMode(initialToggleHotkeyMode)),
      m_isVietnamese(NormalizeTypingLanguage(initialTypingLanguage) == 0u && !initialBypassed),
      m_isVni(initialVni),
      m_smartBilingual(initialSmartBilingual),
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
        m_pOwner->RefreshCompetingImeStatus(false);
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
    if (m_pOwner && m_pOwner->HasCompetingIme()) {
        tip += L"\n\u26A0 ";
        const std::wstring names = m_pOwner->GetCompetingImeNames();
        if (m_pOwner->IsAutoYieldedForConflict()) {
            tip += win_l10n::ReplacePlaceholders(
                win_l10n::TrKey(
                    uiLang,
                    L"\u0110ang t\u1EA1m nh\u01B0\u1EDDng {0}",
                    L"Auto-yielding to {0}"
                ),
                names
            );
        } else {
            tip += win_l10n::ReplacePlaceholders(
                win_l10n::TrKey(
                    uiLang,
                    L"\u0110ang ch\u1EA1y {0} (c\u00F3 th\u1EC3 xung \u0111\u1ED9t)",
                    L"{0} running (possible conflict)"
                ),
                names
            );
        }
    } else if (m_pOwner && m_pOwner->IsUserPausedInProcess()) {
        tip += win_l10n::TrKey(
            uiLang,
            L"\n(\u0110\u00E3 t\u1EA1m d\u1EEBng trong \u1EE9ng d\u1EE5ng n\u00E0y)",
            L"\n(Paused in this app)"
        );
    }
    tip += L"\n";
    const uint32_t normMask = NormalizeEnabledLanguagesMask(m_enabledLanguagesMask) | (1u << NormalizeTypingLanguage(m_typingLanguage));
    const uint32_t hkMode = m_pOwner ? m_pOwner->GetToggleHotkeyMode() : m_toggleHotkeyMode;
    if (vielotus_tsf_guard::HasMultipleEnabledLanguages(normMask) && hkMode != 1u) {
        const wchar_t *hkName = win_l10n::StrToggleHotkeyPill(uiLang, hkMode);
        tip += win_l10n::TrKey(
            uiLang,
            L"B\u1EA5m: Menu & C\u00E0i \u0111\u1EB7t \u2022 ",
            L"Click: Menu & Settings \u2022 "
        );
        tip += hkName;
        tip += win_l10n::TrKey(
            uiLang,
            L": \u0111\u1ED5i ng\u00F4n ng\u1EEF",
            L": switch language"
        );
    } else {
        tip += win_l10n::TrKey(
            uiLang,
            L"B\u1EA5m: Menu & C\u00E0i \u0111\u1EB7t (Ng\u00F4n ng\u1EEF, Telex/VNI)",
            L"Click: Menu & Settings (Language, Telex/VNI)"
        );
    }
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
    bool smartBilingual,
    bool latinAutoAccent,
    uint32_t toggleHotkeyMode,
    bool hasConflict,
    const std::wstring &competingNames,
    bool isPaused,
    bool isAutoYielded,
    win_l10n::UiLang uiLang,
    AddItemFn &&addItem,
    AddSepFn &&addSep
) {
    bool addedConflictSection = false;
    if (hasConflict) {
        std::wstring resolveLabel = win_l10n::ReplacePlaceholders(
            win_l10n::TrKey(
                uiLang,
                L"\u26A0 {0} \u0111ang ch\u1EA1y \u2014 T\u1EAFt ngay",
                L"\u26A0 {0} running \u2014 Close now"
            ),
            competingNames
        );
        addItem(vielotus_tsf_guard::kLangBarCmdResolveConflict, false, false, resolveLabel.c_str());
        addedConflictSection = true;
    }
    if (hasConflict || isPaused || isAutoYielded) {
        const bool currentlyPaused = isPaused || isAutoYielded;
        const wchar_t *pauseLabel = currentlyPaused
            ? win_l10n::TrKey(uiLang, L"Ti\u1EBFp t\u1EE5c SenBoard", L"Resume SenBoard")
            : win_l10n::TrKey(uiLang, L"T\u1EA1m d\u1EEBng SenBoard", L"Pause SenBoard");
        addItem(vielotus_tsf_guard::kLangBarCmdTogglePause, false, false, pauseLabel);
        addedConflictSection = true;
    }
    if (addedConflictSection) {
        addSep();
    }
    const uint32_t mask = NormalizeEnabledLanguagesMask(enabledMask) | (1u << NormalizeTypingLanguage(activeLang));
    for (uint32_t i = 0u; i < 8u; ++i) {
        if ((mask & (1u << i)) == 0u) continue;
        addItem(vielotus_tsf_guard::kLangBarCmdLangBase + i, i == activeLang, true, win_l10n::TypingLanguageNativeName(i));
    }
    if (vielotus_tsf_guard::HasMultipleEnabledLanguages(mask)) {
        std::wstring nextLabel = win_l10n::TrKey(
            uiLang,
            L"\u0110\u1ED5i ng\u00F4n ng\u1EEF ti\u1EBFp theo",
            L"Next Language"
        );
        const uint32_t normHk = NormalizeToggleHotkeyMode(toggleHotkeyMode);
        if (normHk != 1u) {
            nextLabel += L" (";
            nextLabel += win_l10n::StrToggleHotkeyPill(uiLang, normHk);
            nextLabel += L")";
        }
        addItem(vielotus_tsf_guard::kLangBarCmdNextLanguage, false, false, nextLabel.c_str());
    }
    addSep();
    if (activeLang == 0u) {
        addItem(vielotus_tsf_guard::kLangBarCmdSmartBilingual, smartBilingual, false, win_l10n::StrSmartBilingualTitle(uiLang));
        addItem(vielotus_tsf_guard::kLangBarCmdTelex, !isVni, true, L"Telex");
        addItem(vielotus_tsf_guard::kLangBarCmdVni, isVni, true, L"VNI");
        addSep();
    } else if (activeLang != 6u) {
        const wchar_t *toggleLabel = (activeLang == 1u)
            ? win_l10n::StrAutoFixLabel(uiLang)
            : win_l10n::StrAutoAccentLabel(uiLang);
        addItem(vielotus_tsf_guard::kLangBarCmdLatinAutoAccent, latinAutoAccent, false, toggleLabel);
        addSep();
    }
    addItem(vielotus_tsf_guard::kLangBarCmdOpenSettings, false, false, win_l10n::StrOpenSettingsMenu(uiLang));
}

STDMETHODIMP CLangBarItemButton::OnClick(TfLBIClick click, POINT pt, const RECT *prcArea) {
    if (!m_pOwner) return S_OK;
    AddRef();
    try {
    m_pOwner->SyncPreferencesIfStale(true, true);

    if ((click == TF_LBI_CLK_LEFT || click == TF_LBI_CLK_RIGHT) && m_pOwner) {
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

        m_pOwner->RefreshCompetingImeStatus(true);
        const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(LoadUiLanguagePref());
        const uint32_t activeLang = m_pOwner->GetTypingLanguage();
        PopulateLangMenuEntries(
            activeLang,
            m_pOwner->GetEnabledLanguagesMask(),
            m_pOwner->IsVniMode(),
            m_pOwner->IsSmartBilingual(),
            m_pOwner->IsLatinAutoAccent(),
            m_pOwner->GetToggleHotkeyMode(),
            m_pOwner->HasCompetingIme(),
            m_pOwner->GetCompetingImeNames(),
            m_pOwner->IsUserPausedInProcess(),
            m_pOwner->IsAutoYieldedForConflict(),
            uiLang,
            [hMenu](UINT cmdId, bool checked, bool /*isRadio*/, const wchar_t *label) {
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
        m_pOwner->RefreshCompetingImeStatus(true);
    }

    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(LoadUiLanguagePref());
    const uint32_t activeLang = m_pOwner ? m_pOwner->GetTypingLanguage() : m_typingLanguage;
    const uint32_t enabledMask = m_pOwner ? m_pOwner->GetEnabledLanguagesMask() : m_enabledLanguagesMask;
    const bool isVni = m_pOwner ? m_pOwner->IsVniMode() : m_isVni;
    const bool smartBilingual = m_pOwner ? m_pOwner->IsSmartBilingual() : m_smartBilingual;
    const bool latinAutoAccent = m_pOwner ? m_pOwner->IsLatinAutoAccent() : m_latinAutoAccent;
    const uint32_t toggleHotkeyMode = m_pOwner ? m_pOwner->GetToggleHotkeyMode() : m_toggleHotkeyMode;
    const bool hasConflict = m_pOwner ? m_pOwner->HasCompetingIme() : false;
    const std::wstring competingNames = m_pOwner ? m_pOwner->GetCompetingImeNames() : std::wstring{};
    const bool isPaused = m_pOwner ? m_pOwner->IsUserPausedInProcess() : false;
    const bool isAutoYielded = m_pOwner ? m_pOwner->IsAutoYieldedForConflict() : false;

    PopulateLangMenuEntries(
        activeLang,
        enabledMask,
        isVni,
        smartBilingual,
        latinAutoAccent,
        toggleHotkeyMode,
        hasConflict,
        competingNames,
        isPaused,
        isAutoYielded,
        uiLang,
        [pMenu](UINT cmdId, bool checked, bool isRadio, const wchar_t *label) {
            const DWORD checkFlag = checked ? (isRadio ? TF_LBMENUF_RADIOCHECKED : TF_LBMENUF_CHECKED) : 0u;
            AddTfMenuEntry(pMenu, cmdId, checkFlag, label);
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
    bool smartBilingual,
    bool latinAutoAccent,
    bool isBypassed,
    uint32_t toggleHotkeyMode,
    bool forceNotify,
    bool notifySink
) {
    const uint32_t normLang = NormalizeTypingLanguage(typingLanguage);
    const uint32_t normMask = NormalizeEnabledLanguagesMask(enabledMask) | (1u << normLang);
    const uint32_t normHk = NormalizeToggleHotkeyMode(toggleHotkeyMode);
    const bool normVn = (normLang == 0u && !isBypassed);
    const bool changed = forceNotify ||
                         (m_typingLanguage != normLang) ||
                         (m_enabledLanguagesMask != normMask) ||
                         (m_toggleHotkeyMode != normHk) ||
                         (m_isVni != isVni) ||
                         (m_smartBilingual != smartBilingual) ||
                         (m_latinAutoAccent != latinAutoAccent) ||
                         (m_isBypassed != isBypassed) ||
                         (m_isVietnamese != normVn);
    m_typingLanguage = normLang;
    m_enabledLanguagesMask = normMask;
    m_toggleHotkeyMode = normHk;
    m_isVietnamese = normVn;
    m_isVni = isVni;
    m_smartBilingual = smartBilingual;
    m_latinAutoAccent = latinAutoAccent;
    m_isBypassed = isBypassed;
    if (notifySink && changed && m_pSink) {
        m_pSink->OnUpdate(TF_LBI_ICON | TF_LBI_TOOLTIP | TF_LBI_TEXT | TF_LBI_STATUS);
    }
}
