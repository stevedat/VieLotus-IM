/*
 * VieLotusIM (Sen Việt) — Shared Zero-Underline Direct-Commit Engine Core
 * Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
 *
 * Framework-agnostic C11 / C++20 zero-preedit state machine shared by
 * `ibus-vielotus` and `fcitx5-vielotus`:
 *   1. Minimal UTF-8 LCP diff engine (`shadow` buffer vs C-ABI state)
 *   2. Process-wide `/dev/uinput` virtual keyboard (Tier-2 fallback)
 *   3. Clean client surrounding-text snapshot (`vl_sur_cache_t`) &
 *      cursor-jump / hidden-DOM sink / URL-bar autocomplete guard (`vl_sur_guard_t`)
 *   4. Self-verifying Tier-1 `delete_surrounding_text` probe (`vl_tier1_probe_t`)
 *   5. Zero-underline mid-word & existing-word surrounding modifier adoption
 *   6. Coalesced single-commit FIFO key queue & batch drainer (`vl_key_queue_t`)
 */

#ifndef VIELOTUS_DIRECT_COMMIT_H
#define VIELOTUS_DIRECT_COMMIT_H

#if !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/input-event-codes.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#endif

#include "vielotus_native.h"
#include "vielotus_linux_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VL_SHADOW_MAX 512
#define VL_KEY_QUEUE_CAP 64
#define VL_BS_KEYCODE_EVDEV 14u
#define VL_MULTI_BS_STEP_MS 6u
#define VL_PRE_BS_SETTLE_US 30000
#define VL_SPACE_CLEAR_SETTLE_MS 25u
#define VL_SURROUNDING_SYNC_GRACE_US 350000
#define VL_TRANSIENT_SINK_WIPE_WINDOW_US 250000
#define VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS 60u
#define VL_TIER1_PROBE_TTL_US 1500000
#define VL_TIER2_PROBE_TTL_US 800000
#define VL_TIER2_ADAPTIVE_STEP_MS 8u
#define VL_TIER2_ADAPTIVE_MAX_BOOST_MS 40u
#define VL_TIER2_DECAY_STREAK 12u
#define VL_POST_COMMIT_FORWARD_DELAY_MS 6u
#define VL_UINPUT_WARMUP_US 200000
#define VL_UINPUT_RETRY_US 5000000
#define VL_UINPUT_POST_BARRIER_BASE_MS 14u
#define VL_UINPUT_POST_BARRIER_STEP_MS 4u
#define VL_UINPUT_POST_BARRIER_MAX_MS 35u
#define VL_UINPUT_ECHO_SAFETY_MS 120u
#define VL_UINPUT_PRESS_ONLY_EXTRA_MS 12u
#define VL_UINPUT_FWD_GUARD_US 250000
#define VL_CONFIG_POLL_INTERVAL_US 500000

/* Standard X11 keysyms shared by IBus (`IBUS_KEY_*`) and Fcitx5 (`FcitxKey_*`) */
#define VL_KEY_BACKSPACE 0xFF08u
#define VL_KEY_TAB 0xFF09u
#define VL_KEY_LINEFEED 0xFF0Au
#define VL_KEY_RETURN 0xFF0Du
#define VL_KEY_ESCAPE 0xFF1Bu
#define VL_KEY_MULTI_KEY 0xFF20u
#define VL_KEY_HOME 0xFF50u
#define VL_KEY_LEFT 0xFF51u
#define VL_KEY_UP 0xFF52u
#define VL_KEY_RIGHT 0xFF53u
#define VL_KEY_DOWN 0xFF54u
#define VL_KEY_PAGE_UP 0xFF55u
#define VL_KEY_PAGE_DOWN 0xFF56u
#define VL_KEY_END 0xFF57u
#define VL_KEY_INSERT 0xFF63u
#define VL_KEY_KP_TAB 0xFF89u
#define VL_KEY_KP_ENTER 0xFF8Du
#define VL_KEY_KP_HOME 0xFF95u
#define VL_KEY_KP_DELETE 0xFF9Fu
#define VL_KEY_F1 0xFFBEu
#define VL_KEY_F35 0xFFE0u
#define VL_KEY_DELETE 0xFFFFu
#define VL_KEY_ISO_LEFT_TAB 0xFE20u

#ifndef VL_KEY_EVDEV_ENTER
#ifdef KEY_ENTER
#define VL_KEY_EVDEV_ESC KEY_ESC
#define VL_KEY_EVDEV_BACKSPACE KEY_BACKSPACE
#define VL_KEY_EVDEV_TAB KEY_TAB
#define VL_KEY_EVDEV_ENTER KEY_ENTER
#define VL_KEY_EVDEV_KPENTER KEY_KPENTER
#define VL_KEY_EVDEV_LEFTSHIFT KEY_LEFTSHIFT
#define VL_KEY_EVDEV_HOME KEY_HOME
#define VL_KEY_EVDEV_UP KEY_UP
#define VL_KEY_EVDEV_PAGEUP KEY_PAGEUP
#define VL_KEY_EVDEV_LEFT KEY_LEFT
#define VL_KEY_EVDEV_RIGHT KEY_RIGHT
#define VL_KEY_EVDEV_END KEY_END
#define VL_KEY_EVDEV_DOWN KEY_DOWN
#define VL_KEY_EVDEV_PAGEDOWN KEY_PAGEDOWN
#define VL_KEY_EVDEV_DELETE KEY_DELETE
#else
#define VL_KEY_EVDEV_ESC 1u
#define VL_KEY_EVDEV_BACKSPACE 14u
#define VL_KEY_EVDEV_TAB 15u
#define VL_KEY_EVDEV_ENTER 28u
#define VL_KEY_EVDEV_LEFTSHIFT 42u
#define VL_KEY_EVDEV_KPENTER 96u
#define VL_KEY_EVDEV_HOME 102u
#define VL_KEY_EVDEV_UP 103u
#define VL_KEY_EVDEV_PAGEUP 104u
#define VL_KEY_EVDEV_LEFT 105u
#define VL_KEY_EVDEV_RIGHT 106u
#define VL_KEY_EVDEV_END 107u
#define VL_KEY_EVDEV_DOWN 108u
#define VL_KEY_EVDEV_PAGEDOWN 109u
#define VL_KEY_EVDEV_DELETE 111u
#endif
#endif

/* ==========================================================================
 * 1. Monotonic Clock, String & UTF-8 Minimal Diff Helpers
 * ========================================================================== */

static inline VL_COMMON_UNUSED int64_t vl_monotonic_us(void) {
    struct timespec ts;
#if defined(CLOCK_BOOTTIME)
    /* Prefer CLOCK_BOOTTIME on Linux so guard windows, uinput warmup, and idle
     * timeouts advance across S3 suspend and S4 hibernation rather than stalling
     * at pre-suspend timestamps upon resume. */
    if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
        return (int64_t)ts.tv_sec * 1000000LL + (int64_t)(ts.tv_nsec / 1000LL);
    }
#endif
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)(ts.tv_nsec / 1000LL);
}

#define VL_SUSPEND_JUMP_THRESHOLD_US 1000000LL /* >= 1s jump in (CLOCK_BOOTTIME - CLOCK_MONOTONIC) */
#define VL_STALE_BARRIER_TIMEOUT_US  2000000LL /* >= 2s idle => missed KeyRelease / stuck synthetic barrier */

typedef struct {
    bool initialized;
    int64_t last_suspend_offset_us; /* CLOCK_BOOTTIME - CLOCK_MONOTONIC */
    uint64_t wake_generation;       /* incremented each time a suspend/hibernate resume is observed */
} vl_suspend_tracker_t;

static inline VL_COMMON_UNUSED void vl_suspend_tracker_init(vl_suspend_tracker_t *tr) {
    if (!tr) return;
    tr->initialized = false;
    tr->last_suspend_offset_us = 0;
    tr->wake_generation = 0;
}

/*
 * Pure deterministic suspend/hibernate detector:
 * On Linux, CLOCK_BOOTTIME advances while suspended/hibernated whereas CLOCK_MONOTONIC pauses.
 * A jump >= 1s in (boottime_us - monotonic_us) reliably detects S3/s2idle/S4 resume across
 * every distro and init system (systemd, OpenRC, runit, Wayland, X11) without DBus or threads.
 */
static inline VL_COMMON_UNUSED bool vl_suspend_tracker_observe_clocks(
    vl_suspend_tracker_t *tr,
    int64_t boottime_us,
    int64_t monotonic_us
) {
    if (!tr) return false;
    int64_t offset_us = boottime_us - monotonic_us;
    if (!tr->initialized) {
        tr->initialized = true;
        tr->last_suspend_offset_us = offset_us;
        return false;
    }
    int64_t delta_us = offset_us - tr->last_suspend_offset_us;
    if (delta_us >= VL_SUSPEND_JUMP_THRESHOLD_US || delta_us <= -VL_SUSPEND_JUMP_THRESHOLD_US) {
        tr->last_suspend_offset_us = offset_us;
        tr->wake_generation++;
        return true;
    }
    return false;
}

static inline VL_COMMON_UNUSED bool vl_suspend_tracker_check(vl_suspend_tracker_t *tr) {
    if (!tr) return false;
#if defined(CLOCK_BOOTTIME) && defined(CLOCK_MONOTONIC)
    struct timespec ts_boot, ts_mono;
    if (clock_gettime(CLOCK_BOOTTIME, &ts_boot) == 0 &&
        clock_gettime(CLOCK_MONOTONIC, &ts_mono) == 0) {
        int64_t boot_us = (int64_t)ts_boot.tv_sec * 1000000LL + (int64_t)(ts_boot.tv_nsec / 1000LL);
        int64_t mono_us = (int64_t)ts_mono.tv_sec * 1000000LL + (int64_t)(ts_mono.tv_nsec / 1000LL);
        return vl_suspend_tracker_observe_clocks(tr, boot_us, mono_us);
    }
#endif
    return false;
}

static inline VL_COMMON_UNUSED bool vl_barrier_is_stale(
    int64_t last_activity_us,
    int64_t now_us
) {
    return last_activity_us > 0 && now_us > last_activity_us &&
           (now_us - last_activity_us) >= VL_STALE_BARRIER_TIMEOUT_US;
}

static inline VL_COMMON_UNUSED void vl_safe_strcpy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t slen = strlen(src);
    if (slen >= cap) slen = cap - 1;
    memcpy(dst, src, slen);
    dst[slen] = '\0';
}

static inline VL_COMMON_UNUSED char *vl_strdup_safe(const char *s) {
    const char *src = s ? s : "";
    size_t len = strlen(src);
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, src, len + 1);
    return copy;
}

static inline VL_COMMON_UNUSED uint32_t vl_utf8_decode_cp(const char *p, size_t *out_bytes) {
    if (!p || !*p) {
        if (out_bytes) *out_bytes = 0;
        return 0;
    }
    const unsigned char b0 = (unsigned char)p[0];
    if (b0 < 0x80) {
        if (out_bytes) *out_bytes = 1;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && p[1] != '\0') {
        if (out_bytes) *out_bytes = 2;
        return (((uint32_t)(b0 & 0x1F)) << 6) |
               ((uint32_t)((unsigned char)p[1] & 0x3F));
    }
    if ((b0 & 0xF0) == 0xE0 && p[1] != '\0' && p[2] != '\0') {
        if (out_bytes) *out_bytes = 3;
        return (((uint32_t)(b0 & 0x0F)) << 12) |
               (((uint32_t)((unsigned char)p[1] & 0x3F)) << 6) |
               ((uint32_t)((unsigned char)p[2] & 0x3F));
    }
    if ((b0 & 0xF8) == 0xF0 && p[1] != '\0' && p[2] != '\0' && p[3] != '\0') {
        if (out_bytes) *out_bytes = 4;
        return (((uint32_t)(b0 & 0x07)) << 18) |
               (((uint32_t)((unsigned char)p[1] & 0x3F)) << 12) |
               (((uint32_t)((unsigned char)p[2] & 0x3F)) << 6) |
               ((uint32_t)((unsigned char)p[3] & 0x3F));
    }
    if (out_bytes) *out_bytes = 1;
    return b0;
}

static inline VL_COMMON_UNUSED const char *vl_utf8_prev_ptr(const char *base, const char *p) {
    if (!base || !p || p <= base) return base;
    const char *cur = p - 1;
    while (cur > base && (((unsigned char)*cur & 0xC0) == 0x80)) {
        cur--;
    }
    return cur;
}

static inline VL_COMMON_UNUSED const char *vl_utf8_offset_ptr(const char *s, size_t cp_index) {
    if (!s) return "";
    const char *p = s;
    size_t count = 0;
    while (*p && count < cp_index) {
        size_t adv = 0;
        (void)vl_utf8_decode_cp(p, &adv);
        if (adv == 0) break;
        p += adv;
        count++;
    }
    return p;
}

