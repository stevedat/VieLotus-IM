/*
 * VieLotusIM (Sen Việt) — Shared Linux Engine Support Header (IBus & Fcitx5)
 * Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
 *
 * 100% Clean-Room C11 / C++20 header-only utilities shared between
 * `ibus-vielotus` and `fcitx5-vielotus`:
 *   1. Precomposed UTF-8 (NFC) Vietnamese syllable key reconstruction
 *   2. Non-destructive `config.env` parser & atomic key-preserving merge writer
 *   3. `PresentationRules` (`typing-modes.yml`) glob parser & matcher
 *      (ported from `Sources/VieLotusCore/PresentationRules.swift`)
 *   4. `mtime`-gated `macros.json` hot-reloader via `vielotus.h` C-ABI
 *   5. Developer Mode inline (`...`) & fenced (```...```) code bypass FSM
 */

#ifndef VIELOTUS_LINUX_COMMON_H
#define VIELOTUS_LINUX_COMMON_H

#if !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "vielotus.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define VL_COMMON_UNUSED __attribute__((unused))
#else
#define VL_COMMON_UNUSED
#endif

/* ==========================================================================
 * 1. Precomposed UTF-8 Vietnamese Syllable Key Reconstruction
 * ========================================================================== */

typedef struct {
    const char *lower_utf8;
    const char *upper_utf8;
    char lower_base;
    char upper_base;
    uint8_t mod;  /* 0=none, 1=d-stroke, 2=circumflex(^), 3=breve(ă), 4=horn(ư/ơ) */
    uint8_t tone; /* 0=none, 1=grave(f/2), 2=acute(s/1), 3=hook(r/3), 4=tilde(x/4), 5=dot(j/5) */
} vl_utf8_char_map_t;

static const vl_utf8_char_map_t kVlVnUtf8Map[] VL_COMMON_UNUSED = {
    { "đ", "Đ", 'd', 'D', 1, 0 },
    { "à", "À", 'a', 'A', 0, 1 }, { "á", "Á", 'a', 'A', 0, 2 }, { "ả", "Ả", 'a', 'A', 0, 3 }, { "ã", "Ã", 'a', 'A', 0, 4 }, { "ạ", "Ạ", 'a', 'A', 0, 5 },
    { "ă", "Ă", 'a', 'A', 3, 0 }, { "ằ", "Ằ", 'a', 'A', 3, 1 }, { "ắ", "Ắ", 'a', 'A', 3, 2 }, { "ẳ", "Ẳ", 'a', 'A', 3, 3 }, { "ẵ", "Ẵ", 'a', 'A', 3, 4 }, { "ặ", "Ặ", 'a', 'A', 3, 5 },
    { "â", "Â", 'a', 'A', 2, 0 }, { "ầ", "Ầ", 'a', 'A', 2, 1 }, { "ấ", "Ấ", 'a', 'A', 2, 2 }, { "ẩ", "Ẩ", 'a', 'A', 2, 3 }, { "ẫ", "Ẫ", 'a', 'A', 2, 4 }, { "ậ", "Ậ", 'a', 'A', 2, 5 },
    { "è", "È", 'e', 'E', 0, 1 }, { "é", "É", 'e', 'E', 0, 2 }, { "ẻ", "Ẻ", 'e', 'E', 0, 3 }, { "ẽ", "Ẽ", 'e', 'E', 0, 4 }, { "ẹ", "Ẹ", 'e', 'E', 0, 5 },
    { "ê", "Ê", 'e', 'E', 2, 0 }, { "ề", "Ề", 'e', 'E', 2, 1 }, { "ế", "Ế", 'e', 'E', 2, 2 }, { "ể", "Ể", 'e', 'E', 2, 3 }, { "ễ", "Ễ", 'e', 'E', 2, 4 }, { "ệ", "Ệ", 'e', 'E', 2, 5 },
    { "ì", "Ì", 'i', 'I', 0, 1 }, { "í", "Í", 'i', 'I', 0, 2 }, { "ỉ", "Ỉ", 'i', 'I', 0, 3 }, { "ĩ", "Ĩ", 'i', 'I', 0, 4 }, { "ị", "Ị", 'i', 'I', 0, 5 },
    { "ò", "Ò", 'o', 'O', 0, 1 }, { "ó", "Ó", 'o', 'O', 0, 2 }, { "ỏ", "Ỏ", 'o', 'O', 0, 3 }, { "õ", "Õ", 'o', 'O', 0, 4 }, { "ọ", "Ọ", 'o', 'O', 0, 5 },
    { "ô", "Ô", 'o', 'O', 2, 0 }, { "ồ", "Ồ", 'o', 'O', 2, 1 }, { "ố", "Ố", 'o', 'O', 2, 2 }, { "ổ", "Ổ", 'o', 'O', 2, 3 }, { "ỗ", "Ỗ", 'o', 'O', 2, 4 }, { "ộ", "Ộ", 'o', 'O', 2, 5 },
    { "ơ", "Ơ", 'o', 'O', 4, 0 }, { "ờ", "Ờ", 'o', 'O', 4, 1 }, { "ớ", "Ớ", 'o', 'O', 4, 2 }, { "ở", "Ở", 'o', 'O', 4, 3 }, { "ỡ", "Ỡ", 'o', 'O', 4, 4 }, { "ợ", "Ợ", 'o', 'O', 4, 5 },
    { "ù", "Ù", 'u', 'U', 0, 1 }, { "ú", "Ú", 'u', 'U', 0, 2 }, { "ủ", "Ủ", 'u', 'U', 0, 3 }, { "ũ", "Ũ", 'u', 'U', 0, 4 }, { "ụ", "Ụ", 'u', 'U', 0, 5 },
    { "ư", "Ư", 'u', 'U', 4, 0 }, { "ừ", "Ừ", 'u', 'U', 4, 1 }, { "ứ", "Ứ", 'u', 'U', 4, 2 }, { "ử", "Ử", 'u', 'U', 4, 3 }, { "ữ", "Ữ", 'u', 'U', 4, 4 }, { "ự", "Ự", 'u', 'U', 4, 5 },
    { "ỳ", "Ỳ", 'y', 'Y', 0, 1 }, { "ý", "Ý", 'y', 'Y', 0, 2 }, { "ỷ", "Ỷ", 'y', 'Y', 0, 3 }, { "ỹ", "Ỹ", 'y', 'Y', 0, 4 }, { "ỵ", "Ỵ", 'y', 'Y', 0, 5 },
};

static inline VL_COMMON_UNUSED size_t vl_utf8_char_len(unsigned char b) {
    if ((b & 0x80) == 0) return 1;
    if ((b & 0xE0) == 0xC0) return 2;
    if ((b & 0xF0) == 0xE0) return 3;
    if ((b & 0xF8) == 0xF0) return 4;
    return 1;
}

