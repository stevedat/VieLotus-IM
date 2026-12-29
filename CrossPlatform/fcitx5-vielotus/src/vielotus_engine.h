/*
 * VieLotusIM (Sen Việt) — Fcitx5 Zero-Underline Direct-Commit Engine Header
 * Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
 *
 * Uses pure surrounding-text Tier-1 (deleteSurroundingText + commitString) and
 * Space-Clear + Tier-2 (/dev/uinput + forwardKey) delivery with ZERO
 * client/panel composition underline symbols linked into `vielotus.so`.
 */

#ifndef VIELOTUS_FCITX5_ENGINE_H
#define VIELOTUS_FCITX5_ENGINE_H

#include <cstdint>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/i18n.h>
#include <fcitx/action.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/event.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include "vielotus_native.h"
#include "vielotus_direct_commit.h"

namespace fcitx {

enum class VieLotusInputMode { Telex, VNI };
FCITX_CONFIG_ENUM_NAME_WITH_I18N(VieLotusInputMode,
                                 N_("Telex (Gõ dấu tự do)"),
                                 N_("VNI (Phím số 1-9)"));

enum class VieLotusGrammarMode { SenFlex, Classic };
FCITX_CONFIG_ENUM_NAME_WITH_I18N(VieLotusGrammarMode,
                                 N_("SEN Flex (Gõ dấu tự do)"),
                                 N_("Classic (Chuẩn truyền thống)"));

enum class VieLotusBsBackend { Auto, Uinput, Forward };
FCITX_CONFIG_ENUM_NAME_WITH_I18N(VieLotusBsBackend,
                                 N_("Tự động (Tier-1 + ForwardKey)"),
                                 N_("Bàn phím ảo (/dev/uinput)"),
                                 N_("Chuyển tiếp phím (Fcitx5 ForwardKey)"));

FCITX_CONFIGURATION(
    VieLotusConfig,
    OptionWithAnnotation<VieLotusGrammarMode, VieLotusGrammarModeI18NAnnotation>
        grammarProfile{this, "GrammarProfile",
                       _("Chế độ đặt dấu (Grammar Profile)"),
                       VieLotusGrammarMode::SenFlex};
    Option<bool> smartBilingual{
        this, "SmartBilingual",
        _("Song ngữ thông minh Anh-Việt (Smart Bilingual)"), false};
    Option<bool> modernOrthography{
        this, "ModernOrthography",
        _("Chính tả hiện đại: oà, uý (thay vì òa, úy)"), true};
    Option<bool> quickTelex{
        this, "QuickTelex",
        _("Gõ tắt phụ âm (Quick Telex: cc=ch, gg=gi, kk=kh...)"), false};
    Option<bool> extendedTelexW{
        this, "ExtendedTelexW",
        _("Telex mở rộng (w → ư sau phụ âm hợp lệ gồm cả đ)"), false};
    Option<bool> relaxedCoda{
        this, "RelaxedCoda",
        _("Gõ vần tốc ký cuối từ (Relaxed Coda: -g→-ng, -h, -k)"), false};
    Option<bool> macroEnabled{
        this, "MacroEnabled",
        _("Gõ tắt thông minh (Smart Macro)"), false};
    Option<bool> developerMode{
        this, "DeveloperMode",
        _("Chế độ lập trình viên: bỏ qua trong `code`"), false};
    Option<bool> perAppLanguageMemory{
        this, "PerAppLanguageMemory",
        _("Nhớ ngôn ngữ gõ theo từng ứng dụng"), false};
    OptionWithAnnotation<VieLotusBsBackend, VieLotusBsBackendI18NAnnotation>
        directBsBackend{this, "DirectBsBackend",
                        _("Phương thức xóa lùi Direct-Commit"),
                        VieLotusBsBackend::Forward};
    Option<int, IntConstrain> directBsDelayUs{
        this, "DirectBsDelayUs",
        _("Độ trễ đồng bộ BackSpace (µs, 0–100000)"),
        static_cast<int>(VL_DEFAULT_BS_DELAY_US),
        IntConstrain(0, static_cast<int>(VL_MAX_BS_DELAY_US))};
);

class VieLotusEngine;

class VieLotusState : public InputContextProperty {
public:
    VieLotusState(VieLotusEngine *engine, InputContext *ic);
    ~VieLotusState() override;

