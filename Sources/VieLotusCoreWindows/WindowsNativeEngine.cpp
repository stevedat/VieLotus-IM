// =============================================================================
// VieLotusIM (Sen Việt) — Cross-Platform Native C++20 Input Method Engine
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
//
// Canonical C++20 maintenance source for Linux (libvielotus0 / IBus / Fcitx5)
// and Windows (Text Services Framework). Lexicon hash tables are generated
// deterministically from UTF-8 (Unicode NFC) wordlists in `./lexicon/*.txt`
// via `python3 Sources/VieLotusCoreWindows/scripts/generate_lexicon_hashes.py`.
// =============================================================================

#include "WindowsNativeEngine.h"
#include <cstring>
#include <cwchar>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace vielotus_win {

namespace {

constexpr int kMaxWordTokens = WindowsNativeEngine::kMaxWordTokens;
constexpr int kMaxUtf8Bytes = WindowsNativeEngine::kMaxUtf8Bytes;

// Precomposed Unicode NFC Vietnamese vowel tables:
// Rows (12): a, ă, â, e, ê, i, o, ô, ơ, u, ư, y
// Columns (6): 0=ngang, 1=sắc, 2=huyền, 3=hỏi, 4=ngã, 5=nặng
constexpr wchar_t kLowerVowelTable[12][6] = {
    { 0x0061, 0x00E1, 0x00E0, 0x1EA3, 0x00E3, 0x1EA1 },
    { 0x0103, 0x1EAF, 0x1EB1, 0x1EB3, 0x1EB5, 0x1EB7 },
    { 0x00E2, 0x1EA5, 0x1EA7, 0x1EA9, 0x1EAB, 0x1EAD },
    { 0x0065, 0x00E9, 0x00E8, 0x1EBB, 0x1EBD, 0x1EB9 },
    { 0x00EA, 0x1EBF, 0x1EC1, 0x1EC3, 0x1EC5, 0x1EC7 },
    { 0x0069, 0x00ED, 0x00EC, 0x1EC9, 0x0129, 0x1ECB },
    { 0x006F, 0x00F3, 0x00F2, 0x1ECF, 0x00F5, 0x1ECD },
    { 0x00F4, 0x1ED1, 0x1ED3, 0x1ED5, 0x1ED7, 0x1ED9 },
    { 0x01A1, 0x1EDB, 0x1EDD, 0x1EDF, 0x1EE1, 0x1EE3 },
    { 0x0075, 0x00FA, 0x00F9, 0x1EE7, 0x0169, 0x1EE5 },
    { 0x01B0, 0x1EE9, 0x1EEB, 0x1EED, 0x1EEF, 0x1EF1 },
    { 0x0079, 0x00FD, 0x1EF3, 0x1EF7, 0x1EF9, 0x1EF5 }
};

constexpr wchar_t kUpperVowelTable[12][6] = {
    { 0x0041, 0x00C1, 0x00C0, 0x1EA2, 0x00C3, 0x1EA0 },
    { 0x0102, 0x1EAE, 0x1EB0, 0x1EB2, 0x1EB4, 0x1EB6 },
    { 0x00C2, 0x1EA4, 0x1EA6, 0x1EA8, 0x1EAA, 0x1EAC },
    { 0x0045, 0x00C9, 0x00C8, 0x1EBA, 0x1EBC, 0x1EB8 },
    { 0x00CA, 0x1EBE, 0x1EC0, 0x1EC2, 0x1EC4, 0x1EC6 },
    { 0x0049, 0x00CD, 0x00CC, 0x1EC8, 0x0128, 0x1ECA },
    { 0x004F, 0x00D3, 0x00D2, 0x1ECE, 0x00D5, 0x1ECC },
    { 0x00D4, 0x1ED0, 0x1ED2, 0x1ED4, 0x1ED6, 0x1ED8 },
    { 0x01A0, 0x1EDA, 0x1EDC, 0x1EDE, 0x1EE0, 0x1EE2 },
    { 0x0055, 0x00DA, 0x00D9, 0x1EE6, 0x0168, 0x1EE4 },
    { 0x01AF, 0x1EE8, 0x1EEA, 0x1EEC, 0x1EEE, 0x1EF0 },
    { 0x0059, 0x00DD, 0x1EF2, 0x1EF6, 0x1EF8, 0x1EF4 }
};

constexpr uint64_t fnv1aHash(const wchar_t *s, int len) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (int i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(s[i]);
        h *= 0x100000001b3ULL;
    }
    return h;
}

template <size_t N>
bool hasSortedHash(const uint64_t (&arr)[N], uint64_t target) {
    size_t lo = 0, hi = N;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (arr[mid] == target) return true;
        if (arr[mid] < target) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

#include <VieLotusLexicon/WindowsNativeLexiconGenerated.inc>

bool isAsciiAlpha(uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

bool isAsciiDigit(uint32_t cp) {
    return (cp >= '0' && cp <= '9');
}

wchar_t toLowerAscii(wchar_t ch) {
    if (ch >= L'A' && ch <= L'Z') {
        return ch + (L'a' - L'A');
    }
    return ch;
}

wchar_t toLowerVietnamese(wchar_t ch) {
    const uint32_t cp = static_cast<uint32_t>(ch);
    if (cp >= 0x41 && cp <= 0x5A) return static_cast<wchar_t>(cp + 0x20);
    if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7) return static_cast<wchar_t>(cp + 0x20);
    if (cp == 0x0102 || cp == 0x0110 || cp == 0x0128 || cp == 0x0168 || cp == 0x01A0 || cp == 0x01AF) {
        return static_cast<wchar_t>(cp + 1);
    }
    if (cp >= 0x1EA0 && cp <= 0x1EF8 && ((cp & 1u) == 0u)) {
        return static_cast<wchar_t>(cp + 1);
    }
    return ch;
}

bool hasDoubleO(const wchar_t *s, int len) {
    for (int i = 0; i + 1 < len; ++i) {
        if (s[i] == L'o' && s[i + 1] == L'o') return true;
    }
    return false;
}

bool isValidInitialOnset(const wchar_t *init, int initLen, bool hasStrokeD) {
    if (hasStrokeD) {
        return (initLen == 1 && init[0] == L'd');
    }
    return hasSortedHash(kValidInitialOnsets, fnv1aHash(init, initLen));
}

bool isValidFinalCoda(const wchar_t *coda, int codaLen) {
    return hasSortedHash(kValidFinalCodas, fnv1aHash(coda, codaLen));
}

bool isStopCoda(const wchar_t *coda, int codaLen) {
    return hasSortedHash(kStopCodas, fnv1aHash(coda, codaLen));
}

bool isValidDoubleOCoda(const wchar_t *coda, int codaLen) {
    return hasSortedHash(kDoubleOCodas, fnv1aHash(coda, codaLen));
}

// ============================================================================
// Pure Vietnamese Phonetic Syllable Kernel (zero bilingual / English heuristics)
// Mirrors Sources/VieLotusCore/VietnameseSyllableKernel.swift.
// ============================================================================
namespace vielotus_vn_kernel {

inline bool hasExplicitUHornBeforeO(const wchar_t *rawWord, int rawLen, bool isVni) {
    const wchar_t hornKey = isVni ? L'7' : L'w';
    bool seenU = false;
    bool seenHornAfterU = false;
    for (int i = 0; i < rawLen; ++i) {
        wchar_t c = rawWord[i];
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
        if (c == L'u') {
            seenU = true;
        } else if (c == hornKey && seenU) {
            seenHornAfterU = true;
        } else if (c == L'o') {
            return seenHornAfterU;
        }
    }
    return false;
}

/// Onsets whose codaless, glideless open syllable with horn is spelled `uơ` rather than `ươ`
/// (`uở`, `huơ`, `khuơ`, `thuở`). Labialized `qu-` is already split into onset by `findVowelCluster`.
inline bool shouldUseOpenUnhornedUO(const wchar_t *onsetLower, int onsetLen, bool hasStrokeD) {
    if (hasStrokeD) return false;
    if (onsetLen == 0) return true;
    if (onsetLen == 1 && onsetLower[0] == L'h') return true;
    if (onsetLen == 2 && onsetLower[0] == L'k' && onsetLower[1] == L'h') return true;
    if (onsetLen == 2 && onsetLower[0] == L't' && onsetLower[1] == L'h') return true;
    return false;
}

/// Valid deferred Telex circumflex across a single open falling offglide:
/// `au+a -> âu`, `ay+a -> ây`, `eu+e -> êu` (incl. `iêu`/`yêu`), `oi+o -> ôi` (incl. `uôi`).
/// Rejects `oa+o` (`khoao`, `ngoao`) and `oe+o` (`khoeo`, `ngoeo`).
inline bool isValidDeferredOffglideCircumflex(wchar_t modifierLower, wchar_t midLower, wchar_t lastLower) {
    if (midLower != modifierLower) return false;
    if (modifierLower == L'a') return lastLower == L'u' || lastLower == L'y';
    if (modifierLower == L'e') return lastLower == L'u';
    if (modifierLower == L'o') return lastLower == L'i';
    return false;
}

/// Diphthongs whose second vowel legitimately accepts a late Telex circumflex typed right after an
/// inline tone key (`chuaran -> chuẩn`, `biesen -> biếng`, `buofong -> buồng`, `chuyesen -> chuyến`, `huese -> huế`).
inline bool isOpenDiphthongLateCircumflexEligible(wchar_t prevBase, wchar_t curBase, int curShape, wchar_t lowerCh) {
    if (curShape != 0 || curBase != lowerCh) return false;
    if (lowerCh == L'a') return prevBase == L'u';
    if (lowerCh == L'e') return prevBase == L'i' || prevBase == L'y' || prevBase == L'u';
    if (lowerCh == L'o') return prevBase == L'u';
    return false;
}

/// Returns true when extending a plain-`e` stem ending in `n` or `c` with `h` (`đenh`, `đech`),
/// so post-coda overflow lock waits for deferred Telex `e` (`ddenhe -> đênh`, `ddeches -> đếch`).
inline bool isPendingPalatalCodaForPlainE(
    int vStart, int vEnd, wchar_t vowelBase, int vowelShape, wchar_t prevCodaBase, wchar_t incomingLower) {
    return incomingLower == L'h' &&
           vStart >= 0 && vStart == vEnd &&
           vowelBase == L'e' && vowelShape == 0 &&
           (prevCodaBase == L'n' || prevCodaBase == L'c');
}

/// Checked syllables (`-c`, `-ch`, `-p`, `-t`) admit only level (0), acute/sắc (1), or dot/nặng (5) tones.
inline bool isLegalToneForStopCoda(bool isStop, int targetTone) {
    return !isStop || targetTone == 0 || targetTone == 1 || targetTone == 5;
}

/// Returns true when labialized `qu-` has mistakenly acquired horn on `u` before `o` (`quswo`, `quwso`, `quwos`),
/// so horn shifts strictly onto `o` (`quớ`) instead of rendering invalid `qướ`.
inline bool isQuHornedUBeforeO(int tokenLen, wchar_t c0, wchar_t c1, int s1, wchar_t c2) {
    return tokenLen >= 3 && c0 == L'q' && c1 == L'u' && s1 == 2 && c2 == L'o';
}

} // namespace vielotus_vn_kernel

bool isUnconditionalEnglishWord(const wchar_t *rawLower, int rawLen) {
    if (rawLen <= 0) return false;
    return hasSortedHash(kUnconditionalEnglishWords, fnv1aHash(rawLower, rawLen));
}

bool isContextEnglishCollisionWord(const wchar_t *rawLower, int rawLen) {
    if (rawLen <= 0) return false;
    return hasSortedHash(kContextEnglishCollisionWords, fnv1aHash(rawLower, rawLen));
}

bool isMathFunctionAnchor(const wchar_t *word, int len) {
    static const wchar_t *const anchors[] = {
        L"sin", L"cos", L"tan", L"cot", L"sine", L"cosine", L"tangent", L"trig", L"trigonometry"
    };
    for (const auto *anchor : anchors) {
        if (static_cast<int>(std::wcslen(anchor)) == len && std::wmemcmp(word, anchor, len) == 0) return true;
    }
    return false;
}

bool isWideWordInList(const wchar_t *word, int len, const wchar_t *const *list, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        const wchar_t *item = list[i];
        int j = 0;
        while (j < len && item[j] != L'\0' && word[j] == item[j]) ++j;
        if (j == len && item[j] == L'\0') return true;
    }
    return false;
}

bool shouldRestoreRawBeforeTelexDigit(const wchar_t *rawLower, int rawLen) {
    if (rawLen < 2) return false;
    static const wchar_t *const kProtectedVn[] = { L"been", L"teen", L"moon" };
    if (isWideWordInList(rawLower, rawLen, kProtectedVn, sizeof(kProtectedVn) / sizeof(kProtectedVn[0]))) {
        return false;
    }
    if (rawLen == 2) {
        static const wchar_t *const kShortTech[] = {
            L"ar", L"as", L"ax", L"er", L"es", L"ex", L"if", L"ir", L"is", L"ix", L"of", L"or", L"os", L"ur", L"us"
        };
        return isWideWordInList(rawLower, rawLen, kShortTech, sizeof(kShortTech) / sizeof(kShortTech[0]));
    }
    return isContextEnglishCollisionWord(rawLower, rawLen) ||
           isUnconditionalEnglishWord(rawLower, rawLen);
}

bool isApostropheContractionStem(const wchar_t *rawLower, int rawLen) {
    if (rawLen < 3 || rawLen > 7) return false;
    static const wchar_t *const kStems[] = {
        L"hasn", L"haven", L"hadn", L"isn", L"aren", L"wasn", L"weren",
        L"don", L"doesn", L"didn", L"won", L"wouldn", L"couldn", L"shouldn",
        L"mustn", L"mightn", L"needn", L"shan", L"ain",
        L"there", L"here", L"where"
    };
    return isWideWordInList(rawLower, rawLen, kStems, sizeof(kStems) / sizeof(kStems[0]));
}

bool isBeenDirectAuxiliary(const wchar_t *word, int len) {
    static const wchar_t *const kAux[] = {
        L"have", L"has", L"had", L"having", L"haven't", L"hasn't", L"hadn't"
    };
    return isWideWordInList(word, len, kAux, sizeof(kAux) / sizeof(kAux[0]));
}

bool isBeenContractionSubject(const wchar_t *word, int len) {
    static const wchar_t *const kSubjects[] = {
        L"i", L"you", L"he", L"she", L"it", L"we", L"they",
        L"that", L"there", L"here", L"what", L"who", L"where", L"how",
        L"everyone", L"everybody", L"someone", L"somebody", L"anyone", L"anybody",
        L"nobody", L"nothing", L"everything", L"something",
        L"could", L"would", L"should", L"might", L"must", L"may"
    };
    return isWideWordInList(word, len, kSubjects, sizeof(kSubjects) / sizeof(kSubjects[0]));
}

bool isBeenDirectParticipleAdverb(const wchar_t *word, int len) {
    static const wchar_t *const kAdverbs[] = {
        L"never", L"always", L"already", L"just", L"not", L"ever", L"still", L"also",
        L"even", L"really", L"actually", L"recently", L"lately", L"previously",
        L"definitely", L"certainly", L"probably", L"finally", L"hardly", L"barely",
        L"rarely", L"seldom", L"often", L"usually"
    };
    return isWideWordInList(word, len, kAdverbs, sizeof(kAdverbs) / sizeof(kAdverbs[0]));
}

bool isBeenClauseIntervenerAdverb(const wchar_t *word, int len) {
    if (isBeenDirectParticipleAdverb(word, len)) return true;
    static const wchar_t *const kExtra[] = {
        L"only", L"long", L"truly", L"possibly", L"nearly", L"almost", L"scarcely",
        L"frequently", L"normally", L"generally", L"commonly", L"widely", L"mostly",
        L"mainly", L"largely", L"partly", L"partially", L"completely", L"totally",
        L"fully", L"entirely", L"thoroughly", L"carefully", L"strictly", L"officially",
        L"publicly", L"privately", L"successfully", L"repeatedly", L"constantly",
        L"continuously", L"consistently", L"gradually", L"temporarily", L"permanently",
        L"initially", L"formerly", L"originally", L"so", L"too", L"well", L"all", L"both"
    };
    if (isWideWordInList(word, len, kExtra, sizeof(kExtra) / sizeof(kExtra[0]))) return true;
    return len >= 5 && word[len - 2] == L'l' && word[len - 1] == L'y';
}

bool isBeenInvertedQuestionPronoun(const wchar_t *word, int len) {
    static const wchar_t *const kPronouns[] = {
        L"i", L"you", L"he", L"she", L"it", L"we", L"they", L"there", L"this", L"that",
        L"these", L"those", L"all", L"both", L"everyone", L"everybody", L"someone",
        L"somebody", L"anyone", L"anybody", L"nobody", L"nothing", L"something", L"everything"
    };
    return isWideWordInList(word, len, kPronouns, sizeof(kPronouns) / sizeof(kPronouns[0]));
}

bool isBeenInvertedQuestionDeterminer(const wchar_t *word, int len) {
    static const wchar_t *const kDets[] = {
        L"the", L"this", L"that", L"these", L"those", L"my", L"your", L"his", L"her", L"its", L"our", L"their", L"any", L"no"
    };
    return isWideWordInList(word, len, kDets, sizeof(kDets) / sizeof(kDets[0]));
}

bool isBeenInversionLeadWord(const wchar_t *word, int len) {
    static const wchar_t *const kLeads[] = {
        L"what", L"where", L"when", L"why", L"how", L"who", L"whom", L"which",
        L"so", L"nor", L"neither", L"never", L"seldom", L"rarely", L"only", L"not"
    };
    return isWideWordInList(word, len, kLeads, sizeof(kLeads) / sizeof(kLeads[0]));
}

bool isEnglishSubjectBeforeHave(const wchar_t *word, int len) {
    if (len <= 0 || isBeenInversionLeadWord(word, len)) return false;
    static const wchar_t *const kSubj[] = {
        L"i", L"you", L"he", L"she", L"it", L"we", L"they", L"this", L"that", L"these", L"those"
    };
    return isWideWordInList(word, len, kSubj, sizeof(kSubj) / sizeof(kSubj[0]));
}

bool isNeutralLoanwordContextToken(const wchar_t *rawLower, int rawLen) {
    static const wchar_t *const kLoanwords[] = {
        L"app", L"check", L"email", L"ok", L"wifi"
    };
    return isWideWordInList(rawLower, rawLen, kLoanwords, sizeof(kLoanwords) / sizeof(kLoanwords[0]));
}

bool isEnglishContextAnchor(const wchar_t *rawLower, int rawLen) {
    if (rawLen <= 0) return false;
    if (rawLen == 1 && (rawLower[0] == L'a' || rawLower[0] == L'i')) return true;
    if (rawLen == 2 && rawLower[0] == L'a' && rawLower[1] == L'n') return true;
    return hasSortedHash(kEnglishContextAnchors, fnv1aHash(rawLower, rawLen));
}

bool isSyntheticInflectionTrapWord(const wchar_t *rawLower, int rawLen) {
    if (rawLen < 3 || rawLen > 6) return false;
    static const wchar_t *const kTraps[] = {
        L"beest", L"deest", L"heer", L"heest", L"hoest", L"leer", L"leest",
        L"loest", L"meest", L"neer", L"neest", L"oer", L"queest", L"reer",
        L"reest", L"seer", L"teest", L"theer", L"theest", L"toer", L"toest",
        L"vees", L"veest"
    };
    for (const wchar_t *w : kTraps) {
        int i = 0;
        while (i < rawLen && w[i] != L'\0' && rawLower[i] == w[i]) ++i;
        if (i == rawLen && w[i] == L'\0') return true;
    }
    return false;
}

bool isSexLoanwordPrecedingHead(const wchar_t *w, int len) {
    if (len <= 0) return false;
    return hasSortedHash(kSexLoanwordPrecedingHeads, fnv1aHash(w, len));
}

bool isVietnameseContextReset(const wchar_t *w, int len) {
    if (len <= 0) return false;
    return hasSortedHash(kVietnameseContextResets, fnv1aHash(w, len));
}

bool isTurnPhrasalFollower(const wchar_t *w, int len) {
    if (len <= 0) return false;
    return hasSortedHash(kTurnPhrasalFollowers, fnv1aHash(w, len));
}

bool isSexEnglishFollower(const wchar_t *w, int len) {
    if (len <= 0) return false;
    return hasSortedHash(kSexEnglishFollowers, fnv1aHash(w, len));
}

bool isExtendedEnglishEscapeWord(const wchar_t *rawLower, int rawLen) {
    if (rawLen <= 0) return false;
    return hasSortedHash(kExtendedEnglishEscapeWords, fnv1aHash(rawLower, rawLen));
}

bool isExcludedTripleOrWwwEscape(const wchar_t *rawLower, int rawLen) {
    if (rawLen == 3 &&
        ((rawLower[0] == L'a' && rawLower[1] == L'a' && rawLower[2] == L'a') ||
         (rawLower[0] == L'o' && rawLower[1] == L'o' && rawLower[2] == L'o'))) {
        return true;
    }
    if (rawLen == 4 && rawLower[0] == L'i' && rawLower[1] == L'e' && rawLower[2] == L'e' && rawLower[3] == L'e') {
        return true;
    }
    if (rawLen >= 3 && rawLower[0] == L'w' && rawLower[1] == L'w' && rawLower[2] == L'w') {
        return true;
    }
    return false;
}

bool isDefaultNoContextShortEnglishWord(const wchar_t *rawLower, int rawLen) {
    if (rawLen == 2) {
        return (rawLower[0] == L'o' && rawLower[1] == L'f') || // of
               (rawLower[0] == L'i' && rawLower[1] == L's') || // is
               (rawLower[0] == L'o' && rawLower[1] == L'r') || // or
               (rawLower[0] == L'a' && rawLower[1] == L's') || // as
               (rawLower[0] == L'i' && rawLower[1] == L'f') || // if
               (rawLower[0] == L'u' && rawLower[1] == L's');   // us
    }
    if (rawLen == 3) {
        return (rawLower[0] == L'o' && rawLower[1] == L'f' && rawLower[2] == L'f');   // off
    }
    if (rawLen == 4) {
        return (rawLower[0] == L'a' && rawLower[1] == L'j' && rawLower[2] == L'a' && rawLower[3] == L'x'); // ajax
    }
    return false;
}

bool prefersEnglishByOrthographicCase(
    const wchar_t *rawWord,
    const wchar_t *rawLower,
    int rawLen,
    int tone,
    bool isEscape,
    bool blockAllCapsIstOstUst = false
) {
    if (rawLen < 2) return false;
    bool allCaps = true;
    bool seenLower = false;
    bool hasInternalUpperAfterLower = false;
    for (int i = 0; i < rawLen; ++i) {
        const bool isUpper = (rawWord[i] >= L'A' && rawWord[i] <= L'Z');
        const bool isLower = (rawWord[i] >= L'a' && rawWord[i] <= L'z');
        if (!isUpper) allCaps = false;
        if (isLower) seenLower = true;
        if (seenLower && isUpper) hasInternalUpperAfterLower = true;
    }
    if (!isEscape && hasInternalUpperAfterLower) {
        if (isContextEnglishCollisionWord(rawLower, rawLen) ||
            isUnconditionalEnglishWord(rawLower, rawLen) ||
            (rawLen >= 3 && rawLower[rawLen - 2] == L'o' && rawLower[rawLen - 1] == L's') ||
            (rawLen == 4 && rawLower[1] == L'a' && rawLower[2] == L'a' && rawWord[3] == L'S')) {
            return true;
        }
    }
    if (!allCaps || tone == 0) return false;
    if (rawLen == 2) {
        return (rawLower[0] == L'o' && rawLower[1] == L's') || // OS
               (rawLower[0] == L'i' && rawLower[1] == L'r') || // IR
               (rawLower[0] == L'i' && rawLower[1] == L'x');   // IX
    }
    if (rawLen == 3) {
        return (rawLower[0] == L'e' && rawLower[1] == L's' && rawLower[2] == L't'); // EST
    }
    if (!blockAllCapsIstOstUst && (rawLen == 4 || rawLen == 5) &&
        !(rawLower[0] == L'd' && rawLower[1] == L'd')) {
        const wchar_t c0 = rawLower[rawLen - 3];
        const wchar_t c1 = rawLower[rawLen - 2];
        const wchar_t c2 = rawLower[rawLen - 1];
        if ((c0 == L'i' || c0 == L'o' || c0 == L'u') && c1 == L's' && c2 == L't') {
            return true;
        }
    }
    return false;
}

bool isLeadingSlashCommandOrPathToken(const wchar_t *rawLower, int rawLen) {
    if (rawLen < 2 || rawLen > 16) return false;
    static const wchar_t *const kSlashTokens[] = {
        L"add", L"agents", L"api", L"app", L"apps", L"ar", L"as", L"aw", L"awk", L"aws",
        L"bash", L"bin", L"boost", L"boot", L"browser", L"bug", L"build",
        L"cast", L"cash", L"clear", L"compact", L"config", L"core", L"cost",
        L"dash", L"dev", L"diff", L"dist", L"doc", L"docs", L"doctor",
        L"env", L"es", L"etc", L"ex", L"exit",
        L"fast", L"git", L"goal", L"hash", L"help", L"home", L"host",
        L"if", L"image", L"info", L"init", L"ir", L"is", L"ix",
        L"last", L"learn", L"lib", L"list", L"log", L"login", L"logout", L"logs", L"loop",
        L"mask", L"mcp", L"memory", L"mnt", L"model", L"models", L"more",
        L"new", L"of", L"opt", L"or", L"os", L"out",
        L"permissions", L"pkg", L"plan", L"port", L"post", L"pr", L"proc",
        L"quit", L"raw", L"reset", L"review", L"room", L"root", L"run",
        L"sbin", L"schedule", L"search", L"share", L"sort", L"src", L"srv", L"ssh", L"start", L"status", L"stop", L"store", L"sys",
        L"task", L"tasks", L"teamwork", L"terminal", L"test", L"tests", L"tmp", L"tool", L"tools",
        L"ur", L"us", L"user", L"users", L"usr",
        L"var", L"vim", L"voice", L"war", L"was", L"web", L"zoom"
    };
    for (const wchar_t *tok : kSlashTokens) {
        int i = 0;
        while (i < rawLen && tok[i] != L'\0' && rawLower[i] == tok[i]) {
            ++i;
        }
        if (i == rawLen && tok[i] == L'\0') {
            return true;
        }
    }
    return false;
}

uint32_t toLowerCodepointVn(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + ('a' - 'A');
    if (cp == 0x0110) return 0x0111; // Đ -> đ
    for (int r = 0; r < 12; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (cp == static_cast<uint32_t>(kUpperVowelTable[r][c])) {
                return static_cast<uint32_t>(kLowerVowelTable[r][c]);
            }
        }
    }
    return cp;
}

uint32_t toUpperCodepointVn(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return cp - ('a' - 'A');
    if (cp == 0x0111) return 0x0110; // đ -> Đ
    for (int r = 0; r < 12; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (cp == static_cast<uint32_t>(kLowerVowelTable[r][c])) {
                return static_cast<uint32_t>(kUpperVowelTable[r][c]);
            }
        }
    }
    return cp;
}

bool isUpperCodepointVn(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return true;
    if (cp == 0x0110) return true;
    for (int r = 0; r < 12; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (cp == static_cast<uint32_t>(kUpperVowelTable[r][c])) return true;
        }
    }
    return false;
}

bool isLetterCodepointVn(uint32_t cp) {
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) return true;
    if (cp == 0x0110 || cp == 0x0111) return true;
    for (int r = 0; r < 12; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (cp == static_cast<uint32_t>(kLowerVowelTable[r][c]) ||
                cp == static_cast<uint32_t>(kUpperVowelTable[r][c])) {
                return true;
            }
        }
    }
    return false;
}

void appendCodepointUtf8(std::string &out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::vector<uint32_t> decodeUtf8Codepoints(const std::string &s) {
    std::vector<uint32_t> cps;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        if (c < 0x80) {
            cp = c;
            i += 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = ((c & 0x0F) << 12) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3F);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = ((c & 0x07) << 18) |
                 ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 3]) & 0x3F);
            i += 4;
        } else {
            cp = c;
            i += 1;
        }
        cps.push_back(cp);
    }
    return cps;
}

std::string utf8TrimAscii(const std::string &s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

std::string utf8ToLowerVn(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (uint32_t cp : decodeUtf8Codepoints(s)) {
        appendCodepointUtf8(out, toLowerCodepointVn(cp));
    }
    return out;
}

uint32_t toLowerCodepointGlobal(uint32_t cp) {
    const uint32_t vn = toLowerCodepointVn(cp);
    if (vn != cp) return vn;
    if ((cp >= 0x00C0 && cp <= 0x00D6) || (cp >= 0x00D8 && cp <= 0x00DE)) {
        return cp + 0x20u;
    }
    if (cp == 0x0152) return 0x0153; // Œ -> œ
    if (cp == 0x0178) return 0x00FF; // Ÿ -> ÿ
    if (cp >= 0x0100 && cp <= 0x017E && cp != 0x0130 && cp != 0x0138 && cp != 0x0149 && cp != 0x0178) {
        if ((cp <= 0x0136 && (cp & 1u) == 0u) ||
            (cp >= 0x0139 && cp <= 0x0147 && (cp & 1u) == 1u) ||
            (cp >= 0x014A && cp <= 0x0176 && (cp & 1u) == 0u) ||
            (cp >= 0x0179 && cp <= 0x017D && (cp & 1u) == 1u)) {
            return cp + 1u;
        }
    }
    return cp;
}

uint32_t toUpperCodepointGlobal(uint32_t cp) {
    const uint32_t vn = toUpperCodepointVn(cp);
    if (vn != cp) return vn;
    if ((cp >= 0x00E0 && cp <= 0x00F6) || (cp >= 0x00F8 && cp <= 0x00FE)) {
        return cp - 0x20u;
    }
    if (cp == 0x0153) return 0x0152; // œ -> Œ
    if (cp == 0x00FF) return 0x0178; // ÿ -> Ÿ
    if (cp >= 0x0101 && cp <= 0x017E && cp != 0x0131 && cp != 0x0138 && cp != 0x0149) {
        if ((cp <= 0x0137 && (cp & 1u) == 1u) ||
            (cp >= 0x013A && cp <= 0x0148 && (cp & 1u) == 0u) ||
            (cp >= 0x014B && cp <= 0x0177 && (cp & 1u) == 1u) ||
            (cp >= 0x017A && cp <= 0x017E && (cp & 1u) == 0u)) {
            return cp - 1u;
        }
    }
    return cp;
}

bool isUpperCodepointGlobal(uint32_t cp) {
    if (isUpperCodepointVn(cp)) return true;
    return toLowerCodepointGlobal(cp) != cp;
}

bool isLowerCodepointGlobal(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return true;
    if (cp == 0x00DF) return true; // ß
    return toUpperCodepointGlobal(cp) != cp;
}

bool isLetterCodepointGlobal(uint32_t cp) {
    return isLetterCodepointVn(cp) || isUpperCodepointGlobal(cp) || isLowerCodepointGlobal(cp);
}

std::string utf8ToLowerGlobal(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (uint32_t cp : decodeUtf8Codepoints(s)) {
        appendCodepointUtf8(out, toLowerCodepointGlobal(cp));
    }
    return out;
}

std::string utf8ToUpperGlobal(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (uint32_t cp : decodeUtf8Codepoints(s)) {
        appendCodepointUtf8(out, toUpperCodepointGlobal(cp));
    }
    return out;
}

std::string utf8UpperFirstGlobal(const std::string &s) {
    auto cps = decodeUtf8Codepoints(s);
    if (cps.empty()) return s;
    cps[0] = toUpperCodepointGlobal(cps[0]);
    std::string out;
    out.reserve(s.size());
    for (uint32_t cp : cps) {
        appendCodepointUtf8(out, cp);
    }
    return out;
}

bool lookupGlobalLatinPair(int langId, const std::string &rawLowerUtf8, const uint64_t rawHash, std::string &outUtf8) {
    constexpr size_t count = kGlobalLatinAutocorrectCount;
    if constexpr (count == 0) {
        (void)langId;
        (void)rawLowerUtf8;
        (void)rawHash;
        (void)outUtf8;
        return false;
    } else {
        if (langId < 1 || langId > 7 || rawLowerUtf8.empty()) return false;
        const uint8_t targetLang = static_cast<uint8_t>(langId);
        size_t lo = 0;
        size_t hi = count;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2;
            const auto &e = kGlobalLatinAutocorrectPairs[mid];
            if (e.langCode < targetLang || (e.langCode == targetLang && e.rawHash < rawHash)) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        while (lo < count && kGlobalLatinAutocorrectPairs[lo].langCode == targetLang && kGlobalLatinAutocorrectPairs[lo].rawHash == rawHash) {
            if (std::strcmp(kGlobalLatinAutocorrectPairs[lo].rawUtf8, rawLowerUtf8.c_str()) == 0) {
                outUtf8 = kGlobalLatinAutocorrectPairs[lo].replacementUtf8;
                return true;
            }
            ++lo;
        }
        return false;
    }
}

bool isCombiningMark(uint32_t cp) {
    switch (cp) {
    case 0x0300: case 0x0301: case 0x0302: case 0x0303:
    case 0x0306: case 0x0308: case 0x0309: case 0x030A:
    case 0x030C: case 0x031B: case 0x0323: case 0x0327:
    case 0x0335: case 0x0336:
        return true;
    default:
        return false;
    }
}

uint32_t composeBaseAndSingleMark(uint32_t base, uint32_t mark) {
    const bool isUpper = (base >= 'A' && base <= 'Z') ||
                         (base >= 0x00C0 && base <= 0x00DE) ||
                         base == 0x0102 || base == 0x0110 || base == 0x01A0 || base == 0x01AF;
    const uint32_t lo = isUpper ? toLowerCodepointGlobal(base) : base;
    uint32_t resLower = 0;

    if (mark == 0x0335 || mark == 0x0336) {
        if (lo == 'd') resLower = 0x0111; // đ
    } else if (mark == 0x0327) {
        if (lo == 'c') resLower = 0x00E7; // ç
    } else if (mark == 0x030A) {
        if (lo == 'a') resLower = 0x00E5; // å
    } else if (mark == 0x0308) {
        switch (lo) {
        case 'a': resLower = 0x00E4; break; // ä
        case 'e': resLower = 0x00EB; break; // ë
        case 'i': resLower = 0x00EF; break; // ï
        case 'o': resLower = 0x00F6; break; // ö
        case 'u': resLower = 0x00FC; break; // ü
        case 'y': resLower = 0x00FF; break; // ÿ
        default: break;
        }
    } else if (mark == 0x0306) {
        if (lo == 'a') resLower = 0x0103; // ă
    } else if (mark == 0x031B) {
        if (lo == 'o') resLower = 0x01A1; // ơ
        else if (lo == 'u') resLower = 0x01B0; // ư
    } else if (mark == 0x030C) {
        switch (lo) {
        case 'c': resLower = 0x010D; break;
        case 's': resLower = 0x0161; break;
        case 'z': resLower = 0x017E; break;
        default: break;
        }
    } else if (mark == 0x0302) {
        switch (lo) {
        case 'a': resLower = 0x00E2; break; // â
        case 'e': resLower = 0x00EA; break; // ê
        case 'i': resLower = 0x00EE; break; // î
        case 'o': resLower = 0x00F4; break; // ô
        case 'u': resLower = 0x00FB; break; // û
        default: break;
        }
    } else {
        int toneIdx = -1;
        switch (mark) {
        case 0x0300: toneIdx = 2; break; // grave (huyền)
        case 0x0309: toneIdx = 3; break; // hook above (hỏi)
        case 0x0303: toneIdx = 4; break; // tilde (ngã)
        case 0x0301: toneIdx = 1; break; // acute (sắc)
        case 0x0323: toneIdx = 5; break; // dot below (nặng)
        default: break;
        }
        if (toneIdx > 0) {
            for (int r = 0; r < 12; ++r) {
                if (static_cast<uint32_t>(kLowerVowelTable[r][0]) == lo) {
                    resLower = static_cast<uint32_t>(kLowerVowelTable[r][toneIdx]);
                    break;
                }
            }
            if (resLower == 0 && mark == 0x0303 && lo == 'n') {
                resLower = 0x00F1; // ñ
            }
        }
    }
    if (resLower == 0) return 0;
    return isUpper ? toUpperCodepointGlobal(resLower) : resLower;
}

std::string normalizeNfcUtf8(const std::string &input) {
    if (input.empty()) return input;
    const std::vector<uint32_t> cps = decodeUtf8Codepoints(input);
    std::string out;
    out.reserve(input.size());
    size_t i = 0;
    while (i < cps.size()) {
        uint32_t cur = cps[i];
        size_t j = i + 1;
        // Gather contiguous combining marks and fold any canonically equivalent sequence.
        uint32_t marks[4]{};
        int markCount = 0;
        while (j < cps.size() && isCombiningMark(cps[j]) && markCount < 4) {
            marks[markCount++] = cps[j++];
        }
        if (markCount > 0) {
            bool used[4]{};
            // Pass 1: apply structural/shape diacritics (breve, circumflex, horn, stroke, cedilla, umlaut, ring) before tone marks
            bool changed = true;
            while (changed) {
                changed = false;
                for (int pass = 0; pass < 2 && !changed; ++pass) {
                    for (int k = 0; k < markCount; ++k) {
                        if (used[k]) continue;
                        const uint32_t m = marks[k];
                        const bool isTone = (m == 0x0300 || m == 0x0301 || m == 0x0303 || m == 0x0309 || m == 0x0323);
                        if ((pass == 0 && isTone) || (pass == 1 && !isTone)) continue;
                        const uint32_t composed = composeBaseAndSingleMark(cur, m);
                        if (composed != 0) {
                            cur = composed;
                            used[k] = true;
                            changed = true;
                            break;
                        }
                    }
                }
            }
            appendCodepointUtf8(out, cur);
            for (int k = 0; k < markCount; ++k) {
                if (!used[k]) appendCodepointUtf8(out, marks[k]);
            }
            i = j;
        } else {
            appendCodepointUtf8(out, cur);
            ++i;
        }
    }
    return out;
}

uint32_t lookupTcvn3Scalar(uint32_t scalar, bool &outDedicatedUpper, bool &outDedicatedUnaccentedLower) {
    outDedicatedUpper = false;
    outDedicatedUnaccentedLower = false;
    switch (scalar) {
    case 0xA1: outDedicatedUpper = true; return 0x0102; // Ă
    case 0xA2: outDedicatedUpper = true; return 0x00C2; // Â
    case 0xA3: outDedicatedUpper = true; return 0x00CA; // Ê
    case 0xA4: outDedicatedUpper = true; return 0x00D4; // Ô
    case 0xA5: outDedicatedUpper = true; return 0x01A0; // Ơ
    case 0xA6: outDedicatedUpper = true; return 0x01AF; // Ư
    case 0xA7: outDedicatedUpper = true; return 0x0110; // Đ
    case 0xA8: outDedicatedUnaccentedLower = true; return 0x0103; // ă
    case 0xA9: outDedicatedUnaccentedLower = true; return 0x00E2; // â
    case 0xAA: outDedicatedUnaccentedLower = true; return 0x00EA; // ê
    case 0xAB: outDedicatedUnaccentedLower = true; return 0x00F4; // ô
    case 0xAC: outDedicatedUnaccentedLower = true; return 0x01A1; // ơ
    case 0xAD: outDedicatedUnaccentedLower = true; return 0x01B0; // ư
    case 0xAE: outDedicatedUnaccentedLower = true; return 0x0111; // đ
    case 0xB5: return 0x00E0; case 0xB6: return 0x1EA3; case 0xB7: return 0x00E3; case 0xB8: return 0x00E1; case 0xB9: return 0x1EA1;
    case 0xBB: return 0x1EB1; case 0xBC: return 0x1EB3; case 0xBD: return 0x1EB5; case 0xBE: return 0x1EAF; case 0xC6: return 0x1EB7;
    case 0xC7: return 0x1EA7; case 0xC8: return 0x1EA9; case 0xC9: return 0x1EAB; case 0xCA: return 0x1EA5; case 0xCB: return 0x1EAD;
    case 0xCC: return 0x00E8; case 0xCE: return 0x1EBB; case 0xCF: return 0x1EBD; case 0xD0: return 0x00E9; case 0xD1: return 0x1EB9;
    case 0xD2: return 0x1EC1; case 0xD3: return 0x1EC3; case 0xD4: return 0x1EC5; case 0xD5: return 0x1EBF; case 0xD6: return 0x1EC7;
    case 0xD7: return 0x00EC; case 0xD8: return 0x1EC9; case 0xDC: return 0x0129; case 0xDD: return 0x00ED; case 0xDE: return 0x1ECB;
    case 0xDF: return 0x00F2; case 0xE1: return 0x1ECF; case 0xE2: return 0x00F5; case 0xE3: return 0x00F3; case 0xE4: return 0x1ECD;
    case 0xE5: return 0x1ED3; case 0xE6: return 0x1ED5; case 0xE7: return 0x1ED7; case 0xE8: return 0x1ED1; case 0xE9: return 0x1ED9;
    case 0xEA: return 0x1EDD; case 0xEB: return 0x1EDF; case 0xEC: return 0x1EE1; case 0xED: return 0x1EDB; case 0xEE: return 0x1EE3;
    case 0xEF: return 0x00F9; case 0xF1: return 0x1EE7; case 0xF2: return 0x0169; case 0xF3: return 0x00FA; case 0xF4: return 0x1EE5;
    case 0xF5: return 0x1EEB; case 0xF6: return 0x1EED; case 0xF7: return 0x1EEF; case 0xF8: return 0x1EE9; case 0xF9: return 0x1EF1;
    case 0xFA: return 0x1EF3; case 0xFB: return 0x1EF7; case 0xFC: return 0x1EF9; case 0xFD: return 0x00FD; case 0xFE: return 0x1EF5;
    default: return 0;
    }
}

std::string tcvn3ToUnicodeUtf8(const std::string &input) {
    if (input.empty()) return input;
    struct Token {
        uint32_t converted;
        bool isAccentedLowerVowel;
        bool isOriginalUpper;
        bool isOriginalLower;
        bool isWordLetter;
    };
    const std::vector<uint32_t> scalars = decodeUtf8Codepoints(input);
    std::vector<Token> tokens;
    tokens.reserve(scalars.size());
    for (uint32_t s : scalars) {
        bool dedUp = false, dedLo = false;
        uint32_t mapped = lookupTcvn3Scalar(s, dedUp, dedLo);
        if (mapped != 0) {
            tokens.push_back(Token{mapped, !dedUp && !dedLo, dedUp, dedLo, true});
        } else {
            const bool isUp = isUpperCodepointGlobal(s);
            const bool isLo = isLowerCodepointGlobal(s);
            tokens.push_back(Token{s, false, isUp, isLo, isUp || isLo});
        }
    }
    struct WordSpan {
        size_t start;
        size_t end;
        int upperCount;
        int lowerCount;
        bool hasUpperAfterAmbiguous;
        bool isUnambigAllCaps() const { return lowerCount == 0 && (upperCount >= 2 || hasUpperAfterAmbiguous); }
        bool hasOrigLower() const { return lowerCount > 0; }
    };
    std::vector<WordSpan> spans;
    size_t idx = 0;
    while (idx < tokens.size()) {
        if (!tokens[idx].isWordLetter) { ++idx; continue; }
        const size_t start = idx;
        int uc = 0, lc = 0;
        bool seenAmb = false, upAfter = false;
        while (idx < tokens.size() && tokens[idx].isWordLetter) {
            const Token &t = tokens[idx];
            if (t.isOriginalUpper) { ++uc; if (seenAmb) upAfter = true; }
            else if (t.isOriginalLower) { ++lc; }
            else if (t.isAccentedLowerVowel) { seenAmb = true; }
            ++idx;
        }
        spans.push_back(WordSpan{start, idx, uc, lc, upAfter});
    }
    std::vector<bool> promoteSpan(spans.size(), false);
    for (size_t i = 0; i < spans.size(); ++i) {
        const auto &sp = spans[i];
        if (sp.isUnambigAllCaps()) {
            promoteSpan[i] = true;
        } else if (sp.lowerCount == 0 && sp.upperCount == 1) {
            const bool nextAll = (i + 1 < spans.size()) && spans[i + 1].isUnambigAllCaps();
            const bool nextLow = (i + 1 < spans.size()) && spans[i + 1].hasOrigLower();
            const bool prevAll = (i > 0) && spans[i - 1].isUnambigAllCaps();
            if (nextAll || (prevAll && !nextLow)) promoteSpan[i] = true;
        }
    }
    std::vector<bool> promotePos(tokens.size(), false);
    for (size_t i = 0; i < spans.size(); ++i) {
        if (promoteSpan[i]) {
            for (size_t p = spans[i].start; p < spans[i].end; ++p) promotePos[p] = true;
        }
    }
    std::string out;
    out.reserve(input.size() * 2);
    for (size_t p = 0; p < tokens.size(); ++p) {
        uint32_t cp = tokens[p].converted;
        if (tokens[p].isAccentedLowerVowel && promotePos[p]) {
            cp = toUpperCodepointGlobal(cp);
        }
        appendCodepointUtf8(out, cp);
    }
    return normalizeNfcUtf8(out);
}

uint32_t lookupVni2Byte(uint32_t base, uint32_t mod) {
    bool isUp = false;
    uint32_t canon = 0;
    switch (base) {
    case 'a': isUp = false; canon = 'a'; break;
    case 'A': isUp = true;  canon = 'a'; break;
    case 'e': isUp = false; canon = 'e'; break;
    case 'E': isUp = true;  canon = 'e'; break;
    case 'o': isUp = false; canon = 'o'; break;
    case 'O': isUp = true;  canon = 'o'; break;
    case 0xF4: isUp = false; canon = 0xF4; break;
    case 0xD4: isUp = true;  canon = 0xF4; break;
    case 'u': isUp = false; canon = 'u'; break;
    case 'U': isUp = true;  canon = 'u'; break;
    case 0xF6: isUp = false; canon = 0xF6; break;
    case 0xD6: isUp = true;  canon = 0xF6; break;
    case 'y': isUp = false; canon = 'y'; break;
    case 'Y': isUp = true;  canon = 'y'; break;
    default: return 0;
    }
    uint32_t normMod = 0;
    if (mod >= 0xE0 && mod <= 0xFC) normMod = mod;
    else if (isUp && mod >= 0xC0 && mod <= 0xDC) normMod = mod + 0x20u;
    else return 0;

    const uint32_t key = (canon << 8) | normMod;
    uint32_t low = 0;
    switch (key) {
    case ('a' << 8) | 0xF8: low = 0x00E0; break; case ('a' << 8) | 0xFB: low = 0x1EA3; break;
    case ('a' << 8) | 0xF5: low = 0x00E3; break; case ('a' << 8) | 0xF9: low = 0x00E1; break; case ('a' << 8) | 0xEF: low = 0x1EA1; break;
    case ('a' << 8) | 0xEA: low = 0x0103; break; case ('a' << 8) | 0xE8: low = 0x1EB1; break;
    case ('a' << 8) | 0xFA: low = 0x1EB3; break; case ('a' << 8) | 0xFC: low = 0x1EB5; break;
    case ('a' << 8) | 0xE9: low = 0x1EAF; break; case ('a' << 8) | 0xEB: low = 0x1EB7; break;
    case ('a' << 8) | 0xE2: low = 0x00E2; break; case ('a' << 8) | 0xE0: low = 0x1EA7; break;
    case ('a' << 8) | 0xE5: low = 0x1EA9; break; case ('a' << 8) | 0xE3: low = 0x1EAB; break;
    case ('a' << 8) | 0xE1: low = 0x1EA5; break; case ('a' << 8) | 0xE4: low = 0x1EAD; break;
    case ('e' << 8) | 0xF8: low = 0x00E8; break; case ('e' << 8) | 0xFB: low = 0x1EBB; break;
    case ('e' << 8) | 0xF5: low = 0x1EBD; break; case ('e' << 8) | 0xF9: low = 0x00E9; break; case ('e' << 8) | 0xEF: low = 0x1EB9; break;
    case ('e' << 8) | 0xE2: low = 0x00EA; break; case ('e' << 8) | 0xE0: low = 0x1EC1; break;
    case ('e' << 8) | 0xE5: low = 0x1EC3; break; case ('e' << 8) | 0xE3: low = 0x1EC5; break;
    case ('e' << 8) | 0xE1: low = 0x1EBF; break; case ('e' << 8) | 0xE4: low = 0x1EC7; break;
    case ('o' << 8) | 0xF8: low = 0x00F2; break; case ('o' << 8) | 0xFB: low = 0x1ECF; break;
    case ('o' << 8) | 0xF5: low = 0x00F5; break; case ('o' << 8) | 0xF9: low = 0x00F3; break; case ('o' << 8) | 0xEF: low = 0x1ECD; break;
    case ('o' << 8) | 0xE2: low = 0x00F4; break; case ('o' << 8) | 0xE0: low = 0x1ED3; break;
    case ('o' << 8) | 0xE5: low = 0x1ED5; break; case ('o' << 8) | 0xE3: low = 0x1ED7; break;
    case ('o' << 8) | 0xE1: low = 0x1ED1; break; case ('o' << 8) | 0xE4: low = 0x1ED9; break;
    case (0xF4 << 8) | 0xF8: low = 0x1EDD; break; case (0xF4 << 8) | 0xFB: low = 0x1EDF; break;
    case (0xF4 << 8) | 0xF5: low = 0x1EE1; break; case (0xF4 << 8) | 0xF9: low = 0x1EDB; break; case (0xF4 << 8) | 0xEF: low = 0x1EE3; break;
    case ('u' << 8) | 0xF8: low = 0x00F9; break; case ('u' << 8) | 0xFB: low = 0x1EE7; break;
    case ('u' << 8) | 0xF5: low = 0x0169; break; case ('u' << 8) | 0xF9: low = 0x00FA; break; case ('u' << 8) | 0xEF: low = 0x1EE5; break;
    case (0xF6 << 8) | 0xF8: low = 0x1EEB; break; case (0xF6 << 8) | 0xFB: low = 0x1EED; break;
    case (0xF6 << 8) | 0xF5: low = 0x1EEF; break; case (0xF6 << 8) | 0xF9: low = 0x1EE9; break; case (0xF6 << 8) | 0xEF: low = 0x1EF1; break;
    case ('y' << 8) | 0xF8: low = 0x1EF3; break; case ('y' << 8) | 0xFB: low = 0x1EF7; break;
    case ('y' << 8) | 0xF5: low = 0x1EF9; break; case ('y' << 8) | 0xF9: low = 0x00FD; break; case ('y' << 8) | 0xEF: low = 0x1EF5; break;
    default: return 0;
    }
    return isUp ? toUpperCodepointGlobal(low) : low;
}

uint32_t lookupVni1Byte(uint32_t scalar) {
    switch (scalar) {
    case 0xF1: return 0x0111; case 0xD1: return 0x0110;
    case 0xEC: return 0x00EC; case 0xE6: return 0x1EC9; case 0xF3: return 0x0129; case 0xED: return 0x00ED; case 0xF2: return 0x1ECB;
    case 0xCC: return 0x00CC; case 0xC6: return 0x1EC8; case 0xD3: return 0x0128; case 0xCD: return 0x00CD; case 0xD2: return 0x1ECA;
    case 0xF4: return 0x01A1; case 0xD4: return 0x01A0;
    case 0xF6: return 0x01B0; case 0xD6: return 0x01AF;
    case 0xEE: return 0x1EF5; case 0xCE: return 0x1EF4;
    default: return 0;
    }
}

std::string vniWindowsToUnicodeUtf8(const std::string &input) {
    if (input.empty()) return input;
    const std::vector<uint32_t> scalars = decodeUtf8Codepoints(input);
    std::string out;
    out.reserve(input.size() * 2);
    size_t i = 0;
    while (i < scalars.size()) {
        if (i + 1 < scalars.size()) {
            uint32_t p = lookupVni2Byte(scalars[i], scalars[i + 1]);
            if (p != 0) {
                appendCodepointUtf8(out, p);
                i += 2;
                continue;
            }
        }
        uint32_t s = lookupVni1Byte(scalars[i]);
        appendCodepointUtf8(out, (s != 0) ? s : scalars[i]);
        ++i;
    }
    return normalizeNfcUtf8(out);
}

uint32_t stripSingleDiacriticScalar(uint32_t cp) {
    static constexpr uint32_t kRowAsciiLower[12] = {
        'a', 'a', 'a', 'e', 'e', 'i', 'o', 'o', 'o', 'u', 'u', 'y'
    };
    if (cp == 0x0110) return 'D';
    if (cp == 0x0111) return 'd';
    for (int r = 0; r < 12; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (cp == static_cast<uint32_t>(kLowerVowelTable[r][c])) {
                return kRowAsciiLower[r];
            }
            if (cp == static_cast<uint32_t>(kUpperVowelTable[r][c])) {
                return kRowAsciiLower[r] - ('a' - 'A');
            }
        }
    }
    const uint32_t lo = toLowerCodepointGlobal(cp);
    const bool isUp = (lo != cp);
    uint32_t asciiLo = 0;
    if ((lo >= 0x00E0 && lo <= 0x00E5) || lo == 0x0101 || lo == 0x0103 || lo == 0x0105) asciiLo = 'a';
    else if (lo == 0x00E7 || lo == 0x0107 || lo == 0x0109 || lo == 0x010B || lo == 0x010D) asciiLo = 'c';
    else if (lo == 0x010F || lo == 0x0111) asciiLo = 'd';
    else if ((lo >= 0x00E8 && lo <= 0x00EB) || lo == 0x0113 || lo == 0x0115 || lo == 0x0117 || lo == 0x0119 || lo == 0x011B) asciiLo = 'e';
    else if ((lo >= 0x00EC && lo <= 0x00EF) || lo == 0x0129 || lo == 0x012B || lo == 0x012D || lo == 0x012F) asciiLo = 'i';
    else if (lo == 0x00F1 || lo == 0x0144 || lo == 0x0146 || lo == 0x0148) asciiLo = 'n';
    else if ((lo >= 0x00F2 && lo <= 0x00F6) || lo == 0x00F8 || lo == 0x014D || lo == 0x014F || lo == 0x0151) asciiLo = 'o';
    else if (lo == 0x015B || lo == 0x015D || lo == 0x015F || lo == 0x0161) asciiLo = 's';
    else if ((lo >= 0x00F9 && lo <= 0x00FC) || lo == 0x0169 || lo == 0x016B || lo == 0x016D || lo == 0x016F || lo == 0x0171 || lo == 0x0173) asciiLo = 'u';
    else if (lo == 0x00FD || lo == 0x00FF) asciiLo = 'y';
    else if (lo == 0x017A || lo == 0x017C || lo == 0x017E) asciiLo = 'z';
    if (asciiLo != 0) {
        return isUp ? (asciiLo - ('a' - 'A')) : asciiLo;
    }
    return cp;
}

std::string stripDiacriticsUtf8(const std::string &input) {
    if (input.empty()) return input;
    const std::string nfc = normalizeNfcUtf8(input);
    const std::vector<uint32_t> cps = decodeUtf8Codepoints(nfc);
    std::string out;
    out.reserve(nfc.size());
    for (uint32_t cp : cps) {
        if ((cp >= 0x0300 && cp <= 0x036F) || isCombiningMark(cp)) {
            continue;
        }
        if (cp == 0x00DF) { // ß -> ss
            out.append("ss");
            continue;
        }
        if (cp == 0x0152) { // Œ -> OE
            out.append("OE");
            continue;
        }
        if (cp == 0x0153) { // œ -> oe
            out.append("oe");
            continue;
        }
        appendCodepointUtf8(out, stripSingleDiacriticScalar(cp));
    }
    return out;
}

std::string convertCaseUtf8(const std::string &input, int mode) {
    if (input.empty()) return input;
    const std::string nfc = normalizeNfcUtf8(input);
    const std::vector<uint32_t> cps = decodeUtf8Codepoints(nfc);
    std::string out;
    out.reserve(nfc.size() + 8);
    bool inWord = false;
    for (uint32_t cp : cps) {
        if (mode == 4) {
            appendCodepointUtf8(out, toUpperCodepointGlobal(cp));
        } else if (mode == 5) {
            appendCodepointUtf8(out, toLowerCodepointGlobal(cp));
        } else {
            const bool isWordChar = isLetterCodepointGlobal(cp) || (cp >= '0' && cp <= '9');
            if (isWordChar) {
                appendCodepointUtf8(out, inWord ? toLowerCodepointGlobal(cp) : toUpperCodepointGlobal(cp));
                inWord = true;
            } else {
                appendCodepointUtf8(out, cp);
                inWord = false;
            }
        }
    }
    return out;
}

std::string unicodeToTcvn3Utf8(const std::string &input) {
    if (input.empty()) return input;
    const std::string nfc = normalizeNfcUtf8(input);
    const std::vector<uint32_t> cps = decodeUtf8Codepoints(nfc);
    std::string out;
    out.reserve(nfc.size() * 2);
    for (uint32_t cp : cps) {
        uint32_t mapped = 0;
        switch (cp) {
        case 0x0102: mapped = 0xA1; break; // Ă
        case 0x00C2: mapped = 0xA2; break; // Â
        case 0x00CA: mapped = 0xA3; break; // Ê
        case 0x00D4: mapped = 0xA4; break; // Ô
        case 0x01A0: mapped = 0xA5; break; // Ơ
        case 0x01AF: mapped = 0xA6; break; // Ư
        case 0x0110: mapped = 0xA7; break; // Đ
        case 0x0103: mapped = 0xA8; break; // ă
        case 0x00E2: mapped = 0xA9; break; // â
        case 0x00EA: mapped = 0xAA; break; // ê
        case 0x00F4: mapped = 0xAB; break; // ô
        case 0x01A1: mapped = 0xAC; break; // ơ
        case 0x01B0: mapped = 0xAD; break; // ư
        case 0x0111: mapped = 0xAE; break; // đ
        default: {
            const uint32_t lo = toLowerCodepointVn(cp);
            switch (lo) {
            case 0x00E0: mapped = 0xB5; break; case 0x1EA3: mapped = 0xB6; break; case 0x00E3: mapped = 0xB7; break; case 0x00E1: mapped = 0xB8; break; case 0x1EA1: mapped = 0xB9; break;
            case 0x1EB1: mapped = 0xBB; break; case 0x1EB3: mapped = 0xBC; break; case 0x1EB5: mapped = 0xBD; break; case 0x1EAF: mapped = 0xBE; break; case 0x1EB7: mapped = 0xC6; break;
            case 0x1EA7: mapped = 0xC7; break; case 0x1EA9: mapped = 0xC8; break; case 0x1EAB: mapped = 0xC9; break; case 0x1EA5: mapped = 0xCA; break; case 0x1EAD: mapped = 0xCB; break;
            case 0x00E8: mapped = 0xCC; break; case 0x1EBB: mapped = 0xCE; break; case 0x1EBD: mapped = 0xCF; break; case 0x00E9: mapped = 0xD0; break; case 0x1EB9: mapped = 0xD1; break;
            case 0x1EC1: mapped = 0xD2; break; case 0x1EC3: mapped = 0xD3; break; case 0x1EC5: mapped = 0xD4; break; case 0x1EBF: mapped = 0xD5; break; case 0x1EC7: mapped = 0xD6; break;
            case 0x00EC: mapped = 0xD7; break; case 0x1EC9: mapped = 0xD8; break; case 0x0129: mapped = 0xDC; break; case 0x00ED: mapped = 0xDD; break; case 0x1ECB: mapped = 0xDE; break;
            case 0x00F2: mapped = 0xDF; break; case 0x1ECF: mapped = 0xE1; break; case 0x00F5: mapped = 0xE2; break; case 0x00F3: mapped = 0xE3; break; case 0x1ECD: mapped = 0xE4; break;
            case 0x1ED3: mapped = 0xE5; break; case 0x1ED5: mapped = 0xE6; break; case 0x1ED7: mapped = 0xE7; break; case 0x1ED1: mapped = 0xE8; break; case 0x1ED9: mapped = 0xE9; break;
            case 0x1EDD: mapped = 0xEA; break; case 0x1EDF: mapped = 0xEB; break; case 0x1EE1: mapped = 0xEC; break; case 0x1EDB: mapped = 0xED; break; case 0x1EE3: mapped = 0xEE; break;
            case 0x00F9: mapped = 0xEF; break; case 0x1EE7: mapped = 0xF1; break; case 0x0169: mapped = 0xF2; break; case 0x00FA: mapped = 0xF3; break; case 0x1EE5: mapped = 0xF4; break;
            case 0x1EEB: mapped = 0xF5; break; case 0x1EED: mapped = 0xF6; break; case 0x1EEF: mapped = 0xF7; break; case 0x1EE9: mapped = 0xF8; break; case 0x1EF1: mapped = 0xF9; break;
            case 0x1EF3: mapped = 0xFA; break; case 0x1EF7: mapped = 0xFB; break; case 0x1EF9: mapped = 0xFC; break; case 0x00FD: mapped = 0xFD; break; case 0x1EF5: mapped = 0xFE; break;
            default: break;
            }
            break;
        }
        }
        appendCodepointUtf8(out, mapped != 0 ? mapped : cp);
    }
    return out;
}

std::string unicodeToVniWindowsUtf8(const std::string &input) {
    if (input.empty()) return input;
    const std::string nfc = normalizeNfcUtf8(input);
    const std::vector<uint32_t> cps = decodeUtf8Codepoints(nfc);
    std::string out;
    out.reserve(nfc.size() * 3);
    for (uint32_t cp : cps) {
        uint32_t single = 0;
        switch (cp) {
        case 0x0111: single = 0xF1; break; case 0x0110: single = 0xD1; break;
        case 0x00EC: single = 0xEC; break; case 0x1EC9: single = 0xE6; break; case 0x0129: single = 0xF3; break; case 0x00ED: single = 0xED; break; case 0x1ECB: single = 0xF2; break;
        case 0x00CC: single = 0xCC; break; case 0x1EC8: single = 0xC6; break; case 0x0128: single = 0xD3; break; case 0x00CD: single = 0xCD; break; case 0x1ECA: single = 0xD2; break;
        case 0x01A1: single = 0xF4; break; case 0x01A0: single = 0xD4; break;
        case 0x01B0: single = 0xF6; break; case 0x01AF: single = 0xD6; break;
        case 0x1EF5: single = 0xEE; break; case 0x1EF4: single = 0xCE; break;
        default: break;
        }
        if (single != 0) {
            appendCodepointUtf8(out, single);
            continue;
        }

        const uint32_t lo = toLowerCodepointVn(cp);
        const bool isUp = (lo != cp);
        uint32_t baseLo = 0;
        uint32_t modLo = 0;
        switch (lo) {
        case 0x00E0: baseLo = 'a'; modLo = 0xF8; break; case 0x1EA3: baseLo = 'a'; modLo = 0xFB; break;
        case 0x00E3: baseLo = 'a'; modLo = 0xF5; break; case 0x00E1: baseLo = 'a'; modLo = 0xF9; break; case 0x1EA1: baseLo = 'a'; modLo = 0xEF; break;
        case 0x0103: baseLo = 'a'; modLo = 0xEA; break; case 0x1EB1: baseLo = 'a'; modLo = 0xE8; break;
        case 0x1EB3: baseLo = 'a'; modLo = 0xFA; break; case 0x1EB5: baseLo = 'a'; modLo = 0xFC; break;
        case 0x1EAF: baseLo = 'a'; modLo = 0xE9; break; case 0x1EB7: baseLo = 'a'; modLo = 0xEB; break;
        case 0x00E2: baseLo = 'a'; modLo = 0xE2; break; case 0x1EA7: baseLo = 'a'; modLo = 0xE0; break;
        case 0x1EA9: baseLo = 'a'; modLo = 0xE5; break; case 0x1EAB: baseLo = 'a'; modLo = 0xE3; break;
        case 0x1EA5: baseLo = 'a'; modLo = 0xE1; break; case 0x1EAD: baseLo = 'a'; modLo = 0xE4; break;
        case 0x00E8: baseLo = 'e'; modLo = 0xF8; break; case 0x1EBB: baseLo = 'e'; modLo = 0xFB; break;
        case 0x1EBD: baseLo = 'e'; modLo = 0xF5; break; case 0x00E9: baseLo = 'e'; modLo = 0xF9; break; case 0x1EB9: baseLo = 'e'; modLo = 0xEF; break;
        case 0x00EA: baseLo = 'e'; modLo = 0xE2; break; case 0x1EC1: baseLo = 'e'; modLo = 0xE0; break;
        case 0x1EC3: baseLo = 'e'; modLo = 0xE5; break; case 0x1EC5: baseLo = 'e'; modLo = 0xE3; break;
        case 0x1EBF: baseLo = 'e'; modLo = 0xE1; break; case 0x1EC7: baseLo = 'e'; modLo = 0xE4; break;
        case 0x00F2: baseLo = 'o'; modLo = 0xF8; break; case 0x1ECF: baseLo = 'o'; modLo = 0xFB; break;
        case 0x00F5: baseLo = 'o'; modLo = 0xF5; break; case 0x00F3: baseLo = 'o'; modLo = 0xF9; break; case 0x1ECD: baseLo = 'o'; modLo = 0xEF; break;
        case 0x00F4: baseLo = 'o'; modLo = 0xE2; break; case 0x1ED3: baseLo = 'o'; modLo = 0xE0; break;
        case 0x1ED5: baseLo = 'o'; modLo = 0xE5; break; case 0x1ED7: baseLo = 'o'; modLo = 0xE3; break;
        case 0x1ED1: baseLo = 'o'; modLo = 0xE1; break; case 0x1ED9: baseLo = 'o'; modLo = 0xE4; break;
        case 0x1EDD: baseLo = 0xF4; modLo = 0xF8; break; case 0x1EDF: baseLo = 0xF4; modLo = 0xFB; break;
        case 0x1EE1: baseLo = 0xF4; modLo = 0xF5; break; case 0x1EDB: baseLo = 0xF4; modLo = 0xF9; break; case 0x1EE3: baseLo = 0xF4; modLo = 0xEF; break;
        case 0x00F9: baseLo = 'u'; modLo = 0xF8; break; case 0x1EE7: baseLo = 'u'; modLo = 0xFB; break;
        case 0x0169: baseLo = 'u'; modLo = 0xF5; break; case 0x00FA: baseLo = 'u'; modLo = 0xF9; break; case 0x1EE5: baseLo = 'u'; modLo = 0xEF; break;
        case 0x1EEB: baseLo = 0xF6; modLo = 0xF8; break; case 0x1EED: baseLo = 0xF6; modLo = 0xFB; break;
        case 0x1EEF: baseLo = 0xF6; modLo = 0xF5; break; case 0x1EE9: baseLo = 0xF6; modLo = 0xF9; break; case 0x1EF1: baseLo = 0xF6; modLo = 0xEF; break;
        case 0x1EF3: baseLo = 'y'; modLo = 0xF8; break; case 0x1EF7: baseLo = 'y'; modLo = 0xFB; break;
        case 0x1EF9: baseLo = 'y'; modLo = 0xF5; break; case 0x00FD: baseLo = 'y'; modLo = 0xF9; break;
        default: break;
        }
        if (baseLo != 0 && modLo != 0) {
            const uint32_t outBase = isUp
                ? ((baseLo >= 'a' && baseLo <= 'z') ? (baseLo - ('a' - 'A')) : (baseLo - 0x20u))
                : baseLo;
            const uint32_t outMod = isUp ? (modLo - 0x20u) : modLo;
            appendCodepointUtf8(out, outBase);
            appendCodepointUtf8(out, outMod);
        } else {
            appendCodepointUtf8(out, cp);
        }
    }
    return out;
}

bool isMacroTechnicalDelimiter(uint32_t cp) {
    if (cp >= '0' && cp <= '9') return true;
    switch (cp) {
    case '.': case ':': case '/': case '@': case '_':
    case '-': case '#': case '\\': case '=': case '$':
    case '~': case '`':
        return true;
    default:
        return false;
    }
}

bool shouldSuppressMacroExpansion(bool precededByMacroDelimiter, uint32_t boundaryCp) {
    if (precededByMacroDelimiter) return true;
    if (boundaryCp != 0) {
        if (isMacroTechnicalDelimiter(boundaryCp)) return true;
        if (boundaryCp == '(' || boundaryCp == '[' || boundaryCp == '{' || boundaryCp == '<') return true;
    }
    return false;
}

class GlobalMacroStore {
public:
    static GlobalMacroStore &instance() {
        static GlobalMacroStore s;
        return s;
    }

    static int macroLangIndex(const std::string &code) {
        if (code == "vi") return 0;
        if (code == "en") return 1;
        if (code == "es") return 2;
        if (code == "pt") return 3;
        if (code == "fr") return 4;
        if (code == "de") return 5;
        if (code == "id") return 6;
        if (code == "it") return 7;
        return -1;
    }

    void resetToDefaults() {
        std::lock_guard<std::mutex> lock(m_mutex);
        populateDefaultsUnlocked(m_macrosByLang[0]);
        for (int i = 1; i < 8; ++i) {
            m_macrosByLang[i].clear();
        }
    }

    bool loadJson(const char *jsonUtf8) {
        if (!jsonUtf8) return false;
#if defined(__cpp_exceptions)
        try {
#endif
        static constexpr size_t kMaxMacroJsonBytes = 512u * 1024u;
        static constexpr size_t kMaxEntriesPerLang = 2048u;
        static constexpr size_t kMaxMacroKeyBytes = 128u;
        static constexpr size_t kMaxMacroValueBytes = 2048u;
        const size_t len = strnlen(jsonUtf8, kMaxMacroJsonBytes + 1u);
        if (len == 0u || len > kMaxMacroJsonBytes) return false;
        std::unordered_map<std::string, std::string> flatParsed;
        std::unordered_map<std::string, std::string> langParsed[8];
        bool sawMacrosObj = false;
        bool sawSchemaVersion = false;
        long long schemaVersion = 1;
        bool hasViKey = false;
        size_t pos = 0;
        if (len >= 3 &&
            static_cast<unsigned char>(jsonUtf8[0]) == 0xEF &&
            static_cast<unsigned char>(jsonUtf8[1]) == 0xBB &&
            static_cast<unsigned char>(jsonUtf8[2]) == 0xBF) {
            pos = 3;
        }
        auto skipWs = [&]() {
            while (pos < len) {
                char c = jsonUtf8[pos];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
                else break;
            }
        };
        auto parseHex4 = [&](uint32_t &outVal) -> bool {
            if (pos + 4 > len) return false;
            outVal = 0;
            for (int k = 0; k < 4; ++k) {
                char h = jsonUtf8[pos++];
                outVal <<= 4;
                if (h >= '0' && h <= '9') outVal |= static_cast<uint32_t>(h - '0');
                else if (h >= 'a' && h <= 'f') outVal |= static_cast<uint32_t>(10 + (h - 'a'));
                else if (h >= 'A' && h <= 'F') outVal |= static_cast<uint32_t>(10 + (h - 'A'));
                else return false;
            }
            return true;
        };
        auto parseString = [&](std::string &outStr) -> bool {
            outStr.clear();
            if (pos >= len || jsonUtf8[pos] != '"') return false;
            ++pos;
            while (pos < len) {
                unsigned char c = static_cast<unsigned char>(jsonUtf8[pos++]);
                if (c == '"') return true;
                if (c < 0x20) return false;
                if (c == '\\') {
                    if (pos >= len) return false;
                    char esc = jsonUtf8[pos++];
                    switch (esc) {
                    case '"':  outStr.push_back('"'); break;
                    case '\\': outStr.push_back('\\'); break;
                    case '/':  outStr.push_back('/'); break;
                    case 'b':  outStr.push_back('\b'); break;
                    case 'f':  outStr.push_back('\f'); break;
                    case 'n':  outStr.push_back('\n'); break;
                    case 'r':  outStr.push_back('\r'); break;
                    case 't':  outStr.push_back('\t'); break;
                    case 'u': {
                        uint32_t u1 = 0;
                        if (!parseHex4(u1)) return false;
                        if (u1 >= 0xD800 && u1 <= 0xDBFF) {
                            if (pos + 2 > len || jsonUtf8[pos] != '\\' || jsonUtf8[pos + 1] != 'u') return false;
                            pos += 2;
                            uint32_t u2 = 0;
                            if (!parseHex4(u2) || u2 < 0xDC00 || u2 > 0xDFFF) return false;
                            uint32_t fullCp = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                            appendCodepointUtf8(outStr, fullCp);
                        } else {
                            appendCodepointUtf8(outStr, u1);
                        }
                        break;
                    }
                    default:
                        return false;
                    }
                } else {
                    outStr.push_back(static_cast<char>(c));
                }
            }
            return false;
        };

        auto parseInt64 = [&](long long &outInt) -> bool {
            skipWs();
            if (pos >= len) return false;
            size_t start = pos;
            if (jsonUtf8[pos] == '-') ++pos;
            if (pos >= len || jsonUtf8[pos] < '0' || jsonUtf8[pos] > '9') return false;
            while (pos < len && jsonUtf8[pos] >= '0' && jsonUtf8[pos] <= '9') ++pos;
            if (pos < len && (jsonUtf8[pos] == '.' || jsonUtf8[pos] == 'e' || jsonUtf8[pos] == 'E')) return false;
            const bool neg = (jsonUtf8[start] == '-');
            const size_t digStart = neg ? (start + 1) : start;
            constexpr uint64_t kMaxI64 = 9223372036854775807ULL;
            const uint64_t limit = neg ? (kMaxI64 + 1ULL) : kMaxI64;
            uint64_t acc = 0;
            for (size_t i = digStart; i < pos; ++i) {
                const uint64_t d = static_cast<uint64_t>(jsonUtf8[i] - '0');
                if (acc > (limit - d) / 10ULL) return false;
                acc = acc * 10ULL + d;
            }
            if (neg) {
                outInt = (acc == kMaxI64 + 1ULL)
                    ? (-9223372036854775807LL - 1LL)
                    : -static_cast<long long>(acc);
            } else {
                outInt = static_cast<long long>(acc);
            }
            return true;
        };

        auto skipJsonValue = [&](auto &self, int depth) -> bool {
            if (depth > 16) return false;
            skipWs();
            if (pos >= len) return false;
            char c = jsonUtf8[pos];
            if (c == '"') {
                std::string dummy;
                return parseString(dummy);
            }
            if (c == '{') {
                ++pos;
                skipWs();
                if (pos < len && jsonUtf8[pos] == '}') {
                    ++pos;
                    return true;
                }
                while (pos < len) {
                    skipWs();
                    std::string k;
                    if (!parseString(k)) return false;
                    skipWs();
                    if (pos >= len || jsonUtf8[pos] != ':') return false;
                    ++pos;
                    if (!self(self, depth + 1)) return false;
                    skipWs();
                    if (pos >= len) return false;
                    if (jsonUtf8[pos] == ',') {
                        ++pos;
                        continue;
                    }
                    if (jsonUtf8[pos] == '}') {
                        ++pos;
                        return true;
                    }
                    return false;
                }
                return false;
            }
            if (c == '[') {
                ++pos;
                skipWs();
                if (pos < len && jsonUtf8[pos] == ']') {
                    ++pos;
                    return true;
                }
                while (pos < len) {
                    if (!self(self, depth + 1)) return false;
                    skipWs();
                    if (pos >= len) return false;
                    if (jsonUtf8[pos] == ',') {
                        ++pos;
                        continue;
                    }
                    if (jsonUtf8[pos] == ']') {
                        ++pos;
                        return true;
                    }
                    return false;
                }
                return false;
            }
            if (pos + 4 <= len && std::strncmp(jsonUtf8 + pos, "true", 4) == 0) {
                pos += 4;
                return true;
            }
            if (pos + 5 <= len && std::strncmp(jsonUtf8 + pos, "false", 5) == 0) {
                pos += 5;
                return true;
            }
            if (pos + 4 <= len && std::strncmp(jsonUtf8 + pos, "null", 4) == 0) {
                pos += 4;
                return true;
            }
            if (c == '-' || (c >= '0' && c <= '9')) {
                if (jsonUtf8[pos] == '-') ++pos;
                if (pos >= len || jsonUtf8[pos] < '0' || jsonUtf8[pos] > '9') return false;
                while (pos < len && jsonUtf8[pos] >= '0' && jsonUtf8[pos] <= '9') ++pos;
                if (pos < len && jsonUtf8[pos] == '.') {
                    ++pos;
                    if (pos >= len || jsonUtf8[pos] < '0' || jsonUtf8[pos] > '9') return false;
                    while (pos < len && jsonUtf8[pos] >= '0' && jsonUtf8[pos] <= '9') ++pos;
                }
                if (pos < len && (jsonUtf8[pos] == 'e' || jsonUtf8[pos] == 'E')) {
                    ++pos;
                    if (pos < len && (jsonUtf8[pos] == '+' || jsonUtf8[pos] == '-')) ++pos;
                    if (pos >= len || jsonUtf8[pos] < '0' || jsonUtf8[pos] > '9') return false;
                    while (pos < len && jsonUtf8[pos] >= '0' && jsonUtf8[pos] <= '9') ++pos;
                }
                return true;
            }
            return false;
        };

        auto parseStringMapObject = [&](std::unordered_map<std::string, std::string> &outMap) -> bool {
            skipWs();
            if (pos >= len || jsonUtf8[pos] != '{') return false;
            ++pos;
            skipWs();
            if (pos < len && jsonUtf8[pos] == '}') {
                ++pos;
                return true;
            }
            while (pos < len) {
                skipWs();
                std::string k;
                if (!parseString(k)) return false;
                skipWs();
                if (pos >= len || jsonUtf8[pos] != ':') return false;
                ++pos;
                skipWs();
                std::string v;
                if (!parseString(v)) return false;
                std::string cleanK = utf8ToLowerGlobal(utf8TrimAscii(k));
                std::string cleanV = utf8TrimAscii(v);
                if (!cleanK.empty() && !cleanV.empty() &&
                    cleanK.size() <= kMaxMacroKeyBytes &&
                    cleanV.size() <= kMaxMacroValueBytes &&
                    (outMap.size() < kMaxEntriesPerLang || outMap.find(cleanK) != outMap.end())) {
                    outMap[cleanK] = cleanV;
                }
                skipWs();
                if (pos >= len) return false;
                if (jsonUtf8[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (jsonUtf8[pos] == '}') {
                    ++pos;
                    return true;
                }
                return false;
            }
            return false;
        };

        skipWs();
        if (pos >= len || jsonUtf8[pos] != '{') return false;
        ++pos;
        skipWs();
        if (pos < len && jsonUtf8[pos] == '}') {
            ++pos;
            skipWs();
            if (pos != len) return false;
            std::lock_guard<std::mutex> lock(m_mutex);
            m_macrosByLang[0].swap(flatParsed);
            for (int i = 1; i < 8; ++i) m_macrosByLang[i].clear();
            return true;
        }
        while (pos < len) {
            skipWs();
            std::string rawKey;
            if (!parseString(rawKey)) return false;
            skipWs();
            if (pos >= len || jsonUtf8[pos] != ':') return false;
            ++pos;
            skipWs();
            if (pos >= len) return false;

            if (rawKey == "schemaVersion" && (jsonUtf8[pos] == '-' || (jsonUtf8[pos] >= '0' && jsonUtf8[pos] <= '9'))) {
                if (!parseInt64(schemaVersion)) return false;
                sawSchemaVersion = true;
            } else if (rawKey == "macros" && jsonUtf8[pos] == '{') {
                sawMacrosObj = true;
                ++pos;
                skipWs();
                if (pos < len && jsonUtf8[pos] == '}') {
                    ++pos;
                } else {
                    while (pos < len) {
                        skipWs();
                        std::string langKey;
                        if (!parseString(langKey)) return false;
                        skipWs();
                        if (pos >= len || jsonUtf8[pos] != ':') return false;
                        ++pos;
                        skipWs();
                        const int langIdx = macroLangIndex(langKey);
                        if (langIdx >= 0 && langIdx < 8) {
                            if (langIdx == 0) hasViKey = true;
                            if (!parseStringMapObject(langParsed[langIdx])) return false;
                        } else {
                            if (!skipJsonValue(skipJsonValue, 2)) return false;
                        }
                        skipWs();
                        if (pos >= len) return false;
                        if (jsonUtf8[pos] == ',') {
                            ++pos;
                            continue;
                        }
                        if (jsonUtf8[pos] == '}') {
                            ++pos;
                            break;
                        }
                        return false;
                    }
                }
            } else if (jsonUtf8[pos] == '"') {
                std::string rawVal;
                if (!parseString(rawVal)) return false;
                std::string cleanK = utf8ToLowerVn(utf8TrimAscii(rawKey));
                std::string cleanV = utf8TrimAscii(rawVal);
                if (!cleanK.empty() && !cleanV.empty() &&
                    cleanK.size() <= kMaxMacroKeyBytes &&
                    cleanV.size() <= kMaxMacroValueBytes &&
                    (flatParsed.size() < kMaxEntriesPerLang || flatParsed.find(cleanK) != flatParsed.end())) {
                    flatParsed[cleanK] = cleanV;
                }
            } else {
                if (!skipJsonValue(skipJsonValue, 1)) return false;
            }

            skipWs();
            if (pos >= len) return false;
            if (jsonUtf8[pos] == ',') {
                ++pos;
                continue;
            }
            if (jsonUtf8[pos] == '}') {
                ++pos;
                skipWs();
                if (pos != len) return false;
                if (sawSchemaVersion && schemaVersion != 1 && schemaVersion != 2) return false;
                if (sawMacrosObj) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    for (int i = 0; i < 8; ++i) {
                        m_macrosByLang[i].swap(langParsed[i]);
                    }
                    if (!hasViKey && m_macrosByLang[0].empty() && !m_macrosByLang[1].empty() && schemaVersion == 1) {
                        m_macrosByLang[0] = m_macrosByLang[1];
                    }
                    return true;
                }
                std::lock_guard<std::mutex> lock(m_mutex);
                m_macrosByLang[0].swap(flatParsed);
                for (int i = 1; i < 8; ++i) m_macrosByLang[i].clear();
                return true;
            }
            return false;
        }
        return false;
#if defined(__cpp_exceptions)
        } catch (...) {
            return false;
        }
#endif
    }

    bool lookup(const std::string &wordUtf8, std::string &outExpanded) {
        return lookup(0, wordUtf8, outExpanded);
    }

    bool lookup(int langId, const std::string &wordUtf8, std::string &outExpanded) {
        if (wordUtf8.empty() || langId < 0 || langId >= 8) return false;
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto &tbl = m_macrosByLang[langId];
        auto directIt = tbl.find(wordUtf8);
        if (directIt != tbl.end()) {
            outExpanded = directIt->second;
            return true;
        }
        std::string lowerKey = utf8ToLowerGlobal(wordUtf8);
        auto lowerIt = tbl.find(lowerKey);
        if (lowerIt == tbl.end()) return false;

        const std::string &expansion = lowerIt->second;
        auto cps = decodeUtf8Codepoints(wordUtf8);
        std::string upperWord = utf8ToUpperGlobal(wordUtf8);
        bool hasLetter = false;
        for (uint32_t cp : cps) {
            if (isLetterCodepointGlobal(cp)) {
                hasLetter = true;
                break;
            }
        }
        if (cps.size() >= 2 && hasLetter && wordUtf8 == upperWord) {
            outExpanded = utf8ToUpperGlobal(expansion);
            return true;
        }
        if (!cps.empty() && isUpperCodepointGlobal(cps[0])) {
            outExpanded = utf8UpperFirstGlobal(expansion);
            return true;
        }
        outExpanded = expansion;
        return true;
    }

private:
    GlobalMacroStore() {
        populateDefaultsUnlocked(m_macrosByLang[0]);
    }

    static void populateDefaultsUnlocked(std::unordered_map<std::string, std::string> &m) {
        m.clear();
        static const std::pair<const char *, const char *> kDefaults[] = {
            // Địa danh Việt Nam phổ biến (không mặc định "vn" hay "k")
            { "sg", "Sài Gòn" },
            { "hn", "Hà Nội" },
            { "dn", "Đà Nẵng" },
            { "hp", "Hải Phòng" },
            { "ct", "Cần Thơ" },
            { "dl", "Đà Lạt" },
            { "vt", "Vũng Tàu" },
            { "bd", "Bình Dương" },
            { "đn", "Đồng Nai" },
            { "qn", "Quảng Ninh" },
            { "hue", "Thừa Thiên Huế" },
            { "ntr", "Nha Trang" },
            { "hl", "Hạ Long" },
            { "hcm", "Hồ Chí Minh" },
            { "tphcm", "TP. Hồ Chí Minh" },
            // Từ giao tiếp & đời sống
            { "dc", "được" },
            { "đc", "được" },
            { "ko", "không" },
            { "vs", "với" },
            { "ng", "người" },
            { "ch", "chưa" },
            { "nt", "nhắn tin" },
            { "kb", "không biết" },
            { "tn", "thế nào" },
            { "bh", "bây giờ" },
            { "tc", "tất cả" },
            // Từ công việc & văn phòng
            { "cty", "công ty" },
            { "sđt", "số điện thoại" },
            { "sdt", "số điện thoại" },
            { "tk", "tài khoản" },
            { "kh", "khách hàng" },
            { "sp", "sản phẩm" },
            { "dv", "dịch vụ" },
            { "tg", "thời gian" },
            { "tt", "thông tin" },
            { "lh", "liên hệ" },
            { "kn", "kinh nghiệm" },
            { "pt", "phát triển" },
            { "nv", "nhân viên" },
            { "ql", "quản lý" },
            { "gd", "giám đốc" }
        };
        for (const auto &kv : kDefaults) {
            m[kv.first] = kv.second;
        }
    }

    std::mutex m_mutex;
    std::unordered_map<std::string, std::string> m_macrosByLang[8];
};

// Per-character syllable token:
// shape: 0=plain, 1=circumflex (â/ê/ô), 2=horn (ơ/ư), 3=breve (ă), 4=stroke (đ)
struct SyllableToken {
    wchar_t baseLower{0};
    bool isUpper{false};
    int shape{0};
};

struct NativeEngineState {
    InputMethod m_inputMethod{InputMethod::Telex};
    TypingLanguage m_typingLanguage{TypingLanguage::Vietnamese};
    bool m_latinAutoAccent{true};
    int32_t m_grammarProfile{1};
    bool m_smartBilingual{true};
    bool m_modernOrthography{true};
    bool m_quickTelex{false};
    bool m_extendedTelexW{false};
    bool m_relaxedCoda{false};
    bool m_macroEnabled{false};

    wchar_t m_rawWord[kMaxWordTokens]{};
    int m_rawLen{0};

    wchar_t m_displayed[kMaxWordTokens]{};
    int m_displayedLen{0};

    wchar_t m_literalTail[kMaxWordTokens]{};
    int m_literalTailLen{0};

    SyllableToken m_tokens[kMaxWordTokens]{};
    int m_tokenLen{0};

    int m_tone{0};
    wchar_t m_lastToneKey{0};
    wchar_t m_lastShapeKey{0};
    bool m_literalLock{false};
    bool m_shapeCancelledOnce{false};
    bool m_toneCancelledPlain{false};
    bool m_uHornFromOwnW{false};
    bool m_preVowelTone{false};
    bool m_nonAdjacentCircumflex{false};
    bool m_classicOrVniEscape{false};
    bool m_telexToneEscape{false};
    bool m_overflowLocked{false};
    bool m_relaxedCodaExpanded{false};
    bool m_suppressEnglishRestoreAfterBackspace{false};
    bool m_toneRetainedFromBackspace{false};
    bool m_pendingRejectedStopCodaTone{false};
    int m_escapeLockTokenLen{0};

    bool m_hasUndoSnapshot{false};
    bool m_armedAfterSpace{false};
    bool m_rearmAfterSpaceEligible{false};
    bool m_rearmAfterSpacePendingIdleBs{false};
    SyllableToken m_undoTokens[kMaxWordTokens]{};
    int m_undoTokenLen{0};
    int m_undoTone{0};
    wchar_t m_undoLastToneKey{0};
    wchar_t m_undoLastShapeKey{0};
    wchar_t m_undoRawWord[kMaxWordTokens]{};
    int m_undoRawLen{0};
    wchar_t m_undoLiteralTail[kMaxWordTokens]{};
    int m_undoLiteralTailLen{0};
    bool m_undoLiteralLock{false};
    int m_undoEscapeLockTokenLen{0};
    bool m_undoClassicOrVniEscape{false};
    bool m_undoTelexToneEscape{false};
    bool m_undoOverflowLocked{false};

    int32_t m_lastBackspaces{0};
    bool m_lastIsOverride{false};
    char m_lastTextUtf8[kMaxUtf8Bytes]{};
    int32_t m_lastCommitDiffBackspaces{0};
    char m_lastCommitDiffTextUtf8[kMaxUtf8Bytes]{};
    bool m_inEnglishContext{false};
    bool m_inVietnameseContext{false};
    bool m_hadVietnameseInSentence{false};
    bool m_lastWordWasEnglishAnchor{false};
    int m_mathContextWordsRemaining{0};
    int m_beenPerfectWindowRemaining{0};
    uint8_t m_apostrophePrefixKind{0};
    bool m_apostropheAuxWasInitial{false};
    bool m_beenAuxWasClauseInitial{false};
    bool m_beenExpectingInvertedNoun{false};
    bool m_prevWordWasEnglishSubject{false};
    bool m_lastWordWasSexLoanwordHead{false};
    bool m_lastWordWasTunCollocationHead{false};
    bool m_lastWordWasLotCompoundHead{false};
    bool m_lastWordWasMotCompoundHead{false};
    bool m_lastWordWasDonCompoundHead{false};
    bool m_lastWordWasAsCollocationHead{false};
    bool m_lastWordWasAllCapsVn{false};
    bool m_lastWordWasHoa{false};
    bool m_prevTurnCanBecomeTun{false};
    bool m_precededByTechDelimiter{false};
    bool m_precededByMacroDelimiter{false};
    bool m_afterDigit{false};
    bool m_precededByLeadingSlash{false};
    bool m_inSubwordEval{false};
    bool m_vniPendingToneReplace{false};
    int m_vniPreReplaceTone{0};
    wchar_t m_vniPendingToneReplaceDigit{0};
    bool m_vniNumericTailLocked{false};
    uint32_t m_pendingBoundaryCp{0};

    // Single-press Backspace undo armed immediately after a Vietnamese macro expands on an inline boundary
    bool m_macroUndoArmed{false};
    wchar_t m_macroUndoRaw[kMaxWordTokens]{};
    int m_macroUndoRawLen{0};
    int32_t m_macroUndoDeleteUnits{0};
    wchar_t m_prevCollisionDisplayed[16]{};
    int m_prevCollisionDisplayedLen{0};
    wchar_t m_prevCollisionRaw[16]{};
    int m_prevCollisionRawLen{0};

    // RFC 3986 `<scheme>://` and `mailto:` literal passthrough state
    uint8_t m_uriSchemeStage{0};
    bool m_inUriSchemeToken{false};
    int m_uriTokenCharsAfterTrigger{0};

    // Dot-TLD prefix restoration (parity with Swift `pendingDotPrefix`/`activeDotPrefix`)
    wchar_t m_pendingDotDisplayed[32]{};
    int m_pendingDotDisplayedLen{0};
    wchar_t m_pendingDotRaw[32]{};
    int m_pendingDotRawLen{0};
    wchar_t m_activeDotDisplayed[32]{};
    int m_activeDotDisplayedLen{0};
    wchar_t m_activeDotRaw[32]{};
    int m_activeDotRawLen{0};

    static bool isWhitespaceBoundary(uint32_t cp) {
        return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r';
    }

    static bool isAsciiUriSchemeToken(const wchar_t *s, int len) {
        if (len < 2 || len > 16) return false;
        const wchar_t first = s[0];
        if (!((first >= L'A' && first <= L'Z') || (first >= L'a' && first <= L'z'))) return false;
        for (int i = 1; i < len; ++i) {
            const wchar_t c = s[i];
            const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                            (c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.';
            if (!ok) return false;
        }
        return true;
    }

    static bool isMailtoScheme(const wchar_t *lower, int len) {
        return len == 6 &&
               lower[0] == L'm' && lower[1] == L'a' && lower[2] == L'i' &&
               lower[3] == L'l' && lower[4] == L't' && lower[5] == L'o';
    }

    static bool isDotSuffixTLD(const wchar_t *lower, int len) {
        if (len < 2 || len > 5) return false;
        static constexpr const wchar_t *kTLDs[] = {
            L"com", L"net", L"org", L"edu", L"gov", L"app", L"dev", L"info", L"tech",
            L"vn", L"io", L"ai", L"co", L"me", L"uk", L"us", L"ca", L"au", L"de", L"fr", L"jp", L"kr", L"cn", L"sg",
            L"pdf", L"txt", L"doc", L"docx", L"xls", L"xlsx", L"ppt", L"pptx",
            L"png", L"jpg", L"jpeg", L"gif", L"webp", L"svg", L"mp3", L"mp4", L"mov",
            L"zip", L"rar", L"tar", L"json", L"xml", L"yml", L"yaml", L"csv",
            L"html", L"css", L"tsx", L"jsx", L"swift", L"php", L"sql", L"log", L"env", L"conf", L"toml",
            L"js", L"ts", L"py", L"kt", L"rs", L"go", L"rb", L"sh", L"md", L"db", L"gz", L"ini", L"cfg"
        };
        for (const wchar_t *tld : kTLDs) {
            int i = 0;
            while (i < len && tld[i] != 0 && lower[i] == tld[i]) ++i;
            if (i == len && tld[i] == 0) return true;
        }
        return false;
    }

    static bool tokenContainsUriScheme(const char *buf, int start, int end) {
        const int tokLen = end - start;
        if (tokLen >= 7) {
            auto low = [](char c) -> char { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; };
            if (low(buf[start]) == 'm' && low(buf[start + 1]) == 'a' && low(buf[start + 2]) == 'i' &&
                low(buf[start + 3]) == 'l' && low(buf[start + 4]) == 't' && low(buf[start + 5]) == 'o' &&
                buf[start + 6] == ':') {
                return true;
            }
        }
        for (int i = start + 2; i + 2 < end; ++i) {
            if (buf[i] == ':' && buf[i + 1] == '/' && buf[i + 2] == '/') {
                const int schemeLen = i - start;
                if (schemeLen >= 2 && schemeLen <= 16) {
                    const char f = buf[start];
                    if ((f >= 'A' && f <= 'Z') || (f >= 'a' && f <= 'z')) {
                        bool ok = true;
                        for (int j = start + 1; j < i; ++j) {
                            const char c = buf[j];
                            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                  (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.')) {
                                ok = false;
                                break;
                            }
                        }
                        if (ok) return true;
                    }
                }
            }
        }
        return false;
    }

    void clearUriSchemeState() {
        m_uriSchemeStage = 0;
        m_inUriSchemeToken = false;
        m_uriTokenCharsAfterTrigger = 0;
    }

    void clearPendingDotPrefix() {
        m_pendingDotDisplayedLen = 0;
        m_pendingDotDisplayed[0] = 0;
        m_pendingDotRawLen = 0;
        m_pendingDotRaw[0] = 0;
    }

    void clearActiveDotPrefix() {
        m_activeDotDisplayedLen = 0;
        m_activeDotDisplayed[0] = 0;
        m_activeDotRawLen = 0;
        m_activeDotRaw[0] = 0;
    }

    void clearDotPrefixState() {
        clearPendingDotPrefix();
        clearActiveDotPrefix();
    }

    // Fixed-size state for non-Vietnamese Global Keyboard modes (EN/ES/PT/FR/DE/ID/IT).
    wchar_t m_latinToken[64]{};
    int m_latinTokenLen{0};
    bool m_latinWordTouchedByEdit{false};
    bool m_latinInBacktick{false};
    bool m_latinTechSuppressed{false};
    bool m_latinPrecededByMacroDelimiter{false};
    bool m_latinHasPendingUndo{false};
    wchar_t m_latinPendingRaw[64]{};
    int m_latinPendingRawLen{0};
    wchar_t m_latinPendingReplacement[128]{};
    int m_latinPendingReplacementLen{0};
    uint32_t m_latinPendingBoundaryCp{0};
    uint64_t m_latinIgnoredHashes[64]{};
    int m_latinIgnoredHead{0};
    int m_latinIgnoredCount{0};

    void clearLatinWordState() {
        m_latinTokenLen = 0;
        m_latinToken[0] = 0;
        m_latinWordTouchedByEdit = false;
        m_latinHasPendingUndo = false;
        m_latinPendingRawLen = 0;
        m_latinPendingRaw[0] = 0;
        m_latinPendingReplacementLen = 0;
        m_latinPendingReplacement[0] = 0;
        m_latinPendingBoundaryCp = 0;
    }

    void resetAllState() {
        clearWordState();
        clearLatinWordState();
        clearUriSchemeState();
        clearDotPrefixState();
        m_latinInBacktick = false;
        m_latinTechSuppressed = false;
        m_latinPrecededByMacroDelimiter = false;
        m_latinIgnoredHead = 0;
        m_latinIgnoredCount = 0;
    }

    void clearContextState() {
        clearUriSchemeState();
        clearDotPrefixState();
        m_inEnglishContext = false;
        m_inVietnameseContext = false;
        m_hadVietnameseInSentence = false;
        m_lastWordWasEnglishAnchor = false;
        m_mathContextWordsRemaining = 0;
        m_beenPerfectWindowRemaining = 0;
        m_apostrophePrefixKind = 0;
        m_apostropheAuxWasInitial = false;
        m_beenAuxWasClauseInitial = false;
        m_beenExpectingInvertedNoun = false;
        m_prevWordWasEnglishSubject = false;
        m_lastWordWasSexLoanwordHead = false;
        m_lastWordWasTunCollocationHead = false;
        m_lastWordWasLotCompoundHead = false;
        m_lastWordWasMotCompoundHead = false;
        m_lastWordWasDonCompoundHead = false;
        m_lastWordWasAsCollocationHead = false;
        m_lastWordWasAllCapsVn = false;
        m_lastWordWasHoa = false;
        m_prevTurnCanBecomeTun = false;
        m_precededByTechDelimiter = false;
        m_precededByMacroDelimiter = false;
        m_afterDigit = false;
        m_precededByLeadingSlash = false;
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionDisplayed[0] = 0;
        m_prevCollisionRawLen = 0;
        m_prevCollisionRaw[0] = 0;
    }

    void clearWordState() {
        if (m_typingLanguage != TypingLanguage::Vietnamese) {
            clearLatinWordState();
        }
        m_rawLen = 0;
        m_rawWord[0] = 0;
        m_displayedLen = 0;
        m_displayed[0] = 0;
        m_literalTailLen = 0;
        m_literalTail[0] = 0;
        m_tokenLen = 0;
        m_tone = 0;
        m_lastToneKey = 0;
        m_lastShapeKey = 0;
        m_literalLock = false;
        m_shapeCancelledOnce = false;
        m_toneCancelledPlain = false;
        m_uHornFromOwnW = false;
        m_preVowelTone = false;
        m_nonAdjacentCircumflex = false;
        m_classicOrVniEscape = false;
        m_telexToneEscape = false;
        m_overflowLocked = false;
        m_relaxedCodaExpanded = false;
        m_suppressEnglishRestoreAfterBackspace = false;
        m_toneRetainedFromBackspace = false;
        m_pendingRejectedStopCodaTone = false;
        m_escapeLockTokenLen = 0;
        m_hasUndoSnapshot = false;
        m_armedAfterSpace = false;
        m_rearmAfterSpaceEligible = false;
        m_rearmAfterSpacePendingIdleBs = false;
        m_macroUndoArmed = false;
        m_macroUndoRawLen = 0;
        m_macroUndoRaw[0] = 0;
        m_macroUndoDeleteUnits = 0;
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        m_lastCommitDiffBackspaces = 0;
        m_lastCommitDiffTextUtf8[0] = '\0';
        m_afterDigit = false;
        m_vniPendingToneReplace = false;
        m_vniPreReplaceTone = 0;
        m_vniPendingToneReplaceDigit = 0;
        m_vniNumericTailLocked = false;
        clearActiveDotPrefix();
    }

    bool isComposing() const {
        return m_displayedLen > 0 || m_armedAfterSpace || m_rearmAfterSpacePendingIdleBs || m_macroUndoArmed;
    }

    void restoreArmedAfterSpaceWord() {
        m_armedAfterSpace = false;
        m_rearmAfterSpaceEligible = false;
        m_rearmAfterSpacePendingIdleBs = false;
        m_hasUndoSnapshot = false;
        m_shapeCancelledOnce = false;
        m_tokenLen = m_undoTokenLen;
        for (int i = 0; i < m_tokenLen; ++i) {
            m_tokens[i] = m_undoTokens[i];
        }
        m_tone = m_undoTone;
        m_lastToneKey = m_undoLastToneKey;
        m_lastShapeKey = m_undoLastShapeKey;
        m_rawLen = m_undoRawLen;
        for (int i = 0; i < m_rawLen; ++i) {
            m_rawWord[i] = m_undoRawWord[i];
        }
        m_rawWord[m_rawLen] = 0;
        m_literalTailLen = m_undoLiteralTailLen;
        for (int i = 0; i < m_literalTailLen; ++i) {
            m_literalTail[i] = m_undoLiteralTail[i];
        }
        m_literalTail[m_literalTailLen] = 0;
        m_literalLock = m_undoLiteralLock;
        m_escapeLockTokenLen = m_undoEscapeLockTokenLen;
        m_classicOrVniEscape = m_undoClassicOrVniEscape;
        m_telexToneEscape = m_undoTelexToneEscape;
        m_overflowLocked = m_undoOverflowLocked;
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionRawLen = 0;
        m_prevTurnCanBecomeTun = false;
        m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
    }

    bool rawWordStartsNonW() const {
        return m_rawLen > 0 && m_rawWord[0] != L'w' && m_rawWord[0] != L'W';
    }

    bool allRawCharsAreW() const {
        if (m_rawLen <= 0) return false;
        for (int i = 0; i < m_rawLen; ++i) {
            if (m_rawWord[i] != L'w' && m_rawWord[i] != L'W') return false;
        }
        return true;
    }

    void rebuildCanonicalRawFromTokens() {
        m_rawLen = 0;
        const bool vni = (m_inputMethod == InputMethod::VNI);
        for (int i = 0; i < m_tokenLen && m_rawLen < kMaxWordTokens - 1; ++i) {
            const SyllableToken &tk = m_tokens[i];
            const wchar_t base = tk.isUpper ? static_cast<wchar_t>(tk.baseLower - (L'a' - L'A')) : tk.baseLower;
            m_rawWord[m_rawLen++] = base;
            if (m_rawLen >= kMaxWordTokens - 1) break;
            if (tk.baseLower == L'd' && tk.shape == 4) {
                m_rawWord[m_rawLen++] = vni ? L'9' : (tk.isUpper ? L'D' : L'd');
            } else if (tk.shape == 1) {
                m_rawWord[m_rawLen++] = vni ? L'6' : base;
            } else if (tk.shape == 2) {
                const bool isFirstOfCompoundUo =
                    (tk.baseLower == L'u' && (i + 1) < m_tokenLen &&
                     m_tokens[i + 1].baseLower == L'o' && m_tokens[i + 1].shape == 2);
                if (!isFirstOfCompoundUo) {
                    m_rawWord[m_rawLen++] = vni ? L'7' : (tk.isUpper ? L'W' : L'w');
                }
            } else if (tk.shape == 3) {
                m_rawWord[m_rawLen++] = vni ? L'8' : (tk.isUpper ? L'W' : L'w');
            }
        }
        if (m_tone != 0 && m_rawLen < kMaxWordTokens - 1) {
            if (vni) {
                m_rawWord[m_rawLen++] = static_cast<wchar_t>(L'0' + m_tone);
            } else {
                wchar_t tKey = 0;
                switch (m_tone) {
                case 1: tKey = L's'; break;
                case 2: tKey = L'f'; break;
                case 3: tKey = L'r'; break;
                case 4: tKey = L'x'; break;
                case 5: tKey = L'j'; break;
                default: break;
                }
                if (tKey != 0) {
                    m_rawWord[m_rawLen++] = tKey;
                }
            }
        }
        for (int i = 0; i < m_literalTailLen && m_rawLen < kMaxWordTokens - 1; ++i) {
            m_rawWord[m_rawLen++] = m_literalTail[i];
        }
        m_rawWord[m_rawLen] = 0;
    }

    bool hasCompoundUoOrStrokeD() const {
        for (int i = 0; i < m_tokenLen; ++i) {
            if (m_tokens[i].baseLower == L'd' && m_tokens[i].shape == 4) {
                return true;
            }
            if (i + 1 < m_tokenLen &&
                m_tokens[i].baseLower == L'u' && m_tokens[i].shape == 2 &&
                m_tokens[i + 1].baseLower == L'o' && m_tokens[i + 1].shape == 2) {
                return true;
            }
        }
        return false;
    }

    bool hasStrongVietnameseSyllableAnchor() const {
        if (hasCompoundUoOrStrokeD()) return true;
        if (!m_nonAdjacentCircumflex && m_tone != 0) {
            int vStart = -1, vEnd = -1;
            bool hasCoda = false;
            findVowelCluster(vStart, vEnd, hasCoda);
            if (hasCoda) {
                for (int i = vStart; i < vEnd; ++i) {
                    const wchar_t c0 = m_tokens[i].baseLower;
                    const wchar_t c1 = m_tokens[i + 1].baseLower;
                    if (((c0 == L'i' || c0 == L'y') && c1 == L'e' && m_tokens[i + 1].shape == 1) ||
                        (c0 == L'u' && c1 == L'o' && m_tokens[i + 1].shape == 1)) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    bool isOpenSameVowelExtension() const {
        if (m_tone == 0 || m_literalTailLen <= 0 || m_tokenLen < 1 || !rawWordStartsNonW()) {
            return false;
        }
        int vStart = -1, vEnd = -1;
        bool hasCoda = false;
        findVowelCluster(vStart, vEnd, hasCoda);
        if (vStart < 0 || hasCoda || vEnd != m_tokenLen - 1) {
            return false;
        }
        if (vStart == 0 && m_tokens[vEnd].shape == 0) {
            return false;
        }
        if (vStart > 0) {
            wchar_t initStr[16]{};
            int initLen = 0;
            for (int i = 0; i < vStart && initLen < 15; ++i) {
                initStr[initLen++] = m_tokens[i].baseLower;
            }
            const bool hasStrokeD = (vStart == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
            if (!isValidInitialOnset(initStr, initLen, hasStrokeD)) {
                return false;
            }
        }
        const wchar_t baseV = m_tokens[vEnd].baseLower;
        for (int i = 0; i < m_literalTailLen; ++i) {
            if (toLowerAscii(m_literalTail[i]) != baseV) {
                return false;
            }
        }
        return true;
    }

    bool isSingleModifiedVowelOverflow() const {
        if (m_tokenLen != 1 || m_literalTailLen <= 0 || !rawWordStartsNonW()) {
            return false;
        }
        if (m_tokens[0].shape != 1 && m_tokens[0].shape != 2 && m_tokens[0].shape != 3) {
            return false;
        }
        for (int i = 0; i < m_literalTailLen; ++i) {
            if (!isAsciiBaseVowel(toLowerAscii(m_literalTail[i]))) {
                return false;
            }
        }
        return true;
    }

    void saveUndoSnapshot();
    void setInputMethod(InputMethod method);
    void setTypingLanguage(TypingLanguage language);
    void rememberLatinIgnoredHash(uint64_t h);
    bool isLatinIgnoredHash(uint64_t h) const;
    int32_t commitLatinWord(uint32_t boundaryCp);
    int32_t feedLatinChar(uint32_t codepoint);
    int32_t feedLatinBackspace();
    static bool isWordBoundaryDelimiter(uint32_t cp);
    static bool isAsciiBaseVowel(wchar_t lowerCh);
    static wchar_t renderTokenWithTone(const SyllableToken &tok, int tone);
    static void encodeWideToUtf8(const wchar_t *wstr, int wlen, char *outUtf8, int maxOut);
    void findVowelCluster(int &outStart, int &outEnd, bool &outHasCoda) const;
    int resolveToneTargetIndex(int vowelStart, int vowelEnd, bool hasCoda) const;
    bool hasVietnameseTransformation() const;
    bool isValidVietnameseSyllable(bool ignoreNumericLiteralTail = false) const;
    bool shouldRestoreRawEnglish() const;
    bool tryComposeMixedCaseCompound(wchar_t *outBuf, int maxLen) const;
    int composeOutputWord(wchar_t *outBuf, int maxLen) const;
    bool applyTelexCharacter(wchar_t ch, wchar_t lowerCh, bool isUpper);
    bool applyVniCharacter(wchar_t ch);
    int32_t emitIncrementalReplacement(const wchar_t *priorDisplayed, int priorLen, const wchar_t *newDisplayed, int newLen);
    int32_t feedChar(uint32_t codepoint);
    int32_t feedBackspace();
    int32_t commitWord();
    void appendContextWord(const char *contextWord);
    void syncSurroundingContext(const char *beforeContextUtf8);
    bool tryRehydrateAndFeed(const wchar_t *precedingWord, int wordLen, uint32_t codepoint);
};

void NativeEngineState::saveUndoSnapshot() {
    m_rearmAfterSpaceEligible = false;
    m_rearmAfterSpacePendingIdleBs = false;
    m_hasUndoSnapshot = true;
    m_undoTokenLen = m_tokenLen;
    for (int i = 0; i < m_tokenLen; ++i) {
        m_undoTokens[i] = m_tokens[i];
    }
    m_undoTone = m_tone;
    m_undoRawLen = (m_rawLen > 0) ? (m_rawLen - 1) : 0;
    for (int i = 0; i < m_undoRawLen; ++i) {
        m_undoRawWord[i] = m_rawWord[i];
    }
    m_undoRawWord[m_undoRawLen] = 0;
}

void NativeEngineState::setInputMethod(InputMethod method) {
    m_afterDigit = false;
    if (m_inputMethod != method) {
        m_inputMethod = method;
        clearWordState();
    }
}

void NativeEngineState::setTypingLanguage(TypingLanguage language) {
    if (m_typingLanguage != language) {
        m_typingLanguage = language;
        clearWordState();
        clearLatinWordState();
        m_latinInBacktick = false;
        m_latinTechSuppressed = false;
        m_latinPrecededByMacroDelimiter = false;
        m_afterDigit = false;
    }
}

void NativeEngineState::rememberLatinIgnoredHash(uint64_t h) {
    for (int i = 0; i < m_latinIgnoredCount; ++i) {
        const int idx = (m_latinIgnoredHead + i) % 64;
        if (m_latinIgnoredHashes[idx] == h) return;
    }
    if (m_latinIgnoredCount < 64) {
        const int idx = (m_latinIgnoredHead + m_latinIgnoredCount) % 64;
        m_latinIgnoredHashes[idx] = h;
        ++m_latinIgnoredCount;
    } else {
        m_latinIgnoredHashes[m_latinIgnoredHead] = h;
        m_latinIgnoredHead = (m_latinIgnoredHead + 1) % 64;
    }
}

bool NativeEngineState::isLatinIgnoredHash(uint64_t h) const {
    for (int i = 0; i < m_latinIgnoredCount; ++i) {
        const int idx = (m_latinIgnoredHead + i) % 64;
        if (m_latinIgnoredHashes[idx] == h) return true;
    }
    return false;
}

static bool isLatinElisionPrefix(TypingLanguage lang, const wchar_t *tok, int len) {
    if (len < 1 || len > 4) return false;
    wchar_t lo[8]{};
    for (int i = 0; i < len; ++i) lo[i] = static_cast<wchar_t>(toLowerCodepointGlobal(static_cast<uint32_t>(tok[i])));
    if (lang == TypingLanguage::French) {
        if (len == 1) {
            return lo[0] == L'l' || lo[0] == L'd' || lo[0] == L'j' || lo[0] == L'c' ||
                   lo[0] == L'm' || lo[0] == L't' || lo[0] == L's' || lo[0] == L'n';
        }
        return (len == 2 && lo[0] == L'q' && lo[1] == L'u');
    }
    if (lang == TypingLanguage::Italian) {
        if (len == 1) return lo[0] == L'l' || lo[0] == L'd' || lo[0] == L'c' || lo[0] == L's';
        if (len == 2) return lo[0] == L'u' && lo[1] == L'n';
        if (len == 3) return lo[0] == L'a' && lo[1] == L'l' && lo[2] == L'l';
        if (len == 4) {
            return (lo[0] == L'n' && lo[1] == L'e' && lo[2] == L'l' && lo[3] == L'l') ||
                   (lo[0] == L'd' && lo[1] == L'a' && lo[2] == L'l' && lo[3] == L'l') ||
                   (lo[0] == L's' && lo[1] == L'u' && lo[2] == L'l' && lo[3] == L'l') ||
                   (lo[0] == L'd' && lo[1] == L'e' && lo[2] == L'l' && lo[3] == L'l') ||
                   (lo[0] == L'c' && lo[1] == L'o' && lo[2] == L'l' && lo[3] == L'l');
        }
    }
    return false;
}

static bool isLatinWordBoundaryChar(uint32_t cp) {
    if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n') return true;
    switch (cp) {
    case ',': case '.': case '!': case '?': case ';': case ':':
    case ')': case ']': case '}': case '"': case 0x00BB: case 0x201D:
        return true;
    default:
        return false;
    }
}

static bool isLatinTechnicalSuppressor(uint32_t cp) {
    if (cp >= '0' && cp <= '9') return true;
    switch (cp) {
    case '/': case '\\': case '_': case '-': case '=': case '@':
    case '#': case '$': case '%': case '^': case '&': case '*':
    case '+': case '<': case '>': case '|': case '~':
        return true;
    default:
        return false;
    }
}

static int32_t countWideUtf16Units(const wchar_t *wstr, int len) {
    int32_t units = 0;
    for (int i = 0; i < len; ++i) {
        const uint32_t cp = static_cast<uint32_t>(wstr[i]);
        units += (cp > 0xFFFFu) ? 2 : 1;
    }
    return units;
}

int32_t NativeEngineState::commitLatinWord(uint32_t boundaryCp) {
    m_lastBackspaces = 0;
    m_lastTextUtf8[0] = '\0';
    m_lastCommitDiffBackspaces = 0;
    m_lastCommitDiffTextUtf8[0] = '\0';
    m_lastIsOverride = false;

    const int rawLen = m_latinTokenLen;
    if (rawLen <= 0) {
        m_latinWordTouchedByEdit = false;
        m_latinPrecededByMacroDelimiter = isMacroTechnicalDelimiter(boundaryCp);
        if (boundaryCp == ' ' || boundaryCp == '\t' || boundaryCp == '\r' || boundaryCp == '\n') {
            m_latinTechSuppressed = false;
        }
        if (boundaryCp == '\r' || boundaryCp == '\n') {
            m_latinInBacktick = false;
        }
        if (boundaryCp == '.') {
            m_latinTechSuppressed = true;
        }
        return static_cast<int32_t>(Action::PassThrough);
    }

    char rawUtf8[kMaxUtf8Bytes]{};
    encodeWideToUtf8(m_latinToken, rawLen, rawUtf8, kMaxUtf8Bytes);
    const std::string rawStr(rawUtf8);
    const int langId = static_cast<int>(m_typingLanguage);

    std::string replacementUtf8;
    bool hit = false;

    // 1. Per-language macro expansion first
    if (m_macroEnabled && !shouldSuppressMacroExpansion(m_latinPrecededByMacroDelimiter, boundaryCp)) {
        hit = GlobalMacroStore::instance().lookup(langId, rawStr, replacementUtf8);
    }

    // 2. Auto-Accent / Auto-Fix lookup
    if (!hit && m_latinAutoAccent && !m_latinInBacktick && !m_latinTechSuppressed && !m_latinWordTouchedByEdit) {
        const std::vector<uint32_t> cps = decodeUtf8Codepoints(rawStr);
        bool hasLetter = false;
        bool hasDigit = false;
        bool seenUpper = false;
        bool seenLower = false;
        bool camelCase = false;
        for (size_t i = 0; i < cps.size(); ++i) {
            const uint32_t c = cps[i];
            if (c >= '0' && c <= '9') {
                hasDigit = true;
                break;
            }
            if (isLetterCodepointGlobal(c)) {
                hasLetter = true;
                if (isUpperCodepointGlobal(c)) {
                    if (seenLower) {
                        camelCase = true;
                        break;
                    }
                    seenUpper = true;
                } else {
                    seenLower = true;
                }
            }
        }

        const bool allCaps = seenUpper && !seenLower;
        const bool skipShortAcronym = allCaps && ((langId == 1 && cps.size() < 4) || (langId != 1 && cps.size() < 5));
        if (hasLetter && !hasDigit && !camelCase && !skipShortAcronym) {
            const std::string lowerUtf8 = utf8ToLowerGlobal(rawStr);
            const std::vector<uint32_t> lowerCps = decodeUtf8Codepoints(lowerUtf8);
            wchar_t lowerWide[64]{};
            int lowerWideLen = 0;
            bool allBmp = true;
            for (uint32_t c : lowerCps) {
                if (c > 0xFFFFu || lowerWideLen >= 63) { allBmp = false; break; }
                lowerWide[lowerWideLen++] = static_cast<wchar_t>(c);
            }
            if (allBmp && lowerWideLen > 0) {
                const uint64_t h = fnv1aHash(lowerWide, lowerWideLen);
                if (!isLatinIgnoredHash(h)) {
                    std::string candUtf8;
                    if (lookupGlobalLatinPair(langId, lowerUtf8, h, candUtf8)) {
                        if (allCaps) {
                            const bool hasGermanSharpS = (candUtf8.find("\xC3\x9F") != std::string::npos);
                            if (!hasGermanSharpS) {
                                replacementUtf8 = utf8ToUpperGlobal(candUtf8);
                                hit = true;
                            }
                        } else if (!cps.empty() && isUpperCodepointGlobal(cps[0])) {
                            replacementUtf8 = utf8UpperFirstGlobal(candUtf8);
                            hit = true;
                        } else {
                            replacementUtf8 = candUtf8;
                            hit = true;
                        }
                    }
                }
            }
        }
    }

    int32_t result = static_cast<int32_t>(Action::PassThrough);
    if (hit && !replacementUtf8.empty() && replacementUtf8 != rawStr) {
        const std::vector<uint32_t> repCps = decodeUtf8Codepoints(replacementUtf8);
        wchar_t repWide[128]{};
        int repWideLen = 0;
        for (uint32_t c : repCps) {
            if (repWideLen >= 127) break;
            repWide[repWideLen++] = static_cast<wchar_t>(c);
        }
        repWide[repWideLen] = 0;

        m_latinHasPendingUndo = (rawLen < 64 && repWideLen < 128);
        if (m_latinHasPendingUndo) {
            for (int i = 0; i < rawLen; ++i) m_latinPendingRaw[i] = m_latinToken[i];
            m_latinPendingRaw[rawLen] = 0;
            m_latinPendingRawLen = rawLen;
            for (int i = 0; i < repWideLen; ++i) m_latinPendingReplacement[i] = repWide[i];
            m_latinPendingReplacement[repWideLen] = 0;
            m_latinPendingReplacementLen = repWideLen;
            m_latinPendingBoundaryCp = boundaryCp;
        }

        const int32_t fullBs = countWideUtf16Units(m_latinToken, rawLen);
        int commonPrefix = 0;
        const int minLen = (rawLen < repWideLen) ? rawLen : repWideLen;
        while (commonPrefix < minLen && m_latinToken[commonPrefix] == repWide[commonPrefix]) {
            ++commonPrefix;
        }
        const int32_t diffBs = countWideUtf16Units(m_latinToken + commonPrefix, rawLen - commonPrefix);
        char diffUtf8[kMaxUtf8Bytes]{};
        encodeWideToUtf8(repWide + commonPrefix, repWideLen - commonPrefix, diffUtf8, kMaxUtf8Bytes);

        m_lastBackspaces = fullBs;
        std::strncpy(m_lastTextUtf8, replacementUtf8.c_str(), kMaxUtf8Bytes - 1);
        m_lastTextUtf8[kMaxUtf8Bytes - 1] = '\0';
        m_lastCommitDiffBackspaces = diffBs;
        std::strncpy(m_lastCommitDiffTextUtf8, diffUtf8, kMaxUtf8Bytes - 1);
        m_lastCommitDiffTextUtf8[kMaxUtf8Bytes - 1] = '\0';
        m_lastIsOverride = true;
        result = static_cast<int32_t>(Action::Commit);
    }

    m_latinTokenLen = 0;
    m_latinToken[0] = 0;
    m_latinWordTouchedByEdit = false;
    m_latinPrecededByMacroDelimiter = isMacroTechnicalDelimiter(boundaryCp);
    if (boundaryCp == '.') {
        m_latinTechSuppressed = true;
    } else if (boundaryCp == ' ' || boundaryCp == '\t' || boundaryCp == '\r' || boundaryCp == '\n') {
        m_latinTechSuppressed = false;
    }
    if (boundaryCp == '\r' || boundaryCp == '\n') {
        m_latinInBacktick = false;
    }
    return result;
}

int32_t NativeEngineState::feedLatinChar(uint32_t codepoint) {
    m_latinHasPendingUndo = false;
    m_lastBackspaces = 0;
    m_lastTextUtf8[0] = '\0';
    m_lastCommitDiffBackspaces = 0;
    m_lastCommitDiffTextUtf8[0] = '\0';
    m_lastIsOverride = false;

    if (codepoint == '`') {
        m_latinInBacktick = !m_latinInBacktick;
        m_latinTokenLen = 0;
        m_latinToken[0] = 0;
        m_latinWordTouchedByEdit = false;
        m_latinTechSuppressed = false;
        m_latinPrecededByMacroDelimiter = true;
        return static_cast<int32_t>(Action::PassThrough);
    }

    if (codepoint == '\'' || codepoint == 0x2019) {
        if ((m_typingLanguage == TypingLanguage::French || m_typingLanguage == TypingLanguage::Italian) &&
            isLatinElisionPrefix(m_typingLanguage, m_latinToken, m_latinTokenLen)) {
            m_latinTokenLen = 0;
            m_latinToken[0] = 0;
            m_latinWordTouchedByEdit = false;
            m_latinTechSuppressed = false;
            m_latinPrecededByMacroDelimiter = false;
            return static_cast<int32_t>(Action::PassThrough);
        }
        if (m_latinTokenLen < 63 && !m_latinTechSuppressed && !m_latinInBacktick) {
            m_latinToken[m_latinTokenLen++] = static_cast<wchar_t>(codepoint);
            m_latinToken[m_latinTokenLen] = 0;
        } else {
            m_latinTokenLen = 0;
            m_latinToken[0] = 0;
        }
        return static_cast<int32_t>(Action::PassThrough);
    }

    if (isLatinWordBoundaryChar(codepoint)) {
        return commitLatinWord(codepoint);
    }

    if (isLatinTechnicalSuppressor(codepoint)) {
        m_latinTokenLen = 0;
        m_latinToken[0] = 0;
        m_latinWordTouchedByEdit = false;
        m_latinTechSuppressed = true;
        m_latinPrecededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
        return static_cast<int32_t>(Action::PassThrough);
    }

    if (codepoint == '(' || codepoint == '[' || codepoint == '{') {
        m_latinTokenLen = 0;
        m_latinToken[0] = 0;
        m_latinWordTouchedByEdit = false;
        m_latinTechSuppressed = false;
        m_latinPrecededByMacroDelimiter = true;
        return static_cast<int32_t>(Action::PassThrough);
    }

    if (isLetterCodepointGlobal(codepoint)) {
        if (!m_latinInBacktick && !m_latinTechSuppressed) {
            if (m_latinTokenLen < 63) {
                m_latinToken[m_latinTokenLen++] = static_cast<wchar_t>(codepoint);
                m_latinToken[m_latinTokenLen] = 0;
            } else {
                m_latinWordTouchedByEdit = true;
            }
        }
        return static_cast<int32_t>(Action::PassThrough);
    }

    m_latinTokenLen = 0;
    m_latinToken[0] = 0;
    m_latinWordTouchedByEdit = false;
    m_latinPrecededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
    return static_cast<int32_t>(Action::PassThrough);
}

int32_t NativeEngineState::feedLatinBackspace() {
    m_lastBackspaces = 0;
    m_lastTextUtf8[0] = '\0';
    m_lastCommitDiffBackspaces = 0;
    m_lastCommitDiffTextUtf8[0] = '\0';
    m_lastIsOverride = false;

    if (m_latinHasPendingUndo && m_latinTokenLen == 0) {
        wchar_t lowerWide[64]{};
        for (int i = 0; i < m_latinPendingRawLen; ++i) {
            lowerWide[i] = static_cast<wchar_t>(toLowerCodepointGlobal(static_cast<uint32_t>(m_latinPendingRaw[i])));
        }
        if (m_latinPendingRawLen > 0) {
            rememberLatinIgnoredHash(fnv1aHash(lowerWide, m_latinPendingRawLen));
        }

        const int32_t bs = countWideUtf16Units(m_latinPendingReplacement, m_latinPendingReplacementLen) +
                           (m_latinPendingBoundaryCp != 0 ? 1 : 0);
        char rawUtf8[kMaxUtf8Bytes]{};
        encodeWideToUtf8(m_latinPendingRaw, m_latinPendingRawLen, rawUtf8, kMaxUtf8Bytes);

        for (int i = 0; i < m_latinPendingRawLen; ++i) m_latinToken[i] = m_latinPendingRaw[i];
        m_latinTokenLen = m_latinPendingRawLen;
        m_latinToken[m_latinTokenLen] = 0;
        m_latinWordTouchedByEdit = true;

        m_latinHasPendingUndo = false;
        m_latinPendingRawLen = 0;
        m_latinPendingReplacementLen = 0;
        m_latinPendingBoundaryCp = 0;

        m_lastBackspaces = bs;
        m_lastCommitDiffBackspaces = bs;
        std::strncpy(m_lastTextUtf8, rawUtf8, kMaxUtf8Bytes - 1);
        m_lastTextUtf8[kMaxUtf8Bytes - 1] = '\0';
        std::strncpy(m_lastCommitDiffTextUtf8, rawUtf8, kMaxUtf8Bytes - 1);
        m_lastCommitDiffTextUtf8[kMaxUtf8Bytes - 1] = '\0';
        m_lastIsOverride = true;
        return static_cast<int32_t>(Action::Replace);
    }

    m_latinHasPendingUndo = false;
    if (m_latinTokenLen > 0) {
        --m_latinTokenLen;
        m_latinToken[m_latinTokenLen] = 0;
        m_latinWordTouchedByEdit = true;
    } else {
        m_latinWordTouchedByEdit = false;
    }
    return static_cast<int32_t>(Action::PassThrough);
}

bool NativeEngineState::isWordBoundaryDelimiter(uint32_t cp) {
    if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n') return true;
    switch (cp) {
    case ',': case ';': case ':': case '!': case '?':
    case '"': case '\'': case '(': case ')': case '[':
    case ']': case '{': case '}': case '<': case '>':
    case '-': case '/': case '\\': case '.': case '_':
        return true;
    default:
        return false;
    }
}

bool NativeEngineState::isAsciiBaseVowel(wchar_t lowerCh) {
    return lowerCh == L'a' || lowerCh == L'e' || lowerCh == L'i' ||
           lowerCh == L'o' || lowerCh == L'u' || lowerCh == L'y';
}

wchar_t NativeEngineState::renderTokenWithTone(const SyllableToken &tok, int tone) {
    if (tok.baseLower == L'd') {
        if (tok.shape == 4) {
            return tok.isUpper ? static_cast<wchar_t>(0x0110) : static_cast<wchar_t>(0x0111);
        }
        return tok.isUpper ? L'D' : L'd';
    }

    int row = -1;
    switch (tok.baseLower) {
    case L'a':
        if (tok.shape == 3) row = 1;      // ă
        else if (tok.shape == 1) row = 2; // â
        else row = 0;                     // a
        break;
    case L'e':
        row = (tok.shape == 1) ? 4 : 3;   // ê : e
        break;
    case L'i':
        row = 5;
        break;
    case L'o':
        if (tok.shape == 1) row = 7;      // ô
        else if (tok.shape == 2) row = 8; // ơ
        else row = 6;                     // o
        break;
    case L'u':
        row = (tok.shape == 2) ? 10 : 9;  // ư : u
        break;
    case L'y':
        row = 11;
        break;
    default:
        break;
    }

    if (row >= 0 && tone >= 0 && tone <= 5) {
        return tok.isUpper ? kUpperVowelTable[row][tone] : kLowerVowelTable[row][tone];
    }

    return tok.isUpper ? static_cast<wchar_t>(tok.baseLower - (L'a' - L'A')) : tok.baseLower;
}

void NativeEngineState::encodeWideToUtf8(const wchar_t *wstr, int wlen, char *outUtf8, int maxOut) {
    int pos = 0;
    for (int i = 0; i < wlen && pos + 4 < maxOut; ++i) {
        uint32_t cp = static_cast<uint32_t>(wstr[i]);
        if constexpr (sizeof(wchar_t) == 2) {
            if (cp >= 0xD800 && cp <= 0xDBFF && (i + 1) < wlen) {
                uint32_t low = static_cast<uint32_t>(wstr[i + 1]);
                if (low >= 0xDC00 && low <= 0xDFFF) {
                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    ++i;
                }
            }
        }
        if (cp <= 0x7F) {
            outUtf8[pos++] = static_cast<char>(cp);
        } else if (cp <= 0x7FF) {
            outUtf8[pos++] = static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
            outUtf8[pos++] = static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
            outUtf8[pos++] = static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
            outUtf8[pos++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            outUtf8[pos++] = static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            outUtf8[pos++] = static_cast<char>(0xF0 | ((cp >> 18) & 0x07));
            outUtf8[pos++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            outUtf8[pos++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            outUtf8[pos++] = static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    outUtf8[pos] = '\0';
}

void NativeEngineState::findVowelCluster(int &outStart, int &outEnd, bool &outHasCoda) const {
    outStart = -1;
    outEnd = -1;
    outHasCoda = false;

    const int n = m_tokenLen;
    int i = 0;
    while (i < n && !isAsciiBaseVowel(m_tokens[i].baseLower)) {
        ++i;
    }
    if (i >= n) return;

    // Handle 'qu' + vowel where 'u' is part of the initial consonant
    if (i == 1 && m_tokens[0].baseLower == L'q' && m_tokens[1].baseLower == L'u' && m_tokens[1].shape == 0) {
        if (i + 1 < n && isAsciiBaseVowel(m_tokens[i + 1].baseLower)) {
            ++i;
        }
    }
    // Handle 'gi' + vowel where 'i' is part of the initial consonant (never plain 'gii')
    else if (i == 1 && m_tokens[0].baseLower == L'g' && m_tokens[1].baseLower == L'i' && m_tokens[1].shape == 0) {
        if (i + 1 < n && isAsciiBaseVowel(m_tokens[i + 1].baseLower) &&
            !(m_tokens[i + 1].baseLower == L'i' && m_tokens[i + 1].shape == 0)) {
            ++i;
        }
    }

    outStart = i;
    while (i < n && isAsciiBaseVowel(m_tokens[i].baseLower)) {
        outEnd = i;
        ++i;
    }
    outHasCoda = (outEnd + 1 < n);
}

int NativeEngineState::resolveToneTargetIndex(int vowelStart, int vowelEnd, bool hasCoda) const {
    if (vowelStart < 0 || vowelEnd < vowelStart) return -1;
    int len = vowelEnd - vowelStart + 1;
    if (len == 1) return vowelStart;

    // If 'ươ' is present, tone goes on 'ơ'
    for (int i = vowelStart; i < vowelEnd; ++i) {
        if (m_tokens[i].baseLower == L'u' && m_tokens[i].shape == 2 &&
            m_tokens[i + 1].baseLower == L'o' && m_tokens[i + 1].shape == 2) {
            return i + 1;
        }
    }

    // Otherwise if any vowel has a diacritic shape (ă, â, ê, ô, ơ, ư), tone goes on it
    for (int i = vowelStart; i <= vowelEnd; ++i) {
        if (m_tokens[i].shape != 0) {
            return i;
        }
    }

    if (len == 2) {
        if (hasCoda) {
            return vowelStart + 1;
        }
        wchar_t v1 = m_tokens[vowelStart].baseLower;
        wchar_t v2 = m_tokens[vowelStart + 1].baseLower;
        if (m_modernOrthography && ((v1 == L'o' && (v2 == L'a' || v2 == L'e')) || (v1 == L'u' && v2 == L'y'))) {
            return vowelStart + 1;
        }
        return vowelStart;
    }

    // 3 vowels (oai, oay, uây, uôi, ươi, iêu, yêu, uya)
    return vowelStart + 1;
}

bool NativeEngineState::hasVietnameseTransformation() const {
    if (allRawCharsAreW()) return false;
    if (m_relaxedCodaExpanded) return true;
    if (m_tone != 0) return true;
    for (int i = 0; i < m_tokenLen; ++i) {
        if (m_tokens[i].shape != 0) return true;
    }
    if (m_tokenLen + m_literalTailLen < m_rawLen) return true;
    return false;
}

bool NativeEngineState::isValidVietnameseSyllable(bool ignoreNumericLiteralTail) const {
    if (m_tokenLen == 0) return true;

    int vStart = -1, vEnd = -1;
    bool hasCoda = false;
    findVowelCluster(vStart, vEnd, hasCoda);

    if (vStart == -1) {
        if (m_tokenLen == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4) {
            return true;
        }
        bool hasStrokeDToken = false;
        for (int i = 0; i < m_tokenLen; ++i) {
            if (m_tokens[i].baseLower == L'd' && m_tokens[i].shape == 4) {
                hasStrokeDToken = true;
                break;
            }
        }
        if (hasStrokeDToken && m_tokenLen >= 2 && m_tone == 0 && m_literalTailLen == 0) {
            if (m_tokenLen == 2 &&
                m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4 && !m_tokens[0].isUpper &&
                m_tokens[1].baseLower == L'r' && !m_tokens[1].isUpper) {
                return false;
            }
            return true;
        }
        return false;
    }

    wchar_t initStr[16]{};
    int initLen = 0;
    for (int i = 0; i < vStart && initLen < 15; ++i) {
        initStr[initLen++] = m_tokens[i].baseLower;
    }
    bool hasStrokeD = (vStart == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
    const int krCodaLen = m_tokenLen - (vEnd + 1);
    const bool isEthnicKrongOnset =
        !hasStrokeD &&
        initLen == 2 && initStr[0] == L'k' && initStr[1] == L'r' &&
        vEnd == vStart && m_tokens[vStart].baseLower == L'o' && m_tokens[vStart].shape == 1 &&
        m_tone == 0 &&
        (krCodaLen == 0 ||
         (krCodaLen == 1 && m_tokens[vEnd + 1].baseLower == L'n') ||
         (krCodaLen == 2 && m_tokens[vEnd + 1].baseLower == L'n' && m_tokens[vEnd + 2].baseLower == L'g'));
    if (!isValidInitialOnset(initStr, initLen, hasStrokeD) && !isEthnicKrongOnset) {
        return false;
    }

    if (m_literalTailLen > 0) {
        if (!ignoreNumericLiteralTail) return false;
        for (int i = 0; i < m_literalTailLen; ++i) {
            if (m_literalTail[i] < L'0' || m_literalTail[i] > L'9') return false;
        }
    }

    if (m_tone == 0 && (m_tokenLen == 3 || m_tokenLen == 4) &&
        m_tokens[0].baseLower == L'u' && m_tokens[0].shape == 2 &&
        m_tokens[1].baseLower == L'c' && m_tokens[1].shape == 0 &&
        m_tokens[2].baseLower == L'l' && m_tokens[2].shape == 0 &&
        (m_tokenLen == 3 || (m_tokens[3].baseLower == L'n' && m_tokens[3].shape == 0))) {
        return true;
    }

    int vLen = vEnd - vStart + 1;
    if (vLen > 3) return false;

    wchar_t codaStr[16]{};
    int codaLen = 0;
    for (int i = vEnd + 1; i < m_tokenLen; ++i) {
        if (isAsciiBaseVowel(m_tokens[i].baseLower)) {
            return false;
        }
        if (codaLen < 15) {
            codaStr[codaLen++] = m_tokens[i].baseLower;
        }
    }

    wchar_t rawLower[kMaxWordTokens]{};
    for (int i = 0; i < m_rawLen; ++i) {
        rawLower[i] = toLowerAscii(m_rawWord[i]);
    }

    bool hasShapeOrTone = (m_tone != 0);
    for (int i = 0; i < m_tokenLen && !hasShapeOrTone; ++i) {
        if (m_tokens[i].shape != 0) hasShapeOrTone = true;
    }

    const bool isRelaxedH =
        m_relaxedCoda && hasShapeOrTone && codaLen == 1 && codaStr[0] == L'h' &&
        !(m_rawLen >= 2 && rawLower[m_rawLen - 2] == L's' && rawLower[m_rawLen - 1] == L'h');
    const bool isEthnicDakLakK =
        codaLen == 1 && codaStr[0] == L'k' &&
        vLen == 1 && m_tokens[vStart].baseLower == L'a' && m_tokens[vStart].shape == 3 &&
        (hasStrokeD || (initLen == 1 && initStr[0] == L'l'));
    const bool isRelaxedK =
        isEthnicDakLakK ||
        (m_relaxedCoda && hasShapeOrTone && codaLen == 1 && codaStr[0] == L'k' &&
         !(m_rawLen >= 2 && rawLower[m_rawLen - 2] == L's' && rawLower[m_rawLen - 1] == L'k'));

    wchar_t effectiveCoda[16]{};
    int effectiveCodaLen = codaLen;
    if (isRelaxedH) {
        effectiveCoda[0] = L'n';
        effectiveCoda[1] = L'h';
        effectiveCodaLen = 2;
    } else if (isRelaxedK) {
        effectiveCoda[0] = L'c';
        effectiveCodaLen = 1;
    } else {
        for (int i = 0; i < codaLen; ++i) effectiveCoda[i] = codaStr[i];
    }

    if (!isValidFinalCoda(effectiveCoda, effectiveCodaLen)) {
        return false;
    }

    // Initial 'p' (without 'h') never precedes 'ư' in Vietnamese (e.g. 'pwd' -> 'pưd')
    if (initLen == 1 && initStr[0] == L'p' && m_tokens[vStart].baseLower == L'u' && m_tokens[vStart].shape == 2) {
        return false;
    }

    if (vLen == 2) {
        wchar_t v1 = m_tokens[vStart].baseLower;
        int s1 = m_tokens[vStart].shape;
        wchar_t v2 = m_tokens[vStart + 1].baseLower;
        int s2 = m_tokens[vStart + 1].shape;
        bool validPair = false;
        if (v1 == L'a') {
            if ((v2 == L'i' || v2 == L'o') && s1 == 0 && s2 == 0 && effectiveCodaLen == 0) validPair = true;
            else if ((v2 == L'u' || v2 == L'y') && (s1 == 0 || s1 == 1) && s2 == 0 && effectiveCodaLen == 0) validPair = true;
        } else if (v1 == L'e') {
            if (v2 == L'o' && s1 == 0 && s2 == 0 && effectiveCodaLen == 0) validPair = true;
            else if (v2 == L'u' && s1 == 1 && s2 == 0 && effectiveCodaLen == 0 && !(initLen == 2 && initStr[0] == L'q' && initStr[1] == L'u' && m_tone == 0)) validPair = true;
        } else if (v1 == L'i') {
            if (v2 == L'a' && s1 == 0 && s2 == 0 && effectiveCodaLen == 0) validPair = true;
            else if (v2 == L'e' && s1 == 0 && s2 == 1) validPair = true;
            else if (v2 == L'u' && s1 == 0 && s2 == 0 && effectiveCodaLen == 0) validPair = true;
        } else if (v1 == L'o') {
            if (v2 == L'a' && s1 == 0 && (s2 == 0 || s2 == 3)) validPair = true;
            else if (v2 == L'e' && s1 == 0 && s2 == 0 &&
                     (effectiveCodaLen == 0 || (effectiveCodaLen == 1 && (effectiveCoda[0] == L'n' || effectiveCoda[0] == L't')))) {
                if (initLen == 0) {
                    validPair = true;
                } else if (initLen == 1) {
                    const wchar_t c0 = initStr[0];
                    validPair = !hasStrokeD && (c0 == L'h' || c0 == L'l' || c0 == L't' || c0 == L'x');
                } else if (initLen == 2) {
                    validPair = (initStr[0] == L'c' && initStr[1] == L'h') ||
                                (initStr[0] == L'k' && initStr[1] == L'h') ||
                                (initStr[0] == L'n' && initStr[1] == L'g') ||
                                (initStr[0] == L'n' && initStr[1] == L'h') ||
                                (initStr[0] == L't' && initStr[1] == L'h') ||
                                (initStr[0] == L'q' && initStr[1] == L'u');
                } else if (initLen == 3) {
                    validPair = (initStr[0] == L'n' && initStr[1] == L'g' && initStr[2] == L'h');
                }
            }
            else if (v2 == L'i' && (s1 == 0 || s1 == 1 || s1 == 2) && s2 == 0 && effectiveCodaLen == 0) validPair = true;
            else if (v2 == L'o' && s1 == 0 && s2 == 0 && isValidDoubleOCoda(effectiveCoda, effectiveCodaLen)) validPair = true;
        } else if (v1 == L'u') {
            if (v2 == L'a' && ((s1 == 0 && ((s2 == 0 && effectiveCodaLen == 0) || s2 == 1 || (initLen == 0 && s2 == 3 && effectiveCodaLen > 0))) || (s1 == 2 && s2 == 0 && effectiveCodaLen == 0))) validPair = true;
            else if (v2 == L'e' && s1 == 0 && s2 == 1) validPair = true;
            else if (v2 == L'i' && (s1 == 0 || s1 == 2) && s2 == 0 && effectiveCodaLen == 0) validPair = true;
            else if (v2 == L'o' && ((s1 == 0 && s2 == 1) || (s1 == 2 && s2 == 2) || (effectiveCodaLen == 0 && ((s1 == 2 && s2 == 0) || (s1 == 0 && s2 == 2))) || ((hasStrokeD || m_shapeCancelledOnce) && s1 == 0 && s2 == 0))) validPair = true;
            else if (v2 == L'y' && s1 == 0 && s2 == 0) validPair = true;
            else if (v2 == L'u' && s1 == 2 && s2 == 0 && effectiveCodaLen == 0) validPair = true;
        } else if (v1 == L'y') {
            if (v2 == L'a' && s1 == 0 && s2 == 0 && effectiveCodaLen == 0) validPair = true;
            else if (v2 == L'e' && s1 == 0 && s2 == 1) validPair = true;
            else if (v2 == L'u' && s1 == 0 && s2 == 0 && effectiveCodaLen == 0 && initLen == 2 && initStr[0] == L'q' && initStr[1] == L'u') validPair = true;
        }
        if (!validPair) return false;
    } else if (vLen == 3) {
        wchar_t v1 = m_tokens[vStart].baseLower;
        int s1 = m_tokens[vStart].shape;
        wchar_t v2 = m_tokens[vStart + 1].baseLower;
        int s2 = m_tokens[vStart + 1].shape;
        wchar_t v3 = m_tokens[vStart + 2].baseLower;
        int s3 = m_tokens[vStart + 2].shape;
        bool validTrip = false;
        if ((v1 == L'i' || v1 == L'y') && v2 == L'e' && v3 == L'u' && s1 == 0 && s2 == 1 && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        else if (v1 == L'o' && v2 == L'a' && (v3 == L'i' || v3 == L'y' || v3 == L'o') && s1 == 0 && s2 == 0 && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        else if (v1 == L'o' && v2 == L'e' && v3 == L'o' && s1 == 0 && s2 == 0 && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        else if (v1 == L'u' && v2 == L'a' && v3 == L'y' && s1 == 0 && s2 == 1 && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        else if (v1 == L'u' && v2 == L'o' && (v3 == L'i' || v3 == L'u') && ((s1 == 0 && s2 == 1 && v3 == L'i') || (s1 == 2 && s2 == 2)) && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        else if (v1 == L'u' && v2 == L'y' && v3 == L'a' && s1 == 0 && s2 == 0 && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        else if (v1 == L'u' && v2 == L'y' && v3 == L'e' && s1 == 0 && s2 == 0 && s3 == 1) validTrip = true;
        else if (v1 == L'u' && v2 == L'y' && v3 == L'u' && s1 == 0 && s2 == 0 && s3 == 0 && effectiveCodaLen == 0) validTrip = true;
        if (!validTrip) return false;
    }

    // Plain 'e' (without circumflex 'ê') cannot pair with palatal codas "nh" or "ch" (e.g. benhj, lechj)
    if (vLen == 1 && m_tokens[vStart].baseLower == L'e' && m_tokens[vStart].shape == 0 &&
        effectiveCodaLen == 2 && effectiveCoda[1] == L'h' &&
        (effectiveCoda[0] == L'n' || effectiveCoda[0] == L'c')) {
        return false;
    }

    // "ươ" cannot pair with palatal codas "ch" or "nh" in Vietnamese phonotactics
    if (effectiveCodaLen == 2 && effectiveCoda[1] == L'h' && (effectiveCoda[0] == L'c' || effectiveCoda[0] == L'n')) {
        for (int i = vStart; i < vEnd; ++i) {
            if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'o') {
                return false;
            }
        }
    }

    if (isStopCoda(effectiveCoda, effectiveCodaLen) && m_tone != 0 && m_tone != 1 && m_tone != 5) {
        return false;
    }

    if (hasDoubleO(rawLower, m_rawLen) && effectiveCodaLen > 0 && !isValidDoubleOCoda(effectiveCoda, effectiveCodaLen)) {
        return false;
    }

    if (m_rawLen >= 2 && rawLower[0] == L'w') {
        wchar_t second = rawLower[1];
        if (second == L'h' || second == L'o' || second == L'e' || (second == L'r' && m_rawLen >= 3) || second == L'l' ||
            (second == L'i' && m_rawLen >= 3 && rawLower[2] != L'u')) {
            return false;
        }
        if (second == L'u' || (second == L'a' && m_rawLen == 2)) {
            return false;
        }
    }

    if (m_preVowelTone) {
        bool hasVowelShape = false;
        for (int i = vStart; i <= vEnd; ++i) {
            if (m_tokens[i].shape != 0) {
                hasVowelShape = true;
                break;
            }
        }
        const bool isFlexToneOnset =
            (m_grammarProfile == 1 && m_rawLen >= 3 &&
             !(m_rawLen == 3 && rawLower[0] == L'r' && rawLower[1] == L's' && rawLower[2] == L'a') &&
             !(m_rawLen >= 4 && rawLower[0] == L't' && (rawLower[1] == L's' || rawLower[1] == L'z') && rawLower[2] == L'a' && rawLower[3] == L'r') &&
             !(m_rawLen >= 4 && rawLower[0] == L'h' && rawLower[1] == L'r' && rawLower[2] == L'e' && rawLower[3] == L'f'));
        if (!hasVowelShape && !isFlexToneOnset && !(m_rawLen == 3 && rawLower[0] == L'm' && rawLower[1] == L'x' && rawLower[2] == L'i')) {
            return false;
        }
    }

    return true;
}

bool isPostCodaCircumflexEnglishWord(const wchar_t *lower, int len) {
    if (len < 4 || len > 7) return false;
    static const wchar_t *const kWords[] = {
        L"coco", L"cocos", L"como", L"data", L"dense", L"donor", L"donors",
        L"gene", L"genes", L"genre", L"goto", L"honor", L"honors", L"lana",
        L"mama", L"mana", L"meme", L"memes", L"mete", L"meter", L"meters",
        L"metes", L"momo", L"momos", L"mono", L"monos", L"moto", L"motor",
        L"motors", L"motos", L"nana", L"papa", L"pete", L"peter", L"petes",
        L"photo", L"photos", L"scene", L"scenes", L"sense", L"senses",
        L"tata", L"tense", L"tenses", L"theme", L"themed", L"themer",
        L"themes", L"toto", L"xanax"
    };
    for (const wchar_t *w : kWords) {
        int i = 0;
        while (i < len && w[i] != 0 && lower[i] == w[i]) ++i;
        if (i == len && w[i] == 0) return true;
    }
    return false;
}

bool isTunCollocationPrecedingHead(const wchar_t *w, int len) {
    if (len <= 0) return false;
    if (len == 3 && w[0] == L'l' && (w[1] == static_cast<wchar_t>(0x00F9) || w[1] == static_cast<wchar_t>(0x1EE7)) && w[2] == L'n') {
        return true; // "lùn", "lủn"
    }
    if (len == 3 && w[0] == L'n' && w[1] == L'h' && w[2] == static_cast<wchar_t>(0x1ECF)) {
        return true; // "nhỏ"
    }
    if (len == 4 && w[0] == L'n' && w[1] == L'g' && w[2] == static_cast<wchar_t>(0x1EAF) && w[3] == L'n') {
        return true; // "ngắn"
    }
    if (len == 3 && w[0] == L'c' && w[1] == static_cast<wchar_t>(0x1EE5) && w[2] == L't') {
        return true; // "cụt"
    }
    if (len == 4 && w[0] == L'l' && w[1] == L'u' &&
        ((w[2] == L'f' && w[3] == L'n') || (w[2] == L'n' && w[3] == L'f') ||
         (w[2] == L'r' && w[3] == L'n') || (w[2] == L'n' && w[3] == L'r'))) {
        return true;
    }
    if (len == 4 && w[0] == L'n' && w[1] == L'h' && w[2] == L'o' && w[3] == L'r') {
        return true;
    }
    return false;
}

/// Returns true when the committed composed word `w` (lowercased Unicode) is a known Vietnamese
/// compound head that precedes "lót" (e.g. "miếng", "tấm", "đệm", "thảm", "lớp", "áo", "quần",
/// "đồ", "giấy", "khăn").  Mirrors Swift `vietnameseCompoundPrecedingHeads["lost"]`.
bool isLotCompoundPrecedingHead(const wchar_t *w, int len) {
    if (len <= 0 || len > 6) return false;
    // miếng (U+006D U+0069 U+1EBF U+006E U+0067)
    if (len == 5 && w[0] == L'm' && w[1] == L'i' && w[2] == static_cast<wchar_t>(0x1EBF) && w[3] == L'n' && w[4] == L'g') return true;
    // tấm (U+0074 U+1EA5 U+006D)
    if (len == 3 && w[0] == L't' && w[1] == static_cast<wchar_t>(0x1EA5) && w[2] == L'm') return true;
    // đệm (U+0111 U+1EC7 U+006D)
    if (len == 3 && w[0] == static_cast<wchar_t>(0x0111) && w[1] == static_cast<wchar_t>(0x1EC7) && w[2] == L'm') return true;
    // thảm (U+0074 U+0068 U+1EA3 U+006D)
    if (len == 4 && w[0] == L't' && w[1] == L'h' && w[2] == static_cast<wchar_t>(0x1EA3) && w[3] == L'm') return true;
    // lớp (U+006C U+1EDB U+0070)
    if (len == 3 && w[0] == L'l' && w[1] == static_cast<wchar_t>(0x1EDB) && w[2] == L'p') return true;
    // áo (U+00E1 U+006F)
    if (len == 2 && w[0] == static_cast<wchar_t>(0x00E1) && w[1] == L'o') return true;
    // quần (U+0071 U+0075 U+1EA7 U+006E)
    if (len == 4 && w[0] == L'q' && w[1] == L'u' && w[2] == static_cast<wchar_t>(0x1EA7) && w[3] == L'n') return true;
    // đồ (U+0111 U+1ED3)
    if (len == 2 && w[0] == static_cast<wchar_t>(0x0111) && w[1] == static_cast<wchar_t>(0x1ED3)) return true;
    // giấy (U+0067 U+0069 U+1EA5 U+0079)
    if (len == 4 && w[0] == L'g' && w[1] == L'i' && w[2] == static_cast<wchar_t>(0x1EA5) && w[3] == L'y') return true;
    // khăn (U+006B U+0068 U+0103 U+006E)
    if (len == 4 && w[0] == L'k' && w[1] == L'h' && w[2] == static_cast<wchar_t>(0x0103) && w[3] == L'n') return true;
    return false;
}

/// Returns true when the committed composed word `w` (lowercased Unicode) is a known Vietnamese
/// compound head that precedes "mót" (e.g. "đi", "nhặt", "lượm", "bòn", "chín", "ăn", "cúi", "mót").
/// Mirrors Swift `vietnameseCompoundPrecedingHeads["most"]`.
bool isMotCompoundPrecedingHead(const wchar_t *w, int len) {
    if (len <= 0 || len > 5) return false;
    // đi (U+0111 U+0069)
    if (len == 2 && w[0] == static_cast<wchar_t>(0x0111) && w[1] == L'i') return true;
    // nhặt (U+006E U+0068 U+1EB7 U+0074)
    if (len == 4 && w[0] == L'n' && w[1] == L'h' && w[2] == static_cast<wchar_t>(0x1EB7) && w[3] == L't') return true;
    // lượm (U+006C U+01B0 U+1EE3 U+006D)
    if (len == 4 && w[0] == L'l' && w[1] == static_cast<wchar_t>(0x01B0) && w[2] == static_cast<wchar_t>(0x1EE3) && w[3] == L'm') return true;
    // bòn (U+0062 U+00F2 U+006E)
    if (len == 3 && w[0] == L'b' && w[1] == static_cast<wchar_t>(0x00F2) && w[2] == L'n') return true;
    // chín (U+0063 U+0068 U+00ED U+006E)
    if (len == 4 && w[0] == L'c' && w[1] == L'h' && w[2] == static_cast<wchar_t>(0x00ED) && w[3] == L'n') return true;
    // ăn (U+0103 U+006E)
    if (len == 2 && w[0] == static_cast<wchar_t>(0x0103) && w[1] == L'n') return true;
    // cúi (U+0063 U+00FA U+0069)
    if (len == 3 && w[0] == L'c' && w[1] == static_cast<wchar_t>(0x00FA) && w[2] == L'i') return true;
    // mót (U+006D U+00F3 U+0074)
    if (len == 3 && w[0] == L'm' && w[1] == static_cast<wchar_t>(0x00F3) && w[2] == L't') return true;
    return false;
}

/// Returns true when the committed composed word `w` (lowercased Unicode) is a known Vietnamese
/// compound head that precedes "đơn" (e.g. "hoa", "cây", "củ", "bông", "bó", "cành", "vườn",
/// "luống", and the two-word "hoa lay").  Mirrors Swift `vietnameseCompoundPrecedingHeads["down"]`.
bool isDonCompoundPrecedingHead(const wchar_t *w, int len) {
    if (len <= 0 || len > 6) return false;
    // hoa (plain ASCII)
    if (len == 3 && w[0] == L'h' && w[1] == L'o' && w[2] == L'a') return true;
    // cây (U+0063 U+00E2 U+0079)
    if (len == 3 && w[0] == L'c' && w[1] == static_cast<wchar_t>(0x00E2) && w[2] == L'y') return true;
    // củ (U+0063 U+1EE7)
    if (len == 2 && w[0] == L'c' && w[1] == static_cast<wchar_t>(0x1EE7)) return true;
    // bông (U+0062 U+00F4 U+006E U+0067)
    if (len == 4 && w[0] == L'b' && w[1] == static_cast<wchar_t>(0x00F4) && w[2] == L'n' && w[3] == L'g') return true;
    // bó (U+0062 U+00F3)
    if (len == 2 && w[0] == L'b' && w[1] == static_cast<wchar_t>(0x00F3)) return true;
    // cành (U+0063 U+00E0 U+006E U+0068)
    if (len == 4 && w[0] == L'c' && w[1] == static_cast<wchar_t>(0x00E0) && w[2] == L'n' && w[3] == L'h') return true;
    // vườn (U+0076 U+01B0 U+1EDD U+006E)
    if (len == 4 && w[0] == L'v' && w[1] == static_cast<wchar_t>(0x01B0) && w[2] == static_cast<wchar_t>(0x1EDD) && w[3] == L'n') return true;
    // luống (U+006C U+0075 U+1ED1 U+006E U+0067)
    if (len == 5 && w[0] == L'l' && w[1] == L'u' && w[2] == static_cast<wchar_t>(0x1ED1) && w[3] == L'n' && w[4] == L'g') return true;
    return false;
}

/// Returns true when the committed word `w` (lowercased Unicode) is a Vietnamese collocation
/// or sentence-final particle head preceding "á" (e.g. "châu á", "chi á", "gì á", "vậy á").
/// Mirrors Swift `BilingualIntentArbiter.vietnameseCompoundPrecedingHeads["as"]`.
bool isAsCollocationPrecedingHead(const wchar_t *w, int len) {
    if (len < 2 || len > 5) return false;
    static const wchar_t *const kHeads[] = {
        L"ch\u00E2u", L"\u0111\u00F4ng", L"nam", L"b\u1EAFc", L"t\u00E2y",
        L"h\u1EA1ng", L"gi\u1EA3i", L"k\u00EAu", L"la",
        L"chi", L"g\u00EC", L"v\u1EADy", L"th\u1EBF", L"th\u1EADt",
        L"qu\u00E1", L"\u0111\u00F3", L"n\u1EEFa", L"lu\u00F4n",
        L"\u0111\u00E2u", L"sao", L"h\u1EA3", L"nha", L"nh\u00E9",
        L"\u0111\u1EA5y", L"l\u1EAFm", L"ch\u1EE9", L"r\u1ED3i", L"n\u00E8"
    };
    for (const wchar_t *head : kHeads) {
        int i = 0;
        while (i < len && head[i] != L'\0' && w[i] == head[i]) ++i;
        if (i == len && head[i] == L'\0') return true;
    }
    return false;
}

bool isSpacePrefixStarter(const wchar_t *lower, int len) {
    if (len == 2) {
        return std::wmemcmp(lower, L"is", 2) == 0;
    }
    if (len == 3) {
        return std::wmemcmp(lower, L"his", 3) == 0 ||
               std::wmemcmp(lower, L"her", 3) == 0 ||
               std::wmemcmp(lower, L"was", 3) == 0 ||
               std::wmemcmp(lower, L"has", 3) == 0 ||
               std::wmemcmp(lower, L"car", 3) == 0;
    }
    if (len == 4) {
        return std::wmemcmp(lower, L"this", 4) == 0 ||
               std::wmemcmp(lower, L"here", 4) == 0 ||
               std::wmemcmp(lower, L"test", 4) == 0 ||
               std::wmemcmp(lower, L"best", 4) == 0 ||
               std::wmemcmp(lower, L"last", 4) == 0 ||
               std::wmemcmp(lower, L"list", 4) == 0 ||
               std::wmemcmp(lower, L"cost", 4) == 0 ||
               std::wmemcmp(lower, L"host", 4) == 0;
    }
    if (len == 5) {
        return std::wmemcmp(lower, L"there", 5) == 0;
    }
    return false;
}

bool isVietnameseCompoundContinuationAfterStarter(
    const wchar_t *starterLower, int starterLen,
    const wchar_t *secondCompLower, int secondCompLen,
    const wchar_t *secondRawLower, int secondRawLen
) {
    auto eq = [](const wchar_t *s, int slen, const wchar_t *lit, int llen) {
        return slen == llen && std::wmemcmp(s, lit, llen) == 0;
    };
    if (eq(starterLower, starterLen, L"this", 4)) {
        return eq(secondCompLower, secondCompLen, L"sinh", 4) || eq(secondRawLower, secondRawLen, L"sinh", 4) ||
               eq(secondCompLower, secondCompLen, L"cho", 3)  || eq(secondRawLower, secondRawLen, L"cho", 3) ||
               eq(secondRawLower, secondRawLen, L"duj", 3)    || eq(secondRawLower, secondRawLen, L"toots", 5) ||
               eq(secondRawLower, secondRawLen, L"thaan", 5)  || eq(secondRawLower, secondRawLen, L"mangj", 5) ||
               eq(secondRawLower, secondRawLen, L"ddieemr", 7) || eq(secondRawLower, secondRawLen, L"nghieemj", 8);
    }
    if (eq(starterLower, starterLen, L"his", 3)) {
        return eq(secondRawLower, secondRawLen, L"huwngr", 6) ||
               eq(secondRawLower, secondRawLen, L"hoays", 5)  ||
               eq(secondRawLower, secondRawLen, L"hoaj", 4)   ||
               eq(secondRawLower, secondRawLen, L"kichj", 5)  ||
               eq(secondRawLower, secondRawLen, L"mawts", 5);
    }
    if (eq(starterLower, starterLen, L"was", 3) || eq(starterLower, starterLen, L"has", 3)) {
        return eq(secondCompLower, secondCompLen, L"ra", 2)  || eq(secondRawLower, secondRawLen, L"ra", 2) ||
               eq(secondCompLower, secondCompLen, L"gan", 3) || eq(secondRawLower, secondRawLen, L"gan", 3) ||
               eq(secondRawLower, secondRawLen, L"leej", 4)  ||
               eq(secondRawLower, secondRawLen, L"maus", 4)  ||
               eq(secondRawLower, secondRawLen, L"maatj", 5) ||
               eq(secondRawLower, secondRawLen, L"hoocs", 5) ||
               eq(secondRawLower, secondRawLen, L"mieengj", 7) ||
               eq(secondRawLower, secondRawLen, L"moofm", 5);
    }
    if (eq(starterLower, starterLen, L"there", 5)) {
        return eq(secondCompLower, secondCompLen, L"thao", 4) || eq(secondRawLower, secondRawLen, L"thao", 4) ||
               eq(secondRawLower, secondRawLen, L"ducj", 4) ||
               eq(secondRawLower, secondRawLen, L"hieenj", 6) ||
               eq(secondRawLower, secondRawLen, L"loaij", 5) ||
               eq(secondRawLower, secondRawLen, L"chaats", 6) ||
               eq(secondRawLower, secondRawLen, L"tichs", 5) ||
               eq(secondRawLower, secondRawLen, L"trangj", 6) ||
               eq(secondRawLower, secondRawLen, L"dieenj", 6) ||
               eq(secondRawLower, secondRawLen, L"leej", 4) ||
               eq(secondRawLower, secondRawLen, L"thuwcs", 6);
    }
    if (eq(starterLower, starterLen, L"last", 4)) {
        return eq(secondCompLower, secondCompLen, L"sau", 3) || eq(secondRawLower, secondRawLen, L"sau", 3) ||
               eq(secondRawLower, secondRawLen, L"nuwax", 5) ||
               eq(secondRawLower, secondRawLen, L"cawts", 5);
    }
    if (eq(starterLower, starterLen, L"best", 4)) {
        return eq(secondRawLower, secondRawLen, L"nhef", 4);
    }
    if (eq(starterLower, starterLen, L"test", 4)) {
        return eq(secondRawLower, secondRawLen, L"moong", 5) ||
               eq(secondRawLower, secondRawLen, L"ddits", 5);
    }
    if (eq(starterLower, starterLen, L"car", 3)) {
        return !(eq(secondRawLower, secondRawLen, L"is", 2) ||
                 eq(secondRawLower, secondRawLen, L"was", 3) ||
                 eq(secondRawLower, secondRawLen, L"has", 3) ||
                 eq(secondRawLower, secondRawLen, L"had", 3) ||
                 eq(secondRawLower, secondRawLen, L"will", 4) ||
                 eq(secondRawLower, secondRawLen, L"can", 3) ||
                 eq(secondRawLower, secondRawLen, L"must", 4) ||
                 eq(secondRawLower, secondRawLen, L"should", 6) ||
                 eq(secondRawLower, secondRawLen, L"would", 5) ||
                 eq(secondRawLower, secondRawLen, L"could", 5) ||
                 eq(secondRawLower, secondRawLen, L"are", 3) ||
                 eq(secondRawLower, secondRawLen, L"were", 4) ||
                 eq(secondRawLower, secondRawLen, L"in", 2) ||
                 eq(secondRawLower, secondRawLen, L"on", 2) ||
                 eq(secondRawLower, secondRawLen, L"at", 2) ||
                 eq(secondRawLower, secondRawLen, L"to", 2) ||
                 eq(secondRawLower, secondRawLen, L"from", 4) ||
                 eq(secondRawLower, secondRawLen, L"with", 4) ||
                 eq(secondRawLower, secondRawLen, L"for", 3) ||
                 eq(secondRawLower, secondRawLen, L"of", 2) ||
                 eq(secondRawLower, secondRawLen, L"and", 3) ||
                 eq(secondRawLower, secondRawLen, L"or", 2) ||
                 eq(secondRawLower, secondRawLen, L"park", 4) ||
                 eq(secondRawLower, secondRawLen, L"key", 3) ||
                 eq(secondRawLower, secondRawLen, L"keys", 4) ||
                 eq(secondRawLower, secondRawLen, L"door", 4) ||
                 eq(secondRawLower, secondRawLen, L"seat", 4) ||
                 eq(secondRawLower, secondRawLen, L"wash", 4) ||
                 eq(secondRawLower, secondRawLen, L"crash", 5) ||
                 eq(secondRawLower, secondRawLen, L"driver", 6) ||
                 eq(secondRawLower, secondRawLen, L"engine", 6) ||
                 eq(secondRawLower, secondRawLen, L"rental", 6) ||
                 eq(secondRawLower, secondRawLen, L"owner", 5));
    }
    // NOTE: "lost"/"down" compound heads are handled via m_lastWordWasLotCompoundHead /
    // m_lastWordWasDonCompoundHead flags, NOT here, because the preceding Vietnamese words
    // (e.g. "miếng", "hoa") are pure Vietnamese — never collision words — so
    // m_prevCollisionRawLen == 0 and this function is never reached for those pairs.
    return false;
}

bool isPostDigitTechnicalUnitSuffix(const wchar_t *lower, int len) {
    if (len < 2 || len > 5) return false;
    auto eq = [&](const wchar_t *lit, int litLen) {
        return len == litLen && std::wmemcmp(lower, lit, static_cast<size_t>(litLen)) == 0;
    };
    return eq(L"us", 2) || eq(L"as", 2) || eq(L"es", 2) || eq(L"is", 2) || eq(L"os", 2) ||
           eq(L"ex", 2) || eq(L"mos", 3) || eq(L"deg", 3) || eq(L"rad", 3) || eq(L"rem", 3) ||
           eq(L"sec", 3) || eq(L"min", 3) || eq(L"hrs", 3) || eq(L"yrs", 3) ||
           eq(L"degs", 4) || eq(L"rads", 4) || eq(L"rems", 4) || eq(L"secs", 4) ||
           eq(L"mins", 4) || eq(L"turn", 4) || eq(L"turns", 5);
}

int partitionMixedCaseSubwords(const wchar_t *raw, int rawLen, int segStarts[16], int segLens[16]) {
    if (rawLen < 4 || rawLen >= WindowsNativeEngine::kMaxWordTokens) return 0;
    bool hasUpper = false;
    bool hasLower = false;
    bool restAllLower = true;
    for (int i = 0; i < rawLen; ++i) {
        const wchar_t c = raw[i];
        if (c >= L'A' && c <= L'Z') {
            hasUpper = true;
            if (i > 0) restAllLower = false;
        } else if (c >= L'a' && c <= L'z') {
            hasLower = true;
        } else {
            return 0;
        }
    }
    if (!hasUpper || !hasLower) return 0;
    if (raw[0] >= L'A' && raw[0] <= L'Z' && restAllLower) return 0;

    int segCount = 0;
    int curStart = 0;
    int i = 0;

    int leadUpper = 0;
    while (leadUpper < rawLen && raw[leadUpper] >= L'A' && raw[leadUpper] <= L'Z') {
        ++leadUpper;
    }
    if (leadUpper >= 3 && leadUpper < rawLen && raw[leadUpper] >= L'a' && raw[leadUpper] <= L'z') {
        int splitAt = leadUpper - 1;
        if (leadUpper >= 4 && raw[leadUpper - 2] == L'D' && raw[leadUpper - 1] == L'D') {
            splitAt = leadUpper - 2;
        }
        if (splitAt >= 2) {
            segStarts[segCount] = 0;
            segLens[segCount] = splitAt;
            ++segCount;
            curStart = splitAt;
            i = splitAt;
        }
    }

    bool curSegHasVowel = false;
    for (; i < rawLen; ++i) {
        const wchar_t c = raw[i];
        const bool isUpper = (c >= L'A' && c <= L'Z');
        if (i > curStart && isUpper && (raw[i - 1] >= L'a' && raw[i - 1] <= L'z') && curSegHasVowel) {
            if (segCount >= 15) return 0;
            segStarts[segCount] = curStart;
            segLens[segCount] = i - curStart;
            ++segCount;
            curStart = i;
            curSegHasVowel = NativeEngineState::isAsciiBaseVowel(toLowerAscii(c));
        } else {
            if (NativeEngineState::isAsciiBaseVowel(toLowerAscii(c))) {
                curSegHasVowel = true;
            }
        }
    }
    if (curStart < rawLen) {
        if (segCount >= 16) return 0;
        segStarts[segCount] = curStart;
        segLens[segCount] = rawLen - curStart;
        ++segCount;
    }
    if (segCount < 2) return 0;
    for (int s = 0; s < segCount; ++s) {
        const int len = segLens[s];
        if (len < 2) return 0;
        const wchar_t *seg = raw + segStarts[s];
        bool allUpper = true;
        bool allLower = true;
        bool hasVowel = false;
        for (int j = 0; j < len; ++j) {
            const wchar_t c = seg[j];
            if (!(c >= L'A' && c <= L'Z')) allUpper = false;
            if (!(c >= L'a' && c <= L'z')) allLower = false;
            if (NativeEngineState::isAsciiBaseVowel(toLowerAscii(c))) hasVowel = true;
        }
        if (allUpper) continue;
        if (!hasVowel) return 0;
        if (s == 0 && allLower) continue;
        if (!(seg[0] >= L'A' && seg[0] <= L'Z')) return 0;
        const int tailStart = (len >= 3 && seg[0] == L'D' && seg[1] == L'D') ? 2 : 1;
        for (int j = tailStart; j < len; ++j) {
            if (!(seg[j] >= L'a' && seg[j] <= L'z')) return 0;
        }
    }
    return segCount;
}

int partitionVniMixedCaseSubwords(const wchar_t *raw, int rawLen, int segStarts[24], int segLens[24]) {
    if (rawLen < 4 || rawLen >= WindowsNativeEngine::kMaxWordTokens) return 0;
    auto isUpper = [](wchar_t c) { return c >= L'A' && c <= L'Z'; };
    auto isLower = [](wchar_t c) { return c >= L'a' && c <= L'z'; };
    auto isDigit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
    auto isVniLeadDigit = [&](wchar_t upperLetter, wchar_t digit) {
        if (upperLetter == L'D') return digit == L'9';
        if (NativeEngineState::isAsciiBaseVowel(toLowerAscii(upperLetter))) {
            return digit >= L'1' && digit <= L'8';
        }
        return false;
    };

    bool hasUpper = false;
    bool hasLower = false;
    bool hasInternalUpper = false;
    for (int i = 0; i < rawLen; ++i) {
        const wchar_t c = raw[i];
        if (isUpper(c)) {
            hasUpper = true;
            if (i > 0) hasInternalUpper = true;
        } else if (isLower(c)) {
            hasLower = true;
        } else if (!isDigit(c)) {
            return 0;
        }
    }
    if (!hasUpper || !hasLower || !hasInternalUpper) return 0;

    int segCount = 0;
    int pos = 0;
    while (pos < rawLen) {
        if (segCount >= 24) return 0;
        const wchar_t cur = raw[pos];
        if (isUpper(cur)) {
            int uEnd = pos;
            while (uEnd < rawLen && isUpper(raw[uEnd])) ++uEnd;
            const int uLen = uEnd - pos;

            if (uLen >= 3) {
                const bool stdSplit = (uEnd < rawLen && isLower(raw[uEnd]));
                bool vniDigitSplit = false;
                if (!stdSplit && uEnd < rawLen && isDigit(raw[uEnd]) &&
                    isVniLeadDigit(raw[uEnd - 1], raw[uEnd])) {
                    int dEnd = uEnd;
                    while (dEnd < rawLen && isDigit(raw[dEnd])) ++dEnd;
                    if (dEnd < rawLen && isLower(raw[dEnd])) {
                        vniDigitSplit = true;
                    }
                }
                if (stdSplit || vniDigitSplit) {
                    const int splitAt = uEnd - 1;
                    segStarts[segCount] = pos;
                    segLens[segCount] = splitAt - pos;
                    ++segCount;
                    pos = splitAt;
                    continue;
                }
            }

            if (uEnd == rawLen) {
                segStarts[segCount] = pos;
                segLens[segCount] = rawLen - pos;
                ++segCount;
                pos = rawLen;
                continue;
            }

            if (isDigit(raw[uEnd])) {
                int dEnd = uEnd;
                while (dEnd < rawLen && isDigit(raw[dEnd])) ++dEnd;
                const bool isCapitalizedVniLead =
                    uLen == 1 &&
                    isVniLeadDigit(raw[pos], raw[uEnd]) &&
                    dEnd < rawLen &&
                    isLower(raw[dEnd]);
                if (!isCapitalizedVniLead) {
                    segStarts[segCount] = pos;
                    segLens[segCount] = dEnd - pos;
                    ++segCount;
                    pos = dEnd;
                    continue;
                }
            } else if (uLen >= 2) {
                return 0;
            }

            int end = pos + 1;
            while (end < rawLen && !isUpper(raw[end])) ++end;
            segStarts[segCount] = pos;
            segLens[segCount] = end - pos;
            ++segCount;
            pos = end;
        } else if (isLower(cur) && segCount == 0) {
            int end = pos + 1;
            while (end < rawLen && !isUpper(raw[end])) ++end;
            if (end - pos < 2) return 0;
            segStarts[segCount] = pos;
            segLens[segCount] = end - pos;
            ++segCount;
            pos = end;
        } else {
            return 0;
        }
    }

    if (segCount < 2) return 0;
    for (int s = 0; s < segCount; ++s) {
        const int len = segLens[s];
        if (len < 1) return 0;
        const wchar_t *seg = raw + segStarts[s];
        bool hasLowerInSeg = false;
        bool hasVowel = false;
        for (int j = 0; j < len; ++j) {
            if (isLower(seg[j])) hasLowerInSeg = true;
            if (NativeEngineState::isAsciiBaseVowel(toLowerAscii(seg[j]))) hasVowel = true;
        }
        if (!hasLowerInSeg) {
            int upperCount = 0;
            while (upperCount < len && isUpper(seg[upperCount])) ++upperCount;
            if (upperCount < 1) return 0;
            if (s < segCount - 1 && upperCount < 2) return 0;
            continue;
        }
        if (len < 2 || !hasVowel) return 0;
        if (s == 0 && isLower(seg[0])) continue;
        if (!isUpper(seg[0])) return 0;
    }
    return segCount;
}

int partitionMixedCaseSubwordsForMethod(const wchar_t *raw, int rawLen, InputMethod method, int segStarts[24], int segLens[24]) {
    if (method == InputMethod::VNI) {
        return partitionVniMixedCaseSubwords(raw, rawLen, segStarts, segLens);
    }
    int telexStarts[16]{};
    int telexLens[16]{};
    const int count = partitionMixedCaseSubwords(raw, rawLen, telexStarts, telexLens);
    for (int i = 0; i < count; ++i) {
        segStarts[i] = telexStarts[i];
        segLens[i] = telexLens[i];
    }
    return count;
}

bool NativeEngineState::shouldRestoreRawEnglish() const {
    if (!m_smartBilingual || !hasVietnameseTransformation() || m_suppressEnglishRestoreAfterBackspace) return false;

    wchar_t rawLower[kMaxWordTokens]{};
    for (int i = 0; i < m_rawLen; ++i) {
        rawLower[i] = toLowerAscii(m_rawWord[i]);
    }

    if (m_afterDigit) {
        bool rawHasAsciiVowel = false;
        for (int i = 0; i < m_rawLen; ++i) {
            if (isAsciiBaseVowel(rawLower[i])) {
                rawHasAsciiVowel = true;
                break;
            }
        }
        const bool isCurrencyStrokeD =
            (m_rawLen == 2 && rawLower[0] == L'd' &&
             ((m_inputMethod == InputMethod::Telex && rawLower[1] == L'd') ||
              (m_inputMethod == InputMethod::VNI && rawLower[1] == L'9')));
        if ((!rawHasAsciiVowel && !isCurrencyStrokeD) ||
            isPostDigitTechnicalUnitSuffix(rawLower, m_rawLen)) {
            return true;
        }
    }

    if (m_rawLen == 3 && m_rawWord[0] == L'c' && m_rawWord[1] == L'o' && m_rawWord[2] == L's') {
        return m_mathContextWordsRemaining > 0 || m_precededByTechDelimiter ||
               m_pendingBoundaryCp == '(' || m_pendingBoundaryCp == '[';
    }

    if (m_inputMethod == InputMethod::Telex && isAsciiDigit(m_pendingBoundaryCp) &&
        !m_classicOrVniEscape && !m_telexToneEscape &&
        shouldRestoreRawBeforeTelexDigit(rawLower, m_rawLen)) {
        return true;
    }

    if (m_inputMethod == InputMethod::Telex &&
        (m_pendingBoundaryCp == '\'' || m_pendingBoundaryCp == 0x2019) &&
        !m_classicOrVniEscape && !m_telexToneEscape &&
        isApostropheContractionStem(rawLower, m_rawLen)) {
        return true;
    }

    if (m_inputMethod == InputMethod::Telex &&
        m_pendingBoundaryCp == '@' &&
        !m_classicOrVniEscape && !m_telexToneEscape) {
        return true;
    }

    if (m_rawLen == 4 && rawLower[0] == L'b' && rawLower[1] == L'e' && rawLower[2] == L'e' && rawLower[3] == L'n') {
        if (m_precededByTechDelimiter || m_pendingBoundaryCp == '_' || m_pendingBoundaryCp == '/' || m_pendingBoundaryCp == '.') {
            return true;
        }
        if (m_prevCollisionRawLen == 3 &&
            toLowerAscii(m_prevCollisionRaw[0]) == L'h' &&
            toLowerAscii(m_prevCollisionRaw[1]) == L'a' &&
            toLowerAscii(m_prevCollisionRaw[2]) == L's') {
            return true;
        }
        return m_beenPerfectWindowRemaining > 0;
    }

    if (m_nonAdjacentCircumflex && isPostCodaCircumflexEnglishWord(rawLower, m_rawLen)) {
        return true;
    }

    if (!isValidVietnameseSyllable()) {
        // Prevent mid-word raw VNI flicker on in-progress 'điê-' stems (d9ie -> đie instead of d9ie before '6').
        if (m_inputMethod == InputMethod::VNI && m_pendingBoundaryCp == 0 && !m_inSubwordEval &&
            m_literalTailLen == 0 && m_tokenLen == 3 &&
            m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4 &&
            m_tokens[1].baseLower == L'i' && m_tokens[1].shape == 0 &&
            m_tokens[2].baseLower == L'e' && m_tokens[2].shape == 0) {
            return false;
        }
        if (m_precededByLeadingSlash && isLeadingSlashCommandOrPathToken(rawLower, m_rawLen)) {
            return true;
        }
        if (m_classicOrVniEscape && !isExcludedTripleOrWwwEscape(rawLower, m_rawLen)) {
            return false;
        }
        if (m_telexToneEscape && !m_inVietnameseContext &&
            (isDefaultNoContextShortEnglishWord(rawLower, m_rawLen) ||
             (m_inEnglishContext && m_rawLen == 4 && rawLower[0] == L'm' && rawLower[1] == L'i' && rawLower[2] == L'x' && rawLower[3] == L'x'))) {
            return true;
        }
        if ((m_telexToneEscape || m_overflowLocked || isOpenSameVowelExtension() || isSingleModifiedVowelOverflow()) &&
            !m_precededByTechDelimiter &&
            m_pendingBoundaryCp != '[' &&
            m_pendingBoundaryCp != '_' &&
            m_pendingBoundaryCp != '.' &&
            m_pendingBoundaryCp != '/' &&
            !isUnconditionalEnglishWord(rawLower, m_rawLen) &&
            !isExtendedEnglishEscapeWord(rawLower, m_rawLen)) {
            return false;
        }
        return true;
    }

    const bool isIsaInVnContext =
        m_inVietnameseContext && m_rawLen == 3 &&
        rawLower[0] == L'i' && rawLower[1] == L's' && rawLower[2] == L'a';
    if (!isIsaInVnContext && isUnconditionalEnglishWord(rawLower, m_rawLen)) {
        // "lost", "most" and "down" are unconditional EXCEPT when preceded by a Vietnamese compound head
        bool allCapsRaw = (m_rawLen > 0);
        for (int i = 0; i < m_rawLen; ++i) {
            if (m_rawWord[i] < L'A' || m_rawWord[i] > L'Z') {
                allCapsRaw = false;
                break;
            }
        }
        if (m_rawLen == 4 && rawLower[0] == L'l' && rawLower[1] == L'o' && rawLower[2] == L's' && rawLower[3] == L't' && m_lastWordWasLotCompoundHead) {
            // fall through — don't restore, keep Vietnamese "lót"
        } else if (m_rawLen == 4 && rawLower[0] == L'm' && rawLower[1] == L'o' && rawLower[2] == L's' && rawLower[3] == L't' && (m_lastWordWasMotCompoundHead || (allCapsRaw && m_lastWordWasAllCapsVn))) {
            // fall through — don't restore, keep Vietnamese "mót" / "MÓT"
        } else if (m_rawLen == 4 && rawLower[0] == L'p' && rawLower[1] == L'i' && rawLower[2] == L's' && rawLower[3] == L't' && (allCapsRaw && m_lastWordWasAllCapsVn)) {
            // fall through — keep Vietnamese "PÍT" inside ALL-CAPS Vietnamese prose
        } else if (m_rawLen == 4 && rawLower[0] == L'd' && rawLower[1] == L'o' && rawLower[2] == L'w' && rawLower[3] == L'n' && m_lastWordWasDonCompoundHead) {
            // fall through — don't restore, keep Vietnamese "dơn"
        } else {
            return true;
        }
    }
    if (m_precededByLeadingSlash && isLeadingSlashCommandOrPathToken(rawLower, m_rawLen)) {
        return true;
    }
    if (!m_inVietnameseContext && isDefaultNoContextShortEnglishWord(rawLower, m_rawLen)) {
        if (!(m_rawLen == 2 && rawLower[0] == L'a' && rawLower[1] == L's' && m_lastWordWasAsCollocationHead)) {
            return true;
        }
    }
    if (m_prevCollisionRawLen > 0) {
        wchar_t prevLower[16]{};
        for (int i = 0; i < m_prevCollisionRawLen && i < 15; ++i) {
            prevLower[i] = toLowerAscii(m_prevCollisionRaw[i]);
        }
        if (isSpacePrefixStarter(prevLower, m_prevCollisionRawLen) &&
            (isDefaultNoContextShortEnglishWord(rawLower, m_rawLen) || isContextEnglishCollisionWord(rawLower, m_rawLen)) &&
            !isVietnameseCompoundContinuationAfterStarter(prevLower, m_prevCollisionRawLen, rawLower, m_rawLen, rawLower, m_rawLen)) {
            return true;
        }
    }
    if (!m_inVietnameseContext &&
        prefersEnglishByOrthographicCase(m_rawWord, rawLower, m_rawLen, m_tone, m_classicOrVniEscape || m_telexToneEscape, m_lastWordWasAllCapsVn || m_lastWordWasMotCompoundHead)) {
        return true;
    }
    if (isContextEnglishCollisionWord(rawLower, m_rawLen)) {
        if (m_precededByTechDelimiter) return true;
        if (m_pendingBoundaryCp == '_' || m_pendingBoundaryCp == '/' || m_pendingBoundaryCp == '.' ||
            (m_inputMethod == InputMethod::Telex && isAsciiDigit(m_pendingBoundaryCp) &&
             shouldRestoreRawBeforeTelexDigit(rawLower, m_rawLen))) return true;
        if (m_rawLen == 4 && rawLower[0] == L't' && rawLower[1] == L'u' && rawLower[2] == L'r' && rawLower[3] == L'n') {
            return !m_lastWordWasTunCollocationHead;
        }
        // "lost" → "lót" when preceded by a Vietnamese compound head (miếng, tấm, đệm, ...)
        if (m_rawLen == 4 && rawLower[0] == L'l' && rawLower[1] == L'o' && rawLower[2] == L's' && rawLower[3] == L't') {
            if (m_lastWordWasLotCompoundHead) return false;
        }
        // "most" → "mót" when preceded by a Vietnamese compound head (đi, nhặt, lượm, ...)
        if (m_rawLen == 4 && rawLower[0] == L'm' && rawLower[1] == L'o' && rawLower[2] == L's' && rawLower[3] == L't') {
            if (m_lastWordWasMotCompoundHead) return false;
        }
        // "down" → "dơn" when preceded by a Vietnamese compound head (hoa, cây, củ, ...)
        if (m_rawLen == 4 && rawLower[0] == L'd' && rawLower[1] == L'o' && rawLower[2] == L'w' && rawLower[3] == L'n') {
            if (m_lastWordWasDonCompoundHead) return false;
        }
        // "as" → "á" when preceded by a Vietnamese collocation / particle head (châu, chi, gì, vậy, ...)
        if (m_rawLen == 2 && rawLower[0] == L'a' && rawLower[1] == L's') {
            if (m_lastWordWasAsCollocationHead) return false;
        }
        if (m_rawLen == 3 && rawLower[0] == L's' && rawLower[1] == L'e' && rawLower[2] == L'x') {
            if (m_lastWordWasSexLoanwordHead) return true;
        }
        if (m_hadVietnameseInSentence && !m_lastWordWasEnglishAnchor &&
            m_rawLen == 3 && rawLower[0] == L'n' && rawLower[1] == L'o' && rawLower[2] == L's') {
            return false;
        }
        if (isSyntheticInflectionTrapWord(rawLower, m_rawLen)) {
            return m_lastWordWasEnglishAnchor;
        }
        if (m_inEnglishContext) return true;
    }
    return false;
}

bool NativeEngineState::tryComposeMixedCaseCompound(wchar_t *outBuf, int maxLen) const {
    const bool isVni = (m_inputMethod == InputMethod::VNI);
    if (m_inSubwordEval || (!m_smartBilingual && !isVni) ||
        (m_inputMethod != InputMethod::Telex && !isVni) ||
        m_precededByTechDelimiter || m_precededByLeadingSlash ||
        m_suppressEnglishRestoreAfterBackspace || isValidVietnameseSyllable()) {
        return false;
    }

    int segStarts[24]{};
    int segLens[24]{};
    const int segCount = partitionMixedCaseSubwordsForMethod(m_rawWord, m_rawLen, m_inputMethod, segStarts, segLens);
    if (segCount < 2) return false;

    wchar_t combined[kMaxWordTokens]{};
    int combinedLen = 0;
    bool compoundHasNonAscii = false;
    bool compoundRestoredEscapeSubword = false;
    bool prevSegWasEnglishWord = false;

    for (int s = 0; s < segCount; ++s) {
        const wchar_t *segPtr = m_rawWord + segStarts[s];
        const int segLen = segLens[s];
        bool segAllCapsOrDigits = true;
        for (int j = 0; j < segLen; ++j) {
            const bool okUpper = (segPtr[j] >= L'A' && segPtr[j] <= L'Z');
            const bool okDigit = (isVni && segPtr[j] >= L'0' && segPtr[j] <= L'9');
            if (!okUpper && !okDigit) {
                segAllCapsOrDigits = false;
                break;
            }
        }
        if (segAllCapsOrDigits) {
            if (combinedLen + segLen >= kMaxWordTokens) return false;
            for (int j = 0; j < segLen; ++j) {
                combined[combinedLen++] = segPtr[j];
            }
            prevSegWasEnglishWord = false;
            continue;
        }

        if (isVni && m_smartBilingual && !compoundHasNonAscii && prevSegWasEnglishWord) {
            int alphaLen = 0;
            while (alphaLen < segLen &&
                   ((segPtr[alphaLen] >= L'A' && segPtr[alphaLen] <= L'Z') ||
                    (segPtr[alphaLen] >= L'a' && segPtr[alphaLen] <= L'z'))) {
                ++alphaLen;
            }
            bool trailingDigitsOnly = (alphaLen < segLen);
            for (int j = alphaLen; j < segLen && trailingDigitsOnly; ++j) {
                if (segPtr[j] < L'0' || segPtr[j] > L'9') trailingDigitsOnly = false;
            }
            if (alphaLen >= 3 && trailingDigitsOnly) {
                if (combinedLen + segLen >= kMaxWordTokens) return false;
                for (int j = 0; j < segLen; ++j) combined[combinedLen++] = segPtr[j];
                prevSegWasEnglishWord = true;
                continue;
            }
        }

        wchar_t segLower[kMaxWordTokens]{};
        for (int j = 0; j < segLen; ++j) {
            segLower[j] = toLowerAscii(segPtr[j]);
        }
        if (!isVni) {
            if (isExtendedEnglishEscapeWord(segLower, segLen)) {
                compoundRestoredEscapeSubword = true;
            }
            if (isEnglishContextAnchor(segLower, segLen) || isSpacePrefixStarter(segLower, segLen)) {
                if (combinedLen + segLen >= kMaxWordTokens) return false;
                for (int j = 0; j < segLen; ++j) {
                    combined[combinedLen++] = segPtr[j];
                }
                continue;
            }
        }

        NativeEngineState sub{};
        sub.m_inputMethod = m_inputMethod;
        sub.m_grammarProfile = m_grammarProfile;
        sub.m_smartBilingual = m_smartBilingual;
        sub.m_modernOrthography = m_modernOrthography;
        sub.m_quickTelex = m_quickTelex;
        sub.m_extendedTelexW = m_extendedTelexW;
        sub.m_relaxedCoda = false;
        sub.m_inEnglishContext = !isVni;
        sub.m_lastWordWasEnglishAnchor = !isVni;
        sub.m_inSubwordEval = true;
        for (int j = 0; j < segLen; ++j) {
            sub.feedChar(static_cast<uint32_t>(segPtr[j]));
        }

        bool segHasNonAscii = false;
        for (int j = 0; j < sub.m_displayedLen; ++j) {
            if (sub.m_displayed[j] > 0x7F) {
                segHasNonAscii = true;
                break;
            }
        }
        if (segHasNonAscii) {
            if (!sub.isValidVietnameseSyllable(isVni)) {
                return false;
            }
            compoundHasNonAscii = true;
            prevSegWasEnglishWord = false;
        } else if (isVni) {
            bool isUntonedStopCoda = false;
            if (sub.m_tone == 0 && sub.m_tokenLen > 0) {
                int svStart = -1, svEnd = -1;
                bool sHasCoda = false;
                sub.findVowelCluster(svStart, svEnd, sHasCoda);
                if (svStart != -1 && sHasCoda) {
                    wchar_t scoda[16]{};
                    int scodaLen = 0;
                    for (int j = svEnd + 1; j < sub.m_tokenLen && scodaLen < 15; ++j) {
                        scoda[scodaLen++] = sub.m_tokens[j].baseLower;
                    }
                    isUntonedStopCoda = isStopCoda(scoda, scodaLen);
                }
            }
            prevSegWasEnglishWord = !sub.isValidVietnameseSyllable(true) || isUntonedStopCoda;
        }
        if (combinedLen + sub.m_displayedLen >= kMaxWordTokens) return false;
        for (int j = 0; j < sub.m_displayedLen; ++j) {
            combined[combinedLen++] = sub.m_displayed[j];
        }
    }

    if ((!compoundHasNonAscii && !compoundRestoredEscapeSubword) || combinedLen <= 0 || combinedLen >= maxLen) {
        return false;
    }
    for (int i = 0; i < combinedLen; ++i) {
        outBuf[i] = combined[i];
    }
    outBuf[combinedLen] = 0;
    return true;
}

int NativeEngineState::composeOutputWord(wchar_t *outBuf, int maxLen) const {
    if (tryComposeMixedCaseCompound(outBuf, maxLen)) {
        int len = 0;
        while (len < maxLen - 1 && outBuf[len] != 0) ++len;
        return len;
    }
    wchar_t rawLower[kMaxWordTokens]{};
    for (int i = 0; i < m_rawLen; ++i) {
        rawLower[i] = toLowerAscii(m_rawWord[i]);
    }
    if (allRawCharsAreW() ||
        (m_smartBilingual && m_nonAdjacentCircumflex && isPostCodaCircumflexEnglishWord(rawLower, m_rawLen)) ||
        (m_smartBilingual && hasVietnameseTransformation() && shouldRestoreRawEnglish())) {
        int n = (m_rawLen < maxLen - 1) ? m_rawLen : (maxLen - 1);
        for (int i = 0; i < n; ++i) outBuf[i] = m_rawWord[i];
        outBuf[n] = 0;
        return n;
    }

    int vStart = -1, vEnd = -1;
    bool hasCoda = false;
    findVowelCluster(vStart, vEnd, hasCoda);
    int toneIdx = (m_tone != 0) ? resolveToneTargetIndex(vStart, vEnd, hasCoda) : -1;

    bool unhornOpenU = false;
    if (vStart >= 0 && !hasCoda && (vEnd - vStart == 1) &&
        m_tokens[vStart].baseLower == L'u' && m_tokens[vStart].shape == 2 &&
        m_tokens[vEnd].baseLower == L'o' && m_tokens[vEnd].shape == 2 &&
        vStart < 16 &&
        !vielotus_vn_kernel::hasExplicitUHornBeforeO(m_rawWord, m_rawLen, m_inputMethod == InputMethod::VNI)) {
        wchar_t onsetLower[16]{};
        for (int i = 0; i < vStart; ++i) onsetLower[i] = m_tokens[i].baseLower;
        const bool hasStrokeD = (vStart > 0 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
        unhornOpenU = vielotus_vn_kernel::shouldUseOpenUnhornedUO(onsetLower, vStart, hasStrokeD);
    }

    int outLen = 0;
    for (int i = 0; i < m_tokenLen && outLen < maxLen - 1; ++i) {
        int t = (i == toneIdx) ? m_tone : 0;
        SyllableToken tok = m_tokens[i];
        if (unhornOpenU && i == vStart) {
            tok.shape = 0;
        } else if (i == 1 && m_tokenLen >= 3 && m_tokens[0].baseLower == L'q' &&
                   tok.baseLower == L'u' && tok.shape == 2 && isAsciiBaseVowel(m_tokens[2].baseLower)) {
            tok.shape = 0;
        }
        outBuf[outLen++] = renderTokenWithTone(tok, t);
    }
    for (int i = 0; i < m_literalTailLen && outLen < maxLen - 1; ++i) {
        outBuf[outLen++] = m_literalTail[i];
    }
    outBuf[outLen] = 0;
    return outLen;
}

bool NativeEngineState::applyTelexCharacter(wchar_t ch, wchar_t lowerCh, bool isUpper) {
    const bool hadPendingRejectedStopCodaTone = m_pendingRejectedStopCodaTone;
    m_pendingRejectedStopCodaTone = false;
    if (m_literalLock) return false;
    if (hadPendingRejectedStopCodaTone && m_tone == 0 && !m_telexToneEscape &&
        (lowerCh == L's' || lowerCh == L'j')) {
        bool stemHasVnShape = false;
        for (int i = 0; i < m_tokenLen; ++i) {
            if (m_tokens[i].shape != 0) { stemHasVnShape = true; break; }
        }
        wchar_t rawLowerTmp[kMaxWordTokens]{};
        for (int i = 0; i < m_rawLen; ++i) rawLowerTmp[i] = toLowerAscii(m_rawWord[i]);
        if (!m_smartBilingual || stemHasVnShape || !isUnconditionalEnglishWord(rawLowerTmp, m_rawLen)) {
            if (m_literalTailLen == 1) {
                m_literalTailLen = 0;
                m_literalTail[0] = 0;
                m_overflowLocked = false;
            } else if (m_literalTailLen == 0 && m_tokenLen >= 2) {
                --m_tokenLen;
            }
            m_tone = (lowerCh == L's') ? 1 : 5;
            m_lastToneKey = lowerCh;
            m_lastShapeKey = 0;
            m_shapeCancelledOnce = false;
            return true;
        }
    }
    if (m_literalTailLen > 0) {
        if (m_toneCancelledPlain && lowerCh != m_lastToneKey) {
            m_toneCancelledPlain = false;
        }
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = ch;
            m_literalTail[m_literalTailLen] = 0;
        }
        return true;
    }

    int vStart = -1, vEnd = -1;
    bool hasCoda = false;
    findVowelCluster(vStart, vEnd, hasCoda);

    // 1. Tone-Only 'z' (removes ONLY tone s/f/r/x/j, preserves ă/â/ê/ô/ơ/ư/đ)
    if (lowerCh == L'z') {
        if (m_tone != 0) {
            saveUndoSnapshot();
            m_tone = 0;
            m_lastToneKey = L'z';
            m_lastShapeKey = 0;
            return true;
        }
        if (hasVietnameseTransformation()) {
            if (hasCompoundUoOrStrokeD()) {
                m_overflowLocked = true;
            }
            if (m_lastToneKey == L'z') {
                m_telexToneEscape = true;
            }
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
            return true;
        }
        return false;
    }

    // 2. 'd' -> 'đ' and Stroke-D Cancellation ('duocwjd' -> 'được', 'được' + 'd' -> 'dược')
    if (lowerCh == L'd') {
        if (m_shapeCancelledOnce && m_lastShapeKey == L'd') {
            if (hasCompoundUoOrStrokeD() || isValidVietnameseSyllable()) {
                m_overflowLocked = true;
            }
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
            return true;
        }
        if (vStart == -1 && m_tokenLen >= 1 && m_tokens[m_tokenLen - 1].baseLower == L'd') {
            if (m_tokens[m_tokenLen - 1].shape == 0) {
                m_tokens[m_tokenLen - 1].shape = 4;
                m_lastShapeKey = L'd';
                m_lastToneKey = 0;
                return true;
            } else if (m_tokens[m_tokenLen - 1].shape == 4 && m_lastShapeKey == L'd') {
                m_tokens[m_tokenLen - 1].shape = 0;
                m_literalLock = true;
                m_classicOrVniEscape = true;
                m_escapeLockTokenLen = m_tokenLen + 1;
                return false;
            }
        }
        if (m_tokenLen > 0 && m_tokens[0].baseLower == L'd' && vStart == 1) {
            wchar_t codaStr[16]{};
            int codaLen = 0;
            bool codaOnlyConsonants = true;
            for (int i = vEnd + 1; i < m_tokenLen; ++i) {
                if (isAsciiBaseVowel(m_tokens[i].baseLower)) {
                    codaOnlyConsonants = false;
                    break;
                }
                if (codaLen < 15) codaStr[codaLen++] = m_tokens[i].baseLower;
            }
            const bool validCoda = !hasCoda || (codaOnlyConsonants && isValidFinalCoda(codaStr, codaLen));
            if (validCoda) {
                bool hasVnFeature = (m_tone != 0);
                for (int i = vStart; i <= vEnd; ++i) {
                    if (m_tokens[i].shape != 0) hasVnFeature = true;
                }
                if (!hasVnFeature && (vEnd - vStart + 1) >= 2 &&
                    m_tokens[vStart].baseLower == L'u' && m_tokens[vStart + 1].baseLower == L'o') {
                    hasVnFeature = true;
                }
                const bool allowPlainPostCodaStrokeD =
                    (hasCoda ? m_tokenLen >= 3 : (!m_smartBilingual && m_tokenLen >= 2)) &&
                    !m_shapeCancelledOnce && !m_nonAdjacentCircumflex;
                const bool isPendingDie =
                    (vEnd - vStart == 1) && m_tokens[vStart].baseLower == L'i' &&
                    m_tokens[vStart + 1].baseLower == L'e' && m_tokens[vStart + 1].shape == 0 && hasCoda;
                const bool isPendingDieu =
                    (vEnd - vStart == 2) && m_tokens[vStart].baseLower == L'i' &&
                    m_tokens[vStart + 1].baseLower == L'e' && m_tokens[vStart + 1].shape == 0 &&
                    m_tokens[vStart + 2].baseLower == L'u' && !hasCoda;
                const bool isPendingDeu =
                    !m_smartBilingual && (vEnd - vStart == 1) && m_tokens[vStart].baseLower == L'e' &&
                    m_tokens[vStart].shape == 0 && m_tokens[vStart + 1].baseLower == L'u' && !hasCoda;
                const bool isPendingPalatalPlainE =
                    !m_smartBilingual &&
                    ((vStart == vEnd && m_tokens[vStart].baseLower == L'e' && m_tokens[vStart].shape == 0) ||
                     (vEnd - vStart == 1 && m_tokens[vStart].baseLower == L'u' && m_tokens[vStart].shape == 0 &&
                      m_tokens[vStart + 1].baseLower == L'e' && m_tokens[vStart + 1].shape == 0)) &&
                    (m_tokenLen - (vEnd + 1) == 2) &&
                    m_tokens[m_tokenLen - 1].baseLower == L'h' &&
                    (m_tokens[m_tokenLen - 2].baseLower == L'n' || m_tokens[m_tokenLen - 2].baseLower == L'c');
                if (m_tokens[0].shape == 0 && (hasVnFeature || allowPlainPostCodaStrokeD) && !m_nonAdjacentCircumflex) {
                    wchar_t rawLower[kMaxWordTokens]{};
                    for (int i = 0; i < m_rawLen; ++i) rawLower[i] = toLowerAscii(m_rawWord[i]);
                    const bool isEnglishDoubleVowelD =
                        (m_rawLen == 4 && rawLower[0] == L'd' && rawLower[3] == L'd' &&
                         ((rawLower[1] == L'e' && rawLower[2] == L'e') ||
                          (rawLower[1] == L'o' && rawLower[2] == L'o')));
                    if (!m_smartBilingual ||
                        (!isEnglishDoubleVowelD &&
                         !isUnconditionalEnglishWord(rawLower, m_rawLen) &&
                         !isContextEnglishCollisionWord(rawLower, m_rawLen))) {
                        m_tokens[0].shape = 4;
                        if (hasVnFeature || isValidVietnameseSyllable() || isPendingDie || isPendingDieu || isPendingDeu || isPendingPalatalPlainE) {
                            m_lastShapeKey = L'd';
                            m_shapeCancelledOnce = false;
                            return true;
                        }
                        m_tokens[0].shape = 0;
                    }
                } else if (m_tokens[0].shape == 4 && (hasVnFeature || isValidVietnameseSyllable())) {
                    saveUndoSnapshot();
                    m_tokens[0].shape = 0;
                    m_lastShapeKey = L'd';
                    m_shapeCancelledOnce = true;
                    m_overflowLocked = true;
                    if (!hasCoda && !hasVnFeature && m_rawLen >= 4 &&
                        toLowerAscii(m_rawWord[m_rawLen - 2]) == L'd') {
                        if (m_literalTailLen < kMaxWordTokens - 1) {
                            m_literalTail[m_literalTailLen++] = ch;
                            m_literalTail[m_literalTailLen] = 0;
                        }
                    }
                    return true;
                }
            }
        }
        return false;
    }

    // 3. Circumflex 'a' -> 'â', 'e' -> 'ê', 'o' -> 'ô' AND Vowel-Shape Cancellation (088fc45)
    if (lowerCh == L'a' || lowerCh == L'e' || lowerCh == L'o') {
        // If we already cancelled a vowel shape once on the immediately preceding key, the 2nd extra press appends literally!
        if (m_shapeCancelledOnce && m_lastShapeKey == lowerCh) {
            if (hasCompoundUoOrStrokeD() || isValidVietnameseSyllable()) {
                m_overflowLocked = true;
            }
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
            return true;
        }

        // Mutual exclusion reshape: 'trương'/'trường'/'được' + 'o' -> 'truông'/'truồng'/'đuộc' (ươ -> uô)
        if (lowerCh == L'o' && vStart != -1) {
            for (int i = vStart; i < vEnd; ++i) {
                if (m_tokens[i].baseLower == L'u' && m_tokens[i].shape == 2 &&
                    m_tokens[i + 1].baseLower == L'o' && m_tokens[i + 1].shape == 2) {
                    saveUndoSnapshot();
                    m_tokens[i].shape = 0;
                    m_tokens[i + 1].shape = 1;
                    if (!hasCoda || isValidVietnameseSyllable()) {
                        m_lastShapeKey = L'o';
                        m_lastToneKey = 0;
                        m_shapeCancelledOnce = false;
                        m_uHornFromOwnW = false;
                        return true;
                    }
                    m_tokens[i].shape = 2;
                    m_tokens[i + 1].shape = 2;
                    m_hasUndoSnapshot = false;
                    break;
                }
            }
            // Single 'ơ' + 'o' -> 'ô' (e.g. 'cơ' + 'o' -> 'cô', 'hơn' + 'o' -> 'hôn', 'hớn' + 'o' -> 'hốn')
            for (int i = vStart; i <= vEnd; ++i) {
                if (m_tokens[i].baseLower == L'o' && m_tokens[i].shape == 2) {
                    saveUndoSnapshot();
                    m_tokens[i].shape = 1;
                    if (!hasCoda || isValidVietnameseSyllable()) {
                        m_lastShapeKey = L'o';
                        m_lastToneKey = 0;
                        m_shapeCancelledOnce = false;
                        return true;
                    }
                    m_tokens[i].shape = 2;
                    m_hasUndoSnapshot = false;
                    break;
                }
            }
        }

        // Mutual exclusion reshape: 'căn'/'cắm' + 'a' -> 'cân'/'cấm' (ă -> â)
        if (lowerCh == L'a' && vStart != -1) {
            for (int i = vStart; i <= vEnd; ++i) {
                if (m_tokens[i].baseLower == L'a' && m_tokens[i].shape == 3) {
                    saveUndoSnapshot();
                    m_tokens[i].shape = 1;
                    if (!hasCoda || isValidVietnameseSyllable()) {
                        m_lastShapeKey = L'a';
                        m_lastToneKey = 0;
                        m_shapeCancelledOnce = false;
                        return true;
                    }
                    m_tokens[i].shape = 3;
                    m_hasUndoSnapshot = false;
                    break;
                }
            }
        }

        // Check if vowel in vStart..vEnd already has circumflex (shape == 1) for lowerCh:
        if (vStart != -1 && !(hasCoda && m_tone != 0) && !(m_relaxedCodaExpanded && hasCoda)) {
            const bool isContiguousDouble = (m_rawLen >= 2 && toLowerAscii(m_rawWord[m_rawLen - 2]) == lowerCh);
            for (int i = vStart; i <= vEnd; ++i) {
                if (m_tokens[i].baseLower == lowerCh && m_tokens[i].shape == 1) {
                    if (!hasCoda && m_tone == 0 && i == m_tokenLen - 1 && m_lastShapeKey == lowerCh && isContiguousDouble) {
                        m_tokens[i].shape = 0;
                        m_literalLock = true;
                        m_classicOrVniEscape = true;
                        m_escapeLockTokenLen = m_tokenLen + 1;
                        return false;
                    }
                    if (!hasCoda && m_tone != 0 && i == m_tokenLen - 1 && m_nonAdjacentCircumflex) {
                        if (lowerCh == L'a' && i > vStart && m_tokens[i - 1].baseLower == L'u') {
                            m_tokens[i].shape = 0;
                            m_overflowLocked = true;
                            if (m_literalTailLen + 2 < kMaxWordTokens) {
                                m_literalTail[m_literalTailLen++] = ch;
                                m_literalTail[m_literalTailLen++] = ch;
                                m_literalTail[m_literalTailLen] = 0;
                            }
                            return true;
                        }
                        return false;
                    }
                    saveUndoSnapshot();
                    m_tokens[i].shape = 0;
                    m_lastShapeKey = lowerCh;
                    m_shapeCancelledOnce = true;
                    return true;
                }
            }
        }

        bool hasPriorCircumflexOrBreve = false;
        if (vStart != -1) {
            for (int i = vStart; i <= vEnd; ++i) {
                if (m_tokens[i].shape == 1 || m_tokens[i].shape == 3 ||
                    ((lowerCh == L'a' || lowerCh == L'e') && m_tokens[i].shape == 2)) {
                    hasPriorCircumflexOrBreve = true;
                    break;
                }
            }
        }

        // Adjacent vowel doubling (Including late vowel modification after tone: 'đẻ' + 'e' -> 'để', 'đó' + 'o' -> 'đố', 'cá' + 'a' -> 'cấ', 'chuaran' -> 'chuẩn', 'biesen' -> 'biến', 'buofong' -> 'buồng', 'huese' -> 'huế')
        if (!hasPriorCircumflexOrBreve && m_tokenLen > 0 && m_tokens[m_tokenLen - 1].baseLower == lowerCh && m_tokens[m_tokenLen - 1].shape == 0) {
            const bool isContiguousDouble = (m_rawLen >= 2 && toLowerAscii(m_rawWord[m_rawLen - 2]) == lowerCh);
            const bool allowLateDiphthongCirc =
                (vEnd > vStart && m_tokenLen >= 2 &&
                 vielotus_vn_kernel::isOpenDiphthongLateCircumflexEligible(
                     m_tokens[m_tokenLen - 2].baseLower,
                     m_tokens[m_tokenLen - 1].baseLower,
                     m_tokens[m_tokenLen - 1].shape,
                     lowerCh));
            if (!(vEnd > vStart && m_tone != 0 && !isContiguousDouble && !allowLateDiphthongCirc)) {
                m_tokens[m_tokenLen - 1].shape = 1;
                m_lastShapeKey = lowerCh;
                m_lastToneKey = 0;
                m_shapeCancelledOnce = false;
                if (!isContiguousDouble) {
                    m_nonAdjacentCircumflex = true;
                }
                return true;
            }
        }

        // Non-adjacent SEN Flex circumflex (e.g. 'ama' -> 'âm', 'eme' -> 'êm', 'cana' -> 'cân', 'toiso' -> 'tối')
        // For codaless diphthongs/triphthongs, restrict strictly to falling offglides (`au+a`, `ay+a`, `eu+e`, `oi+o`)
        // so `khoao` / `khoeo` / `ngoao` / `ngoeo` never collapse into invalid `ôa` / `ôe`.
        if (!hasPriorCircumflexOrBreve && vStart != -1 && (hasCoda || vEnd > vStart)) {
            wchar_t codaStr[16]{};
            int codaLen = 0;
            for (int i = vEnd + 1; i < m_tokenLen && codaLen < 15; ++i) {
                codaStr[codaLen++] = m_tokens[i].baseLower;
            }
            if (isValidFinalCoda(codaStr, codaLen)) {
                const int maxCircIdx = hasCoda ? vEnd : (vEnd - 1);
                for (int i = vStart; i <= maxCircIdx; ++i) {
                    if (m_tokens[i].baseLower == lowerCh && m_tokens[i].shape == 0 &&
                        (hasCoda ||
                         (i == vEnd - 1 &&
                          vielotus_vn_kernel::isValidDeferredOffglideCircumflex(
                              lowerCh, m_tokens[i].baseLower, m_tokens[vEnd].baseLower)))) {
                        m_tokens[i].shape = 1;
                        m_lastShapeKey = lowerCh;
                        m_lastToneKey = 0;
                        m_shapeCancelledOnce = false;
                        m_nonAdjacentCircumflex = true;
                        return true;
                    }
                }
            }
        }

        // If 'o' follows standalone 'w' + ('f') + 'u' ('trwfuong' / 'trwuong' -> 'trường' / 'trương')
        if (lowerCh == L'o' && vStart != -1 && (vEnd - vStart == 1) &&
            m_tokens[vStart].baseLower == L'u' && m_tokens[vStart].shape == 2 &&
            m_tokens[vEnd].baseLower == L'u' && m_tokens[vEnd].shape == 0 && m_uHornFromOwnW) {
            m_tokens[vEnd] = SyllableToken{ L'o', isUpper, 2 };
            m_lastShapeKey = 0;
            m_lastToneKey = 0;
            m_shapeCancelledOnce = false;
            return true;
        }
        return false;
    }

    // 4. Horn / Breve 'w' AND Vowel-Shape Cancellation (những + w -> nhũng, được + w -> đuọc, chứng + w -> chúng, trường + w -> truòng, cử + w -> củ, cửa + w -> của)
    if (lowerCh == L'w') {
        if (m_shapeCancelledOnce && m_lastShapeKey == L'w') {
            if (hasCompoundUoOrStrokeD() || isValidVietnameseSyllable()) {
                m_overflowLocked = true;
            }
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
            return true;
        }

        if (vStart != -1) {
            // Absorb 2nd 'w' in 'dduwowng' / 'buwsowm' / 'muwfowi' ('ư' got horn from 1st 'w', then 'o' was typed and upgraded to 'ươ', then user immediately typed 'w' for 'ơ' before coda/offglide)
            if (!hasCoda && vEnd == m_tokenLen - 1) {
                for (int i = vStart; i < vEnd; ++i) {
                    if (m_tokens[i].baseLower == L'u' && m_tokens[i].shape == 2 &&
                        m_tokens[i + 1].baseLower == L'o' && m_tokens[i + 1].shape == 2 &&
                        (i + 1 == vEnd) && m_uHornFromOwnW && m_lastShapeKey != L'w') {
                        m_uHornFromOwnW = false;
                        m_lastShapeKey = L'w';
                        return true;
                    }
                }
            }

            bool alreadyHasHornOrBreve = false;
            for (int i = vStart; i <= vEnd; ++i) {
                if (m_tokens[i].shape == 2 || m_tokens[i].shape == 3) {
                    alreadyHasHornOrBreve = true;
                    break;
                }
            }
            // Compound 'uo' / 'ưo' / 'uơ' -> 'ươ'
            for (int i = vStart; i < vEnd; ++i) {
                if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'o') {
                    if (m_tokens[i].shape != 2 || m_tokens[i + 1].shape != 2) {
                        m_tokens[i].shape = 2;
                        m_tokens[i + 1].shape = 2;
                        m_lastShapeKey = L'w';
                        m_lastToneKey = 0;
                        m_shapeCancelledOnce = false;
                        m_uHornFromOwnW = false;
                        return true;
                    }
                }
            }

            // Mutual exclusion reshape: 'cân'/'cấm' + 'w' -> 'căn'/'cắm', 'côn'/'đuộc' + 'w' -> 'cơn'/'được'
            if (!(hasCoda && m_tone != 0 && m_nonAdjacentCircumflex)) {
                for (int i = vStart; i <= vEnd; ++i) {
                    if (m_tokens[i].baseLower == L'a' && m_tokens[i].shape == 1) {
                        saveUndoSnapshot();
                        m_tokens[i].shape = 3;
                        if (!hasCoda || isValidVietnameseSyllable()) {
                            m_lastShapeKey = L'w';
                            m_lastToneKey = 0;
                            m_shapeCancelledOnce = false;
                            return true;
                        }
                        m_tokens[i].shape = 1;
                        m_hasUndoSnapshot = false;
                        break;
                    }
                    if (m_tokens[i].baseLower == L'o' && m_tokens[i].shape == 1) {
                        saveUndoSnapshot();
                        const bool hasPrevU = (i > vStart && m_tokens[i - 1].baseLower == L'u');
                        const int prevUShape = hasPrevU ? m_tokens[i - 1].shape : 0;
                        if (hasPrevU) m_tokens[i - 1].shape = 2;
                        m_tokens[i].shape = 2;
                        if (!hasCoda || isValidVietnameseSyllable()) {
                            m_lastShapeKey = L'w';
                            m_lastToneKey = 0;
                            m_shapeCancelledOnce = false;
                            m_uHornFromOwnW = false;
                            return true;
                        }
                        if (hasPrevU) m_tokens[i - 1].shape = prevUShape;
                        m_tokens[i].shape = 1;
                        m_hasUndoSnapshot = false;
                        break;
                    }
                }
            }

            if (alreadyHasHornOrBreve) {
                // Immediate double 'ww' at word start ('ww' -> 'w', 'wwus' -> 'wus')
                if (m_rawLen == 2 && (m_rawWord[0] == L'w' || m_rawWord[0] == L'W')) {
                    m_tokenLen = 0;
                    m_literalLock = true;
                    m_classicOrVniEscape = true;
                    m_escapeLockTokenLen = 1;
                    return false;
                }
                // Classic open untoned single or compound vowel ('oww' -> 'ow', 'tuoww' -> 'tuow', 'muaww' -> 'muaw', 'cuuww' -> 'cuuw', 'hoaww' -> 'hoaw', 'huouww' -> 'huouw', 'tww' -> 'tw', 'nhww' -> 'nhw')
                const bool isContiguousDoubleW = (m_rawLen >= 2 && toLowerAscii(m_rawWord[m_rawLen - 2]) == L'w');
                if (!hasCoda && m_tone == 0 && m_lastShapeKey == L'w' && isContiguousDoubleW) {
                    const bool isSyntheticUHorn =
                        (vStart == vEnd && vStart == m_tokenLen - 1 &&
                         m_tokens[vStart].baseLower == L'u' && m_uHornFromOwnW && m_rawLen >= 3 &&
                         (toLowerAscii(m_rawWord[m_rawLen - 3]) != L'u' ||
                          (vStart == 2 && m_tokens[0].baseLower == L'q' && m_tokens[1].baseLower == L'u')));
                    if (isSyntheticUHorn) {
                        --m_tokenLen;
                    } else {
                        for (int i = vStart; i <= vEnd; ++i) {
                            if (m_tokens[i].shape == 2 || m_tokens[i].shape == 3) {
                                m_tokens[i].shape = 0;
                            }
                        }
                    }
                    m_literalLock = true;
                    m_classicOrVniEscape = true;
                    m_escapeLockTokenLen = m_tokenLen + 1;
                    m_uHornFromOwnW = false;
                    return false;
                }
                // Policy 3B+ Semantic Saturation: on completed closed/offglide Vietnamese syllables
                // (e.g. 'được' + 'w' -> 'đượcw', 'trưởng' + 'w' -> 'trưởngw', 'người' + 'w' -> 'ngườiw', 'cửa' + 'w' -> 'cửaw'),
                // lock the syllable stem and emit literal 'w' without stripping horn/breve so Backspace restores 'được'/'trưởng'.
                // Mirror Swift SyllableCandidateResolver: do NOT lock overflow when the untoned non-đ closed stem before 'w'
                // is itself an English collision/lexicon word (e.g. 'down' + 'w' -> 'downw', 'downward', never 'dơnw'/'dơnward').
                const bool stemWasValidVn = rawWordStartsNonW() && isValidVietnameseSyllable();
                if ((hasCoda || vEnd > vStart) && stemWasValidVn) {
                    bool isEnglishUntonedHornBreveCodaStem = false;
                    if (m_smartBilingual && hasCoda && m_tone == 0 && !hasCompoundUoOrStrokeD() && m_rawLen >= 2) {
                        wchar_t stemLower[kMaxWordTokens]{};
                        const int stemRawLen = m_rawLen - 1;
                        for (int i = 0; i < stemRawLen; ++i) {
                            stemLower[i] = toLowerAscii(m_rawWord[i]);
                        }
                        isEnglishUntonedHornBreveCodaStem =
                            isUnconditionalEnglishWord(stemLower, stemRawLen) ||
                            isContextEnglishCollisionWord(stemLower, stemRawLen);
                    }
                    if (!isEnglishUntonedHornBreveCodaStem) {
                        m_telexToneEscape = true;
                        m_overflowLocked = true;
                    }
                    if (m_literalTailLen < kMaxWordTokens - 1) {
                        m_literalTail[m_literalTailLen++] = ch;
                        m_literalTail[m_literalTailLen] = 0;
                    }
                    return true;
                }
                // Strip horn/breve on open single-vowel stems while preserving tone, and emit literal 'w' on valid Vietnamese stems
                saveUndoSnapshot();
                for (int i = vStart; i <= vEnd; ++i) {
                    if (m_tokens[i].shape == 2 || m_tokens[i].shape == 3) {
                        m_tokens[i].shape = 0;
                    }
                }
                m_lastShapeKey = L'w';
                m_lastToneKey = 0;
                m_shapeCancelledOnce = true;
                m_uHornFromOwnW = false;
                if (stemWasValidVn) {
                    m_telexToneEscape = true;
                    if (hasCompoundUoOrStrokeD()) {
                        m_overflowLocked = true;
                    }
                    if (m_literalTailLen < kMaxWordTokens - 1) {
                        m_literalTail[m_literalTailLen++] = ch;
                        m_literalTail[m_literalTailLen] = 0;
                    }
                }
                return true;
            }

            // 'oa' + 'w' -> 'oă'
            for (int i = vStart; i < vEnd; ++i) {
                if (m_tokens[i].baseLower == L'o' && m_tokens[i + 1].baseLower == L'a' && m_tokens[i + 1].shape == 0) {
                    m_tokens[i + 1].shape = 3;
                    m_lastShapeKey = L'w';
                    m_lastToneKey = 0;
                    m_shapeCancelledOnce = false;
                    return true;
                }
            }

            // 'uu' + 'w' -> 'ưu' (e.g. 'cuuws' -> 'cứu', 'huuw' -> 'hưu', 'luuw' -> 'lưu')
            for (int i = vStart; i < vEnd; ++i) {
                if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'u' && m_tokens[i].shape == 0) {
                    m_tokens[i].shape = 2;
                    m_lastShapeKey = L'w';
                    m_lastToneKey = 0;
                    m_shapeCancelledOnce = false;
                    m_uHornFromOwnW = true;
                    return true;
                }
            }

            // Open 'ua' + 'w' -> 'ưa' (e.g. 'muaw' -> 'mưa', 'cuaw' -> 'cưa', 'uaw' -> 'ưa'; standalone 'ưa' + coda reshapes to 'uă' + coda in feedChar)
            if (!hasCoda) {
                for (int i = vStart; i < vEnd; ++i) {
                    if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'a' &&
                        m_tokens[i].shape == 0 && m_tokens[i + 1].shape == 0) {
                        m_tokens[i].shape = 2;
                        m_lastShapeKey = L'w';
                        m_lastToneKey = 0;
                        m_shapeCancelledOnce = false;
                        m_uHornFromOwnW = true;
                        return true;
                    }
                }
            }

            // Single 'a' -> 'ă', 'o' -> 'ơ', 'u' -> 'ư'
            for (int i = vEnd; i >= vStart; --i) {
                if (m_tokens[i].baseLower == L'a' && m_tokens[i].shape == 0) {
                    m_tokens[i].shape = 3;
                    m_lastShapeKey = L'w';
                    m_lastToneKey = 0;
                    m_shapeCancelledOnce = false;
                    return true;
                }
                if (m_tokens[i].baseLower == L'o' && m_tokens[i].shape == 0) {
                    m_tokens[i].shape = 2;
                    m_lastShapeKey = L'w';
                    m_lastToneKey = 0;
                    m_shapeCancelledOnce = false;
                    return true;
                }
                if (m_tokens[i].baseLower == L'u' && m_tokens[i].shape == 0) {
                    m_tokens[i].shape = 2;
                    m_lastShapeKey = L'w';
                    m_lastToneKey = 0;
                    m_shapeCancelledOnce = false;
                    m_uHornFromOwnW = true;
                    return true;
                }
            }
            return false;
        } else {
            // No vowel yet: standalone 'w' -> 'ư' if at start or after valid Vietnamese initial
            wchar_t initStr[16]{};
            int initLen = 0;
            for (int i = 0; i < m_tokenLen && initLen < 15; ++i) {
                initStr[initLen++] = m_tokens[i].baseLower;
            }
            bool hasStrokeD = (m_tokenLen == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
            bool isSingleOnsetPreVowelToneBeforeW = (m_preVowelTone && m_tokenLen == 1 && m_lastToneKey == L's' && m_tokens[0].baseLower != L's');
            if ((!hasStrokeD || m_extendedTelexW) && !isSingleOnsetPreVowelToneBeforeW &&
                isValidInitialOnset(initStr, initLen, hasStrokeD && m_extendedTelexW) &&
                m_tokenLen < kMaxWordTokens) {
                m_tokens[m_tokenLen++] = SyllableToken{ L'u', isUpper, 2 };
                m_lastShapeKey = L'w';
                m_lastToneKey = 0;
                m_shapeCancelledOnce = false;
                m_uHornFromOwnW = true;
                return true;
            }
            return false;
        }
    }

    // 5. Tone keys: s (1), f (2), r (3), x (4), j (5)
    int targetTone = 0;
    switch (lowerCh) {
    case L's': targetTone = 1; break;
    case L'f': targetTone = 2; break;
    case L'r': targetTone = 3; break;
    case L'x': targetTone = 4; break;
    case L'j': targetTone = 5; break;
    default: break;
    }

    if (targetTone != 0 && vStart != -1) {
        wchar_t codaStr[16]{};
        int codaLen = 0;
        for (int i = vEnd + 1; i < m_tokenLen; ++i) {
            if (isAsciiBaseVowel(m_tokens[i].baseLower)) return false;
            if (codaLen < 15) codaStr[codaLen++] = m_tokens[i].baseLower;
        }
        bool expandedPendingG = false;
        if (m_relaxedCoda && codaLen == 1 && codaStr[0] == L'g' && m_tokenLen < kMaxWordTokens) {
            codaStr[0] = L'n';
            codaStr[1] = L'g';
            codaLen = 2;
            expandedPendingG = true;
        }
        wchar_t effectiveCoda[16]{};
        int effectiveCodaLen = codaLen;
        const bool isEthnicDakLakK =
            codaLen == 1 && codaStr[0] == L'k' && (vEnd == vStart) &&
            m_tokens[vStart].baseLower == L'a' && m_tokens[vStart].shape == 3 &&
            ((vStart == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4) ||
             (vStart == 1 && m_tokens[0].baseLower == L'l'));
        if (m_relaxedCoda && codaLen == 1 && codaStr[0] == L'h' &&
            !(m_rawLen >= 3 && toLowerAscii(m_rawWord[m_rawLen - 3]) == L's' && toLowerAscii(m_rawWord[m_rawLen - 2]) == L'h')) {
            effectiveCoda[0] = L'n';
            effectiveCoda[1] = L'h';
            effectiveCodaLen = 2;
        } else if (isEthnicDakLakK ||
                   (m_relaxedCoda && codaLen == 1 && codaStr[0] == L'k' &&
                    !(m_rawLen >= 3 && toLowerAscii(m_rawWord[m_rawLen - 3]) == L's' && toLowerAscii(m_rawWord[m_rawLen - 2]) == L'k'))) {
            effectiveCoda[0] = L'c';
            effectiveCodaLen = 1;
        } else {
            for (int i = 0; i < codaLen; ++i) effectiveCoda[i] = codaStr[i];
        }
        if (!isValidFinalCoda(effectiveCoda, effectiveCodaLen)) {
            return false;
        }
        if (!vielotus_vn_kernel::isLegalToneForStopCoda(isStopCoda(effectiveCoda, effectiveCodaLen), targetTone)) {
            if (m_tone == 0) {
                m_pendingRejectedStopCodaTone = true;
            }
            return false;
        }
        if (expandedPendingG) {
            const bool gUpper = m_tokens[m_tokenLen - 1].isUpper;
            m_tokens[m_tokenLen - 1] = SyllableToken{ L'n', gUpper, 0 };
            m_tokens[m_tokenLen++] = SyllableToken{ L'g', gUpper, 0 };
            m_relaxedCodaExpanded = true;
        }

        bool hasConsonantOnsetOrShape = (vStart > 0) || m_shapeCancelledOnce || (m_inVietnameseContext && m_tokenLen >= 2);
        if (!hasConsonantOnsetOrShape) {
            for (int i = 0; i < m_tokenLen; ++i) {
                if (m_tokens[i].shape != 0) {
                    hasConsonantOnsetOrShape = true;
                    break;
                }
            }
        }
        if (m_tone == targetTone && m_toneRetainedFromBackspace) {
            m_toneRetainedFromBackspace = false;
            m_lastToneKey = lowerCh;
            m_lastShapeKey = 0;
            return true;
        }
        const bool validStemBeforeCancel = isValidVietnameseSyllable();
        const bool canCancelTone = (m_tone == targetTone) &&
                                   (m_lastToneKey == lowerCh || (hasConsonantOnsetOrShape && validStemBeforeCancel));
        if (m_tone == targetTone && !canCancelTone) {
            return false;
        }
        if (canCancelTone) {
            saveUndoSnapshot();
            m_tone = 0;
            m_toneRetainedFromBackspace = false;
            if (validStemBeforeCancel && rawWordStartsNonW()) {
                m_telexToneEscape = true;
            }
            bool hasModifiedShape = m_shapeCancelledOnce;
            for (int i = 0; i < m_tokenLen; ++i) {
                if (m_tokens[i].shape != 0) {
                    hasModifiedShape = true;
                    break;
                }
            }
            m_toneCancelledPlain = !hasModifiedShape;
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
            return true;
        }

        m_tone = targetTone;
        m_toneRetainedFromBackspace = false;
        m_lastToneKey = lowerCh;
        m_lastShapeKey = 0;
        m_shapeCancelledOnce = false;
        return true;
    }

    // SEN Flex pre-vowel tone (e.g. "tseet" -> "tết", "rrung rrinh" -> "rủng rỉnh"):
    // tone key typed right after initial consonant before vowel
    const bool allowPreVowelR = (lowerCh == L'r' && m_tokenLen == 1 && m_tokens[0].baseLower == L'r');
    if (m_grammarProfile == 1 && targetTone != 0 && (lowerCh != L'r' || allowPreVowelR) && vStart == -1 && m_tokenLen > 0 && m_tone == 0) {
        wchar_t initStr[16]{};
        int initLen = 0;
        for (int i = 0; i < m_tokenLen && initLen < 15; ++i) {
            initStr[initLen++] = m_tokens[i].baseLower;
        }
        bool hasStrokeD = (m_tokenLen == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
        if (!hasStrokeD && isValidInitialOnset(initStr, initLen, false) && !(initLen == 1 && initStr[0] == L'p' && lowerCh == L's')) {
            m_tone = targetTone;
            m_lastToneKey = lowerCh;
            m_preVowelTone = true;
            return true;
        }
    }

    // Quick Telex onset shortcuts (cc=ch, gg=gi, qq=qu)
    if (m_quickTelex && vStart == -1 && m_tokenLen == 1 && m_tokens[0].shape == 0 && m_tokens[0].baseLower == lowerCh) {
        if (lowerCh == L'c' && m_tokenLen < kMaxWordTokens) {
            m_tokens[m_tokenLen++] = SyllableToken{ L'h', false, 0 };
            return true;
        }
        if (lowerCh == L'g' && m_tokenLen < kMaxWordTokens) {
            m_tokens[m_tokenLen++] = SyllableToken{ L'i', false, 0 };
            return true;
        }
        if (lowerCh == L'q' && m_tokenLen < kMaxWordTokens) {
            m_tokens[m_tokenLen++] = SyllableToken{ L'u', false, 0 };
            return true;
        }
    }

    return false;
}

bool NativeEngineState::applyVniCharacter(wchar_t ch) {
    const bool hadPendingRejectedStopCodaTone = m_pendingRejectedStopCodaTone;
    m_pendingRejectedStopCodaTone = false;
    if (m_literalLock) return false;
    if (ch < L'0' || ch > L'9') return false;

    if (hadPendingRejectedStopCodaTone && m_tone == 0 && (ch == L'1' || ch == L'5')) {
        bool stemHasVnShape = false;
        for (int i = 0; i < m_tokenLen; ++i) {
            if (m_tokens[i].shape != 0) { stemHasVnShape = true; break; }
        }
        if (!m_smartBilingual || stemHasVnShape) {
            if (m_literalTailLen == 1) {
                m_literalTailLen = 0;
                m_literalTail[0] = 0;
                m_overflowLocked = false;
            } else if (m_literalTailLen == 0 && m_tokenLen >= 2) {
                --m_tokenLen;
            }
            m_classicOrVniEscape = false;
            m_vniNumericTailLocked = false;
            m_tone = static_cast<int>(ch - L'0');
            m_lastToneKey = ch;
            m_lastShapeKey = 0;
            m_shapeCancelledOnce = false;
            return true;
        }
    }

    if (m_vniNumericTailLocked) {
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = ch;
            m_literalTail[m_literalTailLen] = 0;
        }
        return true;
    }

    // Layer 2: 1-step Tone-Replace Rollback for consecutive numeric suffixes (e.g. D9a5t123 -> Đạt123, viet65123 -> việt123, co2123 -> cò123)
    if (m_vniPendingToneReplace) {
        m_tone = m_vniPreReplaceTone;
        m_lastToneKey = (m_tone > 0) ? static_cast<wchar_t>(L'0' + m_tone) : 0;
        const wchar_t prevDigit = m_vniPendingToneReplaceDigit;
        m_vniPendingToneReplace = false;
        m_vniPreReplaceTone = 0;
        m_vniPendingToneReplaceDigit = 0;
        m_hasUndoSnapshot = false;
        m_classicOrVniEscape = true;
        m_vniNumericTailLocked = true;
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = prevDigit;
        }
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = ch;
        }
        m_literalTail[m_literalTailLen] = 0;
        return true;
    }

    int vStart = -1, vEnd = -1;
    bool hasCoda = false;
    findVowelCluster(vStart, vEnd, hasCoda);

    if (m_literalTailLen > 0) {
        int litStrokeD = -1;
        if (ch == L'9' && m_tokenLen > 0) {
            if (vStart == -1) {
                for (int i = m_tokenLen - 1; i >= 0; --i) {
                    if (m_tokens[i].baseLower == L'd' && m_tokens[i].shape == 4) {
                        litStrokeD = i;
                        break;
                    }
                }
            } else if (m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4) {
                litStrokeD = 0;
            }
        }
        if (ch == L'9' && litStrokeD != -1) {
            saveUndoSnapshot();
            m_tokens[litStrokeD].shape = 0;
            m_lastShapeKey = L'9';
            m_shapeCancelledOnce = true;
        } else if (ch == L'6' && vStart != -1) {
            bool cancelled = false;
            for (int i = vStart; i <= vEnd; ++i) {
                wchar_t b = m_tokens[i].baseLower;
                if ((b == L'a' || b == L'e' || b == L'o') && m_tokens[i].shape == 1) {
                    if (!cancelled) {
                        saveUndoSnapshot();
                        cancelled = true;
                    }
                    m_tokens[i].shape = 0;
                }
            }
            if (cancelled) {
                m_lastShapeKey = L'6';
                m_shapeCancelledOnce = true;
            }
        } else if (ch == L'7' && vStart != -1) {
            bool cancelled = false;
            for (int i = vStart; i <= vEnd; ++i) {
                wchar_t b = m_tokens[i].baseLower;
                if ((b == L'o' || b == L'u') && m_tokens[i].shape == 2) {
                    if (!cancelled) {
                        saveUndoSnapshot();
                        cancelled = true;
                    }
                    m_tokens[i].shape = 0;
                }
            }
            if (cancelled) {
                m_lastShapeKey = L'7';
                m_shapeCancelledOnce = true;
            }
        } else if (ch == L'8' && vStart != -1) {
            bool cancelled = false;
            for (int i = vStart; i <= vEnd; ++i) {
                if (m_tokens[i].baseLower == L'a' && m_tokens[i].shape == 3) {
                    if (!cancelled) {
                        saveUndoSnapshot();
                        cancelled = true;
                    }
                    m_tokens[i].shape = 0;
                }
            }
            if (cancelled) {
                m_lastShapeKey = L'8';
                m_shapeCancelledOnce = true;
            }
        } else if (ch >= L'1' && ch <= L'5' && m_tone == static_cast<int>(ch - L'0')) {
            saveUndoSnapshot();
            m_tone = 0;
            m_lastToneKey = 0;
        }
        m_classicOrVniEscape = true;
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = ch;
            m_literalTail[m_literalTailLen] = 0;
        }
        return true;
    }

    const bool stemWasValidVn = isValidVietnameseSyllable();

    if (ch == L'0') {
        if (m_tone != 0) {
            saveUndoSnapshot();
            m_tone = 0;
            m_lastToneKey = 0;
            return true;
        }
        return false;
    }

    if (ch == L'9') {
        int targetD = -1;
        if (vStart == -1) {
            for (int i = m_tokenLen - 1; i >= 0; --i) {
                if (m_tokens[i].baseLower == L'd') {
                    // Only stroke consonant-only 'd'/'D' at index 0 (d9, D9, d9t, d9c) or index 1
                    // of a non-doubled abbreviation (sd9t -> sđt, bd9s -> bđs, hd9nd -> hđnd);
                    // keep trailing 'D' in acronyms like SSD9, HDD9, DVD9 literal.
                    if (i == 0 || (i == 1 && m_tokens[0].baseLower != L'd')) {
                        targetD = i;
                    }
                    break;
                }
            }
            if (targetD == -1) {
                for (int i = m_tokenLen - 1; i >= 0; --i) {
                    if (m_tokens[i].baseLower == L'd' && m_tokens[i].shape == 4) {
                        targetD = i;
                        break;
                    }
                }
            }
        } else if (m_tokenLen > 0 && m_tokens[0].baseLower == L'd') {
            targetD = 0;
        }
        if (targetD != -1) {
            if (vStart != -1) {
                wchar_t coda9[16]{};
                int coda9Len = 0;
                for (int i = vEnd + 1; i < m_tokenLen; ++i) {
                    if (isAsciiBaseVowel(m_tokens[i].baseLower)) return false;
                    if (coda9Len < 15) coda9[coda9Len++] = m_tokens[i].baseLower;
                }
                if (!isValidFinalCoda(coda9, coda9Len)) {
                    const bool isEthnicK = (coda9Len == 1 && coda9[0] == L'k' && vEnd == vStart && m_tokens[vStart].baseLower == L'a');
                    if (!isEthnicK && !(m_relaxedCoda && coda9Len == 1 && (coda9[0] == L'g' || coda9[0] == L'h' || coda9[0] == L'k'))) {
                        return false;
                    }
                }
            }
            if (m_tokens[targetD].shape == 0) {
                m_tokens[targetD].shape = 4;
                m_lastShapeKey = L'9';
                m_shapeCancelledOnce = false;
                return true;
            } else if (m_tokens[targetD].shape == 4) {
                if (!stemWasValidVn) return false;
                saveUndoSnapshot();
                m_tokens[targetD].shape = 0;
                m_lastShapeKey = L'9';
                m_shapeCancelledOnce = true;
                m_classicOrVniEscape = true;
                if (m_literalTailLen < kMaxWordTokens - 1) {
                    m_literalTail[m_literalTailLen++] = ch;
                    m_literalTail[m_literalTailLen] = 0;
                }
                return true;
            }
        }
        return false;
    }

    if (vStart == -1) return false;

    // Validate Vietnamese initial onset, single contiguous vowel cluster, and coda before consuming
    // VNI vowel/tone digits so mixed alphanumeric identifiers (Win11, iPhone6, Java8, Chrome6, Pass123, ĐatTP123)
    // keep their digits intact.
    {
        wchar_t initStr[16]{};
        int initLen = 0;
        const bool hasStrokeD = (m_tokenLen > 0 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
        for (int i = 0; i < vStart && initLen < 15; ++i) {
            initStr[initLen++] = m_tokens[i].baseLower;
        }
        const bool isEthnicKr = (initLen == 2 && initStr[0] == L'k' && initStr[1] == L'r');
        const bool isQBeforeU = (initLen == 1 && initStr[0] == L'q' && vStart == 1 && m_tokens[1].baseLower == L'u');
        if (!isValidInitialOnset(initStr, initLen, hasStrokeD) && !isEthnicKr && !isQBeforeU) {
            return false;
        }
        wchar_t codaCheck[16]{};
        int codaCheckLen = 0;
        for (int i = vEnd + 1; i < m_tokenLen; ++i) {
            if (isAsciiBaseVowel(m_tokens[i].baseLower)) return false;
            if (codaCheckLen < 15) codaCheck[codaCheckLen++] = m_tokens[i].baseLower;
        }
        bool codaOk = isValidFinalCoda(codaCheck, codaCheckLen);
        if (!codaOk && codaCheckLen == 1) {
            const bool isEthnicK =
                codaCheck[0] == L'k' && (vEnd == vStart) &&
                m_tokens[vStart].baseLower == L'a' &&
                ((vStart == 1 && m_tokens[0].baseLower == L'd') || (vStart == 1 && m_tokens[0].baseLower == L'l'));
            if (isEthnicK || (m_relaxedCoda && (codaCheck[0] == L'g' || codaCheck[0] == L'h' || codaCheck[0] == L'k'))) {
                codaOk = true;
            }
        }
        if (!codaOk) {
            return false;
        }
    }

    if (m_shapeCancelledOnce && m_lastShapeKey == ch) {
        if (!stemWasValidVn) return false;
        m_classicOrVniEscape = true;
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = ch;
            m_literalTail[m_literalTailLen] = 0;
        }
        return true;
    }

    if (ch == L'6') {
        // Mutual exclusion reshape: 'trương'/'trường' + '6' -> 'truông'/'truồng' (ươ -> uô)
        for (int i = vStart; i < vEnd; ++i) {
            if (m_tokens[i].baseLower == L'u' && m_tokens[i].shape == 2 &&
                m_tokens[i + 1].baseLower == L'o' && m_tokens[i + 1].shape == 2) {
                saveUndoSnapshot();
                m_tokens[i].shape = 0;
                m_tokens[i + 1].shape = 1;
                if (!hasCoda || isValidVietnameseSyllable()) {
                    m_lastShapeKey = L'6';
                    m_shapeCancelledOnce = false;
                    m_uHornFromOwnW = false;
                    return true;
                }
                m_tokens[i].shape = 2;
                m_tokens[i + 1].shape = 2;
                m_hasUndoSnapshot = false;
                break;
            }
        }
        // Mutual exclusion reshape: 'cơn' + '6' -> 'côn', 'căn' + '6' -> 'cân'
        if (!(hasCoda && m_tone != 0)) {
            for (int i = vStart; i <= vEnd; ++i) {
                if ((m_tokens[i].baseLower == L'o' && m_tokens[i].shape == 2) ||
                    (m_tokens[i].baseLower == L'a' && m_tokens[i].shape == 3)) {
                    saveUndoSnapshot();
                    m_tokens[i].shape = 1;
                    m_lastShapeKey = L'6';
                    m_shapeCancelledOnce = false;
                    return true;
                }
            }
        }
        // Vowel-shape cancellation: 'không' + '6' -> 'khong6', 'quyết' + '6' -> 'quyét6'
        for (int i = vStart; i <= vEnd; ++i) {
            wchar_t b = m_tokens[i].baseLower;
            if ((b == L'a' || b == L'e' || b == L'o') && m_tokens[i].shape == 1) {
                if (!stemWasValidVn) return false;
                saveUndoSnapshot();
                m_tokens[i].shape = 0;
                m_lastShapeKey = L'6';
                m_shapeCancelledOnce = true;
                m_classicOrVniEscape = true;
                if (m_literalTailLen < kMaxWordTokens - 1) {
                    m_literalTail[m_literalTailLen++] = ch;
                    m_literalTail[m_literalTailLen] = 0;
                }
                return true;
            }
        }
        for (int i = vEnd; i >= vStart; --i) {
            wchar_t b = m_tokens[i].baseLower;
            if ((b == L'a' || b == L'e' || b == L'o') && m_tokens[i].shape != 1) {
                m_tokens[i].shape = 1;
                m_lastShapeKey = L'6';
                m_shapeCancelledOnce = false;
                return true;
            }
        }
        return false;
    }

    if (ch == L'7') {
        for (int i = vStart; i < vEnd; ++i) {
            if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'o') {
                if (m_tokens[i].shape != 2 || m_tokens[i + 1].shape != 2) {
                    m_tokens[i].shape = 2;
                    m_tokens[i + 1].shape = 2;
                    m_lastShapeKey = L'7';
                    m_shapeCancelledOnce = false;
                    m_uHornFromOwnW = false;
                    return true;
                } else {
                    // Absorb constructive 2nd '7' in 'bu7o7c1' / 'bu7o7i3' (parity with Telex 'buwow')
                    if (!hasCoda && (i + 1 == vEnd) && vEnd == m_tokenLen - 1 &&
                        m_uHornFromOwnW && m_lastShapeKey != L'7') {
                        m_uHornFromOwnW = false;
                        m_lastShapeKey = L'7';
                        return true;
                    }
                    if (!stemWasValidVn) return false;
                    // Cancel 'ươ' + '7' -> 'uo7' (e.g. 'trường' + '7' -> 'truòng7')
                    saveUndoSnapshot();
                    m_tokens[i].shape = 0;
                    m_tokens[i + 1].shape = 0;
                    m_lastShapeKey = L'7';
                    m_shapeCancelledOnce = true;
                    m_uHornFromOwnW = false;
                    m_classicOrVniEscape = true;
                    if (m_literalTailLen < kMaxWordTokens - 1) {
                        m_literalTail[m_literalTailLen++] = ch;
                        m_literalTail[m_literalTailLen] = 0;
                    }
                    return true;
                }
            }
        }
        for (int i = vStart; i <= vEnd; ++i) {
            wchar_t b = m_tokens[i].baseLower;
            if ((b == L'o' || b == L'u') && m_tokens[i].shape == 2) {
                if (!stemWasValidVn) return false;
                saveUndoSnapshot();
                m_tokens[i].shape = 0;
                m_lastShapeKey = L'7';
                m_shapeCancelledOnce = true;
                m_uHornFromOwnW = false;
                m_classicOrVniEscape = true;
                if (m_literalTailLen < kMaxWordTokens - 1) {
                    m_literalTail[m_literalTailLen++] = ch;
                    m_literalTail[m_literalTailLen] = 0;
                }
                return true;
            }
        }
        // 'uu' + '7' -> 'ưu' (e.g. 'buu7' -> 'bưu', 'cuu71' -> 'cứu', parity with Telex 'cuuw')
        for (int i = vStart; i < vEnd; ++i) {
            if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'u' && m_tokens[i].shape == 0) {
                m_tokens[i].shape = 2;
                m_lastShapeKey = L'7';
                m_shapeCancelledOnce = false;
                m_uHornFromOwnW = true;
                return true;
            }
        }
        for (int i = vEnd; i >= vStart; --i) {
            wchar_t b = m_tokens[i].baseLower;
            if ((b == L'o' || b == L'u') && m_tokens[i].shape != 2) {
                m_tokens[i].shape = 2;
                m_lastShapeKey = L'7';
                m_shapeCancelledOnce = false;
                m_uHornFromOwnW = (b == L'u');
                return true;
            }
        }
        return false;
    }

    if (ch == L'8') {
        for (int i = vStart; i <= vEnd; ++i) {
            if (m_tokens[i].baseLower == L'a' && m_tokens[i].shape == 3) {
                if (!stemWasValidVn) return false;
                saveUndoSnapshot();
                m_tokens[i].shape = 0;
                m_lastShapeKey = L'8';
                m_shapeCancelledOnce = true;
                m_classicOrVniEscape = true;
                if (m_literalTailLen < kMaxWordTokens - 1) {
                    m_literalTail[m_literalTailLen++] = ch;
                    m_literalTail[m_literalTailLen] = 0;
                }
                return true;
            }
        }
        for (int i = vEnd; i >= vStart; --i) {
            if (m_tokens[i].baseLower == L'a' && m_tokens[i].shape != 3) {
                m_tokens[i].shape = 3;
                m_lastShapeKey = L'8';
                m_shapeCancelledOnce = false;
                return true;
            }
        }
        return false;
    }

    if (ch >= L'1' && ch <= L'5') {
        int targetTone = ch - L'0';
        wchar_t codaStr[16]{};
        int codaLen = 0;
        for (int i = vEnd + 1; i < m_tokenLen; ++i) {
            if (isAsciiBaseVowel(m_tokens[i].baseLower)) return false;
            if (codaLen < 15) codaStr[codaLen++] = m_tokens[i].baseLower;
        }
        bool expandedPendingG = false;
        if (m_relaxedCoda && codaLen == 1 && codaStr[0] == L'g' && m_tokenLen < kMaxWordTokens) {
            codaStr[0] = L'n';
            codaStr[1] = L'g';
            codaLen = 2;
            expandedPendingG = true;
        }
        wchar_t effectiveCoda[16]{};
        int effectiveCodaLen = codaLen;
        const bool isEthnicDakLakK =
            codaLen == 1 && codaStr[0] == L'k' && (vEnd == vStart) &&
            m_tokens[vStart].baseLower == L'a' && m_tokens[vStart].shape == 3 &&
            ((vStart == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4) ||
             (vStart == 1 && m_tokens[0].baseLower == L'l'));
        if (m_relaxedCoda && codaLen == 1 && codaStr[0] == L'h' &&
            !(m_rawLen >= 3 && toLowerAscii(m_rawWord[m_rawLen - 3]) == L's' && toLowerAscii(m_rawWord[m_rawLen - 2]) == L'h')) {
            effectiveCoda[0] = L'n';
            effectiveCoda[1] = L'h';
            effectiveCodaLen = 2;
        } else if (isEthnicDakLakK ||
                   (m_relaxedCoda && codaLen == 1 && codaStr[0] == L'k' &&
                    !(m_rawLen >= 3 && toLowerAscii(m_rawWord[m_rawLen - 3]) == L's' && toLowerAscii(m_rawWord[m_rawLen - 2]) == L'k'))) {
            effectiveCoda[0] = L'c';
            effectiveCodaLen = 1;
        } else {
            for (int i = 0; i < codaLen; ++i) effectiveCoda[i] = codaStr[i];
        }
        if (!isValidFinalCoda(effectiveCoda, effectiveCodaLen)) {
            return false;
        }
        if (!vielotus_vn_kernel::isLegalToneForStopCoda(isStopCoda(effectiveCoda, effectiveCodaLen), targetTone)) {
            if (m_tone == 0) {
                m_pendingRejectedStopCodaTone = true;
            }
            return false;
        }
        if (expandedPendingG) {
            const bool gUpper = m_tokens[m_tokenLen - 1].isUpper;
            m_tokens[m_tokenLen - 1] = SyllableToken{ L'n', gUpper, 0 };
            m_tokens[m_tokenLen++] = SyllableToken{ L'g', gUpper, 0 };
            m_relaxedCodaExpanded = true;
        }
        if (m_tone == targetTone && m_lastToneKey == ch) {
            saveUndoSnapshot();
            m_tone = 0;
            m_lastToneKey = 0;
            m_classicOrVniEscape = true;
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
            return true;
        }
        if (m_tone != 0 && m_tone != targetTone) {
            m_vniPendingToneReplace = true;
            m_vniPreReplaceTone = m_tone;
            m_vniPendingToneReplaceDigit = ch;
        } else {
            m_vniPendingToneReplace = false;
            m_vniPreReplaceTone = 0;
            m_vniPendingToneReplaceDigit = 0;
        }
        m_tone = targetTone;
        m_lastToneKey = ch;
        return true;
    }

    return false;
}

int32_t NativeEngineState::emitIncrementalReplacement(const wchar_t *priorDisplayed, int priorLen, const wchar_t *newDisplayed, int newLen) {
    int commonPrefix = 0;
    const int minLen = (priorLen < newLen) ? priorLen : newLen;
    while (commonPrefix < minLen && priorDisplayed[commonPrefix] == newDisplayed[commonPrefix]) {
        ++commonPrefix;
    }

    m_lastBackspaces = static_cast<int32_t>(priorLen - commonPrefix);
    encodeWideToUtf8(newDisplayed + commonPrefix, newLen - commonPrefix, m_lastTextUtf8, kMaxUtf8Bytes);
    return static_cast<int32_t>(Action::Replace);
}

int32_t NativeEngineState::feedChar(uint32_t codepoint) {
    if (m_typingLanguage != TypingLanguage::Vietnamese) {
        return feedLatinChar(codepoint);
    }
    if (m_inUriSchemeToken) {
        if (isWhitespaceBoundary(codepoint)) {
            clearUriSchemeState();
            clearDotPrefixState();
        } else {
            ++m_uriTokenCharsAfterTrigger;
            m_armedAfterSpace = false;
            m_rearmAfterSpaceEligible = false;
            m_rearmAfterSpacePendingIdleBs = false;
            m_lastBackspaces = 0;
            m_lastTextUtf8[0] = '\0';
            m_lastCommitDiffBackspaces = 0;
            m_lastCommitDiffTextUtf8[0] = '\0';
            return static_cast<int32_t>(Action::PassThrough);
        }
    }
    const bool wasArmedAfterSpace = m_armedAfterSpace;
    const bool wasPendingIdleBs = m_rearmAfterSpacePendingIdleBs;
    if (m_macroUndoArmed) {
        m_macroUndoArmed = false;
        m_macroUndoRawLen = 0;
        m_macroUndoRaw[0] = 0;
        m_macroUndoDeleteUnits = 0;
    }
    if (m_armedAfterSpace) {
        m_armedAfterSpace = false;
        m_hasUndoSnapshot = false;
    }
    if (m_rearmAfterSpacePendingIdleBs) {
        m_rearmAfterSpacePendingIdleBs = false;
    }

    if (isWordBoundaryDelimiter(codepoint)) {
        const bool wasInLeadingSlash = m_precededByLeadingSlash;
        m_pendingBoundaryCp = codepoint;
        if (m_displayedLen > 0) {
            int32_t act = commitWord();
            m_afterDigit = false;
            m_pendingBoundaryCp = 0;
            m_precededByLeadingSlash = (codepoint == '/' && wasInLeadingSlash);
            m_precededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
            if (codepoint == '/' || codepoint == '\\' || codepoint == '_') {
                m_precededByTechDelimiter = true;
            } else if (codepoint == ' ' || codepoint == '\t' || codepoint == '\n' || codepoint == '\r') {
                m_precededByTechDelimiter = false;
            }
            if (codepoint == '.' || codepoint == '!' || codepoint == '?' || codepoint == '\n' || codepoint == '\r') {
                m_inVietnameseContext = false;
                m_hadVietnameseInSentence = false;
                m_lastWordWasEnglishAnchor = false;
                m_mathContextWordsRemaining = 0;
                m_beenPerfectWindowRemaining = 0;
                m_apostrophePrefixKind = 0;
                m_apostropheAuxWasInitial = false;
                m_beenAuxWasClauseInitial = false;
                m_beenExpectingInvertedNoun = false;
                m_prevWordWasEnglishSubject = false;
            } else if (codepoint == ',' || codepoint == ';' || codepoint == ':') {
                m_beenPerfectWindowRemaining = 0;
                m_apostrophePrefixKind = 0;
                m_apostropheAuxWasInitial = false;
                m_beenAuxWasClauseInitial = false;
                m_beenExpectingInvertedNoun = false;
                m_prevWordWasEnglishSubject = false;
            }
            return act;
        }
        m_rearmAfterSpaceEligible = false;
        m_afterDigit = false;
        m_pendingBoundaryCp = 0;
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionRawLen = 0;
        clearDotPrefixState();
        if (isWhitespaceBoundary(codepoint)) {
            clearUriSchemeState();
        } else if (codepoint == '/') {
            if (m_uriSchemeStage == 1) {
                m_uriSchemeStage = 2;
            } else if (m_uriSchemeStage == 2) {
                m_inUriSchemeToken = true;
                m_uriTokenCharsAfterTrigger = 0;
                m_uriSchemeStage = 0;
            } else {
                m_uriSchemeStage = 0;
            }
        } else {
            m_uriSchemeStage = 0;
        }
        m_precededByLeadingSlash = (codepoint == '/');
        m_precededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
        if (codepoint == '/' || codepoint == '\\' || codepoint == '_') {
            m_precededByTechDelimiter = true;
        } else if (codepoint == ' ' || codepoint == '\t' || codepoint == '\n' || codepoint == '\r') {
            m_precededByTechDelimiter = false;
        }
        if (codepoint == '.' || codepoint == '!' || codepoint == '?' || codepoint == '\n' || codepoint == '\r') {
            m_inVietnameseContext = false;
            m_hadVietnameseInSentence = false;
            m_lastWordWasEnglishAnchor = false;
            m_mathContextWordsRemaining = 0;
            m_beenPerfectWindowRemaining = 0;
            m_apostrophePrefixKind = 0;
            m_apostropheAuxWasInitial = false;
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
            m_prevWordWasEnglishSubject = false;
        } else if (codepoint == ',' || codepoint == ';' || codepoint == ':') {
            m_beenPerfectWindowRemaining = 0;
            m_apostrophePrefixKind = 0;
            m_apostropheAuxWasInitial = false;
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
            m_prevWordWasEnglishSubject = false;
        }
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::PassThrough);
    }

    const bool isVniDigitCandidate = (m_inputMethod == InputMethod::VNI && isAsciiDigit(codepoint) && m_tokenLen > 0 && !m_literalLock);
    if (!isAsciiAlpha(codepoint) && !isVniDigitCandidate) {
        if (wasArmedAfterSpace && !wasPendingIdleBs && m_displayedLen == 0 &&
            m_inputMethod == InputMethod::VNI && isAsciiDigit(codepoint) && m_undoTokenLen > 0) {
            m_rearmAfterSpacePendingIdleBs = true;
            m_afterDigit = true;
            m_precededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
            m_precededByLeadingSlash = false;
            m_lastBackspaces = 0;
            m_lastTextUtf8[0] = '\0';
            return static_cast<int32_t>(Action::PassThrough);
        }
        if (m_inputMethod == InputMethod::Telex && isAsciiDigit(codepoint) && m_displayedLen > 0) {
            m_pendingBoundaryCp = codepoint;
            const bool needsDigitRestore = m_smartBilingual && hasVietnameseTransformation() && shouldRestoreRawEnglish();
            if (needsDigitRestore) {
                int32_t act = commitWord();
                m_pendingBoundaryCp = 0;
                m_afterDigit = true;
                m_precededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
                m_precededByLeadingSlash = false;
                return act;
            }
            m_pendingBoundaryCp = 0;
        }
        if (m_inputMethod == InputMethod::Telex && codepoint == '@' && m_displayedLen > 0 &&
            m_smartBilingual && hasVietnameseTransformation()) {
            m_pendingBoundaryCp = codepoint;
            int32_t act = commitWord();
            m_pendingBoundaryCp = 0;
            m_afterDigit = false;
            m_precededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
            m_precededByTechDelimiter = true;
            m_precededByLeadingSlash = false;
            clearUriSchemeState();
            clearDotPrefixState();
            return act;
        }
        if (isComposing()) {
            clearWordState();
        }
        clearUriSchemeState();
        clearDotPrefixState();
        m_rearmAfterSpaceEligible = false;
        m_afterDigit = isAsciiDigit(codepoint);
        m_precededByMacroDelimiter = isMacroTechnicalDelimiter(codepoint);
        if (codepoint == '@') {
            m_precededByTechDelimiter = true;
        }
        m_precededByLeadingSlash = false;
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::PassThrough);
    }

    if (wasArmedAfterSpace && m_displayedLen == 0 && m_undoTokenLen > 0) {
        m_rearmAfterSpaceEligible = true;
    }

    if (m_displayedLen == 0) {
        m_uriSchemeStage = 0;
        if (m_smartBilingual && m_pendingDotRawLen > 0 && isAsciiAlpha(codepoint)) {
            m_activeDotDisplayedLen = m_pendingDotDisplayedLen;
            for (int i = 0; i < m_activeDotDisplayedLen; ++i) m_activeDotDisplayed[i] = m_pendingDotDisplayed[i];
            m_activeDotDisplayed[m_activeDotDisplayedLen] = 0;
            m_activeDotRawLen = m_pendingDotRawLen;
            for (int i = 0; i < m_activeDotRawLen; ++i) m_activeDotRaw[i] = m_pendingDotRaw[i];
            m_activeDotRaw[m_activeDotRawLen] = 0;
        }
        clearPendingDotPrefix();
    }

    wchar_t priorDisplayed[kMaxWordTokens]{};
    const int priorLen = m_displayedLen;
    for (int i = 0; i < priorLen; ++i) priorDisplayed[i] = m_displayed[i];

    const wchar_t ch = static_cast<wchar_t>(codepoint);
    const wchar_t lowerCh = toLowerAscii(ch);
    const bool isUpper = (ch >= L'A' && ch <= L'Z');

    // Prevent silent character truncation when a continuous token exceeds kMaxWordTokens - 1 (e.g. 80 consecutive 'b's)
    if (m_rawLen >= kMaxWordTokens - 1 || m_tokenLen >= kMaxWordTokens - 1) {
        clearWordState();
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::PassThrough);
    }

    if (m_rawLen < kMaxWordTokens - 1) {
        m_rawWord[m_rawLen++] = ch;
        m_rawWord[m_rawLen] = 0;
    }

    bool consumedAsModifier = false;
    if (m_inputMethod == InputMethod::VNI && isAsciiDigit(codepoint)) {
        consumedAsModifier = applyVniCharacter(ch);
    } else if (!m_literalLock && m_literalTailLen > 0 && m_inputMethod == InputMethod::VNI) {
        m_pendingRejectedStopCodaTone = false;
        m_vniPendingToneReplace = false;
        m_vniPreReplaceTone = 0;
        m_vniPendingToneReplaceDigit = 0;
        m_classicOrVniEscape = true;
        if (m_literalTailLen < kMaxWordTokens - 1) {
            m_literalTail[m_literalTailLen++] = ch;
            m_literalTail[m_literalTailLen] = 0;
        }
        consumedAsModifier = true;
    } else {
        m_vniPendingToneReplace = false;
        m_vniPreReplaceTone = 0;
        m_vniPendingToneReplaceDigit = 0;
        if (m_inputMethod == InputMethod::Telex && isAsciiAlpha(codepoint)) {
            consumedAsModifier = applyTelexCharacter(ch, lowerCh, isUpper);
        } else {
            m_pendingRejectedStopCodaTone = false;
        }
    }

    if (!consumedAsModifier) {
        // SEN Flex transposed compound vowel after coda for 'đ + u/ư + coda + o' (e.g. 'dducowj' / 'dduwcoj' -> 'được'):
        bool transposedAfterCoda = false;
        if (m_grammarProfile == 1 && !m_literalLock && m_literalTailLen == 0 && lowerCh == L'o' &&
            m_tokenLen >= 3 && m_tokenLen < kMaxWordTokens &&
            m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4 &&
            m_tokens[1].baseLower == L'u') {
            int vS0 = -1, vE0 = -1;
            bool hC0 = false;
            findVowelCluster(vS0, vE0, hC0);
            if (vS0 == 1 && vE0 == 1 && hC0) {
                const int prevUShape = m_tokens[1].shape;
                for (int i = m_tokenLen; i > 2; --i) {
                    m_tokens[i] = m_tokens[i - 1];
                }
                m_tokens[1].shape = 2;
                m_tokens[2] = SyllableToken{ L'o', isUpper, 2 };
                ++m_tokenLen;
                if (isValidVietnameseSyllable()) {
                    m_tokens[1].shape = prevUShape;
                    m_tokens[2].shape = (prevUShape == 2) ? 2 : 0;
                    transposedAfterCoda = true;
                    m_lastToneKey = 0;
                    m_lastShapeKey = 0;
                    m_shapeCancelledOnce = false;
                    m_hasUndoSnapshot = false;
                } else {
                    m_tokens[1].shape = prevUShape;
                    for (int i = 2; i < m_tokenLen - 1; ++i) {
                        m_tokens[i] = m_tokens[i + 1];
                    }
                    --m_tokenLen;
                }
            }
        }
    if (!consumedAsModifier && !transposedAfterCoda) {
        // Relaxed Coda '-g' -> '-ng' expansion after a Vietnamese vowel when tone or shape modifier is present
        bool expandedRelaxedG = false;
        if (m_relaxedCoda && !m_literalLock && m_literalTailLen == 0 && lowerCh == L'g' &&
            m_tokenLen >= 1 && m_tokenLen + 1 < kMaxWordTokens) {
            int vS = -1, vE = -1;
            bool hC = false;
            findVowelCluster(vS, vE, hC);
            if (vS != -1 && !hC && vE == m_tokenLen - 1 && isValidVietnameseSyllable()) {
                bool hasShapeOrTone = (m_tone != 0);
                for (int i = 0; i < m_tokenLen && !hasShapeOrTone; ++i) {
                    if (m_tokens[i].shape != 0) hasShapeOrTone = true;
                }
                wchar_t rawLowerTmp[kMaxWordTokens]{};
                for (int i = 0; i < m_rawLen; ++i) rawLowerTmp[i] = toLowerAscii(m_rawWord[i]);
                if (hasShapeOrTone && (!m_smartBilingual || !isUnconditionalEnglishWord(rawLowerTmp, m_rawLen))) {
                    saveUndoSnapshot();
                    m_tokens[m_tokenLen++] = SyllableToken{ L'n', isUpper, 0 };
                    m_tokens[m_tokenLen++] = SyllableToken{ L'g', isUpper, 0 };
                    int vS2 = -1, vE2 = -1;
                    bool hC2 = false;
                    findVowelCluster(vS2, vE2, hC2);
                    if (vS2 != -1 && hC2) {
                        for (int i = vS2; i < vE2; ++i) {
                            if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'o' &&
                                (m_tokens[i].shape == 2 || m_tokens[i + 1].shape == 2)) {
                                m_tokens[i].shape = 2;
                                m_tokens[i + 1].shape = 2;
                            }
                        }
                    }
                    if (isValidVietnameseSyllable()) {
                        m_relaxedCodaExpanded = true;
                        m_lastToneKey = 0;
                        m_lastShapeKey = 0;
                        m_shapeCancelledOnce = false;
                        expandedRelaxedG = true;
                    } else {
                        m_tokenLen -= 2;
                        m_hasUndoSnapshot = false;
                    }
                }
            }
        }
    if (!expandedRelaxedG) {
        // Pre-vowel horn after 'đ' ('ddwuocj' -> 'được', 'ddwjuoc' -> 'được', 'ddwoij' -> 'đợi', 'ddwats' -> 'đắt', while standalone 'ddw' remains 'đw')
        int preVowelDdwTone = 0;
        if (m_inputMethod == InputMethod::Telex && !m_literalLock && m_literalTailLen == 0 &&
            m_tokenLen == 3 && m_tone == 0 &&
            m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4 &&
            m_tokens[1].baseLower == L'w' && m_tokens[1].shape == 0 &&
            (lowerCh == L'u' || lowerCh == L'o' || lowerCh == L'a')) {
            switch (m_tokens[2].baseLower) {
            case L's': preVowelDdwTone = 1; break;
            case L'f': preVowelDdwTone = 2; break;
            case L'r': preVowelDdwTone = 3; break;
            case L'x': preVowelDdwTone = 4; break;
            case L'j': preVowelDdwTone = 5; break;
            default: break;
            }
        }
        if (m_inputMethod == InputMethod::Telex && !m_literalLock && m_literalTailLen == 0 &&
            m_tokenLen == 2 &&
            m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4 &&
            m_tokens[1].baseLower == L'w' && m_tokens[1].shape == 0 &&
            (lowerCh == L'u' || lowerCh == L'o' || lowerCh == L'a')) {
            const int targetShape = (lowerCh == L'a') ? 3 : 2;
            m_tokens[1] = SyllableToken{ lowerCh, isUpper, targetShape };
            m_uHornFromOwnW = (lowerCh == L'u');
            m_lastToneKey = 0;
            m_lastShapeKey = 0;
            m_shapeCancelledOnce = false;
            m_hasUndoSnapshot = false;
        } else if (preVowelDdwTone != 0) {
            const int targetShape = (lowerCh == L'a') ? 3 : 2;
            m_tokens[1] = SyllableToken{ lowerCh, isUpper, targetShape };
            m_tokenLen = 2;
            m_tone = preVowelDdwTone;
            m_preVowelTone = true;
            m_uHornFromOwnW = (lowerCh == L'u');
            m_lastToneKey = 0;
            m_lastShapeKey = 0;
            m_shapeCancelledOnce = false;
            m_hasUndoSnapshot = false;
        } else {
        // Post-Coda / Post-Syllable Overflow Lock (parity with macOS shouldLockPostCodaOverflow):
        // If m_tokens has already formed a valid Vietnamese syllable with Vietnamese-specific shapes (đ, ă, â, ơ, ư),
        // toned ê/ô, or a cancelled vowel shape, and appending lowerCh to m_tokens would violate Vietnamese phonotactics,
        // lock the syllable stem and append ch to m_literalTail so the Vietnamese syllable is never reverted to raw ASCII!
        bool lockOverflowToTail = false;
        bool lockHornedDiphthongRepeat = false;
        const bool isVniValidStemDigitOverflow =
            (m_inputMethod == InputMethod::VNI &&
             isAsciiDigit(codepoint) &&
             m_tokenLen >= 1 &&
             hasVietnameseTransformation());
        const bool isSingleModifiedVowelStem =
            (m_tokenLen == 1 && rawWordStartsNonW() &&
             (m_tokens[0].shape == 1 || m_tokens[0].shape == 3 ||
              (m_tokens[0].shape == 2 && m_tone != 0 && !(m_tokens[0].baseLower == L'u' && lowerCh == L'o'))) &&
             isAsciiBaseVowel(lowerCh));
        if ((m_tokenLen >= 2 || isSingleModifiedVowelStem || isVniValidStemDigitOverflow) && isValidVietnameseSyllable()) {
            int vStartNow = -1, vEndNow = -1;
            bool hasCodaNow = false;
            findVowelCluster(vStartNow, vEndNow, hasCodaNow);

            bool isUntonedStopCodaWithoutStrokeD = false;
            if (isVniValidStemDigitOverflow && hasCodaNow && m_tone == 0) {
                bool hasStrokeD = false;
                for (int i = 0; i < m_tokenLen; ++i) {
                    if (m_tokens[i].shape == 4) {
                        hasStrokeD = true;
                        break;
                    }
                }
                if (!hasStrokeD) {
                    wchar_t codaBuf[16]{};
                    int codaLen = 0;
                    for (int i = vEndNow + 1; i < m_tokenLen && codaLen < 15; ++i) {
                        codaBuf[codaLen++] = m_tokens[i].baseLower;
                    }
                    isUntonedStopCodaWithoutStrokeD = isStopCoda(codaBuf, codaLen);
                }
            }
            bool hasVnSpecific = m_shapeCancelledOnce || m_hasUndoSnapshot || isSingleModifiedVowelStem || m_relaxedCodaExpanded ||
                                 (isVniValidStemDigitOverflow && !isUntonedStopCodaWithoutStrokeD);
            for (int i = 0; i < m_tokenLen; ++i) {
                if (m_tokens[i].shape == 2 || m_tokens[i].shape == 3 || m_tokens[i].shape == 4 ||
                    (m_tokens[i].shape == 1 && m_tone != 0)) {
                    hasVnSpecific = true;
                    break;
                }
            }
            const bool isHornedDiphthongSameVowelRepeat =
                !hasCodaNow &&
                vStartNow >= 0 && vEndNow > vStartNow &&
                m_tokens[vStartNow].shape == 2 &&
                vEndNow == m_tokenLen - 1 &&
                lowerCh == m_tokens[vEndNow].baseLower &&
                rawWordStartsNonW();
            const bool isSyntheticUHornPendingU =
                m_uHornFromOwnW &&
                vStartNow >= 0 && vStartNow == vEndNow &&
                m_tokens[vEndNow].baseLower == L'u' && m_tokens[vEndNow].shape == 2 &&
                lowerCh == L'u';
            const bool isTonedOpenSameVowelRepeat =
                (!hasCodaNow &&
                 m_tone != 0 &&
                 !isSyntheticUHornPendingU &&
                 (vStartNow > 0 || (vStartNow == 0 && m_tokens[vEndNow].shape != 0)) &&
                 vEndNow == m_tokenLen - 1 &&
                 lowerCh == m_tokens[vEndNow].baseLower &&
                 rawWordStartsNonW()) ||
                isHornedDiphthongSameVowelRepeat;
            if (!hasCodaNow && isAsciiBaseVowel(lowerCh) && !isTonedOpenSameVowelRepeat && !isSingleModifiedVowelStem) {
                hasVnSpecific = false;
            }
            if (isTonedOpenSameVowelRepeat || isSingleModifiedVowelStem) {
                hasVnSpecific = true;
            }
            if (!hasCodaNow && vStartNow == 0 && vEndNow == 1 && rawWordStartsNonW() &&
                m_tokens[0].baseLower == L'u' && m_tokens[0].shape == 2 &&
                m_tokens[1].baseLower == L'a' && m_tokens[1].shape == 0 &&
                (lowerCh == L'c' || lowerCh == L'm' || lowerCh == L'n' || lowerCh == L'p' || lowerCh == L't')) {
                hasVnSpecific = false;
            }
            if (hasVnSpecific && m_tokenLen < kMaxWordTokens) {
                m_tokens[m_tokenLen++] = SyllableToken{ lowerCh, isUpper, 0 };
                int vS = -1, vE = -1;
                bool hC = false;
                findVowelCluster(vS, vE, hC);
                bool isQuUO = false;
                int savedQuUShape = 0, savedQuOShape = 0;
                int savedUoIdx = -1;
                int savedUShape = 0, savedOShape = 0;
                if (!m_shapeCancelledOnce &&
                    vielotus_vn_kernel::isQuHornedUBeforeO(
                        m_tokenLen, m_tokens[0].baseLower, m_tokens[1].baseLower, m_tokens[1].shape, m_tokens[2].baseLower)) {
                    isQuUO = true;
                    savedQuUShape = m_tokens[1].shape;
                    savedQuOShape = m_tokens[2].shape;
                    m_tokens[1].shape = 0;
                    m_tokens[2].shape = 2;
                } else if (vS != -1 && !m_shapeCancelledOnce) {
                    for (int i = vS; i < vE; ++i) {
                        if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'o' &&
                            (m_tokens[i].shape == 2 || m_tokens[i + 1].shape == 2)) {
                            savedUoIdx = i;
                            savedUShape = m_tokens[i].shape;
                            savedOShape = m_tokens[i + 1].shape;
                            m_tokens[i].shape = 2;
                            m_tokens[i + 1].shape = 2;
                            break;
                        }
                    }
                }
                const int savedToneForExtend = m_tone;
                if (!hasCodaNow && !isAsciiBaseVowel(lowerCh)) {
                    m_tone = 0;
                }
                bool validExtended = isValidVietnameseSyllable();
                if (!validExtended && hasCodaNow && !m_shapeCancelledOnce && vStartNow >= 0 && m_tokenLen >= 2 &&
                    vielotus_vn_kernel::isPendingPalatalCodaForPlainE(
                        vStartNow, vEndNow, m_tokens[vStartNow].baseLower, m_tokens[vStartNow].shape,
                        m_tokens[m_tokenLen - 2].baseLower, lowerCh)) {
                    validExtended = true;
                }
                m_tone = savedToneForExtend;
                if (isQuUO) {
                    m_tokens[1].shape = savedQuUShape;
                    m_tokens[2].shape = savedQuOShape;
                } else if (savedUoIdx != -1) {
                    m_tokens[savedUoIdx].shape = savedUShape;
                    m_tokens[savedUoIdx + 1].shape = savedOShape;
                }
                --m_tokenLen;
                if (!validExtended) {
                    lockOverflowToTail = true;
                    lockHornedDiphthongRepeat = isHornedDiphthongSameVowelRepeat;
                }
            }
        }

        if (lockOverflowToTail) {
            if (m_inputMethod == InputMethod::VNI) {
                m_classicOrVniEscape = true;
                if (isAsciiDigit(codepoint) || isUpper) {
                    m_vniNumericTailLocked = true;
                }
            }
            if (hasStrongVietnameseSyllableAnchor() || lockHornedDiphthongRepeat || m_relaxedCodaExpanded) {
                m_overflowLocked = true;
            }
            if (m_literalTailLen < kMaxWordTokens - 1) {
                m_literalTail[m_literalTailLen++] = ch;
                m_literalTail[m_literalTailLen] = 0;
            }
        } else {
            if (m_inputMethod == InputMethod::VNI && isAsciiDigit(codepoint)) {
                m_vniNumericTailLocked = true;
            }
            if (m_tokenLen < kMaxWordTokens) {
                m_tokens[m_tokenLen++] = SyllableToken{ lowerCh, isUpper, 0 };
            }
            m_lastToneKey = 0;
            m_lastShapeKey = 0;
            m_shapeCancelledOnce = false;
            m_hasUndoSnapshot = false;

            int vStart = -1, vEnd = -1;
            bool hasCoda = false;
            findVowelCluster(vStart, vEnd, hasCoda);
            if (!m_shapeCancelledOnce &&
                vielotus_vn_kernel::isQuHornedUBeforeO(
                    m_tokenLen, m_tokens[0].baseLower, m_tokens[1].baseLower, m_tokens[1].shape, m_tokens[2].baseLower)) {
                m_tokens[1].shape = 0;
                m_tokens[2].shape = 2;
                m_uHornFromOwnW = false;
            } else if (vStart != -1 && !m_shapeCancelledOnce) {
                for (int i = vStart; i < vEnd; ++i) {
                    if (m_tokens[i].baseLower == L'u' && m_tokens[i + 1].baseLower == L'o' &&
                        (m_tokens[i].shape == 2 || m_tokens[i + 1].shape == 2)) {
                        m_tokens[i].shape = 2;
                        m_tokens[i + 1].shape = 2;
                    }
                }
            }
            if (vStart != -1 && hasCoda) {
                if (vStart == 0 && vEnd == 1 && rawWordStartsNonW() &&
                    m_tokens[0].baseLower == L'u' && m_tokens[0].shape == 2 &&
                    m_tokens[1].baseLower == L'a' && m_tokens[1].shape == 0) {
                    m_tokens[0].shape = 0;
                    m_tokens[1].shape = 3;
                }
            }
        }
        }
    }
    }
    }

    if (!hasVietnameseTransformation()) {
        m_suppressEnglishRestoreAfterBackspace = false;
    }
    m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
    if (m_rearmAfterSpaceEligible) {
        bool displayedHasNonAscii = false;
        for (int i = 0; i < m_displayedLen; ++i) {
            if (m_displayed[i] > 0x7F) {
                displayedHasNonAscii = true;
                break;
            }
        }
        if (m_rawLen > 2 || m_displayedLen > 2 || displayedHasNonAscii || m_literalLock || m_hasUndoSnapshot) {
            m_rearmAfterSpaceEligible = false;
        }
    }
    return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
}

int32_t NativeEngineState::feedBackspace() {
    if (m_typingLanguage != TypingLanguage::Vietnamese) {
        return feedLatinBackspace();
    }
    if (m_inUriSchemeToken) {
        if (m_uriTokenCharsAfterTrigger > 0) {
            --m_uriTokenCharsAfterTrigger;
        } else {
            m_inUriSchemeToken = false;
        }
        m_uriSchemeStage = 0;
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::PassThrough);
    }
    m_uriSchemeStage = 0;
    if (!isComposing()) {
        clearDotPrefixState();
        m_afterDigit = false;
        m_precededByLeadingSlash = false;
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::PassThrough);
    }

    // Single-press Backspace immediately after Vietnamese macro expansion restores the raw macro key
    if (m_macroUndoArmed && m_displayedLen == 0) {
        char rawUtf8[kMaxUtf8Bytes]{};
        encodeWideToUtf8(m_macroUndoRaw, m_macroUndoRawLen, rawUtf8, kMaxUtf8Bytes);
        const int32_t delUnits = m_macroUndoDeleteUnits;
        m_macroUndoArmed = false;
        m_macroUndoRawLen = 0;
        m_macroUndoRaw[0] = 0;
        m_macroUndoDeleteUnits = 0;
        m_lastBackspaces = delUnits;
        m_lastCommitDiffBackspaces = delUnits;
        std::strncpy(m_lastTextUtf8, rawUtf8, kMaxUtf8Bytes - 1);
        m_lastTextUtf8[kMaxUtf8Bytes - 1] = '\0';
        std::strncpy(m_lastCommitDiffTextUtf8, rawUtf8, kMaxUtf8Bytes - 1);
        m_lastCommitDiffTextUtf8[kMaxUtf8Bytes - 1] = '\0';
        m_lastIsOverride = true;
        return static_cast<int32_t>(Action::Replace);
    }

    // Re-arm committed Vietnamese word when user presses Backspace immediately after Space ("gõ xong + Space + Backspace rồi thêm")
    if (m_armedAfterSpace && m_displayedLen == 0) {
        restoreArmedAfterSpaceWord();
        m_lastBackspaces = 1;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::Replace);
    }

    // VNI accidental stray digit right after Space (e.g. "thay6 1" + BS -> delete '1' and re-arm "thây ")
    if (m_rearmAfterSpacePendingIdleBs && m_displayedLen == 0) {
        clearWordState();
        m_armedAfterSpace = (m_undoTokenLen > 0);
        m_lastBackspaces = 1;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::Replace);
    }

    wchar_t priorDisplayed[kMaxWordTokens]{};
    const int priorLen = m_displayedLen;
    for (int i = 0; i < priorLen; ++i) priorDisplayed[i] = m_displayed[i];
    m_vniPendingToneReplace = false;
    m_vniPreReplaceTone = 0;
    m_vniPendingToneReplaceDigit = 0;

    wchar_t mixedCompoundBuf[kMaxWordTokens]{};
    if (tryComposeMixedCaseCompound(mixedCompoundBuf, kMaxWordTokens)) {
        const bool isVni = (m_inputMethod == InputMethod::VNI);
        int segStarts[24]{};
        int segLens[24]{};
        const int segCount = partitionMixedCaseSubwordsForMethod(m_rawWord, m_rawLen, m_inputMethod, segStarts, segLens);
        if (segCount >= 2) {
            const int lastStart = segStarts[segCount - 1];
            const int lastLen = segLens[segCount - 1];
            wchar_t newRaw[kMaxWordTokens]{};
            int newRawLen = 0;
            for (int i = 0; i < lastStart && newRawLen < kMaxWordTokens - 1; ++i) {
                newRaw[newRawLen++] = m_rawWord[i];
            }
            bool lastAllCapsOrDigits = true;
            for (int j = 0; j < lastLen; ++j) {
                const wchar_t c = m_rawWord[lastStart + j];
                const bool okUpper = (c >= L'A' && c <= L'Z');
                const bool okDigit = (isVni && c >= L'0' && c <= L'9');
                if (!okUpper && !okDigit) {
                    lastAllCapsOrDigits = false;
                    break;
                }
            }
            bool lastDirectPop = lastAllCapsOrDigits;
            if (!lastDirectPop && !isVni) {
                wchar_t lastLower[kMaxWordTokens]{};
                for (int j = 0; j < lastLen; ++j) {
                    lastLower[j] = toLowerAscii(m_rawWord[lastStart + j]);
                }
                if (isEnglishContextAnchor(lastLower, lastLen) || isSpacePrefixStarter(lastLower, lastLen)) {
                    lastDirectPop = true;
                }
            }
            if (lastDirectPop) {
                for (int j = 0; j < lastLen - 1 && newRawLen < kMaxWordTokens - 1; ++j) {
                    newRaw[newRawLen++] = m_rawWord[lastStart + j];
                }
            } else {
                NativeEngineState sub{};
                sub.m_inputMethod = m_inputMethod;
                sub.m_grammarProfile = m_grammarProfile;
                sub.m_smartBilingual = m_smartBilingual;
                sub.m_modernOrthography = m_modernOrthography;
                sub.m_quickTelex = m_quickTelex;
                sub.m_extendedTelexW = m_extendedTelexW;
                sub.m_relaxedCoda = false;
                sub.m_inEnglishContext = !isVni;
                sub.m_lastWordWasEnglishAnchor = !isVni;
                sub.m_inSubwordEval = true;
                for (int j = 0; j < lastLen; ++j) {
                    sub.feedChar(static_cast<uint32_t>(m_rawWord[lastStart + j]));
                }
                sub.feedBackspace();
                for (int j = 0; j < sub.m_rawLen && newRawLen < kMaxWordTokens - 1; ++j) {
                    newRaw[newRawLen++] = sub.m_rawWord[j];
                }
            }
            newRaw[newRawLen] = 0;
            const bool savedEngCtx = m_inEnglishContext;
            const bool savedVnCtx = m_inVietnameseContext;
            const bool savedHadVn = m_hadVietnameseInSentence;
            const bool savedAfterDigit = m_afterDigit;
            const bool savedTechDelim = m_precededByTechDelimiter;
            const bool savedMacroDelim = m_precededByMacroDelimiter;
            clearWordState();
            m_inEnglishContext = savedEngCtx;
            m_inVietnameseContext = savedVnCtx;
            m_hadVietnameseInSentence = savedHadVn;
            m_afterDigit = savedAfterDigit;
            m_precededByTechDelimiter = savedTechDelim;
            m_precededByMacroDelimiter = savedMacroDelim;
            for (int i = 0; i < newRawLen; ++i) {
                feedChar(static_cast<uint32_t>(newRaw[i]));
            }
            return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
        }
    } else if (m_smartBilingual && m_inputMethod == InputMethod::Telex && !m_literalLock &&
               m_rawLen >= 3 && m_rawLen + 1 < kMaxWordTokens) {
        int probeStarts[16]{};
        int probeLens[16]{};
        if (partitionMixedCaseSubwords(m_rawWord, m_rawLen, probeStarts, probeLens) < 2) {
            wchar_t probe[kMaxWordTokens]{};
            for (int i = 0; i < m_rawLen; ++i) probe[i] = m_rawWord[i];
            probe[m_rawLen] = L'a';
            probe[m_rawLen + 1] = 0;
            if (partitionMixedCaseSubwords(probe, m_rawLen + 1, probeStarts, probeLens) >= 2) {
                wchar_t newRaw[kMaxWordTokens]{};
                const int newRawLen = m_rawLen - 1;
                for (int i = 0; i < newRawLen; ++i) newRaw[i] = m_rawWord[i];
                newRaw[newRawLen] = 0;
                const bool savedEngCtx = m_inEnglishContext;
                const bool savedVnCtx = m_inVietnameseContext;
                const bool savedHadVn = m_hadVietnameseInSentence;
                const bool savedAfterDigit = m_afterDigit;
                const bool savedTechDelim = m_precededByTechDelimiter;
                const bool savedMacroDelim = m_precededByMacroDelimiter;
                clearWordState();
                m_inEnglishContext = savedEngCtx;
                m_inVietnameseContext = savedVnCtx;
                m_hadVietnameseInSentence = savedHadVn;
                m_afterDigit = savedAfterDigit;
                m_precededByTechDelimiter = savedTechDelim;
                m_precededByMacroDelimiter = savedMacroDelim;
                for (int i = 0; i < newRawLen; ++i) {
                    feedChar(static_cast<uint32_t>(newRaw[i]));
                }
                return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
            }
        }
    }

    // 0. If there is a literal tail (e.g. 'rônz' -> 'rôn', 'nhũngw' -> 'nhũng'), pop from literalTail first
    if (m_literalTailLen > 0) {
        --m_literalTailLen;
        m_literalTail[m_literalTailLen] = 0;
        if (m_rawLen > 0) {
            --m_rawLen;
            m_rawWord[m_rawLen] = 0;
        }
        if (m_literalTailLen == 0) {
            m_telexToneEscape = false;
            m_overflowLocked = false;
            m_vniNumericTailLocked = false;
            if (m_inputMethod == InputMethod::VNI) {
                m_classicOrVniEscape = false;
            }
            if (!m_shapeCancelledOnce && m_lastToneKey != L'z') {
                m_hasUndoSnapshot = false;
            }
            if (!shouldRestoreRawEnglish()) {
                m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
                rebuildCanonicalRawFromTokens();
                return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
            }
        }
        m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
        return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
    }

    // 0b. If last action was a vowel-shape cancellation or 'z' tone clear, restore the saved undo snapshot
    if (m_hasUndoSnapshot) {
        m_hasUndoSnapshot = false;
        m_shapeCancelledOnce = false;
        m_tokenLen = m_undoTokenLen;
        for (int i = 0; i < m_tokenLen; ++i) {
            m_tokens[i] = m_undoTokens[i];
        }
        m_tone = m_undoTone;
        m_rawLen = m_undoRawLen;
        for (int i = 0; i < m_rawLen; ++i) {
            m_rawWord[i] = m_undoRawWord[i];
        }
        m_rawWord[m_rawLen] = 0;
        m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
        return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
    }

    // If currently displaying raw fallback or literal lock, delete last character directly
    bool isRawFallback = (priorLen == m_rawLen) && !hasVietnameseTransformation();
    if (priorLen == m_rawLen && !isRawFallback) {
        isRawFallback = true;
        for (int i = 0; i < priorLen; ++i) {
            if (priorDisplayed[i] != m_rawWord[i]) {
                isRawFallback = false;
                break;
            }
        }
    } else if (isRawFallback) {
        for (int i = 0; i < priorLen; ++i) {
            if (priorDisplayed[i] != m_rawWord[i]) {
                isRawFallback = false;
                break;
            }
        }
    }
    if (!m_literalLock && isRawFallback) {
        if (m_rawLen <= 1) {
            const bool rearmAfterSpace = m_rearmAfterSpaceEligible && m_undoTokenLen > 0;
            clearWordState();
            if (rearmAfterSpace) {
                m_armedAfterSpace = true;
                m_lastBackspaces = 1;
                m_lastTextUtf8[0] = '\0';
                return static_cast<int32_t>(Action::Replace);
            }
            return static_cast<int32_t>(Action::Reset);
        }
        wchar_t savedRaw[kMaxWordTokens]{};
        const int newRawLen = m_rawLen - 1;
        for (int i = 0; i < newRawLen; ++i) {
            savedRaw[i] = m_rawWord[i];
        }
        const bool keepRearm = m_rearmAfterSpaceEligible;
        clearWordState();
        for (int i = 0; i < newRawLen; ++i) {
            feedChar(static_cast<uint32_t>(savedRaw[i]));
        }
        bool displayedHasNonAscii = false;
        for (int i = 0; i < m_displayedLen; ++i) {
            if (m_displayed[i] > 0x7F) {
                displayedHasNonAscii = true;
                break;
            }
        }
        m_rearmAfterSpaceEligible = keepRearm && (m_rawLen <= 2 && m_displayedLen <= 2 && !displayedHasNonAscii && !m_literalLock && !m_hasUndoSnapshot);
        return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
    }
    if (m_literalLock) {
        if (m_rawLen > 0) {
            --m_rawLen;
            m_rawWord[m_rawLen] = 0;
        }
        if (m_tokenLen > 0) {
            --m_tokenLen;
        }
        if (m_tokenLen == 0) {
            const bool rearmAfterSpace = m_rearmAfterSpaceEligible && m_undoTokenLen > 0;
            clearWordState();
            if (rearmAfterSpace) {
                m_armedAfterSpace = true;
                m_lastBackspaces = 1;
                m_lastTextUtf8[0] = '\0';
                return static_cast<int32_t>(Action::Replace);
            }
            return static_cast<int32_t>(Action::Reset);
        }
        if (m_literalLock && m_escapeLockTokenLen > 0 && m_tokenLen < m_escapeLockTokenLen) {
            m_literalLock = false;
            m_classicOrVniEscape = false;
            m_escapeLockTokenLen = 0;
            rebuildCanonicalRawFromTokens();
            m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
            return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
        }
        m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
        return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
    }

    // Character-by-character Backspace: delete the last token from the end of the word.
    // If the popped token was the vowel carrying the tone (or no vowels remain), clear the tone;
    // otherwise keep the tone on the remaining vowel.
    if (m_tokenLen > 1) {
        int vStart = -1, vEnd = -1;
        bool hasCoda = false;
        findVowelCluster(vStart, vEnd, hasCoda);
        const int toneIdx = (m_tone != 0) ? resolveToneTargetIndex(vStart, vEnd, hasCoda) : -1;
        const int poppedIdx = m_tokenLen - 1;
        --m_tokenLen;

        int nvStart = -1, nvEnd = -1;
        bool nhasCoda = false;
        findVowelCluster(nvStart, nvEnd, nhasCoda);
        if (m_tone != 0) {
            if (poppedIdx == toneIdx || nvStart == -1) {
                m_tone = 0;
                m_toneRetainedFromBackspace = false;
            } else {
                m_toneRetainedFromBackspace = true;
            }
        }
        m_lastToneKey = 0;
        m_lastShapeKey = 0;
        m_uHornFromOwnW = false;
        m_nonAdjacentCircumflex = false;
        rebuildCanonicalRawFromTokens();
        m_suppressEnglishRestoreAfterBackspace = hasVietnameseTransformation();
        m_displayedLen = composeOutputWord(m_displayed, kMaxWordTokens);
        return emitIncrementalReplacement(priorDisplayed, priorLen, m_displayed, m_displayedLen);
    }

    // Last single character deleted -> empty
    const bool rearmAfterSpace = m_rearmAfterSpaceEligible && m_undoTokenLen > 0;
    clearWordState();
    if (rearmAfterSpace) {
        m_armedAfterSpace = true;
        m_lastBackspaces = 1;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::Replace);
    }
    return static_cast<int32_t>(Action::Reset);
}

int32_t NativeEngineState::commitWord() {
    if (m_typingLanguage != TypingLanguage::Vietnamese) {
        return commitLatinWord(0);
    }
    if (m_displayedLen == 0) {
        m_afterDigit = false;
        m_armedAfterSpace = false;
        m_rearmAfterSpaceEligible = false;
        m_rearmAfterSpacePendingIdleBs = false;
        m_macroUndoArmed = false;
        m_macroUndoRawLen = 0;
        m_macroUndoRaw[0] = 0;
        m_macroUndoDeleteUnits = 0;
        m_hasUndoSnapshot = false;
        m_lastBackspaces = 0;
        m_lastTextUtf8[0] = '\0';
        return static_cast<int32_t>(Action::PassThrough);
    }

    wchar_t rawLower[kMaxWordTokens]{};
    for (int i = 0; i < m_rawLen; ++i) rawLower[i] = toLowerAscii(m_rawWord[i]);

    const bool isPreservedEscape =
        !shouldRestoreRawEnglish() && (m_classicOrVniEscape || m_telexToneEscape || m_overflowLocked || isOpenSameVowelExtension() || isSingleModifiedVowelOverflow());
    bool isRecoverableIncompleteVn = false;
    if (m_pendingBoundaryCp == ' ' && !m_literalLock && m_literalTailLen == 0 &&
        !isValidVietnameseSyllable() && m_tokenLen >= 2 && m_tokenLen <= 7 &&
        !isUnconditionalEnglishWord(rawLower, m_rawLen) &&
        !isContextEnglishCollisionWord(rawLower, m_rawLen) &&
        !isExtendedEnglishEscapeWord(rawLower, m_rawLen) &&
        !isDefaultNoContextShortEnglishWord(rawLower, m_rawLen) &&
        !isEnglishContextAnchor(rawLower, m_rawLen)) {
        int vS = -1, vE = -1;
        bool hasC = false;
        findVowelCluster(vS, vE, hasC);
        if (vS >= 0 && (vE - vS + 1) <= 3) {
            wchar_t initBuf[16]{};
            int initL = 0;
            for (int i = 0; i < vS && initL < 15; ++i) initBuf[initL++] = m_tokens[i].baseLower;
            const bool strokeD = (vS == 1 && m_tokens[0].baseLower == L'd' && m_tokens[0].shape == 4);
            wchar_t codaBuf[16]{};
            int codaL = 0;
            bool codaAllCons = true;
            for (int i = vE + 1; i < m_tokenLen; ++i) {
                if (isAsciiBaseVowel(m_tokens[i].baseLower)) { codaAllCons = false; break; }
                if (codaL < 15) codaBuf[codaL++] = m_tokens[i].baseLower;
            }
            if (codaAllCons && isValidInitialOnset(initBuf, initL, strokeD) && isValidFinalCoda(codaBuf, codaL)) {
                isRecoverableIncompleteVn = true;
            }
        }
    }
    const bool canArmPostCommit =
        (!m_literalLock && m_literalTailLen == 0 && !shouldRestoreRawEnglish() && isValidVietnameseSyllable()) ||
        (m_pendingBoundaryCp == ' ' && (isPreservedEscape || isRecoverableIncompleteVn));
    SyllableToken savedTokens[kMaxWordTokens]{};
    int savedTokenLen = m_tokenLen;
    int savedTone = m_tone;
    wchar_t savedLastToneKey = m_lastToneKey;
    wchar_t savedLastShapeKey = m_lastShapeKey;
    wchar_t savedRaw[kMaxWordTokens]{};
    int savedRawLen = m_rawLen;
    wchar_t savedLiteralTail[kMaxWordTokens]{};
    int savedLiteralTailLen = m_literalTailLen;
    bool savedLiteralLock = m_literalLock;
    int savedEscapeLockTokenLen = m_escapeLockTokenLen;
    bool savedClassicOrVniEscape = m_classicOrVniEscape;
    bool savedTelexToneEscape = m_telexToneEscape;
    bool savedOverflowLocked = m_overflowLocked;
    if (canArmPostCommit) {
        for (int i = 0; i < savedTokenLen; ++i) savedTokens[i] = m_tokens[i];
        for (int i = 0; i < savedRawLen; ++i) savedRaw[i] = m_rawWord[i];
        savedRaw[savedRawLen] = 0;
        for (int i = 0; i < savedLiteralTailLen; ++i) savedLiteralTail[i] = m_literalTail[i];
        savedLiteralTail[savedLiteralTailLen] = 0;
    }

    if (m_smartBilingual && m_activeDotRawLen > 0 && m_activeDotDisplayedLen > 0 &&
        m_rawLen > 0 && isDotSuffixTLD(rawLower, m_rawLen)) {
        wchar_t combined[kMaxWordTokens]{};
        int cLen = 0;
        for (int i = 0; i < m_activeDotRawLen && cLen < kMaxWordTokens - 2; ++i) {
            combined[cLen++] = m_activeDotRaw[i];
        }
        combined[cLen++] = L'.';
        for (int i = 0; i < m_rawLen && cLen < kMaxWordTokens - 1; ++i) {
            combined[cLen++] = m_rawWord[i];
        }
        combined[cLen] = 0;
        const int32_t retroBs = static_cast<int32_t>(m_activeDotDisplayedLen + 1 + m_displayedLen);
        char utf8Retro[kMaxUtf8Bytes]{};
        encodeWideToUtf8(combined, cLen, utf8Retro, kMaxUtf8Bytes);
        clearDotPrefixState();
        if (isWhitespaceBoundary(m_pendingBoundaryCp) || m_pendingBoundaryCp == 0) {
            clearUriSchemeState();
        } else {
            m_uriSchemeStage = 0;
        }
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionRawLen = 0;
        m_prevTurnCanBecomeTun = false;
        m_inEnglishContext = true;
        m_inVietnameseContext = false;
        m_lastWordWasEnglishAnchor = false;
        m_lastWordWasSexLoanwordHead = false;
        m_lastWordWasTunCollocationHead = false;
        m_lastWordWasLotCompoundHead = false;
        m_lastWordWasMotCompoundHead = false;
        m_lastWordWasDonCompoundHead = false;
        m_lastWordWasAsCollocationHead = false;
        m_lastWordWasAllCapsVn = false;
        m_lastWordWasHoa = false;
        clearWordState();
        m_lastBackspaces = retroBs;
        m_lastCommitDiffBackspaces = retroBs;
        m_lastIsOverride = true;
        for (int i = 0; i < kMaxUtf8Bytes; ++i) {
            m_lastTextUtf8[i] = utf8Retro[i];
            m_lastCommitDiffTextUtf8[i] = utf8Retro[i];
            if (utf8Retro[i] == '\0') break;
        }
        return static_cast<int32_t>(Action::Commit);
    }

    if (m_smartBilingual && m_prevCollisionRawLen > 0 && m_prevCollisionDisplayedLen > 0) {
        wchar_t prevLower[16]{};
        for (int i = 0; i < m_prevCollisionRawLen; ++i) prevLower[i] = toLowerAscii(m_prevCollisionRaw[i]);
        bool isTurnHead = (m_prevCollisionRawLen == 4 && prevLower[0] == L't' && prevLower[1] == L'u' && prevLower[2] == L'r' && prevLower[3] == L'n');
        bool isSexHead = (m_prevCollisionRawLen == 3 && prevLower[0] == L's' && prevLower[1] == L'e' && prevLower[2] == L'x');
        const bool isMunFollower =
            m_prevTurnCanBecomeTun && isTurnHead &&
            m_tokenLen == 3 && m_literalTailLen == 0 && m_tone == 3 &&
            m_tokens[0].baseLower == L'm' && m_tokens[0].shape == 0 &&
            m_tokens[1].baseLower == L'u' && m_tokens[1].shape == 0 &&
            m_tokens[2].baseLower == L'n' && m_tokens[2].shape == 0;
        if (isMunFollower) {
            wchar_t finalSecond[kMaxWordTokens]{};
            const int finalSecondLen = composeOutputWord(finalSecond, kMaxWordTokens);
            wchar_t combined[kMaxWordTokens]{};
            int cLen = 0;
            combined[cLen++] = (m_prevCollisionRaw[0] == L'T') ? L'T' : L't';
            combined[cLen++] = (m_prevCollisionRaw[1] == L'U') ? static_cast<wchar_t>(0x1EE6) : static_cast<wchar_t>(0x1EE7);
            combined[cLen++] = (m_prevCollisionRaw[3] == L'N') ? L'N' : L'n';
            combined[cLen++] = L' ';
            for (int i = 0; i < finalSecondLen && cLen < kMaxWordTokens - 1; ++i) combined[cLen++] = finalSecond[i];
            combined[cLen] = 0;
            const int32_t retroBs = static_cast<int32_t>(m_prevCollisionDisplayedLen + 1 + m_displayedLen);
            char utf8Retro[kMaxUtf8Bytes]{};
            encodeWideToUtf8(combined, cLen, utf8Retro, kMaxUtf8Bytes);
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;
            m_prevTurnCanBecomeTun = false;
            m_inEnglishContext = false;
            m_inVietnameseContext = true;
            m_hadVietnameseInSentence = true;
            m_lastWordWasSexLoanwordHead = false;
            m_lastWordWasTunCollocationHead = false;
            m_lastWordWasLotCompoundHead = false;
            m_lastWordWasMotCompoundHead = false;
            m_lastWordWasDonCompoundHead = false;
            m_lastWordWasAsCollocationHead = false;
            m_lastWordWasAllCapsVn = false;
            m_lastWordWasHoa = false;
            clearWordState();
            m_lastBackspaces = retroBs;
            m_lastCommitDiffBackspaces = retroBs;
            m_lastIsOverride = false;
            for (int i = 0; i < kMaxUtf8Bytes; ++i) {
                m_lastTextUtf8[i] = utf8Retro[i];
                m_lastCommitDiffTextUtf8[i] = utf8Retro[i];
                if (utf8Retro[i] == '\0') break;
            }
            return static_cast<int32_t>(Action::Commit);
        }
        if ((!m_prevTurnCanBecomeTun && isTurnHead && isTurnPhrasalFollower(rawLower, m_rawLen)) || (isSexHead && isSexEnglishFollower(rawLower, m_rawLen))) {
            wchar_t combined[kMaxWordTokens]{};
            int cLen = 0;
            for (int i = 0; i < m_prevCollisionRawLen && cLen < kMaxWordTokens - 1; ++i) combined[cLen++] = m_prevCollisionRaw[i];
            if (cLen < kMaxWordTokens - 1) combined[cLen++] = L' ';
            for (int i = 0; i < m_rawLen && cLen < kMaxWordTokens - 1; ++i) combined[cLen++] = m_rawWord[i];
            combined[cLen] = 0;
            const int32_t retroBs = static_cast<int32_t>(m_prevCollisionDisplayedLen + 1 + m_displayedLen);
            char utf8Retro[kMaxUtf8Bytes]{};
            encodeWideToUtf8(combined, cLen, utf8Retro, kMaxUtf8Bytes);
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;
            m_prevTurnCanBecomeTun = false;
            m_inEnglishContext = true;
            m_inVietnameseContext = false;
            m_lastWordWasSexLoanwordHead = false;
            m_lastWordWasTunCollocationHead = false;
            m_lastWordWasLotCompoundHead = false;
            m_lastWordWasMotCompoundHead = false;
            m_lastWordWasDonCompoundHead = false;
            m_lastWordWasAsCollocationHead = false;
            m_lastWordWasAllCapsVn = false;
            m_lastWordWasHoa = false;
            clearWordState();
            m_lastBackspaces = retroBs;
            m_lastCommitDiffBackspaces = retroBs;
            m_lastIsOverride = true;
            for (int i = 0; i < kMaxUtf8Bytes; ++i) {
                m_lastTextUtf8[i] = utf8Retro[i];
                m_lastCommitDiffTextUtf8[i] = utf8Retro[i];
                if (utf8Retro[i] == '\0') break;
            }
            return static_cast<int32_t>(Action::Commit);
        }
        if (isSpacePrefixStarter(prevLower, m_prevCollisionRawLen)) {
            wchar_t finalSecond[kMaxWordTokens]{};
            const int finalSecondLen = composeOutputWord(finalSecond, kMaxWordTokens);
            wchar_t secondLower[kMaxWordTokens]{};
            bool secondHasNonAscii = false;
            for (int i = 0; i < finalSecondLen; ++i) {
                if (finalSecond[i] > 0x7F) secondHasNonAscii = true;
                secondLower[i] = toLowerAscii(finalSecond[i]);
            }
            const bool secondIsBeenWord =
                (m_rawLen == 4 && rawLower[0] == L'b' && rawLower[1] == L'e' && rawLower[2] == L'e' && rawLower[3] == L'n');
            const bool prevIsHasStarter =
                (m_prevCollisionRawLen == 3 && prevLower[0] == L'h' && prevLower[1] == L'a' && prevLower[2] == L's');
            const bool secondIsEnglishFollower =
                !secondHasNonAscii &&
                (!secondIsBeenWord || prevIsHasStarter) &&
                !isVietnameseCompoundContinuationAfterStarter(prevLower, m_prevCollisionRawLen, secondLower, finalSecondLen, rawLower, m_rawLen) &&
                ((hasVietnameseTransformation() && shouldRestoreRawEnglish()) ||
                 isUnconditionalEnglishWord(rawLower, m_rawLen) ||
                 isDefaultNoContextShortEnglishWord(rawLower, m_rawLen) ||
                 isContextEnglishCollisionWord(rawLower, m_rawLen) ||
                 isEnglishContextAnchor(rawLower, m_rawLen) ||
                 (!isValidVietnameseSyllable() && !m_classicOrVniEscape && !m_telexToneEscape && !m_overflowLocked && finalSecondLen >= 2));
            if (secondIsEnglishFollower) {
                wchar_t combined[kMaxWordTokens]{};
                int cLen = 0;
                for (int i = 0; i < m_prevCollisionRawLen && cLen < kMaxWordTokens - 1; ++i) combined[cLen++] = m_prevCollisionRaw[i];
                if (cLen < kMaxWordTokens - 1) combined[cLen++] = L' ';
                for (int i = 0; i < finalSecondLen && cLen < kMaxWordTokens - 1; ++i) combined[cLen++] = finalSecond[i];
                combined[cLen] = 0;
                const int32_t retroBs = static_cast<int32_t>(m_prevCollisionDisplayedLen + 1 + m_displayedLen);
                char utf8Retro[kMaxUtf8Bytes]{};
                encodeWideToUtf8(combined, cLen, utf8Retro, kMaxUtf8Bytes);
                m_prevCollisionDisplayedLen = 0;
                m_prevCollisionRawLen = 0;
                m_prevTurnCanBecomeTun = false;
                m_inEnglishContext = true;
                m_inVietnameseContext = false;
                m_lastWordWasEnglishAnchor = isEnglishContextAnchor(rawLower, m_rawLen);
                if (prevIsHasStarter && !secondIsBeenWord) {
                    if (isBeenInvertedQuestionDeterminer(rawLower, m_rawLen)) {
                        m_beenPerfectWindowRemaining = 3;
                        m_beenExpectingInvertedNoun = true;
                        m_beenAuxWasClauseInitial = false;
                    } else if (isBeenInvertedQuestionPronoun(rawLower, m_rawLen) ||
                               isBeenClauseIntervenerAdverb(rawLower, m_rawLen)) {
                        m_beenPerfectWindowRemaining = 3;
                        m_beenExpectingInvertedNoun = false;
                        m_beenAuxWasClauseInitial = false;
                    } else {
                        m_beenPerfectWindowRemaining = 0;
                        m_beenExpectingInvertedNoun = false;
                        m_beenAuxWasClauseInitial = false;
                    }
                } else {
                    m_beenPerfectWindowRemaining = 0;
                    m_beenExpectingInvertedNoun = false;
                    m_beenAuxWasClauseInitial = false;
                }
                m_lastWordWasSexLoanwordHead = false;
                m_lastWordWasTunCollocationHead = false;
                m_lastWordWasLotCompoundHead = false;
                m_lastWordWasMotCompoundHead = false;
                m_lastWordWasDonCompoundHead = false;
                m_lastWordWasAsCollocationHead = false;
                m_lastWordWasAllCapsVn = false;
                m_lastWordWasHoa = false;
                clearWordState();
                m_lastBackspaces = retroBs;
                m_lastCommitDiffBackspaces = retroBs;
                m_lastIsOverride = true;
                for (int i = 0; i < kMaxUtf8Bytes; ++i) {
                    m_lastTextUtf8[i] = utf8Retro[i];
                    m_lastCommitDiffTextUtf8[i] = utf8Retro[i];
                    if (utf8Retro[i] == '\0') break;
                }
                return static_cast<int32_t>(Action::Commit);
            }
        }
    }

    if (m_macroEnabled && m_rawLen > 0 &&
        !shouldSuppressMacroExpansion(m_precededByMacroDelimiter, m_pendingBoundaryCp)) {
        char rawUtf8[kMaxUtf8Bytes]{};
        encodeWideToUtf8(m_rawWord, m_rawLen, rawUtf8, kMaxUtf8Bytes);
        std::string expandedUtf8;
        bool macroHit = GlobalMacroStore::instance().lookup(rawUtf8, expandedUtf8);
        bool macroMatchedDisplayed = false;
        wchar_t tokWide[kMaxWordTokens]{};
        int tokWideLen = 0;
        char tokUtf8[kMaxUtf8Bytes]{};
        if (!macroHit && !m_literalLock && m_tokenLen > 0) {
            int mvStart = -1, mvEnd = -1;
            bool mHasCoda = false;
            findVowelCluster(mvStart, mvEnd, mHasCoda);
            const int mToneIdx = (m_tone != 0) ? resolveToneTargetIndex(mvStart, mvEnd, mHasCoda) : -1;
            for (int i = 0; i < m_tokenLen && tokWideLen < kMaxWordTokens - 1; ++i) {
                tokWide[tokWideLen++] = renderTokenWithTone(m_tokens[i], (i == mToneIdx) ? m_tone : 0);
            }
            for (int i = 0; i < m_literalTailLen && tokWideLen < kMaxWordTokens - 1; ++i) {
                tokWide[tokWideLen++] = m_literalTail[i];
            }
            tokWide[tokWideLen] = 0;
            encodeWideToUtf8(tokWide, tokWideLen, tokUtf8, kMaxUtf8Bytes);
            if (std::string(tokUtf8) != std::string(rawUtf8)) {
                macroHit = GlobalMacroStore::instance().lookup(tokUtf8, expandedUtf8);
                macroMatchedDisplayed = macroHit;
            }
        }
        if (macroHit && !expandedUtf8.empty()) {
            auto expCps = decodeUtf8Codepoints(expandedUtf8);
            wchar_t expWide[kMaxUtf8Bytes]{};
            int expWideLen = 0;
            int utf8BytesUsed = 0;
            bool expHasNonAscii = false;
            for (uint32_t cp : expCps) {
                const int cpBytes = (cp < 0x80) ? 1 : (cp < 0x800 ? 2 : (cp < 0x10000 ? 3 : 4));
                const int neededWide = (sizeof(wchar_t) == 2 && cp > 0xFFFFu) ? 2 : 1;
                if (utf8BytesUsed + cpBytes >= kMaxUtf8Bytes || expWideLen + neededWide >= kMaxUtf8Bytes) break;
                if (cp > 0x7F) expHasNonAscii = true;
                if constexpr (sizeof(wchar_t) == 2) {
                    if (cp > 0xFFFFu) {
                        const uint32_t v = cp - 0x10000u;
                        expWide[expWideLen++] = static_cast<wchar_t>(0xD800u + (v >> 10));
                        expWide[expWideLen++] = static_cast<wchar_t>(0xDC00u + (v & 0x3FFu));
                    } else {
                        expWide[expWideLen++] = static_cast<wchar_t>(cp);
                    }
                } else {
                    expWide[expWideLen++] = static_cast<wchar_t>(cp);
                }
                utf8BytesUsed += cpBytes;
            }
            expWide[expWideLen] = 0;

            wchar_t savedMacroRaw[kMaxWordTokens]{};
            int savedMacroRawLen = 0;
            const wchar_t *undoSrc = macroMatchedDisplayed ? tokWide : m_rawWord;
            const int undoSrcLen = macroMatchedDisplayed ? tokWideLen : m_rawLen;
            for (int i = 0; i < undoSrcLen && i < kMaxWordTokens - 1; ++i) {
                savedMacroRaw[savedMacroRawLen++] = undoSrc[i];
            }
            savedMacroRaw[savedMacroRawLen] = 0;
            const std::string undoKeyUtf8 = macroMatchedDisplayed ? std::string(tokUtf8) : std::string(rawUtf8);

            const int32_t macroBs = static_cast<int32_t>(m_displayedLen);
            int commonPrefix = 0;
            const int minLen = (m_displayedLen < expWideLen) ? m_displayedLen : expWideLen;
            while (commonPrefix < minLen && m_displayed[commonPrefix] == expWide[commonPrefix]) {
                ++commonPrefix;
            }
            const int32_t macroDiffBs = static_cast<int32_t>(m_displayedLen - commonPrefix);
            char utf8MacroFull[kMaxUtf8Bytes]{};
            char utf8MacroDiff[kMaxUtf8Bytes]{};
            encodeWideToUtf8(expWide, expWideLen, utf8MacroFull, kMaxUtf8Bytes);
            encodeWideToUtf8(expWide + commonPrefix, expWideLen - commonPrefix, utf8MacroDiff, kMaxUtf8Bytes);

            if (expHasNonAscii) {
                m_inVietnameseContext = true;
                m_hadVietnameseInSentence = true;
                m_inEnglishContext = false;
                m_mathContextWordsRemaining = 0;
            } else {
                m_inEnglishContext = true;
                m_inVietnameseContext = false;
            }
            m_beenPerfectWindowRemaining = 0;
            m_apostrophePrefixKind = 0;
            m_apostropheAuxWasInitial = false;
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
            m_prevWordWasEnglishSubject = false;
            m_lastWordWasEnglishAnchor = false;
            m_lastWordWasSexLoanwordHead = false;
            m_lastWordWasTunCollocationHead = false;
            m_lastWordWasLotCompoundHead = false;
            m_lastWordWasMotCompoundHead = false;
            m_lastWordWasDonCompoundHead = false;
            m_lastWordWasAsCollocationHead = false;
            m_lastWordWasAllCapsVn = false;
            m_lastWordWasHoa = false;
            m_prevTurnCanBecomeTun = false;
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;

            clearWordState();
            if (m_pendingBoundaryCp >= 0x20u && m_pendingBoundaryCp != 0x7Fu &&
                savedMacroRawLen > 0 && expandedUtf8 != undoKeyUtf8) {
                m_macroUndoArmed = true;
                for (int i = 0; i < savedMacroRawLen; ++i) {
                    m_macroUndoRaw[i] = savedMacroRaw[i];
                }
                m_macroUndoRaw[savedMacroRawLen] = 0;
                m_macroUndoRawLen = savedMacroRawLen;
                // Count rendered expWide units + boundary units so _WIN32 matches the exact
                // UTF-16 code units written from expWide (including surrogate pairs on non-BMP scalars).
                const int32_t boundaryUnits = (sizeof(wchar_t) == 2 && m_pendingBoundaryCp > 0xFFFFu) ? 2 : 1;
                m_macroUndoDeleteUnits = static_cast<int32_t>(expWideLen) + boundaryUnits;
            }
            m_lastBackspaces = macroBs;
            m_lastCommitDiffBackspaces = macroDiffBs;
            m_lastIsOverride = true;
            for (int i = 0; i < kMaxUtf8Bytes; ++i) {
                m_lastTextUtf8[i] = utf8MacroFull[i];
                if (utf8MacroFull[i] == '\0') break;
            }
            for (int i = 0; i < kMaxUtf8Bytes; ++i) {
                m_lastCommitDiffTextUtf8[i] = utf8MacroDiff[i];
                if (utf8MacroDiff[i] == '\0') break;
            }
            return static_cast<int32_t>(Action::Commit);
        }
    }

    const bool wasInEnglishContextBeforeCommit = m_inEnglishContext;
    const bool wasTunHeadBeforeCommit = m_lastWordWasTunCollocationHead;
    wchar_t finalWord[kMaxWordTokens]{};
    const int finalLen = composeOutputWord(finalWord, kMaxWordTokens);
    bool finalMatchesRaw = (finalLen == m_rawLen);
    for (int i = 0; finalMatchesRaw && i < finalLen; ++i) {
        if (finalWord[i] != m_rawWord[i]) finalMatchesRaw = false;
    }
    const bool wasBilingualRestore = finalMatchesRaw && (m_smartBilingual && hasVietnameseTransformation() && shouldRestoreRawEnglish());
    const int32_t bs = static_cast<int32_t>(m_displayedLen);

    int commonCommitPrefix = 0;
    const int minCommitLen = (m_displayedLen < finalLen) ? m_displayedLen : finalLen;
    while (commonCommitPrefix < minCommitLen && m_displayed[commonCommitPrefix] == finalWord[commonCommitPrefix]) {
        ++commonCommitPrefix;
    }
    const int32_t commitDiffBs = static_cast<int32_t>(m_displayedLen - commonCommitPrefix);
    char utf8CommitDiff[kMaxUtf8Bytes]{};
    encodeWideToUtf8(finalWord + commonCommitPrefix, finalLen - commonCommitPrefix, utf8CommitDiff, kMaxUtf8Bytes);

    wchar_t finalLower[kMaxWordTokens]{};
    bool hasNonAscii = false;
    for (int i = 0; i < finalLen; ++i) {
        if (finalWord[i] > 0x7F) hasNonAscii = true;
        finalLower[i] = toLowerVietnamese(finalWord[i]);
    }
    const bool isTurnWord = (m_rawLen == 4 && rawLower[0] == L't' && rawLower[1] == L'u' && rawLower[2] == L'r' && rawLower[3] == L'n');
    const bool isSexWord = (m_rawLen == 3 && rawLower[0] == L's' && rawLower[1] == L'e' && rawLower[2] == L'x');
    bool isTurnOrSex = isTurnWord || isSexWord;
    const bool isAnchor = isEnglishContextAnchor(rawLower, m_rawLen);
    if (!hasNonAscii && isMathFunctionAnchor(rawLower, m_rawLen)) m_mathContextWordsRemaining = 4;
    else if (hasNonAscii) m_mathContextWordsRemaining = 0;
    else if (m_mathContextWordsRemaining > 0) {
        const bool joiner = (m_rawLen == 3 && std::wmemcmp(rawLower, L"and", 3) == 0) ||
                            (m_rawLen == 2 && std::wmemcmp(rawLower, L"or", 2) == 0) ||
                            (m_rawLen == 4 && std::wmemcmp(rawLower, L"plus", 4) == 0) ||
                            (m_rawLen == 5 && std::wmemcmp(rawLower, L"minus", 5) == 0);
        if (joiner) --m_mathContextWordsRemaining;
        else m_mathContextWordsRemaining = 0;
    }
    const bool prevWasHoa = m_lastWordWasHoa;
    const bool curIsHoa = (finalLen == 3 && finalLower[0] == L'h' && finalLower[1] == L'o' && finalLower[2] == L'a');
    const bool curIsLay = (finalLen == 3 && finalLower[0] == L'l' && finalLower[1] == L'a' && finalLower[2] == L'y');
    m_lastWordWasEnglishAnchor = !hasNonAscii && isAnchor;
    m_lastWordWasSexLoanwordHead = isSexLoanwordPrecedingHead(finalLower, finalLen) || isSexLoanwordPrecedingHead(rawLower, m_rawLen);
    m_lastWordWasTunCollocationHead = isTunCollocationPrecedingHead(finalLower, finalLen) || isTunCollocationPrecedingHead(rawLower, m_rawLen);
    m_lastWordWasLotCompoundHead = isLotCompoundPrecedingHead(finalLower, finalLen);
    m_lastWordWasMotCompoundHead = isMotCompoundPrecedingHead(finalLower, finalLen);
    m_lastWordWasDonCompoundHead = isDonCompoundPrecedingHead(finalLower, finalLen) || (prevWasHoa && curIsLay);
    m_lastWordWasAsCollocationHead = isAsCollocationPrecedingHead(finalLower, finalLen);
    {
        bool seenUpper = false;
        bool seenLower = false;
        for (int i = 0; i < finalLen; ++i) {
            if (finalWord[i] != finalLower[i]) {
                seenUpper = true;
            } else if ((finalWord[i] >= L'a' && finalWord[i] <= L'z') || finalWord[i] >= 0x00C0) {
                seenLower = true;
            }
        }
        m_lastWordWasAllCapsVn = hasNonAscii && seenUpper && !seenLower;
    }
    m_lastWordWasHoa = curIsHoa;
    if (hasNonAscii || isVietnameseContextReset(finalLower, finalLen)) {
        m_inEnglishContext = false;
        m_beenPerfectWindowRemaining = 0;
        m_apostrophePrefixKind = 0;
        m_apostropheAuxWasInitial = false;
        m_beenAuxWasClauseInitial = false;
        m_beenExpectingInvertedNoun = false;
        m_prevWordWasEnglishSubject = false;
        if (!isTurnOrSex) {
            m_inVietnameseContext = true;
            m_hadVietnameseInSentence = true;
        }
    } else {
        const bool isInlineTelexDigitTech =
            (m_inputMethod == InputMethod::Telex && isAsciiDigit(m_pendingBoundaryCp) && m_hadVietnameseInSentence);
        const bool isNeutralLoanword = isNeutralLoanwordContextToken(rawLower, m_rawLen);
        if (m_smartBilingual && !isInlineTelexDigitTech && !isRecoverableIncompleteVn && !isNeutralLoanword &&
            (wasBilingualRestore || (!isValidVietnameseSyllable() && !m_classicOrVniEscape && !m_telexToneEscape && !m_overflowLocked && !isOpenSameVowelExtension() && !isSingleModifiedVowelOverflow() && finalLen >= 2) || isUnconditionalEnglishWord(rawLower, m_rawLen) || isAnchor)) {
            m_inEnglishContext = true;
            m_inVietnameseContext = false;
        }

        // Track grammatical English perfect-tense context for past participle "been"
        const uint8_t prevAposKind = m_apostrophePrefixKind;
        const bool prevAposInitial = m_apostropheAuxWasInitial;
        m_apostrophePrefixKind = 0;
        m_apostropheAuxWasInitial = false;

        if (m_pendingBoundaryCp == '\'' || m_pendingBoundaryCp == 0x2019) {
            const bool isNegAuxStem =
                (m_rawLen == 5 && std::wmemcmp(rawLower, L"haven", 5) == 0) ||
                (m_rawLen == 4 && (std::wmemcmp(rawLower, L"hasn", 4) == 0 || std::wmemcmp(rawLower, L"hadn", 4) == 0));
            if (isNegAuxStem) {
                m_apostrophePrefixKind = 1;
                m_apostropheAuxWasInitial = !m_prevWordWasEnglishSubject;
            } else if (isBeenContractionSubject(rawLower, m_rawLen)) {
                m_apostrophePrefixKind = 3;
            } else if (m_rawLen >= 1) {
                m_apostrophePrefixKind = 2;
            }
            m_beenPerfectWindowRemaining = 0;
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
        } else if (prevAposKind == 1 && m_rawLen == 1 && rawLower[0] == L't') {
            m_beenPerfectWindowRemaining = 4;
            m_beenAuxWasClauseInitial = prevAposInitial;
            m_beenExpectingInvertedNoun = false;
        } else if (prevAposKind >= 2 && m_rawLen == 2 && rawLower[0] == L'v' && rawLower[1] == L'e') {
            m_beenPerfectWindowRemaining = 4;
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
        } else if (prevAposKind == 3 && m_rawLen == 1 && (rawLower[0] == L's' || rawLower[0] == L'd')) {
            m_beenPerfectWindowRemaining = 4;
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
        } else if (isBeenDirectAuxiliary(rawLower, m_rawLen)) {
            m_beenPerfectWindowRemaining = 4;
            const bool isHaving = (m_rawLen == 6 && std::wmemcmp(rawLower, L"having", 6) == 0);
            m_beenAuxWasClauseInitial = !isHaving && !m_prevWordWasEnglishSubject;
            m_beenExpectingInvertedNoun = false;
        } else if (isBeenDirectParticipleAdverb(rawLower, m_rawLen)) {
            m_beenPerfectWindowRemaining = (m_beenPerfectWindowRemaining > 1) ? (m_beenPerfectWindowRemaining - 1) : 1;
            m_beenExpectingInvertedNoun = false;
        } else if (m_beenPerfectWindowRemaining > 0) {
            if (isBeenClauseIntervenerAdverb(rawLower, m_rawLen)) {
                --m_beenPerfectWindowRemaining;
            } else if (m_beenExpectingInvertedNoun) {
                m_beenExpectingInvertedNoun = false;
                m_beenAuxWasClauseInitial = false;
                --m_beenPerfectWindowRemaining;
            } else if (m_beenAuxWasClauseInitial && isBeenInvertedQuestionPronoun(rawLower, m_rawLen)) {
                m_beenAuxWasClauseInitial = false;
                --m_beenPerfectWindowRemaining;
            } else if (m_beenAuxWasClauseInitial && isBeenInvertedQuestionDeterminer(rawLower, m_rawLen)) {
                m_beenExpectingInvertedNoun = true;
                --m_beenPerfectWindowRemaining;
            } else {
                m_beenPerfectWindowRemaining = 0;
                m_beenAuxWasClauseInitial = false;
                m_beenExpectingInvertedNoun = false;
            }
        } else {
            m_beenAuxWasClauseInitial = false;
            m_beenExpectingInvertedNoun = false;
        }

        if (m_pendingBoundaryCp != '\'' && m_pendingBoundaryCp != 0x2019) {
            m_prevWordWasEnglishSubject = isEnglishSubjectBeforeHave(rawLower, m_rawLen);
        }
    }

    const bool isSpaceStarterWord = isSpacePrefixStarter(rawLower, m_rawLen);
    if (m_smartBilingual && isTurnWord && !hasNonAscii && !wasInEnglishContextBeforeCommit && !wasTunHeadBeforeCommit && m_pendingBoundaryCp == ' ' && finalLen < 15 && m_rawLen < 15) {
        m_prevTurnCanBecomeTun = true;
        for (int i = 0; i < finalLen; ++i) m_prevCollisionDisplayed[i] = finalWord[i];
        m_prevCollisionDisplayed[finalLen] = 0;
        m_prevCollisionDisplayedLen = finalLen;
        for (int i = 0; i < m_rawLen; ++i) m_prevCollisionRaw[i] = m_rawWord[i];
        m_prevCollisionRaw[m_rawLen] = 0;
        m_prevCollisionRawLen = m_rawLen;
    } else if (m_smartBilingual && (isTurnOrSex || isSpaceStarterWord) && hasNonAscii && m_pendingBoundaryCp == ' ' && finalLen < 15 && m_rawLen < 15) {
        m_prevTurnCanBecomeTun = false;
        for (int i = 0; i < finalLen; ++i) m_prevCollisionDisplayed[i] = finalWord[i];
        m_prevCollisionDisplayed[finalLen] = 0;
        m_prevCollisionDisplayedLen = finalLen;
        for (int i = 0; i < m_rawLen; ++i) m_prevCollisionRaw[i] = m_rawWord[i];
        m_prevCollisionRaw[m_rawLen] = 0;
        m_prevCollisionRawLen = m_rawLen;
    } else {
        m_prevTurnCanBecomeTun = false;
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionRawLen = 0;
    }

    char utf8Final[kMaxUtf8Bytes]{};
    encodeWideToUtf8(finalWord, finalLen, utf8Final, kMaxUtf8Bytes);

    if (isWhitespaceBoundary(m_pendingBoundaryCp) || m_pendingBoundaryCp == 0) {
        clearUriSchemeState();
    } else if (m_pendingBoundaryCp == ':' && finalMatchesRaw && isAsciiUriSchemeToken(m_rawWord, m_rawLen)) {
        if (isMailtoScheme(rawLower, m_rawLen)) {
            m_inUriSchemeToken = true;
            m_uriTokenCharsAfterTrigger = 0;
            m_uriSchemeStage = 0;
        } else {
            m_uriSchemeStage = 1;
        }
    } else if (!m_inUriSchemeToken) {
        m_uriSchemeStage = 0;
    }

    clearDotPrefixState();
    if (m_smartBilingual && m_pendingBoundaryCp == '.' && !finalMatchesRaw &&
        finalLen > 0 && finalLen < 31 && m_rawLen > 0 && m_rawLen < 31) {
        for (int i = 0; i < finalLen; ++i) m_pendingDotDisplayed[i] = finalWord[i];
        m_pendingDotDisplayed[finalLen] = 0;
        m_pendingDotDisplayedLen = finalLen;
        for (int i = 0; i < m_rawLen; ++i) m_pendingDotRaw[i] = m_rawWord[i];
        m_pendingDotRaw[m_rawLen] = 0;
        m_pendingDotRawLen = m_rawLen;
    }

    clearWordState();
    if (canArmPostCommit) {
        m_armedAfterSpace = true;
        m_undoTokenLen = savedTokenLen;
        for (int i = 0; i < savedTokenLen; ++i) m_undoTokens[i] = savedTokens[i];
        m_undoTone = savedTone;
        m_undoLastToneKey = savedLastToneKey;
        m_undoLastShapeKey = savedLastShapeKey;
        m_undoRawLen = savedRawLen;
        for (int i = 0; i < savedRawLen; ++i) m_undoRawWord[i] = savedRaw[i];
        m_undoRawWord[savedRawLen] = 0;
        m_undoLiteralTailLen = savedLiteralTailLen;
        for (int i = 0; i < savedLiteralTailLen; ++i) m_undoLiteralTail[i] = savedLiteralTail[i];
        m_undoLiteralTail[savedLiteralTailLen] = 0;
        m_undoLiteralLock = savedLiteralLock;
        m_undoEscapeLockTokenLen = savedEscapeLockTokenLen;
        m_undoClassicOrVniEscape = savedClassicOrVniEscape;
        m_undoTelexToneEscape = savedTelexToneEscape;
        m_undoOverflowLocked = savedOverflowLocked;
    }
    m_lastBackspaces = bs;
    m_lastCommitDiffBackspaces = commitDiffBs;
    m_lastIsOverride = wasBilingualRestore && !isRecoverableIncompleteVn;
    for (int i = 0; i < kMaxUtf8Bytes; ++i) {
        m_lastTextUtf8[i] = utf8Final[i];
        if (utf8Final[i] == '\0') break;
    }
    for (int i = 0; i < kMaxUtf8Bytes; ++i) {
        m_lastCommitDiffTextUtf8[i] = utf8CommitDiff[i];
        if (utf8CommitDiff[i] == '\0') break;
    }
    return static_cast<int32_t>(Action::Commit);
}



static_assert(sizeof(NativeEngineState) <= 6656, "NativeEngineState exceeds m_opaqueState buffer");

inline NativeEngineState *getImpl(uint8_t *buf) {
    return reinterpret_cast<NativeEngineState *>(buf);
}

inline void syncOut(WindowsNativeEngine *pub, NativeEngineState *impl, int32_t &outBs, char *outUtf8, int32_t &outCommitDiffBs, char *outCommitDiffUtf8, bool &outComp, bool &outActiveWord) {
    (void)pub;
    outBs = impl->m_lastBackspaces;
    for (int i = 0; i < kMaxUtf8Bytes; ++i) {
        outUtf8[i] = impl->m_lastTextUtf8[i];
        if (impl->m_lastTextUtf8[i] == '\0') break;
    }
    outCommitDiffBs = impl->m_lastCommitDiffBackspaces;
    for (int i = 0; i < kMaxUtf8Bytes; ++i) {
        outCommitDiffUtf8[i] = impl->m_lastCommitDiffTextUtf8[i];
        if (impl->m_lastCommitDiffTextUtf8[i] == '\0') break;
    }
    outComp = impl->isComposing();
    outActiveWord = (impl->m_displayedLen > 0);
}

} // namespace

WindowsNativeEngine::WindowsNativeEngine() {
    clearWordState();
}

void WindowsNativeEngine::reset() {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inEnglishContext = false;
    impl->m_inVietnameseContext = false;
    impl->m_hadVietnameseInSentence = false;
    impl->m_lastWordWasEnglishAnchor = false;
    impl->m_mathContextWordsRemaining = 0;
    impl->m_beenPerfectWindowRemaining = 0;
    impl->m_apostrophePrefixKind = 0;
    impl->m_apostropheAuxWasInitial = false;
    impl->m_beenAuxWasClauseInitial = false;
    impl->m_beenExpectingInvertedNoun = false;
    impl->m_prevWordWasEnglishSubject = false;
    impl->m_lastWordWasSexLoanwordHead = false;
    impl->m_lastWordWasTunCollocationHead = false;
    impl->m_lastWordWasLotCompoundHead = false;
    impl->m_lastWordWasMotCompoundHead = false;
    impl->m_lastWordWasDonCompoundHead = false;
    impl->m_lastWordWasAsCollocationHead = false;
    impl->m_lastWordWasAllCapsVn = false;
    impl->m_lastWordWasHoa = false;
    impl->m_prevTurnCanBecomeTun = false;
    impl->m_precededByTechDelimiter = false;
    impl->m_precededByMacroDelimiter = false;
    impl->m_afterDigit = false;
    impl->m_precededByLeadingSlash = false;
    impl->m_pendingBoundaryCp = 0;
    impl->m_prevCollisionDisplayedLen = 0;
    impl->m_prevCollisionRawLen = 0;
    impl->resetAllState();
    clearWordState();
}

void WindowsNativeEngine::clearWordState() {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inputMethod = m_inputMethod;
    impl->m_smartBilingual = m_smartBilingual;
    impl->m_modernOrthography = m_modernOrthography;
    impl->m_grammarProfile = m_grammarProfile;
    impl->m_quickTelex = m_quickTelex;
    impl->m_extendedTelexW = m_extendedTelexW;
    impl->m_relaxedCoda = m_relaxedCoda;
    impl->m_macroEnabled = m_macroEnabled;
    impl->setTypingLanguage(m_typingLanguage);
    impl->m_latinAutoAccent = m_latinAutoAccent;
    impl->clearWordState();
    m_composingFlag = false;
    m_activeWordFlag = false;
    m_lastBackspaces = 0;
    m_lastTextUtf8[0] = '\0';
    m_lastCommitDiffBackspaces = 0;
    m_lastCommitDiffTextUtf8[0] = '\0';
}

void WindowsNativeEngine::setInputMethod(InputMethod method) {
    m_inputMethod = method;
    auto *impl = getImpl(m_opaqueState);
    impl->setInputMethod(method);
    m_composingFlag = impl->isComposing();
    m_activeWordFlag = (impl->m_displayedLen > 0);
    m_lastBackspaces = impl->m_lastBackspaces;
    m_lastTextUtf8[0] = '\0';
    m_lastCommitDiffBackspaces = 0;
    m_lastCommitDiffTextUtf8[0] = '\0';
}

int32_t WindowsNativeEngine::feedChar(uint32_t codepoint) {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inputMethod = m_inputMethod;
    impl->m_smartBilingual = m_smartBilingual;
    impl->m_modernOrthography = m_modernOrthography;
    impl->m_grammarProfile = m_grammarProfile;
    impl->m_quickTelex = m_quickTelex;
    impl->m_extendedTelexW = m_extendedTelexW;
    impl->m_relaxedCoda = m_relaxedCoda;
    impl->m_macroEnabled = m_macroEnabled;
    impl->setTypingLanguage(m_typingLanguage);
    impl->m_latinAutoAccent = m_latinAutoAccent;
    int32_t act = impl->feedChar(codepoint);
    syncOut(this, impl, m_lastBackspaces, m_lastTextUtf8, m_lastCommitDiffBackspaces, m_lastCommitDiffTextUtf8, m_composingFlag, m_activeWordFlag);
    return act;
}

int32_t WindowsNativeEngine::feedBackspace() {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inputMethod = m_inputMethod;
    impl->m_smartBilingual = m_smartBilingual;
    impl->m_modernOrthography = m_modernOrthography;
    impl->m_grammarProfile = m_grammarProfile;
    impl->m_quickTelex = m_quickTelex;
    impl->m_extendedTelexW = m_extendedTelexW;
    impl->m_relaxedCoda = m_relaxedCoda;
    impl->m_macroEnabled = m_macroEnabled;
    impl->setTypingLanguage(m_typingLanguage);
    impl->m_latinAutoAccent = m_latinAutoAccent;
    int32_t act = impl->feedBackspace();
    syncOut(this, impl, m_lastBackspaces, m_lastTextUtf8, m_lastCommitDiffBackspaces, m_lastCommitDiffTextUtf8, m_composingFlag, m_activeWordFlag);
    return act;
}

int32_t WindowsNativeEngine::commitWord() {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inputMethod = m_inputMethod;
    impl->m_smartBilingual = m_smartBilingual;
    impl->m_modernOrthography = m_modernOrthography;
    impl->m_grammarProfile = m_grammarProfile;
    impl->m_quickTelex = m_quickTelex;
    impl->m_extendedTelexW = m_extendedTelexW;
    impl->m_relaxedCoda = m_relaxedCoda;
    impl->m_macroEnabled = m_macroEnabled;
    impl->setTypingLanguage(m_typingLanguage);
    impl->m_latinAutoAccent = m_latinAutoAccent;
    int32_t act = impl->commitWord();
    syncOut(this, impl, m_lastBackspaces, m_lastTextUtf8, m_lastCommitDiffBackspaces, m_lastCommitDiffTextUtf8, m_composingFlag, m_activeWordFlag);
    return act;
}

bool WindowsNativeEngine::loadMacrosJson(const char *jsonUtf8) {
    return GlobalMacroStore::instance().loadJson(jsonUtf8);
}

void WindowsNativeEngine::resetDefaultMacros() {
    GlobalMacroStore::instance().resetToDefaults();
}

bool WindowsNativeEngine::willRestoreOnTelexDigit() const {
    const auto *impl = reinterpret_cast<const NativeEngineState *>(m_opaqueState);
    if (impl->m_typingLanguage != TypingLanguage::Vietnamese) {
        return false;
    }
    if (impl->m_inputMethod != InputMethod::Telex || !impl->m_smartBilingual || impl->m_displayedLen <= 0) {
        return false;
    }
    if (impl->m_classicOrVniEscape || impl->m_telexToneEscape || !impl->hasVietnameseTransformation()) {
        return false;
    }
    wchar_t rawLower[kMaxWordTokens]{};
    for (int i = 0; i < impl->m_rawLen; ++i) rawLower[i] = toLowerAscii(impl->m_rawWord[i]);
    return shouldRestoreRawBeforeTelexDigit(rawLower, impl->m_rawLen);
}

void WindowsNativeEngine::setTypingLanguage(TypingLanguage language) {
    const int32_t rawLang = static_cast<int32_t>(language);
    TypingLanguage normalized = (rawLang >= 0 && rawLang <= 7) ? language : TypingLanguage::Vietnamese;
    m_typingLanguage = normalized;
    auto *impl = getImpl(m_opaqueState);
    impl->setTypingLanguage(normalized);
    syncOut(this, impl, m_lastBackspaces, m_lastTextUtf8, m_lastCommitDiffBackspaces, m_lastCommitDiffTextUtf8, m_composingFlag, m_activeWordFlag);
}

TypingLanguage WindowsNativeEngine::getTypingLanguage() const {
    return m_typingLanguage;
}

void WindowsNativeEngine::setLatinAutoAccent(bool enabled) {
    m_latinAutoAccent = enabled;
    getImpl(m_opaqueState)->m_latinAutoAccent = enabled;
}

bool WindowsNativeEngine::getLatinAutoAccent() const {
    return m_latinAutoAccent;
}

bool WindowsNativeEngine::hasLatinPendingUndo() const {
    const auto *impl = reinterpret_cast<const NativeEngineState *>(m_opaqueState);
    return impl->m_typingLanguage != TypingLanguage::Vietnamese && impl->m_latinHasPendingUndo && impl->m_latinTokenLen == 0;
}

bool WindowsNativeEngine::willLatinBoundaryReplace(uint32_t codepoint) const {
    const auto *impl = reinterpret_cast<const NativeEngineState *>(m_opaqueState);
    if (impl->m_typingLanguage == TypingLanguage::Vietnamese) {
        return false;
    }
    NativeEngineState tmp = *impl;
    tmp.m_inputMethod = m_inputMethod;
    tmp.m_smartBilingual = m_smartBilingual;
    tmp.m_modernOrthography = m_modernOrthography;
    tmp.m_grammarProfile = m_grammarProfile;
    tmp.m_quickTelex = m_quickTelex;
    tmp.m_extendedTelexW = m_extendedTelexW;
    tmp.m_relaxedCoda = m_relaxedCoda;
    tmp.m_macroEnabled = m_macroEnabled;
    tmp.m_typingLanguage = m_typingLanguage;
    tmp.m_latinAutoAccent = m_latinAutoAccent;
    return tmp.feedLatinChar(codepoint) == static_cast<int32_t>(Action::Commit);
}

uint32_t WindowsNativeEngine::supportedClipboardModes(TypingLanguage language) {
    constexpr uint32_t kCaseMask = (1u << 4) | (1u << 5) | (1u << 6);
    switch (language) {
    case TypingLanguage::Vietnamese:
        return (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | kCaseMask | (1u << 7) | (1u << 8);
    case TypingLanguage::Spanish:
    case TypingLanguage::Portuguese:
    case TypingLanguage::French:
    case TypingLanguage::German:
    case TypingLanguage::Italian:
        return (1u << 0) | (1u << 3) | kCaseMask;
    case TypingLanguage::English:
    case TypingLanguage::Indonesian:
        return kCaseMask;
    default:
        return 0u;
    }
}

bool WindowsNativeEngine::convertClipboardUtf8(
    const char *inputUtf8,
    ClipboardCharsetMode mode,
    TypingLanguage language,
    char *outUtf8,
    int32_t maxOut,
    int32_t *outLen
) {
    if (outLen) *outLen = 0;
    if (!inputUtf8 || !outUtf8 || maxOut <= 0) return false;
    const int32_t m = static_cast<int32_t>(mode);
    if (m < 0 || m > 8) return false;
    if ((supportedClipboardModes(language) & (1u << static_cast<uint32_t>(m))) == 0u) {
        return false;
    }
    static constexpr size_t kMaxClipboardUtf8InputBytes = 8u * 1024u * 1024u;
    const size_t inLen = strnlen(inputUtf8, kMaxClipboardUtf8InputBytes + 1u);
    if (inLen == 0u || inLen > kMaxClipboardUtf8InputBytes) {
        return false;
    }
#if defined(__cpp_exceptions)
    try {
#endif
    const std::string inStr(inputUtf8, inLen);
    std::string converted;
    switch (mode) {
    case ClipboardCharsetMode::AutoNormalize:
        converted = normalizeNfcUtf8(inStr);
        break;
    case ClipboardCharsetMode::Tcvn3ToUnicode:
        converted = tcvn3ToUnicodeUtf8(inStr);
        break;
    case ClipboardCharsetMode::VniWindowsToUnicode:
        converted = vniWindowsToUnicodeUtf8(inStr);
        break;
    case ClipboardCharsetMode::StripDiacritics:
        converted = stripDiacriticsUtf8(inStr);
        break;
    case ClipboardCharsetMode::Uppercase:
        converted = convertCaseUtf8(inStr, 4);
        break;
    case ClipboardCharsetMode::Lowercase:
        converted = convertCaseUtf8(inStr, 5);
        break;
    case ClipboardCharsetMode::TitleCase:
        converted = convertCaseUtf8(inStr, 6);
        break;
    case ClipboardCharsetMode::UnicodeToTcvn3:
        converted = unicodeToTcvn3Utf8(inStr);
        break;
    case ClipboardCharsetMode::UnicodeToVniWindows:
        converted = unicodeToVniWindowsUtf8(inStr);
        break;
    default:
        return false;
    }
    if (converted.size() >= static_cast<size_t>(maxOut)) {
        return false;
    }
    std::memcpy(outUtf8, converted.data(), converted.size());
    outUtf8[converted.size()] = '\0';
    if (outLen) *outLen = static_cast<int32_t>(converted.size());
    return true;
#if defined(__cpp_exceptions)
    } catch (...) {
        if (outLen) *outLen = 0;
        return false;
    }
#endif
}

void NativeEngineState::appendContextWord(const char *contextWord) {
    if (!contextWord || contextWord[0] == '\0') {
        m_inEnglishContext = false;
        m_inVietnameseContext = false;
        m_hadVietnameseInSentence = false;
        m_lastWordWasEnglishAnchor = false;
        m_mathContextWordsRemaining = 0;
        m_beenPerfectWindowRemaining = 0;
        m_apostrophePrefixKind = 0;
        m_apostropheAuxWasInitial = false;
        m_beenAuxWasClauseInitial = false;
        m_beenExpectingInvertedNoun = false;
        m_prevWordWasEnglishSubject = false;
        m_lastWordWasSexLoanwordHead = false;
        m_lastWordWasTunCollocationHead = false;
        m_lastWordWasLotCompoundHead = false;
        m_lastWordWasMotCompoundHead = false;
        m_lastWordWasDonCompoundHead = false;
        m_lastWordWasAsCollocationHead = false;
        m_lastWordWasAllCapsVn = false;
        m_lastWordWasHoa = false;
        m_prevTurnCanBecomeTun = false;
        m_precededByTechDelimiter = false;
        m_precededByMacroDelimiter = false;
        m_afterDigit = false;
        m_precededByLeadingSlash = false;
        m_pendingBoundaryCp = 0;
        m_macroUndoArmed = false;
        m_macroUndoRawLen = 0;
        m_macroUndoRaw[0] = 0;
        m_macroUndoDeleteUnits = 0;
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionRawLen = 0;
        clearUriSchemeState();
        clearDotPrefixState();
        return;
    }
    bool hasNonAscii = false;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(contextWord); *p; ++p) {
        if (*p >= 0x80) {
            hasNonAscii = true;
            break;
        }
    }
    if (hasNonAscii) {
        auto cps = decodeUtf8Codepoints(contextWord);
        wchar_t wLower[32]{};
        int wLen = 0;
        for (uint32_t cp : cps) {
            if (wLen >= 31) break;
            wLower[wLen++] = toLowerVietnamese(static_cast<wchar_t>(cp));
        }
        m_inVietnameseContext = true;
        m_hadVietnameseInSentence = true;
        m_inEnglishContext = false;
        m_lastWordWasEnglishAnchor = false;
        m_mathContextWordsRemaining = 0;
        m_beenPerfectWindowRemaining = 0;
        m_apostrophePrefixKind = 0;
        m_apostropheAuxWasInitial = false;
        m_beenAuxWasClauseInitial = false;
        m_beenExpectingInvertedNoun = false;
        m_prevWordWasEnglishSubject = false;
        m_lastWordWasSexLoanwordHead = isSexLoanwordPrecedingHead(wLower, wLen);
        m_lastWordWasTunCollocationHead = isTunCollocationPrecedingHead(wLower, wLen);
        m_lastWordWasLotCompoundHead = isLotCompoundPrecedingHead(wLower, wLen);
        m_lastWordWasMotCompoundHead = isMotCompoundPrecedingHead(wLower, wLen);
        m_lastWordWasDonCompoundHead = isDonCompoundPrecedingHead(wLower, wLen);
        m_lastWordWasAsCollocationHead = isAsCollocationPrecedingHead(wLower, wLen);
        {
            bool seenUpper = false;
            bool seenLower = false;
            for (int i = 0; i < wLen; ++i) {
                if (cps[i] != static_cast<uint32_t>(wLower[i])) {
                    seenUpper = true;
                } else if ((wLower[i] >= L'a' && wLower[i] <= L'z') || wLower[i] >= 0x00C0) {
                    seenLower = true;
                }
            }
            m_lastWordWasAllCapsVn = seenUpper && !seenLower;
        }
        m_lastWordWasHoa = false;
        m_prevTurnCanBecomeTun = false;
        m_precededByTechDelimiter = false;
        m_afterDigit = false;
        m_prevCollisionDisplayedLen = 0;
        m_prevCollisionRawLen = 0;
        return;
    }
    NativeEngineState temp = *this;
    temp.clearWordState();
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(contextWord); *p; ++p) {
        temp.feedChar(static_cast<uint32_t>(*p));
    }
    temp.feedChar(static_cast<uint32_t>(' '));
    m_inEnglishContext = temp.m_inEnglishContext;
    m_inVietnameseContext = temp.m_inVietnameseContext;
    m_hadVietnameseInSentence = temp.m_hadVietnameseInSentence;
    m_lastWordWasEnglishAnchor = temp.m_lastWordWasEnglishAnchor;
    m_mathContextWordsRemaining = temp.m_mathContextWordsRemaining;
    m_beenPerfectWindowRemaining = temp.m_beenPerfectWindowRemaining;
    m_apostrophePrefixKind = temp.m_apostrophePrefixKind;
    m_apostropheAuxWasInitial = temp.m_apostropheAuxWasInitial;
    m_beenAuxWasClauseInitial = temp.m_beenAuxWasClauseInitial;
    m_beenExpectingInvertedNoun = temp.m_beenExpectingInvertedNoun;
    m_prevWordWasEnglishSubject = temp.m_prevWordWasEnglishSubject;
    m_lastWordWasSexLoanwordHead = temp.m_lastWordWasSexLoanwordHead;
    m_lastWordWasTunCollocationHead = temp.m_lastWordWasTunCollocationHead;
    m_lastWordWasLotCompoundHead = temp.m_lastWordWasLotCompoundHead;
    m_lastWordWasMotCompoundHead = temp.m_lastWordWasMotCompoundHead;
    m_lastWordWasAllCapsVn = temp.m_lastWordWasAllCapsVn;
    m_lastWordWasDonCompoundHead = temp.m_lastWordWasDonCompoundHead;
    m_lastWordWasAsCollocationHead = temp.m_lastWordWasAsCollocationHead;
    m_lastWordWasHoa = temp.m_lastWordWasHoa;
    m_prevTurnCanBecomeTun = false;
    m_precededByTechDelimiter = temp.m_precededByTechDelimiter;
    m_afterDigit = false;
    m_prevCollisionDisplayedLen = 0;
    m_prevCollisionRawLen = 0;
}

void NativeEngineState::syncSurroundingContext(const char *beforeContextUtf8) {
    if (m_displayedLen > 0) return;
    if (!beforeContextUtf8 || beforeContextUtf8[0] == '\0') {
        appendContextWord("");
        return;
    }
    int rawEnd = 0;
    while (beforeContextUtf8[rawEnd] != '\0') {
        ++rawEnd;
    }

    // 1. Preserve in-flight retroactive collocation state (e.g. "this ", "turn ", "sex ", "there ")
    // when the surrounding text still ends with the exact word + space just committed by the engine.
    if (m_prevCollisionDisplayedLen > 0 && rawEnd >= 2 && beforeContextUtf8[rawEnd - 1] == ' ') {
        char expectedUtf8[64]{};
        encodeWideToUtf8(m_prevCollisionDisplayed, m_prevCollisionDisplayedLen, expectedUtf8, sizeof(expectedUtf8));
        int expLen = 0;
        while (expectedUtf8[expLen] != '\0') ++expLen;
        if (expLen > 0 && rawEnd >= expLen + 1) {
            const int matchStart = rawEnd - 1 - expLen;
            const bool cleanStart = (matchStart == 0) ||
                                    beforeContextUtf8[matchStart - 1] == ' ' ||
                                    beforeContextUtf8[matchStart - 1] == '\t' ||
                                    beforeContextUtf8[matchStart - 1] == '\n' ||
                                    beforeContextUtf8[matchStart - 1] == '\r';
            bool matched = cleanStart;
            for (int i = 0; matched && i < expLen; ++i) {
                if (beforeContextUtf8[matchStart + i] != expectedUtf8[i]) {
                    matched = false;
                }
            }
            if (matched) {
                return;
            }
        }
    }

    // 2. Preserve immediate non-whitespace prefix state (URI schemes, digit-prefix "100W"/"4K60W", leading slash "/aws", tech delimiters)
    const unsigned char tailCh = static_cast<unsigned char>(beforeContextUtf8[rawEnd - 1]);
    if (tailCh != ' ' && tailCh != '\t' && tailCh != '\n' && tailCh != '\r') {
        int tokStart = rawEnd;
        while (tokStart > 0) {
            char c = beforeContextUtf8[tokStart - 1];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') break;
            --tokStart;
        }
        if (tokenContainsUriScheme(beforeContextUtf8, tokStart, rawEnd)) {
            m_inUriSchemeToken = true;
            m_uriSchemeStage = 0;
            m_uriTokenCharsAfterTrigger = (rawEnd - tokStart);
            clearDotPrefixState();
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;
            return;
        }
        clearUriSchemeState();
        bool tokHasDigit = false;
        for (int i = tokStart; i < rawEnd; ++i) {
            if (beforeContextUtf8[i] >= '0' && beforeContextUtf8[i] <= '9') {
                tokHasDigit = true;
                break;
            }
        }
        if ((tailCh >= '0' && tailCh <= '9') || (tokHasDigit && beforeContextUtf8[tokStart] >= '0' && beforeContextUtf8[tokStart] <= '9')) {
            m_afterDigit = true;
            m_precededByLeadingSlash = false;
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;
            return;
        }
        if (tailCh == '/') {
            const bool isLeadingSlash = (beforeContextUtf8[tokStart] == '/');
            m_precededByLeadingSlash = isLeadingSlash;
            m_precededByTechDelimiter = isLeadingSlash || !m_inVietnameseContext;
            m_afterDigit = false;
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;
            return;
        }
        if (tailCh == '_' || tailCh == '\\') {
            m_precededByTechDelimiter = true;
            m_precededByLeadingSlash = false;
            m_afterDigit = false;
            m_prevCollisionDisplayedLen = 0;
            m_prevCollisionRawLen = 0;
            return;
        }
    } else {
        clearUriSchemeState();
    }

    int endPos = rawEnd;
    // If trailing characters are ASCII letters (partial word before cursor), drop them before extracting context words
    while (endPos > 0) {
        unsigned char c = static_cast<unsigned char>(beforeContextUtf8[endPos - 1]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            --endPos;
        } else {
            break;
        }
    }
    while (endPos > 0) {
        char ch = beforeContextUtf8[endPos - 1];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
            --endPos;
        } else {
            break;
        }
    }
    if (endPos <= 0) {
        return;
    }
    int startPos = endPos;
    while (startPos > 0) {
        char ch = beforeContextUtf8[startPos - 1];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
            break;
        }
        --startPos;
    }
    const int wordLen = endPos - startPos;
    if (wordLen > 0 && wordLen <= 48) {
        // Also extract the word immediately preceding `lastWord` (within the same sentence)
        // so 2-word context chains such as "sin and cos" survive surrounding-text sync.
        int prevEnd = startPos;
        while (prevEnd > 0) {
            char ch = beforeContextUtf8[prevEnd - 1];
            if (ch == ' ' || ch == '\t') {
                --prevEnd;
            } else {
                break;
            }
        }
        int prevStart = prevEnd;
        while (prevStart > 0) {
            char ch = beforeContextUtf8[prevStart - 1];
            if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' ||
                ch == '.' || ch == '!' || ch == '?') {
                break;
            }
            --prevStart;
        }
        const int prevLen = prevEnd - prevStart;
        if (prevLen > 0 && prevLen <= 48 &&
            (prevStart == 0 || (beforeContextUtf8[prevStart - 1] != '.' &&
                                beforeContextUtf8[prevStart - 1] != '!' &&
                                beforeContextUtf8[prevStart - 1] != '?'))) {
            char prevWord[64]{};
            for (int i = 0; i < prevLen; ++i) {
                prevWord[i] = beforeContextUtf8[prevStart + i];
            }
            prevWord[prevLen] = '\0';
            appendContextWord(prevWord);
        }

        char lastWord[64]{};
        bool lastWordHasNonAscii = false;
        for (int i = 0; i < wordLen; ++i) {
            lastWord[i] = beforeContextUtf8[startPos + i];
            if (static_cast<unsigned char>(lastWord[i]) >= 0x80) {
                lastWordHasNonAscii = true;
            }
        }
        lastWord[wordLen] = '\0';
        bool sentenceHasNonAscii = false;
        for (int i = startPos - 1; i >= 0; --i) {
            char ch = beforeContextUtf8[i];
            if (ch == '.' || ch == '!' || ch == '?' || ch == '\n' || ch == '\r') {
                break;
            }
            if (static_cast<unsigned char>(ch) >= 0x80) {
                sentenceHasNonAscii = true;
                break;
            }
        }
        appendContextWord(lastWord);
        if (!lastWordHasNonAscii && sentenceHasNonAscii) {
            wchar_t wLower[48]{};
            for (int i = 0; i < wordLen; ++i) {
                wLower[i] = toLowerAscii(static_cast<wchar_t>(static_cast<unsigned char>(lastWord[i])));
            }
            const bool isKnownEnglish =
                isUnconditionalEnglishWord(wLower, wordLen) ||
                isEnglishContextAnchor(wLower, wordLen) ||
                isDefaultNoContextShortEnglishWord(wLower, wordLen) ||
                isContextEnglishCollisionWord(wLower, wordLen);
            if (!isKnownEnglish) {
                m_inVietnameseContext = true;
                m_hadVietnameseInSentence = true;
                m_inEnglishContext = false;
            }
        }
    }
}

void WindowsNativeEngine::syncSurroundingContext(const char *beforeContextUtf8) {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inputMethod = m_inputMethod;
    impl->m_smartBilingual = m_smartBilingual;
    impl->m_modernOrthography = m_modernOrthography;
    impl->m_grammarProfile = m_grammarProfile;
    impl->m_quickTelex = m_quickTelex;
    impl->m_extendedTelexW = m_extendedTelexW;
    impl->m_relaxedCoda = m_relaxedCoda;
    impl->m_macroEnabled = m_macroEnabled;
    impl->syncSurroundingContext(beforeContextUtf8);
}

static bool decodePrecomposedVnChar(wchar_t ch, SyllableToken &outTok, int &outTone) {
    outTok = {};
    outTone = 0;
    if (ch == 0x0111) { // đ
        outTok.baseLower = L'd';
        outTok.isUpper = false;
        outTok.shape = 4;
        return true;
    }
    if (ch == 0x0110) { // Đ
        outTok.baseLower = L'd';
        outTok.isUpper = true;
        outTok.shape = 4;
        return true;
    }
    static constexpr wchar_t kRowBaseLower[12] = {
        L'a', L'a', L'a', L'e', L'e', L'i', L'o', L'o', L'o', L'u', L'u', L'y'
    };
    static constexpr int kRowShape[12] = {
        0,    3,    1,    0,    1,    0,    0,    1,    2,    0,    2,    0
    };
    for (int r = 0; r < 12; ++r) {
        for (int c = 0; c < 6; ++c) {
            if (ch == kLowerVowelTable[r][c]) {
                outTok.baseLower = kRowBaseLower[r];
                outTok.isUpper = false;
                outTok.shape = kRowShape[r];
                outTone = c;
                return true;
            }
            if (ch == kUpperVowelTable[r][c]) {
                outTok.baseLower = kRowBaseLower[r];
                outTok.isUpper = true;
                outTok.shape = kRowShape[r];
                outTone = c;
                return true;
            }
        }
    }
    if (ch >= L'a' && ch <= L'z') {
        outTok.baseLower = ch;
        outTok.isUpper = false;
        outTok.shape = 0;
        return true;
    }
    if (ch >= L'A' && ch <= L'Z') {
        outTok.baseLower = static_cast<wchar_t>(ch + (L'a' - L'A'));
        outTok.isUpper = true;
        outTok.shape = 0;
        return true;
    }
    return false;
}

bool NativeEngineState::tryRehydrateAndFeed(const wchar_t *precedingWord, int wordLen, uint32_t codepoint) {
    if (!precedingWord || wordLen < 1 || wordLen > 6 || m_displayedLen > 0) {
        return false;
    }
    SyllableToken toks[8]{};
    int wordTone = 0;
    bool hasPreExistingVn = false;
    for (int i = 0; i < wordLen; ++i) {
        int t = 0;
        if (!decodePrecomposedVnChar(precedingWord[i], toks[i], t)) {
            return false;
        }
        if (precedingWord[i] > 0x7F) {
            hasPreExistingVn = true;
        }
        if (t != 0) {
            if (wordTone != 0) {
                return false;
            }
            wordTone = t;
        }
    }

    NativeEngineState temp = *this;
    temp.clearWordState();
    for (int i = 0; i < wordLen; ++i) {
        temp.m_tokens[i] = toks[i];
    }
    temp.m_tokenLen = wordLen;
    temp.m_tone = wordTone;
    temp.rebuildCanonicalRawFromTokens();
    temp.m_suppressEnglishRestoreAfterBackspace = hasPreExistingVn;
    temp.m_displayedLen = temp.composeOutputWord(temp.m_displayed, kMaxWordTokens);
    if (temp.m_displayedLen != wordLen || std::wmemcmp(temp.m_displayed, precedingWord, wordLen) != 0) {
        return false;
    }

    int32_t act = temp.feedChar(codepoint);
    if (act != static_cast<int32_t>(Action::Replace) ||
        temp.m_displayedLen != wordLen ||
        std::wmemcmp(temp.m_displayed, precedingWord, wordLen) == 0 ||
        !temp.isValidVietnameseSyllable() ||
        !temp.hasVietnameseTransformation() ||
        temp.shouldRestoreRawEnglish()) {
        return false;
    }

    if (m_smartBilingual && !hasPreExistingVn) {
        wchar_t rawLower[kMaxWordTokens]{};
        for (int i = 0; i < temp.m_rawLen; ++i) {
            rawLower[i] = toLowerAscii(temp.m_rawWord[i]);
        }
        if (isUnconditionalEnglishWord(rawLower, temp.m_rawLen) ||
            isContextEnglishCollisionWord(rawLower, temp.m_rawLen) ||
            isExtendedEnglishEscapeWord(rawLower, temp.m_rawLen) ||
            isDefaultNoContextShortEnglishWord(rawLower, temp.m_rawLen)) {
            return false;
        }
    }

    int commonPrefix = 0;
    while (commonPrefix < wordLen && precedingWord[commonPrefix] == temp.m_displayed[commonPrefix]) {
        ++commonPrefix;
    }
    temp.m_lastBackspaces = wordLen - commonPrefix;
    encodeWideToUtf8(
        temp.m_displayed + commonPrefix,
        wordLen - commonPrefix,
        temp.m_lastTextUtf8,
        sizeof(temp.m_lastTextUtf8)
    );
    *this = temp;
    return true;
}

bool WindowsNativeEngine::tryRehydrateAndFeed(const wchar_t *precedingWord, int wordLen, uint32_t codepoint) {
    auto *impl = getImpl(m_opaqueState);
    impl->m_inputMethod = m_inputMethod;
    impl->m_smartBilingual = m_smartBilingual;
    impl->m_modernOrthography = m_modernOrthography;
    impl->m_grammarProfile = m_grammarProfile;
    impl->m_quickTelex = m_quickTelex;
    impl->m_extendedTelexW = m_extendedTelexW;
    impl->m_relaxedCoda = m_relaxedCoda;
    impl->m_macroEnabled = m_macroEnabled;
    if (!impl->tryRehydrateAndFeed(precedingWord, wordLen, codepoint)) {
        return false;
    }
    syncOut(this, impl, m_lastBackspaces, m_lastTextUtf8, m_lastCommitDiffBackspaces, m_lastCommitDiffTextUtf8, m_composingFlag, m_activeWordFlag);
    return true;
}

} // namespace vielotus_win

#if defined(_WIN32)
#define VIELOTUS_CAPI_EXPORT extern "C" __declspec(dllexport)
#else
#define VIELOTUS_CAPI_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

struct VieLotusNativeCapiSession {
    vielotus_win::NativeEngineState impl{};
    int32_t lastAction{0};
    int32_t postCommitBackspaceStep{0};
    char composingUtf8[vielotus_win::kMaxUtf8Bytes]{};
    char rawUtf8[vielotus_win::kMaxUtf8Bytes]{};
    char lastTextUtf8[vielotus_win::kMaxUtf8Bytes]{};

    void syncStrings() {
        vielotus_win::NativeEngineState::encodeWideToUtf8(impl.m_displayed, impl.m_displayedLen, composingUtf8, vielotus_win::kMaxUtf8Bytes);
        vielotus_win::NativeEngineState::encodeWideToUtf8(impl.m_rawWord, impl.m_rawLen, rawUtf8, vielotus_win::kMaxUtf8Bytes);
        for (int i = 0; i < vielotus_win::kMaxUtf8Bytes; ++i) {
            lastTextUtf8[i] = impl.m_lastTextUtf8[i];
            if (lastTextUtf8[i] == '\0') break;
        }
    }
};

inline VieLotusNativeCapiSession *asSession(void *ptr) {
    return reinterpret_cast<VieLotusNativeCapiSession *>(ptr);
}

} // namespace

VIELOTUS_CAPI_EXPORT void *vielotus_create_session(void) {
    auto *s = new VieLotusNativeCapiSession();
    s->impl.clearWordState();
    return s;
}

VIELOTUS_CAPI_EXPORT void vielotus_destroy_session(void *session) {
    delete asSession(session);
}

VIELOTUS_CAPI_EXPORT void vielotus_reset_session(void *session) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.resetAllState();
    s->impl.m_afterDigit = false;
    s->impl.m_precededByLeadingSlash = false;
    s->impl.m_precededByMacroDelimiter = false;
    s->impl.m_prevCollisionDisplayedLen = 0;
    s->impl.m_prevCollisionRawLen = 0;
    s->lastAction = 4;
    s->postCommitBackspaceStep = 0;
    s->impl.m_lastIsOverride = false;
    s->syncStrings();
}

VIELOTUS_CAPI_EXPORT void vielotus_clear_context(void *session) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.clearContextState();
}

VIELOTUS_CAPI_EXPORT void vielotus_set_input_method(void *session, int32_t method) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.setInputMethod(method == 1 ? vielotus_win::InputMethod::VNI : vielotus_win::InputMethod::Telex);
    s->postCommitBackspaceStep = 0;
    s->syncStrings();
}

VIELOTUS_CAPI_EXPORT void vielotus_set_grammar_profile(void *session, int32_t profile) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_grammarProfile = (profile == 0) ? 0 : 1;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_get_grammar_profile(void *session) {
    auto *s = asSession(session);
    if (!s) return 1;
    return s->impl.m_grammarProfile;
}

VIELOTUS_CAPI_EXPORT void vielotus_set_smart_bilingual(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_smartBilingual = enabled;
}

VIELOTUS_CAPI_EXPORT void vielotus_set_modern_orthography(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_modernOrthography = enabled;
}

VIELOTUS_CAPI_EXPORT void vielotus_set_quick_telex(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_quickTelex = enabled;
}

VIELOTUS_CAPI_EXPORT void vielotus_set_extended_telex_w(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_extendedTelexW = enabled;
}

VIELOTUS_CAPI_EXPORT void vielotus_set_macro_enabled(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_macroEnabled = enabled;
}

VIELOTUS_CAPI_EXPORT bool vielotus_load_macros_json(const char *json_utf8) {
    return vielotus_win::WindowsNativeEngine::loadMacrosJson(json_utf8);
}

VIELOTUS_CAPI_EXPORT void vielotus_reset_default_macros(void) {
    vielotus_win::WindowsNativeEngine::resetDefaultMacros();
}

VIELOTUS_CAPI_EXPORT void vielotus_set_relaxed_coda(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_relaxedCoda = enabled;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_feed_char(void *session, uint32_t codepoint) {
    auto *s = asSession(session);
    if (!s) return 0;
    const int32_t prevPostStep = s->postCommitBackspaceStep;
    s->postCommitBackspaceStep = 0;
    if (prevPostStep == 2 && s->impl.m_armedAfterSpace && s->impl.m_displayedLen == 0 &&
        !vielotus_win::NativeEngineState::isWordBoundaryDelimiter(codepoint) &&
        (vielotus_win::isAsciiAlpha(codepoint) ||
         (s->impl.m_inputMethod == vielotus_win::InputMethod::VNI &&
          vielotus_win::isAsciiDigit(codepoint) &&
          !s->impl.m_undoLiteralLock))) {
        s->impl.restoreArmedAfterSpaceWord();
    }
    if (s->impl.m_displayedLen > 0 &&
        !vielotus_win::NativeEngineState::isWordBoundaryDelimiter(codepoint) &&
        !vielotus_win::isAsciiAlpha(codepoint) &&
        !(s->impl.m_inputMethod == vielotus_win::InputMethod::VNI && vielotus_win::isAsciiDigit(codepoint) && s->impl.m_tokenLen > 0 && !s->impl.m_literalLock)) {
        s->impl.m_pendingBoundaryCp = codepoint;
        int32_t act = s->impl.commitWord();
        s->impl.m_pendingBoundaryCp = 0;
        s->impl.m_afterDigit = vielotus_win::isAsciiDigit(codepoint);
        s->impl.m_precededByMacroDelimiter = vielotus_win::isMacroTechnicalDelimiter(codepoint);
        if (codepoint == '@') {
            s->impl.m_precededByTechDelimiter = true;
        }
        s->impl.m_precededByLeadingSlash = false;
        s->lastAction = act;
        s->syncStrings();
        return act;
    }
    int32_t act = s->impl.feedChar(codepoint);
    if (act == 3 && codepoint == ' ' && s->impl.m_armedAfterSpace) {
        s->postCommitBackspaceStep = 1;
    }
    s->lastAction = act;
    s->syncStrings();
    return act;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_commit_word(void *session) {
    auto *s = asSession(session);
    if (!s) return 0;
    s->postCommitBackspaceStep = 0;
    int32_t act = s->impl.commitWord();
    s->lastAction = act;
    s->syncStrings();
    return act;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_feed_backspace(void *session) {
    auto *s = asSession(session);
    if (!s) return 0;
    if (s->impl.m_typingLanguage != vielotus_win::TypingLanguage::Vietnamese) {
        int32_t act = s->impl.feedBackspace();
        s->lastAction = act;
        s->syncStrings();
        return act;
    }
    if (s->impl.m_displayedLen == 0) {
        if (s->impl.m_macroUndoArmed) {
            int32_t act = s->impl.feedBackspace();
            s->lastAction = act;
            s->syncStrings();
            return act;
        }
        if (s->impl.m_inUriSchemeToken) {
            int32_t act = s->impl.feedBackspace();
            s->lastAction = act;
            s->syncStrings();
            return act;
        }
        if (s->impl.m_rearmAfterSpacePendingIdleBs) {
            s->impl.m_rearmAfterSpacePendingIdleBs = false;
            s->impl.m_afterDigit = false;
            s->impl.m_armedAfterSpace = (s->impl.m_undoTokenLen > 0);
            s->postCommitBackspaceStep = s->impl.m_armedAfterSpace ? 1 : 0;
            s->lastAction = 0;
            s->impl.m_lastBackspaces = 0;
            s->impl.m_lastTextUtf8[0] = '\0';
            s->syncStrings();
            return 0;
        }
        if (s->postCommitBackspaceStep == 1 && s->impl.m_armedAfterSpace) {
            s->postCommitBackspaceStep = 2;
            s->lastAction = 0;
            s->impl.m_lastBackspaces = 0;
            s->impl.m_lastTextUtf8[0] = '\0';
            s->syncStrings();
            return 0;
        }
        if (s->postCommitBackspaceStep == 2 && s->impl.m_armedAfterSpace) {
            s->postCommitBackspaceStep = 0;
            s->impl.restoreArmedAfterSpaceWord();
            int32_t act = s->impl.feedBackspace();
            s->lastAction = act;
            s->syncStrings();
            return act;
        }
        s->postCommitBackspaceStep = 0;
        s->impl.m_armedAfterSpace = false;
        s->lastAction = 0;
        s->syncStrings();
        return 0;
    }
    int32_t act = s->impl.feedBackspace();
    if (s->impl.m_displayedLen == 0 && s->impl.m_armedAfterSpace) {
        s->postCommitBackspaceStep = 1;
    }
    s->lastAction = act;
    s->syncStrings();
    return act;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_feed_key(void *session, uint32_t key_code, char char_code, uint32_t modifiers) {
    (void)modifiers;
    if (!session) return 0;
    if (key_code == 51 || key_code == 8) {
        return vielotus_feed_backspace(session);
    }
    if (char_code >= 32 && char_code < 127) {
        return vielotus_feed_char(session, static_cast<uint32_t>(static_cast<unsigned char>(char_code)));
    }
    return 0;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_feed_char_ex(void *session, uint32_t codepoint, int32_t *out_backspaces, const char **out_text) {
    int32_t act = vielotus_feed_char(session, codepoint);
    auto *s = asSession(session);
    if (!s) return act;
    if (out_backspaces) *out_backspaces = s->impl.m_lastBackspaces;
    if (out_text) *out_text = s->lastTextUtf8;
    return act;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_get_last_action(void *session) {
    auto *s = asSession(session);
    return s ? s->lastAction : 0;
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_get_last_backspaces(void *session) {
    auto *s = asSession(session);
    return s ? s->impl.m_lastBackspaces : 0;
}

VIELOTUS_CAPI_EXPORT const char *vielotus_get_last_text(void *session) {
    auto *s = asSession(session);
    return s ? s->lastTextUtf8 : "";
}

VIELOTUS_CAPI_EXPORT bool vielotus_get_last_is_override(void *session) {
    auto *s = asSession(session);
    return s ? s->impl.m_lastIsOverride : false;
}

VIELOTUS_CAPI_EXPORT bool vielotus_is_composing(void *session) {
    auto *s = asSession(session);
    return s ? (s->impl.m_displayedLen > 0) : false;
}

VIELOTUS_CAPI_EXPORT const char *vielotus_get_composing_text(void *session) {
    auto *s = asSession(session);
    if (!s) return "";
    s->syncStrings();
    return s->composingUtf8;
}

VIELOTUS_CAPI_EXPORT const char *vielotus_get_raw_text(void *session) {
    auto *s = asSession(session);
    if (!s) return "";
    s->syncStrings();
    return s->rawUtf8;
}

VIELOTUS_CAPI_EXPORT void vielotus_append_context(void *session, const char *context_word) {
    auto *s = asSession(session);
    if (!s || !context_word) return;
    s->impl.appendContextWord(context_word);
}

VIELOTUS_CAPI_EXPORT void vielotus_sync_armed_word(void *session, const char *before_context_utf8) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.syncSurroundingContext(before_context_utf8);
}

VIELOTUS_CAPI_EXPORT const char *vielotus_get_version(void) {
    return "2.1.8";
}

VIELOTUS_CAPI_EXPORT const char *vielotus_get_build_stamp(void) {
    return "2.1.8-r32 (PureTSF+DirectMode+DisplayAttrNoUL+WOW64+AppContainerPrefs+LangHud+BrokerIM)";
}

VIELOTUS_CAPI_EXPORT void vielotus_set_typing_language(void *session, int32_t language) {
    auto *s = asSession(session);
    if (!s) return;
    const int32_t clamped = (language >= 0 && language <= 7) ? language : 0;
    s->impl.setTypingLanguage(static_cast<vielotus_win::TypingLanguage>(clamped));
    s->postCommitBackspaceStep = 0;
    s->lastAction = 4;
    s->syncStrings();
}

VIELOTUS_CAPI_EXPORT int32_t vielotus_get_typing_language(void *session) {
    auto *s = asSession(session);
    if (!s) return 0;
    return static_cast<int32_t>(s->impl.m_typingLanguage);
}

VIELOTUS_CAPI_EXPORT void vielotus_set_latin_auto_accent(void *session, bool enabled) {
    auto *s = asSession(session);
    if (!s) return;
    s->impl.m_latinAutoAccent = enabled;
}

VIELOTUS_CAPI_EXPORT bool vielotus_get_latin_auto_accent(void *session) {
    auto *s = asSession(session);
    if (!s) return true;
    return s->impl.m_latinAutoAccent;
}

VIELOTUS_CAPI_EXPORT bool vielotus_has_latin_pending_undo(void *session) {
    auto *s = asSession(session);
    if (!s) return false;
    return s->impl.m_typingLanguage != vielotus_win::TypingLanguage::Vietnamese &&
           s->impl.m_latinHasPendingUndo &&
           s->impl.m_latinTokenLen == 0;
}

VIELOTUS_CAPI_EXPORT uint32_t vielotus_supported_clipboard_modes(int32_t language) {
    const int32_t clamped = (language >= 0 && language <= 7) ? language : 0;
    return vielotus_win::WindowsNativeEngine::supportedClipboardModes(
        static_cast<vielotus_win::TypingLanguage>(clamped)
    );
}

VIELOTUS_CAPI_EXPORT bool vielotus_convert_text_charset(
    const char *input_utf8,
    int32_t mode,
    int32_t language,
    char *out_utf8,
    int32_t max_out,
    int32_t *out_len
) {
    const int32_t clampedLang = (language >= 0 && language <= 7) ? language : 0;
    return vielotus_win::WindowsNativeEngine::convertClipboardUtf8(
        input_utf8,
        static_cast<vielotus_win::ClipboardCharsetMode>(mode),
        static_cast<vielotus_win::TypingLanguage>(clampedLang),
        out_utf8,
        max_out,
        out_len
    );
}