static inline VL_COMMON_UNUSED size_t vl_utf8_codepoint_count(const char *utf8_str) {
    if (!utf8_str) return 0;
    size_t count = 0;
    for (const unsigned char *p = (const unsigned char *)utf8_str; *p; p++) {
        if ((*p & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
}

static inline VL_COMMON_UNUSED const char *vl_utf8_after_first_space(const char *utf8_str) {
    if (!utf8_str) return "";
    const char *sp = strchr(utf8_str, ' ');
    return sp ? (sp + 1) : utf8_str;
}

static inline VL_COMMON_UNUSED char vl_ascii_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static inline VL_COMMON_UNUSED uint8_t vl_telex_tone_for_key(char lower_key) {
    switch (lower_key) {
        case 'f': return 1; /* grave (huyền) */
        case 's': return 2; /* acute (sắc) */
        case 'r': return 3; /* hook (hỏi) */
        case 'x': return 4; /* tilde (ngã) */
        case 'j': return 5; /* dot (nặng) */
        default: return 0;
    }
}

static inline VL_COMMON_UNUSED bool vl_has_non_ascii(const char *utf8_str) {
    if (!utf8_str) return false;
    for (const unsigned char *p = (const unsigned char *)utf8_str; *p; p++) {
        if (*p >= 0x80) return true;
    }
    return false;
}

static inline VL_COMMON_UNUSED uint8_t vl_active_tone_of_utf8(const char *utf8_str) {
    if (!utf8_str) return 0;
    const char *p = utf8_str;
    const size_t map_len = sizeof(kVlVnUtf8Map) / sizeof(kVlVnUtf8Map[0]);
    while (*p) {
        size_t clen = vl_utf8_char_len((unsigned char)*p);
        if (clen > 1) {
            for (size_t i = 0; i < map_len; i++) {
                if ((strlen(kVlVnUtf8Map[i].lower_utf8) == clen && strncmp(p, kVlVnUtf8Map[i].lower_utf8, clen) == 0) ||
                    (strlen(kVlVnUtf8Map[i].upper_utf8) == clen && strncmp(p, kVlVnUtf8Map[i].upper_utf8, clen) == 0)) {
                    if (kVlVnUtf8Map[i].tone > 0) {
                        return kVlVnUtf8Map[i].tone;
                    }
                }
            }
        }
        p += clen;
    }
    return 0;
}

static inline VL_COMMON_UNUSED void vl_raw_keys_for_utf8(
    const char *utf8_str,
    bool is_vni,
    char *out,
    size_t out_cap
) {
    if (!out || out_cap == 0) return;
    if (!utf8_str) {
        out[0] = '\0';
        return;
    }
    size_t len = 0;
    char tone_char = 0;
    const char *p = utf8_str;
    const size_t map_len = sizeof(kVlVnUtf8Map) / sizeof(kVlVnUtf8Map[0]);
    while (*p && len + 4 < out_cap) {
        size_t clen = vl_utf8_char_len((unsigned char)*p);
        if (clen == 1) {
            out[len++] = *p;
            p++;
            continue;
        }
        bool matched = false;
        for (size_t i = 0; i < map_len; i++) {
            bool is_lower = (strlen(kVlVnUtf8Map[i].lower_utf8) == clen && strncmp(p, kVlVnUtf8Map[i].lower_utf8, clen) == 0);
            bool is_upper = !is_lower && (strlen(kVlVnUtf8Map[i].upper_utf8) == clen && strncmp(p, kVlVnUtf8Map[i].upper_utf8, clen) == 0);
            if (is_lower || is_upper) {
                char base = is_upper ? kVlVnUtf8Map[i].upper_base : kVlVnUtf8Map[i].lower_base;
                out[len++] = base;
                switch (kVlVnUtf8Map[i].mod) {
                    case 1:
                        out[len++] = is_vni ? '9' : (is_upper ? 'D' : 'd');
                        break;
                    case 2:
                        out[len++] = is_vni ? '6' : kVlVnUtf8Map[i].lower_base;
                        break;
                    case 3:
                        out[len++] = is_vni ? '8' : 'w';
                        break;
                    case 4:
                        if ((base == 'o' || base == 'O') && len >= 3 &&
                            (out[len - 3] == 'u' || out[len - 3] == 'U') &&
                            (out[len - 2] == 'w' || out[len - 2] == '7')) {
                            out[len - 2] = base;
                            out[len - 1] = is_vni ? '7' : 'w';
                        } else {
                            out[len++] = is_vni ? '7' : 'w';
                        }
                        break;
                    default:
                        break;
                }
                if (kVlVnUtf8Map[i].tone > 0 && kVlVnUtf8Map[i].tone <= 5) {
                    tone_char = is_vni ? "021345"[kVlVnUtf8Map[i].tone] : "0fsrxj"[kVlVnUtf8Map[i].tone];
                }
                matched = true;
                break;
            }
        }
        if (!matched) {
            for (size_t k = 0; k < clen && p[k] && len + 1 < out_cap; k++) {
                out[len++] = p[k];
            }
        }
        p += clen;
    }
    if (tone_char != 0 && len + 1 < out_cap) {
        out[len++] = tone_char;
    }
    out[len] = '\0';
}

static inline VL_COMMON_UNUSED size_t vl_encode_utf8_cp(uint32_t cp, char out[5]) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        out[1] = '\0';
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        out[2] = '\0';
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        out[3] = '\0';
        return 3;
    }
    if (cp <= 0x10FFFF) {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        out[4] = '\0';
        return 4;
    }
    out[0] = '\0';
    return 0;
}

/*
 * Returns true only for precomposed Vietnamese codepoints emitted directly by
 * Linux `xkb:vn` keys (top-row 1..4/0 and brackets `[`/`]`: ă â ê ô đ ơ ư) or
 * the Vietnamese-exclusive Latin Extended Additional block (U+1EA0..U+1EFF).
 * Explicitly excludes Western European layout keys (e.g. French AZERTY é/è/à/ù/ç,
 * German ä/ö/ü/ß, Spanish ñ, Italian ì/ò) so EU hardware keyboards pass through cleanly.
 */
static inline VL_COMMON_UNUSED bool vl_is_vietnamese_xkb_precomposed_cp(uint32_t cp) {
    if (cp >= 0x1EA0u && cp <= 0x1EFFu) {
        return true;
    }
    switch (cp) {
        case 0x0102u: case 0x0103u: /* Ă / ă (xkb:vn key 1) */
        case 0x00C2u: case 0x00E2u: /* Â / â (xkb:vn key 2) */
        case 0x00CAu: case 0x00EAu: /* Ê / ê (xkb:vn key 3) */
        case 0x00D4u: case 0x00F4u: /* Ô / ô (xkb:vn key 4) */
        case 0x0110u: case 0x0111u: /* Đ / đ (xkb:vn key 0) */
        case 0x01A0u: case 0x01A1u: /* Ơ / ơ (xkb:vn key ]) */
        case 0x01AFu: case 0x01B0u: /* Ư / ư (xkb:vn key [) */
            return true;
        default:
            return false;
    }
}

/*
 * Translates non-ASCII Vietnamese XKB (`xkb:vn`) / VM-forwarded Unicode keysyms
 * and Unicode combining diacritics (U+0300..U+0323) plus Vietnamese-specific X11
 * dead keys (0xFE60..0xFE62) into canonical ASCII Telex/VNI key sequences so the
 * engine always emits precomposed Unicode NFC instead of leaking NFD marks.
 * Standard European / US-International X11 dead keys (0xFE50..0xFE55: dead_grave,
 * dead_acute, dead_circumflex, dead_tilde, dead_breve) and non-Vietnamese EU
 * letters (é, è, à, ù, ç, ñ, ä, ö, ü, ß) are intentionally left untouched.
 */
static inline VL_COMMON_UNUSED bool vl_keysym_to_raw_seq(
    uint32_t keysym,
    uint32_t unicode_cp,
    bool is_vni,
    char *out_seq,
    size_t out_cap
) {
    if (!out_seq || out_cap < 5) {
        return false;
    }
    out_seq[0] = '\0';

    /* Combining diacritics emitted by XKB `vn` (U+0300..U+0323) & Vietnamese-only dead keys */
    if (unicode_cp == 0x0300) { /* combining grave / huyền */
        out_seq[0] = is_vni ? '2' : 'f';
        out_seq[1] = '\0';
        return true;
    }
    if (unicode_cp == 0x0301) { /* combining acute / sắc */
        out_seq[0] = is_vni ? '1' : 's';
        out_seq[1] = '\0';
        return true;
    }
    if (unicode_cp == 0x0309 || keysym == 0xFE61) { /* combining hook above / dead_hook / hỏi */
        out_seq[0] = is_vni ? '3' : 'r';
        out_seq[1] = '\0';
        return true;
    }
    if (unicode_cp == 0x0303) { /* combining tilde / ngã */
        out_seq[0] = is_vni ? '4' : 'x';
        out_seq[1] = '\0';
        return true;
    }
    if (unicode_cp == 0x0323 || keysym == 0xFE60) { /* combining dot below / dead_belowdot / nặng */
        out_seq[0] = is_vni ? '5' : 'j';
        out_seq[1] = '\0';
        return true;
    }
    if (unicode_cp == 0x031B || keysym == 0xFE62) { /* combining horn / dead_horn */
        out_seq[0] = is_vni ? '7' : 'w';
        out_seq[1] = '\0';
        return true;
    }
    if (unicode_cp == 0x0306) { /* combining breve */
        out_seq[0] = is_vni ? '8' : 'w';
        out_seq[1] = '\0';
        return true;
    }

    if (vl_is_vietnamese_xkb_precomposed_cp(unicode_cp)) {
        char utf8_ch[5];
        size_t ulen = vl_encode_utf8_cp(unicode_cp, utf8_ch);
        if (ulen > 1) {
            const size_t map_len = sizeof(kVlVnUtf8Map) / sizeof(kVlVnUtf8Map[0]);
            for (size_t i = 0; i < map_len; i++) {
                if ((strlen(kVlVnUtf8Map[i].lower_utf8) == ulen &&
                     memcmp(utf8_ch, kVlVnUtf8Map[i].lower_utf8, ulen) == 0) ||
                    (strlen(kVlVnUtf8Map[i].upper_utf8) == ulen &&
                     memcmp(utf8_ch, kVlVnUtf8Map[i].upper_utf8, ulen) == 0)) {
                    vl_raw_keys_for_utf8(utf8_ch, is_vni, out_seq, out_cap);
                    return out_seq[0] != '\0';
                }
            }
        }
    }
    return false;
}

/*
 * Standard X11 modifier & lock keysyms shared verbatim by both IBus (`IBUS_KEY_*`)
 * and Fcitx5 (`FcitxKey_*`). Standalone presses of these keys must never commit or
 * reset an active preedit (fixes Super/Overview, Ctrl/Alt shortcut lag, NumLock).
 */
static inline VL_COMMON_UNUSED bool vl_is_modifier_or_lock_keysym(uint32_t keysym) {
    if (keysym >= 0xFFE1u && keysym <= 0xFFEEu) {
        /* Shift_L/R, Control_L/R, Caps_Lock, Shift_Lock, Meta_L/R, Alt_L/R, Super_L/R, Hyper_L/R */
        return true;
    }
    return keysym == 0xFE03u || /* ISO_Level3_Shift */
           keysym == 0xFE11u || /* ISO_Level5_Shift */
           keysym == 0xFF7Fu || /* Num_Lock */
           keysym == 0xFF14u;   /* Scroll_Lock */
}

/*
 * Returns true if an X11 keysym is a Numpad digit (KP_0..KP_9, 0xFFB0..0xFFB9).
 * In VNI mode, Numpad digits commit the active word and emit literal digits rather
 * than acting as VNI tone/vowel modifiers (top-row '0'..'9' remain VNI diacritics).
 */
static inline VL_COMMON_UNUSED bool vl_is_numpad_digit_keysym(uint32_t keysym) {
    return keysym >= 0xFFB0u && keysym <= 0xFFB9u;
}

/*
 * Maps printable X11 Numpad keysyms (emitted when NumLock is active) to their
 * ASCII equivalents so Numpad digits/operators are committed atomically with
 * preedit (preventing `abc4` -> `4abc` Chrome/Wayland reordering). Navigation
 * keys (`KP_Home..KP_Delete`, `KP_Enter`, `KP_Tab`) are returned unchanged.
 */
static inline VL_COMMON_UNUSED uint32_t vl_normalize_numpad_keysym(uint32_t keysym) {
    if (keysym >= 0xFFB0u && keysym <= 0xFFB9u) {
        return (uint32_t)('0' + (keysym - 0xFFB0u));
    }
    switch (keysym) {
        case 0xFFAAu: return (uint32_t)'*'; /* KP_Multiply */
        case 0xFFABu: return (uint32_t)'+'; /* KP_Add */
        case 0xFFACu: return (uint32_t)','; /* KP_Separator */
        case 0xFFADu: return (uint32_t)'-'; /* KP_Subtract */
        case 0xFFAEu: return (uint32_t)'.'; /* KP_Decimal */
        case 0xFFAFu: return (uint32_t)'/'; /* KP_Divide */
        case 0xFFBDu: return (uint32_t)'='; /* KP_Equal */
        case 0xFF80u: return (uint32_t)' '; /* KP_Space */
        default: return keysym;
    }
}

/* ==========================================================================
 * 2. Non-Destructive `config.env` Reader & Atomic Merge-Writer
 * ========================================================================== */

typedef enum {
    VL_BS_AUTO = 0,
    VL_BS_UINPUT = 1,
    VL_BS_FORWARD = 2
} vl_bs_backend_t;

#define VL_DEFAULT_BS_DELAY_US 22000u
#define VL_MAX_BS_DELAY_US 100000u

typedef struct {
    bool has_input_method;
    bool is_vni;
    bool sen_flex;
    bool smart_bilingual;
    bool modern_orthography;
    bool quick_telex;
    bool extended_telex_w;
    bool relaxed_coda;
    bool macro_enabled;
    bool developer_mode;
    bool preedit_underline;
    char ui_language[16];
    char typing_language[8];
    char enabled_languages[48];
    bool latin_auto_accent;
    char language_switch_hotkey[24];
    bool per_app_language_memory;
    vl_bs_backend_t direct_bs_backend;
    uint32_t direct_bs_delay_us;
} vl_env_config_t;

static inline VL_COMMON_UNUSED void vl_normalize_ui_language(const char *val, char out[16]) {
    if (!out) return;
    if (!val || val[0] == '\0') {
        strcpy(out, "auto");
        return;
    }
    char lo[32];
    size_t j = 0;
    for (; val[j] != '\0' && j + 1 < sizeof(lo); j++) {
        char c = vl_ascii_tolower(val[j]);
        lo[j] = (c == '_') ? '-' : c;
    }
    lo[j] = '\0';
    if (strcmp(lo, "zh-hans") == 0 || strcmp(lo, "zh-cn") == 0 || strcmp(lo, "zh-sg") == 0 || strcmp(lo, "zh") == 0) {
        strcpy(out, "zh-hans");
        return;
    }
    if (strcmp(lo, "zh-hant") == 0 || strcmp(lo, "zh-tw") == 0 || strcmp(lo, "zh-hk") == 0 || strcmp(lo, "zh-mo") == 0) {
        strcpy(out, "zh-hant");
        return;
    }
    if (strncmp(lo, "zh-", 3) == 0) {
        if (strstr(lo, "hant") != NULL || strstr(lo, "-tw") != NULL || strstr(lo, "-hk") != NULL || strstr(lo, "-mo") != NULL) {
            strcpy(out, "zh-hant");
        } else {
            strcpy(out, "zh-hans");
        }
        return;
    }
    if (strcmp(lo, "jp") == 0) {
        strcpy(out, "ja");
        return;
    }
    static const char *const kTwoCharCodes[13] = {
        "vi", "en", "es", "pt", "fr", "de", "id", "it",
        "ja", "ko", "th", "ar", "ru"
    };
    for (int i = 0; i < 13; i++) {
        if (strcmp(lo, kTwoCharCodes[i]) == 0 ||
            (strncmp(lo, kTwoCharCodes[i], 2) == 0 && lo[2] == '-')) {
            strcpy(out, kTwoCharCodes[i]);
            return;
        }
    }
    strcpy(out, "auto");
}

static inline VL_COMMON_UNUSED int vl_ui_code_to_id(const char *code) {
    if (!code) return -1;
    static const char *const kUiCodes[15] = {
        "vi", "en", "es", "pt", "fr", "de", "id", "it",
        "zh-hans", "zh-hant", "ja", "ko", "th", "ar", "ru"
    };
    for (int i = 0; i < 15; i++) {
        if (strcmp(code, kUiCodes[i]) == 0) {
            return i;
        }
    }
    return -1;
}

static inline VL_COMMON_UNUSED int vl_resolve_ui_lang_id(const char *ui_language) {
    char norm[16];
    vl_normalize_ui_language(ui_language, norm);
    int explicit_id = vl_ui_code_to_id(norm);
    if (explicit_id >= 0) {
        return explicit_id;
    }

    char cand[128] = {0};
    const char *lc_all = getenv("LC_ALL");
    if (lc_all && lc_all[0] != '\0') {
        if (strcmp(lc_all, "C") == 0 || strcmp(lc_all, "POSIX") == 0) {
            return 1;
        }
        snprintf(cand, sizeof(cand), "%s", lc_all);
    } else {
        const char *language = getenv("LANGUAGE");
        if (language && language[0] != '\0') {
            const char *colon = strchr(language, ':');
            size_t len = colon ? (size_t)(colon - language) : strlen(language);
            if (len >= sizeof(cand)) len = sizeof(cand) - 1;
            memcpy(cand, language, len);
            cand[len] = '\0';
        }
        if (cand[0] == '\0') {
            const char *lc_msg = getenv("LC_MESSAGES");
            if (lc_msg && lc_msg[0] != '\0') {
                snprintf(cand, sizeof(cand), "%s", lc_msg);
            }
        }
        if (cand[0] == '\0') {
            const char *lang = getenv("LANG");
            if (lang && lang[0] != '\0') {
                snprintf(cand, sizeof(cand), "%s", lang);
            }
        }
    }

    if (cand[0] == '\0') {
        return 1;
    }
    char lo[64];
    size_t k = 0;
    for (; cand[k] != '\0' && cand[k] != '.' && cand[k] != '@' && k + 1 < sizeof(lo); k++) {
        char c = vl_ascii_tolower(cand[k]);
        lo[k] = (c == '_') ? '-' : c;
    }
    lo[k] = '\0';
    vl_normalize_ui_language(lo, norm);
    int detected_id = vl_ui_code_to_id(norm);
    return (detected_id >= 0) ? detected_id : 1;
}

typedef struct vl_ui_tr_entry {
    const char *key;
    const char *langs[13]; /* es, pt, fr, de, id, it, zh-hans, zh-hant, ja, ko, th, ar, ru */
} vl_ui_tr_entry_t;

/* BEGIN GENERATED VL_UI_TR_15 */
static const vl_ui_tr_entry_t k_vl_ui_tr_table[] = {
    { "Auto-Accent", { "Auto-Acentuación", "Auto-Acento", "Auto-Accent", "Auto-Akzent", "Aksen Otomatis", "Auto-Accento", "自动重音 (Auto-Accent)", "自動重音 (Auto-Accent)", "Auto-Accent", "Auto-Accent", "Auto-Accent", "Auto-Accent", "Auto-Accent" } },
    { "Code / IDE Mode (skip inside `code`)", { "Modo Código / IDE (omitir en `code`)", "Modo Código / IDE (pular em `code`)", "Mode Code / IDE (ignorer dans `code`)", "Code-/IDE-Modus (in `code` pausieren)", "Mode Code / IDE (lewati di dalam `code`)", "Modalità Code / IDE (salta in `code`)", "代码 / IDE 模式（跳过 `code` 内文本）", "程式碼 / IDE 模式（略過 `code` 內文字）", "コード / IDE モード（`code` 内はスキップ）", "코드 / IDE 모드 (`code` 내부 건너뛰기)", "โหมด Code / IDE (ข้ามภายใน `code`)", "وضع Code / IDE (تخطي داخل `code`)", "Режим Code / IDE (пропуск внутри `code`)" } },
    { "English Auto-Fix", { "Autocorrección en inglés", "Correção automática (EN)", "Correction auto anglais", "Englisch Auto-Fix", "Perbaikan Otomatis (EN)", "Correzione auto inglese", "英语拼写纠错 (Auto-Fix)", "英語拼字更正 (Auto-Fix)", "英語 Auto-Fix", "영어 Auto-Fix", "แก้คำสะกดอังกฤษ (Auto-Fix)", "تصحيح الإنجليزية (Auto-Fix)", "Английский Auto-Fix" } },
    { "Input Method: Telex (vieetj → việt)", { "Método: Telex (vieetj → việt)", "Método: Telex (vieetj → việt)", "Méthode : Telex (vieetj → việt)", "Eingabe: Telex (vieetj → việt)", "Metode Input: Telex (vieetj → việt)", "Metodo input: Telex (vieetj → việt)", "输入法：Telex (vieetj → việt)", "輸入法：Telex (vieetj → việt)", "入力方式: Telex (vieetj → việt)", "입력 방식: Telex (vieetj → việt)", "วิธีพิมพ์: Telex (vieetj → việt)", "طريقة الإدخال: Telex (vieetj → việt)", "Метод ввода: Telex (vieetj → việt)" } },
    { "Input Method: VNI (viet65 → việt)", { "Método: VNI (viet65 → việt)", "Método: VNI (viet65 → việt)", "Méthode : VNI (viet65 → việt)", "Eingabe: VNI (viet65 → việt)", "Metode Input: VNI (viet65 → việt)", "Metodo input: VNI (viet65 → việt)", "输入法：VNI (viet65 → việt)", "輸入法：VNI (viet65 → việt)", "入力方式: VNI (viet65 → việt)", "입력 방식: VNI (viet65 → việt)", "วิธีพิมพ์: VNI (viet65 → việt)", "طريقة الإدخال: VNI (viet65 → việt)", "Метод ввода: VNI (viet65 → việt)" } },
    { "Modern Orthography (oà, uý)", { "Ortografía moderna (oà, uý)", "Ortografia moderna (oà, uý)", "Orthographe moderne (oà, uý)", "Moderne Rechtschreibung (oà, uý)", "Ortografi Modern (oà, uý)", "Ortografia moderna (oà, uý)", "现代正字法 (oà, uý)", "現代正字法 (oà, uý)", "現代正書法 (oà, uý)", "현대 정서법 (oà, uý)", "อักขรวิธีสมัยใหม่ (oà, uý)", "الإملاء الحديث (oà, uý)", "Новая орфография (oà, uý)" } },
    { "Normalize Clipboard (NFD -> NFC)", { "Normalizar portapapeles (NFD -> NFC)", "Normalizar área de transf. (NFD -> NFC)", "Normaliser presse-papiers (NFD -> NFC)", "Zwischenablage normalisieren (NFD -> NFC)", "Normalisasi Papan Klip (NFD -> NFC)", "Normalizza appunti (NFD -> NFC)", "规范化剪贴板 (NFD -> NFC)", "正規化剪貼簿 (NFD -> NFC)", "クリップボード正規化 (NFD -> NFC)", "클립보드 정규화 (NFD -> NFC)", "ปรับมาตรฐานคลิปบอร์ด (NFD -> NFC)", "توحيد الحافظة (NFD -> NFC)", "Нормализовать буфер (NFD -> NFC)" } },
    { "Open VieLotus control panel and settings", { "Abrir panel de control y ajustes de VieLotus", "Abrir painel de controle e configurações do VieLotus", "Ouvrir les réglages VieLotus", "VieLotus-Einstellungen öffnen", "Buka panel kontrol dan pengaturan VieLotus", "Apri pannello di controllo e impostazioni VieLotus", "打开 VieLotus 控制面板与设置", "開啟 VieLotus 控制面板與設定", "VieLotus コントロールパネルと設定を開く", "VieLotus 제어판 및 설정 열기", "เปิดแผงควบคุมและการตั้งค่า VieLotus", "فتح لوحة التحكم وإعدادات VieLotus", "Открыть панель управления и настройки VieLotus" } },
    { "Quick Consonants (cc=ch, gg=gi...)", { "Consonantes rápidas (cc=ch, gg=gi...)", "Consoantes rápidas (cc=ch, gg=gi...)", "Consonnes rapides (cc=ch, gg=gi...)", "Schnellkonsonanten (cc=ch, gg=gi...)", "Konsonan Cepat (cc=ch, gg=gi...)", "Consonanti rapide (cc=ch, gg=gi...)", "声母简拼 (cc=ch, gg=gi...)", "聲母簡拚 (cc=ch, gg=gi...)", "子音短縮入力 (cc=ch, gg=gi...)", "자음 빠른 입력 (cc=ch, gg=gi...)", "พยัญชนะด่วน (cc=ch, gg=gi...)", "حروف سريعة (cc=ch، gg=gi...)", "Быстрые согласные (cc=ch, gg=gi...)" } },
    { "Relaxed Coda (-g→-ng, -h, -k)", { "Coda rápida (-g→-ng, -h, -k)", "Coda rápida (-g→-ng, -h, -k)", "Codas rapides (-g→-ng, -h, -k)", "Kurze Endungen (-g→-ng, -h, -k)", "Koda Santai (-g→-ng, -h, -k)", "Coda flessibile (-g→-ng, -h, -k)", "韵尾简拼 (-g→-ng, -h, -k)", "韻尾簡拚 (-g→-ng, -h, -k)", "末尾子音省略 (-g→-ng, -h, -k)", "받침 약식 입력 (-g→-ng, -h, -k)", "ตัวสะกดท้ายคำแบบย่อ (-g→-ng, -h, -k)", "نهايات مختصرة (-g→-ng، -h، -k)", "Быстрые финали (-g→-ng, -h, -k)" } },
    { "Smart Bilingual (EN–VI)", { "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)", "Smart Bilingual (英–越)", "Smart Bilingual (英–越)", "Smart Bilingual (英–越)", "Smart Bilingual (영–베)", "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)", "Smart Bilingual (EN–VI)" } },
    { "Switch active VieLotus typing language", { "Cambiar idioma activo de VieLotus", "Trocar idioma ativo do VieLotus", "Changer la langue de saisie VieLotus", "Aktive VieLotus-Sprache wechseln", "Ganti bahasa ketik VieLotus yang aktif", "Cambia lingua attiva di VieLotus", "切换当前 VieLotus 输入语言", "切換目前 VieLotus 輸入語言", "VieLotus の現在の入力言語を切替", "활성 VieLotus 입력 언어 전환", "สลับภาษาสำหรับพิมพ์ของ VieLotus", "تبديل لغة الكتابة النشطة في VieLotus", "Переключить активный язык ввода VieLotus" } },
    { "Text Shortcuts (Smart Macro)", { "Atajos de texto (Macro inteligente)", "Atalhos de texto (Macro inteligente)", "Raccourcis texte (Smart Macro)", "Textkürzel (Smart Macro)", "Pintasan Teks (Smart Macro)", "Scorciatoie testo (Smart Macro)", "智能文本替换 (Smart Macro)", "智慧文字替換 (Smart Macro)", "テキスト置換 (Smart Macro)", "텍스트 단축어 (스마트 매크로)", "ทางลัดข้อความ (Smart Macro)", "اختصارات النص (Smart Macro)", "Сокращения текста (Smart Macro)" } },
    { "Tone-First Typing (SEN Flex)", { "Tono libre (SEN Flex)", "Tom primeiro (SEN Flex)", "Saisie ton libre (SEN Flex)", "Ton-zuerst-Eingabe (SEN Flex)", "Ketik Nada Dahulu (SEN Flex)", "Tono prima (SEN Flex)", "声调优先输入 (SEN Flex)", "聲調優先輸入 (SEN Flex)", "自由位置声調入力 (SEN Flex)", "자유 성조 입력 (SEN Flex)", "พิมพ์วรรณยุกต์ก่อนสระ (SEN Flex)", "كتابة النغمة أولًا (SEN Flex)", "Свободный тон (SEN Flex)" } },
    { "VieLotus Settings...", { "Ajustes de VieLotus...", "Ajustes do VieLotus...", "Réglages VieLotus...", "VieLotus-Einstellungen...", "Pengaturan VieLotus...", "Impostazioni VieLotus...", "VieLotus 设置...", "VieLotus 設定...", "VieLotus 設定...", "VieLotus 설정...", "ตั้งค่า VieLotus...", "إعدادات VieLotus...", "Настройки VieLotus..." } },
};
static const size_t k_vl_ui_tr_table_count = 15u;
/* END GENERATED VL_UI_TR_15 */

static inline VL_COMMON_UNUSED const char *vl_ui_tr(
    int lang_id,
    const char *vi_text,
    const char *en_text
) {
    if (lang_id == 0) {
        return vi_text ? vi_text : (en_text ? en_text : "");
    }
    const char *fallback = en_text ? en_text : (vi_text ? vi_text : "");
    if (lang_id == 1 || k_vl_ui_tr_table_count == 0u || !en_text) {
        return fallback;
    }
    if (lang_id < 2 || lang_id > 14) {
        return fallback;
    }
    const int col = lang_id - 2;
    size_t lo = 0u;
    size_t hi = k_vl_ui_tr_table_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        int cmp = strcmp(k_vl_ui_tr_table[mid].key, en_text);
        if (cmp < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if (lo < k_vl_ui_tr_table_count && strcmp(k_vl_ui_tr_table[lo].key, en_text) == 0) {
        const char *tr_val = k_vl_ui_tr_table[lo].langs[col];
        if (tr_val && tr_val[0] != '\0') {
            return tr_val;
        }
    }
    return fallback;
}

static inline VL_COMMON_UNUSED bool vl_ui_is_english(const char *ui_language) {
    return vl_resolve_ui_lang_id(ui_language) != 0;
}

static inline VL_COMMON_UNUSED bool vl_should_show_zalo_community(const char *ui_language) {
    /* Zalo community link disabled on desktop builds. */
    (void)ui_language;
    return false;
}

static inline VL_COMMON_UNUSED int vl_typing_lang_to_id(const char *code) {
    if (!code || code[0] == '\0') return 0;
    char lo[16];
    size_t j = 0;
    for (; code[j] != '\0' && j + 1 < sizeof(lo); j++) lo[j] = vl_ascii_tolower(code[j]);
    lo[j] = '\0';
    static const char *const kCodes[8] = { "vi", "en", "es", "pt", "fr", "de", "id", "it" };
    for (int i = 0; i < 8; i++) {
        if (strcmp(lo, kCodes[i]) == 0) return i;
    }
    if (strcmp(lo, "vietnamese") == 0) return 0;
    if (strcmp(lo, "english") == 0) return 1;
    if (strcmp(lo, "spanish") == 0) return 2;
    if (strcmp(lo, "portuguese") == 0) return 3;
    if (strcmp(lo, "french") == 0) return 4;
    if (strcmp(lo, "german") == 0) return 5;
    if (strcmp(lo, "indonesian") == 0) return 6;
    if (strcmp(lo, "italian") == 0) return 7;
    return 0;
}

static inline VL_COMMON_UNUSED const char *vl_typing_lang_code(int lang_id) {
    static const char *const kCodes[8] = { "vi", "en", "es", "pt", "fr", "de", "id", "it" };
    return (lang_id >= 0 && lang_id < 8) ? kCodes[lang_id] : "vi";
}

static inline VL_COMMON_UNUSED const char *vl_typing_lang_native_name(int lang_id) {
    static const char *const kNames[8] = {
        "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t",
        "English",
        "Espa\xC3\xB1ol",
        "Portugu\xC3\xAAs",
        "Fran\303\247ais",
        "Deutsch",
        "Bahasa Indonesia",
        "Italiano"
    };
    return (lang_id >= 0 && lang_id < 8) ? kNames[lang_id] : kNames[0];
}

static inline VL_COMMON_UNUSED uint32_t vl_parse_enabled_languages_mask(const char *csv) {
    if (!csv || csv[0] == '\0') return 0x01u;
    uint32_t mask = 0u;
    const char *p = csv;
    while (*p != '\0') {
        while (*p == ',' || *p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        char tok[16];
        size_t t = 0;
        while (*p != '\0' && *p != ',' && *p != ' ' && *p != '\t' && t + 1 < sizeof(tok)) {
            tok[t++] = vl_ascii_tolower(*p++);
        }
        tok[t] = '\0';
        static const char *const kCodes[8] = { "vi", "en", "es", "pt", "fr", "de", "id", "it" };
        for (int i = 0; i < 8; i++) {
            if (strcmp(tok, kCodes[i]) == 0) {
                mask |= (1u << i);
                break;
            }
        }
        while (*p != '\0' && *p != ',') p++;
    }
    mask &= 0xFFu;
    return (mask != 0u) ? mask : 0x01u;
}

static inline VL_COMMON_UNUSED void vl_format_enabled_languages_csv(uint32_t mask, char *out, size_t cap) {
    if (!out || cap == 0) return;
    uint32_t safe_mask = mask & 0xFFu;
    if (safe_mask == 0u) safe_mask = 0x01u;
    out[0] = '\0';
    size_t pos = 0;
    for (int i = 0; i < 8; i++) {
        if ((safe_mask & (1u << i)) == 0u) continue;
        const char *code = vl_typing_lang_code(i);
        size_t clen = strlen(code);
        size_t need = clen + (pos > 0 ? 1u : 0u);
        if (pos + need + 1u > cap) break;
        if (pos > 0) out[pos++] = ',';
        memcpy(out + pos, code, clen);
        pos += clen;
        out[pos] = '\0';
    }
}

static inline VL_COMMON_UNUSED const char *vl_typing_lang_upper_code(int id) {
    switch (id) {
        case 1: return "EN";
        case 2: return "ES";
        case 3: return "PT";
        case 4: return "FR";
        case 5: return "DE";
        case 6: return "ID";
        case 7: return "IT";
        default: return "VI";
    }
}

static inline VL_COMMON_UNUSED bool vl_enabled_languages_has_multiple(uint32_t mask) {
    uint32_t safe_mask = mask & 0xFFu;
    return (safe_mask != 0u) && ((safe_mask & (safe_mask - 1u)) != 0u);
}

static inline VL_COMMON_UNUSED void vl_normalize_lang_switch_hotkey(
    const char *raw,
    char *out,
    size_t cap
) {
    if (!out || cap < 16) return;
    if (!raw || raw[0] == '\0') {
        snprintf(out, cap, "%s", "ctrl_shift_l");
        return;
    }
    char lo[32];
    size_t j = 0;
    for (; raw[j] != '\0' && j + 1 < sizeof(lo); j++) {
        lo[j] = vl_ascii_tolower(raw[j]);
    }
    lo[j] = '\0';
    if (strcmp(lo, "disabled") == 0 || strcmp(lo, "off") == 0 || strcmp(lo, "none") == 0) {
        snprintf(out, cap, "%s", "disabled");
    } else if (strcmp(lo, "alt_shift_space") == 0) {
        snprintf(out, cap, "%s", "alt_shift_space");
    } else if (strcmp(lo, "ctrl_shift_space") == 0) {
        snprintf(out, cap, "%s", "ctrl_shift_space");
    } else {
        snprintf(out, cap, "%s", "ctrl_shift_l");
    }
}

static inline VL_COMMON_UNUSED const char *vl_lang_switch_hotkey_badge(const char *mode) {
    if (!mode || mode[0] == '\0') return "Ctrl+Shift+L";
    if (strcmp(mode, "disabled") == 0) return "";
    if (strcmp(mode, "alt_shift_space") == 0) return "Alt+Shift+Space";
    if (strcmp(mode, "ctrl_shift_space") == 0) return "Ctrl+Shift+Space";
    return "Ctrl+Shift+L";
}

static inline VL_COMMON_UNUSED bool vl_matches_lang_switch_hotkey(
    const char *mode,
    uint32_t keysym,
    bool has_ctrl,
    bool has_shift,
    bool has_alt,
    bool has_super_or_meta
) {
    if (!mode || strcmp(mode, "disabled") == 0 || has_super_or_meta) {
        return false;
    }
    if (strcmp(mode, "alt_shift_space") == 0) {
        return keysym == 0x20u && !has_ctrl && has_shift && has_alt;
    }
    if (strcmp(mode, "ctrl_shift_space") == 0) {
        return keysym == 0x20u && has_ctrl && has_shift && !has_alt;
    }
    /* Default: ctrl_shift_l */
    return (keysym == 'l' || keysym == 'L') && has_ctrl && has_shift && !has_alt;
}

static inline VL_COMMON_UNUSED int vl_cycle_next_enabled_language(int cur_id, uint32_t mask) {
    uint32_t safe_mask = mask & 0xFFu;
    if (safe_mask == 0u) safe_mask = 0x01u;
    int cur = (cur_id >= 0 && cur_id < 8) ? cur_id : 0;
    for (int off = 1; off <= 8; off++) {
        int cand = (cur + off) & 7;
        if ((safe_mask & (1u << cand)) != 0u) return cand;
    }
    return cur;
}

static inline VL_COMMON_UNUSED uint32_t vl_supported_clipboard_modes(int lang_id) {
    switch (lang_id) {
        case 0: return 0x7u;
        case 2: case 3: case 4: case 5: case 7: return 0x1u;
        default: return 0x0u;
    }
}

typedef struct {
    time_t mtime_sec;
    long mtime_nsec;
    uint64_t ino;
    int64_t size;
    bool valid;
} vl_file_stamp_t;

static inline VL_COMMON_UNUSED bool vl_file_stamp_read(const char *path, vl_file_stamp_t *out) {
    if (out) {
        memset(out, 0, sizeof(*out));
    }
    if (!path || path[0] == '\0' || !out) return false;
    struct stat st;
    if (stat(path, &st) != 0) return false;
    out->mtime_sec = st.st_mtime;
#if defined(__APPLE__)
#  if !defined(_POSIX_C_SOURCE) || defined(_DARWIN_C_SOURCE)
    out->mtime_nsec = st.st_mtimespec.tv_nsec;
#  else
    out->mtime_nsec = st.st_mtimensec;
#  endif
#elif defined(_GNU_SOURCE) || defined(_DEFAULT_SOURCE) || \
      (defined(_POSIX_C_SOURCE) && _POSIX_C_SOURCE >= 200809L) || \
      (defined(_XOPEN_SOURCE) && _XOPEN_SOURCE >= 700)
    out->mtime_nsec = st.st_mtim.tv_nsec;
#else
    out->mtime_nsec = 0;
#endif
    out->ino = (uint64_t)st.st_ino;
    out->size = (int64_t)st.st_size;
    out->valid = true;
    return true;
}

static inline VL_COMMON_UNUSED bool vl_file_stamp_equals(
    const vl_file_stamp_t *a,
    const vl_file_stamp_t *b
) {
    if (!a || !b) return false;
    if (a->valid != b->valid) return false;
    if (!a->valid) return true;
    return a->mtime_sec == b->mtime_sec &&
           a->mtime_nsec == b->mtime_nsec &&
           a->ino == b->ino &&
           a->size == b->size;
}

static inline VL_COMMON_UNUSED bool vl_file_stamp_is_newer_or_equal(
    const vl_file_stamp_t *a,
    const vl_file_stamp_t *b
) {
    if (!a || !a->valid) return false;
    if (!b || !b->valid) return true;
    if (a->mtime_sec != b->mtime_sec) return a->mtime_sec > b->mtime_sec;
    return a->mtime_nsec >= b->mtime_nsec;
}

static inline VL_COMMON_UNUSED void vl_env_config_init_defaults(vl_env_config_t *cfg) {
    if (!cfg) return;
    cfg->has_input_method = false;
    cfg->is_vni = false;
    cfg->sen_flex = false;
    cfg->smart_bilingual = false;
    cfg->modern_orthography = true;
    cfg->quick_telex = false;
    cfg->extended_telex_w = false;
    cfg->relaxed_coda = false;
    cfg->macro_enabled = false;
    cfg->developer_mode = false;
    cfg->preedit_underline = false;
    strcpy(cfg->ui_language, "auto");
    strcpy(cfg->typing_language, "vi");
    strcpy(cfg->enabled_languages, "vi,en");
    cfg->latin_auto_accent = true;
    strcpy(cfg->language_switch_hotkey, "ctrl_shift_l");
    cfg->per_app_language_memory = false;
    cfg->direct_bs_backend = VL_BS_FORWARD;
    cfg->direct_bs_delay_us = VL_DEFAULT_BS_DELAY_US;
}

static inline VL_COMMON_UNUSED vl_bs_backend_t vl_parse_bs_backend_str(const char *val) {
    if (!val || val[0] == '\0') return VL_BS_FORWARD;
    char lower[16];
    size_t i = 0;
    for (; val[i] != '\0' && i + 1 < sizeof(lower); i++) {
        lower[i] = vl_ascii_tolower(val[i]);
    }
    lower[i] = '\0';
    if (strcmp(lower, "uinput") == 0) return VL_BS_UINPUT;
    if (strcmp(lower, "auto") == 0) return VL_BS_AUTO;
    if (strcmp(lower, "forward") == 0) return VL_BS_FORWARD;
    return VL_BS_FORWARD;
}

static inline VL_COMMON_UNUSED const char *vl_bs_backend_name(vl_bs_backend_t backend) {
    switch (backend) {
        case VL_BS_UINPUT: return "uinput";
        case VL_BS_AUTO: return "auto";
        case VL_BS_FORWARD:
        default:
            return "forward";
    }
}

static inline VL_COMMON_UNUSED uint32_t vl_parse_bs_delay_us(const char *val, uint32_t fallback_us) {
    if (!val || val[0] == '\0') return fallback_us;
    char *endptr = NULL;
    unsigned long parsed = strtoul(val, &endptr, 10);
    if (endptr == val || (endptr && *endptr != '\0')) return fallback_us;
    if (parsed > (unsigned long)VL_MAX_BS_DELAY_US) parsed = (unsigned long)VL_MAX_BS_DELAY_US;
    return (uint32_t)parsed;
}

static inline VL_COMMON_UNUSED bool vl_resolve_config_dir(char *out_dir, size_t cap) {
    if (!out_dir || cap < 32) return false;
    const char *snap_real_home = getenv("SNAP_REAL_HOME");
    if (snap_real_home && snap_real_home[0] != '\0') {
        int n = snprintf(out_dir, cap, "%s/.config/vielotus", snap_real_home);
        return n > 0 && (size_t)n < cap;
    }
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') {
        int n = snprintf(out_dir, cap, "%s/vielotus", xdg);
        return n > 0 && (size_t)n < cap;
    }
    const char *home = getenv("HOME");
    if (home && home[0] != '\0') {
        int n = snprintf(out_dir, cap, "%s/.config/vielotus", home);
        return n > 0 && (size_t)n < cap;
    }
    out_dir[0] = '\0';
    return false;
}

static inline VL_COMMON_UNUSED void vl_mkdir_p(const char *dir_path) {
    if (!dir_path || dir_path[0] == '\0') return;
    char tmp[1024];
    size_t len = strlen(dir_path);
    if (len == 0 || len >= sizeof(tmp)) return;
    memcpy(tmp, dir_path, len + 1);
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            (void)mkdir(tmp, 0700);
            tmp[i] = '/';
        }
    }
    (void)mkdir(tmp, 0700);
}