    void applyConfig(bool isVni, bool forceResetIfModeChanged = false);
    void onKeyEvent(const InputMethodEntry &entry, KeyEvent &keyEvent);
    void onActivate(const InputMethodEntry &entry, InputContextEvent &event);
    void onDeactivate(const InputMethodEntry &entry, InputContextEvent &event);
    void onReset(const InputMethodEntry &entry, InputContextEvent &event);
    void onFocusIn(InputContextEvent &event);
    void onFocusOut(InputContextEvent &event);
    void onSurroundingTextUpdated();

    const vl_direct_core_t &core() const { return core_; }
    uint64_t appliedConfigGen() const { return appliedConfigGen_; }
    uint64_t appliedStatusGen() const { return appliedStatusGen_; }
    void markStatusSynced(uint64_t gen) { appliedStatusGen_ = gen; }
    bool hasInFlightUinput(int64_t nowUs, uint32_t *outWaitMs = nullptr) const;

    /* Public static sink bridges for vl_direct_core_process_key */
    static void sinkCommitBridge(void *ctx, const char *utf8);
    static void sinkDeleteAndCommitBridge(void *ctx, int bs, const char *utf8, const char *prevShadow);

private:
    enum class PendingTimerMode { None, BsWarmup, Commit };

    std::string labCtxTag() const;
    bool isClientSensitive() const;
    bool hasUsableSurrounding() const;
    vl_presentation_mode_t resolvePresentationMode() const;

    void cancelTimer();
    void armTimer(PendingTimerMode mode, uint32_t delayMs);
    bool handleTimerFired(EventSourceTime *src);
    bool onPendingBsTimeout();
    bool onPendingCommitTimeout();

    void emitCommitText(const char *utf8);
    void flushPendingNow(bool commitTextIfAny);
    void scheduleDelayedCommit(const char *utf8, uint32_t delayMs);
    void emitForwardedKey(vl_queued_key_t qk);
    void emitBackspacesAndScheduleCommit(int totalBs, uint32_t scaledDelayMs);
    void scheduleTier2BsAndCommit(
        int totalBs,
        const char *text,
        bool spaceClear,
        const char *probePrevShadow = nullptr
    );
    void sinkCommit(const char *utf8);
    void sinkDeleteAndCommit(int bs, const char *utf8, const char *prevShadow);
    void maybeHealFailedTier1(
        const char *surStr,
        uint32_t cursorPos,
        uint32_t anchorPos,
        uint64_t surSeq
    );
    void syncSurroundingSnapshot(bool seedArmedWord);
    void clearTransientState(bool flushPendingCommit);
    bool handleSuspendOrStaleBarriers(int64_t nowUs);
    void syncConfigAndStatusIfStale(bool isVni, bool updatePresentationMode);

    VieLotusEngine *engine_;
    InputContext *ic_;

    vl_direct_core_t core_{};
    vl_sur_cache_t surCache_{};
    vl_sur_guard_t surGuard_{};
    vl_tier1_probe_t tier1Probe_{};
    vl_tier2_verifier_t tier2Verifier_{};
    vl_key_queue_t queue_{};

    std::string pendingCommit_;
    bool hasPendingCommit_ = false;
    int pendingBsCount_ = 0;
    uint32_t pendingBsAfterDelayMs_ = 0;

    int expectedUinputBsPress_ = 0;
    int expectedUinputBsRelease_ = 0;
    int pendingUinputTotalBs_ = 0;
    uint32_t expectedUinputFwdKeyval_ = 0;
    int64_t expectedUinputFwdUntilUs_ = 0;
    uint32_t langHotkeyHeldSym_ = 0;

    int64_t syntheticBsGuardUntilUs_ = 0;
    int64_t lastCommitTextUs_ = 0;
    int64_t lastKeyEventUs_ = 0;
    int64_t lastCfgPollUs_ = 0;
    uint64_t seenWakeGen_ = 0;
    bool initialized_ = false;
    bool lastAppliedSmartBilingual_ = false;
    vl_bs_backend_t lastAppliedBackend_ = VL_BS_FORWARD;
    uint64_t appliedConfigGen_ = 0;
    uint64_t appliedStatusGen_ = 0;

    std::unique_ptr<EventSourceTime> pendingTimer_;
    PendingTimerMode timerMode_ = PendingTimerMode::None;
};

class VieLotusEngine final : public InputMethodEngineV2 {
public:
    explicit VieLotusEngine(Instance *instance);
    ~VieLotusEngine() override;