static inline VL_COMMON_UNUSED void vl_utf8_pop_chars(char *buf, size_t *io_len, int n) {
    if (!buf || !io_len) return;
    size_t len = *io_len;
    while (n > 0 && len > 0) {
        const char *prev = vl_utf8_prev_ptr(buf, buf + len);
        len = (size_t)(prev - buf);
        buf[len] = '\0';
        n--;
    }
    *io_len = len;
}

static inline VL_COMMON_UNUSED bool vl_utf8_is_word_alpha(uint32_t cp) {
    if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z')) return true;
    if (cp >= 0x00C0u && cp <= 0x024Fu && cp != 0x00D7u && cp != 0x00F7u) return true;
    if (cp >= 0x1E00u && cp <= 0x1EFFu) return true;
    return false;
}

static inline VL_COMMON_UNUSED bool vl_utf8_suffix_looks_like_autocomplete(const char *suffix) {
    if (!suffix || suffix[0] == '\0') return false;
    uint32_t cp = vl_utf8_decode_cp(suffix, NULL);
    if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9')) {
        return true;
    }
    if (vl_utf8_is_word_alpha(cp)) return true;
    return cp == '.' || cp == '/' || cp == '-' || cp == '_' || cp == ':';
}

static inline VL_COMMON_UNUSED void vl_compute_utf8_lcp_diff(
    const char *old_utf8,
    const char *new_utf8,
    int *out_bs,
    const char **out_insert
) {
    const char *p_old = old_utf8 ? old_utf8 : "";
    const char *p_new = new_utf8 ? new_utf8 : "";

    while (*p_old && *p_new) {
        size_t o_adv = 0;
        size_t n_adv = 0;
        uint32_t c_old = vl_utf8_decode_cp(p_old, &o_adv);
        uint32_t c_new = vl_utf8_decode_cp(p_new, &n_adv);
        if (c_old != c_new || o_adv == 0 || n_adv == 0) {
            break;
        }
        p_old += o_adv;
        p_new += n_adv;
    }

    if (out_bs) *out_bs = (int)vl_utf8_codepoint_count(p_old);
    if (out_insert) *out_insert = p_new;
}

static inline VL_COMMON_UNUSED bool vl_surrounding_matches_tail(
    const char *surrounding_utf8,
    uint32_t cursor_pos,
    const char *shadow_utf8,
    int bs
) {
    if (!surrounding_utf8 || !shadow_utf8 || bs <= 0) {
        return false;
    }
    size_t sur_len = vl_utf8_codepoint_count(surrounding_utf8);
    size_t sha_len = vl_utf8_codepoint_count(shadow_utf8);
    if ((size_t)bs > sha_len || (size_t)cursor_pos > sur_len || (size_t)bs > (size_t)cursor_pos) {
        return false;
    }

    const char *sur_start = vl_utf8_offset_ptr(surrounding_utf8, (size_t)cursor_pos - (size_t)bs);
    const char *sur_end = vl_utf8_offset_ptr(surrounding_utf8, (size_t)cursor_pos);
    const char *sha_start = vl_utf8_offset_ptr(shadow_utf8, sha_len - (size_t)bs);
    size_t sur_bytes = (size_t)(sur_end - sur_start);
    size_t sha_bytes = strlen(sha_start);
    return (sur_bytes == sha_bytes) && (memcmp(sur_start, sha_start, sur_bytes) == 0);
}

static inline VL_COMMON_UNUSED const char *vl_extract_suffix_after_cursor(
    const char *txt,
    uint32_t cursor_pos
) {
    if (!txt || !*txt) return "";
    size_t len = vl_utf8_codepoint_count(txt);
    if ((size_t)cursor_pos >= len) return "";
    return vl_utf8_offset_ptr(txt, (size_t)cursor_pos);
}

/* ==========================================================================
 * 2. Delay, Barrier & Reset-Guard Timing Helpers
 * ========================================================================== */

static inline VL_COMMON_UNUSED uint32_t vl_compute_post_bs_delay_ms(
    uint32_t bs_delay_us,
    int total_bs
) {
    uint32_t base_ms = (bs_delay_us + 999u) / 1000u;
    if (base_ms == 0 || total_bs <= 1) {
        return base_ms;
    }
    uint32_t scaled = base_ms + (uint32_t)(total_bs - 1) * VL_MULTI_BS_STEP_MS;
    uint32_t max_ms = (VL_MAX_BS_DELAY_US + 999u) / 1000u;
    return scaled > max_ms ? max_ms : scaled;
}

static inline VL_COMMON_UNUSED uint32_t vl_compute_post_bs_delay_ms_adaptive(
    uint32_t bs_delay_us,
    int total_bs,
    uint32_t adaptive_boost_ms
) {
    uint32_t base = vl_compute_post_bs_delay_ms(bs_delay_us, total_bs);
    if (adaptive_boost_ms == 0u || base == 0u) {
        return base;
    }
    uint32_t max_ms = (VL_MAX_BS_DELAY_US + 999u) / 1000u;
    uint32_t boosted = base + adaptive_boost_ms;
    return boosted > max_ms ? max_ms : boosted;
}

static inline VL_COMMON_UNUSED uint32_t vl_compute_pre_bs_wait_ms(
    int64_t last_commit_us,
    int64_t now_us,
    bool space_clear
) {
    if (space_clear) {
        return VL_SPACE_CLEAR_SETTLE_MS;
    }
    if (last_commit_us > 0 && now_us >= last_commit_us) {
        int64_t elapsed = now_us - last_commit_us;
        if (elapsed < VL_PRE_BS_SETTLE_US) {
            return (uint32_t)((VL_PRE_BS_SETTLE_US - elapsed + 999) / 1000);
        }
    }
    return 0;
}

static inline VL_COMMON_UNUSED bool vl_should_ignore_engine_reset(
    bool has_pending_commit,
    int64_t synthetic_bs_guard_until_us,
    int64_t now_us
) {
    return has_pending_commit ||
           (synthetic_bs_guard_until_us > 0 && now_us < synthetic_bs_guard_until_us);
}

static inline VL_COMMON_UNUSED uint32_t vl_uinput_compute_post_barrier_ms(int total_bs) {
    if (total_bs <= 1) {
        return VL_UINPUT_POST_BARRIER_BASE_MS;
    }
    uint32_t scaled = VL_UINPUT_POST_BARRIER_BASE_MS +
                      (uint32_t)(total_bs - 1) * VL_UINPUT_POST_BARRIER_STEP_MS;
    return scaled > VL_UINPUT_POST_BARRIER_MAX_MS ? VL_UINPUT_POST_BARRIER_MAX_MS : scaled;
}

/* ==========================================================================
 * 3. Process-Wide `/dev/uinput` Virtual Keyboard (Tier-2 Kernel Delivery)
 * ========================================================================== */

typedef struct {
    int fd;
    bool initialized;
    bool fatal_error;
    int64_t created_at_us;
    int64_t last_fail_us;
    int last_errno;
} vl_uinput_t;

static inline VL_COMMON_UNUSED void vl_uinput_init(vl_uinput_t *ui) {
    if (!ui) return;
    ui->fd = -1;
    ui->initialized = false;
    ui->fatal_error = false;
    ui->created_at_us = 0;
    ui->last_fail_us = 0;
    ui->last_errno = 0;
}

#ifdef __linux__
static inline VL_COMMON_UNUSED void vl_uinput_emit_event(
    int fd,
    uint16_t type,
    uint16_t code,
    int32_t value
) {
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.code = code;
    ev.value = value;
    ssize_t wr = write(fd, &ev, sizeof(ev));
    (void)wr;
}
#endif

static inline VL_COMMON_UNUSED bool vl_uinput_ensure_open(vl_uinput_t *ui) {
    if (!ui) return false;
    if (ui->initialized) return true;
    if (ui->fatal_error) return false;
#ifdef __linux__
    int64_t now_us = vl_monotonic_us();
    if (ui->last_fail_us > 0 && now_us >= ui->last_fail_us &&
        (now_us - ui->last_fail_us) < VL_UINPUT_RETRY_US) {
        return false;
    }
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        ui->last_fail_us = now_us;
        ui->last_errno = errno;
        return false;
    }

    bool ok = true;
    ok &= (ioctl(fd, UI_SET_EVBIT, EV_KEY) == 0);
    ok &= (ioctl(fd, UI_SET_EVBIT, EV_SYN) == 0);
    /* Register KEY_ESC (1) .. 127 so udev sets ID_INPUT_KEYBOARD=1 */
    for (int k = 1; k <= 127; k++) {
        ok &= (ioctl(fd, UI_SET_KEYBIT, k) == 0);
    }

    struct uinput_setup usetup;
    memset(&usetup, 0, sizeof(usetup));
    usetup.id.bustype = BUS_VIRTUAL;
    usetup.id.vendor = 0x1D6B;
    usetup.id.product = 0x564C; /* "VL" */
    usetup.id.version = 2;
    snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "VieLotus Virtual Keyboard");

    ok &= (ioctl(fd, UI_DEV_SETUP, &usetup) == 0);
    ok &= (ioctl(fd, UI_DEV_CREATE) == 0);
    if (!ok) {
        int err_code = errno;
        close(fd);
        ui->fatal_error = true;
        ui->last_errno = err_code;
        return false;
    }

    ui->fd = fd;
    ui->initialized = true;
    ui->created_at_us = now_us;
    ui->last_fail_us = 0;
    ui->last_errno = 0;
    return true;
#else
    ui->fatal_error = true;
    ui->last_errno = ENOSYS;
    return false;
#endif
}

static inline VL_COMMON_UNUSED uint32_t vl_uinput_remaining_warmup_ms(
    const vl_uinput_t *ui,
    int64_t now_us
) {
    if (!ui || !ui->initialized || ui->created_at_us <= 0) {
        return 0;
    }
    int64_t elapsed = now_us - ui->created_at_us;
    if (elapsed < 0 || elapsed >= VL_UINPUT_WARMUP_US) {
        return 0;
    }
    return (uint32_t)((VL_UINPUT_WARMUP_US - elapsed + 999) / 1000);
}

static inline VL_COMMON_UNUSED bool vl_uinput_send_key_code(
    vl_uinput_t *ui,
    uint16_t evdev_code,
    int count,
    bool with_shift
) {
    if (count <= 0) return true;
    if (!ui || !ui->initialized || ui->fd < 0 || evdev_code == 0 || evdev_code > 127) {
        return false;
    }
#ifdef __linux__
    if (with_shift) {
        vl_uinput_emit_event(ui->fd, EV_KEY, VL_KEY_EVDEV_LEFTSHIFT, 1);
        vl_uinput_emit_event(ui->fd, EV_SYN, SYN_REPORT, 0);
    }
    for (int i = 0; i < count; i++) {
        vl_uinput_emit_event(ui->fd, EV_KEY, evdev_code, 1);
        vl_uinput_emit_event(ui->fd, EV_SYN, SYN_REPORT, 0);
        vl_uinput_emit_event(ui->fd, EV_KEY, evdev_code, 0);
        vl_uinput_emit_event(ui->fd, EV_SYN, SYN_REPORT, 0);
    }
    if (with_shift) {
        vl_uinput_emit_event(ui->fd, EV_KEY, VL_KEY_EVDEV_LEFTSHIFT, 0);
        vl_uinput_emit_event(ui->fd, EV_SYN, SYN_REPORT, 0);
    }
    return true;
#else
    (void)with_shift;
    return false;
#endif
}

static inline VL_COMMON_UNUSED uint16_t vl_uinput_map_keysym_to_evdev(
    uint32_t keysym,
    uint16_t evdev_hint
) {
    if (evdev_hint >= 1u && evdev_hint <= 127u) {
        return evdev_hint;
    }
    switch (keysym) {
        case VL_KEY_BACKSPACE:    return VL_KEY_EVDEV_BACKSPACE;
        case VL_KEY_RETURN:
        case VL_KEY_LINEFEED:
        case '\r':
        case '\n':                return VL_KEY_EVDEV_ENTER;
        case VL_KEY_KP_ENTER:     return VL_KEY_EVDEV_KPENTER;
        case VL_KEY_TAB:
        case VL_KEY_ISO_LEFT_TAB:
        case VL_KEY_KP_TAB:
        case '\t':                return VL_KEY_EVDEV_TAB;
        case VL_KEY_ESCAPE:
        case 0x1Bu:               return VL_KEY_EVDEV_ESC;
        case VL_KEY_DELETE:       return VL_KEY_EVDEV_DELETE;
        case VL_KEY_HOME:         return VL_KEY_EVDEV_HOME;
        case VL_KEY_END:          return VL_KEY_EVDEV_END;
        case VL_KEY_LEFT:         return VL_KEY_EVDEV_LEFT;
        case VL_KEY_RIGHT:        return VL_KEY_EVDEV_RIGHT;
        case VL_KEY_UP:           return VL_KEY_EVDEV_UP;
        case VL_KEY_DOWN:         return VL_KEY_EVDEV_DOWN;
        case VL_KEY_PAGE_UP:      return VL_KEY_EVDEV_PAGEUP;
        case VL_KEY_PAGE_DOWN:    return VL_KEY_EVDEV_PAGEDOWN;
        default:                  return 0;
    }
}

