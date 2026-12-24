/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <string>
#include "WinL10nCatalog.h"

namespace win_l10n {

enum class UiLang : uint32_t {
    Vi     = 0,
    En     = 1,
    Es     = 2,
    Pt     = 3,
    Fr     = 4,
    De     = 5,
    Id     = 6,
    It     = 7,
    ZhHans = 8,
    ZhHant = 9,
    Ja     = 10,
    Ko     = 11,
    Th     = 12,
    Ar     = 13,
    Ru     = 14
};

inline constexpr uint32_t kMaxUiLanguagePref = 15u;

inline uint32_t NormalizeUiLanguagePref(uint32_t uiLangPref) {
    return (uiLangPref <= kMaxUiLanguagePref) ? uiLangPref : 0u;
}

inline UiLang DetectSystemUiLanguage() {
    const LANGID langId = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(langId)) {
    case LANG_VIETNAMESE: return UiLang::Vi;
    case LANG_ENGLISH:    return UiLang::En;
    case LANG_SPANISH:    return UiLang::Es;
    case LANG_PORTUGUESE: return UiLang::Pt;
    case LANG_FRENCH:     return UiLang::Fr;
    case LANG_GERMAN:     return UiLang::De;
    case LANG_INDONESIAN: return UiLang::Id;
    case LANG_ITALIAN:    return UiLang::It;
    case LANG_CHINESE: {
        const WORD sub = SUBLANGID(langId);
        if (sub == SUBLANG_CHINESE_TRADITIONAL ||
            sub == SUBLANG_CHINESE_HONGKONG ||
            sub == SUBLANG_CHINESE_MACAU) {
            return UiLang::ZhHant;
        }
        return UiLang::ZhHans;
    }
    case LANG_JAPANESE:   return UiLang::Ja;
    case LANG_KOREAN:     return UiLang::Ko;
    case LANG_THAI:       return UiLang::Th;
    case LANG_ARABIC:     return UiLang::Ar;
    case LANG_RUSSIAN:    return UiLang::Ru;
    default:              return UiLang::En;
    }
}

inline UiLang ResolveUiLanguage(uint32_t uiLangPref) {
    const uint32_t normalized = NormalizeUiLanguagePref(uiLangPref);
    if (normalized >= 1u && normalized <= kMaxUiLanguagePref) {
        return static_cast<UiLang>(normalized - 1u);
    }
    return DetectSystemUiLanguage();
}

inline bool ResolveWindowsIsEnglish(uint32_t uiLangPref) {
    return ResolveUiLanguage(uiLangPref) != UiLang::Vi;
}

inline bool IsRtlUiLanguage(UiLang lang) {
    return lang == UiLang::Ar;
}

inline const wchar_t *LanguageShortLabel(uint32_t uiLangPref) {
    switch (NormalizeUiLanguagePref(uiLangPref)) {
    case 1u:  return L"VI";
    case 2u:  return L"EN";
    case 3u:  return L"ES";
    case 4u:  return L"PT";
    case 5u:  return L"FR";
    case 6u:  return L"DE";
    case 7u:  return L"ID";
    case 8u:  return L"IT";
    case 9u:  return L"\u7B80\u4E2D";
    case 10u: return L"\u7E41\u4E2D";
    case 11u: return L"JA";
    case 12u: return L"KO";
    case 13u: return L"TH";
    case 14u: return L"AR";
    case 15u: return L"RU";
    default:  return L"Auto";
    }
}

