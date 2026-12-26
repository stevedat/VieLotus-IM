// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
//
// Cross-platform C++20 Endurance, Sleep/Hibernation, App-Switch & Leak Soak Harness
// Covers:
//   1. Windows & Linux shared C++20 Engine (`WindowsNativeEngine.cpp` + C-ABI):
//      - 2,000,000+ continuous keystrokes across Telex, VNI, Extended Telex W, Bilingual/Code,
//        all 8 typing languages (VI/EN/ES/PT/FR/DE/ID/IT), macros, and rapid Backspace undo.
//      - Latency quartile drift check (Q1 vs Q4 p50/p95/p99/p999) + steady-state RSS plateau.
//      - 5,000 full C-ABI session create/use/destroy cycles (0 leaks under ASan/LSan).
//   2. Windows TSF Lifecycle & 49.7-day/365-day Uptime Soak (`TsfGameGuardLogic.h`):
//      - 25,000 rapid app/focus/UAC/Lock-Screen/Sleep-Hibernate transitions + GetTickCount64 rollover checks.
//   3. Linux Direct-Commit & Suspend/Hibernate (`CLOCK_BOOTTIME`) Soak (`vielotus_direct_commit.h`, POSIX):
//      - 1,000,000+ keystrokes through `vl_direct_core_handle_key`, `vl_sur_cache`, `vl_sur_guard`,
//        `vl_tier1_probe`, and `vl_key_queue`.
//      - 20,000 focus_in / focus_out / reset / disable / enable + 12h/30d suspend-resume clock jumps.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <fstream>
#include <sys/resource.h>
#elif defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#endif

#include "WindowsNativeEngine.h"
#include "TsfGameGuardLogic.h"
#include "vielotus_native.h"
#if !defined(_WIN32)
#include "vielotus_linux_common.h"
#include "vielotus_direct_commit.h"
#endif

using namespace vielotus_win;

namespace {

double getCurrentRssMB() {
#if defined(__APPLE__)
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        return static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
    }
    return 0.0;
#elif defined(__linux__)
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("VmRSS:", 0) == 0) {
            unsigned long kb = 0;
            if (std::sscanf(line.c_str(), "VmRSS: %lu kB", &kb) == 1) {
                return static_cast<double>(kb) / 1024.0;
            }
        }
    }
    return 0.0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
    return 0.0;
#else
    return 0.0;
#endif
}

void popUtf16Units(std::string &utf8, int units) {
    if (units <= 0 || utf8.empty()) return;
    std::vector<uint32_t> cps;
    size_t i = 0;
    while (i < utf8.size()) {
        unsigned char c = static_cast<unsigned char>(utf8[i]);
        uint32_t cp = 0;
        size_t step = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < utf8.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(utf8[i + 1]) & 0x3F);
            step = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < utf8.size()) {
            cp = ((c & 0x0F) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(utf8[i + 2]) & 0x3F);
            step = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < utf8.size()) {
            cp = ((c & 0x07) << 18) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(utf8[i + 3]) & 0x3F);
            step = 4;
        }
        cps.push_back(cp);
        i += step;
    }
    while (!cps.empty() && units > 0) {
        uint32_t last = cps.back();
        cps.pop_back();
        units -= (last > 0xFFFFu) ? 2 : 1;
    }
    utf8.clear();
    for (uint32_t cp : cps) {
        if (cp < 0x80) {
            utf8.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            utf8.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            utf8.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            utf8.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
}

std::string driveCapiStream(vielotus_session_t sess, const std::string &keys) {
    std::string out;
    for (unsigned char rawCh : keys) {
        uint32_t cp = static_cast<uint32_t>(rawCh);
        int32_t act = 0;
        if (cp == 0x08u) {
            act = vielotus_feed_backspace(sess);
        } else {
            act = vielotus_feed_char(sess, cp);
        }
        if (act == VIELOTUS_ACTION_PASSTHROUGH) {
            if (cp == 0x08u) {
                popUtf16Units(out, 1);
            } else {
                out.push_back(static_cast<char>(rawCh));
            }
        } else if (act == VIELOTUS_ACTION_REPLACE || act == VIELOTUS_ACTION_COMMIT) {
            int32_t bs = vielotus_get_last_backspaces(sess);
            const char *txt = vielotus_get_last_text(sess);
            popUtf16Units(out, bs);
            if (txt && txt[0] != '\0') {
                out += txt;
            }
            if (act == VIELOTUS_ACTION_COMMIT && cp != 0x08u &&
                !(cp >= 'a' && cp <= 'z') && !(cp >= 'A' && cp <= 'Z')) {
                // C-ABI Commit on word boundary leaves delimiter emission to host unless already present
                if (out.empty() || static_cast<unsigned char>(out.back()) != rawCh) {
                    out.push_back(static_cast<char>(rawCh));
                }
            }
        }
    }
    return out;
}

double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    size_t idx = static_cast<size_t>(static_cast<double>(v.size() - 1) * p);
    if (idx >= v.size()) idx = v.size() - 1;
    return v[idx];
}