static inline VL_COMMON_UNUSED void vl_uinput_close(vl_uinput_t *ui) {
    if (!ui) return;
#ifdef __linux__
    if (ui->initialized && ui->fd >= 0) {
        ioctl(ui->fd, UI_DEV_DESTROY);
        close(ui->fd);
    }
#endif
    vl_uinput_init(ui);
}

typedef enum {
    VL_UINPUT_ACT_NONE = 0,
    VL_UINPUT_ACT_OPENED = 1,
    VL_UINPUT_ACT_DEFERRED_CLOSE = 2,
    VL_UINPUT_ACT_CLOSED = 3
} vl_uinput_action_t;

/*
 * Reconciles /dev/uinput lifetime across engine instances/contexts:
 * opens strictly when any_wants_uinput is true (backend == VL_BS_UINPUT),
 * defers close while any synthetic echo is still in flight, and destroys/closes
 * the virtual device once no instance wants uinput and none are in flight.
 */
static inline VL_COMMON_UNUSED vl_uinput_action_t vl_uinput_reconcile(
    vl_uinput_t *ui,
    bool any_wants_uinput,
    bool any_inflight_uinput
) {
    if (!ui) return VL_UINPUT_ACT_NONE;
    if (any_wants_uinput) {
        bool was_init = ui->initialized;
        if (vl_uinput_ensure_open(ui) && !was_init) {
            return VL_UINPUT_ACT_OPENED;
        }
        return VL_UINPUT_ACT_NONE;
    }
    if (!ui->initialized) {
        return VL_UINPUT_ACT_NONE;
    }
    if (any_inflight_uinput) {
        return VL_UINPUT_ACT_DEFERRED_CLOSE;
    }
    vl_uinput_close(ui);
    return VL_UINPUT_ACT_CLOSED;
}

/* ==========================================================================
 * 4. Pure Direct-Commit Core State Machine
 * ========================================================================== */

typedef struct {
    void (*commit_text)(void *ctx, const char *utf8);
    void (*delete_and_commit)(void *ctx, int bs, const char *utf8, const char *prev_shadow);
} vl_direct_sink_t;

typedef struct {
    vielotus_session_t session;
    bool is_vni;
    int typing_lang;
    bool developer_mode;
    bool is_sensitive_field;
    vl_presentation_mode_t active_presentation_mode;
    vl_dev_code_state_t dev_code;
    char shadow[VL_SHADOW_MAX];
    char last_committed[VL_SHADOW_MAX];
    char rearm_committed[VL_SHADOW_MAX];
    char macro_last_committed[VL_SHADOW_MAX];
    char latin_raw_word[128];
    char latin_last_committed[128];
    int post_commit_state; /* 0 = idle, 1 = space committed, 2 = space deleted (BS2 or next key may rehydrate) */
    bool post_commit_rearm_eligible;
    bool post_commit_rearm_pending_idle_bs;
} vl_direct_core_t;

static inline VL_COMMON_UNUSED void vl_direct_core_clear_shadow(vl_direct_core_t *st) {
    if (st) st->shadow[0] = '\0';
}

static inline VL_COMMON_UNUSED void vl_direct_core_set_shadow(vl_direct_core_t *st, const char *utf8) {
    if (!st) return;
    vl_safe_strcpy(st->shadow, sizeof(st->shadow), utf8);
}

static inline VL_COMMON_UNUSED void vl_direct_core_clear_post_commit(vl_direct_core_t *st) {
    if (!st) return;
    st->last_committed[0] = '\0';
    st->rearm_committed[0] = '\0';
    st->macro_last_committed[0] = '\0';
    st->post_commit_state = 0;
    st->post_commit_rearm_eligible = false;
    st->post_commit_rearm_pending_idle_bs = false;
}

static inline VL_COMMON_UNUSED void vl_direct_core_arm_post_commit(vl_direct_core_t *st, const char *utf8) {
    if (!st) return;
    if (!utf8 || !*utf8) {
        vl_direct_core_clear_post_commit(st);
        return;
    }
    vl_safe_strcpy(st->last_committed, sizeof(st->last_committed), utf8);
    st->rearm_committed[0] = '\0';
    st->post_commit_state = 1;
    st->post_commit_rearm_eligible = false;
    st->post_commit_rearm_pending_idle_bs = false;
}

static inline VL_COMMON_UNUSED void vl_direct_core_init(vl_direct_core_t *st, vielotus_session_t session) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->session = session;
    st->typing_lang = VIELOTUS_LANG_VIETNAMESE;
    st->active_presentation_mode = VL_PRESENTATION_AUTOMATIC;
    vl_dev_code_reset(&st->dev_code);
}

static inline VL_COMMON_UNUSED void vl_direct_core_reset(vl_direct_core_t *st) {
    if (!st) return;
    if (st->session) {
        vielotus_reset_session(st->session);
    }
    vl_direct_core_clear_shadow(st);
    vl_direct_core_clear_post_commit(st);
    st->latin_raw_word[0] = '\0';
    st->latin_last_committed[0] = '\0';
    vl_dev_code_reset(&st->dev_code);
}

static inline VL_COMMON_UNUSED void vl_direct_core_replay_raw_keys(
    vl_direct_core_t *st,
    const char *raw_keys
) {
    if (!st || !st->session) return;
    vielotus_reset_session(st->session);
    for (size_t i = 0; raw_keys && raw_keys[i] != '\0'; i++) {
        vielotus_feed_char(st->session, (uint32_t)(unsigned char)raw_keys[i]);
    }
}

static inline VL_COMMON_UNUSED bool vl_direct_key_is_boundary_commit(uint32_t keysym) {
    return (keysym == VL_KEY_RETURN || keysym == VL_KEY_KP_ENTER ||
            keysym == VL_KEY_LINEFEED || keysym == '\r' || keysym == '\n' ||
            keysym == VL_KEY_TAB || keysym == VL_KEY_ISO_LEFT_TAB ||
            keysym == VL_KEY_KP_TAB || keysym == '\t');
}

static inline VL_COMMON_UNUSED bool vl_direct_key_is_navigation_reset(uint32_t keysym) {
    if ((keysym >= VL_KEY_HOME && keysym <= VL_KEY_INSERT) ||
        (keysym >= VL_KEY_KP_HOME && keysym <= VL_KEY_KP_DELETE)) {
        return true;
    }
    if (keysym == VL_KEY_DELETE || keysym == VL_KEY_ESCAPE || keysym == 0x1Bu) {
        return true;
    }
    return (keysym >= VL_KEY_F1 && keysym <= VL_KEY_F35);
}

/*
 * X11 Japanese & Korean hardware IME switch / conversion keysyms (0xFF21..0xFF3F):
 * Kanji, Muhenkan, Henkan_Mode, Romaji, Hiragana, Katakana, Hiragana_Katakana,
 * Zenkaku, Hankaku, Zenkaku_Hankaku, Eisu_Shift, Eisu_toggle, Hangul, Hangul_Hanja.
 */
static inline VL_COMMON_UNUSED bool vl_direct_key_is_ime_switch(uint32_t keysym) {
    return (keysym >= 0xFF21u && keysym <= 0xFF3Fu);
}

/* Standard X11 dead keys (0xFE50..0xFE6F: dead_grave, dead_acute, dead_circumflex, etc.). */
static inline VL_COMMON_UNUSED bool vl_direct_key_is_dead_key(uint32_t keysym) {
    return (keysym >= 0xFE50u && keysym <= 0xFE6Fu);
}

static inline VL_COMMON_UNUSED bool vl_direct_is_modifier_key(const vl_direct_core_t *st, uint32_t keysym) {
    if (!st) return false;
    if (st->is_vni) {
        return (keysym >= '0' && keysym <= '9');
    }
    char lower = vl_ascii_tolower((char)keysym);
    return (lower == 's' || lower == 'f' || lower == 'r' || lower == 'x' || lower == 'j' ||
            lower == 'w' || lower == 'a' || lower == 'e' || lower == 'o' || lower == 'd' || lower == 'z');
}

static inline VL_COMMON_UNUSED void vl_direct_core_commit_active_diff(
    vl_direct_core_t *st,
    const vl_direct_sink_t *sink,
    void *sink_ctx
) {
    if (!st || !st->session || !vielotus_is_composing(st->session)) {
        if (st && st->session && st->macro_last_committed[0] != '\0') {
            /* Disarm any pending 1-key macro undo inside C++ even when m_displayedLen == 0. */
            (void)vielotus_commit_word(st->session);
        }
        vl_direct_core_clear_shadow(st);
        return;
    }
    int32_t act = vielotus_commit_word(st->session);
    int32_t capi_bs = vielotus_get_last_backspaces(st->session);
    const char *final_txt = vielotus_get_last_text(st->session);
    if (act == VIELOTUS_ACTION_COMMIT && final_txt && st->shadow[0] != '\0') {
        char prev_shadow[VL_SHADOW_MAX];
        vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
        int prev_cp = (int)vl_utf8_codepoint_count(prev_shadow);
        int bs = 0;
        const char *ins = "";
        if (capi_bs > prev_cp) {
            bs = (int)capi_bs;
            ins = final_txt;
        } else {
            vl_compute_utf8_lcp_diff(prev_shadow, final_txt, &bs, &ins);
        }
        vl_direct_core_clear_shadow(st);
        if ((bs > 0 || (ins && *ins)) && sink) {
            if (bs > 0 && sink->delete_and_commit) {
                sink->delete_and_commit(sink_ctx, bs, ins ? ins : "", prev_shadow);
            } else if (ins && *ins && sink->commit_text) {
                sink->commit_text(sink_ctx, ins);
            }
        }
    } else {
        vl_direct_core_clear_shadow(st);
    }
}

/*
 * Process one key press through the pure direct-commit state machine.
 * Returns true if the key was consumed (output sent to `sink`), or false if the
 * caller should pass the physical key straight through.
 */
