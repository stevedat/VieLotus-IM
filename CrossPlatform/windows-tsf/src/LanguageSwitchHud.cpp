// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#include "LanguageSwitchHud.h"
#include "PrefsStore.h"
#include "WinL10n.h"
#include <cmath>
#include <cstring>
#include <string>

namespace {

using PFN_GetDpiForWindow = UINT(WINAPI *)(HWND);

float ResolveHudDpiScale(HWND hwndAnchor) {
    UINT dpi = 96u;
    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        auto pfn = reinterpret_cast<PFN_GetDpiForWindow>(
            reinterpret_cast<void *>(GetProcAddress(hUser32, "GetDpiForWindow"))
        );
        if (pfn && hwndAnchor && IsWindow(hwndAnchor)) {
            const UINT winDpi = pfn(hwndAnchor);
            if (winDpi >= 72u && winDpi <= 480u) {
                dpi = winDpi;
            }
        }
    }
    if (dpi == 96u) {
        if (HDC hdc = GetDC(nullptr)) {
            const int sysDpi = GetDeviceCaps(hdc, LOGPIXELSX);
            if (sysDpi >= 72 && sysDpi <= 480) {
                dpi = static_cast<UINT>(sysDpi);
            }
            ReleaseDC(nullptr, hdc);
        }
    }
    return static_cast<float>(dpi) / 96.0f;
}

float RoundedRectSdf(float x, float y, float left, float top, float right, float bottom, float radius) {
    const float cx = (left + right) * 0.5f;
    const float cy = (top + bottom) * 0.5f;
    const float hx = (right - left) * 0.5f - radius;
    const float hy = (bottom - top) * 0.5f - radius;
    const float px = std::fabs(x - cx) - (hx > 0.0f ? hx : 0.0f);
    const float py = std::fabs(y - cy) - (hy > 0.0f ? hy : 0.0f);
    const float qx = (px > 0.0f) ? px : 0.0f;
    const float qy = (py > 0.0f) ? py : 0.0f;
    const float inside = (px > py) ? px : py;
    return std::sqrt(qx * qx + qy * qy) + ((inside < 0.0f) ? inside : 0.0f) - radius;
}

float Clamp01(float v) {
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

float MaxF(float a, float b) {
    return (a > b) ? a : b;
}

uint32_t MaxRgbChannel(uint32_t px) {
    const uint32_t r = (px >> 16) & 0xFFu;
    const uint32_t g = (px >> 8) & 0xFFu;
    const uint32_t b = px & 0xFFu;
    uint32_t m = (r > g) ? r : g;
    return (b > m) ? b : m;
}

void DrawMaskText(
    HDC hdc,
    int fontHeight,
    int weight,
    const wchar_t *text,
    const RECT &rc,
    UINT format
) {
    if (!text || !text[0]) return;
    HFONT hFont = CreateFontW(
        -fontHeight,
        0, 0, 0,
        weight,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_TT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_SWISS,
        L"Segoe UI"
    );
    HGDIOBJ oldFont = hFont ? SelectObject(hdc, hFont) : nullptr;
    RECT mutableRc = rc;
    DrawTextW(hdc, text, -1, &mutableRc, format);
    if (oldFont) SelectObject(hdc, oldFont);
    if (hFont) DeleteObject(hFont);
}

uint32_t PackPremulBgra(float r, float g, float b, float a) {
    const float ca = Clamp01(a);
    const uint32_t aByte = static_cast<uint32_t>(ca * 255.0f + 0.5f);
    if (aByte == 0u) return 0u;
    uint32_t rByte = static_cast<uint32_t>(Clamp01(r / 255.0f) * ca * 255.0f + 0.5f);
    uint32_t gByte = static_cast<uint32_t>(Clamp01(g / 255.0f) * ca * 255.0f + 0.5f);
    uint32_t bByte = static_cast<uint32_t>(Clamp01(b / 255.0f) * ca * 255.0f + 0.5f);
    if (rByte > aByte) rByte = aByte;
    if (gByte > aByte) gByte = aByte;
    if (bByte > aByte) bByte = aByte;
    return (aByte << 24) | (rByte << 16) | (gByte << 8) | bByte;
}

} // namespace

