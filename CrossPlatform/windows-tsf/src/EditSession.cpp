// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#include "EditSession.h"
#include "TsfGameGuardLogic.h"

namespace {

bool IsClassicWin32EditHwnd(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    WCHAR clsName[64] = {0};
    if (GetClassNameW(hwnd, clsName, 64) <= 0) return false;
    return _wcsicmp(clsName, L"edit") == 0;
}

bool IsWin32EditOrRichEditHwnd(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    WCHAR clsName[64] = {0};
    if (GetClassNameW(hwnd, clsName, 64) <= 0) return false;
    for (WCHAR *p = clsName; *p; ++p) {
        if (*p >= L'A' && *p <= L'Z') {
            *p = static_cast<WCHAR>(*p + (L'a' - L'A'));
        }
    }
    return wcsstr(clsName, L"edit") != nullptr;
}

void ClearCompositionDisplayAttribute(
    ITfContext *pContext,
    TfEditCookie ec,
    ITfComposition *pComp
) {
    if (!pContext || !pComp) {
        return;
    }
    ITfRange *pCompRange = nullptr;
    if (SUCCEEDED(pComp->GetRange(&pCompRange)) && pCompRange) {
        ITfProperty *pProp = nullptr;
        if (SUCCEEDED(pContext->GetProperty(GUID_PROP_ATTRIBUTE_Compat, &pProp)) && pProp) {
            pProp->Clear(ec, pCompRange);
            pProp->Release();
        }
        pCompRange->Release();
    }
}

HRESULT ApplyCompositionDisplayAttribute(
    ITfContext *pContext,
    TfEditCookie ec,
    ITfComposition *pComp,
    TfGuidAtom displayAttrAtom
) {
    if (!pContext || !pComp || displayAttrAtom == TF_INVALID_GUIDATOM) {
        return S_FALSE;
    }
    ITfRange *pCompRange = nullptr;
    HRESULT hr = pComp->GetRange(&pCompRange);
    if (FAILED(hr) || !pCompRange) {
        return FAILED(hr) ? hr : E_FAIL;
    }
    ITfProperty *pProp = nullptr;
    hr = pContext->GetProperty(GUID_PROP_ATTRIBUTE_Compat, &pProp);
    if (SUCCEEDED(hr) && pProp) {
        VARIANT var{};
        VariantInit(&var);
        var.vt = VT_I4;
        var.lVal = static_cast<LONG>(displayAttrAtom);
        hr = pProp->SetValue(ec, pCompRange, &var);
        pProp->Release();
    }
    pCompRange->Release();
    return hr;
}

void SafeEndAndClearComposition(
    ITfContext *pContext,
    TfEditCookie ec,
    ITfComposition **ppComposition,
    ITfContext **ppCompositionContext
) {
    if (ppComposition && *ppComposition) {
        ITfComposition *pComp = *ppComposition;
        *ppComposition = nullptr;
        ITfContext *pClearCtx = pContext ? pContext : (ppCompositionContext ? *ppCompositionContext : nullptr);
        ClearCompositionDisplayAttribute(pClearCtx, ec, pComp);
        if (ppCompositionContext && *ppCompositionContext) {
            (*ppCompositionContext)->Release();
            *ppCompositionContext = nullptr;
        }
        pComp->EndComposition(ec);
        pComp->Release();
    } else if (ppCompositionContext && *ppCompositionContext) {
        (*ppCompositionContext)->Release();
        *ppCompositionContext = nullptr;
    }
}

void SafeReleaseStaleComposition(
    ITfComposition **ppComposition,
    ITfContext **ppCompositionContext
) {
    if (ppComposition && *ppComposition) {
        (*ppComposition)->Release();
        *ppComposition = nullptr;
    }
    if (ppCompositionContext && *ppCompositionContext) {
        (*ppCompositionContext)->Release();
        *ppCompositionContext = nullptr;
    }
}

bool IsUrlOrSearchInputScope(
    ITfContext *pContext,
    TfEditCookie ec,
    ITfRange *pRange,
    int32_t *outFirstScope = nullptr,
    bool *outSensitiveScope = nullptr
) {
    if (outFirstScope) {
        *outFirstScope = -1;
    }
    if (outSensitiveScope) {
        *outSensitiveScope = false;
    }
    if (!pContext || !pRange) {
        return false;
    }
    ITfReadOnlyProperty *pProp = nullptr;
    if (FAILED(pContext->GetAppProperty(GUID_PROP_INPUTSCOPE_Compat, &pProp)) || !pProp) {
        return false;
    }
    VARIANT var{};
    VariantInit(&var);
    bool matched = false;
    if (SUCCEEDED(pProp->GetValue(ec, pRange, &var))) {
        if (var.vt == VT_UNKNOWN && var.punkVal != nullptr) {
            ITfInputScope *pInputScope = nullptr;
            if (SUCCEEDED(var.punkVal->QueryInterface(
                    IID_ITfInputScope_Compat,
                    reinterpret_cast<void **>(&pInputScope))) &&
                pInputScope) {
                InputScope *prgScopes = nullptr;
                UINT cScopes = 0;
                if (SUCCEEDED(pInputScope->GetInputScopes(&prgScopes, &cScopes)) && prgScopes) {
                    if (cScopes > 0 && outFirstScope) {
                        *outFirstScope = static_cast<int32_t>(prgScopes[0]);
                    }
                    for (UINT i = 0; i < cScopes; ++i) {
                        const int32_t scopeVal = static_cast<int32_t>(prgScopes[i]);
                        if (vielotus_tsf_guard::ShouldForceCompositionForInputScope(scopeVal)) {
                            matched = true;
                        }
                        if (outSensitiveScope && vielotus_tsf_guard::IsSensitiveInputScope(scopeVal)) {
                            *outSensitiveScope = true;
                        }
                    }
                    CoTaskMemFree(prgScopes);
                }
                pInputScope->Release();
            }
        }
        VariantClear(&var);
    }
    pProp->Release();
    return matched;
}

} // namespace

