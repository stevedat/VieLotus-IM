/*
 * VieLotusIM (Sen Việt) — Deterministic C++20/C11 Memory-Safety & Fuzz Gate
 * Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
 *
 * Fixed-seed adversarial property & fuzz harness executed under ASan + UBSan
 * (+ LSan on Linux) to enforce memory safety across:
 *   - WindowsNativeEngine.cpp (C++20 core & C-ABI session lifecycle)
 *   - CrossPlatform/common/vielotus_direct_commit.h (UTF-8 LCP diff, shadow
 *     buffer, surrounding-text guards, Tier-1/Tier-2 probes, FIFO batch drain)
 *   - CrossPlatform/common/vielotus_linux_common.h (App-ID canonicalizer,
 *     Flatpak reverse-DNS leaf extraction, typing-modes.yml parser/matcher)
 *   - Macro JSON parser & long uninterrupted typing bursts
 */

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "vielotus_direct_commit.h"

namespace {

uint64_t g_rng_state = 0x9e3779b97f4a7c15ULL;

uint64_t next_u64() {
    uint64_t x = g_rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_rng_state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

void noop_commit(void *, const char *utf8) {
    assert(utf8 != nullptr);
    (void)strlen(utf8);
}

void noop_del_commit(void *, int bs, const char *utf8, const char *prev_shadow) {
    assert(bs >= 0);
    assert(utf8 != nullptr);
    (void)strlen(utf8);
    if (prev_shadow != nullptr) {
        (void)strlen(prev_shadow);
    }
}

std::string make_adversarial_str(size_t max_len) {
    const size_t len = static_cast<size_t>(next_u64() % (max_len + 1));
    std::string s;
    s.reserve(len);
    static const char *const kChunks[] = {
        "a", "e", "o", "u", "d", "s", "f", "r", "x", "j", "w", "z", " ", "\n",
        "Việt", "tiếng", "được", "người", "hòa", "ế", "ử", "quốc",
        "\xC0", "\xFF", "\xE2\x82", "\xF0\x9F\x98", "\x80\x80",
        ":", "/", ".", "_", "-", "gtk4-im:", "qt6-im:", "snap.", ".desktop", "*"
    };
    constexpr size_t kChunkCount = sizeof(kChunks) / sizeof(kChunks[0]);
    while (s.size() < len) {
        s.append(kChunks[next_u64() % kChunkCount]);
    }
    if (s.size() > len) {
        s.resize(len); /* Deliberately truncates mid-UTF-8 sequences */
    }
    return s;
}

void assert_core_invariants(const vl_direct_core_t &core) {
    assert(std::memchr(core.shadow, '\0', sizeof(core.shadow)) != nullptr);
    assert(std::memchr(core.last_committed, '\0', sizeof(core.last_committed)) != nullptr);
    assert(std::memchr(core.rearm_committed, '\0', sizeof(core.rearm_committed)) != nullptr);
}

void run_extreme_edge_checks(vl_direct_core_t &core, const vl_direct_sink_t &sink) {
    /* 1. Extreme keysyms & invalid/surrogate Unicode codepoints */
    static const uint32_t kBadCodepoints[] = {
        0u, 1u, 0x7Fu, 0x80u, 0xD800u, 0xDFFFu, 0xFFFEu,
        0x10FFFFu, 0x110000u, 0x7FFFFFFFu, 0xFFFFFFFFu
    };
    for (uint32_t cp : kBadCodepoints) {
        (void)vl_direct_core_process_key(&core, cp, cp, false, &sink, nullptr, false);
        assert_core_invariants(core);
        (void)vl_direct_core_process_key(&core, cp, cp, true, &sink, nullptr, true);
        assert_core_invariants(core);
    }

    /* 2. Malformed & truncated UTF-8 across UTF-8 and surrounding helpers */
    static const char *const kBadUtf8[] = {
        "", "\x80", "\xC0\xAF", "\xE0\x80", "\xF0\x90\x80",
        "\xF8\x88\x80\x80\x80", "\xFF\xFE\xFD",
        "a\xC3", "Việt\xE1\xBB", "đư\xC6"
    };
    for (const char *s : kBadUtf8) {
        const size_t cnt = vl_utf8_codepoint_count(s);
        const char *end = vl_utf8_offset_ptr(s, cnt);
        if (end > s) {
            const char *prev = vl_utf8_prev_ptr(s, end);
            assert(prev >= s && prev <= end);
        }
        (void)vl_surrounding_matches_tail(s, static_cast<uint32_t>(cnt), "Việt", 1);
        (void)vl_surrounding_matches_tail(s, 99999u, "Việt", 2);
        (void)vl_surrounding_matches_tail(s, 1u, s, 1);
        (void)vl_extract_suffix_after_cursor(s, static_cast<uint32_t>(cnt));
        (void)vl_extract_suffix_after_cursor(s, 99999u);
    }

    /* 3. Small destination buffers for App-ID normalizer & leaf extractor */
    static const size_t kCaps[] = { 1, 2, 4, 8, 16, 256 };
    for (size_t cap : kCaps) {
        char buf[256];
        std::memset(buf, 0x5A, sizeof(buf));
        (void)vl_normalize_linux_app_id("gtk4-im:org.mozilla.firefox.desktop", buf, cap);
        assert(std::memchr(buf, '\0', cap) != nullptr);

        std::memset(buf, 0x5A, sizeof(buf));
        (void)vl_extract_reverse_dns_leaf("org.mozilla.firefox", buf, cap);
        assert(std::memchr(buf, '\0', cap) != nullptr);
    }

    /* 4. Uninterrupted 1,200-char typing burst + 1,500 Backspaces (overflow guard) */
    vl_direct_core_reset(&core);
    for (int i = 0; i < 1200; ++i) {
        const uint32_t kv = static_cast<uint32_t>('a' + (i % 26));
        (void)vl_direct_core_process_key(&core, kv, kv, false, &sink, nullptr, false);
        assert_core_invariants(core);
    }
    for (int i = 0; i < 1500; ++i) {
        (void)vl_direct_core_process_key(&core, VL_KEY_BACKSPACE, VL_KEY_BACKSPACE, false, &sink, nullptr, false);
        assert_core_invariants(core);
    }

    /* 5. Malformed macro JSON payloads */
    static const char *const kBadMacros[] = {
        "", "{", "}", "[]", "{\"a\":\"\\", "{\"\":\"\"}",
        "{\"a\":\"b\",\"c\":123}",
        ("{\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\":"
         "\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"}")
    };
    for (const char *m : kBadMacros) {
        (void)vielotus_load_macros_json(m);
    }
    vielotus_reset_default_macros();

    /* 6. Post-Space re-arm (VietTelex #227), incomplete VN vs English suffix (wingosen #248),
     *    and surrounding-text cache clear on passthrough Return/Delete (fcitx5-unikey PR #69) */
    vl_direct_core_reset(&core);
    core.is_vni = false;
    vielotus_set_input_method(core.session, VIELOTUS_INPUT_TELEX);
    vielotus_set_smart_bilingual(core.session, true);
    const char *peerSeqs[] = {
        "thaay s\b\bs ", "nhuw f\b\bf ", "thaay sx\b\b\bs ",
        "nguoif \bw ", "nguoif \b\b", "down \bs ", "test \bs "
    };
    for (const char *seq : peerSeqs) {
        for (const unsigned char *p = reinterpret_cast<const unsigned char *>(seq); *p; ++p) {
            uint32_t ks = (*p == '\b') ? VL_KEY_BACKSPACE : static_cast<uint32_t>(*p);
            uint32_t cp = (*p == '\b') ? 0u : static_cast<uint32_t>(*p);
            (void)vl_direct_core_process_key(&core, ks, cp, false, &sink, nullptr, false);
            assert_core_invariants(core);
        }
    }
    vl_direct_core_reset(&core);
    core.is_vni = true;
    vielotus_set_input_method(core.session, VIELOTUS_INPUT_VNI);
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>("thay6 1\b\b1 "); *p; ++p) {
        uint32_t ks = (*p == '\b') ? VL_KEY_BACKSPACE : static_cast<uint32_t>(*p);
        uint32_t cp = (*p == '\b') ? 0u : static_cast<uint32_t>(*p);
        (void)vl_direct_core_process_key(&core, ks, cp, false, &sink, nullptr, false);
        assert_core_invariants(core);
    }
    core.is_vni = false;
    vielotus_set_input_method(core.session, VIELOTUS_INPUT_TELEX);

    vl_sur_cache_t edgeSc{};
    for (const char *s : kBadUtf8) {
        vl_sur_cache_set(&edgeSc, s, 4u, 4u);
        assert(edgeSc.valid && edgeSc.text != nullptr);
        vl_sur_cache_clear(&edgeSc);
        assert(!edgeSc.valid && edgeSc.text == nullptr);
    }
}

} /* namespace */