static inline VL_COMMON_UNUSED bool vl_direct_core_process_key(
    vl_direct_core_t *st,
    uint32_t keysym,
    uint32_t unicode_cp,
    bool has_shortcut_mod,
    const vl_direct_sink_t *sink,
    void *sink_ctx,
    bool force_commit_passthrough
) {
    if (!st || !st->session) {
        return false;
    }

    if (st->active_presentation_mode == VL_PRESENTATION_PASSTHROUGH) {
        vl_direct_core_reset(st);
        return false;
    }

    if (vl_is_modifier_or_lock_keysym(keysym)) {
        return false;
    }

    if (has_shortcut_mod) {
        vl_direct_core_commit_active_diff(st, sink, sink_ctx);
        vl_direct_core_clear_post_commit(st);
        return false;
    }

    if (st->is_sensitive_field) {
        vl_direct_core_reset(st);
        return false;
    }

    if (vl_direct_key_is_navigation_reset(keysym)) {
        vl_direct_core_reset(st);
        vielotus_append_context(st->session, "");
        return false;
    }

    if (vl_direct_key_is_boundary_commit(keysym)) {
        vl_direct_core_clear_post_commit(st);
        if (keysym == VL_KEY_RETURN || keysym == VL_KEY_KP_ENTER ||
            keysym == VL_KEY_LINEFEED || keysym == '\r' || keysym == '\n') {
            vl_dev_code_on_newline(&st->dev_code);
        }
        vl_direct_core_commit_active_diff(st, sink, sink_ctx);
        st->latin_raw_word[0] = '\0';
        st->latin_last_committed[0] = '\0';
        vielotus_append_context(st->session, "");
        return false;
    }

    if (vl_direct_key_is_ime_switch(keysym)) {
        vl_direct_core_clear_post_commit(st);
        vl_direct_core_commit_active_diff(st, sink, sink_ctx);
        st->latin_raw_word[0] = '\0';
        st->latin_last_committed[0] = '\0';
        vielotus_append_context(st->session, "");
        return false;
    }

    /* Non-Vietnamese Global Keyboard path (EN Auto-Fix, ES/PT/FR/DE/IT Auto-Accent,
     * ID Clean Mode) + 1-key BackSpace Undo routed through zero-underline pipeline. */
    if (st->typing_lang != VIELOTUS_LANG_VIETNAMESE) {
        vl_direct_core_clear_shadow(st);
        vl_direct_core_clear_post_commit(st);
        if (keysym == VL_KEY_BACKSPACE) {
            if (vielotus_has_latin_pending_undo(st->session)) {
                int32_t act = vielotus_feed_backspace(st->session);
                int32_t bs = vielotus_get_last_backspaces(st->session);
                const char *replacement = vielotus_get_last_text(st->session);
                char prev_latin[128];
                vl_safe_strcpy(prev_latin, sizeof(prev_latin), st->latin_last_committed);
                st->latin_last_committed[0] = '\0';
                st->latin_raw_word[0] = '\0';
                if (act == VIELOTUS_ACTION_REPLACE && bs > 0 && replacement && replacement[0] != '\0' &&
                    sink && sink->delete_and_commit) {
                    const char *match_shadow = (vl_utf8_codepoint_count(prev_latin) >= (size_t)bs) ? prev_latin : "";
                    sink->delete_and_commit(sink_ctx, (int)bs, replacement, match_shadow);
                    return true;
                }
                return false;
            }
            vielotus_feed_backspace(st->session);
            st->latin_last_committed[0] = '\0';
            size_t rlen = strlen(st->latin_raw_word);
            if (rlen > 0) {
                st->latin_raw_word[rlen - 1] = '\0';
            }
            return false;
        }

        uint32_t norm_kv = vl_normalize_numpad_keysym(keysym);
        st->latin_last_committed[0] = '\0';
        if (norm_kv >= 32u && norm_kv < 127u) {
            char prev_raw[128];
            vl_safe_strcpy(prev_raw, sizeof(prev_raw), st->latin_raw_word);
            if (prev_raw[0] == '\0') {
                const char *rt = vielotus_get_raw_text(st->session);
                if (rt && rt[0] != '\0') {
                    vl_safe_strcpy(prev_raw, sizeof(prev_raw), rt);
                }
            }
            int32_t capi_bs = 0;
            const char *capi_txt = NULL;
            int32_t act = vielotus_feed_char_ex(st->session, norm_kv, &capi_bs, &capi_txt);
            if (act == VIELOTUS_ACTION_COMMIT && capi_bs > 0 && capi_txt && capi_txt[0] != '\0') {
                char out_buf[256];
                snprintf(out_buf, sizeof(out_buf), "%s%c", capi_txt, (char)norm_kv);
                vl_safe_strcpy(st->latin_last_committed, sizeof(st->latin_last_committed), out_buf);
                st->latin_raw_word[0] = '\0';
                if (sink && sink->delete_and_commit) {
                    const char *match_shadow = (vl_utf8_codepoint_count(prev_raw) >= (size_t)capi_bs) ? prev_raw : "";
                    sink->delete_and_commit(sink_ctx, (int)capi_bs, out_buf, match_shadow);
                }
                return true;
            }
            if (norm_kv > 32u && (isalnum((unsigned char)norm_kv) || norm_kv == '\'' || norm_kv == '-')) {
                size_t rlen = strlen(st->latin_raw_word);
                if (rlen + 1 < sizeof(st->latin_raw_word)) {
                    st->latin_raw_word[rlen] = (char)norm_kv;
                    st->latin_raw_word[rlen + 1] = '\0';
                }
            } else {
                st->latin_raw_word[0] = '\0';
            }
            if (force_commit_passthrough && sink && sink->commit_text) {
                char single[2] = { (char)norm_kv, '\0' };
                sink->commit_text(sink_ctx, single);
                return true;
            }
            return false;
        }
        st->latin_raw_word[0] = '\0';
        return false;
    }

    /* Developer Mode inline (`...`) & fenced (```...```) code bypass FSM */
    if (st->developer_mode) {
        if (keysym == '`') {
            vl_direct_core_clear_post_commit(st);
            if (vielotus_is_composing(st->session)) {
                vl_direct_core_commit_active_diff(st, sink, sink_ctx);
            }
            vl_dev_code_on_backtick(&st->dev_code);
            vielotus_feed_char(st->session, '`');
            return false;
        }
        if (vl_dev_code_is_bypassing(&st->dev_code)) {
            vl_dev_code_on_non_backtick(&st->dev_code);
            return false;
        }
    }

    /* BackSpace during active word composition OR post-commit rehydration (Space -> BS -> BS / Space -> stray key -> BS -> BS) */
    if (keysym == VL_KEY_BACKSPACE) {
        bool was_composing = vielotus_is_composing(st->session);
        bool had_active_shadow = (st->shadow[0] != '\0');
        bool had_rearm_eligible = st->post_commit_rearm_eligible;
        bool had_rearm_pending_idle_bs = st->post_commit_rearm_pending_idle_bs;
        char saved_rearm[VL_SHADOW_MAX];
        vl_safe_strcpy(saved_rearm, sizeof(saved_rearm), st->rearm_committed);
        char saved_macro_committed[VL_SHADOW_MAX];
        vl_safe_strcpy(saved_macro_committed, sizeof(saved_macro_committed), st->macro_last_committed);
        int32_t act = vielotus_feed_backspace(st->session);
        const char *new_comp = vielotus_get_composing_text(st->session);

        if (act == VIELOTUS_ACTION_PASSTHROUGH) {
            vl_direct_core_clear_shadow(st);
            if (!was_composing && had_rearm_pending_idle_bs && saved_rearm[0] != '\0') {
                vl_direct_core_arm_post_commit(st, saved_rearm);
            } else if (!was_composing && st->post_commit_state == 1) {
                st->post_commit_state = 2;
            } else {
                vl_direct_core_clear_post_commit(st);
            }
            return false;
        }
        if (act == VIELOTUS_ACTION_RESET) {
            vl_direct_core_clear_shadow(st);
            vl_direct_core_clear_post_commit(st);
            return false;
        }

        /* Single-press Backspace immediately after Vietnamese macro expansion restores raw macro key */
        if (!had_active_shadow && (!new_comp || new_comp[0] == '\0')) {
            if (saved_macro_committed[0] != '\0') {
                int undo_bs = (int)vielotus_get_last_backspaces(st->session);
                const char *undo_ins = vielotus_get_last_text(st->session);
                vl_direct_core_clear_shadow(st);
                vl_direct_core_clear_post_commit(st);
                if (undo_bs > 0 && undo_ins && undo_ins[0] != '\0' && sink && sink->delete_and_commit) {
                    const char *match_shadow = (vl_utf8_codepoint_count(saved_macro_committed) >= (size_t)undo_bs)
                        ? saved_macro_committed
                        : "";
                    sink->delete_and_commit(sink_ctx, undo_bs, undo_ins, match_shadow);
                    return true;
                }
                return false;
            }
            if (st->last_committed[0] == '\0') {
                /* Never fall through and emit multi-char delete across a cleared boundary. */
                vl_direct_core_clear_shadow(st);
                vl_direct_core_clear_post_commit(st);
                return false;
            }
        }

        char prev_shadow[VL_SHADOW_MAX];
        if (st->shadow[0] != '\0') {
            vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
        } else if (!was_composing && st->last_committed[0] != '\0') {
            vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->last_committed);
        } else {
            prev_shadow[0] = '\0';
        }
        vl_direct_core_clear_post_commit(st);
        if (was_composing && had_rearm_eligible && saved_rearm[0] != '\0') {
            if (!new_comp || new_comp[0] == '\0') {
                vl_direct_core_arm_post_commit(st, saved_rearm);
            } else if (vl_utf8_codepoint_count(new_comp) <= 2 && !vl_has_non_ascii(new_comp)) {
                vl_safe_strcpy(st->rearm_committed, sizeof(st->rearm_committed), saved_rearm);
                st->post_commit_rearm_eligible = true;
            }
        }

        int bs = 0;
        const char *ins = "";
        if (prev_shadow[0] != '\0') {
            vl_compute_utf8_lcp_diff(prev_shadow, new_comp ? new_comp : "", &bs, &ins);
        } else {
            bs = (int)vielotus_get_last_backspaces(st->session);
            ins = vielotus_get_last_text(st->session);
            if (!ins) ins = "";
        }
        vl_direct_core_set_shadow(st, new_comp);

        /* Fast path: deleting exactly 1 char with empty replacement -> let native BS run */
        if (bs == 1 && (!ins || *ins == '\0') && !force_commit_passthrough) {
            return false;
        }
        if (bs == 0 && (!ins || *ins == '\0')) {
            return true;
        }
        if (sink) {
            if (bs > 0 && sink->delete_and_commit) {
                sink->delete_and_commit(sink_ctx, bs, ins ? ins : "", prev_shadow);
            } else if (ins && *ins && sink->commit_text) {
                sink->commit_text(sink_ctx, ins);
            }
        }
        return true;
    }

    /* Numpad digit/operator normalization (VNI Numpad digits emit literal '0'..'9') */
    bool is_numpad_digit = vl_is_numpad_digit_keysym(keysym);
    uint32_t norm_kv = vl_normalize_numpad_keysym(keysym);

    /* Non-ASCII XKB `vn` / VM-forwarded Unicode keysyms & combining marks (NFD -> NFC) */
    if (norm_kv >= 128u && !is_numpad_digit) {
        uint32_t cp_cand = unicode_cp;
        if (cp_cand == 0 && norm_kv >= 0x01000000u && norm_kv <= 0x0110FFFFu) {
            cp_cand = norm_kv - 0x01000000u;
        }
        char mapped_seq[16];
        if (vl_keysym_to_raw_seq(norm_kv, cp_cand, st->is_vni, mapped_seq, sizeof(mapped_seq))) {
            vl_direct_core_clear_post_commit(st);
            for (size_t i = 0; mapped_seq[i] != '\0'; i++) {
                uint32_t sub_kv = (uint32_t)(unsigned char)mapped_seq[i];
                bool sub_consumed = vl_direct_core_process_key(
                    st, sub_kv, sub_kv, false, sink, sink_ctx, true
                );
                if (!sub_consumed && sink && sink->commit_text) {
                    char single[2] = { mapped_seq[i], '\0' };
                    sink->commit_text(sink_ctx, single);
                }
            }
            return true;
        }
    }

    /* Translate normalized keyval to Unicode scalar */
    uint32_t ch = (norm_kv >= 0x20u && norm_kv < 0x7Fu) ? norm_kv : unicode_cp;
    if (ch == 0 && norm_kv >= 0x01000000u && norm_kv <= 0x0110FFFFu) {
        ch = norm_kv - 0x01000000u;
    }
    if (ch == 0 || ch < 0x20u || ch == 0x7Fu) {
        if (vl_direct_key_is_dead_key(keysym) || keysym == VL_KEY_MULTI_KEY) {
            vl_direct_core_clear_post_commit(st);
            vl_direct_core_commit_active_diff(st, sink, sink_ctx);
            return false;
        }
        vl_direct_core_reset(st);
        return false;
    }

    /* Preserve post-commit snapshot for Space+BS+char reopen or Space+stray-key+BS+BS re-arm */
    int prev_post_state = st->post_commit_state;
    char prev_post_word[VL_SHADOW_MAX];
    vl_safe_strcpy(prev_post_word, sizeof(prev_post_word), st->last_committed);
    bool had_rearm_eligible = st->post_commit_rearm_eligible;
    char prev_rearm_word[VL_SHADOW_MAX];
    vl_safe_strcpy(prev_rearm_word, sizeof(prev_rearm_word), st->rearm_committed);

    /* Any non-BackSpace printable key disarms post-commit BackSpace rehydration */
    vl_direct_core_clear_post_commit(st);
    if (st->developer_mode) {
        vl_dev_code_on_non_backtick(&st->dev_code);
    }

    char typed_utf8[8];
    size_t typed_len = vl_encode_utf8_cp(ch, typed_utf8);
    if (typed_len == 0) {
        return false;
    }

    /* VNI Numpad digit: commit current word and emit literal digit */
    if (st->is_vni && is_numpad_digit) {
        if (vielotus_is_composing(st->session)) {
            int32_t c_act = vielotus_commit_word(st->session);
            const char *final_txt = vielotus_get_last_text(st->session);
            char prev_shadow[VL_SHADOW_MAX];
            vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
            int bs = 0;
            const char *ins = "";
            if (c_act == VIELOTUS_ACTION_COMMIT && final_txt && prev_shadow[0] != '\0') {
                vl_compute_utf8_lcp_diff(prev_shadow, final_txt, &bs, &ins);
            }
            vl_direct_core_clear_shadow(st);
            if ((bs > 0 || (ins && *ins)) && sink) {
                char combined[VL_SHADOW_MAX + 16];
                snprintf(combined, sizeof(combined), "%s%s", ins ? ins : "", typed_utf8);
                if (bs > 0 && sink->delete_and_commit) {
                    sink->delete_and_commit(sink_ctx, bs, combined, prev_shadow);
                } else if (sink->commit_text) {
                    sink->commit_text(sink_ctx, combined);
                }
                return true;
            }
        } else {
            vl_direct_core_clear_shadow(st);
        }
        if (force_commit_passthrough && sink && sink->commit_text) {
            sink->commit_text(sink_ctx, typed_utf8);
            return true;
        }
        return false;
    }

    /* Prevent runaway composition buffers (>48 bytes) */
    if (vielotus_is_composing(st->session)) {
        const char *raw_check = vielotus_get_raw_text(st->session);
        const char *comp_check = vielotus_get_composing_text(st->session);
        if ((raw_check && strlen(raw_check) >= 48) ||
            (comp_check && strlen(comp_check) >= 48)) {
            vl_direct_core_commit_active_diff(st, sink, sink_ctx);
        }
    }

    /* Telex post-coda invalid tone replacement (e.g. `t/c/p/h` + `f/r/x` then `s/j`) */
    if (!st->is_vni && vielotus_is_composing(st->session) && ch < 0x80u) {
        char lower_key = vl_ascii_tolower((char)ch);
        uint8_t key_tone = vl_telex_tone_for_key(lower_key);
        const char *raw_before = vielotus_get_raw_text(st->session);
        const char *comp_before = vielotus_get_composing_text(st->session);
        if ((key_tone == 2 || key_tone == 5) && raw_before && comp_before && vl_has_non_ascii(comp_before)) {
            size_t rlen = strlen(raw_before);
            size_t clen = strlen(comp_before);
            uint8_t active_tone = vl_active_tone_of_utf8(comp_before);
            if (active_tone == 0 && rlen >= 3 && clen >= 3 && rlen < 512) {
                char last_r = vl_ascii_tolower(raw_before[rlen - 1]);
                char prev_c = vl_ascii_tolower(comp_before[clen - 2]);
                if ((last_r == 'f' || last_r == 'r' || last_r == 'x') &&
                    vl_ascii_tolower(comp_before[clen - 1]) == last_r &&
                    (prev_c == 't' || prev_c == 'c' || prev_c == 'p' || prev_c == 'h')) {
                    char prev_shadow[VL_SHADOW_MAX];
                    vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
                    char fixed_raw[512];
                    memcpy(fixed_raw, raw_before, rlen);
                    fixed_raw[rlen - 1] = (char)ch;
                    fixed_raw[rlen] = '\0';
                    vl_direct_core_replay_raw_keys(st, fixed_raw);
                    const char *new_comp = vielotus_get_composing_text(st->session);
                    int bs = 0;
                    const char *ins = "";
                    vl_compute_utf8_lcp_diff(prev_shadow, new_comp ? new_comp : "", &bs, &ins);
                    vl_direct_core_set_shadow(st, new_comp);
                    if (sink) {
                        if (bs > 0 && sink->delete_and_commit) {
                            sink->delete_and_commit(sink_ctx, bs, ins ? ins : "", prev_shadow);
                        } else if (ins && *ins && sink->commit_text) {
                            sink->commit_text(sink_ctx, ins);
                        }
                    }
                    return true;
                }
            }
        }
    }

    int32_t capi_bs = 0;
    const char *capi_txt = NULL;
    int32_t act = vielotus_feed_char_ex(st->session, ch, &capi_bs, &capi_txt);

    /* Telex vowel-tone swap edge case (e.g. `u` + tone + `oo`, `i/y` + tone + `ee`) */
    if (!st->is_vni && vielotus_is_composing(st->session) && ch < 0x80u) {
        char lower_key = vl_ascii_tolower((char)ch);
        if (lower_key == 'a' || lower_key == 'e' || lower_key == 'o') {
            const char *raw_after = vielotus_get_raw_text(st->session);
            const char *comp_after = vielotus_get_composing_text(st->session);
            if (raw_after && comp_after) {
                size_t rlen = strlen(raw_after);
                size_t clen = strlen(comp_after);
                if (rlen >= 3 && rlen < 512 && clen >= 2 &&
                    vl_ascii_tolower(raw_after[rlen - 1]) == lower_key &&
                    vl_ascii_tolower(raw_after[rlen - 3]) == lower_key &&
                    vl_ascii_tolower(comp_after[clen - 1]) == lower_key) {
                    uint8_t mid_tone = vl_telex_tone_for_key(vl_ascii_tolower(raw_after[rlen - 2]));
                    bool allow_swap = (mid_tone == 5) ||
                        (mid_tone > 0 && lower_key == 'e' && rlen >= 4 &&
                         (vl_ascii_tolower(raw_after[rlen - 4]) == 'i' || vl_ascii_tolower(raw_after[rlen - 4]) == 'y') &&
                         vl_ascii_tolower(raw_after[0]) != 'p') ||
                        (mid_tone > 0 && lower_key == 'o' && rlen >= 4 &&
                         vl_ascii_tolower(raw_after[rlen - 4]) == 'u');
                    if (allow_swap && vl_active_tone_of_utf8(comp_after) == mid_tone) {
                        char swapped_raw[512];
                        memcpy(swapped_raw, raw_after, rlen + 1);
                        char tmp = swapped_raw[rlen - 2];
                        swapped_raw[rlen - 2] = swapped_raw[rlen - 1];
                        swapped_raw[rlen - 1] = tmp;
                        vl_direct_core_replay_raw_keys(st, swapped_raw);
                        act = VIELOTUS_ACTION_REPLACE;
                    }
                }
            }
        }
    }

    if (act == VIELOTUS_ACTION_PASSTHROUGH || act == VIELOTUS_ACTION_RESET) {
        vl_direct_core_clear_shadow(st);
        if (act == VIELOTUS_ACTION_PASSTHROUGH && prev_post_state == 1 && prev_post_word[0] != '\0' &&
            st->is_vni && !is_numpad_digit && ch >= '0' && ch <= '9') {
            vl_safe_strcpy(st->rearm_committed, sizeof(st->rearm_committed), prev_post_word);
            st->post_commit_rearm_pending_idle_bs = true;
        }
        return false;
    }

    if (act == VIELOTUS_ACTION_CONSUMED) {
        const char *new_comp = vielotus_get_composing_text(st->session);
        if (new_comp) {
            char prev_shadow[VL_SHADOW_MAX];
            vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
            if (prev_shadow[0] == '\0' && prev_post_state == 2 && prev_post_word[0] != '\0') {
                vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), prev_post_word);
            }
            int bs = 0;
            const char *ins = "";
            if (prev_shadow[0] != '\0') {
                vl_compute_utf8_lcp_diff(prev_shadow, new_comp, &bs, &ins);
            } else {
                bs = capi_bs > 0 ? (int)capi_bs : 0;
                ins = capi_txt ? capi_txt : new_comp;
            }
            vl_direct_core_set_shadow(st, new_comp);
            if (!vl_has_non_ascii(new_comp) && vl_utf8_codepoint_count(new_comp) <= 2) {
                if (prev_post_state == 1 && prev_post_word[0] != '\0') {
                    vl_safe_strcpy(st->rearm_committed, sizeof(st->rearm_committed), prev_post_word);
                    st->post_commit_rearm_eligible = true;
                } else if (had_rearm_eligible && prev_rearm_word[0] != '\0') {
                    vl_safe_strcpy(st->rearm_committed, sizeof(st->rearm_committed), prev_rearm_word);
                    st->post_commit_rearm_eligible = true;
                }
            }
            if (sink) {
                if (bs > 0 && sink->delete_and_commit) {
                    sink->delete_and_commit(sink_ctx, bs, ins ? ins : "", prev_shadow);
                } else if (ins && *ins && sink->commit_text) {
                    sink->commit_text(sink_ctx, ins);
                }
            }
        }
        return true;
    }

    if (act == VIELOTUS_ACTION_REPLACE) {
        const char *new_comp = vielotus_get_composing_text(st->session);
        char prev_shadow[VL_SHADOW_MAX];
        vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
        if (prev_shadow[0] == '\0' && prev_post_state == 2 && prev_post_word[0] != '\0') {
            vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), prev_post_word);
        }
        int bs = 0;
        const char *ins = "";

        if (prev_shadow[0] != '\0' && new_comp != NULL) {
            vl_compute_utf8_lcp_diff(prev_shadow, new_comp, &bs, &ins);
        } else {
            bs = capi_bs > 0 ? (int)capi_bs : 0;
            ins = capi_txt ? capi_txt : "";
        }
        vl_direct_core_set_shadow(st, new_comp);
        if (new_comp && new_comp[0] != '\0' && !vl_has_non_ascii(new_comp) && vl_utf8_codepoint_count(new_comp) <= 2) {
            if (prev_post_state == 1 && prev_post_word[0] != '\0') {
                vl_safe_strcpy(st->rearm_committed, sizeof(st->rearm_committed), prev_post_word);
                st->post_commit_rearm_eligible = true;
            } else if (had_rearm_eligible && prev_rearm_word[0] != '\0') {
                vl_safe_strcpy(st->rearm_committed, sizeof(st->rearm_committed), prev_rearm_word);
                st->post_commit_rearm_eligible = true;
            }
        }

        /* Fast zero-IPC path: single unchanged ASCII char appended with 0 backspaces */
        if (bs == 0 && ins && strcmp(ins, typed_utf8) == 0 && !force_commit_passthrough) {
            return false;
        }
        if (bs == 0) {
            if (ins && *ins && sink && sink->commit_text) {
                sink->commit_text(sink_ctx, ins);
            }
            return true;
        }
        if (sink && sink->delete_and_commit) {
            sink->delete_and_commit(sink_ctx, bs, ins ? ins : "", prev_shadow);
        }
        return true;
    }

    if (act == VIELOTUS_ACTION_COMMIT) {
        const char *final_txt = capi_txt ? capi_txt : vielotus_get_last_text(st->session);
        bool is_override = vielotus_get_last_is_override(st->session);
        char prev_shadow[VL_SHADOW_MAX];
        vl_safe_strcpy(prev_shadow, sizeof(prev_shadow), st->shadow);
        int prev_cp = (int)vl_utf8_codepoint_count(prev_shadow);
        int bs = 0;
        const char *ins = "";

        if (final_txt && prev_shadow[0] != '\0') {
            if (capi_bs > prev_cp) {
                /* Multi-word collocation rewrite extending before active shadow */
                bs = (int)capi_bs;
                ins = final_txt;
            } else {
                vl_compute_utf8_lcp_diff(prev_shadow, final_txt, &bs, &ins);
            }
        } else if (final_txt && capi_bs > 0) {
            bs = (int)capi_bs;
            ins = final_txt;
        }
        vl_direct_core_clear_shadow(st);

        if (ch == ' ' && !is_override && final_txt && *final_txt) {
            vl_direct_core_arm_post_commit(st, final_txt);
        } else if (is_override && final_txt && *final_txt && ch >= 0x20u && ch != 0x7Fu) {
            /* Remember override commit tail so Tier-1 surrounding match can verify 1-key macro undo */
            snprintf(st->macro_last_committed, sizeof(st->macro_last_committed), "%s%s", final_txt, typed_utf8);
        }

        if (bs == 0 && (!ins || *ins == '\0')) {
            return false;
        }

        char combined[VL_SHADOW_MAX + 16];
        snprintf(combined, sizeof(combined), "%s%s", ins ? ins : "", typed_utf8);
        if (sink) {
            if (bs > 0 && sink->delete_and_commit) {
                sink->delete_and_commit(sink_ctx, bs, combined, prev_shadow);
            } else if (sink->commit_text) {
                sink->commit_text(sink_ctx, combined);
            }
        }
        return true;
    }

    return false;
}

