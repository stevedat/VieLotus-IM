/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include "Globals.h"
#include "LanguageSwitchHud.h"
#include "TsfGameGuardLogic.h"
#if defined(VIELOTUS_EMBEDDED_ENGINE)
#include "WindowsNativeEngine.h"
#endif
#include <string>

class CLangBarItemButton;

class CVieLotusTIP : public ITfTextInputProcessorEx,
                     public ITfKeyEventSink,
                     public ITfThreadMgrEventSink,
                     public ITfActiveLanguageProfileNotifySink,
                     public ITfCompositionSink,
                     public ITfFunctionProvider,
                     public ITfFnConfigure,
                     public ITfDisplayAttributeProvider {
public:
    CVieLotusTIP();
    virtual ~CVieLotusTIP();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr *ptim, TfClientId tid) override;
    STDMETHODIMP Deactivate() override;

    // ITfTextInputProcessorEx
    STDMETHODIMP ActivateEx(ITfThreadMgr *ptim, TfClientId tid, DWORD dwFlags) override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten) override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr *pdim) override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr *pdim) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus) override;
    STDMETHODIMP OnPushContext(ITfContext *pic) override;
    STDMETHODIMP OnPopContext(ITfContext *pic) override;

    // ITfActiveLanguageProfileNotifySink
    STDMETHODIMP OnActivated(REFCLSID clsid, REFGUID guidProfile, BOOL fActivated) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition *pComposition) override;

    // ITfFunctionProvider
    STDMETHODIMP GetType(GUID *pguid) override;
    STDMETHODIMP GetDescription(BSTR *pbstrDesc) override;
    STDMETHODIMP GetFunction(REFGUID rguid, REFIID riid, IUnknown **ppunk) override;

    // ITfFunction / ITfFnConfigure (Windows Settings -> Language -> Keyboard options)
    STDMETHODIMP GetDisplayName(BSTR *pbstrName) override;
    STDMETHODIMP Show(HWND hwndParent, LANGID langid, REFGUID rguidProfile) override;

    // ITfDisplayAttributeProvider (TF_LS_NONE no-underline composition styling)
    STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo **ppEnum) override;
    STDMETHODIMP GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo **ppInfo) override;

    // Language Bar (GUID_LBI_INPUTMODE) UI callbacks
    bool IsVietnameseMode() const { return m_isVietnameseMode; }
    bool IsVniMode() const { return m_isVniMode; }
    bool IsSmartBilingual() const { return m_smartBilingual; }
    uint32_t GetTypingLanguage() const { return m_typingLanguage; }
    uint32_t GetEnabledLanguagesMask() const { return m_enabledLanguagesMask; }
    uint32_t GetToggleHotkeyMode() const { return m_toggleHotkeyMode; }
    bool IsLatinAutoAccent() const { return m_latinAutoAccent; }
    bool IsBypassedProcess() const { return m_isBypassed; }
    bool HasCompetingIme() const { return m_hasCompetingIme; }
    bool IsAutoYieldedForConflict() const { return m_autoYieldedForConflict; }
    bool IsUserPausedInProcess() const { return m_userPausedInProcess; }
    std::wstring GetCompetingImeNames() const { return m_competingImeNames; }
    HWND GetFocusedContextWindow() const;
    bool SyncPreferencesIfStale(bool forceCheck = false, bool notifyLangBar = true);
    void RefreshCompetingImeStatus(bool forceCheck = false);
    void ToggleVietnameseModeFromUi(ITfContext *pic = nullptr);
    void SetVietnameseModeFromUi(bool enable, ITfContext *pic = nullptr);
    void SetTypingLanguageFromUi(uint32_t typingLanguage, ITfContext *pic = nullptr);
    void CycleNextLanguageFromUi(ITfContext *pic = nullptr, bool showHud = false);
    void TogglePauseInProcessFromUi(ITfContext *pic = nullptr);
    void SetSmartBilingualFromUi(bool enabled);
    void SetLatinAutoAccentFromUi(bool enabled);
    void ConvertClipboardFromUi(uint32_t charsetMode);
    void OpenSettingsWindowFromTip();
    void OpenResolveConflictsFromTip();
    void HandleLangBarMenuSelect(UINT wID);

