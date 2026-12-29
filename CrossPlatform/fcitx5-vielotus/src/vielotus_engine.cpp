/*
 * VieLotusIM (Sen Việt) — Fcitx5 Zero-Underline Direct-Commit Engine
 * Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
 *
 * Commits Vietnamese & 7 global Latin languages directly via C-ABI (vielotus.h)
 * and shared direct-commit core (vielotus_direct_commit.h) without linking or
 * invoking any Fcitx5 input panel / client composition underline APIs.
 */

#include "vielotus_engine.h"


#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>

#include <fcitx-config/iniparser.h>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/misc.h>
#include <fcitx/statusarea.h>
#include <fcitx/userinterfacemanager.h>

namespace fcitx {

namespace {

constexpr const char *kSystemTypingModesPath =
    "/usr/share/fcitx5/vielotus/typing-modes.yml";

std::string resolveSettingsBinaryPath() {
    if (::access("/usr/bin/vielotus-settings", X_OK) == 0) {
        return "/usr/bin/vielotus-settings";
    }
    if (::access("/usr/local/bin/vielotus-settings", X_OK) == 0) {
        return "/usr/local/bin/vielotus-settings";
    }
    return {};
}

bool hasFcitx5ConfigTool() {
    if (::access("/usr/bin/fcitx5-configtool", X_OK) == 0 ||
        ::access("/usr/local/bin/fcitx5-configtool", X_OK) == 0) {
        return true;
    }
    const char *pathEnv = std::getenv("PATH");
    if (!pathEnv || !*pathEnv) {
        return false;
    }
    std::string dirs(pathEnv);
    size_t start = 0;
    while (start <= dirs.size()) {
        size_t end = dirs.find(':', start);
        if (end == std::string::npos) {
            end = dirs.size();
        }
        if (end > start) {
            std::string cand = dirs.substr(start, end - start) + "/fcitx5-configtool";
            if (::access(cand.c_str(), X_OK) == 0) {
                return true;
            }
        }
        start = end + 1;
    }
    return false;
}

bool isVniEntryName(const std::string &name) {
    return name.find("vni") != std::string::npos ||
           name.find("VNI") != std::string::npos;
}

uint16_t rawCodeToEvdev(int rawCode) {
    if (rawCode >= 8 && rawCode <= 135) {
        return static_cast<uint16_t>(rawCode - 8);
    }
    return 0u;
}

int evdevToRawCode(uint16_t evdevCode) {
    if (evdevCode >= 1u && evdevCode <= 127u) {
        return static_cast<int>(evdevCode) + 8;
    }
    return 0;
}

std::string resolveFcitxConfFilePath() {
    const char *xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] == '/') {
        return std::string(xdg) + "/fcitx5/conf/vielotus.conf";
    }
    const char *home = std::getenv("HOME");
    if (home && home[0] == '/') {
        return std::string(home) + "/.config/fcitx5/conf/vielotus.conf";
    }
    return {};
}

VieLotusBsBackend toFcitxBsBackend(vl_bs_backend_t b) {
    switch (b) {
        case VL_BS_UINPUT:
            return VieLotusBsBackend::Uinput;
        case VL_BS_AUTO:
            return VieLotusBsBackend::Auto;
        case VL_BS_FORWARD:
        default:
            return VieLotusBsBackend::Forward;
    }
}

vl_bs_backend_t fromFcitxBsBackend(VieLotusBsBackend b) {
    switch (b) {
        case VieLotusBsBackend::Uinput:
            return VL_BS_UINPUT;
        case VieLotusBsBackend::Auto:
            return VL_BS_AUTO;
        case VieLotusBsBackend::Forward:
        default:
            return VL_BS_FORWARD;
    }
}

uint32_t clampBsDelayUs(int rawDelayUs) {
    if (rawDelayUs < 0) {
        return 0u;
    }
    if (rawDelayUs > static_cast<int>(VL_MAX_BS_DELAY_US)) {
        return VL_MAX_BS_DELAY_US;
    }
    return static_cast<uint32_t>(rawDelayUs);
}

std::string extractBoundedWindowBeforeCursor(const char *txt, uint32_t cursorPos) {
    if (!txt || cursorPos == 0) {
        return {};
    }
    const size_t totalCp = vl_utf8_codepoint_count(txt);
    if (static_cast<size_t>(cursorPos) > totalCp) {
        return {};
    }
    const char *end = vl_utf8_offset_ptr(txt, static_cast<size_t>(cursorPos));
    const char *start = txt;
    size_t bytes = static_cast<size_t>(end - start);
    if (bytes > 256u) {
        start = end - 256u;
        while (start < end && ((static_cast<unsigned char>(*start) & 0xC0u) == 0x80u)) {
            ++start;
        }
        bytes = static_cast<size_t>(end - start);
    }
    return std::string(start, bytes);
}

} // namespace

// ============================================================================
// VieLotusState
// ============================================================================

VieLotusState::VieLotusState(VieLotusEngine *engine, InputContext *ic)
    : engine_(engine), ic_(ic) {
    std::memset(&surCache_, 0, sizeof(surCache_));
    std::memset(&surGuard_, 0, sizeof(surGuard_));
    std::memset(&tier1Probe_, 0, sizeof(tier1Probe_));
    std::memset(&tier2Verifier_, 0, sizeof(tier2Verifier_));
    std::memset(&queue_, 0, sizeof(queue_));

    vl_direct_core_init(&core_, vielotus_create_session());
    seenWakeGen_ = engine_ ? engine_->currentWakeGeneration() : 0;
    applyConfig(false, false);
}

VieLotusState::~VieLotusState() {
    syntheticBsGuardUntilUs_ = 0;
    flushPendingNow(false);
    vl_key_queue_clear(&queue_);
    vl_sur_cache_clear(&surCache_);
    vl_sur_guard_clear(&surGuard_);
    vl_tier1_probe_clear(&tier1Probe_);
    vl_tier2_verifier_clear(&tier2Verifier_);
    if (core_.session) {
        vielotus_destroy_session(core_.session);
        core_.session = nullptr;
    }
}

void VieLotusState::sinkCommitBridge(void *ctx, const char *utf8) {
    static_cast<VieLotusState *>(ctx)->sinkCommit(utf8);
}

void VieLotusState::sinkDeleteAndCommitBridge(
    void *ctx,
    int bs,
    const char *utf8,
    const char *prevShadow
) {
    static_cast<VieLotusState *>(ctx)->sinkDeleteAndCommit(bs, utf8, prevShadow);
}

std::string VieLotusState::labCtxTag() const {
    const uint64_t caps = ic_ ? ic_->capabilityFlags().toInteger() : 0ull;
    const vl_env_config_t &cfg = engine_->envConfig();
    const char *mode = "z-fwd";
    if (hasUsableSurrounding() &&
        !tier1Probe_.failed &&
        !surGuard_.transient_sink &&
        cfg.direct_bs_backend == VL_BS_AUTO) {
        mode = "z-t1";
    } else if (cfg.direct_bs_backend == VL_BS_UINPUT &&
               engine_->uinput()->initialized) {
        mode = "z-uinput";
    }
    char buf[96];
    const std::string prog = ic_ ? ic_->program() : std::string();
    const uint32_t boostMs = tier2Verifier_.adaptive_boost_ms;
    if (!prog.empty()) {
        if (boostMs > 0u) {
            std::snprintf(buf, sizeof(buf), "%.40s/%s+%ums", prog.c_str(), mode, boostMs);
        } else {
            std::snprintf(buf, sizeof(buf), "%.48s/%s", prog.c_str(), mode);
        }
    } else {
        if (boostMs > 0u) {
            std::snprintf(buf, sizeof(buf), "cap=0x%llx/%s+%ums",
                          static_cast<unsigned long long>(caps), mode, boostMs);
        } else {
            std::snprintf(buf, sizeof(buf), "cap=0x%llx/%s",
                          static_cast<unsigned long long>(caps), mode);
        }
    }
    return std::string(buf);
}

bool VieLotusState::hasInFlightUinput(int64_t nowUs, uint32_t *outWaitMs) const {
    bool inFlight = false;
    uint32_t waitMs = 0;
    if (expectedUinputBsPress_ > 0 || expectedUinputBsRelease_ > 0) {
        inFlight = true;
        waitMs = 50u;
    }
    if (expectedUinputFwdKeyval_ != 0 && nowUs < expectedUinputFwdUntilUs_) {
        inFlight = true;
        const uint32_t remMs = static_cast<uint32_t>(
            (expectedUinputFwdUntilUs_ - nowUs + 999LL) / 1000LL
        );
        if (remMs > waitMs) {
            waitMs = remMs;
        }
    }
    if (outWaitMs) {
        *outWaitMs = waitMs;
    }
    return inFlight;
}

bool VieLotusState::isClientSensitive() const {
    if (!ic_) {
        return false;
    }
    const CapabilityFlags caps = ic_->capabilityFlags();
    /* Keep CapabilityFlag::Url active so browser address-bar Vietnamese search
     * queries still compose; scheme/domain tokens (://, mailto:, .tld) are
     * protected at the engine level instead. */
    return caps.testAny(CapabilityFlags{
        CapabilityFlag::Password,
        CapabilityFlag::Sensitive,
        CapabilityFlag::Email,
        CapabilityFlag::Digit,
        CapabilityFlag::Number,
        CapabilityFlag::Dialable
    });
}

bool VieLotusState::hasUsableSurrounding() const {
    if (!ic_) {
        return false;
    }
    const CapabilityFlags caps = ic_->capabilityFlags();
    if (!caps.test(CapabilityFlag::SurroundingText) ||
        caps.test(CapabilityFlag::Terminal)) {
        return false;
    }
    if (core_.is_sensitive_field ||
        core_.active_presentation_mode == VL_PRESENTATION_PASSTHROUGH) {
        return false;
    }
    if (surGuard_.transient_sink || !surCache_.valid) {
        return false;
    }
    return true;
}

