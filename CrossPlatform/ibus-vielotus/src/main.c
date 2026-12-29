/*
 * VieLotus (VieLotusIM) — Zero-Underline Native IBus Engine
 * Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
 *
 * Commits Vietnamese & 7 global Latin languages directly via C-ABI (vielotus.h)
 * and shared direct-commit core (vielotus_direct_commit.h) without ever
 * calling any IBus preedit APIs, achieving 0% Wayland/X11 preedit underlines.
 */

#if !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <ibus.h>
#include <gio/gio.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "vielotus_native.h"
#include "vielotus_linux_common.h"
#include "vielotus_direct_commit.h"

#define IBUS_TYPE_VIELOTUS_ENGINE (ibus_vielotus_engine_get_type())

static const char *const kSystemTypingModesPath =
    "/usr/share/ibus-vielotus/typing-modes.yml";

static vl_uinput_t g_uinput = { .fd = -1 };
static vl_suspend_tracker_t g_suspend_tracker = { 0 };
static struct _IBusVieLotusEngine *g_engine_list = NULL;
static guint g_uinput_close_timer_id = 0;
static GDBusConnection *g_notify_bus = NULL;
static guint32 g_notify_replace_id = 0;

typedef struct _IBusVieLotusEngine IBusVieLotusEngine;
typedef struct _IBusVieLotusEngineClass IBusVieLotusEngineClass;

struct _IBusVieLotusEngine {
    IBusEngine parent;

    vl_direct_core_t core;
    vl_env_config_t env_cfg;
    guint purpose;

    bool engine_enabled;
    time_t config_mtime;
    vl_file_stamp_t config_stamp;
    time_t macros_mtime;
    bool macros_had_file;
    int64_t last_cfg_poll_us;
    gchar *config_path;
    gchar *macros_path;
    gchar *rules_path;
    gchar *app_langs_path;
    vl_presentation_rules_t presentation_rules;
    vl_app_lang_map_t app_lang_map;
    char current_app_key[VL_MAX_APP_KEY_LEN];
    bool has_per_app_lang_override;
    int per_app_lang_id;
    IBusPropList *prop_list;

    /* Ordered async Tier-2 pipeline & echo barrier */
    gchar *pending_commit;
    guint pending_timer_id;
    int pending_bs_count;
    guint pending_bs_after_delay_ms;
    int expected_uinput_bs_press;
    int expected_uinput_bs_release;
    int pending_uinput_total_bs;
    guint expected_uinput_fwd_keyval;
    int64_t expected_uinput_fwd_until_us;
    guint lang_hotkey_held_keyval;
    int64_t last_commit_text_us;
    int64_t last_key_event_us;
    int64_t synthetic_bs_guard_until_us;
    uint64_t seen_wake_gen;
    vl_key_queue_t queue;

    vl_sur_cache_t sur_cache;
    vl_sur_guard_t sur_guard;
    vl_tier1_probe_t tier1_probe;
    vl_tier2_verifier_t tier2_verifier;

    struct _IBusVieLotusEngine *next_instance;
};

struct _IBusVieLotusEngineClass {
    IBusEngineClass parent_class;
};

GType ibus_vielotus_engine_get_type(void);
G_DEFINE_TYPE(IBusVieLotusEngine, ibus_vielotus_engine, IBUS_TYPE_ENGINE)

static gboolean on_pending_commit_timeout(gpointer user_data);
static gboolean on_pending_bs_timeout(gpointer user_data);
static void ibus_vielotus_reconcile_uinput(void);

static bool ibus_vielotus_engine_has_inflight_uinput(
    const IBusVieLotusEngine *e,
    int64_t now_us,
    uint32_t *out_wait_ms
) {
    bool in_flight = false;
    uint32_t wait_ms = 0;
    if (!e) {
        if (out_wait_ms) *out_wait_ms = 0;
        return false;
    }
    if (e->expected_uinput_bs_press > 0 || e->expected_uinput_bs_release > 0) {
        in_flight = true;
        wait_ms = 50u;
    }
    if (e->expected_uinput_fwd_keyval != 0 && now_us < e->expected_uinput_fwd_until_us) {
        in_flight = true;
        uint32_t rem_ms = (uint32_t)((e->expected_uinput_fwd_until_us - now_us + 999LL) / 1000LL);
        if (rem_ms > wait_ms) {
            wait_ms = rem_ms;
        }
    }
    if (out_wait_ms) {
        *out_wait_ms = wait_ms;
    }
    return in_flight;
}

static gboolean on_uinput_deferred_close_timeout(gpointer user_data) {
    (void)user_data;
    g_uinput_close_timer_id = 0;
    ibus_vielotus_reconcile_uinput();
    return G_SOURCE_REMOVE;
}

static void ibus_vielotus_reconcile_uinput(void) {
    bool any_wants = false;
    bool any_inflight = false;
    uint32_t max_wait_ms = 0;
    int64_t now_us = vl_monotonic_us();

    for (IBusVieLotusEngine *it = g_engine_list; it != NULL; it = it->next_instance) {
        if (it->env_cfg.direct_bs_backend == VL_BS_UINPUT) {
            any_wants = true;
        }
        uint32_t wms = 0;
        if (ibus_vielotus_engine_has_inflight_uinput(it, now_us, &wms)) {
            any_inflight = true;
            if (wms > max_wait_ms) {
                max_wait_ms = wms;
            }
        }
    }

    vl_uinput_action_t act = vl_uinput_reconcile(&g_uinput, any_wants, any_inflight);
    if (act == VL_UINPUT_ACT_DEFERRED_CLOSE) {
        if (g_uinput_close_timer_id == 0) {
            guint delay_ms = (max_wait_ms > 0u ? max_wait_ms : 50u) + 5u;
            g_uinput_close_timer_id = g_timeout_add(delay_ms, on_uinput_deferred_close_timeout, NULL);
        }
    } else if (g_uinput_close_timer_id != 0) {
        g_source_remove(g_uinput_close_timer_id);
        g_uinput_close_timer_id = 0;
    }
}

/* ==========================================================================
 * Config, Presentation Rules & Property Menu Helpers
 * ========================================================================== */

static gchar *ibus_vielotus_get_config_dir(void) {
    char dir_buf[1024];
    if (vl_resolve_config_dir(dir_buf, sizeof(dir_buf))) {
        return g_strdup(dir_buf);
    }
    const gchar *cfg_root = g_get_user_config_dir();
    if (!cfg_root) {
        return NULL;
    }
    return g_build_filename(cfg_root, "vielotus", NULL);
}

static void ibus_vielotus_ensure_paths(IBusVieLotusEngine *self) {
    if (self->config_path) {
        return;
    }
    gchar *dir_path = ibus_vielotus_get_config_dir();
    if (dir_path) {
        self->config_path = g_build_filename(dir_path, "config.env", NULL);
        self->macros_path = g_build_filename(dir_path, "macros.json", NULL);
        self->rules_path = g_build_filename(dir_path, "typing-modes.yml", NULL);
        self->app_langs_path = g_build_filename(dir_path, "app-languages.conf", NULL);
        g_free(dir_path);
    }
}

static const gchar *ibus_vielotus_get_config_path(IBusVieLotusEngine *self) {
    ibus_vielotus_ensure_paths(self);
    return self->config_path;
}

static void ibus_vielotus_reload_auxiliary_data(IBusVieLotusEngine *self) {
    ibus_vielotus_ensure_paths(self);
    vl_macros_reload_if_changed(
        self->macros_path,
        &self->macros_mtime,
        &self->macros_had_file
    );
    vl_presentation_rules_reload_if_changed(
        &self->presentation_rules,
        self->rules_path,
        vl_resolve_system_typing_modes_path(kSystemTypingModesPath)
    );
    if (self->app_langs_path) {
        vl_app_lang_map_reload_if_changed(&self->app_lang_map, self->app_langs_path);
    }
}

static int ibus_vielotus_resolve_effective_lang(const IBusVieLotusEngine *self) {
    int global_tid = vl_typing_lang_to_id(self->env_cfg.typing_language);
    if (self->env_cfg.per_app_language_memory &&
        self->has_per_app_lang_override &&
        self->per_app_lang_id >= 0 && self->per_app_lang_id < 8) {
        uint32_t enabled_mask = vl_parse_enabled_languages_mask(self->env_cfg.enabled_languages) |
                                (1u << (uint32_t)global_tid);
        if ((enabled_mask & (1u << (uint32_t)self->per_app_lang_id)) != 0u) {
            return self->per_app_lang_id;
        }
    }
    return global_tid;
}

static void ibus_vielotus_refresh_per_app_override(IBusVieLotusEngine *self) {
    self->has_per_app_lang_override = false;
    self->per_app_lang_id = 0;
    if (!self->env_cfg.per_app_language_memory || self->current_app_key[0] == '\0') {
        return;
    }
    int saved_lid = 0;
    if (vl_app_lang_map_lookup(&self->app_lang_map, self->current_app_key, &saved_lid)) {
        self->has_per_app_lang_override = true;
        self->per_app_lang_id = saved_lid;
    }
}

static void on_lang_osd_notify_reply(GObject *source, GAsyncResult *res, gpointer user_data) {
    (void)user_data;
    GError *err = NULL;
    GVariant *ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
    if (ret) {
        guint32 nid = 0;
        if (g_variant_is_of_type(ret, G_VARIANT_TYPE("(u)"))) {
            g_variant_get(ret, "(u)", &nid);
            if (nid != 0) {
                g_notify_replace_id = nid;
            }
        }
        g_variant_unref(ret);
    }
    if (err) {
        g_error_free(err);
    }
}

/* Non-blocking, non-activating desktop OSD feedback on hotkey language switch
 * (especially helpful on Ubuntu GNOME where panel indicator changes are subtle). */
static void ibus_vielotus_show_lang_osd(IBusVieLotusEngine *self, int new_lid) {
    if (!self || g_getenv("VIELOTUS_NO_OSD") != NULL || g_getenv("DBUS_SESSION_BUS_ADDRESS") == NULL) {
        return;
    }
    if (g_notify_bus && g_dbus_connection_is_closed(g_notify_bus)) {
        g_clear_object(&g_notify_bus);
    }
    if (!g_notify_bus) {
        GError *err = NULL;
        g_notify_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
        if (err) {
            g_error_free(err);
        }
        if (!g_notify_bus) {
            return;
        }
    }

    const int ui_lang = vl_resolve_ui_lang_id(self->env_cfg.ui_language);
    const char *code = vl_typing_lang_upper_code(new_lid);
    const char *native = vl_typing_lang_native_name(new_lid);
    const char *hk = vl_lang_switch_hotkey_badge(self->env_cfg.language_switch_hotkey);

    char summary[128];
    snprintf(summary, sizeof(summary), "%s — %s", code, native);

    char mode_part[64];
    if (new_lid == VIELOTUS_LANG_VIETNAMESE) {
        snprintf(mode_part, sizeof(mode_part), "%s • %s",
                 self->core.is_vni ? "VNI" : "Telex",
                 self->env_cfg.smart_bilingual
                     ? vl_ui_tr(ui_lang, "Song ngữ", "Bilingual")
                     : vl_ui_tr(ui_lang, "Thuần Việt", "Pure VI"));
    } else if (new_lid == VIELOTUS_LANG_ENGLISH) {
        snprintf(mode_part, sizeof(mode_part), "%s",
                 self->env_cfg.latin_auto_accent ? "Auto-Fix" : vl_ui_tr(ui_lang, "Gõ thẳng", "Direct"));
    } else if (new_lid != VIELOTUS_LANG_INDONESIAN) {
        snprintf(mode_part, sizeof(mode_part), "%s",
                 self->env_cfg.latin_auto_accent ? "Auto-Accent" : vl_ui_tr(ui_lang, "Gõ thẳng", "Direct"));
    } else {
        snprintf(mode_part, sizeof(mode_part), "%s", "Direct");
    }

    char body[160];
    if (hk && hk[0] != '\0') {
        snprintf(body, sizeof(body), "%s  •  %s", mode_part, hk);
    } else {
        snprintf(body, sizeof(body), "%s", mode_part);
    }

    GVariantBuilder actions_b;
    g_variant_builder_init(&actions_b, G_VARIANT_TYPE("as"));

    GVariantBuilder hints_b;
    g_variant_builder_init(&hints_b, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&hints_b, "{sv}", "transient", g_variant_new_boolean(TRUE));
    g_variant_builder_add(&hints_b, "{sv}", "urgency", g_variant_new_byte(0));
    g_variant_builder_add(&hints_b, "{sv}", "suppress-sound", g_variant_new_boolean(TRUE));
    g_variant_builder_add(&hints_b, "{sv}", "x-canonical-private-synchronous",
                          g_variant_new_string("vielotus-lang-switch"));

    g_dbus_connection_call(
        g_notify_bus,
        "org.freedesktop.Notifications",
        "/org/freedesktop/Notifications",
        "org.freedesktop.Notifications",
        "Notify",
        g_variant_new(
            "(susssasa{sv}i)",
            "SenBoard",
            g_notify_replace_id,
            "ibus-vielotus",
            summary,
            body,
            &actions_b,
            &hints_b,
            (gint32)1050
        ),
        G_VARIANT_TYPE("(u)"),
        G_DBUS_CALL_FLAGS_NONE,
        200,
        NULL,
        on_lang_osd_notify_reply,
        NULL
    );
}

static vl_presentation_mode_t ibus_vielotus_resolve_client_mode(
    IBusVieLotusEngine *self,
    const gchar *client_id
) {
    if (!self || self->presentation_rules.count == 0) {
        return VL_PRESENTATION_AUTOMATIC;
    }
    const char *candidate = (client_id && client_id[0] != '\0') ? client_id : getenv("VIELOTUS_APP_ID");
    if (!candidate || candidate[0] == '\0') {
        return VL_PRESENTATION_AUTOMATIC;
    }
    return vl_presentation_rules_resolve(&self->presentation_rules, candidate);
}

static void ibus_vielotus_apply_config_to_session(IBusVieLotusEngine *self) {
    if (!self->core.session) {
        return;
    }
    int tid = ibus_vielotus_resolve_effective_lang(self);
    self->core.typing_lang = tid;
    self->core.developer_mode = self->env_cfg.developer_mode;

    vielotus_set_input_method(
        self->core.session,
        self->core.is_vni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX
    );
    vielotus_set_grammar_profile(
        self->core.session,
        self->env_cfg.sen_flex ? VIELOTUS_GRAMMAR_SEN_FLEX : VIELOTUS_GRAMMAR_CLASSIC
    );
    vielotus_set_smart_bilingual(self->core.session, self->env_cfg.smart_bilingual);
    vielotus_set_modern_orthography(self->core.session, self->env_cfg.modern_orthography);
    vielotus_set_quick_telex(self->core.session, self->env_cfg.quick_telex);
    vielotus_set_extended_telex_w(self->core.session, self->env_cfg.extended_telex_w);
    vielotus_set_relaxed_coda(self->core.session, self->env_cfg.relaxed_coda);
    vielotus_set_macro_enabled(self->core.session, self->env_cfg.macro_enabled);
    vielotus_set_typing_language(
        self->core.session,
        (vielotus_typing_language_t)self->core.typing_lang
    );
    vielotus_set_latin_auto_accent(self->core.session, self->env_cfg.latin_auto_accent);
    if (!self->core.developer_mode) {
        vl_dev_code_reset(&self->core.dev_code);
    }
}

static void ibus_vielotus_load_user_config(IBusVieLotusEngine *self, bool apply_input_method) {
    if (!self->core.session) {
        return;
    }
    const gchar *path = ibus_vielotus_get_config_path(self);
    vl_bs_backend_t prev_backend = self->env_cfg.direct_bs_backend;
    vl_env_config_t env = self->env_cfg;
    bool loaded = false;
    if (path) {
        loaded = vl_env_config_load(path, &env, &self->config_mtime);
        (void)vl_file_stamp_read(path, &self->config_stamp);
    }
    if (loaded) {
        env.preedit_underline = false;
        self->env_cfg = env;
    }

    if (apply_input_method) {
        const gchar *engine_name = ibus_engine_get_name((IBusEngine *)self);
        self->core.is_vni = vl_resolve_engine_is_vni(
            engine_name,
            loaded && env.has_input_method,
            env.is_vni
        );
    }
    self->env_cfg.is_vni = self->core.is_vni;
    if (self->env_cfg.direct_bs_backend != prev_backend) {
        vl_tier1_probe_clear(&self->tier1_probe);
        vl_tier2_verifier_clear(&self->tier2_verifier);
    }
    ibus_vielotus_apply_config_to_session(self);
    ibus_vielotus_reconcile_uinput();
}