inline const wchar_t *LanguageOptionTitle(uint32_t uiLangPref, UiLang resolved) {
    switch (uiLangPref) {
    case 0u:
        switch (resolved) {
        case UiLang::Vi:     return L"T\u1EF1 \u0111\u1ED9ng (Theo Windows)";
        case UiLang::Es:     return L"Autom\u00E1tico (Sistema)";
        case UiLang::Pt:     return L"Autom\u00E1tico (Sistema)";
        case UiLang::Fr:     return L"Auto (Syst\u00E8me)";
        case UiLang::De:     return L"Automatisch (System)";
        case UiLang::Id:     return L"Otomatis (Sistem)";
        case UiLang::It:     return L"Automatico (Sistema)";
        case UiLang::ZhHans: return L"\u81EA\u52A8\uFF08\u8DDF\u968F\u7CFB\u7EDF\uFF09";
        case UiLang::ZhHant: return L"\u81EA\u52D5\uFF08\u8DDF\u96A8\u7CFB\u7D71\uFF09";
        case UiLang::Ja:     return L"\u81EA\u52D5\uFF08\u30B7\u30B9\u30C6\u30E0\uFF09";
        case UiLang::Ko:     return L"\uC790\uB3D9 (\uC2DC\uC2A4\uD15C)";
        case UiLang::Th:     return L"\u0E2D\u0E31\u0E15\u0E42\u0E19\u0E21\u0E31\u0E15\u0E34 (\u0E15\u0E32\u0E21\u0E23\u0E30\u0E1A\u0E1A)";
        case UiLang::Ar:     return L"\u062A\u0644\u0642\u0627\u0626\u064A (\u0627\u0644\u0646\u0638\u0627\u0645)";
        case UiLang::Ru:     return L"\u0410\u0432\u0442\u043E (\u0421\u0438\u0441\u0442\u0435\u043C\u0430)";
        default:             return L"Auto (System)";
        }
    case 1u:  return L"Ti\u1EBFng Vi\u1EC7t";
    case 2u:  return L"English";
    case 3u:  return L"Espa\u00F1ol";
    case 4u:  return L"Portugu\u00EAs";
    case 5u:  return L"Fran\u00E7ais";
    case 6u:  return L"Deutsch";
    case 7u:  return L"Bahasa Indonesia";
    case 8u:  return L"Italiano";
    case 9u:  return L"\u7B80\u4F53\u4E2D\u6587";
    case 10u: return L"\u7E41\u9AD4\u4E2D\u6587";
    case 11u: return L"\u65E5\u672C\u8A9E";
    case 12u: return L"\uD55C\uAD6D\uC5B4";
    case 13u: return L"\u0E44\u0E17\u0E22";
    case 14u: return L"\u0627\u0644\u0639\u0631\u0628\u064A\u0629";
    case 15u: return L"\u0420\u0443\u0441\u0441\u043A\u0438\u0439";
    default:  return L"English";
    }
}

inline const wchar_t *TypingLanguageCode(uint32_t langId) {
    switch (langId) {
    case 0u: return L"VI";
    case 1u: return L"EN";
    case 2u: return L"ES";
    case 3u: return L"PT";
    case 4u: return L"FR";
    case 5u: return L"DE";
    case 6u: return L"ID";
    case 7u: return L"IT";
    default: return L"VI";
    }
}

inline const wchar_t *TypingLanguageNativeName(uint32_t langId) {
    switch (langId) {
    case 0u: return L"Ti\u1EBFng Vi\u1EC7t";
    case 1u: return L"English";
    case 2u: return L"Espa\u00F1ol";
    case 3u: return L"Portugu\u00EAs";
    case 4u: return L"Fran\u00E7ais";
    case 5u: return L"Deutsch";
    case 6u: return L"Bahasa Indonesia";
    case 7u: return L"Italiano";
    default: return L"Ti\u1EBFng Vi\u1EC7t";
    }
}

inline const wchar_t *TrKey(UiLang lang, const wchar_t *viText, const wchar_t *enText) {
    if (lang == UiLang::Vi) {
        return viText ? viText : (enText ? enText : L"");
    }
    const wchar_t *fallback = enText ? enText : (viText ? viText : L"");
    if (lang == UiLang::En || kWinL10nTableCount == 0 || !enText) {
        return fallback;
    }
    const uint32_t raw = static_cast<uint32_t>(lang);
    if (raw < 2u || raw > 14u) {
        return fallback;
    }
    const uint32_t col = raw - 2u;
    const WinL10nEntry *begin = kWinL10nTable;
    const WinL10nEntry *end = kWinL10nTable + kWinL10nTableCount;
    const WinL10nEntry *it = std::lower_bound(
        begin, end, enText,
        [](const WinL10nEntry &entry, const wchar_t *key) {
            return std::wcscmp(entry.key, key) < 0;
        }
    );
    if (it != end && std::wcscmp(it->key, enText) == 0) {
        const wchar_t *translated = it->langs[col];
        if (translated != nullptr && translated[0] != L'\0') {
            return translated;
        }
    }
    return fallback;
}