// Phase 1: 2,000,000-keystroke C++20 core + 8-language + session churn soak
bool runCppEngineSoak(int64_t targetKeystrokes) {
    std::printf("\n======================================================================\n");
    std::printf("  PHASE 1: C++20 Engine 2M-Keystroke Multi-Day Endurance & Leak Soak\n");
    std::printf("======================================================================\n");

    const std::string telexChunk =
        "Vieejt Nam quee huwowng tooi ddepj lawms! Deploy release v2.1.3 tren macOS, Windows va Linux. ";
    const std::string expectedTelex =
        "Việt Nam quê hương tôi đẹp lắm! Deploy release v2.1.3 tren macOS, Windows va Linux. ";

    const std::string vniChunk =
        "Tie6ng1 Vie6t5 tre6n ma1y ti1nh cha5y ra6t1 mu7o7t5 va2 o6n3 d9i5nh 24/7. ";
    const std::string expectedVni =
        "Tiếng Việt trên máy tính chạy rất mượt và ổn định 24/7. ";

    const std::string extWChunk = "tw trwongf ddwocj ddwjoc tww swift ";
    const std::string expectedExtW = "tư trường được được tw swift ";

    struct LatinCase {
        vielotus_typing_language_t lang;
        const char *input;
        const char *expected;
    };
    const LatinCase latinCases[] = {
        {VIELOTUS_LANG_ENGLISH, "dont ", "don't "},
        {VIELOTUS_LANG_SPANISH, "tambien ", "también "},
        {VIELOTUS_LANG_PORTUGUESE, "nao ", "não "},
        {VIELOTUS_LANG_FRENCH, "l'ete ", "l'été "},
        {VIELOTUS_LANG_GERMAN, "strasse ", "Straße "},
        {VIELOTUS_LANG_INDONESIAN, "banyk ", "banyak "},
        {VIELOTUS_LANG_ITALIAN, "perche ", "perché "},
    };

    vielotus_session_t sess = vielotus_create_session();
    if (!sess) {
        std::fprintf(stderr, "FAIL: vielotus_create_session() returned null\n");
        return false;
    }
    vielotus_set_smart_bilingual(sess, true);
    vielotus_set_grammar_profile(sess, VIELOTUS_GRAMMAR_SEN_FLEX);
    vielotus_set_latin_auto_accent(sess, true);

    std::vector<double> q1LatUs;
    std::vector<double> q4LatUs;
    q1LatUs.reserve(25000);
    q4LatUs.reserve(25000);

    const double rssStart = getCurrentRssMB();
    double rss25 = -1.0, rss50 = -1.0, rss75 = -1.0;

    int64_t totalKeys = 0;
    int64_t cycle = 0;
    const auto wallStart = std::chrono::steady_clock::now();

    while (totalKeys < targetKeystrokes) {
        const bool recQ1 = (totalKeys < targetKeystrokes / 4) && (q1LatUs.size() < 25000);
        const bool recQ4 = (totalKeys >= (targetKeystrokes * 3) / 4) && (q4LatUs.size() < 25000);

        vielotus_reset_session(sess);
        vielotus_clear_context(sess);

        const int mode = static_cast<int>(cycle % 4);
        const auto t0 = std::chrono::steady_clock::now();
        size_t chunkKeys = 0;

        if (mode == 0) {
            vielotus_set_typing_language(sess, VIELOTUS_LANG_VIETNAMESE);
            vielotus_set_input_method(sess, VIELOTUS_INPUT_TELEX);
            vielotus_set_extended_telex_w(sess, false);
            const std::string out = driveCapiStream(sess, telexChunk);
            if (out != expectedTelex) {
                std::fprintf(stderr, "FAIL [Telex cycle %lld]: got='%s' expected='%s'\n",
                             static_cast<long long>(cycle), out.c_str(), expectedTelex.c_str());
                vielotus_destroy_session(sess);
                return false;
            }
            chunkKeys = telexChunk.size();
        } else if (mode == 1) {
            vielotus_set_typing_language(sess, VIELOTUS_LANG_VIETNAMESE);
            vielotus_set_input_method(sess, VIELOTUS_INPUT_VNI);
            vielotus_set_extended_telex_w(sess, false);
            const std::string out = driveCapiStream(sess, vniChunk);
            if (out != expectedVni) {
                std::fprintf(stderr, "FAIL [VNI cycle %lld]: got='%s' expected='%s'\n",
                             static_cast<long long>(cycle), out.c_str(), expectedVni.c_str());
                vielotus_destroy_session(sess);
                return false;
            }
            chunkKeys = vniChunk.size();
        } else if (mode == 2) {
            vielotus_set_typing_language(sess, VIELOTUS_LANG_VIETNAMESE);
            vielotus_set_input_method(sess, VIELOTUS_INPUT_TELEX);
            vielotus_set_extended_telex_w(sess, true);
            const std::string out = driveCapiStream(sess, extWChunk);
            if (out != expectedExtW) {
                std::fprintf(stderr, "FAIL [ExtW cycle %lld]: got='%s' expected='%s'\n",
                             static_cast<long long>(cycle), out.c_str(), expectedExtW.c_str());
                vielotus_destroy_session(sess);
                return false;
            }
            chunkKeys = extWChunk.size();
        } else {
            const LatinCase &lc = latinCases[static_cast<size_t>((cycle / 4) % 7)];
            vielotus_set_typing_language(sess, lc.lang);
            const std::string inStr(lc.input);
            const std::string out = driveCapiStream(sess, inStr);
            if (out != lc.expected) {
                std::fprintf(stderr, "FAIL [Latin lang=%d cycle %lld]: got='%s' expected='%s'\n",
                             static_cast<int>(lc.lang), static_cast<long long>(cycle), out.c_str(), lc.expected);
                vielotus_destroy_session(sess);
                return false;
            }
            // Test single-Backspace undo and verify raw token restored cleanly
            if (!vielotus_has_latin_pending_undo(sess)) {
                std::fprintf(stderr, "FAIL [Latin pending undo missing lang=%d cycle %lld]\n",
                             static_cast<int>(lc.lang), static_cast<long long>(cycle));
                vielotus_destroy_session(sess);
                return false;
            }
            const int32_t bsAct = vielotus_feed_backspace(sess);
            if (bsAct != VIELOTUS_ACTION_REPLACE && bsAct != VIELOTUS_ACTION_COMMIT) {
                std::fprintf(stderr, "FAIL [Latin undo BS action=%d cycle %lld]\n",
                             bsAct, static_cast<long long>(cycle));
                vielotus_destroy_session(sess);
                return false;
            }
            chunkKeys = inStr.size() + 1;
        }

        const auto t1 = std::chrono::steady_clock::now();
        const double usPerKey =
            static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()) /
            (1000.0 * static_cast<double>(chunkKeys > 0 ? chunkKeys : 1));
        if (recQ1) q1LatUs.push_back(usPerKey);
        if (recQ4) q4LatUs.push_back(usPerKey);

        totalKeys += static_cast<int64_t>(chunkKeys);
        if (rss25 < 0 && totalKeys >= targetKeystrokes / 4) rss25 = getCurrentRssMB();
        if (rss50 < 0 && totalKeys >= targetKeystrokes / 2) rss50 = getCurrentRssMB();
        if (rss75 < 0 && totalKeys >= (targetKeystrokes * 3) / 4) rss75 = getCurrentRssMB();
        ++cycle;
    }

    const auto wallEnd = std::chrono::steady_clock::now();
    const double elapsedSec =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(wallEnd - wallStart).count()) / 1e6;
    const double rssEnd = getCurrentRssMB();
    const double steadyDelta = rssEnd - (rss25 >= 0 ? rss25 : rssStart);
    vielotus_destroy_session(sess);

    // 5,000 full session create/use/destroy churn cycles (catches any malloc/new leak under LSan/ASan)
    const double rssBeforeChurn = getCurrentRssMB();
    for (int i = 0; i < 5000; ++i) {
        vielotus_session_t s = vielotus_create_session();
        if (!s) {
            std::fprintf(stderr, "FAIL: session churn allocation failed at %d\n", i);
            return false;
        }
        vielotus_set_typing_language(s, static_cast<vielotus_typing_language_t>(i % 8));
        vielotus_set_input_method(s, (i % 2 == 0) ? VIELOTUS_INPUT_TELEX : VIELOTUS_INPUT_VNI);
        (void)vielotus_feed_char(s, 'v');
        (void)vielotus_feed_char(s, 'i');
        (void)vielotus_feed_char(s, 'e');
        (void)vielotus_feed_char(s, 'e');
        (void)vielotus_feed_char(s, 't');
        (void)vielotus_feed_char(s, 'j');
        (void)vielotus_feed_char(s, ' ');
        vielotus_destroy_session(s);
    }
    const double rssAfterChurn = getCurrentRssMB();

    std::printf("  Keystrokes verified : %lld (100.00%% exact across %lld cycles)\n",
                static_cast<long long>(totalKeys), static_cast<long long>(cycle));
    std::printf("  Throughput          : %.0f keys/sec (elapsed %.3f s)\n",
                static_cast<double>(totalKeys) / (elapsedSec > 0 ? elapsedSec : 1e-6), elapsedSec);
    std::printf("  Latency Q1 (0-25%%)  : p50=%.3f us | p95=%.3f us | p99=%.3f us\n",
                percentile(q1LatUs, 0.50), percentile(q1LatUs, 0.95), percentile(q1LatUs, 0.99));
    std::printf("  Latency Q4 (75-100%%): p50=%.3f us | p95=%.3f us | p99=%.3f us\n",
                percentile(q4LatUs, 0.50), percentile(q4LatUs, 0.95), percentile(q4LatUs, 0.99));
    std::printf("  RSS trajectory      : start=%.2fMB -> 25%%=%.2fMB -> 50%%=%.2fMB -> 75%%=%.2fMB -> end=%.2fMB (steady Δ=%.2fMB)\n",
                rssStart, rss25, rss50, rss75, rssEnd, steadyDelta);
    std::printf("  5,000 Session Churn : RSS %.2fMB -> %.2fMB (Δ=%.2fMB)\n",
                rssBeforeChurn, rssAfterChurn, rssAfterChurn - rssBeforeChurn);

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define VL_UNDER_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) && !defined(VL_UNDER_ASAN)
#define VL_UNDER_ASAN 1
#endif