static void ibus_vielotus_save_user_config(IBusVieLotusEngine *self) {
    const gchar *path = ibus_vielotus_get_config_path(self);
    if (!path) {
        return;
    }
    self->env_cfg.has_input_method = true;
    self->env_cfg.is_vni = self->core.is_vni;
    self->env_cfg.preedit_underline = false;
    (void)vl_env_config_save_merged(path, &self->env_cfg, &self->config_mtime);
    (void)vl_file_stamp_read(path, &self->config_stamp);
}

static void ibus_vielotus_build_prop_list(IBusVieLotusEngine *self) {
    if (self->prop_list) {
        g_object_unref(self->prop_list);
    }
    self->prop_list = ibus_prop_list_new();
    g_object_ref_sink(self->prop_list);

    const int ui_lang = vl_resolve_ui_lang_id(self->env_cfg.ui_language);
    int typing_lang = self->core.typing_lang;
    uint32_t enabled_mask = vl_parse_enabled_languages_mask(self->env_cfg.enabled_languages) |
                            (1u << (uint32_t)typing_lang);
    bool has_multi = vl_enabled_languages_has_multiple(enabled_mask);

    IBusProperty *prop;
    IBusText *label;

    /* Special "InputMode" property: GNOME Shell reads its symbol to dynamically update
     * the top-bar indicator (VI / VNI / EN / ES / PT / FR / DE / ID / IT), and clicking it
     * cycles to the next enabled language when 2+ languages are active. */
    const char *panel_sym = (typing_lang == VIELOTUS_LANG_VIETNAMESE)
        ? (self->core.is_vni ? "VNI" : "VI")
        : vl_typing_lang_upper_code(typing_lang);
    char input_mode_lbl[128];
    if (has_multi) {
        const char *hk = vl_lang_switch_hotkey_badge(self->env_cfg.language_switch_hotkey);
        if (hk && hk[0] != '\0') {
            snprintf(input_mode_lbl, sizeof(input_mode_lbl), "%s (%s)",
                     vl_ui_tr(ui_lang, "Đổi ngôn ngữ tiếp theo", "Next Language"), hk);
        } else {
            snprintf(input_mode_lbl, sizeof(input_mode_lbl), "%s",
                     vl_ui_tr(ui_lang, "Đổi ngôn ngữ tiếp theo", "Next Language"));
        }
    } else if (typing_lang == VIELOTUS_LANG_VIETNAMESE) {
        snprintf(input_mode_lbl, sizeof(input_mode_lbl), "SenBoard: %s (%s)",
                 vl_typing_lang_native_name(typing_lang),
                 self->core.is_vni ? "VNI" : "Telex");
    } else {
        snprintf(input_mode_lbl, sizeof(input_mode_lbl), "SenBoard: %s",
                 vl_typing_lang_native_name(typing_lang));
    }
    label = ibus_text_new_from_string(input_mode_lbl);
    prop = ibus_property_new("InputMode", PROP_TYPE_NORMAL, label, NULL, NULL,
                             has_multi ? TRUE : FALSE, TRUE, PROP_STATE_UNCHECKED, NULL);
#if IBUS_CHECK_VERSION(1, 5, 0)
    ibus_property_set_symbol(prop, ibus_text_new_from_string(panel_sym));
#endif
    ibus_prop_list_append(self->prop_list, prop);

    if (has_multi) {
        for (int lid = 0; lid < 8; lid++) {
            if ((enabled_mask & (1u << (uint32_t)lid)) == 0u) continue;
            char prop_key[24];
            snprintf(prop_key, sizeof(prop_key), "lang-%s", vl_typing_lang_code(lid));
            label = ibus_text_new_from_string(vl_typing_lang_native_name(lid));
            prop = ibus_property_new(prop_key, PROP_TYPE_RADIO, label, NULL, NULL,
                                     TRUE, TRUE,
                                     (typing_lang == lid) ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                     NULL);
            ibus_prop_list_append(self->prop_list, prop);
        }
    }

    if (typing_lang == VIELOTUS_LANG_VIETNAMESE) {
        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Song ngữ thông minh Anh-Việt (Smart Bilingual)", "Smart Bilingual (EN–VI)")
        );
        prop = ibus_property_new("smart-bilingual", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.smart_bilingual ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Kiểu gõ: Telex Tự Do (vieetj → việt)", "Input Method: Telex (vieetj → việt)")
        );
        prop = ibus_property_new("im-telex", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 !self->core.is_vni ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Kiểu gõ: VNI Chuẩn (viet65 → việt)", "Input Method: VNI (viet65 → việt)")
        );
        prop = ibus_property_new("im-vni", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->core.is_vni ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Gõ dấu tự do (SEN Flex)", "Tone-First Typing (SEN Flex)")
        );
        prop = ibus_property_new("sen-flex", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.sen_flex ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Chính tả hiện đại (oà, uý)", "Modern Orthography (oà, uý)")
        );
        prop = ibus_property_new("modern-orthography", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.modern_orthography ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Gõ tắt phụ âm (Quick Telex: cc=ch, gg=gi...)", "Quick Consonants (cc=ch, gg=gi...)")
        );
        prop = ibus_property_new("quick-telex", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.quick_telex ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang,
                     "Telex mở rộng (w → ư sau phụ âm, ddwocj → được)",
                     "Extended Telex (w → ư after consonant, ddwocj → được)")
        );
        prop = ibus_property_new("extended-telex-w", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.extended_telex_w ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);

        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Gõ vần tốc ký cuối từ (-g→-ng, -h, -k)", "Relaxed Coda (-g→-ng, -h, -k)")
        );
        prop = ibus_property_new("relaxed-coda", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.relaxed_coda ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);
    } else if (typing_lang != VIELOTUS_LANG_INDONESIAN) {
        const char *toggle_lbl = (typing_lang == VIELOTUS_LANG_ENGLISH)
            ? vl_ui_tr(ui_lang, "Tự sửa chính tả (Auto-Fix)", "English Auto-Fix")
            : vl_ui_tr(ui_lang, "Tự thêm dấu (Auto-Accent)", "Auto-Accent");
        label = ibus_text_new_from_static_string(toggle_lbl);
        prop = ibus_property_new("latin-auto-accent", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.latin_auto_accent ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);
    }

    label = ibus_text_new_from_static_string(
        vl_ui_tr(ui_lang, "Gõ tắt thông minh (Smart Macro)", "Text Shortcuts (Smart Macro)")
    );
    prop = ibus_property_new("macro-enabled", PROP_TYPE_TOGGLE, label, NULL, NULL,
                             TRUE, TRUE,
                             self->env_cfg.macro_enabled ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                             NULL);
    ibus_prop_list_append(self->prop_list, prop);

    label = ibus_text_new_from_static_string(
        vl_ui_tr(ui_lang, "Chế độ lập trình viên (bỏ qua trong `code`)", "Code / IDE Mode (skip inside `code`)")
    );
    prop = ibus_property_new("developer-mode", PROP_TYPE_TOGGLE, label, NULL, NULL,
                             TRUE, TRUE,
                             self->env_cfg.developer_mode ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                             NULL);
    ibus_prop_list_append(self->prop_list, prop);

    if (has_multi) {
        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Nhớ ngôn ngữ theo từng App", "Remember Language per App")
        );
        prop = ibus_property_new("per-app-language", PROP_TYPE_TOGGLE, label, NULL, NULL,
                                 TRUE, TRUE,
                                 self->env_cfg.per_app_language_memory ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED,
                                 NULL);
        ibus_prop_list_append(self->prop_list, prop);
    }

    gchar *settings_bin = g_file_test("/usr/bin/vielotus-settings", G_FILE_TEST_IS_EXECUTABLE)
        ? g_strdup("/usr/bin/vielotus-settings")
        : g_find_program_in_path("vielotus-settings");
    if (settings_bin) {
        label = ibus_text_new_from_static_string(
            vl_ui_tr(ui_lang, "Bảng cài đặt VieLotus (Settings)...", "VieLotus Settings...")
        );
        prop = ibus_property_new("more-settings", PROP_TYPE_NORMAL, label, "preferences-system", NULL,
                                 TRUE, TRUE, PROP_STATE_UNCHECKED, NULL);
        ibus_prop_list_append(self->prop_list, prop);
        g_free(settings_bin);
    }
}

static gboolean ibus_vielotus_reload_config_if_changed(IBusVieLotusEngine *self) {
    if (!self->core.session) {
        return FALSE;
    }
    const gchar *path = ibus_vielotus_get_config_path(self);
    if (!path) {
        return FALSE;
    }
    vl_file_stamp_t cur_stamp;
    bool app_map_changed = (self->app_langs_path != NULL) &&
                           vl_app_lang_map_reload_if_changed(&self->app_lang_map, self->app_langs_path);
    bool cfg_changed = vl_file_stamp_read(path, &cur_stamp) &&
                       !vl_file_stamp_equals(&cur_stamp, &self->config_stamp);
    if (cfg_changed || app_map_changed) {
        char prev_lang[16];
        int prev_typing = self->core.typing_lang;
        char prev_enabled[48];
        char prev_hotkey[24];
        bool prev_latin_aa = self->env_cfg.latin_auto_accent;
        bool prev_is_vni = self->core.is_vni;
        bool prev_smart_bilingual = self->env_cfg.smart_bilingual;
        bool prev_sen_flex = self->env_cfg.sen_flex;
        bool prev_modern_ortho = self->env_cfg.modern_orthography;
        bool prev_macro = self->env_cfg.macro_enabled;
        bool prev_quick_telex = self->env_cfg.quick_telex;
        bool prev_ext_w = self->env_cfg.extended_telex_w;
        bool prev_relaxed_coda = self->env_cfg.relaxed_coda;
        bool prev_dev_mode = self->env_cfg.developer_mode;
        bool prev_per_app = self->env_cfg.per_app_language_memory;
        vl_safe_strcpy(prev_lang, sizeof(prev_lang), self->env_cfg.ui_language);
        vl_safe_strcpy(prev_enabled, sizeof(prev_enabled), self->env_cfg.enabled_languages);
        vl_safe_strcpy(prev_hotkey, sizeof(prev_hotkey), self->env_cfg.language_switch_hotkey);

        if (cfg_changed) {
            ibus_vielotus_load_user_config(self, true);
        }
        ibus_vielotus_refresh_per_app_override(self);
        ibus_vielotus_apply_config_to_session(self);
        ibus_vielotus_build_prop_list(self);
        if (self->engine_enabled &&
            (strcmp(prev_lang, self->env_cfg.ui_language) != 0 ||
             prev_typing != self->core.typing_lang ||
             strcmp(prev_enabled, self->env_cfg.enabled_languages) != 0 ||
             strcmp(prev_hotkey, self->env_cfg.language_switch_hotkey) != 0 ||
             prev_latin_aa != self->env_cfg.latin_auto_accent ||
             prev_is_vni != self->core.is_vni ||
             prev_smart_bilingual != self->env_cfg.smart_bilingual ||
             prev_sen_flex != self->env_cfg.sen_flex ||
             prev_modern_ortho != self->env_cfg.modern_orthography ||
             prev_macro != self->env_cfg.macro_enabled ||
             prev_quick_telex != self->env_cfg.quick_telex ||
             prev_ext_w != self->env_cfg.extended_telex_w ||
             prev_relaxed_coda != self->env_cfg.relaxed_coda ||
             prev_dev_mode != self->env_cfg.developer_mode ||
             prev_per_app != self->env_cfg.per_app_language_memory)) {
            ibus_engine_register_properties((IBusEngine *)self, self->prop_list);
        }
        /* Propagate backend & settings updates to sibling IBus engine instances */
        for (IBusVieLotusEngine *other = g_engine_list; other != NULL; other = other->next_instance) {
            if (other != self && other->core.session &&
                (app_map_changed || !vl_file_stamp_equals(&other->config_stamp, &self->config_stamp))) {
                if (cfg_changed) {
                    ibus_vielotus_load_user_config(other, true);
                }
                if (other->app_langs_path) {
                    vl_app_lang_map_reload_if_changed(&other->app_lang_map, other->app_langs_path);
                }
                ibus_vielotus_refresh_per_app_override(other);
                ibus_vielotus_apply_config_to_session(other);
                ibus_vielotus_build_prop_list(other);
                if (other->engine_enabled) {
                    ibus_engine_register_properties((IBusEngine *)other, other->prop_list);
                }
            }
        }
        ibus_vielotus_reconcile_uinput();
        return TRUE;
    }
    return FALSE;
}

static void ibus_vielotus_commit_language_selection(
    IBusVieLotusEngine *self,
    IBusEngine *engine,
    int new_lid,
    bool show_osd
) {
    int safe_lid = (new_lid >= 0 && new_lid < 8) ? new_lid : 0;
    uint32_t enabled_mask = vl_parse_enabled_languages_mask(self->env_cfg.enabled_languages) |
                            (1u << (uint32_t)safe_lid);
    vl_format_enabled_languages_csv(
        enabled_mask,
        self->env_cfg.enabled_languages,
        sizeof(self->env_cfg.enabled_languages)
    );

    if (self->env_cfg.per_app_language_memory && self->current_app_key[0] != '\0') {
        ibus_vielotus_ensure_paths(self);
        self->has_per_app_lang_override = true;
        self->per_app_lang_id = safe_lid;
        vl_app_lang_map_set(&self->app_lang_map, self->current_app_key, safe_lid);
        if (self->app_langs_path) {
            (void)vl_app_lang_map_save(&self->app_lang_map, self->app_langs_path);
        }
        ibus_vielotus_apply_config_to_session(self);
    } else {
        self->has_per_app_lang_override = false;
        vl_safe_strcpy(self->env_cfg.typing_language, sizeof(self->env_cfg.typing_language),
                       vl_typing_lang_code(safe_lid));
        ibus_vielotus_apply_config_to_session(self);
        ibus_vielotus_save_user_config(self);
    }

    ibus_vielotus_build_prop_list(self);
    ibus_engine_register_properties(engine, self->prop_list);
    for (IBusVieLotusEngine *other = g_engine_list; other != NULL; other = other->next_instance) {
        if (other != self && other->core.session) {
            if (self->env_cfg.per_app_language_memory && self->current_app_key[0] != '\0') {
                if (other->app_langs_path) {
                    vl_app_lang_map_reload_if_changed(&other->app_lang_map, other->app_langs_path);
                }
                ibus_vielotus_refresh_per_app_override(other);
                ibus_vielotus_apply_config_to_session(other);
            } else {
                ibus_vielotus_load_user_config(other, true);
                ibus_vielotus_refresh_per_app_override(other);
                ibus_vielotus_apply_config_to_session(other);
            }
            ibus_vielotus_build_prop_list(other);
            if (other->engine_enabled) {
                ibus_engine_register_properties((IBusEngine *)other, other->prop_list);
            }
        }
    }
    if (show_osd) {
        ibus_vielotus_show_lang_osd(self, safe_lid);
    }
}

static bool ibus_vielotus_purpose_is_sensitive(guint purpose, guint hints) {
    (void)hints;
    switch (purpose) {
        case IBUS_INPUT_PURPOSE_PASSWORD:
        case IBUS_INPUT_PURPOSE_PIN:
        case IBUS_INPUT_PURPOSE_DIGITS:
        case IBUS_INPUT_PURPOSE_NUMBER:
        case IBUS_INPUT_PURPOSE_PHONE:
        case IBUS_INPUT_PURPOSE_EMAIL:
            return true;
        default:
            /* Keep IBUS_INPUT_PURPOSE_URL active so browser address-bar Vietnamese
             * search queries still compose; scheme/domain tokens (://, mailto:,
             * .tld) are protected at the engine level instead. */
            return false;
    }
}