CEditSession::CEditSession(
    ITfContext *pContext,
    int32_t backspaces,
    const std::wstring &insertText,
    bool bCommit,
    bool bKeepComposition,
    ITfComposition **ppComposition,
    ITfContext **ppCompositionContext,
    ITfCompositionSink *pCompositionSink,
    bool bAutoGuardInputScope,
    TfGuidAtom displayAttrAtom,
    const bool *pOwnerActive,
    bool bAllowClearSelectionRetry,
    bool bIsCuasTransitory
) : m_pContext(pContext),
    m_backspaces(backspaces),
    m_insertText(insertText),
    m_bCommit(bCommit),
    m_bKeepComposition(bKeepComposition),
    m_bAutoGuardInputScope(bAutoGuardInputScope),
    m_bAllowClearSelectionRetry(bAllowClearSelectionRetry),
    m_bIsCuasTransitory(bIsCuasTransitory),
    m_displayAttrAtom(displayAttrAtom),
    m_ppComposition(ppComposition),
    m_ppCompositionContext(ppCompositionContext),
    m_pCompositionSink(pCompositionSink),
    m_pOwnerActive(pOwnerActive) {
    DllAddRef();
    if (m_pContext) {
        m_pContext->AddRef();
    }
    if (m_pCompositionSink) {
        m_pCompositionSink->AddRef();
    }
}

CEditSession::~CEditSession() {
    if (m_pCompositionSink) {
        m_pCompositionSink->Release();
        m_pCompositionSink = nullptr;
    }
    if (m_pContext) {
        m_pContext->Release();
        m_pContext = nullptr;
    }
    DllRelease();
}