int main() {
    const vl_direct_sink_t sink = { noop_commit, noop_del_commit };

    vl_direct_core_t core;
    vl_direct_core_init(&core, vielotus_create_session());
    assert(core.session != nullptr);

    run_extreme_edge_checks(core, sink);

    /* 1. 40,000 adversarial keystroke, surrounding-text, probe & queue drain steps */
    vl_sur_cache_t sc{};
    vl_sur_guard_t sg;
    std::memset(&sg, 0, sizeof(sg));
    vl_tier1_probe_t t1;
    std::memset(&t1, 0, sizeof(t1));
#ifdef VL_TIER2_PROBE_TTL_US
    vl_tier2_verifier_t t2;
    std::memset(&t2, 0, sizeof(t2));
#endif
    vl_key_queue_t queue;
    vl_key_queue_clear(&queue);

    int64_t t_us = 100000;
    uint64_t seq = 1;
    for (int i = 0; i < 40000; ++i) {
        t_us += static_cast<int64_t>(next_u64() % 500000);
        const uint64_t r = next_u64() % 100;

        if (r < 55) {
            uint32_t kv = static_cast<uint32_t>(32 + (next_u64() % 95));
            if (next_u64() % 10 == 0) kv = VL_KEY_BACKSPACE;
            if (next_u64() % 20 == 0) kv = VL_KEY_RETURN;
            if (next_u64() % 30 == 0) kv = VL_KEY_LEFT;
            bool consumed = vl_direct_core_process_key(
                &core, kv, kv, (next_u64() & 1u) != 0, &sink, nullptr, (next_u64() % 15) == 0
            );
            if (!consumed && (kv == VL_KEY_RETURN || kv == VL_KEY_LEFT || kv == VL_KEY_BACKSPACE)) {
                vl_sur_cache_clear(&sc);
            }
            assert_core_invariants(core);
        } else if (r < 72) {
            const std::string sur = make_adversarial_str(700);
            const uint32_t cur = (next_u64() % 4 == 0)
                ? UINT32_MAX
                : static_cast<uint32_t>(next_u64() % (sur.size() + 10));
            const uint32_t anc = (next_u64() % 4 == 0)
                ? UINT32_MAX
                : static_cast<uint32_t>(next_u64() % (sur.size() + 10));
            seq++;
            vl_sur_cache_set(&sc, sur.c_str(), cur, anc);
            (void)vl_sur_guard_on_update(&sg, &core, sur.c_str(), cur, anc, (next_u64() & 1u) != 0, t_us);
            const uint32_t mod_kv = static_cast<uint32_t>('a' + (next_u64() % 26));
            (void)vl_sur_guard_before_key(&sg, &core, mod_kv, sur.c_str(), cur, anc, t_us);

            int32_t del_off = 0;
            uint32_t del_len = 0;
            char cbuf[VL_SHADOW_MAX];
            if (vl_direct_try_adopt_surrounding_modifier(
                    &core, mod_kv, sur.c_str(), cur, anc, &del_off, &del_len, cbuf, sizeof(cbuf))) {
                assert(del_len > 0);
                assert(del_off <= 0 && del_off >= -static_cast<int32_t>(del_len));
                assert(std::memchr(cbuf, '\0', sizeof(cbuf)) != nullptr);
            }
            bool heal = false;
            (void)vl_tier1_probe_observe(&t1, sur.c_str(), cur, anc, t_us, seq, &heal);
#ifdef VL_TIER2_PROBE_TTL_US
            (void)vl_tier2_verifier_observe(&t2, sur.c_str(), cur, anc, t_us, seq);
#endif
            assert_core_invariants(core);
        } else if (r < 82) {
            /* Exercise coalesced FIFO key queue & batch drainer */
            const int burst = static_cast<int>(1 + (next_u64() % 8));
            for (int k = 0; k < burst; ++k) {
                const uint32_t kv = (next_u64() % 6 == 0)
                    ? VL_KEY_BACKSPACE
                    : static_cast<uint32_t>('a' + (next_u64() % 26));
                (void)vl_key_queue_push(&queue, kv, 0, kv, false, false, 0);
                assert(queue.len <= VL_KEY_QUEUE_CAP);
            }
            vl_drain_result_t drain_res;
            vl_drain_batch_step(&core, &queue, "", &drain_res);
            assert(queue.len <= VL_KEY_QUEUE_CAP);
            assert_core_invariants(core);
        } else if (r < 92) {
            core.is_vni = (next_u64() & 1u) != 0;
            core.typing_lang = static_cast<int>(next_u64() % 8);
            core.developer_mode = (next_u64() & 1u) != 0;
            vielotus_set_input_method(core.session, core.is_vni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
            vielotus_set_typing_language(core.session, static_cast<vielotus_typing_language_t>(core.typing_lang));
            vielotus_set_smart_bilingual(core.session, (next_u64() & 1u) != 0);
            vielotus_set_extended_telex_w(core.session, (next_u64() & 1u) != 0);
        } else {
            vl_key_queue_clear(&queue);
            vl_direct_core_reset(&core);
            vl_sur_cache_clear(&sc);
            vl_sur_guard_clear(&sg);
            vl_tier1_probe_clear(&t1);
#ifdef VL_TIER2_PROBE_TTL_US
            vl_tier2_verifier_clear(&t2);
#endif
        }
    }
    vl_key_queue_clear(&queue);
    vl_sur_cache_clear(&sc);
    vl_sur_guard_clear(&sg);
    vielotus_destroy_session(core.session);

    /* 2. 10,000 adversarial Linux App-ID normalizer & typing-modes.yml parser cases */
    for (int i = 0; i < 10000; ++i) {
        const std::string raw = make_adversarial_str(400);
        char norm[256];
        char leaf[128];
        if (vl_normalize_linux_app_id(raw.c_str(), norm, sizeof(norm))) {
            assert(std::memchr(norm, '\0', sizeof(norm)) != nullptr);
            if (vl_extract_reverse_dns_leaf(norm, leaf, sizeof(leaf))) {
                assert(std::memchr(leaf, '\0', sizeof(leaf)) != nullptr);
                assert(std::strcmp(leaf, "bin") != 0);
                assert(std::strcmp(leaf, "exe") != 0);
                assert(std::strcmp(leaf, "desktop") != 0);
            }
        }
        if (i % 10 == 0) {
            const std::string yaml = make_adversarial_str(600);
            vl_presentation_rules_t rules;
            vl_presentation_rules_init(&rules);
            vl_presentation_rules_parse_text(&rules, yaml.c_str());
            assert(rules.count <= VL_MAX_PRESENTATION_RULES);
            (void)vl_presentation_rules_resolve(&rules, raw.c_str());
        }
    }

    /* 3. 2,000 malformed macro JSON fuzz payloads */
    for (int i = 0; i < 2000; ++i) {
        const std::string bad_json = make_adversarial_str(500);
        (void)vielotus_load_macros_json(bad_json.c_str());
    }
    vielotus_reset_default_macros();

    std::printf("MEMORY_SAFETY_FUZZ_PASS: 52,000 adversarial steps + extreme edges clean.\n");
    return 0;
}