/* ==========================================================================
 * Direct-Commit IBus Delivery Pipeline (Tier-1 + Space-Clear + Tier-2)
 * ========================================================================== */

static void emit_commit_text(IBusVieLotusEngine *self, const char *utf8) {
    if (!utf8 || !*utf8) {
        return;
    }
    ibus_engine_commit_text(IBUS_ENGINE(self), ibus_text_new_from_string(utf8));
    int64_t now_us = vl_monotonic_us();
    self->last_commit_text_us = now_us;
    self->sur_guard.expect_updates = true;
    self->sur_guard.last_key_time_us = now_us;
}

static void flush_pending_now(IBusVieLotusEngine *self, bool commit_text_if_any) {
    if (self->pending_timer_id != 0) {
        g_source_remove(self->pending_timer_id);
        self->pending_timer_id = 0;
    }
    bool bs_not_sent_yet = (self->pending_bs_count > 0);
    self->pending_bs_count = 0;
    self->pending_bs_after_delay_ms = 0;
    self->expected_uinput_bs_press = 0;
    self->expected_uinput_bs_release = 0;
    self->pending_uinput_total_bs = 0;
    self->expected_uinput_fwd_keyval = 0;
    self->expected_uinput_fwd_until_us = 0;
    vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
    if (self->pending_commit) {
        if (commit_text_if_any && !bs_not_sent_yet && *self->pending_commit) {
            emit_commit_text(self, self->pending_commit);
        }
        g_free(self->pending_commit);
        self->pending_commit = NULL;
    }
    ibus_vielotus_reconcile_uinput();
}

static void engine_sink_commit(void *ctx, const char *utf8) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)ctx;
    if (!utf8 || !*utf8) {
        return;
    }
    if (self->pending_commit != NULL) {
        vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
        gchar *merged = g_strconcat(self->pending_commit, utf8, NULL);
        g_free(self->pending_commit);
        self->pending_commit = merged;
        return;
    }
    emit_commit_text(self, utf8);
}

static void schedule_delayed_commit(IBusVieLotusEngine *self, const char *utf8, guint delay_ms) {
    g_free(self->pending_commit);
    self->pending_commit = g_strdup(utf8 ? utf8 : "");
    if (self->pending_timer_id != 0) {
        g_source_remove(self->pending_timer_id);
    }
    self->pending_timer_id = g_timeout_add(delay_ms, on_pending_commit_timeout, self);
}

static void emit_forwarded_key(IBusVieLotusEngine *self, vl_queued_key_t qk) {
    IBusEngine *engine = IBUS_ENGINE(self);
    uint16_t evdev_code = vl_uinput_map_keysym_to_evdev(qk.keysym, qk.evdev_keycode);
    int64_t now_us = vl_monotonic_us();

    if (self->env_cfg.direct_bs_backend == VL_BS_UINPUT &&
        evdev_code > 0 &&
        !qk.shortcut_mod &&
        vl_uinput_ensure_open(&g_uinput) &&
        vl_uinput_remaining_warmup_ms(&g_uinput, now_us) == 0) {
        bool with_shift = qk.shift_mod || (qk.keysym == VL_KEY_ISO_LEFT_TAB);
        self->expected_uinput_fwd_keyval = qk.keysym;
        self->expected_uinput_fwd_until_us = now_us + VL_UINPUT_FWD_GUARD_US;
        vl_uinput_send_key_code(&g_uinput, evdev_code, 1, with_shift);
        return;
    }

    ibus_engine_forward_key_event(engine, qk.keysym, qk.evdev_keycode, qk.raw_state);
    ibus_engine_forward_key_event(engine, qk.keysym, qk.evdev_keycode, qk.raw_state | IBUS_RELEASE_MASK);
}

static void emit_backspaces_and_schedule_commit(IBusVieLotusEngine *self, int total_bs, guint scaled_delay_ms) {
    IBusEngine *engine = IBUS_ENGINE(self);
    int64_t now_us = vl_monotonic_us();

    if (self->env_cfg.direct_bs_backend == VL_BS_UINPUT) {
        if (vl_uinput_ensure_open(&g_uinput)) {
            uint32_t warmup_ms = vl_uinput_remaining_warmup_ms(&g_uinput, now_us);
            if (warmup_ms > 0) {
                self->pending_bs_count = total_bs;
                self->pending_bs_after_delay_ms = scaled_delay_ms;
                self->synthetic_bs_guard_until_us =
                    now_us + (int64_t)(warmup_ms + VL_UINPUT_ECHO_SAFETY_MS + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                if (self->pending_timer_id != 0) {
                    g_source_remove(self->pending_timer_id);
                }
                self->pending_timer_id = g_timeout_add(warmup_ms, on_pending_bs_timeout, self);
                return;
            }
            if (vl_uinput_send_key_code(&g_uinput, VL_KEY_EVDEV_BACKSPACE, total_bs, false)) {
                self->expected_uinput_bs_press = total_bs;
                self->expected_uinput_bs_release = total_bs;
                self->pending_uinput_total_bs = total_bs;
                guint safety_ms = scaled_delay_ms > VL_UINPUT_ECHO_SAFETY_MS
                    ? scaled_delay_ms
                    : VL_UINPUT_ECHO_SAFETY_MS;
                self->synthetic_bs_guard_until_us =
                    now_us + (int64_t)(safety_ms + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                if (self->pending_timer_id != 0) {
                    g_source_remove(self->pending_timer_id);
                }
                self->pending_timer_id = g_timeout_add(safety_ms, on_pending_commit_timeout, self);
                return;
            }
        }
    }

    self->synthetic_bs_guard_until_us =
        now_us + (int64_t)(scaled_delay_ms + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
    for (int i = 0; i < total_bs; i++) {
        ibus_engine_forward_key_event(engine, IBUS_KEY_BackSpace, VL_BS_KEYCODE_EVDEV, 0);
        ibus_engine_forward_key_event(engine, IBUS_KEY_BackSpace, VL_BS_KEYCODE_EVDEV, IBUS_RELEASE_MASK);
    }

    if (scaled_delay_ms == 0 && self->queue.len == 0) {
        gchar *txt = self->pending_commit;
        self->pending_commit = NULL;
        if (txt && *txt) {
            emit_commit_text(self, txt);
            if (self->tier2_verifier.staged &&
                strcmp(txt, self->tier2_verifier.inserted) == 0 &&
                strcmp(self->core.shadow, self->tier2_verifier.expected) == 0) {
                vl_tier2_verifier_arm_on_commit(
                    &self->tier2_verifier, vl_monotonic_us(), self->sur_cache.seq
                );
            } else {
                vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
            }
        } else {
            vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
        }
        g_free(txt);
    } else {
        guint delay = scaled_delay_ms > 0 ? scaled_delay_ms : 1u;
        if (self->pending_timer_id != 0) {
            g_source_remove(self->pending_timer_id);
        }
        self->pending_timer_id = g_timeout_add(delay, on_pending_commit_timeout, self);
    }
}

static gboolean on_pending_bs_timeout(gpointer user_data) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)user_data;
    self->pending_timer_id = 0;
    int total_bs = self->pending_bs_count;
    guint after_ms = self->pending_bs_after_delay_ms;
    self->pending_bs_count = 0;
    self->pending_bs_after_delay_ms = 0;

    if (total_bs > 0) {
        emit_backspaces_and_schedule_commit(self, total_bs, after_ms);
        return G_SOURCE_REMOVE;
    }
    return on_pending_commit_timeout(user_data);
}

static void schedule_tier2_bs_and_commit_with_probe(
    IBusVieLotusEngine *self,
    int total_bs,
    const char *text,
    bool space_clear,
    const char *probe_prev_shadow
) {
    if (self->pending_timer_id != 0) {
        g_source_remove(self->pending_timer_id);
        self->pending_timer_id = 0;
    }
    self->pending_bs_count = 0;
    self->pending_bs_after_delay_ms = 0;
    self->expected_uinput_bs_press = 0;
    self->expected_uinput_bs_release = 0;
    self->pending_uinput_total_bs = 0;
    self->tier1_probe.probe_pending = false;
    vl_tier2_verifier_cancel_pending(&self->tier2_verifier);

    if (!space_clear &&
        probe_prev_shadow && *probe_prev_shadow &&
        self->sur_guard.client_echo_verified &&
        !self->sur_guard.transient_sink &&
        self->sur_cache.valid &&
        self->purpose != IBUS_INPUT_PURPOSE_TERMINAL) {
        vl_tier2_verifier_stage(
            &self->tier2_verifier,
            probe_prev_shadow,
            total_bs,
            text,
            self->core.shadow
        );
    }

    if (space_clear) {
        total_bs += 1;
        emit_commit_text(self, " ");
    }

    uint32_t scaled_delay_ms = vl_compute_post_bs_delay_ms_adaptive(
        self->env_cfg.direct_bs_delay_us,
        total_bs,
        self->tier2_verifier.adaptive_boost_ms
    );
    int64_t now_us = vl_monotonic_us();
    uint32_t pre_wait_ms = vl_compute_pre_bs_wait_ms(self->last_commit_text_us, now_us, space_clear);

    g_free(self->pending_commit);
    self->pending_commit = g_strdup(text ? text : "");

    if (pre_wait_ms > 0) {
        self->pending_bs_count = total_bs;
        self->pending_bs_after_delay_ms = scaled_delay_ms;
        self->synthetic_bs_guard_until_us =
            now_us + (int64_t)(pre_wait_ms + scaled_delay_ms + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
        self->pending_timer_id = g_timeout_add(pre_wait_ms, on_pending_bs_timeout, self);
        return;
    }

    emit_backspaces_and_schedule_commit(self, total_bs, (guint)scaled_delay_ms);
}

static void schedule_tier2_bs_and_commit(
    IBusVieLotusEngine *self,
    int total_bs,
    const char *text,
    bool space_clear
) {
    schedule_tier2_bs_and_commit_with_probe(self, total_bs, text, space_clear, NULL);
}

static void engine_sink_delete_and_commit(void *ctx, int bs, const char *utf8, const char *prev_shadow) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)ctx;
    IBusEngine *engine = IBUS_ENGINE(self);
    const char *text = utf8 ? utf8 : "";
    const char *match_shadow = (prev_shadow && *prev_shadow) ? prev_shadow : NULL;

    if (bs <= 0) {
        if (*text) {
            engine_sink_commit(self, text);
        }
        return;
    }

    bool has_sur = (engine->client_capabilities & IBUS_CAP_SURROUNDING_TEXT) &&
                   self->purpose != IBUS_INPUT_PURPOSE_TERMINAL &&
                   !self->sur_guard.transient_sink &&
                   self->sur_cache.valid;
    bool needs_space_clear = false;

    if (has_sur && match_shadow) {
        const char *sur_str = self->sur_cache.text;
        uint32_t cursor_pos = self->sur_cache.cursor_pos;
        uint32_t anchor_pos = self->sur_cache.anchor_pos;

        needs_space_clear = vl_sur_guard_needs_space_clear(
            &self->sur_guard, sur_str, cursor_pos, anchor_pos, match_shadow, bs
        );

        if (!needs_space_clear &&
            !self->tier1_probe.failed &&
            self->env_cfg.direct_bs_backend == VL_BS_AUTO &&
            sur_str && cursor_pos == anchor_pos &&
            vl_surrounding_matches_tail(sur_str, cursor_pos, match_shadow, bs)) {
            vl_tier1_probe_arm(
                &self->tier1_probe,
                match_shadow,
                bs,
                text,
                self->core.shadow,
                vl_monotonic_us(),
                self->sur_cache.seq
            );
            ibus_engine_delete_surrounding_text(engine, -bs, (guint)bs);
            if (*text) {
                emit_commit_text(self, text);
            }
            return;
        }
    }

    schedule_tier2_bs_and_commit_with_probe(self, bs, text, needs_space_clear, match_shadow);
}

static gboolean on_pending_commit_timeout(gpointer user_data) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)user_data;
    self->pending_timer_id = 0;
    self->pending_bs_count = 0;
    self->pending_bs_after_delay_ms = 0;
    self->expected_uinput_bs_press = 0;
    self->expected_uinput_bs_release = 0;
    self->pending_uinput_total_bs = 0;

    gchar *initial = self->pending_commit;
    self->pending_commit = NULL;

    vl_drain_result_t res;
    vl_drain_batch_step(&self->core, &self->queue, initial, &res);
    g_free(initial);

    if (res.has_reschedule_bs) {
        vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
        engine_sink_delete_and_commit(self, res.reschedule_bs, res.reschedule_text, NULL);
    } else {
        if (res.commit_len > 0) {
            emit_commit_text(self, res.commit_out);
            int64_t commit_now = vl_monotonic_us();
            if (self->tier2_verifier.staged &&
                !res.has_forward_key &&
                self->queue.len == 0 &&
                strcmp(res.commit_out, self->tier2_verifier.inserted) == 0 &&
                strcmp(self->core.shadow, self->tier2_verifier.expected) == 0) {
                vl_tier2_verifier_arm_on_commit(
                    &self->tier2_verifier, commit_now, self->sur_cache.seq
                );
            } else {
                vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
            }
            int64_t guard_end = commit_now + (int64_t)VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS * 1000LL;
            if (guard_end > self->synthetic_bs_guard_until_us) {
                self->synthetic_bs_guard_until_us = guard_end;
            }
        } else {
            vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
        }
        if (res.has_forward_key) {
            emit_forwarded_key(self, res.forward_key);
        }
        if (res.need_post_commit_tick) {
            schedule_delayed_commit(self, "", VL_POST_COMMIT_FORWARD_DELAY_MS);
        }
    }
    ibus_vielotus_reconcile_uinput();

    return G_SOURCE_REMOVE;
}

static void engine_maybe_heal_failed_tier1(
    IBusVieLotusEngine *self,
    const char *sur_str,
    uint32_t cursor_pos,
    uint32_t anchor_pos,
    uint64_t sur_seq
) {
    bool needs_heal = false;
    bool tripped = vl_tier1_probe_observe(
        &self->tier1_probe, sur_str, cursor_pos, anchor_pos, vl_monotonic_us(), sur_seq, &needs_heal
    );
    if (!tripped) {
        return;
    }
    if (needs_heal &&
        self->pending_commit == NULL &&
        self->queue.len == 0 &&
        self->tier1_probe.orig_bs > 0 &&
        self->tier1_probe.inserted[0] != '\0' &&
        strcmp(self->core.shadow, self->tier1_probe.expected) == 0) {
        int ins_cp = (int)vl_utf8_codepoint_count(self->tier1_probe.inserted);
        int heal_bs = self->tier1_probe.heal_bs > 0
            ? self->tier1_probe.heal_bs
            : (self->tier1_probe.orig_bs + ins_cp);
        bool use_sc = (cursor_pos != anchor_pos) ||
                      vl_utf8_suffix_looks_like_autocomplete(
                          vl_extract_suffix_after_cursor(sur_str, cursor_pos));
        schedule_tier2_bs_and_commit(self, heal_bs, self->tier1_probe.inserted, use_sc);
    }
}

/* ==========================================================================
 * IBus Engine Signal Handlers (Zero Preedit Calls)
 * ========================================================================== */

static void ibus_vielotus_engine_set_surrounding_text(
    IBusEngine *engine,
    IBusText *text,
    guint cursor_pos,
    guint anchor_pos
) {
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->set_surrounding_text) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->set_surrounding_text(
            engine, text, cursor_pos, anchor_pos
        );
    }
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    if (self->purpose == IBUS_INPUT_PURPOSE_TERMINAL ||
        self->core.is_sensitive_field ||
        self->core.active_presentation_mode == VL_PRESENTATION_PASSTHROUGH) {
        return;
    }

    const char *sur_str = text ? ibus_text_get_text(text) : "";
    vl_sur_cache_set(&self->sur_cache, sur_str, (uint32_t)cursor_pos, (uint32_t)anchor_pos);
    int64_t now_us = vl_monotonic_us();


    engine_maybe_heal_failed_tier1(self, sur_str, (uint32_t)cursor_pos, (uint32_t)anchor_pos, self->sur_cache.seq);
    if (self->sur_guard.client_echo_verified && !self->sur_guard.transient_sink) {
        (void)vl_tier2_verifier_observe(
            &self->tier2_verifier, sur_str, (uint32_t)cursor_pos, (uint32_t)anchor_pos, now_us, self->sur_cache.seq
        );
    }

    bool in_flight = (self->pending_commit != NULL) ||
                     (self->synthetic_bs_guard_until_us > 0 && now_us < self->synthetic_bs_guard_until_us);
    bool was_transient = self->sur_guard.transient_sink;
    bool did_reset = vl_sur_guard_on_update(
        &self->sur_guard,
        &self->core,
        sur_str,
        (uint32_t)cursor_pos,
        (uint32_t)anchor_pos,
        in_flight,
        now_us
    );
    (void)was_transient;
    (void)did_reset;
    if (self->sur_guard.transient_sink) {
        self->tier1_probe.failed = true;
        self->tier1_probe.probe_pending = false;
        vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
    }
}