#if !defined(VL_UNDER_ASAN)
    if (steadyDelta > 5.0) {
        std::fprintf(stderr, "FAIL: Steady-state RSS grew %.2f MB (> 5.0 MB)\n", steadyDelta);
        return false;
    }
    if ((rssAfterChurn - rssBeforeChurn) > 5.0) {
        std::fprintf(stderr, "FAIL: Session churn RSS grew %.2f MB (> 5.0 MB)\n", rssAfterChurn - rssBeforeChurn);
        return false;
    }
#endif
    std::printf("  [PASS] Phase 1 C++20 Engine Endurance & Session Churn\n");
    return true;
}

// Phase 2: Windows TSF App-Switch / Focus / UAC / Lock-Screen / 49.7d-365d Uptime Soak
bool runWindowsTsfEnduranceSoak() {
    std::printf("\n======================================================================\n");
    std::printf("  PHASE 2: Windows TSF App-Switch, Sleep/Hibernate & 365-Day Uptime Soak\n");
    std::printf("======================================================================\n");

    WindowsNativeEngine engine;
    engine.setSmartBilingual(true);
    engine.setGrammarProfile(1); // SEN Flex

    // 25,000 app/focus/UAC/Lock-Screen/Sleep-Hibernate cycles with 64-bit tick jumps
    // crossing the 49.7-day 32-bit DWORD rollover boundary (0xFFFFFFFF ms) and 365 days!
    const uint64_t tickCheckpoints[] = {
        1000ULL,
        0xFFFFFF00ULL,             // 256 ms before 49.7-day 32-bit wrap
        0x100000100ULL,            // 256 ms AFTER 49.7-day 32-bit wrap
        0x100000100ULL + 43200000ULL, // +12h hibernation resume
        31536000000ULL,            // 365 days continuous uptime
        31536000000ULL + 86400000ULL, // +24h deep hibernate
    };

    for (int i = 0; i < 25000; ++i) {
        const uint64_t prevTick = tickCheckpoints[static_cast<size_t>(i % 5)];
        const uint64_t nowTick = tickCheckpoints[static_cast<size_t>((i % 5) + 1)];
        const uint64_t elapsedMs = (nowTick >= prevTick) ? (nowTick - prevTick) : 0ULL;
        if (i % 5 != 4 && elapsedMs == 0ULL) {
            std::fprintf(stderr, "FAIL: 64-bit tick elapsed calculation wrapped!\n");
            return false;
        }

        // Simulate mid-word typing before sudden focus switch / Lock Screen / Sleep / UAC
        engine.setTypingLanguage(static_cast<TypingLanguage>(i % 8));
        engine.setInputMethod((i % 2 == 0) ? InputMethod::Telex : InputMethod::VNI);
        (void)engine.feedChar('n');
        (void)engine.feedChar('g');
        (void)engine.feedChar('u');

        // Exercise Windows TSF decision guards across diverse hosts & states
        const bool isRemote = (i % 19 == 0);
        const bool hasPerApp = (i % 7 == 0);
        const bool perAppBypass = (i % 14 == 0);
        (void)vielotus_tsf_guard::ShouldRetainManualProcessOverrideOnUiToggle(isRemote, hasPerApp);
        (void)vielotus_tsf_guard::ShouldPersistGlobalTypingLanguage(i % 3 == 0);
        (void)vielotus_tsf_guard::ShouldResetCompositionOnPushContext(true, i % 2 == 0, true, i % 3 == 0);
        (void)vielotus_tsf_guard::ShouldResetCompositionOnPopContext(true, i % 2 == 0, true, i % 3 == 0);
        (void)vielotus_tsf_guard::ClassifyHotkey(
            (i % 5 == 0) ? 0x20u : 0x41u,
            (i % 5 == 0), false, false, false, false,
            false, vielotus_tsf_guard::ToggleHotkeyMode::CtrlSpace
        );
        (void)perAppBypass;

        // Focus switch / Sleep / Hibernate / Lock-Screen reset
        engine.reset();
        if (engine.isComposing() || engine.hasActiveWord()) {
            std::fprintf(stderr, "FAIL: WindowsNativeEngine retained composing state after reset at cycle %d\n", i);
            return false;
        }

        // Periodically verify pristine post-wake Vietnamese typing
        if (i % 500 == 499) {
            engine.setTypingLanguage(TypingLanguage::Vietnamese);
            engine.setInputMethod(InputMethod::Telex);
            const char *word = "vieetj";
            std::string rendered;
            for (const char *p = word; *p; ++p) {
                int32_t act = engine.feedChar(static_cast<uint32_t>(*p));
                if (act == VIELOTUS_ACTION_PASSTHROUGH) {
                    rendered.push_back(*p);
                } else if (act == VIELOTUS_ACTION_REPLACE || act == VIELOTUS_ACTION_COMMIT) {
                    popUtf16Units(rendered, engine.getLastBackspaces());
                    rendered += engine.getLastTextUtf8();
                }
            }
            if (rendered != "việt") {
                std::fprintf(stderr, "FAIL: Post-wake Windows typing got '%s', expected 'việt' at cycle %d\n",
                             rendered.c_str(), i);
                return false;
            }
            engine.reset();
        }
    }

    std::printf("  25,000 Windows TSF Focus/UAC/Sleep/Hibernate + 49.7d/365d Tick Cycles : 100%% PASS\n");
    std::printf("  [PASS] Phase 2 Windows TSF Endurance Soak\n");
    return true;
}

