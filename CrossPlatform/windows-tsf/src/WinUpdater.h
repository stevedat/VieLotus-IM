// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace vielotus_win_updater {

inline constexpr const char *kCurrentAppVersionUtf8 = "2.1.8";
inline constexpr const wchar_t *kCurrentAppVersionWide = L"2.1.8";

enum class WinUpdateStatus : int {
    Idle = 0,
    Checking = 1,
    UpToDate = 2,
    UpdateAvailable = 3,
    Downloading = 4,
    Verifying = 5,
    Installing = 6,
    Error = 7
};

struct WinUpdateManifest {
    std::string version{};
    std::string assetName{};
    std::string downloadUrl{};
    std::string sha256{};
    std::string checksumsUrl{};
    std::string releaseNotes{};
    std::string releasePageUrl{};
};

using ProgressCallback = std::function<void(int percent, uint64_t downloadedBytes, uint64_t totalBytes)>;

bool CheckForWindowsUpdateSync(
    const char *currentVersion,
    WinUpdateManifest &outManifest,
    bool &outUpdateAvailable,
    std::string &outError
);

bool DownloadAndVerifyWindowsUpdate(
    const WinUpdateManifest &manifest,
    std::atomic<bool> *cancelFlag,
    const ProgressCallback &onProgress,
    std::wstring &outInstallerPath,
    std::string &outError
);

bool LaunchVerifiedWindowsInstaller(
    const std::wstring &installerPath,
    HWND hwndParent
);

std::wstring Utf8ToWideString(const std::string &utf8);

} // namespace vielotus_win_updater
