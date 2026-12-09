/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#include <stdint.h>
#include <stddef.h>

namespace vielotus_win {

enum class InputMethod : int32_t {
    Telex = 0,
    VNI = 1
};

enum class TypingLanguage : int32_t {
    Vietnamese = 0,
    English = 1,
    Spanish = 2,
    Portuguese = 3,
    French = 4,
    German = 5,
    Indonesian = 6,
    Italian = 7
};

enum class ClipboardCharsetMode : int32_t {
    AutoNormalize = 0,
    Tcvn3ToUnicode = 1,
    VniWindowsToUnicode = 2,
    StripDiacritics = 3,
    Uppercase = 4,
    Lowercase = 5,
    TitleCase = 6,
    UnicodeToTcvn3 = 7,
    UnicodeToVniWindows = 8
};

enum class Action : int32_t {
    PassThrough = 0,
    Consumed = 1,
    Replace = 2,
    Commit = 3,
    Reset = 4
};

class WindowsNativeEngine {
public:
    static constexpr int kMaxWordTokens = 64;
    static constexpr int kMaxUtf8Bytes = 256;

    WindowsNativeEngine();

    void reset();
    void clearWordState();

    void setInputMethod(InputMethod method);
    InputMethod getInputMethod() const { return m_inputMethod; }

    void setSmartBilingual(bool enabled) { m_smartBilingual = enabled; }
    bool getSmartBilingual() const { return m_smartBilingual; }

    void setModernOrthography(bool enabled) { m_modernOrthography = enabled; }
    bool getModernOrthography() const { return m_modernOrthography; }

    void setGrammarProfile(int32_t profile) { m_grammarProfile = (profile == 0) ? 0 : 1; }
    int32_t getGrammarProfile() const { return m_grammarProfile; }

    void setQuickTelex(bool enabled) { m_quickTelex = enabled; }
    bool getQuickTelex() const { return m_quickTelex; }

    void setExtendedTelexW(bool enabled) { m_extendedTelexW = enabled; }
    bool getExtendedTelexW() const { return m_extendedTelexW; }

    void setRelaxedCoda(bool enabled) { m_relaxedCoda = enabled; }
    bool getRelaxedCoda() const { return m_relaxedCoda; }

    void setMacroEnabled(bool enabled) { m_macroEnabled = enabled; }
    bool getMacroEnabled() const { return m_macroEnabled; }

    static bool loadMacrosJson(const char *jsonUtf8);
    static void resetDefaultMacros();

    int32_t feedChar(uint32_t codepoint);
    int32_t feedBackspace();
    int32_t commitWord();
    void syncSurroundingContext(const char *beforeContextUtf8);
    bool tryRehydrateAndFeed(const wchar_t *precedingWord, int wordLen, uint32_t codepoint);

    int32_t getLastBackspaces() const { return m_lastBackspaces; }
    const char *getLastTextUtf8() const { return m_lastTextUtf8; }
    int32_t getLastCommitDiffBackspaces() const { return m_lastCommitDiffBackspaces; }
    const char *getLastCommitDiffTextUtf8() const { return m_lastCommitDiffTextUtf8; }
    bool isComposing() const { return m_composingFlag; }
    bool hasActiveWord() const { return m_activeWordFlag; }
    bool willRestoreOnTelexDigit() const;

    void setTypingLanguage(TypingLanguage language);
    TypingLanguage getTypingLanguage() const;

    void setLatinAutoAccent(bool enabled);
    bool getLatinAutoAccent() const;

    bool hasLatinPendingUndo() const;
    bool willLatinBoundaryReplace(uint32_t codepoint) const;

    static uint32_t supportedClipboardModes(TypingLanguage language);
    static bool convertClipboardUtf8(
        const char *inputUtf8,
        ClipboardCharsetMode mode,
        TypingLanguage language,
        char *outUtf8,
        int32_t maxOut,
        int32_t *outLen = nullptr
    );

private:
    InputMethod m_inputMethod{InputMethod::Telex};
    bool m_smartBilingual{true};
    bool m_modernOrthography{true};
    int32_t m_grammarProfile{1};
    bool m_quickTelex{false};
    bool m_extendedTelexW{false};
    bool m_relaxedCoda{false};
    bool m_macroEnabled{false};
    TypingLanguage m_typingLanguage{TypingLanguage::Vietnamese};
    bool m_latinAutoAccent{true};

    bool m_composingFlag{false};
    bool m_activeWordFlag{false};
    int32_t m_lastBackspaces{0};
    char m_lastTextUtf8[kMaxUtf8Bytes]{};
    int32_t m_lastCommitDiffBackspaces{0};
    char m_lastCommitDiffTextUtf8[kMaxUtf8Bytes]{};
    alignas(8) uint8_t m_opaqueState[6656]{};
};

} // namespace vielotus_win