vl_presentation_mode_t VieLotusState::resolvePresentationMode() const {
    if (!ic_) {
        return VL_PRESENTATION_AUTOMATIC;
    }
    return engine_->resolveClientMode(ic_->program());
}

void VieLotusState::cancelTimer() {
    timerMode_ = PendingTimerMode::None;
    if (pendingTimer_) {
        pendingTimer_->setEnabled(false);
    }
}

void VieLotusState::armTimer(PendingTimerMode mode, uint32_t delayMs) {
    timerMode_ = mode;
    const uint32_t effMs = delayMs > 0 ? delayMs : 1u;
    const uint64_t fireUs =
        fcitx::now(CLOCK_MONOTONIC) + static_cast<uint64_t>(effMs) * 1000ULL;
    if (!pendingTimer_) {
        pendingTimer_ = engine_->instance()->eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,
            fireUs,
            0,
            [this](EventSourceTime *src, uint64_t) {
                return handleTimerFired(src);
            }
        );
        if (pendingTimer_) {
            pendingTimer_->setOneShot();
            pendingTimer_->setEnabled(true);
        }
    } else {
        pendingTimer_->setTime(fireUs);
        pendingTimer_->setOneShot();
        pendingTimer_->setEnabled(true);
    }
}

bool VieLotusState::handleTimerFired(EventSourceTime *src) {
    const PendingTimerMode firedMode = timerMode_;
    timerMode_ = PendingTimerMode::None;
    if (src) {
        src->setEnabled(false);
    }
    if (firedMode == PendingTimerMode::BsWarmup) {
        onPendingBsTimeout();
    } else if (firedMode == PendingTimerMode::Commit) {
        onPendingCommitTimeout();
    }
    return timerMode_ != PendingTimerMode::None;
}

void VieLotusState::applyConfig(bool isVni, bool forceResetIfModeChanged) {
    const bool wasVni = core_.is_vni;
    const int wasTypingLang = core_.typing_lang;
    const bool wasSmartBilingual = lastAppliedSmartBilingual_;
    const int effTypingLang = engine_->resolveTypingLanguageForIc(ic_);
    core_.is_vni = isVni;
    engine_->applyGlobalSettingsToSession(core_.session, isVni, effTypingLang);
    const vl_env_config_t &cfg = engine_->envConfig();
    core_.typing_lang = effTypingLang;
    core_.developer_mode = cfg.developer_mode;
    if (!core_.developer_mode) {
        vl_dev_code_reset(&core_.dev_code);
    }
    if (cfg.direct_bs_backend != lastAppliedBackend_) {
        vl_tier1_probe_clear(&tier1Probe_);
        vl_tier2_verifier_clear(&tier2Verifier_);
        lastAppliedBackend_ = cfg.direct_bs_backend;
    }
    if (forceResetIfModeChanged && initialized_ &&
        (wasVni != isVni || wasTypingLang != core_.typing_lang ||
         wasSmartBilingual != cfg.smart_bilingual)) {
        clearTransientState(true);
    }
    lastAppliedSmartBilingual_ = cfg.smart_bilingual;
    initialized_ = true;
    appliedConfigGen_ = engine_->configGeneration();
}

void VieLotusState::syncConfigAndStatusIfStale(bool isVni, bool updatePresentationMode) {
    const uint64_t gen = engine_->configGeneration();
    if (appliedConfigGen_ != gen) {
        applyConfig(isVni, core_.is_vni != isVni);
        if (updatePresentationMode) {
            core_.active_presentation_mode = resolvePresentationMode();
        }
    } else if (core_.is_vni != isVni) {
        applyConfig(isVni, true);
    }
    if (appliedStatusGen_ != gen && ic_) {
        engine_->attachStatusActions(ic_);
        ic_->updateUserInterface(UserInterfaceComponent::StatusArea);
    }
}

void VieLotusState::emitCommitText(const char *utf8) {
    if (!ic_ || !utf8 || !*utf8) {
        return;
    }
    ic_->commitString(utf8);
    const int64_t nowUs = vl_monotonic_us();
    lastCommitTextUs_ = nowUs;
    surGuard_.expect_updates = true;
    surGuard_.last_key_time_us = nowUs;
}

void VieLotusState::flushPendingNow(bool commitTextIfAny) {
    cancelTimer();
    const bool bsNotSentYet = (pendingBsCount_ > 0);
    pendingBsCount_ = 0;
    pendingBsAfterDelayMs_ = 0;
    expectedUinputBsPress_ = 0;
    expectedUinputBsRelease_ = 0;
    pendingUinputTotalBs_ = 0;
    expectedUinputFwdKeyval_ = 0;
    expectedUinputFwdUntilUs_ = 0;
    vl_tier2_verifier_cancel_pending(&tier2Verifier_);

    if (hasPendingCommit_) {
        std::string pendingCopy = std::move(pendingCommit_);
        pendingCommit_.clear();
        hasPendingCommit_ = false;
        if (commitTextIfAny && !bsNotSentYet && !pendingCopy.empty()) {
            emitCommitText(pendingCopy.c_str());
        }
    }
    engine_->ensureUinputReadyIfConfigured();
}

void VieLotusState::sinkCommit(const char *utf8) {
    if (!utf8 || !*utf8) {
        return;
    }
    if (hasPendingCommit_) {
        vl_tier2_verifier_cancel_pending(&tier2Verifier_);
        pendingCommit_ += utf8;
        return;
    }
    emitCommitText(utf8);
}

void VieLotusState::scheduleDelayedCommit(const char *utf8, uint32_t delayMs) {
    pendingCommit_ = utf8 ? utf8 : "";
    hasPendingCommit_ = true;
    armTimer(PendingTimerMode::Commit, delayMs);
}

void VieLotusState::emitForwardedKey(vl_queued_key_t qk) {
    if (!ic_) {
        return;
    }
    const vl_env_config_t &cfg = engine_->envConfig();
    const uint16_t evdevCode = vl_uinput_map_keysym_to_evdev(qk.keysym, qk.evdev_keycode);
    const int64_t nowUs = vl_monotonic_us();

    if (cfg.direct_bs_backend == VL_BS_UINPUT &&
        evdevCode > 0 &&
        !qk.shortcut_mod &&
        vl_uinput_ensure_open(engine_->uinput()) &&
        vl_uinput_remaining_warmup_ms(engine_->uinput(), nowUs) == 0) {
        const bool withShift = qk.shift_mod || (qk.keysym == VL_KEY_ISO_LEFT_TAB);
        expectedUinputFwdKeyval_ = qk.keysym;
        expectedUinputFwdUntilUs_ = nowUs + VL_UINPUT_FWD_GUARD_US;
        vl_uinput_send_key_code(engine_->uinput(), evdevCode, 1, withShift);
        return;
    }

    const int rawCode = evdevToRawCode(qk.evdev_keycode);
    const Key fwdKey(static_cast<KeySym>(qk.keysym), KeyStates(qk.raw_state), rawCode);
    ic_->forwardKey(fwdKey, false);
    ic_->forwardKey(fwdKey, true);
}