static inline VL_COMMON_UNUSED void vl_trim_key_value(
    const char *line,
    char *out_key,
    size_t key_cap,
    char *out_val,
    size_t val_cap
) {
    out_key[0] = '\0';
    out_val[0] = '\0';
    if (!line) return;
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '#' || *p == '\r' || *p == '\n') return;
    const char *eq = strchr(p, '=');
    if (!eq) return;

    size_t klen = (size_t)(eq - p);
    while (klen > 0 && (p[klen - 1] == ' ' || p[klen - 1] == '\t')) klen--;
    if (klen == 0 || klen >= key_cap) return;
    memcpy(out_key, p, klen);
    out_key[klen] = '\0';

    const char *vp = eq + 1;
    while (*vp == ' ' || *vp == '\t') vp++;
    size_t vlen = strlen(vp);
    while (vlen > 0 && (vp[vlen - 1] == ' ' || vp[vlen - 1] == '\t' || vp[vlen - 1] == '\r' || vp[vlen - 1] == '\n')) {
        vlen--;
    }
    if (vlen >= 2 && ((vp[0] == '"' && vp[vlen - 1] == '"') || (vp[0] == '\'' && vp[vlen - 1] == '\''))) {
        vp++;
        vlen -= 2;
    }
    if (vlen >= val_cap) vlen = val_cap - 1;
    memcpy(out_val, vp, vlen);
    out_val[vlen] = '\0';
}