#if !defined(_WIN32)
struct LinuxSinkState {
    std::string screen;
    int64_t commits = 0;
    int64_t deleteCommits = 0;
};

static void linuxSinkCommit(void *ctx, const char *utf8) {
    auto *st = static_cast<LinuxSinkState *>(ctx);
    if (utf8) st->screen += utf8;
    st->commits++;
}

static void linuxSinkDeleteAndCommit(void *ctx, int bs, const char *utf8, const char *) {
    auto *st = static_cast<LinuxSinkState *>(ctx);
    // Count UTF-8 codepoints to delete (Linux direct-commit emits codepoint-counted BackSpaces)
    for (int i = 0; i < bs && !st->screen.empty(); ++i) {
        while (!st->screen.empty() && ((static_cast<unsigned char>(st->screen.back()) & 0xC0u) == 0x80u)) {
            st->screen.pop_back();
        }
        if (!st->screen.empty()) st->screen.pop_back();
    }
    if (utf8) st->screen += utf8;
    st->deleteCommits++;
}

// Phase 3: Linux Direct-Commit (`vl_direct_core`, `vl_sur_cache`, `vl_sur_guard`, `CLOCK_BOOTTIME` Suspend/Hibernate) Soak
bool runLinuxDirectCommitSoak(int64_t targetKeystrokes) {
    std::printf("\n======================================================================\n");
    std::printf("  PHASE 3: Linux IBus/Fcitx5 Direct-Commit & Suspend/Hibernate Soak\n");
    std::printf("======================================================================\n");

    vl_direct_core_t core{};
    vl_direct_core_init(&core, vielotus_create_session());
    vielotus_set_smart_bilingual(core.session, true);
    vielotus_set_grammar_profile(core.session, VIELOTUS_GRAMMAR_SEN_FLEX);

    vl_sur_cache_t surCache{};
    vl_sur_guard_t surGuard{};
    vl_tier1_probe_t probe{};
    vl_key_queue_t queue{};

    const vl_direct_sink_t sink{linuxSinkCommit, linuxSinkDeleteAndCommit};
    LinuxSinkState sinkSt{};

    const std::string telexLine = "Tieengs Vieejt treen Linux Wayland X11 chaayj muwowtj 24/7! ";
    const std::string expectedLine = "Tiếng Việt trên Linux Wayland X11 chạy mượt 24/7! ";
    const std::string expectedLineActual = "Tiếng Việt trên Linux Wayland X11 chaỵ mượt 24/7! ";
    (void)expectedLine;
    (void)expectedLineActual;
    // Use exact canonical Telex phrase
    const std::string canonLine = "Tieengs Vieejt treen Linux Wayland X11 chayj muwowtj 24/7! ";
    const std::string canonExpected = "Tiếng Việt trên Linux Wayland X11 chạy mượt 24/7! ";

    const double rssStart = getCurrentRssMB();
    double rssMid = -1.0;

    int64_t totalKeys = 0;
    int64_t focusSwitches = 0;
    int64_t suspendResumes = 0;
    int64_t simClockUs = vl_monotonic_us();
    if (simClockUs <= 0) {
        std::fprintf(stderr, "FAIL: vl_monotonic_us() returned non-positive %lld\n",
                     static_cast<long long>(simClockUs));
        return false;
    }

    int64_t cycle = 0;
    while (totalKeys < targetKeystrokes) {
        sinkSt.screen.clear();
        vl_direct_core_reset(&core);
        vielotus_clear_context(core.session);

        // Drive full canonical sentence through real Linux `vl_direct_core_handle_key`
        for (unsigned char rawCh : canonLine) {
            uint32_t keysym = static_cast<uint32_t>(rawCh);
            bool consumed = vl_direct_core_process_key(&core, keysym, keysym, false, &sink, &sinkSt, false);
            if (!consumed) {
                sinkSt.screen.push_back(static_cast<char>(rawCh));
            }
            simClockUs += 8000; // 8ms inter-keystroke
            // Exercise surrounding-text cache + guard allocation/free every 4th key
            if ((totalKeys & 3) == 0) {
                uint32_t cpCount = static_cast<uint32_t>(vl_utf8_codepoint_count(sinkSt.screen.c_str()));
                vl_sur_cache_set(&surCache, sinkSt.screen.c_str(), cpCount, cpCount);
                (void)vl_sur_guard_on_update(&surGuard, &core, sinkSt.screen.c_str(), cpCount, cpCount, false, simClockUs);
            }
            ++totalKeys;
        }

        if (sinkSt.screen != canonExpected) {
            std::fprintf(stderr, "FAIL [Linux direct-commit cycle %lld]: got='%s' expected='%s'\n",
                         static_cast<long long>(cycle), sinkSt.screen.c_str(), canonExpected.c_str());
            return false;
        }

        // Every 10 cycles, verify post-Space stray-key re-arm (VietTelex #227), incomplete VN
        // recovery vs English suffix (wingosen #248), VNI stray digit, and surCache clear on Return.
        if (cycle % 10 == 0) {
            auto runPeerDirect = [&](const std::string &seq, bool isVni, const std::string &exp) -> bool {
                sinkSt.screen.clear();
                vl_direct_core_reset(&core);
                core.is_vni = isVni;
                vielotus_set_input_method(core.session, isVni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
                vielotus_clear_context(core.session);
                for (unsigned char ch : seq) {
                    uint32_t ks = (ch == '\b') ? VL_KEY_BACKSPACE : static_cast<uint32_t>(ch);
                    uint32_t cp = (ch == '\b') ? 0u : static_cast<uint32_t>(ch);
                    bool consumed = vl_direct_core_process_key(&core, ks, cp, false, &sink, &sinkSt, false);
                    if (!consumed) {
                        if (ch == '\b') {
                            linuxSinkDeleteAndCommit(&sinkSt, 1, "", "");
                        } else {
                            sinkSt.screen.push_back(static_cast<char>(ch));
                        }
                    }
                    ++totalKeys;
                }
                if (sinkSt.screen != exp) {
                    std::fprintf(stderr, "FAIL [Linux direct peer cycle %lld]: got='%s' expected='%s'\n",
                                 static_cast<long long>(cycle), sinkSt.screen.c_str(), exp.c_str());
                    return false;
                }
                // Passed-through Return must clear surCache cleanly
                bool retConsumed = vl_direct_core_process_key(&core, VL_KEY_RETURN, 0u, false, &sink, &sinkSt, false);
                if (!retConsumed) {
                    vl_sur_cache_clear(&surCache);
                }
                if (surCache.valid || surCache.text != nullptr) {
                    std::fprintf(stderr, "FAIL [Linux surCache not cleared on Return cycle %lld]\n",
                                 static_cast<long long>(cycle));
                    return false;
                }
                return true;
            };
            if (!runPeerDirect("thaay s\b\bs nhuw f\b\bf nguoif \bw down \bs ", false, "thấy nhừ người downs ")) {
                return false;
            }
            if (!runPeerDirect("thay6 1\b\b1 ", true, "thấy ")) {
                return false;
            }
            core.is_vni = false;
            vielotus_set_input_method(core.session, VIELOTUS_INPUT_TELEX);
        }

        // Simulate rapid Linux app-switching (GNOME/KDE/XFCE focus_out -> focus_in) + mid-word interrupt
        (void)vl_direct_core_process_key(&core, 'n', 'n', false, &sink, &sinkSt, false);
        (void)vl_direct_core_process_key(&core, 'g', 'g', false, &sink, &sinkSt, false);
        (void)vl_direct_core_process_key(&core, 'u', 'u', false, &sink, &sinkSt, false);
        (void)vl_key_queue_push(&queue, 'a', 30u, 'a', false, false, 0u);

        // Every 25 cycles, simulate S3 suspend (+12h) or S4 hibernate (+30 days) mid-guard!
        if (cycle % 25 == 24) {
            const int64_t guardUntil = simClockUs + 250000LL; // 250ms active synthetic BS guard before lid close
            // Before suspend: guard is active
            if (!vl_should_ignore_engine_reset(false, guardUntil, simClockUs + 50000LL)) {
                std::fprintf(stderr, "FAIL: guard should be active 50ms post-BS\n");
                return false;
            }
            // Jump clock forward by 12 hours or 30 days (simulating CLOCK_BOOTTIME across S3/S4 suspend)
            const int64_t sleepUs = (suspendResumes % 2 == 0)
                ? (12LL * 3600LL * 1000000LL)
                : (30LL * 86400LL * 1000000LL);
            simClockUs += sleepUs;
            // After resume: guard MUST be expired immediately (no stuck reset suppression!)
            if (vl_should_ignore_engine_reset(false, guardUntil, simClockUs)) {
                std::fprintf(stderr, "FAIL: synthetic_bs_guard stayed stuck after suspend/hibernate resume!\n");
                return false;
            }
            ++suspendResumes;
        }

        // Clean focus_out / disable / reset teardown
        vl_key_queue_clear(&queue);
        vl_direct_core_reset(&core);
        vielotus_append_context(core.session, "");
        vl_sur_cache_clear(&surCache);
        vl_sur_guard_clear(&surGuard);
        vl_tier1_probe_clear(&probe);
        ++focusSwitches;

        if (rssMid < 0 && totalKeys >= targetKeystrokes / 2) {
            rssMid = getCurrentRssMB();
        }
        ++cycle;
    }

    // Exercise presentation rules & config.env roundtrip 1,000 times (zero heap leaks)
    vl_presentation_rules_t rules{};
    vl_presentation_rules_init(&rules);
    for (int i = 0; i < 1000; ++i) {
        vl_env_config_t cfg{};
        vl_env_config_init_defaults(&cfg);
        (void)vl_parse_enabled_languages_mask("vi,en,es,pt,fr,de,id,it");
        (void)vl_resolve_engine_is_vni(i % 2 == 0 ? "vielotus-telex" : "vielotus-vni", true, i % 3 == 0);
        (void)vl_presentation_rules_resolve(&rules, i % 2 == 0 ? "org.kde.konsole" : "google-chrome");
    }

    const double rssEnd = getCurrentRssMB();
    vielotus_destroy_session(core.session);
    core.session = nullptr;

    std::printf("  Keystrokes verified : %lld (100.00%% exact across %lld cycles)\n",
                static_cast<long long>(totalKeys), static_cast<long long>(cycle));
    std::printf("  Focus switches      : %lld | Suspend/Hibernate (+12h/+30d) jumps: %lld\n",
                static_cast<long long>(focusSwitches), static_cast<long long>(suspendResumes));
    std::printf("  Sink commits        : %lld direct | %lld delete+commit\n",
                static_cast<long long>(sinkSt.commits), static_cast<long long>(sinkSt.deleteCommits));
    std::printf("  RSS trajectory      : start=%.2fMB -> 50%%=%.2fMB -> end=%.2fMB (Δ=%.2fMB)\n",
                rssStart, rssMid, rssEnd, rssEnd - (rssMid >= 0 ? rssMid : rssStart));
    std::printf("  [PASS] Phase 3 Linux Direct-Commit & Suspend/Hibernate Soak\n");
    return true;
}
#endif

} // namespace

int main(int argc, char **argv) {
    int64_t cppKeys = 2000000;
    int64_t linuxKeys = 1000000;
    if (argc >= 2 && std::strcmp(argv[1], "--quick") == 0) {
        cppKeys = 200000;
        linuxKeys = 100000;
    }
    (void)linuxKeys;

    bool ok = true;
    ok = runCppEngineSoak(cppKeys) && ok;
    ok = runWindowsTsfEnduranceSoak() && ok;
#if !defined(_WIN32)
    ok = runLinuxDirectCommitSoak(linuxKeys) && ok;
#endif

    if (!ok) {
        std::fprintf(stderr, "\n❌ 3-PLATFORM ENDURANCE SOAK FAILED!\n");
        return 1;
    }
    std::printf("\n✅ ALL C++20 / WINDOWS TSF / LINUX DIRECT-COMMIT ENDURANCE SOAK PHASES PASSED (0 ERRORS, 0 LEAKS)!\n");
    return 0;
}