/* ==========================================================================
 * 5. Clean Client Surrounding-Text Snapshot (vl_sur_cache_t)
 *    Immune to libibus selection_anchor_pos desync during fast editing.
 * ========================================================================== */

typedef struct {
    char *text;
    uint32_t cursor_pos;
    uint32_t anchor_pos;
    uint64_t seq;
    bool valid;
} vl_sur_cache_t;

static inline VL_COMMON_UNUSED void vl_sur_cache_clear(vl_sur_cache_t *sc) {
    if (!sc) return;
    free(sc->text);
    sc->text = NULL;
    sc->cursor_pos = 0;
    sc->anchor_pos = 0;
    sc->valid = false;
}

static inline VL_COMMON_UNUSED void vl_sur_cache_set(
    vl_sur_cache_t *sc,
    const char *text,
    uint32_t cursor_pos,
    uint32_t anchor_pos
) {
    if (!sc) return;
    free(sc->text);
    sc->text = vl_strdup_safe(text ? text : "");
    sc->cursor_pos = cursor_pos;
    sc->anchor_pos = anchor_pos;
    sc->seq++;
    sc->valid = (sc->text != NULL);
}

/* ==========================================================================
 * 6. Surrounding-Text Cursor-Jump, Transient-Sink & Autocomplete Guard
 * ========================================================================== */