STDMETHODIMP CEditSession::QueryInterface(REFIID riid, void **ppvObj) {
    if (!ppvObj) return E_POINTER;
    *ppvObj = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
        *ppvObj = static_cast<ITfEditSession *>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CEditSession::AddRef() {
    return m_cRef.fetch_add(1, std::memory_order_relaxed) + 1;
}

STDMETHODIMP_(ULONG) CEditSession::Release() {
    LONG cRef = m_cRef.fetch_sub(1, std::memory_order_relaxed) - 1;
    if (cRef == 0) {
        delete this;
    }
    return cRef;
}

STDMETHODIMP CEditSession::DoEditSession(TfEditCookie ec) {
    try {
    m_executed = true;
    m_deleteRefused = false;
    m_actualShifted = 0;
    m_hrSetText = S_OK;
    m_inputScopeMatched = false;
    m_firstInputScope = -1;
    m_effectiveKeepComposition = false;
    m_usedWin32EditPath = false;
    m_hrShift = S_OK;
    m_hrStartComp = S_OK;
    m_displayAttrApplied = false;
    m_hrDisplayAttr = S_OK;
    m_clearedSelectionPendingRetry = false;

    if (!m_pContext) {
        m_hrSetText = E_FAIL;
        return E_FAIL;
    }

    // If the owning TIP was deactivated while this edit session was queued asynchronously (TF_S_ASYNC),
    // safely end any lingering composition and return without mutating or opening a new composition.
    if (m_pOwnerActive && !(*m_pOwnerActive)) {
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        m_hrSetText = S_OK;
        return S_OK;
    }

    if (m_ppComposition && *m_ppComposition &&
        m_ppCompositionContext && *m_ppCompositionContext &&
        *m_ppCompositionContext != m_pContext) {
        SafeReleaseStaleComposition(m_ppComposition, m_ppCompositionContext);
    }

    // Pure composition-termination session (e.g. before non-eaten Enter/Tab/Arrow key)
    if (m_backspaces == 0 && m_insertText.empty() && !m_bKeepComposition) {
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        return S_OK;
    }

    // Classic Win32 "Edit" controls do not implement ITextStoreACP; CUAS wraps them with an IMM32
    // composition buffer that delays WM_CHAR delivery until EndComposition, causing caret races
    // when arrow keys or mouse clicks occur mid-word. Always mutate classic Win32 Edit controls
    // synchronously via EM_GETSEL / EM_SETSEL / EM_REPLACESEL without opening an ITfComposition.
    HWND hFocusTop = GetFocus();
    if (IsClassicWin32EditHwnd(hFocusTop)) {
        m_usedWin32EditPath = true;
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        if ((GetWindowLongW(hFocusTop, GWL_STYLE) & ES_READONLY) != 0) {
            m_hrSetText = TS_E_READONLY;
            return TS_E_READONLY;
        }
        DWORD dwStart = 0, dwEnd = 0;
        SendMessageW(hFocusTop, EM_GETSEL, reinterpret_cast<WPARAM>(&dwStart), reinterpret_cast<LPARAM>(&dwEnd));
        if (!vielotus_tsf_guard::CanClassicWin32EditDelete(
                m_backspaces,
                static_cast<uint32_t>(dwStart),
                static_cast<uint32_t>(dwEnd)
            )) {
            m_wasEmpty = (dwStart == dwEnd);
            m_actualShifted = 0;
            m_deleteRefused = true;
            m_hrSetText = S_FALSE;
            return S_FALSE;
        }
        if (dwStart < dwEnd) {
            m_wasEmpty = false;
            SendMessageW(hFocusTop, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(m_insertText.c_str()));
            m_actualShifted = 0;
            m_hrSetText = S_OK;
        } else {
            m_wasEmpty = true;
            const DWORD reqBs = (m_backspaces > 0) ? static_cast<DWORD>(m_backspaces) : 0;
            if (reqBs > 0) {
                SendMessageW(
                    hFocusTop,
                    EM_SETSEL,
                    static_cast<WPARAM>(dwStart - reqBs),
                    static_cast<LPARAM>(dwEnd)
                );
            }
            if (reqBs > 0 || !m_insertText.empty()) {
                SendMessageW(hFocusTop, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(m_insertText.c_str()));
            }
            m_actualShifted = -static_cast<LONG>(reqBs);
            m_hrSetText = S_OK;
        }
        return S_OK;
    }

    TF_SELECTION sel{};
    ULONG cFetched = 0;

    // Get current caret selection
    if (FAILED(m_pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &cFetched)) || cFetched == 0) {
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        m_hrSetText = E_FAIL;
        return E_FAIL;
    }

    ITfRange *pRange = sel.range;
    if (!pRange) {
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        m_hrSetText = E_FAIL;
        return E_FAIL;
    }

    BOOL fWasEmpty = TRUE;
    pRange->IsEmpty(ec, &fWasEmpty);
    m_wasEmpty = (fWasEmpty != FALSE);

    // Canonical CUAS (TS_SS_TRANSITORY) composition path (Microsoft SampleIME / Google Mozc /
    // Rime WeaselTSF):
    // On IMM32-wrapped CUAS hosts (Python IDLE / Tkinter TkChild, conhost, Java Swing, PuTTY,
    // Scintilla), writing char #1 into a pre-StartComposition GetSelection() range and mutating
    // partial sub-ranges + backward ITfComposition::ShiftStart() drops char #1 from CUAS's
    // GCS_COMPSTR / GCS_RESULTSTR span ("rừng" -> "ừng", "rồi" -> "ồi").
    // Start composition via ITfInsertAtSelection(TF_IAS_QUERYONLY) and perform EVERY read and
    // full-word replacement atomically through (*m_ppComposition)->GetRange()->SetText(...).
    // Strictly gated on m_bIsCuasTransitory so Chrome/Edge/Word/WinUI/Win32 Edit are untouched.
    if (m_bIsCuasTransitory &&
        m_ppComposition != nullptr &&
        fWasEmpty &&
        (*m_ppComposition != nullptr || (m_bKeepComposition && !m_insertText.empty()))) {
        if (*m_ppComposition == nullptr) {
            ITfRange *pInsertRange = nullptr;
            ITfInsertAtSelection *pInsertAtSel = nullptr;
            if (SUCCEEDED(m_pContext->QueryInterface(
                    IID_ITfInsertAtSelection_Compat,
                    reinterpret_cast<void **>(&pInsertAtSel))) && pInsertAtSel) {
                if (FAILED(pInsertAtSel->InsertTextAtSelection(
                        ec, TF_IAS_QUERYONLY, nullptr, 0, &pInsertRange))) {
                    pInsertRange = nullptr;
                }
                pInsertAtSel->Release();
            }
            ITfRange *pStartTarget = pInsertRange ? pInsertRange : pRange;
            ITfContextComposition *pCtxComp = nullptr;
            if (SUCCEEDED(m_pContext->QueryInterface(
                    IID_ITfContextComposition,
                    reinterpret_cast<void **>(&pCtxComp))) && pCtxComp) {
                ITfComposition *pNewComp = nullptr;
                m_hrStartComp = pCtxComp->StartComposition(ec, pStartTarget, m_pCompositionSink, &pNewComp);
                pCtxComp->Release();
                if (SUCCEEDED(m_hrStartComp) && pNewComp) {
                    *m_ppComposition = pNewComp;
                    if (m_ppCompositionContext) {
                        if (*m_ppCompositionContext) {
                            (*m_ppCompositionContext)->Release();
                        }
                        *m_ppCompositionContext = m_pContext;
                        m_pContext->AddRef();
                    }
                } else if (pNewComp) {
                    pNewComp->Release();
                }
            }
            if (pInsertRange) {
                pInsertRange->Release();
            }
        }

        if (*m_ppComposition != nullptr) {
            ITfRange *pCompRange = nullptr;
            HRESULT hrCompRange = (*m_ppComposition)->GetRange(&pCompRange);
            if (SUCCEEDED(hrCompRange) && pCompRange) {
                WCHAR existingBuf[256] = {};
                size_t existingLen = 0u;
                bool existingTruncated = false;
                bool readOk = false;
                ITfRange *pReadClone = nullptr;
                if (SUCCEEDED(pCompRange->Clone(&pReadClone)) && pReadClone) {
                    readOk = true;
                    for (;;) {
                        WCHAR chunk[64] = {};
                        ULONG cchGot = 0;
                        HRESULT hrGet = pReadClone->GetText(ec, TF_TF_MOVESTART, chunk, 64, &cchGot);
                        if (FAILED(hrGet)) {
                            readOk = false;
                            break;
                        }
                        if (cchGot == 0) {
                            break;
                        }
                        if (existingLen + cchGot > 256u) {
                            existingTruncated = true;
                            break;
                        }
                        for (ULONG i = 0; i < cchGot; ++i) {
                            existingBuf[existingLen + i] = chunk[i];
                        }
                        existingLen += cchGot;
                    }
                    pReadClone->Release();
                }

                WCHAR newCompBuf[384] = {};
                size_t newCompLen = 0u;
                int32_t effBs = 0;
                const auto cuasStatus = (!readOk || existingTruncated)
                    ? vielotus_tsf_guard::CuasCompEditStatus::Refuse
                    : vielotus_tsf_guard::ComputeCuasCompositionReplacement(
                          existingBuf,
                          existingLen,
                          m_backspaces,
                          m_insertText.c_str(),
                          m_insertText.size(),
                          m_bCommit,
                          newCompBuf,
                          384u,
                          newCompLen,
                          effBs
                      );
                m_actualShifted = -static_cast<LONG>(effBs);

                if (cuasStatus == vielotus_tsf_guard::CuasCompEditStatus::Refuse) {
                    pCompRange->Release();
                    SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
                    pRange->Release();
                    m_deleteRefused = true;
                    m_hrSetText = S_FALSE;
                    return S_FALSE;
                }

                m_hrSetText = pCompRange->SetText(ec, 0, newCompBuf, static_cast<LONG>(newCompLen));
                if (FAILED(m_hrSetText)) {
                    pCompRange->Release();
                    SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
                    pRange->Release();
                    return m_hrSetText;
                }

                pCompRange->Collapse(ec, TF_ANCHOR_END);
                TF_SELECTION compSel{};
                compSel.range = pCompRange;
                compSel.style.ase = TF_AE_NONE;
                compSel.style.fInterimChar = FALSE;
                m_pContext->SetSelection(ec, 1, &compSel);
                pCompRange->Release();

                if (m_bKeepComposition && newCompLen > 0u) {
                    m_effectiveKeepComposition = true;
                    if (m_displayAttrAtom != TF_INVALID_GUIDATOM) {
                        m_hrDisplayAttr = ApplyCompositionDisplayAttribute(
                            m_pContext, ec, *m_ppComposition, m_displayAttrAtom
                        );
                        m_displayAttrApplied = SUCCEEDED(m_hrDisplayAttr);
                    }
                } else {
                    m_effectiveKeepComposition = false;
                    SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
                }

                pRange->Release();
                return S_OK;
            }
        }
    }

    // If backspaces > 0 and there was no active selection, expand range backwards.
    // In Direct Mode (Hide Underline ON) inside browser URL / search bars (IS_URL=1, IS_SEARCH=50/52),
    // inline autocomplete highlights a reversed selection {end, start} after the user's caret (!fWasEmpty).
    // Step 1 deletes ONLY [selStart, selEnd] via empty SetText("") so Chromium runs forward
    // SetEditableSelectionRange + ExtendSelectionAndDelete(0, 0) and suppresses autocomplete re-injection,
    // then Step 2 (immediately in CVieLotusTIP::ReplaceText) runs ShiftStart(-m_backspaces) + SetText(out)
    // on the cleanly collapsed caret with zero underline.
    LONG cchShifted = 0;
    if (m_backspaces > 0 && fWasEmpty) {
        HRESULT hrShift = pRange->ShiftStart(ec, -m_backspaces, &cchShifted, nullptr);
        m_hrShift = hrShift;
        if (FAILED(hrShift)) {
            cchShifted = 0;
        }
    } else if (m_backspaces > 0 && !fWasEmpty) {
        int32_t preScope = -1;
        bool preSensitive = false;
        const bool scopeForcesComp = IsUrlOrSearchInputScope(m_pContext, ec, pRange, &preScope, &preSensitive);
        m_firstInputScope = preScope;
        if (preSensitive) {
            m_sensitiveInputScope = true;
        }
        const bool preEffectiveKeepComp =
            m_ppComposition != nullptr &&
            (m_bKeepComposition || (m_bAutoGuardInputScope && scopeForcesComp));

        int32_t probePreShift = 0;
        if (!preEffectiveKeepComp &&
            m_bAllowClearSelectionRetry &&
            vielotus_tsf_guard::IsInlineAutocompleteInputScope(preScope)) {
            ITfRange *pProbe = nullptr;
            if (SUCCEEDED(pRange->Clone(&pProbe)) && pProbe) {
                pProbe->Collapse(ec, TF_ANCHOR_START);
                LONG probeMoved = 0;
                if (SUCCEEDED(pProbe->ShiftStart(ec, -m_backspaces, &probeMoved, nullptr)) && probeMoved < 0) {
                    probePreShift = static_cast<int32_t>(-probeMoved);
                }
                pProbe->Release();
            }
        }

        if (vielotus_tsf_guard::ShouldUseTwoStepAutocompleteClear(
                m_backspaces,
                false,
                preEffectiveKeepComp,
                m_bAllowClearSelectionRetry,
                preScope,
                probePreShift
            )) {
            m_hrSetText = pRange->SetText(ec, 0, L"", 0);
            if (SUCCEEDED(m_hrSetText)) {
                pRange->Collapse(ec, TF_ANCHOR_START);
                sel.style.ase = TF_AE_NONE;
                sel.style.fInterimChar = FALSE;
                m_pContext->SetSelection(ec, 1, &sel);
                m_clearedSelectionPendingRetry = true;
            }
            pRange->Release();
            return m_hrSetText;
        }

        if (vielotus_tsf_guard::IsInlineAutocompleteInputScope(preScope)) {
            HRESULT hrShift = pRange->ShiftStart(ec, -m_backspaces, &cchShifted, nullptr);
            m_hrShift = hrShift;
            if (FAILED(hrShift)) {
                cchShifted = 0;
            }
        }
    }
    m_actualShifted = cchShifted;
    const int32_t actualShifted = (cchShifted < 0) ? static_cast<int32_t>(-cchShifted) : 0;

    HWND hFocus = GetFocus();
    const bool isWin32Edit = IsWin32EditOrRichEditHwnd(hFocus);
    const bool isWin32ReadOnly = isWin32Edit && ((GetWindowLongW(hFocus, GWL_STYLE) & ES_READONLY) != 0);
    DWORD win32SelStart = 0, win32SelEnd = 0;
    bool win32SelEmpty = false;
    if (isWin32Edit && !isWin32ReadOnly) {
        SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&win32SelStart), reinterpret_cast<LPARAM>(&win32SelEnd));
        win32SelEmpty = (win32SelStart == win32SelEnd);
    }

    auto shiftPlan = vielotus_tsf_guard::PlanRangeShiftEdit(
        m_backspaces,
        actualShifted,
        fWasEmpty != FALSE,
        isWin32Edit && !isWin32ReadOnly,
        win32SelEmpty,
        static_cast<uint32_t>(win32SelStart)
    );

    if (shiftPlan == vielotus_tsf_guard::ShiftEditPlan::RefuseNoMutation) {
        size_t secondWordStart = 0u;
        if (vielotus_tsf_guard::TryClampCuasTwoWordRetroCommit(
                m_bIsCuasTransitory,
                m_bCommit,
                fWasEmpty != FALSE,
                m_backspaces,
                actualShifted,
                m_insertText.c_str(),
                m_insertText.size(),
                secondWordStart
            )) {
            m_insertText.erase(0, secondWordStart);
            shiftPlan = vielotus_tsf_guard::ShiftEditPlan::ApplyFullRange;
        }
    }

    if (shiftPlan == vielotus_tsf_guard::ShiftEditPlan::RefuseNoMutation) {
        // Host shifted 0 or only part of the requested backspaces (e.g. non-standard game chat
        // control or externally cleared/truncated field). Abort with zero mutation so replacement
        // text can never duplicate or overwrite unrelated characters.
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        pRange->Release();
        m_deleteRefused = true;
        m_hrSetText = S_FALSE;
        return S_FALSE;
    }

    if (shiftPlan == vielotus_tsf_guard::ShiftEditPlan::FallbackWin32Edit) {
        // End composition metadata without deleting any text first, then re-verify EM_GETSEL
        // and execute ONE atomic EM_SETSEL + EM_REPLACESEL across the full m_backspaces span.
        // If the caret no longer covers m_backspaces, refuse with zero characters deleted.
        m_usedWin32EditPath = true;
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
        DWORD dwStart = 0, dwEnd = 0;
        SendMessageW(hFocus, EM_GETSEL, reinterpret_cast<WPARAM>(&dwStart), reinterpret_cast<LPARAM>(&dwEnd));
        if (!vielotus_tsf_guard::CanWin32AtomicFallbackReplace(
                m_backspaces,
                static_cast<uint32_t>(dwStart),
                static_cast<uint32_t>(dwEnd)
            )) {
            pRange->Release();
            m_deleteRefused = true;
            m_hrSetText = S_FALSE;
            return S_FALSE;
        }
        const DWORD reqBs = static_cast<DWORD>(m_backspaces);
        SendMessageW(
            hFocus,
            EM_SETSEL,
            static_cast<WPARAM>(dwStart - reqBs),
            static_cast<LPARAM>(dwEnd)
        );
        SendMessageW(hFocus, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(m_insertText.c_str()));
        pRange->Release();
        m_actualShifted = -static_cast<LONG>(m_backspaces);
        m_hrSetText = S_OK;
        return S_OK;
    }

    // Anchor composition start with backward gravity before mutating text
    ITfRange *pCompStartAnchor = nullptr;
    bool rangeExtendedBeforeComp = false;
    if (m_ppComposition && *m_ppComposition) {
        ITfRange *pExistingCompRange = nullptr;
        if (SUCCEEDED((*m_ppComposition)->GetRange(&pExistingCompRange)) && pExistingCompRange) {
            if (SUCCEEDED(pExistingCompRange->Clone(&pCompStartAnchor)) && pCompStartAnchor) {
                pCompStartAnchor->Collapse(ec, TF_ANCHOR_START);
                LONG lCmp = 0;
                if (SUCCEEDED(pCompStartAnchor->CompareStart(ec, pRange, TF_ANCHOR_START, &lCmp)) && lCmp > 0) {
                    rangeExtendedBeforeComp = true;
                    pCompStartAnchor->ShiftStartToRange(ec, pRange, TF_ANCHOR_START);
                    pCompStartAnchor->Collapse(ec, TF_ANCHOR_START);
                }
                pCompStartAnchor->SetGravity(ec, TF_GRAVITY_BACKWARD, TF_GRAVITY_BACKWARD);
            }
            pExistingCompRange->Release();
        }
    }
    if (!pCompStartAnchor) {
        if (SUCCEEDED(pRange->Clone(&pCompStartAnchor)) && pCompStartAnchor) {
            pCompStartAnchor->Collapse(ec, TF_ANCHOR_START);
            pCompStartAnchor->SetGravity(ec, TF_GRAVITY_BACKWARD, TF_GRAVITY_BACKWARD);
        }
    }

    bool handledByWin32Edit = false;

    if (fWasEmpty && isWin32Edit && !isWin32ReadOnly && win32SelStart < win32SelEnd) {
        SendMessageW(hFocus, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(m_insertText.c_str()));
        handledByWin32Edit = true;
        m_usedWin32EditPath = true;
        m_hrSetText = S_OK;
    }

    if (!handledByWin32Edit) {
        // Determine effectiveKeepComposition BEFORE SetText so CUAS / TS_SS_TRANSITORY hosts
        // (conhost.exe, legacy IMM32-wrapped windows) open ITfComposition before char #1 is
        // written instead of committing char #1 outside the composition buffer.
        bool effectiveKeepComposition = false;
        if (m_ppComposition) {
            effectiveKeepComposition = m_bKeepComposition;
            m_effectiveKeepComposition = effectiveKeepComposition;
        }

        // Ensure forward gravity on the end anchor so newly inserted text is included in pRange
        pRange->SetGravity(ec, TF_GRAVITY_BACKWARD, TF_GRAVITY_FORWARD);

        if (m_ppComposition && vielotus_tsf_guard::ShouldStartCompositionBeforeSetText(
                *m_ppComposition != nullptr,
                effectiveKeepComposition,
                !m_insertText.empty()
            )) {
            ITfContextComposition *pCtxComp = nullptr;
            if (SUCCEEDED(m_pContext->QueryInterface(IID_ITfContextComposition, reinterpret_cast<void **>(&pCtxComp))) && pCtxComp) {
                ITfComposition *pNewComp = nullptr;
                m_hrStartComp = pCtxComp->StartComposition(ec, pRange, m_pCompositionSink, &pNewComp);
                pCtxComp->Release();
                if (SUCCEEDED(m_hrStartComp) && pNewComp) {
                    if (*m_ppComposition) {
                        (*m_ppComposition)->Release();
                    }
                    *m_ppComposition = pNewComp;
                    if (m_ppCompositionContext) {
                        if (*m_ppCompositionContext) {
                            (*m_ppCompositionContext)->Release();
                        }
                        *m_ppCompositionContext = m_pContext;
                        m_pContext->AddRef();
                    }
                    if (m_bIsCuasTransitory && m_backspaces == 0) {
                        ITfRange *pStartedCompRange = nullptr;
                        if (SUCCEEDED((*m_ppComposition)->GetRange(&pStartedCompRange)) && pStartedCompRange) {
                            pRange->Release();
                            pRange = pStartedCompRange;
                            sel.range = pRange;
                            pRange->SetGravity(ec, TF_GRAVITY_BACKWARD, TF_GRAVITY_FORWARD);
                        }
                    }
                } else if (pNewComp) {
                    pNewComp->Release();
                }
            }
        }

        // If this mutation extends before the active composition (e.g. cross-word Smart Bilingual
        // retroactive restore "lát turn" -> "last turn "), strict TSF hosts like Microsoft Word
        // (_WwG) return TF_E_RANGE_NOT_COVERED (0x80040507) unless the composition is ended (on commit)
        // or expanded to cover the full replacement range before SetText.
        if (m_ppComposition && *m_ppComposition && rangeExtendedBeforeComp) {
            if (!effectiveKeepComposition) {
                SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
            } else if (pCompStartAnchor) {
                (*m_ppComposition)->ShiftStart(ec, pCompStartAnchor);
            }
        }

        // Set new text (replaces the selected range)
        auto applySetText = [&]() {
            if (!m_insertText.empty()) {
                m_hrSetText = pRange->SetText(ec, 0, m_insertText.c_str(), static_cast<LONG>(m_insertText.length()));
            } else if (m_backspaces > 0 || !fWasEmpty) {
                // Pure backspace delete or active selection delete
                m_hrSetText = pRange->SetText(ec, 0, L"", 0);
            }
        };
        applySetText();
        if (m_ppComposition && vielotus_tsf_guard::ShouldRetrySetTextAfterEndingComposition(
                static_cast<int32_t>(m_hrSetText),
                *m_ppComposition != nullptr
            )) {
            SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
            applySetText();
        }

        if (FAILED(m_hrSetText)) {
            SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
            if (pCompStartAnchor) {
                pCompStartAnchor->Release();
            }
            pRange->Release();
            return m_hrSetText;
        }

        // Move caret to end of modified text
        pRange->Collapse(ec, TF_ANCHOR_END);
        sel.style.ase = TF_AE_NONE;
        sel.style.fInterimChar = FALSE;
        m_pContext->SetSelection(ec, 1, &sel);

        // Maintain ITfComposition lifecycle so Chromium TSFTextStore, CUAS/conhost & Univer
        // track the active syllable via SetCompositionText / CommitText instead of ExtendSelectionAndDelete.
        // When HideUnderline is ON, omit ITfComposition on normal hosts, and attach a TF_LS_NONE display
        // attribute (via ITfDisplayAttributeProvider) on hosts/scopes that require an active composition.
        if (m_ppComposition) {
            if (effectiveKeepComposition) {
                if (*m_ppComposition == nullptr) {
                    // Fallback if the host refused pre-SetText empty-range StartComposition
                    if (pCompStartAnchor) {
                        pCompStartAnchor->ShiftEndToRange(ec, pRange, TF_ANCHOR_END);
                        BOOL fCompEmpty = TRUE;
                        pCompStartAnchor->IsEmpty(ec, &fCompEmpty);
                        if (!fCompEmpty) {
                            ITfContextComposition *pCtxComp = nullptr;
                            if (SUCCEEDED(m_pContext->QueryInterface(IID_ITfContextComposition, reinterpret_cast<void **>(&pCtxComp))) && pCtxComp) {
                                ITfComposition *pNewComp = nullptr;
                                m_hrStartComp = pCtxComp->StartComposition(ec, pCompStartAnchor, m_pCompositionSink, &pNewComp);
                                pCtxComp->Release();
                                if (SUCCEEDED(m_hrStartComp) && pNewComp) {
                                    if (*m_ppComposition) {
                                        (*m_ppComposition)->Release();
                                    }
                                    *m_ppComposition = pNewComp;
                                    if (m_ppCompositionContext) {
                                        if (*m_ppCompositionContext) {
                                            (*m_ppCompositionContext)->Release();
                                        }
                                        *m_ppCompositionContext = m_pContext;
                                        m_pContext->AddRef();
                                    }
                                } else if (pNewComp) {
                                    pNewComp->Release();
                                }
                            }
                        }
                    }
                } else {
                    (*m_ppComposition)->ShiftEnd(ec, pRange);
                    if (pCompStartAnchor) {
                        (*m_ppComposition)->ShiftStart(ec, pCompStartAnchor);
                        (*m_ppComposition)->ShiftEnd(ec, pRange);
                    }
                    ITfRange *pUpdatedCompRange = nullptr;
                    if (SUCCEEDED((*m_ppComposition)->GetRange(&pUpdatedCompRange)) && pUpdatedCompRange) {
                        BOOL fUpdatedEmpty = TRUE;
                        pUpdatedCompRange->IsEmpty(ec, &fUpdatedEmpty);
                        pUpdatedCompRange->Release();
                        if (fUpdatedEmpty) {
                            SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
                        }
                    }
                }
                if (*m_ppComposition != nullptr && m_displayAttrAtom != TF_INVALID_GUIDATOM) {
                    m_hrDisplayAttr = ApplyCompositionDisplayAttribute(m_pContext, ec, *m_ppComposition, m_displayAttrAtom);
                    m_displayAttrApplied = SUCCEEDED(m_hrDisplayAttr);
                }
            } else {
                if (*m_ppComposition != nullptr) {
                    (*m_ppComposition)->ShiftEnd(ec, pRange);
                    if (pCompStartAnchor) {
                        (*m_ppComposition)->ShiftStart(ec, pCompStartAnchor);
                        (*m_ppComposition)->ShiftEnd(ec, pRange);
                    }
                    SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
                }
            }
        }
    } else {
        SafeEndAndClearComposition(m_pContext, ec, m_ppComposition, m_ppCompositionContext);
    }

    if (pCompStartAnchor) {
        pCompStartAnchor->Release();
    }
    pRange->Release();
    return S_OK;
    } catch (...) {
        SafeReleaseStaleComposition(m_ppComposition, m_ppCompositionContext);
        m_hrSetText = E_FAIL;
        return E_FAIL;
    }
}