LanguageSwitchHud::~LanguageSwitchHud() {
    Destroy();
}

bool LanguageSwitchHud::EnsureClassRegistered() {
    WNDCLASSEXW wc{};
    if (GetClassInfoExW(g_hInst, kHudWndClass, &wc)) {
        return true;
    }
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = kHudWndClass;
    if (RegisterClassExW(&wc) != 0) {
        return true;
    }
    return GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

LRESULT CALLBACK LanguageSwitchHud::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_TIMER:
        if (wParam == kHideTimerId) {
            KillTimer(hwnd, kHideTimerId);
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void LanguageSwitchHud::Hide() {
    if (m_hwnd && IsWindow(m_hwnd)) {
        KillTimer(m_hwnd, kHideTimerId);
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

void LanguageSwitchHud::Destroy() {
    if (m_hwnd) {
        if (IsWindow(m_hwnd)) {
            KillTimer(m_hwnd, kHideTimerId);
            DestroyWindow(m_hwnd);
        }
        m_hwnd = nullptr;
    }
}

void LanguageSwitchHud::Show(
    HWND hwndAnchor,
    uint32_t typingLanguage,
    bool isVni,
    bool smartBilingual,
    bool latinAutoAccent,
    uint32_t toggleHotkeyMode,
    uint32_t uiLangPref
) {
    if (!EnsureClassRegistered()) {
        return;
    }

    if (!m_hwnd || !IsWindow(m_hwnd)) {
        m_hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            kHudWndClass,
            L"",
            WS_POPUP,
            0, 0, 1, 1,
            nullptr,
            nullptr,
            g_hInst,
            nullptr
        );
        if (!m_hwnd) {
            return;
        }
    }

    const uint32_t normLang = NormalizeTypingLanguage(typingLanguage);
    const win_l10n::UiLang uiLang = win_l10n::ResolveUiLanguage(uiLangPref);
    const wchar_t *code = win_l10n::TypingLanguageCode(normLang);
    const wchar_t *nativeName = win_l10n::TypingLanguageNativeName(normLang);

    std::wstring subtitle;
    if (normLang == 0u) {
        subtitle = isVni ? L"VNI" : L"Telex";
        subtitle += L" \u2022 ";
        subtitle += smartBilingual
            ? win_l10n::TrKey(uiLang, L"Song ng\u1EEF", L"Bilingual")
            : win_l10n::TrKey(uiLang, L"Thu\u1EA7n Vi\u1EC7t", L"Pure VI");
    } else if (normLang == 1u) {
        subtitle = latinAutoAccent
            ? L"Auto-Fix"
            : win_l10n::TrKey(uiLang, L"G\u00F5 th\u1EB3ng", L"Direct");
    } else if (normLang != 6u) {
        subtitle = latinAutoAccent
            ? L"Auto-Accent"
            : win_l10n::TrKey(uiLang, L"G\u00F5 th\u1EB3ng", L"Direct");
    } else {
        subtitle = L"Direct";
    }

    const uint32_t normHotkey = NormalizeToggleHotkeyMode(toggleHotkeyMode);
    if (normHotkey != 1u) {
        subtitle += L" \u2022 ";
        subtitle += win_l10n::StrToggleHotkeyPill(uiLang, normHotkey);
    }

    const float scale = ResolveHudDpiScale(hwndAnchor);
    const int width = static_cast<int>(std::lround(268.0f * scale));
    const int height = static_cast<int>(std::lround(54.0f * scale));
    if (width <= 0 || height <= 0) {
        return;
    }

    HDC hScreenDc = GetDC(nullptr);
    if (!hScreenDc) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t *outPixels = nullptr;
    uint32_t *primaryMaskPixels = nullptr;
    uint32_t *subMaskPixels = nullptr;
    HBITMAP hbmOut = CreateDIBSection(hScreenDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void **>(&outPixels), nullptr, 0);
    HBITMAP hbmPrimary = CreateDIBSection(hScreenDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void **>(&primaryMaskPixels), nullptr, 0);
    HBITMAP hbmSub = CreateDIBSection(hScreenDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void **>(&subMaskPixels), nullptr, 0);
    HDC hMemDc = CreateCompatibleDC(hScreenDc);
    if (!hbmOut || !hbmPrimary || !hbmSub || !outPixels || !primaryMaskPixels || !subMaskPixels || !hMemDc) {
        if (hMemDc) DeleteDC(hMemDc);
        if (hbmSub) DeleteObject(hbmSub);
        if (hbmPrimary) DeleteObject(hbmPrimary);
        if (hbmOut) DeleteObject(hbmOut);
        ReleaseDC(nullptr, hScreenDc);
        return;
    }

    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::memset(primaryMaskPixels, 0, pixelCount * sizeof(uint32_t));
    std::memset(subMaskPixels, 0, pixelCount * sizeof(uint32_t));

    // Layout geometry (logical DIP scaled)
    const float badgeL = 12.0f * scale;
    const float badgeT = 11.0f * scale;
    const float badgeR = 46.0f * scale;
    const float badgeB = 43.0f * scale;
    const float badgeRadius = 8.0f * scale;

    RECT rcBadge{
        static_cast<LONG>(std::lround(badgeL)),
        static_cast<LONG>(std::lround(badgeT)),
        static_cast<LONG>(std::lround(badgeR)),
        static_cast<LONG>(std::lround(badgeB))
    };
    RECT rcTitle{
        static_cast<LONG>(std::lround(58.0f * scale)),
        static_cast<LONG>(std::lround(7.0f * scale)),
        static_cast<LONG>(std::lround(width - 12.0f * scale)),
        static_cast<LONG>(std::lround(30.0f * scale))
    };
    RECT rcSub{
        static_cast<LONG>(std::lround(58.0f * scale)),
        static_cast<LONG>(std::lround(28.0f * scale)),
        static_cast<LONG>(std::lround(width - 12.0f * scale)),
        static_cast<LONG>(std::lround(47.0f * scale))
    };

    SetBkMode(hMemDc, TRANSPARENT);
    SetTextColor(hMemDc, RGB(255, 255, 255));

    // Render bright white glyphs (badge code + language name) onto primary mask
    HGDIOBJ oldBmp = SelectObject(hMemDc, hbmPrimary);
    DrawMaskText(
        hMemDc,
        static_cast<int>(std::lround(13.5f * scale)),
        FW_BOLD,
        code,
        rcBadge,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX
    );
    DrawMaskText(
        hMemDc,
        static_cast<int>(std::lround(15.0f * scale)),
        FW_SEMIBOLD,
        nativeName,
        rcTitle,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS
    );
    GdiFlush();

    // Render muted subtitle onto secondary mask
    SelectObject(hMemDc, hbmSub);
    DrawMaskText(
        hMemDc,
        static_cast<int>(std::lround(11.5f * scale)),
        FW_NORMAL,
        subtitle.c_str(),
        rcSub,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS
    );
    GdiFlush();

    // Composite premultiplied BGRA capsule
    const float capInset = 1.0f * scale;
    const float capRadius = 14.0f * scale;
    const float borderThick = MaxF(1.0f, 1.15f * scale);

    for (int y = 0; y < height; ++y) {
        const float fy = static_cast<float>(y) + 0.5f;
        for (int x = 0; x < width; ++x) {
            const float fx = static_cast<float>(x) + 0.5f;
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);

            const float capSdf = RoundedRectSdf(
                fx, fy,
                capInset, capInset,
                static_cast<float>(width) - capInset,
                static_cast<float>(height) - capInset,
                capRadius
            );
            const float capAlpha = Clamp01(0.5f - capSdf);
            if (capAlpha <= 0.0f) {
                outPixels[idx] = 0u;
                continue;
            }

            // Base translucent dark obsidian-teal surface
            float outR = 17.0f;
            float outG = 26.0f;
            float outB = 24.0f;
            float outA = 0.93f * capAlpha;

            // Subtle 1px emerald hairline border
            if (capSdf > -borderThick - 1.0f) {
                const float innerEdge = Clamp01((capSdf + borderThick) + 0.5f);
                const float ring = innerEdge * capAlpha;
                outR = outR + (56.0f - outR) * ring;
                outG = outG + (116.0f - outG) * ring;
                outB = outB + (103.0f - outB) * ring;
                outA = MaxF(outA, 0.97f * ring);
            }

            // SenBoard Teal left pill badge (#0B4D43)
            const float bSdf = RoundedRectSdf(fx, fy, badgeL, badgeT, badgeR, badgeB, badgeRadius);
            const float bCov = Clamp01(0.5f - bSdf) * capAlpha;
            if (bCov > 0.0f) {
                outR = outR + (11.0f - outR) * bCov;
                outG = outG + (77.0f - outG) * bCov;
                outB = outB + (67.0f - outB) * bCov;
                outA = outA + (1.0f - outA) * bCov;
            }

            // Secondary muted text (#A9C4BC)
            const uint32_t sMax = MaxRgbChannel(subMaskPixels[idx]);
            if (sMax > 0u) {
                const float sCov = (static_cast<float>(sMax) / 255.0f) * capAlpha;
                outR = outR + (169.0f - outR) * sCov;
                outG = outG + (196.0f - outG) * sCov;
                outB = outB + (188.0f - outB) * sCov;
                outA = outA + (1.0f - outA) * sCov;
            }

            // Primary crisp white text (#FFFFFF)
            const uint32_t pMax = MaxRgbChannel(primaryMaskPixels[idx]);
            if (pMax > 0u) {
                const float pCov = (static_cast<float>(pMax) / 255.0f) * capAlpha;
                outR = outR + (255.0f - outR) * pCov;
                outG = outG + (255.0f - outG) * pCov;
                outB = outB + (255.0f - outB) * pCov;
                outA = outA + (1.0f - outA) * pCov;
            }

            outPixels[idx] = PackPremulBgra(outR, outG, outB, outA);
        }
    }

    // Resolve monitor position (centered near bottom of active monitor's work area)
    HMONITOR hMon = nullptr;
    if (hwndAnchor && IsWindow(hwndAnchor)) {
        hMon = MonitorFromWindow(hwndAnchor, MONITOR_DEFAULTTONEAREST);
    }
    if (!hMon) {
        POINT pt{};
        GetCursorPos(&pt);
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    }
    RECT rcWork{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (hMon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi)) {
            rcWork = mi.rcWork;
        }
    }

    POINT ptDst{
        rcWork.left + ((rcWork.right - rcWork.left) - width) / 2,
        rcWork.bottom - height - static_cast<int>(std::lround(72.0f * scale))
    };
    if (ptDst.y < rcWork.top + 16) {
        ptDst.y = rcWork.top + 16;
    }
    SIZE szWnd{ width, height };
    POINT ptSrc{ 0, 0 };
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    SelectObject(hMemDc, hbmOut);
    UpdateLayeredWindow(m_hwnd, hScreenDc, &ptDst, &szWnd, hMemDc, &ptSrc, 0, &bf, ULW_ALPHA);
    SetWindowPos(
        m_hwnd,
        HWND_TOPMOST,
        ptDst.x,
        ptDst.y,
        width,
        height,
        SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE
    );
    SetTimer(m_hwnd, kHideTimerId, kHudDurationMs, nullptr);

    SelectObject(hMemDc, oldBmp);
    DeleteDC(hMemDc);
    DeleteObject(hbmSub);
    DeleteObject(hbmPrimary);
    DeleteObject(hbmOut);
    ReleaseDC(nullptr, hScreenDc);
}