typedef struct {
    char *last_text;
    char *last_suffix;
    uint32_t last_cursor;
    uint32_t last_anchor;
    bool has_last;
    bool client_echo_verified;
    bool transient_sink;
    bool last_echo_matched;
    bool autocomplete_suspected;
    bool expect_updates;
    int64_t last_key_time_us;
} vl_sur_guard_t;

static inline VL_COMMON_UNUSED void vl_sur_guard_clear(vl_sur_guard_t *sg) {
    if (!sg) return;
    free(sg->last_text);
    sg->last_text = NULL;
    free(sg->last_suffix);
    sg->last_suffix = NULL;
    sg->last_cursor = 0;
    sg->last_anchor = 0;
    sg->has_last = false;
    sg->client_echo_verified = false;
    sg->transient_sink = false;
    sg->last_echo_matched = false;
    sg->autocomplete_suspected = false;
    sg->expect_updates = false;
    sg->last_key_time_us = 0;
}

static inline VL_COMMON_UNUSED bool vl_surrounding_matches_post_commit(
    const vl_direct_core_t *st,
    const char *sur_str,
    uint32_t cursor_pos
) {
    if (!st || !sur_str || st->last_committed[0] == '\0') {
        return false;
    }
    size_t word_len = vl_utf8_codepoint_count(st->last_committed);
    if (word_len == 0) return false;
    if (st->post_commit_state == 2) {
        return vl_surrounding_matches_tail(sur_str, cursor_pos, st->last_committed, (int)word_len);
    }
    if (st->post_commit_state == 1) {
        if ((size_t)cursor_pos < word_len + 1) return false;
        size_t sur_len = vl_utf8_codepoint_count(sur_str);
        if ((size_t)cursor_pos > sur_len) return false;
        const char *sp_ptr = vl_utf8_offset_ptr(sur_str, (size_t)(cursor_pos - 1));
        if (vl_utf8_decode_cp(sp_ptr, NULL) != ' ') return false;
        return vl_surrounding_matches_tail(sur_str, cursor_pos - 1, st->last_committed, (int)word_len);
    }
    return false;
}

static inline VL_COMMON_UNUSED bool vl_sur_guard_on_update(
    vl_sur_guard_t *sg,
    vl_direct_core_t *st,
    const char *new_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    bool pending_in_flight,
    int64_t now_us
) {
    if (!sg || !st) return false;
    const char *txt = new_str ? new_str : "";
    bool same_text = sg->has_last && sg->last_text && (strcmp(txt, sg->last_text) == 0);
    bool cursor_moved = same_text && (cursor_pos != sg->last_cursor || anchor_pos != sg->last_anchor);
    uint32_t sel_start = cursor_pos < anchor_pos ? cursor_pos : anchor_pos;
    const char *new_suffix = vl_extract_suffix_after_cursor(txt, sel_start);

    if (sg->transient_sink) {
        sg->client_echo_verified = false;
        sg->autocomplete_suspected = false;
        sg->last_echo_matched = false;
        sg->expect_updates = false;
        if (!same_text || !sg->last_text) {
            free(sg->last_text);
            sg->last_text = vl_strdup_safe(txt);
        }
        if (!sg->last_suffix || strcmp(sg->last_suffix, new_suffix) != 0) {
            free(sg->last_suffix);
            sg->last_suffix = vl_strdup_safe(new_suffix);
        }
        sg->last_cursor = cursor_pos;
        sg->last_anchor = anchor_pos;
        sg->has_last = true;
        return false;
    }

    bool has_active = (st->shadow[0] != '\0') || (st->post_commit_state != 0) ||
                      (st->session && vielotus_is_composing(st->session));

    bool matches_shadow = false;
    size_t sha_len = 0;
    if (st->shadow[0] != '\0') {
        sha_len = vl_utf8_codepoint_count(st->shadow);
        matches_shadow = (sha_len > 0) &&
                         vl_surrounding_matches_tail(txt, sel_start, st->shadow, (int)sha_len);
    }
    bool matches_post = (st->post_commit_state != 0 && cursor_pos == anchor_pos) &&
                        vl_surrounding_matches_post_commit(st, txt, cursor_pos);

    bool wiped_to_empty = (txt[0] == '\0' && cursor_pos == 0 && anchor_pos == 0);
    bool recent_key = (sg->last_key_time_us > 0 && now_us >= sg->last_key_time_us &&
                       (now_us - sg->last_key_time_us) <= VL_TRANSIENT_SINK_WIPE_WINDOW_US);
    if (!pending_in_flight && wiped_to_empty && recent_key &&
        sg->has_last && sg->last_text && sg->last_text[0] != '\0' &&
        sg->last_cursor == sg->last_anchor &&
        sha_len > 0 && sg->last_echo_matched) {
        size_t prev_cp = vl_utf8_codepoint_count(sg->last_text);
        if (prev_cp > 0 && (size_t)sg->last_cursor == prev_cp && prev_cp <= sha_len) {
            sg->transient_sink = true;
            sg->client_echo_verified = false;
            sg->autocomplete_suspected = false;
            sg->last_echo_matched = false;
            sg->expect_updates = false;
            free(sg->last_text);
            sg->last_text = vl_strdup_safe("");
            free(sg->last_suffix);
            sg->last_suffix = vl_strdup_safe("");
            sg->last_cursor = 0;
            sg->last_anchor = 0;
            sg->has_last = true;
            return false;
        }
    }

    if (matches_shadow || matches_post) {
        sg->client_echo_verified = true;
    }

    bool suffix_changed = sg->has_last && (!sg->last_suffix || strcmp(new_suffix, sg->last_suffix) != 0);
    if (cursor_pos != anchor_pos) {
        sg->autocomplete_suspected = matches_shadow;
    } else if (new_suffix[0] == '\0') {
        sg->autocomplete_suspected = false;
    } else if (matches_shadow && vl_utf8_suffix_looks_like_autocomplete(new_suffix)) {
        if (suffix_changed || (!sg->has_last && (size_t)cursor_pos == sha_len)) {
            sg->autocomplete_suspected = true;
        }
    } else if (!matches_shadow && !pending_in_flight) {
        sg->autocomplete_suspected = false;
    }

    bool did_reset = false;
    if (!pending_in_flight && has_active && sg->client_echo_verified) {
        if (cursor_pos != anchor_pos) {
            if (!matches_shadow) {
                vl_direct_core_reset(st);
                sg->expect_updates = false;
                did_reset = true;
            } else {
                sg->expect_updates = false;
            }
        } else if (cursor_moved) {
            if (sg->expect_updates && (matches_shadow || matches_post)) {
                sg->expect_updates = false;
            } else {
                vl_direct_core_reset(st);
                sg->expect_updates = false;
                did_reset = true;
            }
        } else if (!same_text) {
            if (matches_shadow || matches_post) {
                sg->expect_updates = false;
            } else if (!sg->expect_updates) {
                vl_direct_core_reset(st);
                did_reset = true;
            }
        }
    } else if (matches_shadow || matches_post) {
        sg->expect_updates = false;
    }

    if (did_reset) {
        sg->last_echo_matched = false;
    } else if (matches_shadow) {
        sg->last_echo_matched = true;
    } else if (!same_text || !sg->has_last) {
        sg->last_echo_matched = false;
    }

    if (!same_text || !sg->last_text) {
        free(sg->last_text);
        sg->last_text = vl_strdup_safe(txt);
    }
    if (!sg->last_suffix || strcmp(sg->last_suffix, new_suffix) != 0) {
        free(sg->last_suffix);
        sg->last_suffix = vl_strdup_safe(new_suffix);
    }
    sg->last_cursor = cursor_pos;
    sg->last_anchor = anchor_pos;
    sg->has_last = true;
    return did_reset;
}

static inline VL_COMMON_UNUSED bool vl_sur_guard_needs_space_clear(
    const vl_sur_guard_t *sg,
    const char *sur_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    const char *match_shadow,
    int bs
) {
    if (!sg || !sur_str || !match_shadow || bs <= 0) {
        return false;
    }
    if (cursor_pos != anchor_pos) {
        uint32_t sel_start = cursor_pos < anchor_pos ? cursor_pos : anchor_pos;
        return vl_surrounding_matches_tail(sur_str, sel_start, match_shadow, bs);
    }
    const char *cur_suffix = vl_extract_suffix_after_cursor(sur_str, cursor_pos);
    if (cur_suffix[0] == '\0') return false;
    if (!vl_utf8_suffix_looks_like_autocomplete(cur_suffix)) return false;
    if (sg->autocomplete_suspected) return true;
    if (!sg->has_last &&
        (size_t)cursor_pos == vl_utf8_codepoint_count(match_shadow) &&
        vl_surrounding_matches_tail(sur_str, cursor_pos, match_shadow, bs)) {
        return true;
    }
    if (sg->has_last && (!sg->last_suffix || strcmp(cur_suffix, sg->last_suffix) != 0) &&
        vl_surrounding_matches_tail(sur_str, cursor_pos, match_shadow, bs)) {
        return true;
    }
    return false;
}

static inline VL_COMMON_UNUSED bool vl_sur_guard_before_key(
    vl_sur_guard_t *sg,
    vl_direct_core_t *st,
    uint32_t keysym,
    const char *sur_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    int64_t now_us
) {
    if (!sg || !st || !sg->has_last || !sg->client_echo_verified || sg->transient_sink || !sur_str) {
        return false;
    }
    bool settled = !sg->expect_updates ||
                   (sg->last_key_time_us > 0 &&
                    (now_us - sg->last_key_time_us) >= VL_SURROUNDING_SYNC_GRACE_US);
    uint32_t sel_start = cursor_pos < anchor_pos ? cursor_pos : anchor_pos;

    if (st->shadow[0] != '\0') {
        size_t sha_len = vl_utf8_codepoint_count(st->shadow);
        bool matches = (sha_len > 0) &&
                       vl_surrounding_matches_tail(sur_str, sel_start, st->shadow, (int)sha_len);
        if (cursor_pos != anchor_pos && !matches) {
            vl_direct_core_reset(st);
            sg->expect_updates = false;
            return true;
        }
        if (settled && !matches) {
            vl_direct_core_reset(st);
            sg->expect_updates = false;
            return true;
        }
    } else if (st->post_commit_state != 0 && (keysym == VL_KEY_BACKSPACE || st->post_commit_state == 2)) {
        if (cursor_pos != anchor_pos) {
            vl_direct_core_reset(st);
            sg->expect_updates = false;
            return true;
        }
        if (settled && !vl_surrounding_matches_post_commit(st, sur_str, cursor_pos)) {
            vl_direct_core_reset(st);
            sg->expect_updates = false;
            return true;
        }
    }
    return false;
}

/* ==========================================================================
 * 7. Closed-Loop Delivery Verification (Tier-1 Probe & Tier-2 Adaptive Verifier)
 * ========================================================================== */

static inline VL_COMMON_UNUSED size_t vl_format_partial_broken(
    const char *prev_shadow,
    int drop_prev_tail_cp,
    const char *inserted,
    int trim_inserted_tail_cp,
    char *out,
    size_t cap
) {
    if (!prev_shadow || !inserted || !out || cap == 0 ||
        drop_prev_tail_cp < 0 || trim_inserted_tail_cp < 0) {
        if (out && cap > 0) out[0] = '\0';
        return 0;
    }
    size_t prev_cp = vl_utf8_codepoint_count(prev_shadow);
    size_t ins_cp = vl_utf8_codepoint_count(inserted);
    if ((size_t)drop_prev_tail_cp > prev_cp || (size_t)trim_inserted_tail_cp > ins_cp) {
        out[0] = '\0';
        return 0;
    }
    size_t keep_prev_cp = prev_cp - (size_t)drop_prev_tail_cp;
    size_t keep_ins_cp = ins_cp - (size_t)trim_inserted_tail_cp;
    const char *prev_end = vl_utf8_offset_ptr(prev_shadow, keep_prev_cp);
    const char *ins_end = vl_utf8_offset_ptr(inserted, keep_ins_cp);
    size_t prev_bytes = (size_t)(prev_end - prev_shadow);
    size_t ins_bytes = (size_t)(ins_end - inserted);
    if (prev_bytes + ins_bytes >= cap) {
        out[0] = '\0';
        return 0;
    }
    if (prev_bytes > 0) memcpy(out, prev_shadow, prev_bytes);
    if (ins_bytes > 0) memcpy(out + prev_bytes, inserted, ins_bytes);
    out[prev_bytes + ins_bytes] = '\0';
    return keep_prev_cp + keep_ins_cp;
}