static inline VL_COMMON_UNUSED bool vl_parse_bool_str(const char *val, bool default_val) {
    if (!val || val[0] == '\0') return default_val;
    char lower[32];
    size_t i = 0;
    for (; val[i] != '\0' && i + 1 < sizeof(lower); i++) {
        lower[i] = vl_ascii_tolower(val[i]);
    }
    lower[i] = '\0';
    if (strcmp(lower, "true") == 0 || strcmp(lower, "1") == 0 || strcmp(lower, "yes") == 0 || strcmp(lower, "on") == 0) {
        return true;
    }
    if (strcmp(lower, "false") == 0 || strcmp(lower, "0") == 0 || strcmp(lower, "no") == 0 || strcmp(lower, "off") == 0) {
        return false;
    }
    return default_val;
}

static inline VL_COMMON_UNUSED bool vl_env_config_load(
    const char *path,
    vl_env_config_t *cfg,
    time_t *out_mtime
) {
    if (!path || !cfg) return false;
    struct stat st;
    if (stat(path, &st) == 0 && out_mtime) {
        *out_mtime = st.st_mtime;
    }
    FILE *fp = fopen(path, "r");
    if (!fp) return false;

    char line[512];
    char key[128];
    char val[256];
    bool has_direct_bs_backend = false;
    bool has_direct_bs_delay = false;
    while (fgets(line, sizeof(line), fp)) {
        vl_trim_key_value(line, key, sizeof(key), val, sizeof(val));
        if (key[0] == '\0') continue;
        if (strcmp(key, "INPUT_METHOD") == 0) {
            cfg->has_input_method = true;
            char lv[16];
            size_t j = 0;
            for (; val[j] != '\0' && j + 1 < sizeof(lv); j++) lv[j] = vl_ascii_tolower(val[j]);
            lv[j] = '\0';
            cfg->is_vni = (strstr(lv, "vni") != NULL);
        } else if (strcmp(key, "GRAMMAR_PROFILE") == 0) {
            char lv[32];
            size_t j = 0;
            for (; val[j] != '\0' && j + 1 < sizeof(lv); j++) lv[j] = vl_ascii_tolower(val[j]);
            lv[j] = '\0';
            cfg->sen_flex = (strstr(lv, "sen_flex") != NULL || strstr(lv, "senflex") != NULL);
        } else if (strcmp(key, "SMART_BILINGUAL") == 0) {
            cfg->smart_bilingual = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "MODERN_ORTHOGRAPHY") == 0) {
            cfg->modern_orthography = vl_parse_bool_str(val, true);
        } else if (strcmp(key, "QUICK_TELEX") == 0) {
            cfg->quick_telex = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "EXTENDED_TELEX_W") == 0) {
            cfg->extended_telex_w = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "RELAXED_CODA") == 0) {
            cfg->relaxed_coda = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "MACRO_ENABLED") == 0) {
            cfg->macro_enabled = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "DEVELOPER_MODE") == 0) {
            cfg->developer_mode = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "PREEDIT_UNDERLINE") == 0) {
            cfg->preedit_underline = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "UI_LANGUAGE") == 0) {
            vl_normalize_ui_language(val, cfg->ui_language);
        } else if (strcmp(key, "TYPING_LANGUAGE") == 0) {
            int tid = vl_typing_lang_to_id(val);
            strcpy(cfg->typing_language, vl_typing_lang_code(tid));
        } else if (strcmp(key, "ENABLED_LANGUAGES") == 0) {
            uint32_t m = vl_parse_enabled_languages_mask(val);
            vl_format_enabled_languages_csv(m, cfg->enabled_languages, sizeof(cfg->enabled_languages));
        } else if (strcmp(key, "LATIN_AUTO_ACCENT") == 0) {
            cfg->latin_auto_accent = vl_parse_bool_str(val, true);
        } else if (strcmp(key, "LANGUAGE_SWITCH_HOTKEY") == 0) {
            vl_normalize_lang_switch_hotkey(val, cfg->language_switch_hotkey, sizeof(cfg->language_switch_hotkey));
        } else if (strcmp(key, "PER_APP_LANGUAGE_MEMORY") == 0) {
            cfg->per_app_language_memory = vl_parse_bool_str(val, false);
        } else if (strcmp(key, "DIRECT_BS_BACKEND") == 0) {
            cfg->direct_bs_backend = vl_parse_bs_backend_str(val);
            has_direct_bs_backend = true;
        } else if (strcmp(key, "NIDO_BS_BACKEND") == 0 && !has_direct_bs_backend) {
            cfg->direct_bs_backend = vl_parse_bs_backend_str(val);
        } else if (strcmp(key, "DIRECT_BS_DELAY_US") == 0) {
            cfg->direct_bs_delay_us = vl_parse_bs_delay_us(val, VL_DEFAULT_BS_DELAY_US);
            has_direct_bs_delay = true;
        } else if (strcmp(key, "NIDO_BS_DELAY_US") == 0 && !has_direct_bs_delay) {
            cfg->direct_bs_delay_us = vl_parse_bs_delay_us(val, VL_DEFAULT_BS_DELAY_US);
        }
    }
    fclose(fp);
    if (cfg->typing_language[0] == '\0') {
        strcpy(cfg->typing_language, "vi");
    }
    if (cfg->enabled_languages[0] == '\0') {
        strcpy(cfg->enabled_languages, "vi,en");
    }
    if (cfg->language_switch_hotkey[0] == '\0') {
        strcpy(cfg->language_switch_hotkey, "ctrl_shift_l");
    }
    return true;
}

