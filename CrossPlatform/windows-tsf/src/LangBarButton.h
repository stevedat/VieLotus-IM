/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include "Globals.h"
#include "TsfGameGuardLogic.h"

class CVieLotusTIP;

class CLangBarItemButton : public ITfLangBarItemButton,
                           public ITfSource {
public:
    explicit CLangBarItemButton(
        CVieLotusTIP *pOwner,
        uint32_t initialTypingLanguage,
        uint32_t initialEnabledMask,
        bool initialVni,
        bool initialSmartBilingual,
        bool initialLatinAutoAccent,
        bool initialBypassed,
        uint32_t initialToggleHotkeyMode = 0u
    );
    virtual ~CLangBarItemButton();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfLangBarItem
    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO *pInfo) override;
    STDMETHODIMP GetStatus(DWORD *pdwStatus) override;
    STDMETHODIMP Show(BOOL fShow) override;
    STDMETHODIMP GetTooltipString(BSTR *pbstrToolTip) override;

    // ITfLangBarItemButton
    STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT *prcArea) override;
    STDMETHODIMP InitMenu(ITfMenu *pMenu) override;
    STDMETHODIMP OnMenuSelect(UINT wID) override;
    STDMETHODIMP GetIcon(HICON *phIcon) override;
    STDMETHODIMP GetText(BSTR *pbstrText) override;

    // ITfSource
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) override;
    STDMETHODIMP UnadviseSink(DWORD dwCookie) override;

    void DetachOwner();
    void UpdateState(
        uint32_t typingLanguage,
        uint32_t enabledMask,
        bool isVni,
        bool smartBilingual,
        bool latinAutoAccent,
        bool isBypassed,
        uint32_t toggleHotkeyMode = 0u,
        bool forceNotify = false,
        bool notifySink = true
    );

private:
    static constexpr DWORD kSinkCookie = 0x564C4249u; // 'VLBI'

    std::atomic<LONG> m_cRef{1};
    CVieLotusTIP *m_pOwner{nullptr};
    ITfLangBarItemSink *m_pSink{nullptr};
    DWORD m_status{0};
    uint32_t m_typingLanguage{0};
    uint32_t m_enabledLanguagesMask{0x03u};
    uint32_t m_toggleHotkeyMode{0};
    bool m_isVietnamese{true};
    bool m_isVni{false};
    bool m_smartBilingual{false};
    bool m_latinAutoAccent{true};
    bool m_isBypassed{false};
};