inline std::wstring ReplacePlaceholders(
    const wchar_t *tmpl,
    const std::wstring &arg0 = L"",
    const std::wstring &arg1 = L""
) {
    std::wstring out = tmpl ? tmpl : L"";
    auto replaceAll = [&](const wchar_t *token, const std::wstring &val) {
        size_t pos = 0;
        const size_t tokenLen = std::wcslen(token);
        while ((pos = out.find(token, pos)) != std::wstring::npos) {
            out.replace(pos, tokenLen, val);
            pos += val.size();
        }
    };
    replaceAll(L"{0}", arg0);
    replaceAll(L"{1}", arg1);
    return out;
}

inline const wchar_t *Tr(bool isEn, const wchar_t *viText, const wchar_t *enText) {
    return isEn ? enText : viText;
}

inline const wchar_t *Tr8(
    UiLang lang,
    const wchar_t *vi,
    const wchar_t *en,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *
) {
    return TrKey(lang, vi, en);
}

inline const wchar_t *TrUi(
    uint32_t uiLangPref,
    const wchar_t *vi,
    const wchar_t *en,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *,
    const wchar_t *
) {
    return TrKey(ResolveUiLanguage(uiLangPref), vi, en);
}

inline const wchar_t *StrTabSettings(UiLang l) {
    return TrKey(l, L"C\u00E0i \u0111\u1EB7t", L"Settings");
}

inline const wchar_t *StrTabAbout(UiLang l) {
    return TrKey(l, L"Th\u00F4ng tin", L"About");
}

inline const wchar_t *StrSubtitleHero(UiLang l) {
    return TrKey(
        l,
        L"B\u00E0n ph\u00EDm \u0111a ng\u00F4n ng\u1EEF to\u00E0n c\u1EA7u \u2022 100% Offline \u2022 Chu\u1EA9n Windows TSF",
        L"Global Multilingual Keyboard \u2022 100% Offline \u2022 Native Windows TSF"
    );
}

inline const wchar_t *StrSectionLanguageTyping(UiLang l) {
    return TrKey(l, L"Ki\u1EC3u g\u00F5 & ng\u00F4n ng\u1EEF", L"Language & typing");
}

inline const wchar_t *StrManageLanguages(UiLang l) {
    return TrKey(l, L"Ng\u00F4n ng\u1EEF", L"Languages");
}

inline const wchar_t *StrSectionUtilities(UiLang l) {
    return TrKey(l, L"Ti\u1EC7n \u00EDch & t\u01B0\u01A1ng th\u00EDch", L"Utilities & compatibility");
}

inline const wchar_t *StrOpenSettingsMenu(UiLang l) {
    return TrKey(l, L"M\u1EDF B\u1EA3ng \u0110i\u1EC1u Khi\u1EC3n SenBoard...", L"Open SenBoard Settings...");
}

inline const wchar_t *StrClipboardButton(UiLang l) {
    return TrKey(l, L"Chuy\u1EC3n m\u00E3 \u25BE", L"Clipboard \u25BE");
}

inline const wchar_t *StrClipboardSubmenu(UiLang l) {
    return TrKey(l, L"Chuy\u1EC3n m\u00E3 & \u0110\u1ECBnh d\u1EA1ng Clipboard", L"Clipboard Tools");
}

inline const wchar_t *StrClipboardNfdMenu(UiLang l) {
    return TrKey(l, L"Chu\u1EA9n h\u00F3a Unicode (NFD \u2192 NFC)", L"Normalize Unicode (NFD \u2192 NFC)");
}

inline const wchar_t *StrClipboardStripDiacriticsMenu(UiLang l) {
    return TrKey(l, L"Lo\u1EA1i b\u1ECF d\u1EA5u ti\u1EBFng Vi\u1EC7t & Latin", L"Remove Diacritics / Accents");
}

inline const wchar_t *StrClipboardUppercaseMenu(UiLang l) {
    return TrKey(l, L"\u0110\u1ED5i th\u00E0nh CH\u1EEE HOA (UPPERCASE)", L"Convert to UPPERCASE");
}

inline const wchar_t *StrClipboardLowercaseMenu(UiLang l) {
    return TrKey(l, L"\u0110\u1ED5i th\u00E0nh ch\u1EEF th\u01B0\u1EDDng (lowercase)", L"Convert to lowercase");
}

inline const wchar_t *StrClipboardTitleCaseMenu(UiLang l) {
    return TrKey(l, L"Vi\u1EBFt Hoa Ch\u1EEF C\u00E1i \u0110\u1EA7u T\u1EEB (Title Case)", L"Convert to Title Case");
}

inline const wchar_t *StrClipboardTcvn3Menu(UiLang l) {
    return TrKey(l, L"TCVN3 (.VnTime) \u2192 Unicode", L"TCVN3 (.VnTime) \u2192 Unicode");
}