/* Non-destructive merge-writer: updates the 18 known keys in place, preserves all
 * comments, blank lines, and unknown/custom user keys, and writes atomically. */
static inline VL_COMMON_UNUSED bool vl_env_config_save_merged(
    const char *path,
    const vl_env_config_t *cfg,
    time_t *out_mtime
) {
    if (!path || !cfg || path[0] == '\0') return false;

    const char *slash = strrchr(path, '/');
    if (slash && slash > path) {
        size_t dlen = (size_t)(slash - path);
        if (dlen < 1024) {
            char parent_dir[1024];
            memcpy(parent_dir, path, dlen);
            parent_dir[dlen] = '\0';
            vl_mkdir_p(parent_dir);
        }
    }

    char norm_lang[16];
    vl_normalize_ui_language(cfg->ui_language, norm_lang);
    int tid = vl_typing_lang_to_id(cfg->typing_language);
    const char *norm_typing = vl_typing_lang_code(tid);
    uint32_t emask = vl_parse_enabled_languages_mask(cfg->enabled_languages) | (1u << tid);
    char norm_enabled[48];
    vl_format_enabled_languages_csv(emask, norm_enabled, sizeof(norm_enabled));
    char norm_hotkey[24];
    vl_normalize_lang_switch_hotkey(cfg->language_switch_hotkey, norm_hotkey, sizeof(norm_hotkey));
    uint32_t clamped_delay = cfg->direct_bs_delay_us;
    if (clamped_delay > VL_MAX_BS_DELAY_US) clamped_delay = VL_MAX_BS_DELAY_US;
    char delay_buf[24];
    snprintf(delay_buf, sizeof(delay_buf), "%u", (unsigned int)clamped_delay);

    enum { kNumKnownKeys = 18 };
    static const char *const kKnownKeys[kNumKnownKeys] = {
        "INPUT_METHOD",
        "GRAMMAR_PROFILE",
        "SMART_BILINGUAL",
        "MODERN_ORTHOGRAPHY",
        "QUICK_TELEX",
        "EXTENDED_TELEX_W",
        "RELAXED_CODA",
        "MACRO_ENABLED",
        "DEVELOPER_MODE",
        "PREEDIT_UNDERLINE",
        "UI_LANGUAGE",
        "TYPING_LANGUAGE",
        "ENABLED_LANGUAGES",
        "LATIN_AUTO_ACCENT",
        "LANGUAGE_SWITCH_HOTKEY",
        "PER_APP_LANGUAGE_MEMORY",
        "DIRECT_BS_BACKEND",
        "DIRECT_BS_DELAY_US"
    };
    const char *knownVals[kNumKnownKeys] = {
        cfg->is_vni ? "vni" : "telex",
        cfg->sen_flex ? "sen_flex" : "classic",
        cfg->smart_bilingual ? "true" : "false",
        cfg->modern_orthography ? "true" : "false",
        cfg->quick_telex ? "true" : "false",
        cfg->extended_telex_w ? "true" : "false",
        cfg->relaxed_coda ? "true" : "false",
        cfg->macro_enabled ? "true" : "false",
        cfg->developer_mode ? "true" : "false",
        "false",
        norm_lang,
        norm_typing,
        norm_enabled,
        cfg->latin_auto_accent ? "true" : "false",
        norm_hotkey,
        cfg->per_app_language_memory ? "true" : "false",
        vl_bs_backend_name(cfg->direct_bs_backend),
        delay_buf
    };
    bool seen[kNumKnownKeys] = { false };

    char tmp_path[1100];
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.XXXXXX", path);
    if (tn <= 0 || (size_t)tn >= sizeof(tmp_path)) return false;

    int out_fd = mkstemp(tmp_path);
    if (out_fd < 0) return false;
    (void)fchmod(out_fd, 0600);
    FILE *out_fp = fdopen(out_fd, "w");
    if (!out_fp) {
        close(out_fd);
        (void)remove(tmp_path);
        return false;
    }

    FILE *in_fp = fopen(path, "r");
    if (in_fp) {
        char line[512];
        char key[128];
        char val[256];
        while (fgets(line, sizeof(line), in_fp)) {
            vl_trim_key_value(line, key, sizeof(key), val, sizeof(val));
            int matched_idx = -1;
            if (key[0] != '\0') {
                for (int i = 0; i < kNumKnownKeys; i++) {
                    if (strcmp(key, kKnownKeys[i]) == 0) {
                        matched_idx = i;
                        break;
                    }
                }
            }
            if (matched_idx >= 0) {
                if (!seen[matched_idx]) {
                    fprintf(out_fp, "%s=\"%s\"\n", kKnownKeys[matched_idx], knownVals[matched_idx]);
                    seen[matched_idx] = true;
                }
            } else {
                size_t l = strlen(line);
                if (l > 0 && line[l - 1] != '\n') {
                    fprintf(out_fp, "%s\n", line);
                } else {
                    fputs(line, out_fp);
                }
            }
        }
        fclose(in_fp);
    }

    for (int i = 0; i < kNumKnownKeys; i++) {
        if (!seen[i]) {
            fprintf(out_fp, "%s=\"%s\"\n", kKnownKeys[i], knownVals[i]);
        }
    }

    if (fflush(out_fp) != 0) {
        fclose(out_fp);
        (void)remove(tmp_path);
        return false;
    }
    fclose(out_fp);

    if (rename(tmp_path, path) != 0) {
        (void)remove(tmp_path);
        return false;
    }
    struct stat st;
    if (stat(path, &st) == 0 && out_mtime) {
        *out_mtime = st.st_mtime;
    }
    return true;
}