void VieLotusState::emitBackspacesAndScheduleCommit(int totalBs, uint32_t scaledDelayMs) {
    if (!ic_) {
        return;
    }
    const vl_env_config_t &cfg = engine_->envConfig();
    const int64_t nowUs = vl_monotonic_us();

    if (cfg.direct_bs_backend == VL_BS_UINPUT) {
        if (vl_uinput_ensure_open(engine_->uinput())) {
            const uint32_t warmupMs =
                vl_uinput_remaining_warmup_ms(engine_->uinput(), nowUs);
            if (warmupMs > 0) {
                pendingBsCount_ = totalBs;
                pendingBsAfterDelayMs_ = scaledDelayMs;
                syntheticBsGuardUntilUs_ =
                    nowUs + static_cast<int64_t>(warmupMs + VL_UINPUT_ECHO_SAFETY_MS + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                armTimer(PendingTimerMode::BsWarmup, warmupMs);
                return;
            }
            if (vl_uinput_send_key_code(engine_->uinput(), VL_KEY_EVDEV_BACKSPACE, totalBs, false)) {
                expectedUinputBsPress_ = totalBs;
                expectedUinputBsRelease_ = totalBs;
                pendingUinputTotalBs_ = totalBs;
                const uint32_t safetyMs = scaledDelayMs > VL_UINPUT_ECHO_SAFETY_MS
                    ? scaledDelayMs
                    : VL_UINPUT_ECHO_SAFETY_MS;
                syntheticBsGuardUntilUs_ =
                    nowUs + static_cast<int64_t>(safetyMs + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                armTimer(PendingTimerMode::Commit, safetyMs);
                return;
            }
        }
    }

    syntheticBsGuardUntilUs_ =
        nowUs + static_cast<int64_t>(scaledDelayMs + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
    const Key bsKey(FcitxKey_BackSpace, KeyStates(), evdevToRawCode(VL_BS_KEYCODE_EVDEV));
    for (int i = 0; i < totalBs; ++i) {
        ic_->forwardKey(bsKey, false);
        ic_->forwardKey(bsKey, true);
    }

    if (scaledDelayMs == 0 && queue_.len == 0) {
        std::string txt = std::move(pendingCommit_);
        pendingCommit_.clear();
        hasPendingCommit_ = false;
        if (!txt.empty()) {
            emitCommitText(txt.c_str());
            if (tier2Verifier_.staged &&
                std::strcmp(txt.c_str(), tier2Verifier_.inserted) == 0 &&
                std::strcmp(core_.shadow, tier2Verifier_.expected) == 0) {
                vl_tier2_verifier_arm_on_commit(
                    &tier2Verifier_, vl_monotonic_us(), surCache_.seq
                );
            } else {
                vl_tier2_verifier_cancel_pending(&tier2Verifier_);
            }
        } else {
            vl_tier2_verifier_cancel_pending(&tier2Verifier_);
        }
    } else {
        const uint32_t delay = scaledDelayMs > 0 ? scaledDelayMs : 1u;
        armTimer(PendingTimerMode::Commit, delay);
    }
}

bool VieLotusState::onPendingBsTimeout() {
    const int totalBs = pendingBsCount_;
    const uint32_t afterMs = pendingBsAfterDelayMs_;
    pendingBsCount_ = 0;
    pendingBsAfterDelayMs_ = 0;

    if (totalBs > 0) {
        emitBackspacesAndScheduleCommit(totalBs, afterMs);
        return false;
    }
    return onPendingCommitTimeout();
}

void VieLotusState::scheduleTier2BsAndCommit(
    int totalBs,
    const char *text,
    bool spaceClear,
    const char *probePrevShadow
) {
    cancelTimer();
    pendingBsCount_ = 0;
    pendingBsAfterDelayMs_ = 0;
    expectedUinputBsPress_ = 0;
    expectedUinputBsRelease_ = 0;
    pendingUinputTotalBs_ = 0;
    tier1Probe_.probe_pending = false;
    vl_tier2_verifier_cancel_pending(&tier2Verifier_);

    if (!spaceClear &&
        probePrevShadow && *probePrevShadow &&
        hasUsableSurrounding() &&
        surGuard_.client_echo_verified) {
        vl_tier2_verifier_stage(
            &tier2Verifier_,
            probePrevShadow,
            totalBs,
            text,
            core_.shadow
        );
    }

    if (spaceClear) {
        totalBs += 1;
        emitCommitText(" ");
    }

    const uint32_t scaledDelayMs = vl_compute_post_bs_delay_ms_adaptive(
        engine_->envConfig().direct_bs_delay_us,
        totalBs,
        tier2Verifier_.adaptive_boost_ms
    );
    const int64_t nowUs = vl_monotonic_us();
    const uint32_t preWaitMs =
        vl_compute_pre_bs_wait_ms(lastCommitTextUs_, nowUs, spaceClear);

    pendingCommit_ = text ? text : "";
    hasPendingCommit_ = true;

    if (preWaitMs > 0) {
        pendingBsCount_ = totalBs;
        pendingBsAfterDelayMs_ = scaledDelayMs;
        syntheticBsGuardUntilUs_ =
            nowUs + static_cast<int64_t>(preWaitMs + scaledDelayMs + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
        armTimer(PendingTimerMode::BsWarmup, preWaitMs);
        return;
    }

    emitBackspacesAndScheduleCommit(totalBs, scaledDelayMs);
}

void VieLotusState::sinkDeleteAndCommit(int bs, const char *utf8, const char *prevShadow) {
    if (!ic_) {
        return;
    }
    const char *text = utf8 ? utf8 : "";
    const char *matchShadow = (prevShadow && *prevShadow) ? prevShadow : nullptr;

    if (bs <= 0) {
        if (*text) {
            sinkCommit(text);
        }
        return;
    }

    const bool canSur = hasUsableSurrounding();
    bool needsSpaceClear = false;

    if (canSur && matchShadow) {
        const char *surStr = surCache_.text;
        const uint32_t cursorPos = surCache_.cursor_pos;
        const uint32_t anchorPos = surCache_.anchor_pos;

        needsSpaceClear = vl_sur_guard_needs_space_clear(
            &surGuard_, surStr, cursorPos, anchorPos, matchShadow, bs
        );

        if (!needsSpaceClear &&
            !tier1Probe_.failed &&
            engine_->envConfig().direct_bs_backend == VL_BS_AUTO &&
            surStr && cursorPos == anchorPos &&
            vl_surrounding_matches_tail(surStr, cursorPos, matchShadow, bs)) {
            vl_tier1_probe_arm(
                &tier1Probe_,
                matchShadow,
                bs,
                text,
                core_.shadow,
                vl_monotonic_us(),
                surCache_.seq
            );
            ic_->deleteSurroundingText(-bs, static_cast<unsigned int>(bs));
            if (*text) {
                emitCommitText(text);
            }
            return;
        }
    }

    scheduleTier2BsAndCommit(bs, text, needsSpaceClear, matchShadow);
}

bool VieLotusState::onPendingCommitTimeout() {
    pendingBsCount_ = 0;
    pendingBsAfterDelayMs_ = 0;
    expectedUinputBsPress_ = 0;
    expectedUinputBsRelease_ = 0;
    pendingUinputTotalBs_ = 0;

    std::string initial = std::move(pendingCommit_);
    pendingCommit_.clear();
    hasPendingCommit_ = false;

    vl_drain_result_t res;
    vl_drain_batch_step(&core_, &queue_, initial.c_str(), &res);

    if (res.has_reschedule_bs) {
        vl_tier2_verifier_cancel_pending(&tier2Verifier_);
        sinkDeleteAndCommit(res.reschedule_bs, res.reschedule_text, nullptr);
    } else {
        if (res.commit_len > 0) {
            emitCommitText(res.commit_out);
            const int64_t commitNow = vl_monotonic_us();
            if (tier2Verifier_.staged &&
                !res.has_forward_key &&
                queue_.len == 0 &&
                std::strcmp(res.commit_out, tier2Verifier_.inserted) == 0 &&
                std::strcmp(core_.shadow, tier2Verifier_.expected) == 0) {
                vl_tier2_verifier_arm_on_commit(
                    &tier2Verifier_, commitNow, surCache_.seq
                );
            } else {
                vl_tier2_verifier_cancel_pending(&tier2Verifier_);
            }
            const int64_t guardEnd =
                commitNow + static_cast<int64_t>(VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
            if (guardEnd > syntheticBsGuardUntilUs_) {
                syntheticBsGuardUntilUs_ = guardEnd;
            }
        } else {
            vl_tier2_verifier_cancel_pending(&tier2Verifier_);
        }
        if (res.has_forward_key) {
            emitForwardedKey(res.forward_key);
        }
        if (res.need_post_commit_tick) {
            scheduleDelayedCommit("", VL_POST_COMMIT_FORWARD_DELAY_MS);
        }
    }
    engine_->ensureUinputReadyIfConfigured();
    return false;
}

void VieLotusState::maybeHealFailedTier1(
    const char *surStr,
    uint32_t cursorPos,
    uint32_t anchorPos,
    uint64_t surSeq
) {
    bool needsHeal = false;
    const bool tripped = vl_tier1_probe_observe(
        &tier1Probe_, surStr, cursorPos, anchorPos, vl_monotonic_us(), surSeq, &needsHeal
    );
    if (!tripped) {
        return;
    }
    if (needsHeal &&
        !hasPendingCommit_ &&
        queue_.len == 0 &&
        tier1Probe_.orig_bs > 0 &&
        tier1Probe_.inserted[0] != '\0' &&
        std::strcmp(core_.shadow, tier1Probe_.expected) == 0) {
        const int insCp = static_cast<int>(vl_utf8_codepoint_count(tier1Probe_.inserted));
        const int healBs = tier1Probe_.heal_bs > 0
            ? tier1Probe_.heal_bs
            : (tier1Probe_.orig_bs + insCp);
        const bool useSc = (cursorPos != anchorPos) ||
                           vl_utf8_suffix_looks_like_autocomplete(
                               vl_extract_suffix_after_cursor(surStr, cursorPos));
        scheduleTier2BsAndCommit(healBs, tier1Probe_.inserted, useSc);
    }
}

void VieLotusState::syncSurroundingSnapshot(bool seedArmedWord) {
    if (!ic_) {
        return;
    }
    const CapabilityFlags caps = ic_->capabilityFlags();
    if (!caps.test(CapabilityFlag::SurroundingText) ||
        caps.test(CapabilityFlag::Terminal) ||
        core_.is_sensitive_field ||
        core_.active_presentation_mode == VL_PRESENTATION_PASSTHROUGH) {
        return;
    }
    const SurroundingText &st = ic_->surroundingText();
    if (!st.isValid()) {
        return;
    }
    const std::string &txt = st.text();
    const uint32_t cur = st.cursor();
    const uint32_t anc = st.anchor();
    const size_t totalCp = vl_utf8_codepoint_count(txt.c_str());
    if (static_cast<size_t>(cur) > totalCp || static_cast<size_t>(anc) > totalCp) {
        return;
    }
    vl_sur_cache_set(&surCache_, txt.c_str(), cur, anc);
    std::free(surGuard_.last_text);
    std::free(surGuard_.last_suffix);
    surGuard_.last_text = vl_strdup_safe(txt.c_str());
    surGuard_.last_suffix = vl_strdup_safe(vl_extract_suffix_after_cursor(txt.c_str(), cur));
    surGuard_.last_cursor = cur;
    surGuard_.last_anchor = anc;
    surGuard_.has_last = true;

    if (seedArmedWord && cur > 0 && cur == anc && core_.session) {
        const std::string prefix = extractBoundedWindowBeforeCursor(txt.c_str(), cur);
        if (!prefix.empty()) {
            vielotus_sync_armed_word(core_.session, prefix.c_str());
        }
    }
}

void VieLotusState::clearTransientState(bool flushPendingCommit) {
    flushPendingNow(flushPendingCommit);
    vl_key_queue_clear(&queue_);
    vl_direct_core_reset(&core_);
    if (core_.session) {
        vielotus_append_context(core_.session, "");
    }
    vl_sur_cache_clear(&surCache_);
    vl_sur_guard_clear(&surGuard_);
    vl_tier1_probe_clear(&tier1Probe_);
    vl_tier2_verifier_cancel_pending(&tier2Verifier_);
}

bool VieLotusState::handleSuspendOrStaleBarriers(int64_t nowUs) {
    if (!engine_) {
        return false;
    }
    const uint64_t wakeGen = engine_->checkSuspendWakeGeneration();
    if (seenWakeGen_ != wakeGen) {
        seenWakeGen_ = wakeGen;
        syntheticBsGuardUntilUs_ = 0;
        langHotkeyHeldSym_ = 0;
        clearTransientState(false);
        vl_tier2_verifier_clear(&tier2Verifier_);
        lastKeyEventUs_ = nowUs;
        return true;
    }
    if (vl_barrier_is_stale(lastKeyEventUs_, nowUs)) {
        langHotkeyHeldSym_ = 0;
        if (expectedUinputBsPress_ > 0 ||
            expectedUinputBsRelease_ > 0 ||
            expectedUinputFwdKeyval_ != 0 ||
            hasPendingCommit_) {
            syntheticBsGuardUntilUs_ = 0;
            clearTransientState(false);
        }
    }
    return false;
}

void VieLotusState::onSurroundingTextUpdated() {
    if (!ic_) {
        return;
    }
    const CapabilityFlags caps = ic_->capabilityFlags();
    if (caps.test(CapabilityFlag::Terminal) ||
        isClientSensitive() ||
        core_.active_presentation_mode == VL_PRESENTATION_PASSTHROUGH) {
        return;
    }
    const SurroundingText &st = ic_->surroundingText();
    if (!st.isValid()) {
        return;
    }

    const char *surStr = st.text().c_str();
    const uint32_t cursorPos = st.cursor();
    const uint32_t anchorPos = st.anchor();
    vl_sur_cache_set(&surCache_, surStr, cursorPos, anchorPos);
    const int64_t nowUs = vl_monotonic_us();


    maybeHealFailedTier1(surStr, cursorPos, anchorPos, surCache_.seq);
    if (surGuard_.client_echo_verified && !surGuard_.transient_sink) {
        (void)vl_tier2_verifier_observe(
            &tier2Verifier_, surStr, cursorPos, anchorPos, nowUs, surCache_.seq
        );
    }

    const bool inFlight =
        hasPendingCommit_ ||
        (syntheticBsGuardUntilUs_ > 0 && nowUs < syntheticBsGuardUntilUs_);
    const bool wasTransient = surGuard_.transient_sink;
    const bool didReset = vl_sur_guard_on_update(
        &surGuard_,
        &core_,
        surStr,
        cursorPos,
        anchorPos,
        inFlight,
        nowUs
    );
    (void)wasTransient;
    (void)didReset;
    if (surGuard_.transient_sink) {
        tier1Probe_.failed = true;
        tier1Probe_.probe_pending = false;
        vl_tier2_verifier_cancel_pending(&tier2Verifier_);
    }
}

void VieLotusState::onKeyEvent(const InputMethodEntry &entry, KeyEvent &keyEvent) {
    if (!ic_) {
        return;
    }

    const int64_t eventNowUs = vl_monotonic_us();
    (void)handleSuspendOrStaleBarriers(eventNowUs);
    lastKeyEventUs_ = eventNowUs;

    const uint32_t keyval = static_cast<uint32_t>(keyEvent.rawKey().sym());
    const uint16_t evdevCode = rawCodeToEvdev(keyEvent.rawKey().code());
    const KeyStates states = keyEvent.rawKey().states();
    const bool isRelease = keyEvent.isRelease();

    /* 1. Synthetic /dev/uinput BackSpace echo-barrier MUST run before isRelease early-return */
    if (keyval == FcitxKey_BackSpace) {
        if (!isRelease && expectedUinputBsPress_ > 0) {
            --expectedUinputBsPress_;
            if (expectedUinputBsPress_ == 0 && hasPendingCommit_) {
                const uint32_t postMs = vl_uinput_compute_post_barrier_ms(pendingUinputTotalBs_);
                const uint32_t pressFallbackMs = postMs + VL_UINPUT_PRESS_ONLY_EXTRA_MS;
                const int64_t nowUs = vl_monotonic_us();
                syntheticBsGuardUntilUs_ =
                    nowUs + static_cast<int64_t>(pressFallbackMs + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                armTimer(PendingTimerMode::Commit, pressFallbackMs);
            }
            return;
        }
        if (isRelease && expectedUinputBsRelease_ > 0) {
            --expectedUinputBsRelease_;
            if (expectedUinputBsRelease_ == 0 && hasPendingCommit_) {
                const uint32_t postMs = vl_uinput_compute_post_barrier_ms(pendingUinputTotalBs_);
                const int64_t nowUs = vl_monotonic_us();
                syntheticBsGuardUntilUs_ =
                    nowUs + static_cast<int64_t>(postMs + VL_SYNTHETIC_BS_RESET_GUARD_EXTRA_MS) * 1000LL;
                armTimer(PendingTimerMode::Commit, postMs);
            }
            return;
        }
    }

    /* 2. Synthetic /dev/uinput deferred forwarded-key echo-barrier (e.g. Enter/Tab) */
    if (expectedUinputFwdKeyval_ != 0 && keyval == expectedUinputFwdKeyval_) {
        const int64_t nowUs = vl_monotonic_us();
        if (nowUs < expectedUinputFwdUntilUs_) {
            if (!isRelease) {
                expectedUinputFwdKeyval_ = 0;
                expectedUinputFwdUntilUs_ = 0;
                engine_->ensureUinputReadyIfConfigured();
            }
            return;
        }
        expectedUinputFwdKeyval_ = 0;
        expectedUinputFwdUntilUs_ = 0;
        engine_->ensureUinputReadyIfConfigured();
    }

    if (isRelease) {
        if (langHotkeyHeldSym_ != 0 &&
            (keyval == langHotkeyHeldSym_ ||
             keyval == (langHotkeyHeldSym_ ^ 0x20u) ||
             vl_is_modifier_or_lock_keysym(keyval))) {
            langHotkeyHeldSym_ = 0;
        }
        return;
    }

    core_.is_sensitive_field = isClientSensitive();
    core_.active_presentation_mode = resolvePresentationMode();

    const bool ctrlMod = states.test(KeyState::Ctrl);
    const bool shiftMod = states.test(KeyState::Shift);
    const bool altMod = states.test(KeyState::Alt);
    const bool superOrMetaMod = states.testAny(KeyStates{
        KeyState::Super,
        KeyState::Super2,
        KeyState::Hyper,
        KeyState::Hyper2,
        KeyState::Meta
    });
    const bool hasShortcut = ctrlMod || altMod || superOrMetaMod;
    const uint32_t uniCp = Key::keySymToUnicode(keyEvent.rawKey().sym());
    const uint32_t rawStateInt = static_cast<uint32_t>(states.toInteger());

    const bool isVni = isVniEntryName(entry.uniqueName());

    /* Quick language cycle hotkey (active only when >= 2 languages enabled).
     * Reload config BEFORE matching so hotkey/language edits in vielotus-settings
     * apply on the very first keypress without needing focus churn. */
    if (!core_.is_sensitive_field &&
        core_.active_presentation_mode != VL_PRESENTATION_PASSTHROUGH &&
        (ctrlMod || altMod) &&
        !vl_is_modifier_or_lock_keysym(keyval)) {
        if (engine_->reloadIfChanged()) {
            core_.active_presentation_mode = resolvePresentationMode();
        }
        syncConfigAndStatusIfStale(isVni, true);
        const vl_env_config_t &eCfg = engine_->envConfig();
        const uint32_t enabledMask =
            vl_parse_enabled_languages_mask(eCfg.enabled_languages) |
            (1u << static_cast<uint32_t>(core_.typing_lang));
        if (vl_enabled_languages_has_multiple(enabledMask) &&
            vl_matches_lang_switch_hotkey(
                eCfg.language_switch_hotkey,
                keyval,
                ctrlMod,
                shiftMod,
                altMod,
                superOrMetaMod
            )) {
            if (langHotkeyHeldSym_ == 0) {
                langHotkeyHeldSym_ = keyval;
                flushPendingNow(true);
                vl_key_queue_clear(&queue_);
                engine_->cycleTypingLanguage(ic_);
            }
            keyEvent.filterAndAccept();
            return;
        }
    }

    /* 3. Strict FIFO queue while delayed BS->commit burst is in flight */
    if (hasPendingCommit_) {
        if (vl_key_queue_push(&queue_, keyval, evdevCode, uniCp, shiftMod, hasShortcut, rawStateInt)) {
            keyEvent.filterAndAccept();
            return;
        }
        flushPendingNow(true);
    }

    if (!vl_is_modifier_or_lock_keysym(keyval)) {
        const int64_t nowUs = vl_monotonic_us();

        /* Low-overhead idle hot-reload when settings change on disk */
        if (core_.shadow[0] == '\0' &&
            (!core_.session || !vielotus_is_composing(core_.session))) {
            bool reloaded = false;
            if ((nowUs - lastCfgPollUs_) >= VL_CONFIG_POLL_INTERVAL_US) {
                lastCfgPollUs_ = nowUs;
                reloaded = engine_->reloadIfChanged();
            }
            if (reloaded) {
                core_.active_presentation_mode = resolvePresentationMode();
            }
            syncConfigAndStatusIfStale(isVni, true);
        } else if (core_.is_vni != isVni) {
            applyConfig(isVni, true);
        }

        if (hasUsableSurrounding()) {
            if (!hasShortcut && !vl_direct_key_is_navigation_reset(keyval) && !vl_direct_key_is_ime_switch(keyval)) {
                const char *surStr = surCache_.text;
                const uint32_t cursorPos = surCache_.cursor_pos;
                const uint32_t anchorPos = surCache_.anchor_pos;

                maybeHealFailedTier1(surStr, cursorPos, anchorPos, surCache_.seq);
                if (surGuard_.client_echo_verified && !surGuard_.transient_sink) {
                    (void)vl_tier2_verifier_observe(
                        &tier2Verifier_, surStr, cursorPos, anchorPos, nowUs, surCache_.seq
                    );
                }
                if (hasPendingCommit_) {
                    if (vl_key_queue_push(&queue_, keyval, evdevCode, uniCp, shiftMod, hasShortcut, rawStateInt)) {
                        keyEvent.filterAndAccept();
                        return;
                    }
                    flushPendingNow(true);
                }

                vl_sur_guard_before_key(
                    &surGuard_,
                    &core_,
                    keyval,
                    surStr,
                    cursorPos,
                    anchorPos,
                    nowUs
                );

                const bool isNumpadDigit = vl_is_numpad_digit_keysym(keyval);
                if (surStr && *surStr && !isNumpadDigit &&
                    !(core_.developer_mode && vl_dev_code_is_bypassing(&core_.dev_code)) &&
                    keyval >= 32u && keyval < 127u) {
                    int32_t delOffset = 0;
                    uint32_t delLen = 0;
                    char commitBuf[VL_SHADOW_MAX];
                    if (vl_direct_try_adopt_surrounding_modifier(
                            &core_, keyval, surStr, cursorPos, anchorPos,
                            &delOffset, &delLen, commitBuf, sizeof(commitBuf))) {
                        const bool suspectAc =
                            surGuard_.autocomplete_suspected &&
                            vl_utf8_suffix_looks_like_autocomplete(
                                vl_extract_suffix_after_cursor(surStr, cursorPos));
                        const CapabilityFlags surCaps = ic_->capabilityFlags();
                        const bool canDirectSurDel =
                            !suspectAc &&
                            !tier1Probe_.failed &&
                            engine_->envConfig().direct_bs_backend == VL_BS_AUTO &&
                            surCaps.test(CapabilityFlag::SurroundingText) &&
                            !surCaps.test(CapabilityFlag::Terminal);
                        if (canDirectSurDel) {
                            const size_t surCp = vl_utf8_codepoint_count(surStr);
                            if (delLen > 0 && delOffset <= 0 &&
                                delOffset >= -static_cast<int32_t>(delLen)) {
                                const uint32_t leftDel = static_cast<uint32_t>(-delOffset);
                                const uint32_t rightDel = delLen - leftDel;
                                if (cursorPos >= leftDel &&
                                    static_cast<size_t>(cursorPos) + static_cast<size_t>(rightDel) <= surCp) {
                                    if (rightDel == 0) {
                                        const char *sliceStart = vl_utf8_offset_ptr(surStr, static_cast<size_t>(cursorPos - delLen));
                                        const char *sliceEnd = vl_utf8_offset_ptr(surStr, static_cast<size_t>(cursorPos));
                                        size_t slBytes = static_cast<size_t>(sliceEnd - sliceStart);
                                        char prevSlice[VL_SHADOW_MAX];
                                        if (slBytes >= sizeof(prevSlice)) {
                                            slBytes = sizeof(prevSlice) - 1;
                                        }
                                        std::memcpy(prevSlice, sliceStart, slBytes);
                                        prevSlice[slBytes] = '\0';
                                        vl_tier1_probe_arm(
                                            &tier1Probe_,
                                            prevSlice,
                                            static_cast<int>(delLen),
                                            commitBuf,
                                            core_.shadow,
                                            nowUs,
                                            surCache_.seq
                                        );
                                    } else {
                                        /* Cross-cursor replacement (`h|oa` + `f` -> `hòa`) spans right of
                                         * the caret, so disarm left-only Tier-1 probe expectations. */
                                        tier1Probe_.probe_pending = false;
                                    }
                                    surGuard_.expect_updates = true;
                                    surGuard_.last_key_time_us = nowUs;
                                    ic_->deleteSurroundingText(delOffset, delLen);
                                    if (commitBuf[0] != '\0') {
                                        emitCommitText(commitBuf);
                                    }
                                    keyEvent.filterAndAccept();
                                    return;
                                }
                            }
                        }
                        if (delOffset == -static_cast<int32_t>(delLen) && delLen > 0) {
                            surGuard_.expect_updates = true;
                            surGuard_.last_key_time_us = nowUs;
                            scheduleTier2BsAndCommit(static_cast<int>(delLen), commitBuf, suspectAc);
                            keyEvent.filterAndAccept();
                            return;
                        }
                        vl_direct_core_reset(&core_);
                    }
                }
            }

            if (hasShortcut || vl_direct_key_is_navigation_reset(keyval) || vl_direct_key_is_ime_switch(keyval)) {
                surGuard_.expect_updates = false;
            } else {
                surGuard_.expect_updates = true;
                surGuard_.last_key_time_us = nowUs;
            }
        }
    }

    const vl_direct_sink_t sink = {
        VieLotusState::sinkCommitBridge,
        VieLotusState::sinkDeleteAndCommitBridge
    };
    const bool consumed = vl_direct_core_process_key(
        &core_, keyval, uniCp, hasShortcut, &sink, this, false
    );

    if (!consumed &&
        (hasShortcut ||
         vl_direct_key_is_navigation_reset(keyval) ||
         vl_direct_key_is_ime_switch(keyval) ||
         vl_direct_key_is_boundary_commit(keyval) ||
         keyval == VL_KEY_BACKSPACE)) {
        /* A passed-through navigation/Return/Tab/Delete/BackSpace key mutates the
         * host cursor/document asynchronously after we return; invalidate cached
         * surrounding text so the next keystroke cannot adopt stale text from the
         * previous line (e.g. LibreOffice Wayland Return -> next-line first key). */
        vl_sur_cache_clear(&surCache_);
    }

    if (!consumed && hasPendingCommit_) {
        if (vl_key_queue_push(&queue_, keyval, evdevCode, uniCp, shiftMod, hasShortcut, rawStateInt)) {
            keyEvent.filterAndAccept();
            return;
        }
        flushPendingNow(true);
    }

    if (consumed) {
        keyEvent.filterAndAccept();
    }
}

void VieLotusState::onActivate(const InputMethodEntry &entry, InputContextEvent &) {
    (void)handleSuspendOrStaleBarriers(vl_monotonic_us());
    if (engine_->reloadIfChanged()) {
        // Already loaded fresh engine config
    }
    const bool isVni = isVniEntryName(entry.uniqueName());
    applyConfig(isVni, false);
    engine_->ensureUinputReadyIfConfigured();

    core_.is_sensitive_field = isClientSensitive();
    core_.active_presentation_mode = resolvePresentationMode();

    syntheticBsGuardUntilUs_ = 0;
    flushPendingNow(false);
    vl_key_queue_clear(&queue_);
    vl_direct_core_reset(&core_);
    if (core_.session) {
        vielotus_append_context(core_.session, "");
    }
    vl_sur_cache_clear(&surCache_);
    vl_sur_guard_clear(&surGuard_);
    vl_tier1_probe_clear(&tier1Probe_);
    vl_tier2_verifier_clear(&tier2Verifier_);
    syncSurroundingSnapshot(true);

}

void VieLotusState::onDeactivate(const InputMethodEntry &entry, InputContextEvent &event) {
    const int64_t nowUs = vl_monotonic_us();
    if (vl_should_ignore_engine_reset(
            hasPendingCommit_,
            syntheticBsGuardUntilUs_,
            nowUs)) {
        return;
    }
    onReset(entry, event);
    appliedStatusGen_ = 0;
    core_.is_sensitive_field = false;
    core_.active_presentation_mode = VL_PRESENTATION_AUTOMATIC;
}

void VieLotusState::onReset(const InputMethodEntry &, InputContextEvent &) {
    const int64_t nowUs = vl_monotonic_us();
    if (vl_should_ignore_engine_reset(
            hasPendingCommit_,
            syntheticBsGuardUntilUs_,
            nowUs)) {
        return;
    }


    const bool prevTransientSink = surGuard_.transient_sink;
    clearTransientState(true);
    surGuard_.transient_sink = prevTransientSink;
}

void VieLotusState::onFocusIn(InputContextEvent &) {
    const int64_t nowUs = vl_monotonic_us();
    const bool wokeFromSuspend = handleSuspendOrStaleBarriers(nowUs);
    /* Preserve in-flight synthetic Backspace / pending commit across Chromium Wayland
     * transient zwp_text_input_v3 disable/enable focus churn on the same InputContext. */
    if (!wokeFromSuspend &&
        vl_should_ignore_engine_reset(
            hasPendingCommit_,
            syntheticBsGuardUntilUs_,
            nowUs)) {
        return;
    }
    syntheticBsGuardUntilUs_ = 0;
    flushPendingNow(false);
    vl_key_queue_clear(&queue_);
    vl_direct_core_reset(&core_);
    if (core_.session) {
        vielotus_append_context(core_.session, "");
    }
    vl_sur_cache_clear(&surCache_);
    vl_sur_guard_clear(&surGuard_);
    vl_tier1_probe_clear(&tier1Probe_);
    vl_tier2_verifier_clear(&tier2Verifier_);

    engine_->reloadIfChanged();
    const int prevLang = core_.typing_lang;
    applyConfig(core_.is_vni, false);
    if (core_.typing_lang != prevLang || appliedStatusGen_ != engine_->configGeneration()) {
        if (ic_) {
            engine_->attachStatusActions(ic_);
            ic_->updateUserInterface(UserInterfaceComponent::StatusArea);
        }
    }
    engine_->ensureUinputReadyIfConfigured();

    core_.is_sensitive_field = isClientSensitive();
    core_.active_presentation_mode = resolvePresentationMode();
    syncSurroundingSnapshot(true);

}

void VieLotusState::onFocusOut(InputContextEvent &) {
    const int64_t nowUs = vl_monotonic_us();
    if (vl_should_ignore_engine_reset(
            hasPendingCommit_,
            syntheticBsGuardUntilUs_,
            nowUs)) {
        return;
    }
    syntheticBsGuardUntilUs_ = 0;
    langHotkeyHeldSym_ = 0;
    clearTransientState(true);
    vl_tier2_verifier_clear(&tier2Verifier_);
    core_.is_sensitive_field = false;
    core_.active_presentation_mode = VL_PRESENTATION_AUTOMATIC;
}

// ============================================================================
// VieLotusEngine
// ============================================================================

VieLotusEngine::VieLotusEngine(Instance *instance)
    : instance_(instance),
      factory_([this](InputContext &ic) { return new VieLotusState(this, &ic); }) {
    uinput_.fd = -1;
    vl_suspend_tracker_init(&suspendTracker_);
    (void)vl_suspend_tracker_check(&suspendTracker_);
    vl_env_config_init_defaults(&envCfg_);
    vl_presentation_rules_init(&presentationRules_);
    vl_app_lang_map_init(&appLangMap_);
    initAuxiliaryPaths();
    initStatusActions();
    loadAllConfigs(true);
    instance_->inputContextManager().registerProperty("vielotusState", &factory_);
    ensureUinputReadyIfConfigured();

    watchers_.push_back(instance_->watchEvent(
        EventType::InputContextSurroundingTextUpdated,
        EventWatcherPhase::Default,
        [this](Event &event) {
            auto &icEvent = static_cast<InputContextEvent &>(event);
            InputContext *ic = icEvent.inputContext();
            if (!ic || instance_->inputMethodEngine(ic) != this) {
                return;
            }
            if (auto *state = ic->propertyFor(&factory_)) {
                state->onSurroundingTextUpdated();
            }
        }
    ));

    watchers_.push_back(instance_->watchEvent(
        EventType::InputContextFocusIn,
        EventWatcherPhase::Default,
        [this](Event &event) {
            auto &icEvent = static_cast<InputContextEvent &>(event);
            InputContext *ic = icEvent.inputContext();
            if (!ic || instance_->inputMethodEngine(ic) != this) {
                return;
            }
            if (auto *state = ic->propertyFor(&factory_)) {
                state->onFocusIn(icEvent);
            }
        }
    ));

    watchers_.push_back(instance_->watchEvent(
        EventType::InputContextFocusOut,
        EventWatcherPhase::Default,
        [this](Event &event) {
            auto &icEvent = static_cast<InputContextEvent &>(event);
            InputContext *ic = icEvent.inputContext();
            if (!ic) {
                return;
            }
            if (auto *state = ic->propertyFor(&factory_)) {
                if (instance_->inputMethodEngine(ic) == this || state->core().shadow[0] != '\0') {
                    state->onFocusOut(icEvent);
                }
            }
        }
    ));
}

VieLotusEngine::~VieLotusEngine() {
    uinputCloseTimer_.reset();
    watchers_.clear();
    actionConnections_.clear();
    vl_uinput_close(&uinput_);
}

namespace {

class BoolFlagAction final : public SimpleAction {
public:
    explicit BoolFlagAction(const bool *checkedRef) : checkedRef_(checkedRef) {
        setCheckable(true);
    }

    bool isChecked(InputContext *) const override {
        return checkedRef_ && *checkedRef_;
    }

private:
    const bool *checkedRef_;
};

} // namespace

void VieLotusEngine::initStatusActions() {
    auto &uiManager = instance_->userInterfaceManager();

    settingsAction_ = std::make_unique<SimpleAction>();
    settingsAction_->setIcon("preferences-system");
    actionConnections_.emplace_back(settingsAction_->connect<SimpleAction::Activated>(
        [](InputContext *) {
            const std::string bin = resolveSettingsBinaryPath();
            if (!bin.empty()) {
                startProcess({bin});
            } else {
                startProcess({"fcitx5-configtool"});
            }
        }));
    uiManager.registerAction("vielotus-settings", settingsAction_.get());

    switchLangAction_ = std::make_unique<SimpleAction>();
    switchLangAction_->setIcon("preferences-desktop-locale");
    actionConnections_.emplace_back(switchLangAction_->connect<SimpleAction::Activated>(
        [this](InputContext *ic) {
            cycleTypingLanguage(ic);
        }));
    uiManager.registerAction("vielotus-switch-lang", switchLangAction_.get());

    smartBilingualAction_ = std::make_unique<BoolFlagAction>(&envCfg_.smart_bilingual);
    smartBilingualAction_->setIcon("accessories-dictionary");
    actionConnections_.emplace_back(smartBilingualAction_->connect<SimpleAction::Activated>(
        [this](InputContext *ic) {
            envCfg_.smart_bilingual = !envCfg_.smart_bilingual;
            syncFcitxConfigFromEnv();
            safeSaveAsIni(config_, "conf/vielotus.conf");
            fcitxConfMtime_ = fileMtimeOrZero(fcitxConfPath_.c_str());
            (void)vl_file_stamp_read(fcitxConfPath_.c_str(), &fcitxConfStamp_);
            if (!envConfigPath_.empty()) {
                vl_env_config_save_merged(envConfigPath_.c_str(), &envCfg_, &envConfigMtime_);
                (void)vl_file_stamp_read(envConfigPath_.c_str(), &envConfigStamp_);
            }
            updateStatusActionLabels(ic);
            ++configGeneration_;
            broadcastConfigToInputContexts(true);
            if (ic) {
                auto *state = ic->propertyFor(&factory_);
                if (!state || state->appliedStatusGen() != configGeneration_) {
                    attachStatusActions(ic);
                    ic->updateUserInterface(UserInterfaceComponent::StatusArea);
                }
            }
        }));
    uiManager.registerAction("vielotus-smart-bilingual", smartBilingualAction_.get());

    perAppLangAction_ = std::make_unique<BoolFlagAction>(&envCfg_.per_app_language_memory);
    perAppLangAction_->setIcon("preferences-system-windows");
    actionConnections_.emplace_back(perAppLangAction_->connect<SimpleAction::Activated>(
        [this](InputContext *ic) {
            envCfg_.per_app_language_memory = !envCfg_.per_app_language_memory;
            syncFcitxConfigFromEnv();
            safeSaveAsIni(config_, "conf/vielotus.conf");
            fcitxConfMtime_ = fileMtimeOrZero(fcitxConfPath_.c_str());
            (void)vl_file_stamp_read(fcitxConfPath_.c_str(), &fcitxConfStamp_);
            if (!envConfigPath_.empty()) {
                vl_env_config_save_merged(envConfigPath_.c_str(), &envCfg_, &envConfigMtime_);
                (void)vl_file_stamp_read(envConfigPath_.c_str(), &envConfigStamp_);
            }
            updateStatusActionLabels(ic);
            ++configGeneration_;
            broadcastConfigToInputContexts(false);
            if (ic) {
                auto *state = ic->propertyFor(&factory_);
                if (!state || state->appliedStatusGen() != configGeneration_) {
                    attachStatusActions(ic);
                    ic->updateUserInterface(UserInterfaceComponent::StatusArea);
                }
            }
        }));
    uiManager.registerAction("vielotus-per-app-lang", perAppLangAction_.get());

    auto makeClipAction = [this, &uiManager](const char *name, const char *mode) {
        auto act = std::make_unique<SimpleAction>();
        act->setIcon("edit-paste");
        actionConnections_.emplace_back(act->connect<SimpleAction::Activated>(
            [mode](InputContext *) {
                const std::string bin = resolveSettingsBinaryPath();
                if (!bin.empty()) {
                    startProcess({bin, "--convert-clipboard", mode});
                }
            }));
        uiManager.registerAction(name, act.get());
        return act;
    };

    clipNfdAction_ = makeClipAction("vielotus-clipboard-nfd", "nfd");
    clipTcvn3Action_ = makeClipAction("vielotus-clipboard-tcvn3", "tcvn3");
    clipVniAction_ = makeClipAction("vielotus-clipboard-vni", "vni");

    updateStatusActionLabels();
}

void VieLotusEngine::updateStatusActionLabels(InputContext *ic) {
    const int uiLang = vl_resolve_ui_lang_id(envCfg_.ui_language);
    const int tid = resolveTypingLanguageForIc(ic);

    if (settingsAction_) {
        const bool hasSettingsBin = !resolveSettingsBinaryPath().empty();
        if (hasSettingsBin) {
            settingsAction_->setShortText(
                _(vl_ui_tr(uiLang, "Bảng cài đặt VieLotus (Settings)...", "VieLotus Settings...")));
            settingsAction_->setLongText(
                _(vl_ui_tr(uiLang, "Mở bảng điều khiển và cài đặt VieLotus", "Open VieLotus control panel and settings")));
        } else {
            settingsAction_->setShortText(
                _(vl_ui_tr(uiLang, "Cấu hình Fcitx5...", "Fcitx5 Configuration...")));
            settingsAction_->setLongText(
                _(vl_ui_tr(uiLang, "Mở công cụ cấu hình Fcitx5", "Open Fcitx5 configuration tool")));
        }
        if (ic) settingsAction_->update(ic);
    }
    if (switchLangAction_) {
        switchLangAction_->setShortText(vl_typing_lang_native_name(tid));
        const char *hkBadge = vl_lang_switch_hotkey_badge(envCfg_.language_switch_hotkey);
        std::string tip = vl_ui_tr(
            uiLang,
            "Chuyển nhanh ngôn ngữ gõ VieLotus",
            "Switch active VieLotus typing language"
        );
        if (hkBadge && hkBadge[0] != '\0') {
            tip += " (";
            tip += hkBadge;
            tip += ")";
        }
        switchLangAction_->setLongText(tip);
        if (ic) switchLangAction_->update(ic);
    }
    if (smartBilingualAction_) {
        smartBilingualAction_->setShortText(
            _(vl_ui_tr(uiLang, "Song ngữ thông minh", "Smart Bilingual")));
        smartBilingualAction_->setLongText(
            _(vl_ui_tr(
                uiLang,
                envCfg_.smart_bilingual
                    ? "Song ngữ thông minh: Đang bật (tự giữ từ tiếng Anh)"
                    : "Song ngữ thông minh: Đang tắt (gõ thuần Việt)",
                envCfg_.smart_bilingual
                    ? "Smart Bilingual: On (auto-keep English words)"
                    : "Smart Bilingual: Off (pure Vietnamese)"
            )));
        if (ic) smartBilingualAction_->update(ic);
    }
    if (perAppLangAction_) {
        perAppLangAction_->setShortText(
            _(vl_ui_tr(uiLang, "Nhớ ngôn ngữ theo từng App", "Remember Language per App")));
        perAppLangAction_->setLongText(
            _(vl_ui_tr(
                uiLang,
                envCfg_.per_app_language_memory
                    ? "Nhớ ngôn ngữ theo App: Đang bật"
                    : "Nhớ ngôn ngữ theo App: Đang tắt",
                envCfg_.per_app_language_memory
                    ? "Per-App Language Memory: On"
                    : "Per-App Language Memory: Off"
            )));
        if (ic) perAppLangAction_->update(ic);
    }
    if (clipNfdAction_) {
        clipNfdAction_->setShortText(
            _(vl_ui_tr(uiLang, "Chuẩn hóa Clipboard (NFD -> NFC)", "Normalize Clipboard (NFD -> NFC)")));
        if (ic) clipNfdAction_->update(ic);
    }
    if (clipTcvn3Action_) {
        clipTcvn3Action_->setShortText(_("Clipboard: TCVN3 -> Unicode"));
        if (ic) clipTcvn3Action_->update(ic);
    }
    if (clipVniAction_) {
        clipVniAction_->setShortText(_("Clipboard: VNI Windows -> Unicode"));
        if (ic) clipVniAction_->update(ic);
    }
}

void VieLotusEngine::attachStatusActions(InputContext *ic) {
    if (!ic) {
        return;
    }
    updateStatusActionLabels(ic);
    auto &statusArea = ic->statusArea();
    statusArea.clearGroup(StatusGroup::InputMethod);
    const int tid = resolveTypingLanguageForIc(ic);
    const uint32_t enabledMask = vl_parse_enabled_languages_mask(envCfg_.enabled_languages) |
                                 (1u << static_cast<uint32_t>(tid));
    const bool hasMulti = vl_enabled_languages_has_multiple(enabledMask);
    if (switchLangAction_ && hasMulti) {
        statusArea.addAction(StatusGroup::InputMethod, switchLangAction_.get());
    }
    if (smartBilingualAction_ && tid == 0) {
        statusArea.addAction(StatusGroup::InputMethod, smartBilingualAction_.get());
    }
    if (perAppLangAction_ && hasMulti) {
        statusArea.addAction(StatusGroup::InputMethod, perAppLangAction_.get());
    }
    const bool hasSettingsBin = !resolveSettingsBinaryPath().empty();
    if (settingsAction_ && (hasSettingsBin || hasFcitx5ConfigTool())) {
        statusArea.addAction(StatusGroup::InputMethod, settingsAction_.get());
    }
    if (auto *state = ic->propertyFor(&factory_)) {
        state->markStatusSynced(configGeneration_);
    }
}

time_t VieLotusEngine::fileMtimeOrZero(const char *path) {
    if (!path || !*path) {
        return 0;
    }
    struct stat st;
    if (stat(path, &st) == 0) {
        return st.st_mtime;
    }
    return 0;
}

void VieLotusEngine::initAuxiliaryPaths() {
    char dirBuf[1024];
    if (vl_resolve_config_dir(dirBuf, sizeof(dirBuf))) {
        envConfigPath_ = std::string(dirBuf) + "/config.env";
        macrosPath_ = std::string(dirBuf) + "/macros.json";
        rulesPath_ = std::string(dirBuf) + "/typing-modes.yml";
        appLangsPath_ = std::string(dirBuf) + "/app-languages.conf";
    }
    fcitxConfPath_ = resolveFcitxConfFilePath();
}

void VieLotusEngine::syncFcitxConfigFromEnv() {
    config_.grammarProfile.setValue(
        envCfg_.sen_flex ? VieLotusGrammarMode::SenFlex : VieLotusGrammarMode::Classic
    );
    config_.smartBilingual.setValue(envCfg_.smart_bilingual);
    config_.modernOrthography.setValue(envCfg_.modern_orthography);
    config_.quickTelex.setValue(envCfg_.quick_telex);
    config_.extendedTelexW.setValue(envCfg_.extended_telex_w);
    config_.relaxedCoda.setValue(envCfg_.relaxed_coda);
    config_.macroEnabled.setValue(envCfg_.macro_enabled);
    config_.developerMode.setValue(envCfg_.developer_mode);
    config_.perAppLanguageMemory.setValue(envCfg_.per_app_language_memory);
    config_.directBsBackend.setValue(toFcitxBsBackend(envCfg_.direct_bs_backend));
    config_.directBsDelayUs.setValue(static_cast<int>(clampBsDelayUs(static_cast<int>(envCfg_.direct_bs_delay_us))));
}

void VieLotusEngine::syncEnvFromFcitxConfig() {
    envCfg_.sen_flex = (config_.grammarProfile.value() == VieLotusGrammarMode::SenFlex);
    envCfg_.smart_bilingual = config_.smartBilingual.value();
    envCfg_.modern_orthography = config_.modernOrthography.value();
    envCfg_.quick_telex = config_.quickTelex.value();
    envCfg_.extended_telex_w = config_.extendedTelexW.value();
    envCfg_.relaxed_coda = config_.relaxedCoda.value();
    envCfg_.macro_enabled = config_.macroEnabled.value();
    envCfg_.developer_mode = config_.developerMode.value();
    envCfg_.per_app_language_memory = config_.perAppLanguageMemory.value();
    envCfg_.preedit_underline = false;
    envCfg_.direct_bs_backend = fromFcitxBsBackend(config_.directBsBackend.value());
    envCfg_.direct_bs_delay_us = clampBsDelayUs(config_.directBsDelayUs.value());
}

void VieLotusEngine::loadAllConfigs(bool preferEnvFileIfNewer) {
    readAsIni(config_, "conf/vielotus.conf");
    fcitxConfMtime_ = fileMtimeOrZero(fcitxConfPath_.c_str());
    (void)vl_file_stamp_read(fcitxConfPath_.c_str(), &fcitxConfStamp_);

    vl_env_config_t loadedEnv = envCfg_;
    const bool hasEnv = !envConfigPath_.empty() &&
                        vl_env_config_load(envConfigPath_.c_str(), &loadedEnv, &envConfigMtime_);
    if (hasEnv) {
        (void)vl_file_stamp_read(envConfigPath_.c_str(), &envConfigStamp_);
        loadedEnv.preedit_underline = false;
        envCfg_ = loadedEnv;
    } else {
        std::memset(&envConfigStamp_, 0, sizeof(envConfigStamp_));
    }

    if (hasEnv && (!fcitxConfStamp_.valid ||
                   (preferEnvFileIfNewer && vl_file_stamp_is_newer_or_equal(&envConfigStamp_, &fcitxConfStamp_)))) {
        syncFcitxConfigFromEnv();
    } else if (fcitxConfStamp_.valid) {
        syncEnvFromFcitxConfig();
    } else {
        syncFcitxConfigFromEnv();
    }

    if (!macrosPath_.empty()) {
        vl_macros_reload_if_changed(macrosPath_.c_str(), &macrosMtime_, &macrosHadFile_);
    }
    vl_presentation_rules_reload_if_changed(
        &presentationRules_,
        rulesPath_.empty() ? nullptr : rulesPath_.c_str(),
        vl_resolve_system_typing_modes_path(kSystemTypingModesPath)
    );
    if (!appLangsPath_.empty()) {
        vl_app_lang_map_reload_if_changed(&appLangMap_, appLangsPath_.c_str());
    }
    updateStatusActionLabels();
    ++configGeneration_;
}

void VieLotusEngine::broadcastConfigToInputContexts(bool forceResetIfModeChanged) {
    instance_->inputContextManager().foreach([this, forceResetIfModeChanged](InputContext *ic) {
        if (auto *state = ic->propertyFor(&factory_)) {
            state->applyConfig(state->core().is_vni, forceResetIfModeChanged);
        }
        if (instance_->inputMethodEngine(ic) == this) {
            attachStatusActions(ic);
            ic->updateUserInterface(UserInterfaceComponent::StatusArea);
        }
        return true;
    });
}

void VieLotusEngine::reloadConfig() {
    loadAllConfigs(true);
    ensureUinputReadyIfConfigured();
    broadcastConfigToInputContexts(false);
}

bool VieLotusEngine::reloadIfChanged() {
    bool changed = false;
    vl_file_stamp_t newEnvStamp{};
    vl_file_stamp_t newFcitxStamp{};
    const bool envExists = vl_file_stamp_read(envConfigPath_.c_str(), &newEnvStamp);
    const bool fcitxExists = vl_file_stamp_read(fcitxConfPath_.c_str(), &newFcitxStamp);
    const bool envChanged = envExists && !vl_file_stamp_equals(&newEnvStamp, &envConfigStamp_);
    const bool fcitxChanged = fcitxExists && !vl_file_stamp_equals(&newFcitxStamp, &fcitxConfStamp_);
    if (envChanged || fcitxChanged) {
        loadAllConfigs(envChanged);
        ensureUinputReadyIfConfigured();
        broadcastConfigToInputContexts(false);
        changed = true;
    }
    if (!macrosPath_.empty()) {
        vl_macros_reload_if_changed(macrosPath_.c_str(), &macrosMtime_, &macrosHadFile_);
    }
    vl_presentation_rules_reload_if_changed(
        &presentationRules_,
        rulesPath_.empty() ? nullptr : rulesPath_.c_str(),
        vl_resolve_system_typing_modes_path(kSystemTypingModesPath)
    );
    if (!appLangsPath_.empty() &&
        vl_app_lang_map_reload_if_changed(&appLangMap_, appLangsPath_.c_str())) {
        ++configGeneration_;
        broadcastConfigToInputContexts(false);
        changed = true;
    }
    return changed;
}

void VieLotusEngine::setConfig(const RawConfig &config) {
    config_.load(config, true);
    safeSaveAsIni(config_, "conf/vielotus.conf");
    fcitxConfMtime_ = fileMtimeOrZero(fcitxConfPath_.c_str());
    (void)vl_file_stamp_read(fcitxConfPath_.c_str(), &fcitxConfStamp_);
    syncEnvFromFcitxConfig();
    if (!envConfigPath_.empty()) {
        vl_env_config_save_merged(envConfigPath_.c_str(), &envCfg_, &envConfigMtime_);
        (void)vl_file_stamp_read(envConfigPath_.c_str(), &envConfigStamp_);
    }
    updateStatusActionLabels();
    ++configGeneration_;
    ensureUinputReadyIfConfigured();
    broadcastConfigToInputContexts(false);
}

void VieLotusEngine::applyGlobalSettingsToSession(
    vielotus_session_t session,
    bool isVni,
    int typingLangOverride
) const {
    if (!session) {
        return;
    }
    vielotus_set_input_method(
        session,
        isVni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX
    );
    vielotus_set_grammar_profile(
        session,
        envCfg_.sen_flex ? VIELOTUS_GRAMMAR_SEN_FLEX : VIELOTUS_GRAMMAR_CLASSIC
    );
    vielotus_set_smart_bilingual(session, envCfg_.smart_bilingual);
    vielotus_set_modern_orthography(session, envCfg_.modern_orthography);
    vielotus_set_quick_telex(session, envCfg_.quick_telex);
    vielotus_set_extended_telex_w(session, envCfg_.extended_telex_w);
    vielotus_set_relaxed_coda(session, envCfg_.relaxed_coda);
    vielotus_set_macro_enabled(session, envCfg_.macro_enabled);
    const int tid = (typingLangOverride >= 0 && typingLangOverride < 8)
        ? typingLangOverride
        : vl_typing_lang_to_id(envCfg_.typing_language);
    vielotus_set_typing_language(session, static_cast<vielotus_typing_language_t>(tid));
    vielotus_set_latin_auto_accent(session, envCfg_.latin_auto_accent);
}

int VieLotusEngine::resolveTypingLanguageForIc(InputContext *ic) const {
    const int globalTid = vl_typing_lang_to_id(envCfg_.typing_language);
    if (!envCfg_.per_app_language_memory || !ic) {
        return globalTid;
    }
    const std::string prog = ic->program();
    char appKey[VL_MAX_APP_KEY_LEN];
    if (!vl_normalize_app_lang_key(prog.c_str(), appKey, sizeof(appKey))) {
        return globalTid;
    }
    int savedTid = globalTid;
    if (!vl_app_lang_map_lookup(&appLangMap_, appKey, &savedTid)) {
        return globalTid;
    }
    const uint32_t enabledMask = vl_parse_enabled_languages_mask(envCfg_.enabled_languages) |
                                 (1u << static_cast<uint32_t>(globalTid));
    if (savedTid >= 0 && savedTid < 8 && (enabledMask & (1u << static_cast<uint32_t>(savedTid))) != 0u) {
        return savedTid;
    }
    return globalTid;
}

vl_presentation_mode_t VieLotusEngine::resolveClientMode(const std::string &program) const {
    if (presentationRules_.count == 0) {
        return VL_PRESENTATION_AUTOMATIC;
    }
    const char *candidate = !program.empty() ? program.c_str() : std::getenv("VIELOTUS_APP_ID");
    if (!candidate || candidate[0] == '\0') {
        return VL_PRESENTATION_AUTOMATIC;
    }
    return vl_presentation_rules_resolve(&presentationRules_, candidate);
}

void VieLotusEngine::cycleTypingLanguage(InputContext *ic) {
    int curTid = resolveTypingLanguageForIc(ic);
    if (ic) {
        if (auto *state = ic->propertyFor(&factory_)) {
            curTid = state->core().typing_lang;
        }
    }
    const uint32_t mask = vl_parse_enabled_languages_mask(envCfg_.enabled_languages) |
                          (1u << static_cast<uint32_t>(curTid));
    if (!vl_enabled_languages_has_multiple(mask)) {
        return;
    }
    const int nextTid = vl_cycle_next_enabled_language(curTid, mask);

    char appKey[VL_MAX_APP_KEY_LEN] = {0};
    const bool usePerApp = envCfg_.per_app_language_memory &&
                           ic != nullptr &&
                           vl_normalize_app_lang_key(ic->program().c_str(), appKey, sizeof(appKey));
    if (usePerApp) {
        vl_app_lang_map_set(&appLangMap_, appKey, nextTid);
        if (!appLangsPath_.empty()) {
            (void)vl_app_lang_map_save(&appLangMap_, appLangsPath_.c_str());
        }
    } else {
        vl_safe_strcpy(envCfg_.typing_language, sizeof(envCfg_.typing_language),
                       vl_typing_lang_code(nextTid));
        vl_format_enabled_languages_csv(
            mask | (1u << static_cast<uint32_t>(nextTid)),
            envCfg_.enabled_languages,
            sizeof(envCfg_.enabled_languages));
        if (!envConfigPath_.empty()) {
            vl_env_config_save_merged(envConfigPath_.c_str(), &envCfg_, &envConfigMtime_);
            (void)vl_file_stamp_read(envConfigPath_.c_str(), &envConfigStamp_);
        }
    }

    updateStatusActionLabels(ic);
    ++configGeneration_;
    broadcastConfigToInputContexts(true);
    if (ic) {
        auto *state = ic->propertyFor(&factory_);
        if (!state || state->appliedStatusGen() != configGeneration_) {
            attachStatusActions(ic);
            ic->updateUserInterface(UserInterfaceComponent::StatusArea);
        }
    }
}

uint64_t VieLotusEngine::checkSuspendWakeGeneration() {
    if (vl_suspend_tracker_check(&suspendTracker_)) {
        if (uinput_.initialized) {
            vl_uinput_close(&uinput_);
        }
        reloadIfChanged();
    }
    return suspendTracker_.wake_generation;
}

void VieLotusEngine::ensureUinputReadyIfConfigured() {
    const bool wantUinput = (envCfg_.direct_bs_backend == VL_BS_UINPUT);
    if (!wantUinput && !uinput_.initialized) {
        if (uinputCloseTimer_) {
            uinputCloseTimer_->setEnabled(false);
        }
        return;
    }
    bool anyInFlight = false;
    uint32_t maxWaitMs = 0;
    if (instance_) {
        const int64_t nowUs = vl_monotonic_us();
        instance_->inputContextManager().foreach([this, nowUs, &anyInFlight, &maxWaitMs](InputContext *ic) {
            if (auto *state = ic->propertyFor(&factory_)) {
                uint32_t waitMs = 0;
                if (state->hasInFlightUinput(nowUs, &waitMs)) {
                    anyInFlight = true;
                    if (waitMs > maxWaitMs) {
                        maxWaitMs = waitMs;
                    }
                }
            }
            return true;
        });
    }
    const vl_uinput_action_t act = vl_uinput_reconcile(&uinput_, wantUinput, anyInFlight);
    if (act == VL_UINPUT_ACT_DEFERRED_CLOSE && instance_) {
        const uint32_t effWaitMs = (maxWaitMs > 0 ? maxWaitMs : 50u) + 5u;
        const uint64_t fireUs =
            fcitx::now(CLOCK_MONOTONIC) + static_cast<uint64_t>(effWaitMs) * 1000ULL;
        if (!uinputCloseTimer_) {
            uinputCloseTimer_ = instance_->eventLoop().addTimeEvent(
                CLOCK_MONOTONIC,
                fireUs,
                0,
                [this](EventSourceTime *src, uint64_t) {
                    if (src) {
                        src->setEnabled(false);
                    }
                    ensureUinputReadyIfConfigured();
                    return false;
                }
            );
            if (uinputCloseTimer_) {
                uinputCloseTimer_->setOneShot();
                uinputCloseTimer_->setEnabled(true);
            }
        } else {
            uinputCloseTimer_->setTime(fireUs);
            uinputCloseTimer_->setOneShot();
            uinputCloseTimer_->setEnabled(true);
        }
    } else if (uinputCloseTimer_) {
        uinputCloseTimer_->setEnabled(false);
    }
}

void VieLotusEngine::keyEvent(const InputMethodEntry &entry, KeyEvent &keyEvent) {
    InputContext *ic = keyEvent.inputContext();
    if (!ic) {
        return;
    }
    auto *state = ic->propertyFor(&factory_);
    if (!state) {
        return;
    }
    state->onKeyEvent(entry, keyEvent);
}

void VieLotusEngine::activate(const InputMethodEntry &entry, InputContextEvent &event) {
    InputContext *ic = event.inputContext();
    if (!ic) {
        return;
    }
    reloadIfChanged();
    if (auto *state = ic->propertyFor(&factory_)) {
        state->onActivate(entry, event);
    }
    attachStatusActions(ic);
}

void VieLotusEngine::deactivate(const InputMethodEntry &entry, InputContextEvent &event) {
    InputContext *ic = event.inputContext();
    if (!ic) {
        return;
    }
    if (auto *state = ic->propertyFor(&factory_)) {
        state->onDeactivate(entry, event);
    }
}

void VieLotusEngine::reset(const InputMethodEntry &entry, InputContextEvent &event) {
    InputContext *ic = event.inputContext();
    if (!ic) {
        return;
    }
    if (auto *state = ic->propertyFor(&factory_)) {
        state->onReset(entry, event);
    }
}

std::string VieLotusEngine::subModeLabelImpl(const InputMethodEntry &entry, InputContext &ic) {
    int tid = resolveTypingLanguageForIc(&ic);
    bool isVni = isVniEntryName(entry.uniqueName());
    if (auto *state = ic.propertyFor(&factory_)) {
        tid = state->core().typing_lang;
        isVni = state->core().is_vni;
    }
    if (tid != VIELOTUS_LANG_VIETNAMESE) {
        return vl_typing_lang_upper_code(tid);
    }
    return isVni ? "VNI" : "Telex";
}

std::string VieLotusEngine::subModeIconImpl(const InputMethodEntry &, InputContext &) {
    return "fcitx-vielotus";
}

} // namespace fcitx

FCITX_ADDON_FACTORY(fcitx::VieLotusEngineFactory);