inline const wchar_t *StrClipboardVniMenu(UiLang l) {
    return TrKey(l, L"VNI Windows \u2192 Unicode", L"VNI Windows \u2192 Unicode");
}

inline const wchar_t *StrClipboardToTcvn3Menu(UiLang l) {
    return TrKey(
        l,
        L"Unicode \u2192 TCVN3 (.VnTime, ch\u1EEF hoa c\u00F3 d\u1EA5u h\u1EA1 th\u01B0\u1EDDng)",
        L"Unicode \u2192 TCVN3 (.VnTime, accented caps lowercase)"
    );
}

inline const wchar_t *StrClipboardToVniMenu(UiLang l) {
    return TrKey(l, L"Unicode \u2192 VNI Windows", L"Unicode \u2192 VNI Windows");
}

inline const wchar_t *StrToggleHotkeyTitle(UiLang l) {
    return TrKey(l, L"Ph\u00EDm t\u1EAFt chuy\u1EC3n ng\u00F4n ng\u1EEF", L"Language Switch Hotkey");
}

inline const wchar_t *StrToggleHotkeyOff(UiLang l) {
    return TrKey(l, L"T\u1EAFt ph\u00EDm t\u1EAFt", L"Hotkey Off");
}

inline const wchar_t *StrToggleHotkeyPill(UiLang l, uint32_t mode) {
    switch (mode) {
    case 0u: return L"Ctrl+Space";
    case 2u: return L"Ctrl+Shift+L";
    case 3u: return L"Alt+Shift+Space";
    case 4u: return L"Ctrl+Shift+Space";
    case 1u:
    default: return StrToggleHotkeyOff(l);
    }
}

inline const wchar_t *StrToggleHotkeyOnSub(UiLang l) {
    return TrKey(
        l,
        L"Ctrl+Space: \u0110\u1ED5i gi\u1EEFa Ti\u1EBFng Vi\u1EC7t & ch\u1EBF \u0111\u1ED9 ch\u1ECDn",
        L"Ctrl+Space: Cycle Vietnamese & selected languages"
    );
}

inline const wchar_t *StrToggleHotkeyOffSub(UiLang l) {
    return TrKey(
        l,
        L"T\u1EAFt ph\u00EDm t\u1EAFt \u2022 Ch\u1ECDn l\u1EA1i \u1EDF thanh Taskbar [VI]/[EN]",
        L"Hotkey Off \u2022 Switch from Taskbar [VI]/[EN] menu"
    );
}

inline const wchar_t *StrPerAppLangTitle(UiLang l) {
    return TrKey(l, L"Nh\u1EDB ng\u00F4n ng\u1EEF theo \u1EE9ng d\u1EE5ng", L"Remember Language per App");
}

inline const wchar_t *StrPerAppLangOnSub(UiLang l) {
    return TrKey(
        l,
        L"\u0110ang b\u1EADt \u2022 T\u00E1ch ri\u00EAng VI/EN cho t\u1EEBng \u1EE9ng d\u1EE5ng (.exe)",
        L"On \u2022 Keep VI/EN separate per application"
    );
}

inline const wchar_t *StrPerAppLangOffSub(UiLang l) {
    return TrKey(
        l,
        L"\u0110ang t\u1EAFt \u2022 \u0110\u1ED3ng b\u1ED9 ng\u00F4n ng\u1EEF g\u00F5 tr\u00EAn to\u00E0n h\u1EC7 th\u1ED1ng",
        L"Off \u2022 Share one active language across all apps"
    );
}

inline const wchar_t *StrSmartBilingualTitle(UiLang l) {
    return TrKey(l, L"Song ng\u1EEF th\u00F4ng minh", L"Smart Bilingual");
}

inline const wchar_t *StrSmartBilingualOnSub(UiLang l) {
    return TrKey(l, L"\u0110ang b\u1EADt \u2022 T\u1EF1 gi\u1EEF t\u1EEB ti\u1EBFng Anh khi g\u00F5", L"On \u2022 Auto-restore English words");
}

inline const wchar_t *StrSmartBilingualOffSub(UiLang l) {
    return TrKey(
        l,
        L"\u0110ang t\u1EAFt (thu\u1EA7n Vi\u1EC7t: dud \u2192 \u0111u) \u2022 B\u1EADt \u0111\u1EC3 gi\u1EEF t\u1EEB ti\u1EBFng Anh",
        L"Off (pure VI: dud \u2192 \u0111u) \u2022 Turn on to keep English"
    );
}

