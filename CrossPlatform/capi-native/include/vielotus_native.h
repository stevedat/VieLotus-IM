/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#ifndef VIELOTUS_NATIVE_H
#define VIELOTUS_NATIVE_H

/*
 * Native C++20 C-ABI extensions implemented by CrossPlatform/capi-native
 * (libVieLotusCAPI.so / WindowsNativeEngine.cpp).
 *
 * Note: The Swift dynamic library product (`VieLotusCAPI` in Package.swift)
 * implements only the base ABI declared in `vielotus.h`.
 */
#include "vielotus.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Active desktop typing language (0 = Vietnamese default, 1..7 = optional Latin languages)
typedef enum {
    VIELOTUS_LANG_VIETNAMESE = 0,
    VIELOTUS_LANG_ENGLISH = 1,
    VIELOTUS_LANG_SPANISH = 2,
    VIELOTUS_LANG_PORTUGUESE = 3,
    VIELOTUS_LANG_FRENCH = 4,
    VIELOTUS_LANG_GERMAN = 5,
    VIELOTUS_LANG_INDONESIAN = 6,
    VIELOTUS_LANG_ITALIAN = 7
} vielotus_typing_language_t;

/// Clipboard character encoding / normalization mode
typedef enum {
    VIELOTUS_CLIPBOARD_NFD_TO_NFC = 0,
    VIELOTUS_CLIPBOARD_TCVN3_TO_UNICODE = 1,
    VIELOTUS_CLIPBOARD_VNI_TO_UNICODE = 2
} vielotus_clipboard_mode_t;

#define VIELOTUS_CLIPBOARD_MASK_NFD_TO_NFC (1u << 0)
#define VIELOTUS_CLIPBOARD_MASK_TCVN3      (1u << 1)
#define VIELOTUS_CLIPBOARD_MASK_VNI        (1u << 2)

/// Enables or disables Extended Telex ('w' -> 'ư' after valid Vietnamese consonant onsets including 'đ'). Default: false.
void vielotus_set_extended_telex_w(vielotus_session_t session, bool enabled);

/// Clears accumulated cross-word bilingual and collocation context without altering configuration or active word state.
void vielotus_clear_context(vielotus_session_t session);

// ============================================================================
// Multi-Language Latin Support & Clipboard Conversion (Desktop C++20 C-ABI)
// ============================================================================

/// Sets the active typing language for this session (default: VIELOTUS_LANG_VIETNAMESE).
void vielotus_set_typing_language(vielotus_session_t session, vielotus_typing_language_t language);

/// Returns the active typing language for this session.
vielotus_typing_language_t vielotus_get_typing_language(vielotus_session_t session);

/// Enables or disables Latin auto-accent / auto-fix for non-Vietnamese languages (default: true).
void vielotus_set_latin_auto_accent(vielotus_session_t session, bool enabled);

/// Returns whether Latin auto-accent / auto-fix is enabled for this session.
bool vielotus_get_latin_auto_accent(vielotus_session_t session);

/// Returns true if a recent Latin auto-accent replacement can be reverted by one Backspace.
bool vielotus_has_latin_pending_undo(vielotus_session_t session);

/// Returns a bitmask of supported clipboard conversion modes (`VIELOTUS_CLIPBOARD_MASK_*`) for `language`.
uint32_t vielotus_supported_clipboard_modes(vielotus_typing_language_t language);

/// Converts UTF-8 text according to `mode` and `language` into `out_utf8` (null-terminated).
bool vielotus_convert_text_charset(
    const char *input_utf8,
    vielotus_clipboard_mode_t mode,
    vielotus_typing_language_t language,
    char *out_utf8,
    int32_t max_out,
    int32_t *out_len
);

#ifdef __cplusplus
}
#endif

#endif // VIELOTUS_NATIVE_H
