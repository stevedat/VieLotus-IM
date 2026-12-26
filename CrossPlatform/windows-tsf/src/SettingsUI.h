/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include "PrefsStore.h"

using VieLotusActivateProfilesFn = void (*)(bool forceLangListSync);

void SyncStartWithWindowsRegistry(bool enable);
bool ConvertWindowsClipboardCharset(HWND hwndOwner, uint32_t charsetMode, uint32_t typingLanguage);
bool RunConflictResolutionPrompt(HWND hwnd, uint32_t uiLanguage, bool silentWhenClean, std::wstring *outLogLine = nullptr);
void BringSettingsWindowToFront(HWND hwnd);
bool WakeExistingSettingsWindow();
void ShowVieLotusSettingsDialog(
    HINSTANCE hInstance,
    HWND hwndParent,
    bool startHiddenInTray,
    VieLotusActivateProfilesFn onActivateProfiles
);
void ShowVieLotusFeedbackDialog(
    HINSTANCE hInstance,
    HWND hwndParent,
    const VieLotusWindowsPrefs &prefs
);