inline const wchar_t *StrAutoFixLabel(UiLang l) {
    return TrKey(l, L"T\u1EF1 s\u1EEDa ch\u00EDnh t\u1EA3 (Auto-Fix)", L"English Auto-Fix");
}

inline const wchar_t *StrAutoAccentLabel(UiLang l) {
    return TrKey(l, L"T\u1EF1 th\u00EAm d\u1EA5u (Auto-Accent)", L"Auto-Accent");
}

inline const wchar_t *StrFeedbackLabel(UiLang l) {
    return TrKey(l, L"G\u00F3p \u00FD / B\u00E1o l\u1ED7i", L"Send Feedback");
}

inline const wchar_t *StrAboutTagline(UiLang l) {
    return TrKey(
        l,
        L"\"H\u00E3y \u0111\u1EC3 vi\u1EC7c g\u00F5 l\u00E0 g\u00F5 \u2014 d\u00F9 b\u1EA1n g\u00F5 ng\u00F4n ng\u1EEF n\u00E0o, nhanh hay ch\u1EADm, SenBoard lu\u00F4n theo k\u1ECBp t\u1EF1 nhi\u00EAn.\"",
        L"\"Just type naturally \u2014 in any language, fast or slow, SenBoard keeps up effortlessly.\""
    );
}

inline const wchar_t *StrIndonesianCleanSub(UiLang l) {
    return TrKey(
        l,
        L"G\u00F5 ti\u1EBFng Indonesia ti\u00EAu chu\u1EA9n (kh\u00F4ng t\u1EF1 th\u00EAm d\u1EA5u)",
        L"Standard clean Indonesian typing (no forced diacritics)"
    );
}

inline const wchar_t *StrLatinAutoAccentExamples(uint32_t typingLangId) {
    switch (typingLangId) {
    case 1u: return L"dont \u2192 don't \u2022 becuase \u2192 because \u2022 teh \u2192 the";
    case 2u: return L"espanol \u2192 espa\u00F1ol \u2022 nino \u2192 ni\u00F1o \u2022 manana \u2192 ma\u00F1ana";
    case 3u: return L"voce \u2192 voc\u00EA \u2022 nao \u2192 n\u00E3o \u2022 tambem \u2192 tamb\u00E9m";
    case 4u: return L"etat \u2192 \u00E9tat \u2022 l'etat \u2192 l'\u00E9tat \u2022 deja \u2192 d\u00E9j\u00E0";
    case 5u: return L"uber \u2192 \u00FCber \u2022 fur \u2192 f\u00FCr \u2022 schon \u2192 sch\u00F6n";
    case 7u: return L"perche \u2192 perch\u00E9 \u2022 citta \u2192 citt\u00E0 \u2022 piu \u2192 pi\u00F9";
    default: return L"espanol \u2192 espa\u00F1ol \u2022 etat \u2192 \u00E9tat \u2022 uber \u2192 \u00FCber";
    }
}

inline const wchar_t *StrUpdateCheck(UiLang l) {
    return TrKey(l, L"Ki\u1EC3m tra c\u1EADp nh\u1EADt", L"Check Updates");
}

inline const wchar_t *StrUpdateChecking(UiLang l) {
    return TrKey(l, L"\u0110ang ki\u1EC3m tra...", L"Checking...");
}

inline const wchar_t *StrUpdateUpToDate(UiLang l) {
    return TrKey(l, L"\u2713 B\u1EA3n m\u1EDBi nh\u1EA5t", L"\u2713 Up to date");
}

inline const wchar_t *StrUpdateRetry(UiLang l) {
    return TrKey(l, L"Th\u1EED l\u1EA1i c\u1EADp nh\u1EADt", L"Retry Update");
}

inline const wchar_t *StrUpdateDialogTitle(UiLang l) {
    return TrKey(l, L"C\u1EADp nh\u1EADt SenBoard", L"SenBoard Update");
}

inline const wchar_t *StrUpdateNowBtn(UiLang l) {
    return TrKey(l, L"C\u1EADp nh\u1EADt ngay", L"Update Now");
}

inline const wchar_t *StrUpdateLaterBtn(UiLang l) {
    return TrKey(l, L"\u0110\u1EC3 sau", L"Later");
}

} // namespace win_l10n