static bool ibus_vielotus_handle_suspend_or_stale_state(
    IBusVieLotusEngine *self,
    int64_t now_us
) {
    if (!self) return false;
    if (vl_suspend_tracker_check(&g_suspend_tracker)) {
        if (g_uinput.initialized) {
            vl_uinput_close(&g_uinput);
        }
    }
    if (self->seen_wake_gen != g_suspend_tracker.wake_generation) {
        self->seen_wake_gen = g_suspend_tracker.wake_generation;
        self->synthetic_bs_guard_until_us = 0;
        self->lang_hotkey_held_keyval = 0;
        flush_pending_now(self, false);
        vl_key_queue_clear(&self->queue);
        vl_direct_core_reset(&self->core);
        if (self->core.session) {
            vielotus_append_context(self->core.session, "");
        }
        vl_sur_cache_clear(&self->sur_cache);
        vl_sur_guard_clear(&self->sur_guard);
        vl_tier1_probe_clear(&self->tier1_probe);
        vl_tier2_verifier_clear(&self->tier2_verifier);
        ibus_vielotus_reload_config_if_changed(self);
        ibus_vielotus_reload_auxiliary_data(self);
        self->last_key_event_us = now_us;
        return true;
    }
    if (vl_barrier_is_stale(self->last_key_event_us, now_us)) {
        self->lang_hotkey_held_keyval = 0;
        if (self->expected_uinput_bs_press > 0 ||
            self->expected_uinput_bs_release > 0 ||
            self->expected_uinput_fwd_keyval != 0 ||
            self->pending_commit != NULL) {
            self->synthetic_bs_guard_until_us = 0;
            flush_pending_now(self, false);
            vl_key_queue_clear(&self->queue);
            vl_direct_core_reset(&self->core);
        }
    }
    return false;
}

static gboolean ibus_vielotus_engine_process_key_event(
    IBusEngine *engine,
    guint keyval,
    guint keycode,
    guint state
) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    int64_t event_now_us = vl_monotonic_us();
    (void)ibus_vielotus_handle_suspend_or_stale_state(self, event_now_us);
    self->last_key_event_us = event_now_us;

    /* 1. Handle synthetic /dev/uinput BackSpace echoes (press + release barrier) */
    if (keyval == IBUS_KEY_BackSpace) {
        if ((state & IBUS_RELEASE_MASK) == 0 && self->expected_uinput_bs_press > 0) {
            self->expected_uinput_bs_press--;
            guint press_fallback_ms = 0;
            if (self->expected_uinput_bs_press == 0 && self->pending_commit != NULL) {
                guint post_ms = vl_uinput_compute_post_barrier_ms(self->pending_uinput_total_bs);
                press_fallback_ms = post_ms + VL_UINPUT_PRESS_ONLY_EXTRA_MS;
                int64_t now_us = vl_monotonic_us();
                self->synthetic_bs_guard_until_us =
                    now_us + (int64_t)(press_fallback_ms + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                if (self->pending_timer_id != 0) {
                    g_source_remove(self->pending_timer_id);
                }
                self->pending_timer_id = g_timeout_add(press_fallback_ms, on_pending_commit_timeout, self);
            }
            return FALSE;
        }
        if ((state & IBUS_RELEASE_MASK) != 0 && self->expected_uinput_bs_release > 0) {
            self->expected_uinput_bs_release--;
            if (self->expected_uinput_bs_release == 0 && self->pending_commit != NULL) {
                guint post_ms = vl_uinput_compute_post_barrier_ms(self->pending_uinput_total_bs);
                int64_t now_us = vl_monotonic_us();
                self->synthetic_bs_guard_until_us =
                    now_us + (int64_t)(post_ms + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                if (self->pending_timer_id != 0) {
                    g_source_remove(self->pending_timer_id);
                }
                self->pending_timer_id = g_timeout_add(post_ms, on_pending_commit_timeout, self);
            }
            return FALSE;
        }
    }

    /* 2. Handle synthetic /dev/uinput deferred key echoes (e.g. Enter/Tab after commit) */
    if (self->expected_uinput_fwd_keyval != 0 && keyval == self->expected_uinput_fwd_keyval) {
        int64_t now_us = vl_monotonic_us();
        if (now_us < self->expected_uinput_fwd_until_us) {
            if ((state & IBUS_RELEASE_MASK) == 0) {
                self->expected_uinput_fwd_keyval = 0;
                self->expected_uinput_fwd_until_us = 0;
                ibus_vielotus_reconcile_uinput();
            }
            return FALSE;
        }
        self->expected_uinput_fwd_keyval = 0;
        self->expected_uinput_fwd_until_us = 0;
        ibus_vielotus_reconcile_uinput();
    }

    if (state & IBUS_RELEASE_MASK) {
        if (self->lang_hotkey_held_keyval != 0 &&
            (keyval == self->lang_hotkey_held_keyval ||
             keyval == (self->lang_hotkey_held_keyval ^ 0x20u) ||
             vl_is_modifier_or_lock_keysym((uint32_t)keyval))) {
            self->lang_hotkey_held_keyval = 0;
        }
        return FALSE;
    }

    const bool ctrl_mod = (state & IBUS_CONTROL_MASK) != 0;
    const bool shift_mod = (state & IBUS_SHIFT_MASK) != 0;
    const bool alt_mod = (state & IBUS_MOD1_MASK) != 0;
    const bool super_meta_mod = (state & (IBUS_MOD4_MASK | IBUS_SUPER_MASK | IBUS_META_MASK | IBUS_HYPER_MASK)) != 0;
    bool has_shortcut = ctrl_mod || alt_mod || super_meta_mod;
    uint32_t uni_cp = (uint32_t)ibus_keyval_to_unicode(keyval);
    uint16_t evdev_code = (keycode >= 1u && keycode <= 127u) ? (uint16_t)keycode : 0u;

    /* Quick language cycle hotkey (active only when >= 2 languages enabled).
     * Check fresh config BEFORE matching so hotkey/enabled-language changes made in
     * vielotus-settings apply immediately on the very first keypress in the same window. */
    if (!self->core.is_sensitive_field &&
        self->core.active_presentation_mode != VL_PRESENTATION_PASSTHROUGH &&
        (ctrl_mod || alt_mod) &&
        !vl_is_modifier_or_lock_keysym((uint32_t)keyval)) {
        ibus_vielotus_reload_config_if_changed(self);
        uint32_t enabled_mask = vl_parse_enabled_languages_mask(self->env_cfg.enabled_languages) |
                                (1u << (uint32_t)self->core.typing_lang);
        if (vl_enabled_languages_has_multiple(enabled_mask) &&
            vl_matches_lang_switch_hotkey(
                self->env_cfg.language_switch_hotkey,
                (uint32_t)keyval,
                ctrl_mod,
                shift_mod,
                alt_mod,
                super_meta_mod
            )) {
            if (self->lang_hotkey_held_keyval == 0) {
                self->lang_hotkey_held_keyval = keyval;
                flush_pending_now(self, true);
                vl_key_queue_clear(&self->queue);
                vl_direct_core_reset(&self->core);
                int next_lid = vl_cycle_next_enabled_language(self->core.typing_lang, enabled_mask);
                ibus_vielotus_commit_language_selection(self, engine, next_lid, true);
            }
            return TRUE;
        }
    }

    /* 3. Strict FIFO queue while delayed BS->commit burst is in flight */
    if (self->pending_commit != NULL) {
        if (vl_key_queue_push(&self->queue, keyval, evdev_code, uni_cp, shift_mod, has_shortcut, state)) {
            return TRUE;
        }
        flush_pending_now(self, true);
    }

    if (!vl_is_modifier_or_lock_keysym((uint32_t)keyval)) {
        int64_t now_us = vl_monotonic_us();

        /* Low-overhead idle hot-reload when switching settings in same window */
        if (self->core.shadow[0] == '\0' &&
            (!self->core.session || !vielotus_is_composing(self->core.session)) &&
            (now_us - self->last_cfg_poll_us) >= VL_CONFIG_POLL_INTERVAL_US) {
            self->last_cfg_poll_us = now_us;
            ibus_vielotus_reload_config_if_changed(self);
            ibus_vielotus_reload_auxiliary_data(self);
        }

        bool has_sur = (engine->client_capabilities & IBUS_CAP_SURROUNDING_TEXT) &&
                       self->purpose != IBUS_INPUT_PURPOSE_TERMINAL &&
                       !self->core.is_sensitive_field &&
                       self->core.active_presentation_mode != VL_PRESENTATION_PASSTHROUGH &&
                       !self->sur_guard.transient_sink &&
                       self->sur_cache.valid;

        if (!has_shortcut && !vl_direct_key_is_navigation_reset(keyval) && !vl_direct_key_is_ime_switch(keyval) && has_sur) {
            const char *sur_str = self->sur_cache.text;
            uint32_t cursor_pos = self->sur_cache.cursor_pos;
            uint32_t anchor_pos = self->sur_cache.anchor_pos;
            engine_maybe_heal_failed_tier1(self, sur_str, cursor_pos, anchor_pos, self->sur_cache.seq);
            if (self->pending_commit != NULL) {
                if (vl_key_queue_push(&self->queue, keyval, evdev_code, uni_cp, shift_mod, has_shortcut, state)) {
                    return TRUE;
                }
                flush_pending_now(self, true);
            }
            vl_sur_guard_before_key(
                &self->sur_guard,
                &self->core,
                keyval,
                sur_str,
                cursor_pos,
                anchor_pos,
                now_us
            );

            bool is_numpad_digit = vl_is_numpad_digit_keysym((uint32_t)keyval);
            if (sur_str && *sur_str && !is_numpad_digit &&
                !(self->core.developer_mode && vl_dev_code_is_bypassing(&self->core.dev_code)) &&
                keyval >= 32 && keyval < 127) {
                int32_t del_offset = 0;
                uint32_t del_len = 0;
                char commit_buf[VL_SHADOW_MAX];
                if (vl_direct_try_adopt_surrounding_modifier(
                        &self->core, keyval, sur_str, cursor_pos, anchor_pos,
                        &del_offset, &del_len, commit_buf, sizeof(commit_buf))) {
                    bool suspect_ac = self->sur_guard.autocomplete_suspected &&
                                      vl_utf8_suffix_looks_like_autocomplete(
                                          vl_extract_suffix_after_cursor(sur_str, cursor_pos));
                    bool can_direct_sur_del = !suspect_ac &&
                                              !self->tier1_probe.failed &&
                                              self->env_cfg.direct_bs_backend == VL_BS_AUTO &&
                                              (engine->client_capabilities & IBUS_CAP_SURROUNDING_TEXT) &&
                                              self->purpose != IBUS_INPUT_PURPOSE_TERMINAL;
                    if (can_direct_sur_del) {
                        size_t sur_cp = vl_utf8_codepoint_count(sur_str);
                        if (del_len > 0 && del_offset <= 0 &&
                            del_offset >= -(int32_t)del_len) {
                            uint32_t left_del = (uint32_t)(-del_offset);
                            uint32_t right_del = del_len - left_del;
                            if (cursor_pos >= left_del &&
                                (size_t)cursor_pos + (size_t)right_del <= sur_cp) {
                                if (right_del == 0) {
                                    const char *slice_start = vl_utf8_offset_ptr(sur_str, (size_t)(cursor_pos - del_len));
                                    const char *slice_end = vl_utf8_offset_ptr(sur_str, (size_t)cursor_pos);
                                    size_t sl_bytes = (size_t)(slice_end - slice_start);
                                    char prev_slice[VL_SHADOW_MAX];
                                    if (sl_bytes >= sizeof(prev_slice)) sl_bytes = sizeof(prev_slice) - 1;
                                    memcpy(prev_slice, slice_start, sl_bytes);
                                    prev_slice[sl_bytes] = '\0';
                                    vl_tier1_probe_arm(
                                        &self->tier1_probe,
                                        prev_slice,
                                        (int)del_len,
                                        commit_buf,
                                        self->core.shadow,
                                        now_us,
                                        self->sur_cache.seq
                                    );
                                } else {
                                    /* Cross-cursor replacement (`h|oa` + `f` -> `hòa`) spans right of
                                     * the caret, so disarm left-only Tier-1 probe expectations. */
                                    self->tier1_probe.probe_pending = false;
                                }
                                self->sur_guard.expect_updates = true;
                                self->sur_guard.last_key_time_us = now_us;
                                ibus_engine_delete_surrounding_text(engine, (gint)del_offset, (guint)del_len);
                                if (commit_buf[0] != '\0') {
                                    emit_commit_text(self, commit_buf);
                                }
                                return TRUE;
                            }
                        }
                    }
                    if (del_offset == -(int32_t)del_len && del_len > 0) {
                        self->sur_guard.expect_updates = true;
                        self->sur_guard.last_key_time_us = now_us;
                        schedule_tier2_bs_and_commit(self, (int)del_len, commit_buf, suspect_ac);
                        return TRUE;
                    }
                    vl_direct_core_reset(&self->core);
                }
            }
        }

        if (has_shortcut || vl_direct_key_is_navigation_reset(keyval) || vl_direct_key_is_ime_switch(keyval)) {
            self->sur_guard.expect_updates = false;
        } else {
            self->sur_guard.expect_updates = true;
            self->sur_guard.last_key_time_us = now_us;
        }
    }

    const vl_direct_sink_t sink = {
        engine_sink_commit,
        engine_sink_delete_and_commit
    };
    bool consumed = vl_direct_core_process_key(
        &self->core, keyval, uni_cp, has_shortcut, &sink, self, false
    );

    if (!consumed &&
        (has_shortcut ||
         vl_direct_key_is_navigation_reset(keyval) ||
         vl_direct_key_is_ime_switch(keyval) ||
         vl_direct_key_is_boundary_commit(keyval) ||
         keyval == VL_KEY_BACKSPACE)) {
        /* Passed-through Return/Tab/Delete/BackSpace/navigation mutates host text
         * asynchronously; invalidate cached surrounding text until the app sends
         * an updated snapshot (prevents LibreOffice Wayland stale-line adoption). */
        vl_sur_cache_clear(&self->sur_cache);
    }

    if (!consumed && self->pending_commit != NULL) {
        if (vl_key_queue_push(&self->queue, keyval, evdev_code, uni_cp, shift_mod, has_shortcut, state)) {
            return TRUE;
        }
        flush_pending_now(self, true);
    }
    return consumed ? TRUE : FALSE;
}

static void ibus_vielotus_handle_focus_in_common(IBusEngine *engine, const gchar *client_id) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    int64_t now_us = vl_monotonic_us();
    int prev_tid_before_wake = self->core.typing_lang;
    bool woke_from_suspend = ibus_vielotus_handle_suspend_or_stale_state(self, now_us);
    /* Chromium/Chrome on Wayland can emit transient zwp_text_input_v3 disable/enable
     * cycles during synthetic Backspace edits inside rich DOM editors (e.g. Froala).
     * Preserve in-flight pending commit & queued keystrokes across that millisecond flicker. */
    if (!woke_from_suspend &&
        vl_should_ignore_engine_reset(
            self->pending_commit != NULL,
            self->synthetic_bs_guard_until_us,
            now_us)) {
        return;
    }
    flush_pending_now(self, false);
    vl_key_queue_clear(&self->queue);
    self->synthetic_bs_guard_until_us = 0;
    vl_direct_core_reset(&self->core);
    vl_sur_cache_clear(&self->sur_cache);
    vl_sur_guard_clear(&self->sur_guard);
    vl_tier1_probe_clear(&self->tier1_probe);
    vl_tier2_verifier_clear(&self->tier2_verifier);

    guint purpose = IBUS_INPUT_PURPOSE_FREE_FORM;
    guint hints = IBUS_INPUT_HINT_NONE;
    ibus_engine_get_content_type(engine, &purpose, &hints);
    self->purpose = purpose;
    self->core.is_sensitive_field = ibus_vielotus_purpose_is_sensitive(purpose, hints);

    self->last_cfg_poll_us = vl_monotonic_us();
    const char *app_candidate = (client_id && client_id[0] != '\0') ? client_id : getenv("VIELOTUS_APP_ID");
    if (!vl_normalize_app_lang_key(app_candidate, self->current_app_key, sizeof(self->current_app_key))) {
        self->current_app_key[0] = '\0';
    }
    if (!self->engine_enabled) {
        self->engine_enabled = true;
        ibus_vielotus_load_user_config(self, true);
        ibus_vielotus_reload_auxiliary_data(self);
        ibus_vielotus_refresh_per_app_override(self);
        ibus_vielotus_apply_config_to_session(self);
        ibus_vielotus_build_prop_list(self);
    } else {
        ibus_vielotus_reload_config_if_changed(self);
        ibus_vielotus_reload_auxiliary_data(self);
        ibus_vielotus_refresh_per_app_override(self);
        ibus_vielotus_apply_config_to_session(self);
        if (woke_from_suspend || self->core.typing_lang != prev_tid_before_wake) {
            ibus_vielotus_build_prop_list(self);
        }
    }
    self->core.active_presentation_mode = ibus_vielotus_resolve_client_mode(self, client_id);


    if (self->prop_list) {
        ibus_engine_register_properties(engine, self->prop_list);
    }

    if (!self->core.is_sensitive_field &&
        (engine->client_capabilities & IBUS_CAP_SURROUNDING_TEXT)) {
        IBusText *stext = NULL;
        guint cursor_pos = 0;
        guint anchor_pos = 0;
        ibus_engine_get_surrounding_text(engine, &stext, &cursor_pos, &anchor_pos);
        if (stext) {
            const char *txt = ibus_text_get_text(stext);
            if (txt) {
                size_t len = vl_utf8_codepoint_count(txt);
                if ((size_t)cursor_pos <= len && (size_t)anchor_pos <= len) {
                    vl_sur_cache_set(&self->sur_cache, txt, (uint32_t)cursor_pos, (uint32_t)anchor_pos);
                    self->sur_guard.last_text = vl_strdup_safe(txt);
                    self->sur_guard.last_suffix = vl_strdup_safe(
                        vl_extract_suffix_after_cursor(txt, (uint32_t)cursor_pos));
                    self->sur_guard.last_cursor = (uint32_t)cursor_pos;
                    self->sur_guard.last_anchor = (uint32_t)anchor_pos;
                    self->sur_guard.has_last = true;
                }
                if (cursor_pos > 0 && cursor_pos == anchor_pos && (size_t)cursor_pos <= len) {
                    const char *end = vl_utf8_offset_ptr(txt, (size_t)cursor_pos);
                    size_t bytes = (size_t)(end - txt);
                    if (bytes > 256) {
                        const char *win = end - 256;
                        while (win < end && ((*win & 0xC0) == 0x80)) win++;
                        bytes = (size_t)(end - win);
                        gchar *prefix = g_strndup(win, (gsize)bytes);
                        vielotus_sync_armed_word(self->core.session, prefix);
                        g_free(prefix);
                    } else {
                        gchar *prefix = g_strndup(txt, (gsize)bytes);
                        vielotus_sync_armed_word(self->core.session, prefix);
                        g_free(prefix);
                    }
                }
            }
            g_object_unref(stext);
        }
    }

}