typedef struct {
    bool failed;
    bool probe_pending;
    int orig_bs;
    int heal_bs;
    char prev_shadow[VL_SHADOW_MAX];
    char inserted[VL_SHADOW_MAX];
    char expected[VL_SHADOW_MAX];
    char broken_concat[VL_SHADOW_MAX * 2];
    int64_t probe_time_us;
    uint64_t armed_sur_seq;
} vl_tier1_probe_t;

static inline VL_COMMON_UNUSED void vl_tier1_probe_clear(vl_tier1_probe_t *tp) {
    if (!tp) return;
    tp->failed = false;
    tp->probe_pending = false;
    tp->orig_bs = 0;
    tp->heal_bs = 0;
    tp->prev_shadow[0] = '\0';
    tp->inserted[0] = '\0';
    tp->expected[0] = '\0';
    tp->broken_concat[0] = '\0';
    tp->probe_time_us = 0;
    tp->armed_sur_seq = 0;
}

static inline VL_COMMON_UNUSED void vl_tier1_probe_arm(
    vl_tier1_probe_t *tp,
    const char *prev_shadow,
    int orig_bs,
    const char *inserted_utf8,
    const char *expected_shadow,
    int64_t now_us,
    uint64_t sur_seq
) {
    if (!tp) return;
    if (!expected_shadow || !*expected_shadow) {
        tp->probe_pending = false;
        return;
    }
    tp->probe_pending = true;
    tp->orig_bs = orig_bs;
    tp->heal_bs = 0;
    vl_safe_strcpy(tp->prev_shadow, sizeof(tp->prev_shadow), prev_shadow);
    vl_safe_strcpy(tp->inserted, sizeof(tp->inserted), inserted_utf8);
    vl_safe_strcpy(tp->expected, sizeof(tp->expected), expected_shadow);
    if (prev_shadow && *prev_shadow && inserted_utf8 && *inserted_utf8) {
        snprintf(tp->broken_concat, sizeof(tp->broken_concat), "%s%s", prev_shadow, inserted_utf8);
    } else {
        tp->broken_concat[0] = '\0';
    }
    tp->probe_time_us = now_us;
    tp->armed_sur_seq = sur_seq;
}

static inline VL_COMMON_UNUSED bool vl_tier1_probe_observe(
    vl_tier1_probe_t *tp,
    const char *sur_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    int64_t now_us,
    uint64_t sur_seq,
    bool *out_needs_heal
) {
    if (out_needs_heal) *out_needs_heal = false;
    if (!tp || !tp->probe_pending) return false;
    if (sur_seq <= tp->armed_sur_seq) return false;
    if (tp->probe_time_us > 0 && now_us > tp->probe_time_us &&
        (now_us - tp->probe_time_us) > VL_TIER1_PROBE_TTL_US) {
        tp->probe_pending = false;
        return false;
    }
    if (!sur_str) return false;

    size_t exp_len = vl_utf8_codepoint_count(tp->expected);
    if (exp_len > 0 && cursor_pos == anchor_pos &&
        vl_surrounding_matches_tail(sur_str, cursor_pos, tp->expected, (int)exp_len)) {
        tp->probe_pending = false;
        return false;
    }
    uint32_t sel_start = cursor_pos < anchor_pos ? cursor_pos : anchor_pos;
    size_t ins_cp = vl_utf8_codepoint_count(tp->inserted);
    if (tp->broken_concat[0] != '\0') {
        size_t brk_len = vl_utf8_codepoint_count(tp->broken_concat);
        if (brk_len > 0 &&
            vl_surrounding_matches_tail(sur_str, sel_start, tp->broken_concat, (int)brk_len)) {
            tp->failed = true;
            tp->probe_pending = false;
            tp->heal_bs = tp->orig_bs + (int)ins_cp;
            if (out_needs_heal) {
                *out_needs_heal = (tp->orig_bs > 0 && tp->inserted[0] != '\0');
            }
            return true;
        }
        if (brk_len > 0) {
            for (uint32_t trail = 1; trail <= 4 && trail < sel_start; trail++) {
                if (vl_surrounding_matches_tail(sur_str, sel_start - trail, tp->broken_concat, (int)brk_len)) {
                    tp->failed = true;
                    tp->probe_pending = false;
                    return true;
                }
            }
        }
    }
    /* Detect short / partial deletion (1 <= d < orig_bs, e.g. UTF-8 byte-vs-char
     * mismatch in text-input-v3 or Electron clients) when inserted text already landed.
     * Healthy 2-step delete->commit clients never match because LCP guarantees the first
     * codepoint of `inserted` differs from the deleted tail of `prev_shadow`. */
    if (tp->prev_shadow[0] != '\0' && tp->inserted[0] != '\0' &&
        tp->orig_bs > 1 && tp->orig_bs <= 32 && ins_cp > 0) {
        size_t prev_cp = vl_utf8_codepoint_count(tp->prev_shadow);
        if (prev_cp >= (size_t)tp->orig_bs) {
            char partial[VL_SHADOW_MAX * 2];
            for (int d = 1; d < tp->orig_bs; d++) {
                size_t partial_cp = vl_format_partial_broken(
                    tp->prev_shadow, d, tp->inserted, 0, partial, sizeof(partial)
                );
                if (partial_cp == 0) continue;
                if (vl_surrounding_matches_tail(sur_str, sel_start, partial, (int)partial_cp)) {
                    tp->failed = true;
                    tp->probe_pending = false;
                    tp->heal_bs = (tp->orig_bs - d) + (int)ins_cp;
                    if (out_needs_heal) {
                        *out_needs_heal = (tp->heal_bs > 0);
                    }
                    return true;
                }
                for (uint32_t trail = 1; trail <= 4 && trail < sel_start; trail++) {
                    if (vl_surrounding_matches_tail(sur_str, sel_start - trail, partial, (int)partial_cp)) {
                        tp->failed = true;
                        tp->probe_pending = false;
                        return true;
                    }
                }
            }
        }
    }
    if (cursor_pos != anchor_pos && exp_len > 0) {
        if (vl_surrounding_matches_tail(sur_str, sel_start, tp->expected, (int)exp_len)) {
            tp->probe_pending = false;
            return false;
        }
        tp->failed = true;
        tp->probe_pending = false;
        return true;
    }
    return false;
}

typedef enum {
    VL_TIER2_VERDICT_PENDING = 0,
    VL_TIER2_VERDICT_CLEAN = 1,
    VL_TIER2_VERDICT_SHORT_DELETE = -1,
    VL_TIER2_VERDICT_REORDER = -2
} vl_tier2_verdict_t;

typedef struct {
    bool staged;
    bool probe_pending;
    int orig_bs;
    char prev_shadow[VL_SHADOW_MAX];
    char inserted[VL_SHADOW_MAX];
    char expected[VL_SHADOW_MAX];
    int64_t armed_time_us;
    uint64_t armed_sur_seq;
    uint32_t adaptive_boost_ms;
    uint32_t clean_streak;
    uint32_t short_del_hits;
    uint32_t reorder_hits;
} vl_tier2_verifier_t;

static inline VL_COMMON_UNUSED void vl_tier2_verifier_clear(vl_tier2_verifier_t *tv) {
    if (!tv) return;
    memset(tv, 0, sizeof(*tv));
}

static inline VL_COMMON_UNUSED void vl_tier2_verifier_cancel_pending(vl_tier2_verifier_t *tv) {
    if (!tv) return;
    tv->staged = false;
    tv->probe_pending = false;
}

static inline VL_COMMON_UNUSED void vl_tier2_verifier_stage(
    vl_tier2_verifier_t *tv,
    const char *prev_shadow,
    int orig_bs,
    const char *inserted_utf8,
    const char *expected_shadow
) {
    if (!tv) return;
    tv->staged = false;
    tv->probe_pending = false;
    if (!prev_shadow || !*prev_shadow || orig_bs <= 0 || orig_bs > 16 ||
        !inserted_utf8 || !*inserted_utf8 || !expected_shadow || !*expected_shadow) {
        return;
    }
    tv->orig_bs = orig_bs;
    vl_safe_strcpy(tv->prev_shadow, sizeof(tv->prev_shadow), prev_shadow);
    vl_safe_strcpy(tv->inserted, sizeof(tv->inserted), inserted_utf8);
    vl_safe_strcpy(tv->expected, sizeof(tv->expected), expected_shadow);
    tv->staged = true;
}

static inline VL_COMMON_UNUSED void vl_tier2_verifier_arm_on_commit(
    vl_tier2_verifier_t *tv,
    int64_t now_us,
    uint64_t sur_seq
) {
    if (!tv || !tv->staged) return;
    tv->staged = false;
    tv->probe_pending = true;
    tv->armed_time_us = now_us;
    tv->armed_sur_seq = sur_seq;
}

static inline VL_COMMON_UNUSED vl_tier2_verdict_t vl_tier2_verifier_observe(
    vl_tier2_verifier_t *tv,
    const char *sur_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    int64_t now_us,
    uint64_t sur_seq
) {
    if (!tv || !tv->probe_pending) return VL_TIER2_VERDICT_PENDING;
    if (sur_seq <= tv->armed_sur_seq) return VL_TIER2_VERDICT_PENDING;
    if (tv->armed_time_us > 0 && now_us > tv->armed_time_us &&
        (now_us - tv->armed_time_us) > VL_TIER2_PROBE_TTL_US) {
        tv->probe_pending = false;
        return VL_TIER2_VERDICT_PENDING;
    }
    if (!sur_str || cursor_pos != anchor_pos) {
        return VL_TIER2_VERDICT_PENDING;
    }

    size_t exp_cp = vl_utf8_codepoint_count(tv->expected);
    if (exp_cp > 0 &&
        vl_surrounding_matches_tail(sur_str, cursor_pos, tv->expected, (int)exp_cp)) {
        tv->probe_pending = false;
        tv->clean_streak++;
        if (tv->adaptive_boost_ms > 0u && tv->clean_streak >= VL_TIER2_DECAY_STREAK) {
            tv->adaptive_boost_ms =
                (tv->adaptive_boost_ms > 4u) ? (tv->adaptive_boost_ms - 4u) : 0u;
            tv->clean_streak = 0u;
        }
        return VL_TIER2_VERDICT_CLEAN;
    }

    size_t prev_cp = vl_utf8_codepoint_count(tv->prev_shadow);
    size_t ins_cp = vl_utf8_codepoint_count(tv->inserted);
    if (prev_cp >= (size_t)tv->orig_bs && ins_cp > 0 && ins_cp <= 16) {
        char cand[VL_SHADOW_MAX * 2];
        /* 1. Dropped or short Backspace: prev_shadow[0..prev_cp-d] + inserted */
        for (int d = 0; d < tv->orig_bs; d++) {
            size_t cand_cp = vl_format_partial_broken(
                tv->prev_shadow, d, tv->inserted, 0, cand, sizeof(cand)
            );
            if (cand_cp > 0 &&
                vl_surrounding_matches_tail(sur_str, cursor_pos, cand, (int)cand_cp)) {
                tv->probe_pending = false;
                tv->clean_streak = 0u;
                tv->short_del_hits++;
                uint32_t next_boost = tv->adaptive_boost_ms + VL_TIER2_ADAPTIVE_STEP_MS;
                tv->adaptive_boost_ms =
                    next_boost > VL_TIER2_ADAPTIVE_MAX_BOOST_MS
                        ? VL_TIER2_ADAPTIVE_MAX_BOOST_MS
                        : next_boost;
                return VL_TIER2_VERDICT_SHORT_DELETE;
            }
        }
        /* 2. Backspace-after-commit reorder: non-empty strict prefix of `inserted`
         *    landed after an under-deleted `prev_shadow`, then late Backspaces ate
         *    the trailing `k` codepoints of `inserted`. */
        if (ins_cp >= 2) {
            for (int d = 0; d < tv->orig_bs; d++) {
                for (int k = 1; k < (int)ins_cp; k++) {
                    size_t cand_cp = vl_format_partial_broken(
                        tv->prev_shadow, d, tv->inserted, k, cand, sizeof(cand)
                    );
                    if (cand_cp > 0 &&
                        vl_surrounding_matches_tail(sur_str, cursor_pos, cand, (int)cand_cp)) {
                        tv->probe_pending = false;
                        tv->clean_streak = 0u;
                        tv->reorder_hits++;
                        uint32_t next_boost = tv->adaptive_boost_ms + VL_TIER2_ADAPTIVE_STEP_MS;
                        tv->adaptive_boost_ms =
                            next_boost > VL_TIER2_ADAPTIVE_MAX_BOOST_MS
                                ? VL_TIER2_ADAPTIVE_MAX_BOOST_MS
                                : next_boost;
                        return VL_TIER2_VERDICT_REORDER;
                    }
                }
            }
        }
    }
    return VL_TIER2_VERDICT_PENDING;
}