/* Resolves whether an active Linux IME engine entry should run in VNI mode.
 * Explicit `*-vni` entries (e.g. `vielotus-vni`) always select VNI. Generic
 * entries (`vielotus`, `vielotus-telex`) preserve the persisted `INPUT_METHOD`
 * from `~/.config/vielotus/config.env` across app switches and restarts so
 * choosing VNI in Settings or the tray menu is never reverted to Telex on enable. */
static inline VL_COMMON_UNUSED bool vl_resolve_engine_is_vni(
    const char *engine_name,
    bool env_has_input_method,
    bool env_is_vni
) {
    if (engine_name && strstr(engine_name, "vni") != NULL) {
        return true;
    }
    if (env_has_input_method) {
        return env_is_vni;
    }
    return false;
}

/* ==========================================================================
 * 3. Clean-Room `PresentationRules` (`typing-modes.yml`) Parser & Matcher
 *    Ported from `Sources/VieLotusCore/PresentationRules.swift`
 * ========================================================================== */

#define VL_MAX_PRESENTATION_RULES 128
#define VL_MAX_RULE_KEY_LEN 96

typedef enum {
    VL_PRESENTATION_AUTOMATIC = 0,
    VL_PRESENTATION_DIRECT_REPLACEMENT = 1,
    VL_PRESENTATION_MARKED_TEXT = 2,
    VL_PRESENTATION_PASSTHROUGH = 3
} vl_presentation_mode_t;

typedef struct {
    char key[VL_MAX_RULE_KEY_LEN];
    vl_presentation_mode_t mode;
} vl_presentation_rule_t;

typedef struct {
    vl_presentation_rule_t items[VL_MAX_PRESENTATION_RULES];
    size_t count;
    time_t loaded_mtime;
    char loaded_path[512];
} vl_presentation_rules_t;

static inline VL_COMMON_UNUSED void vl_presentation_rules_init(vl_presentation_rules_t *rules) {
    if (!rules) return;
    rules->count = 0;
    rules->loaded_mtime = 0;
    rules->loaded_path[0] = '\0';
}

/* Case-insensitive ordered `*` glob match, identical to PresentationRule.matches in PresentationRules.swift */
static inline VL_COMMON_UNUSED bool vl_presentation_rule_matches(const char *rule_key, const char *app_id_lower) {
    if (!rule_key || !app_id_lower || rule_key[0] == '\0' || app_id_lower[0] == '\0') {
        return false;
    }
    if (strchr(rule_key, '*') == NULL) {
        return strcmp(rule_key, app_id_lower) == 0;
    }

    const size_t key_len = strlen(rule_key);
    const size_t id_len = strlen(app_id_lower);
    const bool anchored_start = (rule_key[0] != '*');
    const bool anchored_end = (rule_key[key_len - 1] != '*');

    /* Split rule_key on '*' into segments */
    char key_buf[VL_MAX_RULE_KEY_LEN];
    if (key_len >= sizeof(key_buf)) return false;
    memcpy(key_buf, rule_key, key_len + 1);

    const char *segments[16];
    size_t seg_lens[16];
    size_t seg_count = 0;
    char *cur = key_buf;
    while (seg_count < 16) {
        char *star = strchr(cur, '*');
        if (!star) {
            segments[seg_count] = cur;
            seg_lens[seg_count] = strlen(cur);
            seg_count++;
            break;
        }
        *star = '\0';
        segments[seg_count] = cur;
        seg_lens[seg_count] = (size_t)(star - cur);
        seg_count++;
        cur = star + 1;
    }

    size_t search_pos = 0;
    for (size_t idx = 0; idx < seg_count; idx++) {
        const char *seg = segments[idx];
        const size_t slen = seg_lens[idx];
        if (slen == 0) continue;

        if (idx == seg_count - 1 && anchored_end) {
            if (id_len < slen) return false;
            const size_t suffix_pos = id_len - slen;
            if (suffix_pos < search_pos) return false;
            return memcmp(app_id_lower + suffix_pos, seg, slen) == 0;
        }

        const char *found = strstr(app_id_lower + search_pos, seg);
        if (!found) return false;
        const size_t found_pos = (size_t)(found - app_id_lower);
        if (idx == 0 && anchored_start && found_pos != 0) {
            return false;
        }
        search_pos = found_pos + slen;
    }
    return true;
}

static inline VL_COMMON_UNUSED bool vl_parse_presentation_mode(
    const char *raw_val,
    vl_presentation_mode_t *out_mode
) {
    if (!raw_val || !out_mode) return false;
    if (strcmp(raw_val, "automatic") == 0) {
        *out_mode = VL_PRESENTATION_AUTOMATIC;
        return true;
    }
    if (strcmp(raw_val, "directReplacement") == 0) {
        *out_mode = VL_PRESENTATION_DIRECT_REPLACEMENT;
        return true;
    }
    if (strcmp(raw_val, "markedText") == 0) {
        *out_mode = VL_PRESENTATION_MARKED_TEXT;
        return true;
    }
    if (strcmp(raw_val, "passthrough") == 0) {
        *out_mode = VL_PRESENTATION_PASSTHROUGH;
        return true;
    }
    return false;
}

