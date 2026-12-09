/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include "Globals.h"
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
                     public ITfCompositionSink {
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

    // Language Bar (GUID_LBI_INPUTMODE) UI callbacks
    bool IsVietnameseMode() const { return m_isVietnameseMode; }
    bool IsVniMode() const { return m_isVniMode; }
    HWND GetFocusedContextWindow() const;
    void ToggleVietnameseModeFromUi(ITfContext *pic = nullptr);
    void SetVietnameseModeFromUi(bool enable, ITfContext *pic = nullptr);
    void OpenSettingsWindowFromTip();
    void HandleLangBarMenuSelect(UINT wID);

private:
    std::atomic<LONG> m_cRef{1};
    ITfThreadMgr *m_pThreadMgr{nullptr};
    TfClientId m_tfClientId{TF_CLIENTID_NULL};
    DWORD m_dwThreadMgrEventSinkCookie{TF_INVALID_COOKIE};
    DWORD m_dwProfileNotifySinkCookie{TF_INVALID_COOKIE};
    CLangBarItemButton *m_pLangBarButton{nullptr};

    vielotus_session_t m_session{nullptr};
#if defined(VIELOTUS_EMBEDDED_ENGINE)
    vielotus_win::WindowsNativeEngine m_nativeEngine{};
#endif
    ITfComposition *m_pComposition{nullptr};
    ITfContext *m_pCompositionContext{nullptr};

    bool m_isVietnameseMode{true};
    bool m_isVniMode{false};
    bool m_inProfileSync{false};
    bool m_inActivateEx{false};
    bool m_isRemoteProcess{false};
    bool m_hasManualProcessOverride{false};
    bool m_manualProcessVietnameseMode{true};
    uint32_t m_lastPrefsRevision{0};
    uint32_t m_lastSettingsRevision{0};
    bool m_hasInitializedSettingsRevision{false};
    uint32_t m_lastInputMethodRevision{0};
    bool m_hasInitializedImRevision{false};
    LONG m_lastEditShifted{0};
    HRESULT m_lastEditSetTextHr{S_OK};
    HWND m_lastWin32EditHwnd{nullptr};
    DWORD m_lastWin32EditCaret{0xFFFFFFFFu};
    std::wstring m_currentExeName{};

    void InitSession();
    void CleanSession();
    void InitLanguageBar();
    void UninitLanguageBar();
    void UpdateLanguageBar(bool forceNotify = false);
    void ReleaseCompositionRefs();
    void EndActiveComposition(ITfContext *pic);
    void SyncWin32EditCaretBeforeKey();
    bool TryRehydrateWin32EditBeforeFeed(uint32_t codePoint);
    void ApplyVniMode(bool isVni, bool persistToRegistry);
    void ReloadUserPreferences();
    void SyncActiveLanguageProfile(bool forcePushToProfile = false);
    void ResetComposingSession();
    void ClearWordStateSession();
    void SyncSurroundingContextSession(const std::wstring &precedingText);
    bool IsComposingSession() const;
    bool HasActiveWordSession() const;
    bool WillRestoreOnTelexDigitSession() const;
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