CInputScopeProbeSession::CInputScopeProbeSession(
    ITfContext *pContext,
    const bool *pOwnerActive
) : m_pContext(pContext),
    m_pOwnerActive(pOwnerActive) {
    DllAddRef();
    if (m_pContext) {
        m_pContext->AddRef();
    }
}

CInputScopeProbeSession::~CInputScopeProbeSession() {
    if (m_pContext) {
        m_pContext->Release();
        m_pContext = nullptr;
    }
    DllRelease();
}

STDMETHODIMP CInputScopeProbeSession::QueryInterface(REFIID riid, void **ppvObj) {
    if (!ppvObj) return E_POINTER;
    *ppvObj = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
        *ppvObj = static_cast<ITfEditSession *>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CInputScopeProbeSession::AddRef() {
    return static_cast<ULONG>(m_cRef.fetch_add(1, std::memory_order_relaxed) + 1);
}

STDMETHODIMP_(ULONG) CInputScopeProbeSession::Release() {
    LONG ref = m_cRef.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (ref == 0) {
        delete this;
    }
    return static_cast<ULONG>(ref);
}

STDMETHODIMP CInputScopeProbeSession::DoEditSession(TfEditCookie ec) {
    if (!m_pContext || (m_pOwnerActive && !*m_pOwnerActive)) {
        return S_OK;
    }
    try {
        m_executed = true;
        TF_SELECTION tfSel{};
        ULONG cFetched = 0;
        if (FAILED(m_pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &tfSel, &cFetched)) ||
            cFetched == 0 ||
            !tfSel.range) {
            return S_OK;
        }
        bool sensitive = false;
        IsUrlOrSearchInputScope(m_pContext, ec, tfSel.range, nullptr, &sensitive);
        m_isSensitiveScope = sensitive;
        tfSel.range->Release();
        return S_OK;
    } catch (...) {
        m_isSensitiveScope = false;
        return S_OK;
    }
}
