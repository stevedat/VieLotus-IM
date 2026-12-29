/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include "Globals.h"
#include <string>

class CEditSession : public ITfEditSession {
public:
    CEditSession(
        ITfContext *pContext,
        int32_t backspaces,
        const std::wstring &insertText,
        bool bCommit,
        bool bKeepComposition = false,
        ITfComposition **ppComposition = nullptr,
        ITfContext **ppCompositionContext = nullptr,
        ITfCompositionSink *pCompositionSink = nullptr,
        bool bAutoGuardInputScope = false,
        TfGuidAtom displayAttrAtom = TF_INVALID_GUIDATOM,
        const bool *pOwnerActive = nullptr,
        bool bAllowClearSelectionRetry = false,
        bool bIsCuasTransitory = false
    );
    virtual ~CEditSession();

    void DisableClearSelectionRetry() { m_bAllowClearSelectionRetry = false; }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfEditSession
    STDMETHODIMP DoEditSession(TfEditCookie ec) override;

    LONG GetActualShifted() const { return m_actualShifted; }
    bool WasSelectionEmpty() const { return m_wasEmpty; }
    HRESULT GetSetTextHr() const { return m_hrSetText; }
    bool WasExecuted() const { return m_executed; }
    bool WasDeleteRefused() const { return m_deleteRefused; }
    bool WasInputScopeMatched() const { return m_inputScopeMatched; }
    bool WasSensitiveInputScope() const { return m_sensitiveInputScope; }
    int32_t GetFirstInputScope() const { return m_firstInputScope; }
    bool GetEffectiveKeepComposition() const { return m_effectiveKeepComposition; }
    bool WasWin32EditPath() const { return m_usedWin32EditPath; }
    HRESULT GetShiftHr() const { return m_hrShift; }
    HRESULT GetStartCompHr() const { return m_hrStartComp; }
    bool WasDisplayAttrApplied() const { return m_displayAttrApplied; }
    HRESULT GetDisplayAttrHr() const { return m_hrDisplayAttr; }
    bool ClearedSelectionPendingRetry() const { return m_clearedSelectionPendingRetry; }

private:
    std::atomic<LONG> m_cRef{1};
    ITfContext *m_pContext;
    int32_t m_backspaces;
    std::wstring m_insertText;
    bool m_bCommit;
    bool m_bKeepComposition{false};
    bool m_bAutoGuardInputScope{false};
    bool m_bAllowClearSelectionRetry{false};
    bool m_bIsCuasTransitory{false};
    TfGuidAtom m_displayAttrAtom{TF_INVALID_GUIDATOM};
    ITfComposition **m_ppComposition{nullptr};
    ITfContext **m_ppCompositionContext{nullptr};
    ITfCompositionSink *m_pCompositionSink{nullptr};
    const bool *m_pOwnerActive{nullptr};
    LONG m_actualShifted{0};
    bool m_wasEmpty{true};
    HRESULT m_hrSetText{S_OK};
    bool m_executed{false};
    bool m_deleteRefused{false};
    bool m_inputScopeMatched{false};
    bool m_sensitiveInputScope{false};
    int32_t m_firstInputScope{-1};
    bool m_effectiveKeepComposition{false};
    bool m_usedWin32EditPath{false};
    HRESULT m_hrShift{S_OK};
    HRESULT m_hrStartComp{S_OK};
    bool m_displayAttrApplied{false};
    HRESULT m_hrDisplayAttr{S_OK};
    bool m_clearedSelectionPendingRetry{false};
};

// Lightweight read-only TSF edit session invoked once per focus/context transition
// (never on the keystroke hot path) to probe GUID_PROP_INPUTSCOPE for sensitive fields
// such as password, PIN, email, numeric, or telephone inputs.
class CInputScopeProbeSession : public ITfEditSession {
public:
    CInputScopeProbeSession(ITfContext *pContext, const bool *pOwnerActive);
    virtual ~CInputScopeProbeSession();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfEditSession
    STDMETHODIMP DoEditSession(TfEditCookie ec) override;

    bool WasExecuted() const { return m_executed; }
    bool IsSensitiveScope() const { return m_isSensitiveScope; }

private:
    std::atomic<LONG> m_cRef{1};
    ITfContext *m_pContext{nullptr};
    const bool *m_pOwnerActive{nullptr};
    bool m_executed{false};
    bool m_isSensitiveScope{false};
};
