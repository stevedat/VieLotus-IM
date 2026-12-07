/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#ifndef VIELOTUS_H
#define VIELOTUS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque pointer to a typing session instance
typedef void* vielotus_session_t;

/// Input method layout type
typedef enum {
    VIELOTUS_INPUT_TELEX = 0,
    VIELOTUS_INPUT_VNI = 1
} vielotus_input_method_t;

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

/// Input grammar profile (0 = Classic Telex/VNI, 1 = SEN Flex free-order)
typedef enum {
    VIELOTUS_GRAMMAR_CLASSIC = 0,
    VIELOTUS_GRAMMAR_SEN_FLEX = 1
} vielotus_grammar_profile_t;

/// Result action returned after feeding a keystroke to the session
typedef enum {
    VIELOTUS_ACTION_PASSTHROUGH = 0, // Key not handled; let host application process it
    VIELOTUS_ACTION_CONSUMED    = 1, // Key consumed internally; update composing text
    VIELOTUS_ACTION_REPLACE     = 2, // Host should delete backspaces and insert text
    VIELOTUS_ACTION_COMMIT      = 3, // Word committed to host application
    VIELOTUS_ACTION_RESET       = 4  // Composition cancelled or cleared
} vielotus_action_t;

// ============================================================================
// Lifecycle Management
// ============================================================================

/// Creates a new typing session with default Telex settings.
vielotus_session_t vielotus_create_session(void);

/// Destroys a typing session and frees all allocated memory.
void vielotus_destroy_session(vielotus_session_t session);

/// Resets session composition state (clears active buffer).
void vielotus_reset_session(vielotus_session_t session);

// ============================================================================
// Configuration
// ============================================================================

/// Sets the input method (0 = Telex, 1 = VNI).
void vielotus_set_input_method(vielotus_session_t session, vielotus_input_method_t method);

/// Sets the grammar profile (0 = Classic, 1 = SEN Flex).
void vielotus_set_grammar_profile(vielotus_session_t session, int32_t profile);

/// Returns the active grammar profile (0 = Classic, 1 = SEN Flex).
int32_t vielotus_get_grammar_profile(vielotus_session_t session);

/// Enables or disables shorthand macro expansion on word commit (default: false).
void vielotus_set_macro_enabled(vielotus_session_t session, bool enabled);

/// Replaces the shared macro dictionary from a flat UTF-8 JSON object (`{"key": "expansion", ...}`).
/// Returns true on valid JSON object; on failure, returns false and preserves the existing dictionary.
bool vielotus_load_macros_json(const char* json_utf8);

/// Resets the shared macro dictionary to the built-in 36 factory defaults.
void vielotus_reset_default_macros(void);

/// Enables or disables smart bilingual auto-restore.
void vielotus_set_smart_bilingual(vielotus_session_t session, bool enabled);

/// Sets Vietnamese tone placement for open oa/oe/uy diphthongs:
/// true = modern (oà/oè/uý: hoà, khoẻ, tuý; default),
/// false = traditional (òa/òe/úy: hòa, khỏe, túy).
void vielotus_set_modern_orthography(vielotus_session_t session, bool enabled);

/// Enables or disables Quick Telex onset shorthand (cc=ch, gg=gi, qq=qu).
void vielotus_set_quick_telex(vielotus_session_t session, bool enabled);

/// Enables or disables Extended Telex ('w' -> 'ư' after valid Vietnamese consonant onsets including 'đ'). Default: false.
void vielotus_set_extended_telex_w(vielotus_session_t session, bool enabled);

/// Enables or disables Relaxed Coda shorthand (-g -> -ng and informal -h/-k preservation).
void vielotus_set_relaxed_coda(vielotus_session_t session, bool enabled);

// ============================================================================
// Keystroke Processing
// ============================================================================

/// Feeds a single UTF-8 codepoint into the session.
/// Returns the resulting action code (0..4).
int32_t vielotus_feed_char(vielotus_session_t session, uint32_t codepoint);

/// Feeds a backspace keystroke into the session.
/// Returns the resulting action code (0..4).
int32_t vielotus_feed_backspace(vielotus_session_t session);

/// Feeds a full key event with scan code, ASCII char, and modifier flags.
/// Returns the resulting action code (0..4).
int32_t vielotus_feed_key(
    vielotus_session_t session,
    uint32_t key_code,
    char char_code,
    uint32_t modifiers
);

/// Explicitly commits the current composing word (triggers Smart Bilingual and macro resolution).
/// Returns the resulting action code (0..4).
int32_t vielotus_commit_word(vielotus_session_t session);

/// Convenience function feeding character and extracting backspaces and replacement text directly.
int32_t vielotus_feed_char_ex(
    vielotus_session_t session,
    uint32_t codepoint,
    int32_t* out_backspaces,
    const char** out_text
);

/// Returns the action from the most recent feed call.
int32_t vielotus_get_last_action(vielotus_session_t session);

/// Returns the number of trailing UTF-16 code units to delete from the most recent feed call.
int32_t vielotus_get_last_backspaces(vielotus_session_t session);

/// Returns the replacement string to insert from the most recent feed call (valid until next feed).
const char* vielotus_get_last_text(vielotus_session_t session);

/// Returns true if the most recent commit action replaced the composed word (e.g. Smart Bilingual restore or Macro).
bool vielotus_get_last_is_override(vielotus_session_t session);

// ============================================================================
// Buffer & State Inspection
// ============================================================================

/// Checks whether the session is currently composing a syllable.
bool vielotus_is_composing(vielotus_session_t session);

/// Returns the current composing string (UTF-8 encoded, valid until next call).
const char* vielotus_get_composing_text(vielotus_session_t session);

/// Returns the raw typed ASCII string before Vietnamese transformation.
const char* vielotus_get_raw_text(vielotus_session_t session);

/// Appends preceding text into the session's context window for bilingual detection.
void vielotus_append_context(vielotus_session_t session, const char* context_word);

/// Synchronizes and arms the word immediately preceding the cursor when idle, enabling seamless post-commit tone edits and backspacing.
void vielotus_sync_armed_word(vielotus_session_t session, const char* before_context_utf8);

// ============================================================================
// Version & Metadata
// ============================================================================

/// Returns the SemVer string of the VieLotus Core engine (e.g. "1.0.0").
const char* vielotus_get_version(void);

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

#endif // VIELOTUS_H