static void ibus_vielotus_engine_focus_in(IBusEngine *engine) {
    ibus_vielotus_handle_focus_in_common(engine, NULL);
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_in) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_in(engine);
    }
}

static void ibus_vielotus_handle_focus_out_common(IBusEngine *engine) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    int64_t now_us = vl_monotonic_us();
    if (vl_should_ignore_engine_reset(
            self->pending_commit != NULL,
            self->synthetic_bs_guard_until_us,
            now_us)) {
        return;
    }
    self->synthetic_bs_guard_until_us = 0;
    self->lang_hotkey_held_keyval = 0;
    flush_pending_now(self, true);
    vl_key_queue_clear(&self->queue);
    self->core.is_sensitive_field = false;
    self->core.active_presentation_mode = VL_PRESENTATION_AUTOMATIC;
    vl_direct_core_reset(&self->core);
    if (self->core.session) {
        vielotus_append_context(self->core.session, "");
    }
    vl_sur_cache_clear(&self->sur_cache);
    vl_sur_guard_clear(&self->sur_guard);
    vl_tier1_probe_clear(&self->tier1_probe);
    vl_tier2_verifier_clear(&self->tier2_verifier);
}

static void ibus_vielotus_engine_focus_out(IBusEngine *engine) {
    ibus_vielotus_handle_focus_out_common(engine);
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_out) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_out(engine);
    }
}

#if IBUS_CHECK_VERSION(1, 5, 27)
static GObject *ibus_vielotus_engine_constructor(
    GType type,
    guint n_construct_params,
    GObjectConstructParam *construct_params
) {
    for (guint i = 0; i < n_construct_params; i++) {
        if (construct_params[i].pspec &&
            g_strcmp0(construct_params[i].pspec->name, "has-focus-id") == 0) {
            g_value_set_boolean(construct_params[i].value, TRUE);
        }
    }
    GObject *obj = G_OBJECT_CLASS(ibus_vielotus_engine_parent_class)->constructor(
        type, n_construct_params, construct_params
    );
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)obj;
    ibus_vielotus_load_user_config(self, true);
    ibus_vielotus_reload_auxiliary_data(self);
    ibus_vielotus_build_prop_list(self);
    return obj;
}

static void ibus_vielotus_engine_focus_in_id(
    IBusEngine *engine,
    const gchar *object_path,
    const gchar *client
) {
    ibus_vielotus_handle_focus_in_common(engine, client);
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_in_id) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_in_id(engine, object_path, client);
    }
}

static void ibus_vielotus_engine_focus_out_id(
    IBusEngine *engine,
    const gchar *object_path
) {
    ibus_vielotus_handle_focus_out_common(engine);
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_out_id) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->focus_out_id(engine, object_path);
    }
}
#endif

static void ibus_vielotus_engine_reset(IBusEngine *engine) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    int64_t now_us = vl_monotonic_us();
    if (vl_should_ignore_engine_reset(
            self->pending_commit != NULL,
            self->synthetic_bs_guard_until_us,
            now_us)) {
        if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->reset) {
            IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->reset(engine);
        }
        return;
    }


    flush_pending_now(self, true);
    vl_key_queue_clear(&self->queue);
    vl_direct_core_reset(&self->core);
    if (self->core.session) {
        vielotus_append_context(self->core.session, "");
    }
    vl_sur_cache_clear(&self->sur_cache);
    bool prev_transient_sink = self->sur_guard.transient_sink;
    vl_sur_guard_clear(&self->sur_guard);
    self->sur_guard.transient_sink = prev_transient_sink;
    self->tier1_probe.probe_pending = false;
    vl_tier2_verifier_cancel_pending(&self->tier2_verifier);
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->reset) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->reset(engine);
    }
}

static void ibus_vielotus_engine_enable(IBusEngine *engine) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    (void)ibus_vielotus_handle_suspend_or_stale_state(self, vl_monotonic_us());
    self->engine_enabled = true;
    ibus_vielotus_load_user_config(self, true);
    ibus_vielotus_reload_auxiliary_data(self);
    ibus_vielotus_refresh_per_app_override(self);
    ibus_vielotus_apply_config_to_session(self);
    ibus_vielotus_build_prop_list(self);
    ibus_engine_register_properties(engine, self->prop_list);

    flush_pending_now(self, false);
    vl_key_queue_clear(&self->queue);
    vl_direct_core_reset(&self->core);
    if (self->core.session) {
        vielotus_append_context(self->core.session, "");
    }
    if (engine->client_capabilities & IBUS_CAP_SURROUNDING_TEXT) {
        ibus_engine_get_surrounding_text(engine, NULL, NULL, NULL);
    }
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->enable) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->enable(engine);
    }
}

static void ibus_vielotus_engine_disable(IBusEngine *engine) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    self->engine_enabled = false;
    self->synthetic_bs_guard_until_us = 0;
    self->lang_hotkey_held_keyval = 0;
    flush_pending_now(self, true);
    vl_key_queue_clear(&self->queue);
    self->core.is_sensitive_field = false;
    vl_direct_core_reset(&self->core);
    if (self->core.session) {
        vielotus_append_context(self->core.session, "");
    }
    vl_sur_cache_clear(&self->sur_cache);
    vl_sur_guard_clear(&self->sur_guard);
    vl_tier1_probe_clear(&self->tier1_probe);
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->disable) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->disable(engine);
    }
}

static void ibus_vielotus_engine_set_content_type(
    IBusEngine *engine,
    guint purpose,
    guint hints
) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    self->purpose = purpose;
    bool is_sensitive = ibus_vielotus_purpose_is_sensitive(purpose, hints);
    self->core.is_sensitive_field = is_sensitive;
    if (is_sensitive) {
        self->synthetic_bs_guard_until_us = 0;
        flush_pending_now(self, false);
        vl_key_queue_clear(&self->queue);
        vl_direct_core_reset(&self->core);
        if (self->core.session) {
            vielotus_append_context(self->core.session, "");
        }
        vl_sur_cache_clear(&self->sur_cache);
        vl_sur_guard_clear(&self->sur_guard);
        vl_tier1_probe_clear(&self->tier1_probe);
    }
    if (IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->set_content_type) {
        IBUS_ENGINE_CLASS(ibus_vielotus_engine_parent_class)->set_content_type(engine, purpose, hints);
    }
}

static void ibus_vielotus_engine_property_activate(
    IBusEngine *engine,
    const gchar *prop_name,
    guint prop_state
) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)engine;
    if (!prop_name) {
        return;
    }


    if (g_strcmp0(prop_name, "more-settings") == 0) {
        if (g_file_test("/usr/bin/vielotus-settings", G_FILE_TEST_IS_EXECUTABLE)) {
            g_spawn_command_line_async("/usr/bin/vielotus-settings", NULL);
        } else {
            g_spawn_command_line_async("vielotus-settings", NULL);
        }
        return;
    }

    if (strncmp(prop_name, "clipboard-", 10) == 0) {
        const char *mode_arg = prop_name + 10;
        const char *bin = g_file_test("/usr/bin/vielotus-settings", G_FILE_TEST_IS_EXECUTABLE)
            ? "/usr/bin/vielotus-settings"
            : "vielotus-settings";
        gchar *argv_clip[4] = { (gchar *)bin, (gchar *)"--convert-clipboard", (gchar *)mode_arg, NULL };
        GError *err = NULL;
        if (!g_spawn_async(NULL, argv_clip, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &err)) {
            if (err) g_error_free(err);
        }
        return;
    }

    bool checked = (prop_state == PROP_STATE_CHECKED);
    bool updated = false;

    if (g_strcmp0(prop_name, "InputMode") == 0) {
        uint32_t enabled_mask = vl_parse_enabled_languages_mask(self->env_cfg.enabled_languages) |
                                (1u << (uint32_t)self->core.typing_lang);
        if (vl_enabled_languages_has_multiple(enabled_mask)) {
            flush_pending_now(self, true);
            vl_key_queue_clear(&self->queue);
            vl_direct_core_reset(&self->core);
            int next_lid = vl_cycle_next_enabled_language(self->core.typing_lang, enabled_mask);
            ibus_vielotus_commit_language_selection(self, engine, next_lid, false);
        }
        return;
    }

    if (strncmp(prop_name, "lang-", 5) == 0 && prop_state == PROP_STATE_CHECKED) {
        int new_lid = vl_typing_lang_to_id(prop_name + 5);
        flush_pending_now(self, true);
        vl_key_queue_clear(&self->queue);
        vl_direct_core_reset(&self->core);
        ibus_vielotus_commit_language_selection(self, engine, new_lid, false);
        return;
    } else if (g_strcmp0(prop_name, "per-app-language") == 0) {
        self->env_cfg.per_app_language_memory = checked;
        if (!checked) {
            self->has_per_app_lang_override = false;
        } else {
            ibus_vielotus_reload_auxiliary_data(self);
            ibus_vielotus_refresh_per_app_override(self);
        }
        updated = true;
    } else if (g_strcmp0(prop_name, "latin-auto-accent") == 0) {
        self->env_cfg.latin_auto_accent = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "im-telex") == 0 && prop_state == PROP_STATE_CHECKED) {
        self->core.is_vni = false;
        updated = true;
    } else if (g_strcmp0(prop_name, "im-vni") == 0 && prop_state == PROP_STATE_CHECKED) {
        self->core.is_vni = true;
        updated = true;
    } else if (g_strcmp0(prop_name, "smart-bilingual") == 0) {
        self->env_cfg.smart_bilingual = checked;
        flush_pending_now(self, true);
        vl_key_queue_clear(&self->queue);
        vl_direct_core_reset(&self->core);
        updated = true;
    } else if (g_strcmp0(prop_name, "sen-flex") == 0) {
        self->env_cfg.sen_flex = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "modern-orthography") == 0) {
        self->env_cfg.modern_orthography = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "macro-enabled") == 0) {
        self->env_cfg.macro_enabled = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "quick-telex") == 0) {
        self->env_cfg.quick_telex = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "extended-telex-w") == 0) {
        self->env_cfg.extended_telex_w = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "relaxed-coda") == 0) {
        self->env_cfg.relaxed_coda = checked;
        updated = true;
    } else if (g_strcmp0(prop_name, "developer-mode") == 0) {
        self->env_cfg.developer_mode = checked;
        updated = true;
    }

    if (updated) {
        ibus_vielotus_apply_config_to_session(self);
        ibus_vielotus_save_user_config(self);
        ibus_vielotus_build_prop_list(self);
        ibus_engine_register_properties(engine, self->prop_list);
        for (IBusVieLotusEngine *other = g_engine_list; other != NULL; other = other->next_instance) {
            if (other != self && other->core.session) {
                ibus_vielotus_load_user_config(other, true);
                ibus_vielotus_build_prop_list(other);
                if (other->engine_enabled) {
                    ibus_engine_register_properties((IBusEngine *)other, other->prop_list);
                }
            }
        }
    }
}

static void ibus_vielotus_engine_init(IBusVieLotusEngine *self) {
    memset(&self->sur_cache, 0, sizeof(self->sur_cache));
    memset(&self->sur_guard, 0, sizeof(self->sur_guard));
    memset(&self->tier1_probe, 0, sizeof(self->tier1_probe));
    memset(&self->queue, 0, sizeof(self->queue));
    self->purpose = IBUS_INPUT_PURPOSE_FREE_FORM;
    self->engine_enabled = false;
    self->config_mtime = 0;
    memset(&self->config_stamp, 0, sizeof(self->config_stamp));
    self->macros_mtime = 0;
    self->macros_had_file = false;
    self->last_cfg_poll_us = 0;
    self->config_path = NULL;
    self->macros_path = NULL;
    self->rules_path = NULL;
    self->app_langs_path = NULL;
    self->current_app_key[0] = '\0';
    self->has_per_app_lang_override = false;
    self->per_app_lang_id = 0;
    self->prop_list = NULL;
    self->pending_commit = NULL;
    self->pending_timer_id = 0;
    self->pending_bs_count = 0;
    self->pending_bs_after_delay_ms = 0;
    self->expected_uinput_bs_press = 0;
    self->expected_uinput_bs_release = 0;
    self->pending_uinput_total_bs = 0;
    self->expected_uinput_fwd_keyval = 0;
    self->expected_uinput_fwd_until_us = 0;
    self->lang_hotkey_held_keyval = 0;
    self->last_commit_text_us = 0;
    self->last_key_event_us = 0;
    self->synthetic_bs_guard_until_us = 0;
    (void)vl_suspend_tracker_check(&g_suspend_tracker);
    self->seen_wake_gen = g_suspend_tracker.wake_generation;
    vl_presentation_rules_init(&self->presentation_rules);
    vl_app_lang_map_init(&self->app_lang_map);
    vl_env_config_init_defaults(&self->env_cfg);
    vl_direct_core_init(&self->core, vielotus_create_session());
    self->next_instance = g_engine_list;
    g_engine_list = self;
}