static inline VL_COMMON_UNUSED void vl_presentation_rules_parse_text(
    vl_presentation_rules_t *rules,
    const char *yaml_text
) {
    if (!rules) return;
    rules->count = 0;
    if (!yaml_text) return;

    const char *p = yaml_text;
    while (*p && rules->count < VL_MAX_PRESENTATION_RULES) {
        const char *eol = strchr(p, '\n');
        size_t line_len = eol ? (size_t)(eol - p) : strlen(p);
        char line[256];
        if (line_len >= sizeof(line)) line_len = sizeof(line) - 1;
        memcpy(line, p, line_len);
        line[line_len] = '\0';
        p = eol ? (eol + 1) : (p + strlen(p));

        char *s = line;
        while (*s == ' ' || *s == '\t' || *s == '\r') s++;
        if (*s == '\0' || *s == '#' || (s[0] == '/' && s[1] == '/')) continue;

        char *colon = strchr(s, ':');
        if (!colon) continue;
        *colon = '\0';

        /* Normalize key (trim whitespace & optional quotes, lowercase) */
        char *ks = s;
        size_t klen = strlen(ks);
        while (klen > 0 && (ks[klen - 1] == ' ' || ks[klen - 1] == '\t')) ks[--klen] = '\0';
        if (klen >= 2 && ((ks[0] == '"' && ks[klen - 1] == '"') || (ks[0] == '\'' && ks[klen - 1] == '\''))) {
            ks++;
            klen -= 2;
            ks[klen] = '\0';
        }
        if (klen == 0 || klen >= VL_MAX_RULE_KEY_LEN) continue;

        /* Normalize value (strip trailing '#' comment, trim whitespace & optional quotes) */
        char *vs = colon + 1;
        while (*vs == ' ' || *vs == '\t') vs++;
        char *hash = strchr(vs, '#');
        if (hash) *hash = '\0';
        size_t vlen = strlen(vs);
        while (vlen > 0 && (vs[vlen - 1] == ' ' || vs[vlen - 1] == '\t' || vs[vlen - 1] == '\r')) vs[--vlen] = '\0';
        if (vlen >= 2 && ((vs[0] == '"' && vs[vlen - 1] == '"') || (vs[0] == '\'' && vs[vlen - 1] == '\''))) {
            vs++;
            vlen -= 2;
            vs[vlen] = '\0';
        }

        vl_presentation_mode_t mode = VL_PRESENTATION_AUTOMATIC;
        if (!vl_parse_presentation_mode(vs, &mode)) continue;

        vl_presentation_rule_t *dst = &rules->items[rules->count++];
        for (size_t i = 0; i < klen; i++) {
            dst->key[i] = vl_ascii_tolower(ks[i]);
        }
        dst->key[klen] = '\0';
        dst->mode = mode;
    }
}

static inline VL_COMMON_UNUSED bool vl_presentation_rules_load_file(
    vl_presentation_rules_t *rules,
    const char *path
) {
    if (!rules || !path || path[0] == '\0') return false;
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size < 0 || st.st_size > 131072) return false;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    size_t sz = (size_t)st.st_size;
    char *buf = (char *)malloc(sz + 1);
    if (!buf) {
        fclose(fp);
        return false;
    }
    size_t nread = fread(buf, 1, sz, fp);
    fclose(fp);
    buf[nread] = '\0';
    vl_presentation_rules_parse_text(rules, buf);
    free(buf);
    rules->loaded_mtime = st.st_mtime;
    snprintf(rules->loaded_path, sizeof(rules->loaded_path), "%s", path);
    return true;
}

static inline VL_COMMON_UNUSED const char *vl_resolve_system_typing_modes_path(
    const char *engine_specific_path
) {
    struct stat st;
    if (engine_specific_path && engine_specific_path[0] != '\0' &&
        stat(engine_specific_path, &st) == 0 && st.st_size > 0) {
        return engine_specific_path;
    }
    static const char *const kSharedSystemPaths[] = {
        "/usr/share/vielotus/typing-modes.yml",
        "/usr/share/vielotus/VietLotusIM_VieLotusCore.resources/typing-modes.yml"
    };
    for (size_t i = 0; i < sizeof(kSharedSystemPaths) / sizeof(kSharedSystemPaths[0]); i++) {
        if (stat(kSharedSystemPaths[i], &st) == 0 && st.st_size > 0) {
            return kSharedSystemPaths[i];
        }
    }
    return engine_specific_path;
}

static inline VL_COMMON_UNUSED void vl_presentation_rules_reload_if_changed(
    vl_presentation_rules_t *rules,
    const char *user_path,
    const char *sys_path
) {
    if (!rules) return;
    const char *chosen = NULL;
    struct stat st;
    if (user_path && user_path[0] != '\0' && stat(user_path, &st) == 0) {
        chosen = user_path;
    } else if (sys_path && sys_path[0] != '\0' && stat(sys_path, &st) == 0) {
        chosen = sys_path;
    }
    if (!chosen) {
        if (rules->loaded_path[0] != '\0') {
            vl_presentation_rules_init(rules);
        }
        return;
    }
    if (strcmp(rules->loaded_path, chosen) == 0 && rules->loaded_mtime == st.st_mtime) {
        return;
    }
    (void)vl_presentation_rules_load_file(rules, chosen);
}

/* Canonicalize Linux toolkit/sandbox application identifiers for data-driven
 * `typing-modes.yml` matching without hardcoding app lists in C/C++:
 *   - Trim ASCII whitespace and lowercase
 *   - Strip leading toolkit/IM `<tag>:` prefixes (e.g. `gtk3-im:`, `gtk4-im:`,
 *     `qt5-im:`, `qt6-im:`, `ibus:`, `flatpak:`, `wayland:`)
 *   - Reduce absolute executable paths (`/usr/bin/alacritty` -> `alacritty`)
 *   - Strip trailing `.desktop` suffix
 *   - Strip leading `snap.` prefix and deduplicate Snap `<name>_<name>` /
 *     `snap.<name>.<name>` pairs (`firefox_firefox` -> `firefox`)
 * Returns true if `out` contains a non-empty canonical identifier. */
static inline VL_COMMON_UNUSED bool vl_normalize_linux_app_id(
    const char *raw_id,
    char *out,
    size_t cap
) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    if (!raw_id || raw_id[0] == '\0') return false;

    const char *s = raw_id;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t raw_len = strlen(s);
    while (raw_len > 0 &&
           (s[raw_len - 1] == ' ' || s[raw_len - 1] == '\t' ||
            s[raw_len - 1] == '\r' || s[raw_len - 1] == '\n')) {
        raw_len--;
    }
    if (raw_len == 0) return false;

    char buf[256];
    size_t n = raw_len < (sizeof(buf) - 1) ? raw_len : (sizeof(buf) - 1);
    for (size_t i = 0; i < n; i++) {
        buf[i] = vl_ascii_tolower(s[i]);
    }
    buf[n] = '\0';

    char *p = buf;
    /* Strip up to 4 chained toolkit/protocol prefixes (`gtk4-im:`, `qt6-im:`, etc.) */
    for (int depth = 0; depth < 4; depth++) {
        char *colon = strchr(p, ':');
        if (!colon || colon == p || colon[1] == '\0') break;
        size_t plen = (size_t)(colon - p);
        if (plen > 24) break;
        bool valid_tag = true;
        for (size_t i = 0; i < plen; i++) {
            char ch = p[i];
            if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')) {
                valid_tag = false;
                break;
            }
        }
        if (!valid_tag) break;
        p = colon + 1;
    }

    /* Reduce absolute executable paths (`/usr/bin/alacritty` -> `alacritty`) */
    if (p[0] == '/') {
        char *slash = strrchr(p, '/');
        if (slash && slash[1] != '\0') {
            p = slash + 1;
        }
    }

    /* Strip trailing `.desktop` suffix */
    size_t len = strlen(p);
    if (len > 8 && strcmp(p + len - 8, ".desktop") == 0) {
        len -= 8;
        p[len] = '\0';
    }

    /* Strip leading `snap.` namespace prefix when present */
    bool had_snap_prefix = false;
    if (len > 5 && strncmp(p, "snap.", 5) == 0) {
        p += 5;
        len -= 5;
        had_snap_prefix = true;
    }

    /* Deduplicate Snap `<name>_<name>` (e.g. `firefox_firefox` -> `firefox`) */
    if (len >= 3 && (len % 2 == 1)) {
        size_t half = len / 2;
        if (p[half] == '_' && memcmp(p, p + half + 1, half) == 0) {
            len = half;
            p[len] = '\0';
        } else if (had_snap_prefix && p[half] == '.' && memcmp(p, p + half + 1, half) == 0) {
            len = half;
            p[len] = '\0';
        }
    }

    if (len == 0) return false;
    if (len >= cap) len = cap - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    return true;
}

/* Extract the short application leaf from a normalized D-Bus / Flatpak
 * reverse-DNS identifier (requiring at least two dots, e.g.
 * `org.mozilla.firefox` -> `firefox`, `com.visualstudio.code` -> `code`,
 * `app.zen_browser.zen` -> `zen`), while ignoring generic executable/file
 * suffixes (`bin`, `exe`, `app`, `sh`, `desktop`, `client`) and plain
 * single-dot filenames (`soffice.bin`). */
static inline VL_COMMON_UNUSED bool vl_extract_reverse_dns_leaf(
    const char *norm_id,
    char *out,
    size_t cap
) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    if (!norm_id || norm_id[0] == '\0') return false;

    size_t dot_count = 0;
    const char *last_dot = NULL;
    for (const char *p = norm_id; *p != '\0'; p++) {
        if (*p == '/' || *p == ':' || *p == ' ') return false;
        if (*p == '.') {
            dot_count++;
            last_dot = p;
        }
    }
    if (dot_count < 2 || !last_dot || last_dot[1] == '\0') {
        return false;
    }
    const char *leaf = last_dot + 1;
    size_t leaf_len = strlen(leaf);
    if (leaf_len < 2) return false;
    if (strcmp(leaf, "bin") == 0 ||
        strcmp(leaf, "exe") == 0 ||
        strcmp(leaf, "app") == 0 ||
        strcmp(leaf, "sh") == 0 ||
        strcmp(leaf, "desktop") == 0 ||
        strcmp(leaf, "client") == 0) {
        return false;
    }
    if (leaf_len >= cap) leaf_len = cap - 1;
    memcpy(out, leaf, leaf_len);
    out[leaf_len] = '\0';
    return true;
}

static inline VL_COMMON_UNUSED vl_presentation_mode_t vl_presentation_rules_resolve(
    const vl_presentation_rules_t *rules,
    const char *app_id
) {
    if (!rules || rules->count == 0 || !app_id || app_id[0] == '\0') {
        return VL_PRESENTATION_AUTOMATIC;
    }
    char lower_id[256];
    size_t i = 0;
    for (; app_id[i] != '\0' && i + 1 < sizeof(lower_id); i++) {
        lower_id[i] = vl_ascii_tolower(app_id[i]);
    }
    lower_id[i] = '\0';

    char norm_id[256];
    bool has_norm = vl_normalize_linux_app_id(app_id, norm_id, sizeof(norm_id));
    bool match_norm = has_norm && strcmp(norm_id, lower_id) != 0;

    char leaf_id[128];
    const char *leaf_src = has_norm ? norm_id : lower_id;
    bool match_leaf = vl_extract_reverse_dns_leaf(leaf_src, leaf_id, sizeof(leaf_id)) &&
                      strcmp(leaf_id, lower_id) != 0 &&
                      (!has_norm || strcmp(leaf_id, norm_id) != 0);

    /* Single first-match-wins pass over rules so a specific rule matching the
     * canonical ID or reverse-DNS leaf always takes precedence over a later
     * broad wildcard rule matching the raw toolkit-prefixed string. */
    for (size_t r = 0; r < rules->count; r++) {
        if (vl_presentation_rule_matches(rules->items[r].key, lower_id) ||
            (match_norm && vl_presentation_rule_matches(rules->items[r].key, norm_id)) ||
            (match_leaf && vl_presentation_rule_matches(rules->items[r].key, leaf_id))) {
            return rules->items[r].mode;
        }
    }
    return VL_PRESENTATION_AUTOMATIC;
}