    Instance *instance() const { return instance_; }
    const VieLotusConfig &config() const { return config_; }
    const vl_env_config_t &envConfig() const { return envCfg_; }
    uint64_t configGeneration() const { return configGeneration_; }
    const vl_presentation_rules_t &presentationRules() const { return presentationRules_; }
    vl_uinput_t *uinput() { return &uinput_; }
    const vl_uinput_t *uinput() const { return &uinput_; }

    const Configuration *getConfig() const override { return &config_; }
    void setConfig(const RawConfig &config) override;
    void reloadConfig() override;
    bool reloadIfChanged();

    void keyEvent(const InputMethodEntry &entry, KeyEvent &keyEvent) override;
    void activate(const InputMethodEntry &entry, InputContextEvent &event) override;
    void deactivate(const InputMethodEntry &entry, InputContextEvent &event) override;
    void reset(const InputMethodEntry &entry, InputContextEvent &event) override;

    std::string subModeLabelImpl(const InputMethodEntry &entry, InputContext &ic) override;
    std::string subModeIconImpl(const InputMethodEntry &entry, InputContext &ic) override;

    vl_presentation_mode_t resolveClientMode(const std::string &program) const;
    int resolveTypingLanguageForIc(InputContext *ic) const;
    void ensureUinputReadyIfConfigured();
    void cycleTypingLanguage(InputContext *ic);
    uint64_t currentWakeGeneration() const { return suspendTracker_.wake_generation; }
    uint64_t checkSuspendWakeGeneration();

private:
    void initAuxiliaryPaths();
    void initStatusActions();
    void updateStatusActionLabels(InputContext *ic = nullptr);
    void attachStatusActions(InputContext *ic);
    void broadcastConfigToInputContexts(bool forceResetIfModeChanged);
    void loadAllConfigs(bool preferEnvFileIfNewer);
    void syncFcitxConfigFromEnv();
    void syncEnvFromFcitxConfig();
    void applyGlobalSettingsToSession(vielotus_session_t session, bool isVni, int typingLangOverride = -1) const;
    static time_t fileMtimeOrZero(const char *path);

    Instance *instance_;
    VieLotusConfig config_;
    FactoryFor<VieLotusState> factory_;
    vl_uinput_t uinput_{};
    vl_suspend_tracker_t suspendTracker_{};
    vl_env_config_t envCfg_{};
    vl_presentation_rules_t presentationRules_{};
    vl_app_lang_map_t appLangMap_{};

    std::string envConfigPath_;
    std::string fcitxConfPath_;
    std::string macrosPath_;
    std::string rulesPath_;
    std::string appLangsPath_;

    time_t envConfigMtime_ = 0;
    time_t fcitxConfMtime_ = 0;
    vl_file_stamp_t envConfigStamp_{};
    vl_file_stamp_t fcitxConfStamp_{};
    time_t macrosMtime_ = 0;
    bool macrosHadFile_ = false;
    uint64_t configGeneration_ = 0;

    std::unique_ptr<SimpleAction> settingsAction_;
    std::unique_ptr<SimpleAction> switchLangAction_;
    std::unique_ptr<SimpleAction> smartBilingualAction_;
    std::unique_ptr<SimpleAction> perAppLangAction_;
    std::unique_ptr<SimpleAction> clipNfdAction_;
    std::unique_ptr<SimpleAction> clipTcvn3Action_;
    std::unique_ptr<SimpleAction> clipVniAction_;
    std::vector<ScopedConnection> actionConnections_;
    std::vector<std::unique_ptr<HandlerTableEntry<EventHandler>>> watchers_;
    std::unique_ptr<EventSourceTime> uinputCloseTimer_;

    friend class VieLotusState;
};

class VieLotusEngineFactory : public AddonFactory {
public:
    AddonInstance *create(AddonManager *manager) override {
#ifdef FCITX_INSTALL_LOCALEDIR
        registerDomain("fcitx5-vielotus", FCITX_INSTALL_LOCALEDIR);
#else
        registerDomain("fcitx5-vielotus", "/usr/share/locale");
#endif
        return new VieLotusEngine(manager->instance());
    }
};

} // namespace fcitx

#endif // VIELOTUS_FCITX5_ENGINE_H