static void ibus_vielotus_engine_finalize(GObject *object) {
    IBusVieLotusEngine *self = (IBusVieLotusEngine *)object;
    IBusVieLotusEngine **pp = &g_engine_list;
    while (*pp) {
        if (*pp == self) {
            *pp = self->next_instance;
            break;
        }
        pp = &(*pp)->next_instance;
    }
    self->next_instance = NULL;
    self->synthetic_bs_guard_until_us = 0;
    flush_pending_now(self, false);
    vl_key_queue_clear(&self->queue);
    vl_sur_cache_clear(&self->sur_cache);
    vl_sur_guard_clear(&self->sur_guard);
    vl_tier1_probe_clear(&self->tier1_probe);
    g_free(self->config_path);
    self->config_path = NULL;
    g_free(self->macros_path);
    self->macros_path = NULL;
    g_free(self->rules_path);
    self->rules_path = NULL;
    g_free(self->app_langs_path);
    self->app_langs_path = NULL;
    if (self->prop_list) {
        g_object_unref(self->prop_list);
        self->prop_list = NULL;
    }
    if (self->core.session) {
        vielotus_destroy_session(self->core.session);
        self->core.session = NULL;
    }
    G_OBJECT_CLASS(ibus_vielotus_engine_parent_class)->finalize(object);
}

static void ibus_vielotus_engine_class_init(IBusVieLotusEngineClass *klass) {
    GObjectClass *object_class = G_OBJECT_CLASS(klass);
    IBusEngineClass *engine_class = IBUS_ENGINE_CLASS(klass);

#if IBUS_CHECK_VERSION(1, 5, 27)
    object_class->constructor = ibus_vielotus_engine_constructor;
#endif
    object_class->finalize = ibus_vielotus_engine_finalize;

    engine_class->reset = ibus_vielotus_engine_reset;
    engine_class->enable = ibus_vielotus_engine_enable;
    engine_class->disable = ibus_vielotus_engine_disable;
    engine_class->focus_in = ibus_vielotus_engine_focus_in;
    engine_class->focus_out = ibus_vielotus_engine_focus_out;
#if IBUS_CHECK_VERSION(1, 5, 27)
    engine_class->focus_in_id = ibus_vielotus_engine_focus_in_id;
    engine_class->focus_out_id = ibus_vielotus_engine_focus_out_id;
#endif
    engine_class->set_content_type = ibus_vielotus_engine_set_content_type;
    engine_class->set_surrounding_text = ibus_vielotus_engine_set_surrounding_text;
    engine_class->property_activate = ibus_vielotus_engine_property_activate;
    engine_class->process_key_event = ibus_vielotus_engine_process_key_event;
}

/* ==========================================================================
 * Headless Self-Test Suite (Zero Display / Zero IBus Daemon Required)
 * ========================================================================== */

typedef struct {
    GString *buf;
    int total_backspaces;
    int total_commits;
    int tier1_verified_hits;
    int tier1_mismatches;
} TestScreen;

static void test_screen_delete_chars(GString *buf, int n) {
    while (n > 0 && buf->len > 0) {
        const char *end = buf->str + buf->len;
        const char *prev = g_utf8_find_prev_char(buf->str, end);
        if (!prev) {
            g_string_truncate(buf, 0);
            break;
        }
        g_string_truncate(buf, (gsize)(prev - buf->str));
        n--;
    }
}

static void test_sink_commit(void *ctx, const char *utf8) {
    TestScreen *sc = (TestScreen *)ctx;
    if (utf8 && *utf8) {
        g_string_append(sc->buf, utf8);
        sc->total_commits++;
    }
}

static void test_sink_delete_and_commit(void *ctx, int bs, const char *utf8, const char *prev_shadow) {
    TestScreen *sc = (TestScreen *)ctx;
    if (bs > 0) {
        uint32_t cursor_pos = (uint32_t)vl_utf8_codepoint_count(sc->buf->str);
        if (prev_shadow && *prev_shadow &&
            vl_surrounding_matches_tail(sc->buf->str, cursor_pos, prev_shadow, bs)) {
            sc->tier1_verified_hits++;
        } else {
            sc->tier1_mismatches++;
        }
        test_screen_delete_chars(sc->buf, bs);
        sc->total_backspaces += bs;
    }
    if (utf8 && *utf8) {
        g_string_append(sc->buf, utf8);
        sc->total_commits++;
    }
}

static bool test_type_sequence(
    vl_direct_core_t *st,
    const char *seq,
    const char *expected,
    const char *label
) {
    TestScreen sc = {
        .buf = g_string_new(NULL),
        .total_backspaces = 0,
        .total_commits = 0,
        .tier1_verified_hits = 0,
        .tier1_mismatches = 0
    };
    const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };

    vl_direct_core_reset(st);
    for (const char *p = seq; *p; p++) {
        unsigned char c = (unsigned char)*p;
        uint32_t kv = (c == '\b') ? VL_KEY_BACKSPACE : (c == '\n') ? VL_KEY_RETURN : (uint32_t)c;
        bool consumed = vl_direct_core_process_key(st, kv, kv, false, &sink, &sc, false);
        if (!consumed) {
            if (kv == VL_KEY_BACKSPACE) {
                test_screen_delete_chars(sc.buf, 1);
            } else if (kv == VL_KEY_RETURN) {
                g_string_append_c(sc.buf, '\n');
            } else {
                g_string_append_c(sc.buf, (char)c);
            }
        }
    }

    bool ok = (strcmp(sc.buf->str, expected) == 0) && (sc.tier1_mismatches == 0);
    if (!ok) {
        fprintf(stderr, "[FAIL] %s: expected \"%s\", got \"%s\" (tier1_mismatches=%d)\n",
                label, expected, sc.buf->str, sc.tier1_mismatches);
    }
    g_string_free(sc.buf, TRUE);
    return ok;
}