/* ==========================================================================
 * 8. Zero-Underline Mid-Word & Existing-Word Surrounding Adoption
 * ========================================================================== */

static inline VL_COMMON_UNUSED bool vl_direct_try_adopt_candidate(
    vl_direct_core_t *st,
    const char *word_utf8,
    uint32_t word_cp,
    uint32_t keysym,
    const char *full_sur_str,
    char *out_after,
    size_t out_after_cap
) {
    char canon_raw[256];
    vl_raw_keys_for_utf8(word_utf8, st->is_vni, canon_raw, sizeof(canon_raw));
    if (canon_raw[0] == '\0') return false;

    vielotus_reset_session(st->session);
    if (vl_has_non_ascii(word_utf8) || vl_has_non_ascii(full_sur_str)) {
        vielotus_append_context(st->session, "ự");
    }
    for (size_t i = 0; canon_raw[i] != '\0'; i++) {
        vielotus_feed_char(st->session, (uint32_t)(unsigned char)canon_raw[i]);
    }
    const char *reconstructed = vielotus_get_composing_text(st->session);
    if (vielotus_is_composing(st->session) && reconstructed && strcmp(reconstructed, word_utf8) == 0) {
        vielotus_feed_char(st->session, keysym);
        const char *after_comp = vielotus_get_composing_text(st->session);
        if (vielotus_is_composing(st->session) &&
            after_comp &&
            vl_utf8_codepoint_count(after_comp) == (size_t)word_cp &&
            strcmp(after_comp, word_utf8) != 0 &&
            vl_has_non_ascii(after_comp)) {
            vl_safe_strcpy(out_after, out_after_cap, after_comp);
            return true;
        }
    }
    vielotus_reset_session(st->session);
    return false;
}

static inline VL_COMMON_UNUSED bool vl_direct_try_adopt_surrounding_modifier(
    vl_direct_core_t *st,
    uint32_t keysym,
    const char *sur_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    int32_t *out_del_offset,
    uint32_t *out_del_len,
    char *out_commit_buf,
    size_t out_commit_cap
) {
    if (out_commit_buf && out_commit_cap > 0) out_commit_buf[0] = '\0';
    if (!st || !st->session || !sur_str || sur_str[0] == '\0' || cursor_pos != anchor_pos) {
        return false;
    }
    if (st->typing_lang != VIELOTUS_LANG_VIETNAMESE) {
        return false;
    }
    if (vielotus_is_composing(st->session) || st->shadow[0] != '\0') {
        return false;
    }
    if (!vl_direct_is_modifier_key(st, keysym)) {
        return false;
    }

    size_t total_chars = vl_utf8_codepoint_count(sur_str);
    if ((size_t)cursor_pos > total_chars) {
        cursor_pos = (uint32_t)total_chars;
    }

    const char *cursor_ptr = vl_utf8_offset_ptr(sur_str, (size_t)cursor_pos);
    const char *word_start_ptr = cursor_ptr;
    uint32_t left_chars = 0;
    while (word_start_ptr > sur_str && left_chars < 15u) {
        const char *prev_p = vl_utf8_prev_ptr(sur_str, word_start_ptr);
        uint32_t prev_cp = vl_utf8_decode_cp(prev_p, NULL);
        if (!vl_utf8_is_word_alpha(prev_cp)) break;
        word_start_ptr = prev_p;
        left_chars++;
    }

    const char *word_end_ptr = cursor_ptr;
    uint32_t right_chars = 0;
    while (*word_end_ptr && right_chars < 15u) {
        size_t adv = 0;
        uint32_t cur_cp = vl_utf8_decode_cp(word_end_ptr, &adv);
        if (adv == 0 || !vl_utf8_is_word_alpha(cur_cp)) break;
        word_end_ptr += adv;
        right_chars++;
    }

    /* Priority 1: Transform slice strictly left of cursor (e.g. `gõ thử đư|c` + `r` -> `gõ thử đử|c`) */
    if (left_chars >= 1u && left_chars <= 15u) {
        size_t left_bytes = (size_t)(cursor_ptr - word_start_ptr);
        if (left_bytes > 0 && left_bytes < 128) {
            char left_word[128];
            char after_word[VL_SHADOW_MAX];
            memcpy(left_word, word_start_ptr, left_bytes);
            left_word[left_bytes] = '\0';
            if (vl_direct_try_adopt_candidate(st, left_word, left_chars, keysym, sur_str, after_word, sizeof(after_word))) {
                int bs = 0;
                const char *ins = "";
                vl_compute_utf8_lcp_diff(left_word, after_word, &bs, &ins);
                if (bs > 0 && (uint32_t)bs <= cursor_pos) {
                    vl_direct_core_clear_post_commit(st);
                    vl_direct_core_set_shadow(st, after_word);
                    if (out_del_offset) *out_del_offset = -bs;
                    if (out_del_len) *out_del_len = (uint32_t)bs;
                    vl_safe_strcpy(out_commit_buf, out_commit_cap, ins ? ins : "");
                    return true;
                }
            }
        }
    }

    /* Priority 2: Transform full syllable spanning across cursor (e.g. `h|oa` + `f` -> `hòa`) */
    uint32_t total_word_cp = left_chars + right_chars;
    size_t word_bytes = (size_t)(word_end_ptr - word_start_ptr);
    if (right_chars > 0 && total_word_cp >= 1u && total_word_cp <= 15u &&
        word_bytes > 0 && word_bytes < 128 &&
        cursor_pos >= left_chars && (size_t)(cursor_pos - left_chars + total_word_cp) <= total_chars) {
        char full_word[128];
        char after_word[VL_SHADOW_MAX];
        memcpy(full_word, word_start_ptr, word_bytes);
        full_word[word_bytes] = '\0';
        if (vl_direct_try_adopt_candidate(st, full_word, total_word_cp, keysym, sur_str, after_word, sizeof(after_word))) {
            vl_direct_core_clear_post_commit(st);
            vl_direct_core_set_shadow(st, after_word);
            if (out_del_offset) *out_del_offset = -(int32_t)left_chars;
            if (out_del_len) *out_del_len = total_word_cp;
            vl_safe_strcpy(out_commit_buf, out_commit_cap, after_word);
            return true;
        }
    }

    return false;
}

/* ==========================================================================
 * 9. Coalesced Single-Commit FIFO Key Queue & Batch Drainer
 * ========================================================================== */

typedef struct {
    uint32_t keysym;
    uint16_t evdev_keycode;
    uint32_t unicode_cp;
    bool shift_mod;
    bool shortcut_mod;
    uint32_t raw_state;
} vl_queued_key_t;

typedef struct {
    vl_queued_key_t items[VL_KEY_QUEUE_CAP];
    size_t head;
    size_t tail;
    size_t len;
} vl_key_queue_t;

static inline VL_COMMON_UNUSED void vl_key_queue_clear(vl_key_queue_t *q) {
    if (!q) return;
    q->head = 0;
    q->tail = 0;
    q->len = 0;
}

static inline VL_COMMON_UNUSED bool vl_key_queue_push(
    vl_key_queue_t *q,
    uint32_t keysym,
    uint16_t evdev_keycode,
    uint32_t unicode_cp,
    bool shift_mod,
    bool shortcut_mod,
    uint32_t raw_state
) {
    if (!q || q->len >= VL_KEY_QUEUE_CAP) return false;
    q->items[q->tail].keysym = keysym;
    q->items[q->tail].evdev_keycode = evdev_keycode;
    q->items[q->tail].unicode_cp = unicode_cp;
    q->items[q->tail].shift_mod = shift_mod;
    q->items[q->tail].shortcut_mod = shortcut_mod;
    q->items[q->tail].raw_state = raw_state;
    q->tail = (q->tail + 1u) % VL_KEY_QUEUE_CAP;
    q->len++;
    return true;
}

static inline VL_COMMON_UNUSED bool vl_key_queue_push_front(vl_key_queue_t *q, vl_queued_key_t item) {
    if (!q || q->len >= VL_KEY_QUEUE_CAP) return false;
    q->head = (q->head + VL_KEY_QUEUE_CAP - 1u) % VL_KEY_QUEUE_CAP;
    q->items[q->head] = item;
    q->len++;
    return true;
}

static inline VL_COMMON_UNUSED bool vl_key_queue_pop(vl_key_queue_t *q, vl_queued_key_t *out) {
    if (!q || q->len == 0) return false;
    if (out) *out = q->items[q->head];
    q->head = (q->head + 1u) % VL_KEY_QUEUE_CAP;
    q->len--;
    return true;
}

typedef struct {
    char commit_out[2048];
    size_t commit_len;
    bool has_reschedule_bs;
    int reschedule_bs;
    char reschedule_text[VL_SHADOW_MAX];
    bool has_forward_key;
    vl_queued_key_t forward_key;
    bool need_post_commit_tick;
} vl_drain_result_t;

static inline VL_COMMON_UNUSED void vl_drain_append_str(vl_drain_result_t *r, const char *s) {
    if (!r || !s || !*s) return;
    size_t slen = strlen(s);
    size_t avail = sizeof(r->commit_out) - 1u - r->commit_len;
    if (slen > avail) slen = avail;
    if (slen > 0) {
        memcpy(r->commit_out + r->commit_len, s, slen);
        r->commit_len += slen;
        r->commit_out[r->commit_len] = '\0';
    }
}

static inline VL_COMMON_UNUSED void vl_drain_batch_sink_commit(void *ctx, const char *utf8) {
    vl_drain_append_str((vl_drain_result_t *)ctx, utf8);
}

static inline VL_COMMON_UNUSED void vl_drain_batch_sink_delete_and_commit(
    void *ctx,
    int bs,
    const char *utf8,
    const char *prev_shadow
) {
    (void)prev_shadow;
    vl_drain_result_t *r = (vl_drain_result_t *)ctx;
    const char *ins = utf8 ? utf8 : "";
    if (bs <= 0) {
        vl_drain_append_str(r, ins);
        return;
    }
    int batch_cp = (int)vl_utf8_codepoint_count(r->commit_out);
    if (bs <= batch_cp) {
        vl_utf8_pop_chars(r->commit_out, &r->commit_len, bs);
        vl_drain_append_str(r, ins);
        return;
    }
    r->commit_out[0] = '\0';
    r->commit_len = 0;
    r->has_reschedule_bs = true;
    r->reschedule_bs = bs - batch_cp;
    vl_safe_strcpy(r->reschedule_text, sizeof(r->reschedule_text), ins);
}

static inline VL_COMMON_UNUSED void vl_drain_batch_step(
    vl_direct_core_t *core,
    vl_key_queue_t *queue,
    const char *initial_commit,
    vl_drain_result_t *out
) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    vl_drain_append_str(out, initial_commit);

    const vl_direct_sink_t drain_sink = {
        vl_drain_batch_sink_commit,
        vl_drain_batch_sink_delete_and_commit
    };

    vl_queued_key_t qk;
    while (!out->has_reschedule_bs && vl_key_queue_pop(queue, &qk)) {
        bool consumed = vl_direct_core_process_key(
            core, qk.keysym, qk.unicode_cp, qk.shortcut_mod, &drain_sink, out, true
        );
        if (out->has_reschedule_bs) {
            if (!consumed) {
                (void)vl_key_queue_push_front(queue, qk);
            }
            break;
        }
        if (consumed) {
            continue;
        }

        uint32_t norm_kv = vl_normalize_numpad_keysym(qk.keysym);
        uint32_t ch = (norm_kv >= 0x20u && norm_kv < 0x7Fu) ? norm_kv : qk.unicode_cp;
        if (ch == 0 && norm_kv >= 0x01000000u && norm_kv <= 0x0110FFFFu) {
            ch = norm_kv - 0x01000000u;
        }
        bool is_printable = !qk.shortcut_mod && ch >= 0x20u && ch != 0x7Fu &&
                            qk.keysym != VL_KEY_BACKSPACE &&
                            !vl_direct_key_is_boundary_commit(qk.keysym) &&
                            !vl_direct_key_is_navigation_reset(qk.keysym);
        if (is_printable) {
            char u8[8];
            if (vl_encode_utf8_cp(ch, u8) > 0) {
                vl_drain_append_str(out, u8);
            }
            continue;
        }

        if (qk.keysym == VL_KEY_BACKSPACE && out->commit_len > 0) {
            vl_utf8_pop_chars(out->commit_out, &out->commit_len, 1);
            continue;
        }

        if (out->commit_len > 0) {
            (void)vl_key_queue_push_front(queue, qk);
            out->need_post_commit_tick = true;
            break;
        }

        out->has_forward_key = true;
        out->forward_key = qk;
        if (queue->len > 0) {
            out->need_post_commit_tick = true;
        }
        break;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* VIELOTUS_DIRECT_COMMIT_H */
