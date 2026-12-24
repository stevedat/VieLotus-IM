/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include "Globals.h"
#include <cstdint>

class LanguageSwitchHud {
public:
    LanguageSwitchHud() = default;
    ~LanguageSwitchHud();

    LanguageSwitchHud(const LanguageSwitchHud &) = delete;
    LanguageSwitchHud &operator=(const LanguageSwitchHud &) = delete;

    void Show(
        HWND hwndAnchor,
        uint32_t typingLanguage,
        bool isVni,
        bool smartBilingual,
        bool latinAutoAccent,
        uint32_t toggleHotkeyMode,
        uint32_t uiLangPref
    );

    void Hide();
    void Destroy();

private:
    static constexpr UINT_PTR kHideTimerId = 0x564C4855u; // 'VLHU'
    static constexpr UINT kHudDurationMs = 850u;
    static constexpr const wchar_t *kHudWndClass = L"VieLotusLanguageSwitchHudWnd";

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static bool EnsureClassRegistered();

    HWND m_hwnd{nullptr};
};