static void apply_test_env_cfg(vl_direct_core_t *st, const vl_env_config_t *cfg) {
    st->typing_lang = vl_typing_lang_to_id(cfg->typing_language);
    st->developer_mode = cfg->developer_mode;
    vielotus_set_input_method(st->session, st->is_vni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
    vielotus_set_grammar_profile(st->session, cfg->sen_flex ? VIELOTUS_GRAMMAR_SEN_FLEX : VIELOTUS_GRAMMAR_CLASSIC);
    vielotus_set_smart_bilingual(st->session, cfg->smart_bilingual);
    vielotus_set_modern_orthography(st->session, cfg->modern_orthography);
    vielotus_set_quick_telex(st->session, cfg->quick_telex);
    vielotus_set_extended_telex_w(st->session, cfg->extended_telex_w);
    vielotus_set_relaxed_coda(st->session, cfg->relaxed_coda);
    vielotus_set_macro_enabled(st->session, cfg->macro_enabled);
    vielotus_set_typing_language(st->session, (vielotus_typing_language_t)st->typing_lang);
    vielotus_set_latin_auto_accent(st->session, cfg->latin_auto_accent);
}

static int run_self_test(void) {
    const char *ver = vielotus_get_version();
    int bs = 0;
    const char *ins = NULL;

    /* 1. LCP UTF-8 minimal diff */
    vl_compute_utf8_lcp_diff("Việt", "Việt", &bs, &ins);
    if (bs != 0 || strcmp(ins, "") != 0) {
        fprintf(stderr, "[FAIL] LCP identical mismatch\n");
        return 1;
    }
    vl_compute_utf8_lcp_diff("tét", "test", &bs, &ins);
    if (bs != 2 || strcmp(ins, "est") != 0) {
        fprintf(stderr, "[FAIL] LCP Smart Bilingual mismatch\n");
        return 1;
    }
    vl_compute_utf8_lcp_diff("chao", "chào", &bs, &ins);
    if (bs != 2 || strcmp(ins, "ào") != 0) {
        fprintf(stderr, "[FAIL] LCP tone mismatch\n");
        return 1;
    }

    /* 2. Surrounding tail & UI language */
    if (!vl_surrounding_matches_tail("Xin chao", 8, "chao", 2) ||
        vl_surrounding_matches_tail("Xin chao", 4, "chao", 2)) {
        fprintf(stderr, "[FAIL] vl_surrounding_matches_tail check failed\n");
        return 1;
    }
    if (vl_ui_is_english("vi") || !vl_ui_is_english("en")) {
        fprintf(stderr, "[FAIL] vl_ui_is_english check failed\n");
        return 1;
    }

    /* 3. PresentationRules (raw, toolkit-prefixed, Snap, Flatpak reverse-DNS leaf) */
    vl_presentation_rules_t rules;
    vl_presentation_rules_init(&rules);
    vl_presentation_rules_parse_text(&rules,
        "org.mozilla.firefox: directReplacement\n"
        "*remmina*: passthrough\n"
        "code: passthrough\n"
        "zen: directReplacement\n"
        "librewolf-community: directReplacement\n"
        "firefox-esr: markedText\n"
        "bin: passthrough\n"
    );
    if (vl_presentation_rules_resolve(&rules, "gtk-im:org.remmina.Remmina") != VL_PRESENTATION_PASSTHROUGH ||
        vl_presentation_rules_resolve(&rules, "org.mozilla.firefox") != VL_PRESENTATION_DIRECT_REPLACEMENT ||
        vl_presentation_rules_resolve(&rules, "gtk4-im:org.mozilla.firefox.desktop") != VL_PRESENTATION_DIRECT_REPLACEMENT ||
        vl_presentation_rules_resolve(&rules, "com.visualstudio.code") != VL_PRESENTATION_PASSTHROUGH ||
        vl_presentation_rules_resolve(&rules, "gtk3-im:snap.code.code.desktop") != VL_PRESENTATION_PASSTHROUGH ||
        vl_presentation_rules_resolve(&rules, "app.zen_browser.zen") != VL_PRESENTATION_DIRECT_REPLACEMENT ||
        vl_presentation_rules_resolve(&rules, "io.gitlab.librewolf-community") != VL_PRESENTATION_DIRECT_REPLACEMENT ||
        vl_presentation_rules_resolve(&rules, "gtk3-im:/usr/lib/firefox-esr/firefox-esr") != VL_PRESENTATION_MARKED_TEXT ||
        vl_presentation_rules_resolve(&rules, "soffice.bin") != VL_PRESENTATION_AUTOMATIC ||
        vl_presentation_rules_resolve(&rules, "org.libreoffice.soffice.bin") != VL_PRESENTATION_AUTOMATIC ||
        vl_presentation_rules_resolve(&rules, "nautilus") != VL_PRESENTATION_AUTOMATIC) {
        fprintf(stderr, "[FAIL] typing-modes.yml PresentationRules check failed\n");
        return 1;
    }
    {
        char norm[128];
        if (!vl_normalize_linux_app_id("gtk3-im:firefox_firefox.desktop", norm, sizeof(norm)) ||
            strcmp(norm, "firefox") != 0) {
            fprintf(stderr, "[FAIL] vl_normalize_linux_app_id Snap dedup failed: '%s'\n", norm);
            return 1;
        }
    }

    /* 4. config.env atomic merge round-trip + DIRECT_BS_BACKEND / NIDO_BS_BACKEND */
    {
        char tmp_tpl[] = "/tmp/vl-ibus-test-XXXXXX";
        char *tmp_dir = mkdtemp(tmp_tpl);
        if (!tmp_dir) return 1;
        gchar *cfg_path = g_build_filename(tmp_dir, "config.env", NULL);
        const char *seed =
            "# Custom header\n"
            "INPUT_METHOD=telex\n"
            "SMART_BILINGUAL=true\n"
            "UI_LANGUAGE=en\n"
            "CUSTOM_USER_KEY=keep_value\n"
            "NIDO_BS_BACKEND=forward\n"
            "NIDO_BS_DELAY_US=6000\n";
        g_file_set_contents(cfg_path, seed, -1, NULL);

        vl_env_config_t loaded;
        vl_env_config_init_defaults(&loaded);
        if (loaded.smart_bilingual != false) {
            fprintf(stderr, "[FAIL] vl_env_config_init_defaults expected smart_bilingual=false\n");
            return 1;
        }
        if (!vl_env_config_load(cfg_path, &loaded, NULL) ||
            loaded.direct_bs_backend != VL_BS_FORWARD ||
            loaded.direct_bs_delay_us != 6000u ||
            loaded.extended_telex_w != false) {
            fprintf(stderr, "[FAIL] config.env NIDO_BS_* alias load failed\n");
            return 1;
        }
        vl_file_stamp_t stamp0;
        if (!vl_file_stamp_read(cfg_path, &stamp0)) {
            fprintf(stderr, "[FAIL] vl_file_stamp_read initial failed\n");
            return 1;
        }
        loaded.has_input_method = true;
        loaded.is_vni = true;
        loaded.macro_enabled = true;
        loaded.smart_bilingual = false;
        loaded.extended_telex_w = true;
        loaded.direct_bs_backend = VL_BS_UINPUT;
        loaded.direct_bs_delay_us = 18000u;
        if (!vl_env_config_save_merged(cfg_path, &loaded, NULL)) {
            fprintf(stderr, "[FAIL] config.env save_merged failed\n");
            return 1;
        }
        vl_file_stamp_t stamp1;
        if (!vl_file_stamp_read(cfg_path, &stamp1) || vl_file_stamp_equals(&stamp0, &stamp1)) {
            fprintf(stderr, "[FAIL] vl_file_stamp did not change after first atomic save\n");
            return 1;
        }
        /* Immediate second toggle within the same second must still change file stamp */
        loaded.smart_bilingual = true;
        if (!vl_env_config_save_merged(cfg_path, &loaded, NULL)) {
            fprintf(stderr, "[FAIL] config.env second save_merged failed\n");
            return 1;
        }
        vl_file_stamp_t stamp2;
        if (!vl_file_stamp_read(cfg_path, &stamp2) || vl_file_stamp_equals(&stamp1, &stamp2)) {
            fprintf(stderr, "[FAIL] vl_file_stamp missed same-second toggle (1s mtime race)\n");
            return 1;
        }
        loaded.smart_bilingual = false;
        loaded.per_app_language_memory = true;
        vl_safe_strcpy(loaded.language_switch_hotkey, sizeof(loaded.language_switch_hotkey), "alt_shift_space");
        if (!vl_env_config_save_merged(cfg_path, &loaded, NULL)) {
            fprintf(stderr, "[FAIL] config.env third save_merged failed\n");
            return 1;
        }
        gchar *saved_txt = NULL;
        g_file_get_contents(cfg_path, &saved_txt, NULL, NULL);
        vl_env_config_t roundtrip;
        vl_env_config_init_defaults(&roundtrip);
        bool default_enabled_ok = (strcmp(roundtrip.enabled_languages, "vi,en") == 0 &&
                                   roundtrip.per_app_language_memory == false);
        vl_env_config_load(cfg_path, &roundtrip, NULL);

        gchar *app_map_path = g_build_filename(tmp_dir, "app-languages.conf", NULL);
        vl_app_lang_map_t amap;
        vl_app_lang_map_init(&amap);
        char norm_key1[VL_MAX_APP_KEY_LEN];
        char norm_key2[VL_MAX_APP_KEY_LEN];
        char norm_bad[VL_MAX_APP_KEY_LEN];
        bool key_ok = vl_normalize_app_lang_key("gtk3-im:Firefox", norm_key1, sizeof(norm_key1)) &&
                      strcmp(norm_key1, "firefox") == 0 &&
                      vl_normalize_app_lang_key("/usr/bin/Code", norm_key2, sizeof(norm_key2)) &&
                      strcmp(norm_key2, "code") == 0 &&
                      !vl_normalize_app_lang_key(":1.95", norm_bad, sizeof(norm_bad)) &&
                      !vl_normalize_app_lang_key("fake", norm_bad, sizeof(norm_bad));
        vl_app_lang_map_set(&amap, norm_key1, VIELOTUS_LANG_VIETNAMESE);
        vl_app_lang_map_set(&amap, norm_key2, VIELOTUS_LANG_ENGLISH);
        bool amap_saved = vl_app_lang_map_save(&amap, app_map_path);
        vl_app_lang_map_t amap_reloaded;
        vl_app_lang_map_init(&amap_reloaded);
        bool amap_loaded = vl_app_lang_map_reload_if_changed(&amap_reloaded, app_map_path);
        int lid1 = -1, lid2 = -1;
        bool amap_ok = key_ok && amap_saved && amap_loaded &&
                       vl_app_lang_map_lookup(&amap_reloaded, "firefox", &lid1) && lid1 == VIELOTUS_LANG_VIETNAMESE &&
                       vl_app_lang_map_lookup(&amap_reloaded, "code", &lid2) && lid2 == VIELOTUS_LANG_ENGLISH;
        unlink(app_map_path);
        g_free(app_map_path);

        bool cfg_ok = default_enabled_ok && amap_ok && saved_txt &&
                      strstr(saved_txt, "CUSTOM_USER_KEY=keep_value") != NULL &&
                      roundtrip.is_vni == true &&
                      roundtrip.macro_enabled == true &&
                      roundtrip.smart_bilingual == false &&
                      roundtrip.extended_telex_w == true &&
                      roundtrip.per_app_language_memory == true &&
                      strcmp(roundtrip.ui_language, "en") == 0 &&
                      strcmp(roundtrip.language_switch_hotkey, "alt_shift_space") == 0 &&
                      roundtrip.direct_bs_backend == VL_BS_UINPUT &&
                      roundtrip.direct_bs_delay_us == 18000u &&
                      !vl_enabled_languages_has_multiple(0x01u) &&
                      vl_enabled_languages_has_multiple(0x03u) &&
                      vl_matches_lang_switch_hotkey("ctrl_shift_l", 'L', true, true, false, false) &&
                      vl_matches_lang_switch_hotkey("ctrl_shift_l", 'l', true, true, false, false) &&
                      !vl_matches_lang_switch_hotkey("ctrl_shift_l", 'l', true, false, false, false) &&
                      vl_matches_lang_switch_hotkey("alt_shift_space", 0x20u, false, true, true, false) &&
                      vl_matches_lang_switch_hotkey("ctrl_shift_space", 0x20u, true, true, false, false) &&
                      !vl_matches_lang_switch_hotkey("disabled", 'L', true, true, false, false);
        g_free(saved_txt);
        unlink(cfg_path);
        g_free(cfg_path);
        rmdir(tmp_dir);
        if (!cfg_ok) {
            fprintf(stderr, "[FAIL] config.env round-trip failed\n");
            return 1;
        }
    }

    /* 5. Direct-commit typing + post-commit BS rehydration */
    vl_direct_core_t st;
    vl_env_config_t cfg;
    vl_env_config_init_defaults(&cfg);
    vl_direct_core_init(&st, vielotus_create_session());
    apply_test_env_cfg(&st, &cfg);

    bool ok = true;
    /* Default fresh profile has smart_bilingual = false (pure Vietnamese) */
    ok &= test_type_sequence(&st, "dud dod did ded ", "đu đo đi đe ", "Default pure Vietnamese deferred stroke-d");
    ok &= test_type_sequence(&st, "Xin chaof Vieejt Nam ", "Xin chào Việt Nam ", "Telex basic");
    ok &= test_type_sequence(&st, "tieengs Vieejt nguwowif ddooij ", "tiếng Việt người đội ", "Telex complex");

    /* Toggle Smart Bilingual ON -> English & code words preserved immediately */
    cfg.smart_bilingual = true;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "world server windows test ", "world server windows test ", "Smart Bilingual");
    ok &= test_type_sequence(&st, "arm64 he has been ", "arm64 he has been ", "Smart Bilingual arm64/been");
    ok &= test_type_sequence(&st, "w ", "w ", "Default standalone w");
    ok &= test_type_sequence(&st, "ww ", "ww ", "Default standalone ww");
    ok &= test_type_sequence(&st, "w; ", "w; ", "Default standalone w semicolon");
    ok &= test_type_sequence(&st, "ddwocj ", "đợc ", "Default ddwocj (Extended Telex OFF)");
    ok &= test_type_sequence(&st, "ddwocj; ", "đợc; ", "Default ddwocj semicolon (Extended Telex OFF)");
    ok &= test_type_sequence(&st, "ddwoij ddwats ddwuocj ", "đợi đắt được ", "Default ddw+vowel words");

    cfg.extended_telex_w = true;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "w ww ", "w ww ", "Extended Telex ON standalone w/ww");
    ok &= test_type_sequence(&st, "ddw ddww ", "đư đw ", "Extended Telex ON ddw/ddww");
    ok &= test_type_sequence(&st, "ddwocj ddwjoc ", "được được ", "Extended Telex ON ddwocj/ddwjoc");
    ok &= test_type_sequence(&st, "ddwocj; ", "được; ", "Extended Telex ON ddwocj semicolon");
    ok &= test_type_sequence(&st, "ddwa ddwngs ddwongf ", "đưa đứng đường ", "Extended Telex ON ddwa/ddwngs/ddwongf");

    cfg.smart_bilingual = false;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "w ww ", "w ww ", "Bilingual OFF standalone w/ww");
    ok &= test_type_sequence(&st, "wocs word user ", "ước ưởd ủe ", "Bilingual OFF wocs/word/user");

    cfg.smart_bilingual = true;
    cfg.extended_telex_w = false;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "eees ", "ees ", "Undo diacritic");
    ok &= test_type_sequence(&st, "Vieej\bt ", "Vit ", "Mid-word BackSpace");
    ok &= test_type_sequence(&st, "chaof, ", "chào, ", "Punctuation commit");
    ok &= test_type_sequence(&st, "dduocwj \b\b\br ", "đử ", "Post-commit BS rehydrate tone");
    ok &= test_type_sequence(&st, "dduocwj \b\b\b\bucj ", "đục ", "Post-commit BS rehydrate vowel");
    ok &= test_type_sequence(&st, "toanf \b\b ", "toà ", "Post-commit BS rehydrate coda");
    ok &= test_type_sequence(&st, "thaay \bs ", "thấy ", "Post-commit Space+BS+tone");
    ok &= test_type_sequence(&st, "thaay s\b\bs ", "thấy ", "Post-commit Space+stray+BS2+tone (VietTelex #227)");
    ok &= test_type_sequence(&st, "nhuw f\b\bf ", "nhừ ", "Post-commit Space+stray+BS2+tone nhuw");
    ok &= test_type_sequence(&st, "nguoif \bw ", "người ", "Post-commit incomplete VN recovery (wingosen #248)");
    ok &= test_type_sequence(&st, "down \bs ", "downs ", "Post-commit restored English suffix guard");

    st.is_vni = true;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "thay6 1\b\b1 ", "thấy ", "VNI Post-commit Space+stray digit+BS2+tone");
    st.is_vni = false;
    apply_test_env_cfg(&st, &cfg);

    /* 6. Zero-underline mid-word & existing-word adoption */
    {
        int32_t del_off = 0;
        uint32_t del_len = 0;
        char commit_buf[VL_SHADOW_MAX];

        vl_direct_core_reset(&st);
        if (!vl_direct_try_adopt_surrounding_modifier(
                &st, 'r', "gõ thử đưc", 9, 9, &del_off, &del_len, commit_buf, sizeof(commit_buf)) ||
            del_off != -1 || del_len != 1 || strcmp(commit_buf, "ử") != 0 || strcmp(st.shadow, "đử") != 0) {
            fprintf(stderr, "[FAIL] Mid-word adoption đư|c + r -> đử|c failed\n");
            ok = false;
        }
        vl_direct_core_reset(&st);
        if (!vl_direct_try_adopt_surrounding_modifier(
                &st, 'f', "chao", 4, 4, &del_off, &del_len, commit_buf, sizeof(commit_buf)) ||
            del_off != -2 || del_len != 2 || strcmp(commit_buf, "ào") != 0) {
            fprintf(stderr, "[FAIL] End-of-word adoption chao| + f -> chào| failed\n");
            ok = false;
        }
        vl_direct_core_reset(&st);
        if (!vl_direct_try_adopt_surrounding_modifier(
                &st, 'f', "hoa", 1, 1, &del_off, &del_len, commit_buf, sizeof(commit_buf)) ||
            del_off != -1 || del_len != 3 ||
            (strcmp(commit_buf, "hòa") != 0 && strcmp(commit_buf, "hoà") != 0) ||
            strcmp(st.shadow, commit_buf) != 0) {
            fprintf(stderr, "[FAIL] Cross-cursor adoption h|oa + f -> hòa/hoà failed (off=%d len=%u buf='%s')\n",
                    del_off, del_len, commit_buf);
            ok = false;
        }
        vl_direct_core_reset(&st);
        if (vl_direct_try_adopt_surrounding_modifier(
                &st, 's', "hello", 5, 5, &del_off, &del_len, commit_buf, sizeof(commit_buf))) {
            fprintf(stderr, "[FAIL] English word hello+s falsely adopted\n");
            ok = false;
        }
    }

    /* 7. Cursor-jump guard, transient hidden-DOM sink, URL-bar Space-Clear, queue drain & Tier-1 probe */
    {
        vl_sur_guard_t sg;
        memset(&sg, 0, sizeof(sg));

        vl_direct_core_reset(&st);
        vl_direct_core_set_shadow(&st, "ụ");
        sg.expect_updates = true;
        if (vl_sur_guard_on_update(&sg, &st, "gõ thử đục", 9, 9, false, 10000) || sg.expect_updates) {
            fprintf(stderr, "[FAIL] sur_guard failed on matching commit\n");
            ok = false;
        }
        if (!vl_sur_guard_on_update(&sg, &st, "gõ thử đục", 10, 10, false, 20000) || st.shadow[0] != '\0') {
            fprintf(stderr, "[FAIL] sur_guard failed to reset on cursor jump\n");
            ok = false;
        }
        vl_sur_guard_clear(&sg);

        /* URL-bar autocomplete Space-Clear vs normal mid-text */
        vl_direct_core_reset(&st);
        sg.last_text = vl_strdup_safe("");
        sg.last_suffix = vl_strdup_safe("");
        sg.has_last = true;
        vl_direct_core_set_shadow(&st, "g");
        sg.expect_updates = true;
        vl_sur_guard_on_update(&sg, &st, "google.com", 1, 1, false, 10000);
        if (!sg.autocomplete_suspected ||
            !vl_sur_guard_needs_space_clear(&sg, "google.com", 2, 2, "go", 1)) {
            fprintf(stderr, "[FAIL] URL-bar autocomplete Space-Clear check failed\n");
            ok = false;
        }
        vl_sur_guard_clear(&sg);

        vl_direct_core_reset(&st);
        sg.last_text = vl_strdup_safe("hello world");
        sg.last_suffix = vl_strdup_safe("world");
        sg.last_cursor = 6;
        sg.last_anchor = 6;
        sg.has_last = true;
        vl_direct_core_set_shadow(&st, "go");
        sg.expect_updates = true;
        vl_sur_guard_on_update(&sg, &st, "hello goworld", 8, 8, false, 10000);
        if (sg.autocomplete_suspected ||
            vl_sur_guard_needs_space_clear(&sg, "hello goworld", 8, 8, "go", 1)) {
            fprintf(stderr, "[FAIL] Normal mid-text falsely triggered Space-Clear\n");
            ok = false;
        }
        vl_sur_guard_clear(&sg);

        /* Transient sink replay ("gox vieetj") */
        TestScreen sc_xl = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t xl_sink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        const char *seq = "gox vieetj";
        int64_t t = 1000000;
        for (const char *p = seq; *p; p++) {
            uint32_t kv = (uint32_t)(unsigned char)*p;
            if (sg.has_last && !sg.transient_sink) {
                vl_sur_guard_before_key(&sg, &st, kv, sg.last_text, sg.last_cursor, sg.last_anchor, t);
            }
            sg.expect_updates = true;
            sg.last_key_time_us = t;
            bool cons = vl_direct_core_process_key(&st, kv, kv, false, &xl_sink, &sc_xl, false);
            if (!cons) {
                char ch_s[2] = { *p, '\0' };
                g_string_append_c(sc_xl.buf, *p);
                vl_sur_guard_on_update(&sg, &st, ch_s, 1, 1, false, t + 9000);
                vl_sur_guard_on_update(&sg, &st, "", 0, 0, false, t + 35000);
            } else {
                vl_sur_guard_on_update(&sg, &st, "", 0, 0, false, t + 35000);
            }
            t += 120000;
        }
        if (!sg.transient_sink || strcmp(sc_xl.buf->str, "gõ việt") != 0) {
            fprintf(stderr, "[FAIL] Transient sink replay failed: sink=%d screen=\"%s\"\n",
                    sg.transient_sink ? 1 : 0, sc_xl.buf->str);
            ok = false;
        }
        vl_sur_guard_clear(&sg);
        g_string_free(sc_xl.buf, TRUE);

        /* Batch drainer + deferred Return */
        vl_key_queue_t q;
        vl_drain_result_t dr;
        TestScreen dsc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t dsink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        vl_key_queue_clear(&q);
        for (const char *p = "Vieej"; *p; p++) {
            vl_direct_core_process_key(&st, (uint32_t)(unsigned char)*p, (uint32_t)(unsigned char)*p, false, &dsink, &dsc, false);
        }
        vl_key_queue_push(&q, 't', 0, 't', false, false, 0);
        vl_key_queue_push(&q, VL_KEY_RETURN, 28, '\r', false, false, 0);
        vl_drain_batch_step(&st, &q, "ệ", &dr);
        if (strcmp(dr.commit_out, "ệt") != 0 || dr.has_forward_key || !dr.need_post_commit_tick || q.len != 1) {
            fprintf(stderr, "[FAIL] Drain batch deferred Return tick-1 failed\n");
            ok = false;
        }
        vl_drain_batch_step(&st, &q, "", &dr);
        if (dr.commit_len != 0 || !dr.has_forward_key || dr.forward_key.keysym != VL_KEY_RETURN) {
            fprintf(stderr, "[FAIL] Drain batch deferred Return tick-2 failed\n");
            ok = false;
        }
        g_string_free(dsc.buf, TRUE);

        /* Tier-1 probe fail + auto-heal */
        vl_tier1_probe_t tp;
        bool needs_heal = false;
        vl_tier1_probe_clear(&tp);
        vl_tier1_probe_arm(&tp, "go", 1, "õ", "gõ", 2000, 12);
        if (!vl_tier1_probe_observe(&tp, "goõ", 3, 3, 3000, 13, &needs_heal) ||
            !tp.failed || !needs_heal || tp.orig_bs != 1 || strcmp(tp.inserted, "õ") != 0) {
            fprintf(stderr, "[FAIL] Tier-1 probe fail+heal check failed\n");
            ok = false;
        }
    }

    /* 7b. Opt-in /dev/uinput default, backend parsing, and lifecycle teardown */
    {
        vl_env_config_t def_cfg;
        vl_env_config_init_defaults(&def_cfg);
        if (def_cfg.direct_bs_backend != VL_BS_FORWARD ||
            vl_parse_bs_backend_str(NULL) != VL_BS_FORWARD ||
            vl_parse_bs_backend_str("") != VL_BS_FORWARD ||
            vl_parse_bs_backend_str("unknown") != VL_BS_FORWARD ||
            vl_parse_bs_backend_str("forward") != VL_BS_FORWARD ||
            vl_parse_bs_backend_str("auto") != VL_BS_AUTO ||
            vl_parse_bs_backend_str("uinput") != VL_BS_UINPUT ||
            strcmp(vl_bs_backend_name(VL_BS_FORWARD), "forward") != 0 ||
            strcmp(vl_bs_backend_name(VL_BS_AUTO), "auto") != 0 ||
            strcmp(vl_bs_backend_name(VL_BS_UINPUT), "uinput") != 0) {
            fprintf(stderr, "[FAIL] Direct-Commit backend default/parse check failed\n");
            ok = false;
        }

        /* Never opens /dev/uinput when any_wants_uinput == false (forward or auto) */
        vl_uinput_t ui;
        vl_uinput_init(&ui);
        if (vl_uinput_reconcile(&ui, false, false) != VL_UINPUT_ACT_NONE ||
            ui.initialized || ui.fd != -1) {
            fprintf(stderr, "[FAIL] vl_uinput_reconcile opened or left dirty state when not wanted\n");
            ok = false;
        }

        /* Simulate active device fd shared across instances + deferred close + destroy/close */
        int fds[2] = { -1, -1 };
        if (pipe(fds) == 0) {
            int saved_fd = fds[1];
            ui.initialized = true;
            ui.fd = saved_fd;
            /* Remaining instance still wants uinput -> keep open */
            if (vl_uinput_reconcile(&ui, true, false) != VL_UINPUT_ACT_NONE ||
                !ui.initialized || ui.fd != saved_fd || fcntl(saved_fd, F_GETFD) == -1) {
                fprintf(stderr, "[FAIL] vl_uinput_reconcile closed device while another context wants uinput\n");
                ok = false;
            }
            /* Switched away while synthetic echo in flight -> defer close */
            if (vl_uinput_reconcile(&ui, false, true) != VL_UINPUT_ACT_DEFERRED_CLOSE ||
                !ui.initialized || ui.fd != saved_fd || fcntl(saved_fd, F_GETFD) == -1) {
                fprintf(stderr, "[FAIL] vl_uinput_reconcile did not defer close during in-flight echo\n");
                ok = false;
            }
            /* In-flight cleared and zero contexts want uinput -> UI_DEV_DESTROY + close */
            if (vl_uinput_reconcile(&ui, false, false) != VL_UINPUT_ACT_CLOSED ||
                ui.initialized || ui.fd != -1 ||
                fcntl(saved_fd, F_GETFD) != -1 || errno != EBADF) {
                fprintf(stderr, "[FAIL] vl_uinput_reconcile failed to close fd cleanly\n");
                ok = false;
            }
            close(fds[0]);
        } else {
            fprintf(stderr, "[FAIL] pipe() setup failed for uinput lifecycle check\n");
            ok = false;
        }

        /* Typing continues cleanly after switching backend off uinput */
        vl_direct_core_t mode_st;
        vl_direct_core_init(&mode_st, vielotus_create_session());
        apply_test_env_cfg(&mode_st, &def_cfg);
        ok &= test_type_sequence(&mode_st, "Vieejt ", "Việt ", "Post-teardown typing in forward mode");
        vielotus_destroy_session(mode_st.session);
    }

    /* 8. VNI + Numpad + XKB combining mark + Macro + Dev mode */
    cfg.macro_enabled = true;
    apply_test_env_cfg(&st, &cfg);
    vielotus_load_macros_json("{\"vn\":\"Việt Nam\"}");
    ok &= test_type_sequence(&st, "vn ", "Việt Nam ", "Macro expansion");
    cfg.macro_enabled = false;
    vielotus_reset_default_macros();

    st.is_vni = true;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "Xin cha2o Vie65t Nam ", "Xin chào Việt Nam ", "VNI basic");
    {
        TestScreen sc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        const uint32_t seq[] = { 'a', 0xFFB1u /* KP_1 */, ' ' };
        for (size_t i = 0; i < 3; i++) {
            if (!vl_direct_core_process_key(&st, seq[i], 0, false, &sink, &sc, false)) {
                g_string_append_c(sc.buf, (char)vl_normalize_numpad_keysym(seq[i]));
            }
        }
        if (strcmp(sc.buf->str, "a1 ") != 0) {
            fprintf(stderr, "[FAIL] VNI Numpad literal digit failed\n");
            ok = false;
        }
        g_string_free(sc.buf, TRUE);
    }

    st.is_vni = false;
    apply_test_env_cfg(&st, &cfg);
    {
        TestScreen sc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        const uint32_t seq[] = { 't', 'h', 'u', 'w', 0xFE61u };
        for (size_t i = 0; i < 5; i++) {
            if (!vl_direct_core_process_key(&st, seq[i], 0, false, &sink, &sc, false)) {
                g_string_append_c(sc.buf, (char)seq[i]);
            }
        }
        if (strcmp(sc.buf->str, "thử") != 0) {
            fprintf(stderr, "[FAIL] XKB dead-key NFC normalization failed\n");
            ok = false;
        }
        g_string_free(sc.buf, TRUE);
    }
    {
        TestScreen sc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        for (const char *p = "vieetj"; *p; p++) {
            if (!vl_direct_core_process_key(&st, (uint32_t)(unsigned char)*p, (uint32_t)(unsigned char)*p, false, &sink, &sc, false)) {
                g_string_append_c(sc.buf, *p);
            }
        }
        bool compose_consumed = vl_direct_core_process_key(&st, VL_KEY_MULTI_KEY, 0, false, &sink, &sc, false);
        if (compose_consumed || vielotus_is_composing(st.session) || strcmp(sc.buf->str, "việt") != 0) {
            fprintf(stderr, "[FAIL] X11 Compose (Multi_key) commit passthrough failed: got \"%s\"\n", sc.buf->str);
            ok = false;
        }
        g_string_free(sc.buf, TRUE);
    }

    if (!ibus_vielotus_purpose_is_sensitive(IBUS_INPUT_PURPOSE_EMAIL, 0)) {
        fprintf(stderr, "[FAIL] IBUS_INPUT_PURPOSE_EMAIL must bypass Vietnamese transforms\n");
        ok = false;
    }
    if (ibus_vielotus_purpose_is_sensitive(IBUS_INPUT_PURPOSE_URL, 0)) {
        fprintf(stderr, "[FAIL] IBUS_INPUT_PURPOSE_URL must remain active for Omnibox Vietnamese searches\n");
        ok = false;
    }
    st.is_sensitive_field = true;
    ok &= test_type_sequence(&st, "Vieejt123", "Vieejt123", "Password passthrough");
    st.is_sensitive_field = false;
    st.active_presentation_mode = VL_PRESENTATION_PASSTHROUGH;
    ok &= test_type_sequence(&st, "Vieejt", "Vieejt", "App-rule passthrough");
    st.active_presentation_mode = VL_PRESENTATION_AUTOMATIC;

    cfg.developer_mode = true;
    apply_test_env_cfg(&st, &cfg);
    ok &= test_type_sequence(&st, "`ddooij` ddooij ", "`ddooij` đội ", "Developer inline backtick");
    ok &= test_type_sequence(&st, "```\nddooij\n```\nddooij ", "```\nddooij\n```\nđội ", "Developer fenced backtick");
    cfg.developer_mode = false;

    /* 9. Global 8-Language Keyboard (when optional lexicon/12_global_latin_autocorrect.txt is built in) */
    bool has_global_latin = false;
    {
        TestScreen sc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };
        cfg.latin_auto_accent = true;
        strcpy(cfg.typing_language, "en");
        apply_test_env_cfg(&st, &cfg);
        vl_direct_core_reset(&st);
        for (const char *p = "dont "; *p; p++) {
            if (!vl_direct_core_process_key(&st, (uint32_t)(unsigned char)*p, (uint32_t)(unsigned char)*p, false, &sink, &sc, false)) {
                g_string_append_c(sc.buf, *p);
            }
        }
        if (strcmp(sc.buf->str, "don't ") == 0) {
            has_global_latin = true;
        } else if (strcmp(sc.buf->str, "dont ") != 0) {
            fprintf(stderr, "[FAIL] Unexpected EN Latin probe output: got \"%s\"\n", sc.buf->str);
            ok = false;
        }
        g_string_free(sc.buf, TRUE);
    }

    /* Vietnamese 1-key Backspace macro undo (works in both DFSG and full builds) */
    {
        vl_env_config_t macro_cfg = cfg;
        strcpy(macro_cfg.typing_language, "vi");
        macro_cfg.macro_enabled = true;
        macro_cfg.smart_bilingual = false;
        apply_test_env_cfg(&st, &macro_cfg);

        TestScreen sc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        for (const char *p = "dc "; *p; p++) {
            if (!vl_direct_core_process_key(&st, (uint32_t)(unsigned char)*p, (uint32_t)(unsigned char)*p, false, &sink, &sc, false)) {
                g_string_append_c(sc.buf, *p);
            }
        }
        bool vn_exp_ok = (strcmp(sc.buf->str, "được ") == 0);
        bool vn_undo_ok = vl_direct_core_process_key(&st, VL_KEY_BACKSPACE, 0, false, &sink, &sc, false) &&
                          (strcmp(sc.buf->str, "dc") == 0);
        bool next_sp_consumed = vl_direct_core_process_key(&st, ' ', ' ', false, &sink, &sc, false);
        if (!next_sp_consumed) g_string_append_c(sc.buf, ' ');
        bool vn_noloop_ok = !next_sp_consumed && (strcmp(sc.buf->str, "dc ") == 0);
        if (!vn_exp_ok || !vn_undo_ok || !vn_noloop_ok) {
            fprintf(stderr, "[FAIL] VN 1-BS Macro Undo failed: exp=%d undo=%d noloop=%d buf=\"%s\"\n",
                    vn_exp_ok, vn_undo_ok, vn_noloop_ok, sc.buf->str);
            ok = false;
        }
        g_string_free(sc.buf, TRUE);
        apply_test_env_cfg(&st, &cfg);
    }

    /* Linux suspend/resume clock-jump detector & stale barrier auto-heal */
    {
        vl_suspend_tracker_t tr;
        vl_suspend_tracker_init(&tr);
        bool s0 = vl_suspend_tracker_observe_clocks(&tr, 10000000LL, 10000000LL);
        bool s1 = vl_suspend_tracker_observe_clocks(&tr, 15000000LL, 15000000LL);
        bool s2 = vl_suspend_tracker_observe_clocks(&tr, 17500000LL, 16000000LL); /* +1.5s suspend */
        bool s3 = vl_suspend_tracker_observe_clocks(&tr, 19500000LL, 18000000LL); /* awake */
        bool s4 = vl_suspend_tracker_observe_clocks(&tr, 50000000LL, 20000000LL); /* +28.5s suspend */
        bool stale_short = vl_barrier_is_stale(10000000LL, 11500000LL);
        bool stale_long  = vl_barrier_is_stale(10000000LL, 12500000LL);
        if (s0 || s1 || !s2 || s3 || !s4 || tr.wake_generation != 2u || stale_short || !stale_long) {
            fprintf(stderr, "[FAIL] Linux suspend/stale-barrier check failed (gen=%llu)\n",
                    (unsigned long long)tr.wake_generation);
            ok = false;
        }
    }

    if (has_global_latin) {
        TestScreen sc = { .buf = g_string_new(NULL) };
        const vl_direct_sink_t sink = { test_sink_commit, test_sink_delete_and_commit };
        vl_direct_core_reset(&st);
        for (const char *p = "dont "; *p; p++) {
            if (!vl_direct_core_process_key(&st, (uint32_t)(unsigned char)*p, (uint32_t)(unsigned char)*p, false, &sink, &sc, false)) {
                g_string_append_c(sc.buf, *p);
            }
        }
        bool undo_ok = vl_direct_core_process_key(&st, VL_KEY_BACKSPACE, 0, false, &sink, &sc, false);
        if (!undo_ok || strcmp(sc.buf->str, "dont") != 0) {
            fprintf(stderr, "[FAIL] EN 1-BS Undo failed: got \"%s\"\n", sc.buf->str);
            ok = false;
        }
        g_string_free(sc.buf, TRUE);

        strcpy(cfg.typing_language, "es");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "espanol ", "español ", "ES Auto-Accent");

        strcpy(cfg.typing_language, "pt");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "voce ", "você ", "PT Auto-Accent");

        strcpy(cfg.typing_language, "fr");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "l'etat ", "l'état ", "FR Auto-Accent");

        strcpy(cfg.typing_language, "de");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "uber ", "über ", "DE Auto-Accent");

        strcpy(cfg.typing_language, "it");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "perche ", "perché ", "IT Auto-Accent");

        strcpy(cfg.typing_language, "id");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "tidak apa ", "tidak apa ", "ID Clean Mode");
    } else {
        strcpy(cfg.typing_language, "es");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "espanol ", "espanol ", "Latin omitted passthrough (es)");

        strcpy(cfg.typing_language, "id");
        apply_test_env_cfg(&st, &cfg);
        ok &= test_type_sequence(&st, "tidak apa ", "tidak apa ", "Latin omitted passthrough (id)");

        if (vielotus_has_latin_pending_undo(st.session)) {
            fprintf(stderr, "[FAIL] Unexpected pending Latin undo when table 12 omitted\n");
            ok = false;
        }
    }

    vielotus_destroy_session(st.session);
    if (!ok) {
        return 1;
    }

    printf("ibus-engine-vielotus zero-underline self-test PASSED (libVieLotusCAPI=%s, %s).\n",
           ver ? ver : "unknown",
           has_global_latin ? "8-lang + zero-preedit" : "vi + smart-bilingual + zero-preedit");
    return 0;
}

