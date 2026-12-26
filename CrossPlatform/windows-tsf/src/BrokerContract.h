/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include <windows.h>
#include <cstdint>

namespace vielotus_broker {

// Dedicated Out-of-Process COM LocalServer32 CLSID/AppID for on-demand activation
// of VieLotusSettings.exe from AppContainer / UWP / Windows 11 Notepad / Edge / Win32 apps
// with ZERO always-running background process.
// {C7B08E9D-4762-4C97-8B1F-522197A598DF}
inline constexpr GUID kClsidSenBoardSettingsBroker = {
    0xc7b08e9d, 0x4762, 0x4c97, { 0x8b, 0x1f, 0x52, 0x21, 0x97, 0xa5, 0x98, 0xdf }
};

inline constexpr const wchar_t *kClsidSenBoardSettingsBrokerStr =
    L"{C7B08E9D-4762-4C97-8B1F-522197A598DF}";

inline constexpr const wchar_t *kSenBoardBrokerDesc =
    L"SenBoard Settings Broker";

// COM AppID Security Descriptors (non-NULL Owner/Group required by rpcss):
// Grants Local Launch/Activate (0xB) and Local Access (0x3) to:
//   SY (LocalSystem), BA (Built-in Admins), IU (Interactive Users), PS (Principal Self),
//   AC (S-1-15-2-1 ALL APPLICATION PACKAGES), and S-1-15-2-2 (ALL RESTRICTED APPLICATION PACKAGES).
inline constexpr const wchar_t *kSenBoardBrokerLaunchSddl =
    L"O:BAG:BAD:(A;;0xB;;;SY)(A;;0xB;;;BA)(A;;0xB;;;IU)(A;;0xB;;;PS)(A;;0xB;;;AC)(A;;0xB;;;S-1-15-2-2)";

inline constexpr const wchar_t *kSenBoardBrokerAccessSddl =
    L"O:BAG:BAD:(A;;0x3;;;SY)(A;;0x3;;;BA)(A;;0x3;;;IU)(A;;0x3;;;PS)(A;;0x3;;;AC)(A;;0x3;;;S-1-15-2-2)";

// Standard IDispatch DISPIDs (marshaled universally by oleaut32 PSOAInterface — no proxy/stub DLL)
inline constexpr uint32_t kBrokerCmdOpenSettings                    = 1u;
inline constexpr uint32_t kBrokerCmdConvertClipboardNfd             = 2u;
inline constexpr uint32_t kBrokerCmdConvertClipboardTcvn3           = 3u;
inline constexpr uint32_t kBrokerCmdConvertClipboardVni             = 4u;
inline constexpr uint32_t kBrokerCmdSyncPrefs                       = 5u;
inline constexpr uint32_t kBrokerCmdConvertClipboardStripDiacritics = 6u;
inline constexpr uint32_t kBrokerCmdConvertClipboardUppercase       = 7u;
inline constexpr uint32_t kBrokerCmdConvertClipboardLowercase       = 8u;
inline constexpr uint32_t kBrokerCmdConvertClipboardTitleCase       = 9u;
inline constexpr uint32_t kBrokerCmdConvertClipboardUnicodeToTcvn3  = 10u;
inline constexpr uint32_t kBrokerCmdConvertClipboardUnicodeToVni    = 11u;
inline constexpr uint32_t kBrokerCmdResolveConflicts                = 12u;
inline constexpr uint32_t kBrokerCmdSetInputMethodTelex             = 13u;
inline constexpr uint32_t kBrokerCmdSetInputMethodVni               = 14u;
inline constexpr uint32_t kBrokerCmdMax                             = 14u;

} // namespace vielotus_broker