private:
    std::atomic<LONG> m_cRef{1};
    ITfThreadMgr *m_pThreadMgr{nullptr};
    TfClientId m_tfClientId{TF_CLIENTID_NULL};
    DWORD m_dwThreadMgrEventSinkCookie{TF_INVALID_COOKIE};
    DWORD m_dwProfileNotifySinkCookie{TF_INVALID_COOKIE};
    bool m_advisedFunctionProvider{false};
    CLangBarItemButton *m_pLangBarButton{nullptr};
    LanguageSwitchHud m_langHud{};

    vielotus_session_t m_session{nullptr};
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    vielotus_win::WindowsNativeEngine m_nativeEngine{};
#endif
    ITfComposition *m_pComposition{nullptr};
    ITfContext *m_pCompositionContext{nullptr};
    TfGuidAtom m_gaDisplayAttrNoUnderline{TF_INVALID_GUIDATOM};

    bool m_isVietnameseMode{true};
    bool m_isVniMode{false};
    bool m_smartBilingual{false};
    uint32_t m_typingLanguage{0};
    uint32_t m_enabledLanguagesMask{0x03u};
    bool m_latinAutoAccent{true};
    bool m_hideUnderline{true};
    uint32_t m_toggleHotkeyMode{0};
    bool m_perAppLanguageMemory{false};
    uint32_t m_conflictPolicy{0};
    bool m_isBypassed{false};
    bool m_isSensitiveInputScope{false};
    bool m_hasCompetingIme{false};
    bool m_autoYieldedForConflict{false};
    bool m_userPausedInProcess{false};
    bool m_isMediumOrHigherIl{false};
    ULONGLONG m_lastConflictCheckTick{0};
    std::wstring m_competingImeNames{};
    bool m_inProfileSync{false};
    bool m_inActivateEx{false};
    bool m_isActive{false};
    bool m_isRemoteProcess{false};
    bool m_isSearchHostProcess{false};
    bool m_hasManualProcessOverride{false};
    bool m_manualProcessVietnameseMode{true};
    uint32_t m_lastPrefsRevision{0};
    uint32_t m_lastSettingsRevision{0};
    bool m_hasInitializedSettingsRevision{false};
    uint32_t m_lastInputMethodRevision{0};
    bool m_hasInitializedImRevision{false};
    ULONGLONG m_lastPrefsPollTick{0};
    LONG m_lastEditShifted{0};
    HRESULT m_lastEditSetTextHr{S_OK};
    HWND m_lastWin32EditHwnd{nullptr};
    DWORD m_lastWin32EditCaret{0xFFFFFFFFu};
    std::wstring m_currentExeName{};

    void InitSession();
    void CleanSession();
    TfGuidAtom EnsureDisplayAttributeGuidAtom();
    void InitLanguageBar();
    void UninitLanguageBar();
    void UpdateLanguageBar(bool forceNotify = false, bool notifySink = true);
    void ReleaseCompositionRefs();
    void EndActiveComposition(ITfContext *pic);
    void RefreshSensitiveInputScopeForContext(ITfContext *pic);
    void RefreshSensitiveInputScopeForDocument(ITfDocumentMgr *pdim);
    void SyncWin32EditCaretBeforeKey();
    bool TryRehydrateWin32EditBeforeFeed(uint32_t codePoint);
    void ApplyVniMode(bool isVni, bool persistToRegistry);
    void ReloadUserPreferences(bool notifyLangBar = true);
    void SyncActiveLanguageProfile(bool forcePushToProfile = false);
    void ResetComposingSession();
    void ClearWordStateSession();
    void SyncSurroundingContextSession(const std::wstring &precedingText);
    bool IsComposingSession() const;
    bool HasActiveWordSession() const;
    bool WillRestoreOnTelexDigitSession() const;
    bool HasLatinPendingUndoSession() const;
    bool WillLatinBoundaryReplaceSession(uint32_t codePoint) const;
    int32_t FeedCharSession(uint32_t codePoint);
    int32_t FeedBackspaceSession();
    int32_t CommitWordSession();
    int32_t GetLastBackspacesSession() const;
    const char *GetLastTextSession() const;
    int32_t GetLastCommitDiffBackspacesSession() const;
    const char *GetLastCommitDiffTextSession() const;
    vielotus_tsf_guard::TsfEditOutcome ExecuteEditSession(
        ITfContext *pic,
        int32_t backspaces,
        const std::wstring &text,
        bool bCommit
    );
    void ApplyEditOutcome(vielotus_tsf_guard::TsfEditOutcome outcome, BOOL *pfEaten);
};