static void on_bus_disconnected(IBusBus *bus, gpointer user_data) {
    (void)bus;
    (void)user_data;
    ibus_quit();
}

int main(int argc, char **argv) {
    static gboolean opt_ibus = FALSE;
    static gboolean opt_self_test = FALSE;
    static gboolean opt_version = FALSE;
    GError *error = NULL;
    GOptionContext *context;

    static const GOptionEntry entries[] = {
        { "ibus", 'i', 0, G_OPTION_ARG_NONE, &opt_ibus, "Executed by ibus-daemon", NULL },
        { "self-test", 0, 0, G_OPTION_ARG_NONE, &opt_self_test, "Run headless zero-underline self-test", NULL },
        { "version", 'v', 0, G_OPTION_ARG_NONE, &opt_version, "Print version and exit", NULL },
        { NULL }
    };

    context = g_option_context_new("- VieLotus (VieLotusIM) Zero-Underline IBus Engine");
    g_option_context_add_main_entries(context, entries, "ibus-vielotus");

    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_print("Option parsing failed: %s\n", error->message);
        g_error_free(error);
        g_option_context_free(context);
        return 1;
    }
    g_option_context_free(context);

    if (opt_version) {
        printf("ibus-engine-vielotus %s (zero-underline)\n", vielotus_get_version());
        return 0;
    }

    if (opt_self_test) {
        return run_self_test();
    }

    vl_uinput_init(&g_uinput);
    ibus_init();

    IBusBus *bus = ibus_bus_new();
    if (!ibus_bus_is_connected(bus)) {
        g_warning("Cannot connect to IBus daemon!");
        g_object_unref(bus);
        return 1;
    }

    g_signal_connect(bus, "disconnected", G_CALLBACK(on_bus_disconnected), NULL);

    IBusFactory *factory = ibus_factory_new(ibus_bus_get_connection(bus));
    ibus_factory_add_engine(factory, "vielotus", IBUS_TYPE_VIELOTUS_ENGINE);
    ibus_factory_add_engine(factory, "vielotus-vni", IBUS_TYPE_VIELOTUS_ENGINE);

    if (opt_ibus) {
        ibus_bus_request_name(bus, "org.freedesktop.IBus.VieLotus", 0);
    } else {
        const char *snap_dir = getenv("SNAP");
        char comp_path[512];
        if (snap_dir && snap_dir[0] != '\0') {
            snprintf(comp_path, sizeof(comp_path), "%s/usr/share/ibus/component/vielotus.xml", snap_dir);
        } else {
            snprintf(comp_path, sizeof(comp_path), "/usr/share/ibus/component/vielotus.xml");
        }
        IBusComponent *component = ibus_component_new_from_file(comp_path);
        if (component) {
            ibus_bus_register_component(bus, component);
            g_object_unref(component);
        }
    }

    ibus_main();

    if (g_uinput_close_timer_id != 0) {
        g_source_remove(g_uinput_close_timer_id);
        g_uinput_close_timer_id = 0;
    }
    vl_uinput_close(&g_uinput);
    g_object_unref(factory);
    g_object_unref(bus);
    return 0;
}