/* ==========================================================================
 * 4. `mtime`-Gated `macros.json` Hot-Reloader via `vielotus.h` C-ABI
 * ========================================================================== */

static inline VL_COMMON_UNUSED void vl_macros_reload_if_changed(
    const char *macros_json_path,
    time_t *last_mtime,
    bool *had_file
) {
    if (!last_mtime || !had_file) return;
    struct stat st;
    if (macros_json_path && macros_json_path[0] != '\0' &&
        stat(macros_json_path, &st) == 0 && st.st_size >= 2 && st.st_size <= 262144) {
        if (!(*had_file) || st.st_mtime != *last_mtime) {
            FILE *fp = fopen(macros_json_path, "rb");
            if (fp) {
                size_t sz = (size_t)st.st_size;
                char *buf = (char *)malloc(sz + 1);
                if (buf) {
                    size_t nread = fread(buf, 1, sz, fp);
                    buf[nread] = '\0';
                    if (vielotus_load_macros_json(buf)) {
                        *last_mtime = st.st_mtime;
                        *had_file = true;
                    }
                    free(buf);
                }
                fclose(fp);
            }
        }
        return;
    }
    if (*had_file) {
        vielotus_reset_default_macros();
        *had_file = false;
        *last_mtime = 0;
    }
}

/* ==========================================================================
 * 5. Developer Mode Backtick Inline (`...`) & Fenced (```...```) Code FSM
 * ========================================================================== */

typedef struct {
    uint8_t consecutive_backticks;
    bool in_inline_code;
    bool in_fenced_code;
} vl_dev_code_state_t;

static inline VL_COMMON_UNUSED void vl_dev_code_reset(vl_dev_code_state_t *st) {
    if (!st) return;
    st->consecutive_backticks = 0;
    st->in_inline_code = false;
    st->in_fenced_code = false;
}

static inline VL_COMMON_UNUSED void vl_dev_code_on_backtick(vl_dev_code_state_t *st) {
    if (!st) return;
    st->consecutive_backticks++;
    if (st->consecutive_backticks >= 3) {
        st->in_fenced_code = !st->in_fenced_code;
        st->in_inline_code = false;
        st->consecutive_backticks = 0;
    } else if (!st->in_fenced_code) {
        st->in_inline_code = !st->in_inline_code;
    }
}

static inline VL_COMMON_UNUSED void vl_dev_code_on_non_backtick(vl_dev_code_state_t *st) {
    if (!st) return;
    st->consecutive_backticks = 0;
}

static inline VL_COMMON_UNUSED void vl_dev_code_on_newline(vl_dev_code_state_t *st) {
    if (!st) return;
    st->consecutive_backticks = 0;
    st->in_inline_code = false;
}

static inline VL_COMMON_UNUSED bool vl_dev_code_is_bypassing(const vl_dev_code_state_t *st) {
    if (!st) return false;
    return st->in_inline_code || st->in_fenced_code;
}

/* ==========================================================================
 * 6. Bounded Per-App Language Memory Store (~/.config/vielotus/app-languages.conf)
 * ========================================================================== */

#define VL_MAX_APP_LANG_ENTRIES 128
#define VL_MAX_APP_KEY_LEN 96

typedef struct {
    char app_key[VL_MAX_APP_KEY_LEN];
    int lang_id;
} vl_app_lang_entry_t;

typedef struct {
    vl_app_lang_entry_t entries[VL_MAX_APP_LANG_ENTRIES];
    size_t count;
    vl_file_stamp_t stamp;
} vl_app_lang_map_t;

static inline VL_COMMON_UNUSED bool vl_normalize_app_lang_key(
    const char *raw_id,
    char *out,
    size_t cap
) {
    if (!out || cap < 8) return false;
    out[0] = '\0';
    if (!raw_id || raw_id[0] == '\0') return false;

    const char *p = raw_id;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == ':') return false; /* reject ephemeral D-Bus unique names like ":1.42" */

    /* Strip IBus toolkit prefixes such as "gtk3-im:firefox" or "qt-im:kate" */
    const char *colon = strchr(p, ':');
    if (colon && colon > p && (size_t)(colon - p) <= 20) {
        char prefix[24];
        size_t plen = (size_t)(colon - p);
        for (size_t i = 0; i < plen; i++) prefix[i] = vl_ascii_tolower(p[i]);
        prefix[plen] = '\0';
        if (strstr(prefix, "im") != NULL ||
            strcmp(prefix, "wayland") == 0 ||
            strcmp(prefix, "x11") == 0 ||
            strcmp(prefix, "electron") == 0) {
            p = colon + 1;
        }
    }

    /* Strip filesystem directory prefix when full executable path is given */
    const char *slash = strrchr(p, '/');
    if (slash && slash[1] != '\0') {
        p = slash + 1;
    }

    char norm[VL_MAX_APP_KEY_LEN];
    size_t len = 0;
    for (; *p != '\0' && len + 1 < sizeof(norm) && len + 1 < cap; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '=') {
            break;
        }
        char lc = vl_ascii_tolower((char)c);
        if ((lc >= 'a' && lc <= 'z') || (lc >= '0' && lc <= '9') ||
            lc == '.' || lc == '_' || lc == '-' || lc == '+') {
            norm[len++] = lc;
        }
    }
    norm[len] = '\0';

    /* Reject generic or non-app IBus/toolkit tokens */
    if (len < 2 ||
        strcmp(norm, "fake") == 0 ||
        strcmp(norm, "dummy") == 0 ||
        strcmp(norm, "xim") == 0 ||
        strcmp(norm, "gtk") == 0 ||
        strcmp(norm, "gtk-im") == 0 ||
        strcmp(norm, "gtk2-im") == 0 ||
        strcmp(norm, "gtk3-im") == 0 ||
        strcmp(norm, "gtk4-im") == 0 ||
        strcmp(norm, "qt") == 0 ||
        strcmp(norm, "qt-im") == 0 ||
        strcmp(norm, "qt5-im") == 0 ||
        strcmp(norm, "qt6-im") == 0 ||
        strcmp(norm, "wayland") == 0 ||
        strcmp(norm, "x11") == 0 ||
        strcmp(norm, "ibus") == 0 ||
        strcmp(norm, "fcitx") == 0 ||
        strcmp(norm, "unknown") == 0 ||
        strcmp(norm, "default") == 0) {
        return false;
    }

    /* Reject purely numeric PIDs or IDs */
    bool has_alpha = false;
    for (size_t i = 0; i < len; i++) {
        if (norm[i] >= 'a' && norm[i] <= 'z') {
            has_alpha = true;
            break;
        }
    }
    if (!has_alpha) return false;

    memcpy(out, norm, len + 1);
    return true;
}

static inline VL_COMMON_UNUSED void vl_app_lang_map_init(vl_app_lang_map_t *map) {
    if (!map) return;
    memset(map, 0, sizeof(*map));
}

static inline VL_COMMON_UNUSED bool vl_app_lang_map_lookup(
    const vl_app_lang_map_t *map,
    const char *app_key,
    int *out_lang_id
) {
    if (!map || !app_key || app_key[0] == '\0') return false;
    for (size_t i = 0; i < map->count; i++) {
        if (strcmp(map->entries[i].app_key, app_key) == 0) {
            if (out_lang_id) *out_lang_id = map->entries[i].lang_id;
            return true;
        }
    }
    return false;
}

static inline VL_COMMON_UNUSED void vl_app_lang_map_set(
    vl_app_lang_map_t *map,
    const char *app_key,
    int lang_id
) {
    if (!map || !app_key || app_key[0] == '\0') return;
    int safe_lang = (lang_id >= 0 && lang_id < 8) ? lang_id : 0;
    for (size_t i = 0; i < map->count; i++) {
        if (strcmp(map->entries[i].app_key, app_key) == 0) {
            map->entries[i].lang_id = safe_lang;
            return;
        }
    }
    if (map->count >= VL_MAX_APP_LANG_ENTRIES) {
        memmove(&map->entries[0], &map->entries[1],
                (VL_MAX_APP_LANG_ENTRIES - 1) * sizeof(map->entries[0]));
        map->count = VL_MAX_APP_LANG_ENTRIES - 1;
    }
    snprintf(map->entries[map->count].app_key, sizeof(map->entries[map->count].app_key), "%s", app_key);
    map->entries[map->count].lang_id = safe_lang;
    map->count++;
}

static inline VL_COMMON_UNUSED bool vl_app_lang_map_reload_if_changed(
    vl_app_lang_map_t *map,
    const char *path
) {
    if (!map || !path || path[0] == '\0') return false;
    vl_file_stamp_t cur;
    if (!vl_file_stamp_read(path, &cur)) {
        if (map->stamp.valid || map->count > 0) {
            vl_app_lang_map_init(map);
            return true;
        }
        return false;
    }
    if (vl_file_stamp_equals(&cur, &map->stamp)) {
        return false;
    }

    vl_app_lang_map_init(map);
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[256];
    char key[128];
    char val[64];
    while (fgets(line, sizeof(line), fp)) {
        vl_trim_key_value(line, key, sizeof(key), val, sizeof(val));
        if (key[0] == '\0' || val[0] == '\0') continue;
        char norm_key[VL_MAX_APP_KEY_LEN];
        if (!vl_normalize_app_lang_key(key, norm_key, sizeof(norm_key))) continue;
        vl_app_lang_map_set(map, norm_key, vl_typing_lang_to_id(val));
    }
    fclose(fp);
    map->stamp = cur;
    return true;
}

static inline VL_COMMON_UNUSED bool vl_app_lang_map_save(
    vl_app_lang_map_t *map,
    const char *path
) {
    if (!map || !path || path[0] == '\0') return false;
    const char *slash = strrchr(path, '/');
    if (slash && slash > path) {
        size_t dlen = (size_t)(slash - path);
        if (dlen < 1024) {
            char parent_dir[1024];
            memcpy(parent_dir, path, dlen);
            parent_dir[dlen] = '\0';
            vl_mkdir_p(parent_dir);
        }
    }

    char tmp_path[1100];
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.XXXXXX", path);
    if (tn <= 0 || (size_t)tn >= sizeof(tmp_path)) return false;

    int out_fd = mkstemp(tmp_path);
    if (out_fd < 0) return false;
    (void)fchmod(out_fd, 0600);
    FILE *out_fp = fdopen(out_fd, "w");
    if (!out_fp) {
        close(out_fd);
        (void)remove(tmp_path);
        return false;
    }

    for (size_t i = 0; i < map->count; i++) {
        fprintf(out_fp, "%s=%s\n", map->entries[i].app_key, vl_typing_lang_code(map->entries[i].lang_id));
    }
    if (fflush(out_fp) != 0) {
        fclose(out_fp);
        (void)remove(tmp_path);
        return false;
    }
    fclose(out_fp);

    if (rename(tmp_path, path) != 0) {
        (void)remove(tmp_path);
        return false;
    }
    (void)vl_file_stamp_read(path, &map->stamp);
    return true;
}

#ifdef __cplusplus
}
#endif

#endif /* VIELOTUS_LINUX_COMMON_H */
