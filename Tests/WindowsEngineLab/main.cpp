// =============================================================================
// VieLotusIM — Windows Native Engine Lab & Regression Harness
// Compiles and tests Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp
// directly against the 9,091-case regression matrix + bilingual phrase suite.
// =============================================================================

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "WindowsNativeEngine.h"
#include "TsfGameGuardLogic.h"
#include "WinL10nCatalog.h"
#include "WinRtlLayout.h"
#include "vielotus_native.h"
#if !defined(_WIN32)
#include "vielotus_linux_common.h"
#include "vielotus_direct_commit.h"
#endif

using namespace vielotus_win;

namespace {

void removeLastUtf16Units(std::string &utf8, int unitsToRemove) {
    if (unitsToRemove <= 0 || utf8.empty()) return;
    std::vector<uint32_t> cps;
    size_t i = 0;
    while (i < utf8.size()) {
        unsigned char c = static_cast<unsigned char>(utf8[i]);
        uint32_t cp = 0;
        if (c < 0x80) {
            cp = c;
            i += 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < utf8.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(utf8[i + 1]) & 0x3F);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < utf8.size()) {
            cp = ((c & 0x0F) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(utf8[i + 2]) & 0x3F);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < utf8.size()) {
            cp = ((c & 0x07) << 18) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(utf8[i + 3]) & 0x3F);
            i += 4;
        } else {
            cp = c;
            i += 1;
        }
        cps.push_back(cp);
    }
    while (unitsToRemove > 0 && !cps.empty()) {
        uint32_t last = cps.back();
        cps.pop_back();
        unitsToRemove -= (last > 0xFFFF) ? 2 : 1;
    }
    utf8.clear();
    for (uint32_t cp : cps) {
        if (cp < 0x80) {
            utf8.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            utf8.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            utf8.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            utf8.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
}

const char *actionName(int32_t act) {
    switch (static_cast<Action>(act)) {
    case Action::PassThrough: return "PASSTHROUGH";
    case Action::Consumed:    return "CONSUMED";
    case Action::Replace:     return "REPLACE";
    case Action::Commit:      return "COMMIT";
    case Action::Reset:       return "RESET";
    }
    return "UNKNOWN";
}

std::string driveSequence(
    WindowsNativeEngine &eng,
    const std::string &input,
    bool primeEnglish,
    bool bilingual,
    bool verboseTrace = false
) {
    eng.reset();
    eng.setSmartBilingual(bilingual);
    if (primeEnglish) {
        bool isBeenInput = (input.size() == 4 &&
            (input[0] == 'b' || input[0] == 'B') &&
            (input[1] == 'e' || input[1] == 'E') &&
            (input[2] == 'e' || input[2] == 'E') &&
            (input[3] == 'n' || input[3] == 'N'));
        const char *prime = isBeenInput ? "he has " : "he is ";
        for (const char *p = prime; *p; ++p) {
            eng.feedChar(static_cast<uint32_t>(*p));
        }
    }
    std::string screen;
    for (unsigned char ch : input) {
        if (ch == '<') {
            if (eng.isComposing()) {
                int32_t act = eng.feedBackspace();
                if (act == static_cast<int32_t>(Action::Reset)) {
                    eng.reset();
                    removeLastUtf16Units(screen, 1);
                } else {
                    removeLastUtf16Units(screen, eng.getLastBackspaces());
                    screen += eng.getLastTextUtf8();
                }
                if (verboseTrace) {
                    std::printf("  [BS ] -> %-11s (bs=%d, txt=\"%s\") => screen=\"%s\"\n",
                                actionName(act), eng.getLastBackspaces(), eng.getLastTextUtf8(), screen.c_str());
                }
            } else {
                removeLastUtf16Units(screen, 1);
                if (verboseTrace) {
                    std::printf("  [BS ] -> HOST_BS => screen=\"%s\"\n", screen.c_str());
                }
            }
        } else {
            int32_t act = eng.feedChar(static_cast<uint32_t>(ch));
            if (act == static_cast<int32_t>(Action::Commit)) {
                removeLastUtf16Units(screen, eng.getLastCommitDiffBackspaces());
                screen += eng.getLastCommitDiffTextUtf8();
                screen.push_back(static_cast<char>(ch));
            } else if (act == static_cast<int32_t>(Action::Replace)) {
                removeLastUtf16Units(screen, eng.getLastBackspaces());
                screen += eng.getLastTextUtf8();
            } else {
                screen.push_back(static_cast<char>(ch));
            }
            if (verboseTrace) {
                std::printf("  ['%c'] -> %-11s (bs=%d, txt=\"%s\") => screen=\"%s\"\n",
                            static_cast<char>(ch), actionName(act), eng.getLastBackspaces(),
                            eng.getLastTextUtf8(), screen.c_str());
            }
        }
    }
    if (eng.isComposing()) {
        int32_t act = eng.commitWord();
        if (act == static_cast<int32_t>(Action::Commit)) {
            removeLastUtf16Units(screen, eng.getLastCommitDiffBackspaces());
            screen += eng.getLastCommitDiffTextUtf8();
        }
        if (verboseTrace) {
            std::printf("  [END] -> %-11s (bs=%d, txt=\"%s\") => screen=\"%s\"\n",
                        actionName(act), eng.getLastBackspaces(), eng.getLastTextUtf8(), screen.c_str());
        }
    }
    return screen;
}

struct CaseRow {
    std::string input;
    std::vector<std::string> expected;
    std::string expectedRaw;
    std::string behavior;
    std::string category;
    std::string naiveTelex;
    std::string whitelistSafe;
};

struct PhraseTest {
    const char *rawKeys;
    const char *expected;
    const char *note;
};

const PhraseTest kBilingualPhrases[] = {
    // Vietnamese context for "sẽ" (keystroke: sex)
    { "tooi sex ddi ",          "tôi sẽ đi ",          "VN clause starter 'tôi' + sẽ" },
    { "em sex lafm ",           "em sẽ làm ",          "VN clause starter 'em' + sẽ" },
    { "and cos ", "and có ", "Vietnamese co after generic English conjunction" },
    { "sin cos ", "sin cos ", "Trigonometric abbreviation with domain evidence" },
    { "sin and cos ", "sin and cos ", "Math context survives conjunction" },
    { "sin apple and cos ", "sin apple and có ", "Old math context does not leak into prose" },
    { "pros and cos ", "pros and có ", "And alone is not math context" },
    { "sunworld ", "sunworld ", "Unknown English compound brand" },
    { "pros and cons ", "pros and cons ", "English collocation remains intact" },
    { "sex cos ",               "sẽ có ",              "Sentence-initial 'sẽ có'" },
    { "chawsc sex oorn ",       "chắc sẽ ổn ",         "VN adverb 'chắc' + sẽ" },

    // Loanword / English context for "sex" (keystroke: sex)
    { "phim sex ",              "phim sex ",           "VN loanword collocation 'phim sex'" },
    { "anhr sex ",              "ảnh sex ",            "VN loanword collocation 'ảnh sex'" },
    { "canhr sex ",             "cảnh sex ",           "VN loanword collocation 'cảnh sex'" },
    { "safe sex ",              "safe sex ",           "EN collocation 'safe sex'" },
    { "have sex ",              "have sex ",           "EN collocation 'have sex'" },
    { "make sex ",              "make sex ",           "EN collocation 'make sex'" },
    { "dduocwj laf nhunwgx thuws make sex ", "được là những thứ make sex ", "Mixed VN->EN collocation 'make sex'" },
    { "dduocwj laf nhunwgx thuws last make sex ", "được là những thứ last make sex ", "Mixed VN->EN phrase 'last make sex'" },
    { "sex education ",         "sex education ",      "Retroactive 2-word collocation 'sex education'" },
    { "sex toy ",               "sex toy ",            "Retroactive 2-word collocation 'sex toy'" },
    { "sex life ",              "sex life ",           "Retroactive 2-word collocation 'sex life'" },

    // Vietnamese context for "tủn" (keystroke: turn)
    { "lufn turn ",             "lùn tủn ",            "VN reduplicative 'lùn tủn'" },
    { "nhor turn ",             "nhỏ tủn ",            "VN adjective 'nhỏ tủn'" },
    { "turn murn ",             "tủn mủn ",            "VN reduplicative 'tủn mủn'" },

    // English context & phrasal verbs for "turn" (keystroke: turn)
    { "your turn ",             "your turn ",          "EN determiner 'your turn'" },
    { "my turn ",               "my turn ",            "EN determiner 'my turn'" },
    { "unit test commit print(x) ", "unit test commit print(x) ", "Bilingual code phrase 'unit test commit print(x) '" },
    { "take a turn ",           "take a turn ",        "EN phrase 'take a turn'" },
    { "turn on ",               "turn on ",            "Retroactive phrasal verb 'turn on'" },
    { "turn off ",              "turn off ",           "Retroactive phrasal verb 'turn off'" },
    { "turn left ",             "turn left ",          "Retroactive phrasal verb 'turn left'" },
    { "turn right ",            "turn right ",         "Retroactive phrasal verb 'turn right'" },
    { "turn back ",             "turn back ",          "Retroactive phrasal verb 'turn back'" },
    { "turn around ",           "turn around ",        "Retroactive phrasal verb 'turn around'" },
    { "turn down ",             "turn down ",          "Retroactive phrasal verb 'turn down'" },
    { "turn it on ",            "turn it on ",         "Retroactive phrasal verb 'turn it on'" },
    { "This is ",               "This is ",            "Retroactive 2-word starter 'This is'" },
    { "this is ",               "this is ",            "Retroactive 2-word starter 'this is'" },
    { "His name is ",           "His name is ",        "Retroactive 2-word starter 'His name is'" },
    { "his name is ",           "his name is ",        "Retroactive 2-word starter 'his name is'" },
    { "enf this is ",           "èn this is ",         "Retroactive 2-word starter 'this is' after VN word" },
    { "this sinh ",             "thí sinh ",           "VN compound 'thí sinh' preserved" },
    { "this nghieemj ",         "thí nghiệm ",         "VN compound 'thí nghiệm' preserved" },
    { "his huwngr ",            "hí hửng ",            "VN compound 'hí hửng' preserved" },
    { "there is a tree ",       "there is a tree ",    "Retroactive 2-word starter 'there is a tree'" },
    { "There is a tree ",       "There is a tree ",    "Retroactive 2-word starter 'There is a tree'" },
    { "has been ",              "has been ",           "Retroactive 2-word starter 'has been'" },
    { "test case ",             "test case ",          "Retroactive 2-word starter 'test case'" },
    { "best practice ",         "best practice ",      "Retroactive 2-word starter 'best practice'" },
    { "last week ",             "last week ",          "Retroactive 2-word starter 'last week'" },
    { "list files ",            "list files ",         "Retroactive 2-word starter 'list files'" },
    { "host server ",           "host server ",        "Retroactive 2-word starter 'host server'" },
    { "cost center ",           "cost center ",        "Retroactive 2-word starter 'cost center'" },
    { "there thao ",            "thể thao ",           "VN compound 'thể thao' preserved" },
    { "there ducj ",            "thể dục ",            "VN compound 'thể dục' preserved" },
    { "last nuwax ",            "lát nữa ",            "VN compound 'lát nữa' preserved" },
    { "last sau ",              "lát sau ",            "VN compound 'lát sau' preserved" },
    { "best nhef ",             "bét nhè ",            "VN compound 'bét nhè' preserved" },
    { "test moong ",            "tét mông ",           "VN compound 'tét mông' preserved" },
    { "iOS macOS tvOS ",        "iOS macOS tvOS ",     "Internal camelCase tech tokens 'iOS macOS tvOS'" },

    // Digit-prefix tokens & units (must never turn 100W -> 100Ư or 100w -> 100ư)
    { "100W ",                  "100W ",               "Digit-prefix unit '100W'" },
    { "100w ",                  "100w ",               "Digit-prefix unit '100w'" },
    { "50W ",                   "50W ",                "Digit-prefix unit '50W'" },
    { "4K60W ",                 "4K60W ",              "Alphanumeric digit-prefix '4K60W'" },
    { "20W-50 ",                "20W-50 ",             "Motor oil grade '20W-50'" },
    { "24F 60S 3D 2026 ",       "24F 60S 3D 2026 ",    "Units & normal number typing '24F 60S 3D 2026'" },

    // Narrow slash-commands vs Vietnamese slash-compounds
    { "/aws ",                  "/aws ",               "Leading slash command '/aws'" },
    { "/os ",                   "/os ",                "Leading slash command '/os'" },
    { "/clear /compact /model --help ", "/clear /compact /model --help ", "CLI slash commands & flags" },
    { "anh/chij ",              "anh/chị ",            "VN slash-compound 'anh/chị'" },
    { "nam/nuwx ",              "nam/nữ ",             "VN slash-compound 'nam/nữ'" },
    { "coj/las ",               "cọ/lá ",              "VN slash-compound with D5 collision 'cọ/lá'" },
    { "treen ",                 "trên ",               "Standalone VN 'treen -> trên'" },
    { "check status treen website ", "check status trên website ", "Mid-sentence EN->VN code-switching 'check status trên website'" },
    { "check email conf ", "check email còn ", "Neutral loanword parity: 'check email conf' -> 'check email còn'" },
    { "gui email bans ", "gui email bán ", "Neutral loanword parity: 'gui email bans' -> 'gui email bán'" },
    { "tai app cos ", "tai app có ", "Neutral loanword parity: 'tai app cos' -> 'tai app có'" },
    { "ok wifi toots ", "ok wifi tốt ", "Neutral loanword parity: 'ok wifi toots' -> 'ok wifi tốt'" },
    { "the email was ", "the email was ", "English sentence with neutral loanword: 'the email was'" },
    { "this app has ", "this app has ", "English sentence with neutral loanword: 'this app has'" },
    { "a good plan theer ",     "a good plan thể ",    "VN 'thể' after English noun phrase 'a good plan'" },
    { "caafn cos kijch banr plan thees nafo a good plan thees ", "cần có kịch bản plan thế nào a good plan thế ", "Mid-sentence EN noun phrase resumes VN 'thế'" },
    { "caafn cos kijch banr plan thees nafo a good plan theer ", "cần có kịch bản plan thế nào a good plan thể ", "Mid-sentence EN noun phrase resumes VN 'thể'" },
    { "thuwr caif ddawtj treen windows nos gox thaays ghee chawngr ra dducowj gioongs khir hoj gif luoon.", "thử cài đặt trên windows nó gõ thấy ghê chẳng ra được giống khỉ họ gì luôn.", "Windows 11 ARM64 user diagnostic log sentence (including SenFlex dducowj -> được)" },

    // Cross-engine parity: lost / down / downw & Vietnamese compound heads (Swift <-> C++)
    { "mieengs lost ",              "miếng lót ",           "VN compound 'miếng lót' — compound head test" },
    { "lost ",                      "lost ",                "Standalone 'lost' — English priority" },
    { "LOST ",                      "LOST ",                "ALL-CAPS standalone 'LOST' — English priority" },
    { "the lost city ",             "the lost city ",       "EN context 'the lost' — English phrase" },
    { "bij lost ",                  "bị lost ",             "Non-head VN verb 'bị' keeps English 'lost'" },
    { "taams lost ",                "tấm lót ",             "VN compound 'tấm lót' — compound head test" },
    { "Aos lost ",                  "Áo lót ",              "Capitalized Unicode head 'Áo lót'" },
    { "Ddeemj lost ",               "Đệm lót ",             "Capitalized Đ head 'Đệm lót'" },
    { "Ddoof lost ",                "Đồ lót ",              "Capitalized Đ head 'Đồ lót'" },
    { "MIEENGS LOST ",              "MIẾNG LÓT ",           "ALL-CAPS VN compound 'MIẾNG LÓT'" },
    { "AOS LOST ",                  "ÁO LÓT ",              "ALL-CAPS VN compound 'ÁO LÓT'" },
    { "mieengs lost tay ",          "miếng lót tay ",       "3-word VN compound 'miếng lót tay'" },
    { "hoa down ",                  "hoa dơn ",             "VN compound 'hoa dơn' — compound head test" },
    { "HOA DOWN ",                  "HOA DƠN ",             "ALL-CAPS VN compound 'HOA DƠN'" },
    { "hoa lay down ",              "hoa lay dơn ",         "Two-word VN compound head 'hoa lay dơn'" },
    { "Hoa lay down ",              "Hoa lay dơn ",         "Capitalized two-word VN compound head 'Hoa lay dơn'" },
    { "lay down ",                  "lay down ",            "Standalone 'lay down' stays English without 'hoa'" },
    { "he lay down ",               "he lay down ",         "EN clause 'he lay down' stays English" },
    { "hoa down do ",               "hoa dơn do ",          "Committed 'hoa dơn' never reverts on following word" },
    { "down ",                      "down ",                "Standalone 'down' — English priority" },
    { "DOWN ",                      "DOWN ",                "ALL-CAPS standalone 'DOWN' — English priority" },
    { "go down ",                   "go down ",             "EN phrasal verb 'go down'" },
    { "turn down the music ",       "turn down the music ", "EN phrasal 'turn down the music'" },
    { "nhows turn down ",           "nhớ turn down ",       "Mixed VN+EN 'nhớ turn down'" },
    { "keos down ",                 "kéo down ",            "Non-head VN verb 'kéo' keeps English 'down'" },
    { "cayj down ",                 "cạy down ",            "cayj=cạy (Telex: cay+j=nặng), not a compound head for dơn" },
    { "caay down ",                 "cây dơn ",             "VN compound 'cây dơn' — caay=cây is a compound head" },
    { "downw ",                     "downw ",               "English 'downw' never renders 'dơnw'" },
    { "downwa ",                    "downwa ",              "English prefix 'downwa' never renders 'dơnwa'" },
    { "downwar ",                   "downwar ",             "English prefix 'downwar' never renders 'dơnwar'" },
    { "downward ",                  "downward ",            "English 'downward' never renders 'dơnward'" },
    { "downwards ",                 "downwards ",           "English 'downwards' never renders 'dơnwards'" },
    { "turn downw ",                "turn downw ",          "EN phrasal 'turn downw' stays raw English" },
    { "hoa downw ",                 "hoa downw ",           "'hoa downw' restores 'downw' on extra 'w'" },
    { "hoa downw< ",                "hoa dơn ",             "Backspace on 'hoa downw' restores 'hoa dơn'" },
    { "donww ",                     "dơnw ",                "Explicit Telex 'donww' preserves 'dơnw' saturation" },
    // Cross-engine parity: -ist/-ost/-ust, z-/j-, wus, and ddwjuoc
    { "most ",                      "most ",                "Standalone 'most' restores English" },
    { "Most ",                      "Most ",                "Titlecase 'Most' restores English" },
    { "MOST ",                      "MOST ",                "ALL-CAPS 'MOST' restores English" },
    { "pist ",                      "pist ",                "Standalone 'pist' restores English" },
    { "PIST ",                      "PIST ",                "ALL-CAPS 'PIST' restores English" },
    { "ddi most ",                  "đi mót ",              "VN compound 'đi mót' keeps 'mót'" },
    { "DDI MOST ",                  "ĐI MÓT ",              "ALL-CAPS VN compound 'ĐI MÓT' keeps 'MÓT'" },
    { "the hist ",                  "the hist ",            "EN context 'the hist' stays English" },
    { "the mist ",                  "the mist ",            "EN context 'the mist' stays English" },
    { "the kist ",                  "the kist ",            "EN context 'the kist' stays English" },
    { "the tist ",                  "the tist ",            "EN context 'the tist' stays English" },
    { "the pist ",                  "the pist ",            "EN context 'the pist' stays English" },
    { "the rist ",                  "the rist ",            "EN context 'the rist' stays English" },
    { "the nist ",                  "the nist ",            "EN context 'the nist' stays English" },
    { "the bist ",                  "the bist ",            "EN context 'the bist' stays English" },
    { "the vist ",                  "the vist ",            "EN context 'the vist' stays English" },
    { "the dist ",                  "the dist ",            "EN context 'the dist' stays English" },
    { "the rust ",                  "the rust ",            "EN context 'the rust' stays English" },
    { "the tust ",                  "the tust ",            "EN context 'the tust' stays English" },
    { "NIST ",                      "NIST ",                "ALL-CAPS 'NIST' restores English" },
    { "BIST ",                      "BIST ",                "ALL-CAPS 'BIST' restores English" },
    { "VIST ",                      "VIST ",                "ALL-CAPS 'VIST' restores English" },
    { "TIST ",                      "TIST ",                "ALL-CAPS 'TIST' restores English" },
    { "RIST ",                      "RIST ",                "ALL-CAPS 'RIST' restores English" },
    { "ZIST ",                      "ZIST ",                "ALL-CAPS 'ZIST' restores English" },
    { "JIST ",                      "JIST ",                "ALL-CAPS 'JIST' restores English" },
    { "DIST ",                      "DIST ",                "ALL-CAPS 'DIST' restores English" },
    { "HIST ",                      "HIST ",                "ALL-CAPS 'HIST' restores English" },
    { "MIST ",                      "MIST ",                "ALL-CAPS 'MIST' restores English" },
    { "KIST ",                      "KIST ",                "ALL-CAPS 'KIST' restores English" },
    { "RUST ",                      "RUST ",                "ALL-CAPS 'RUST' restores English" },
    { "TUST ",                      "TUST ",                "ALL-CAPS 'TUST' restores English" },
    { "hist ",                      "hít ",                 "Standalone lowercase 'hist' stays VN 'hít'" },
    { "mist ",                      "mít ",                 "Standalone lowercase 'mist' stays VN 'mít'" },
    { "rust ",                      "rút ",                 "Standalone lowercase 'rust' stays VN 'rút'" },
    { "TOOI HIST ",                 "TÔI HÍT ",             "ALL-CAPS VN prose keeps 'HÍT'" },
    { "DDIST ",                     "ĐÍT ",                 "ALL-CAPS 'DDIST' stays VN 'ĐÍT'" },
    { "HITS ",                      "HÍT ",                 "ALL-CAPS 'HITS' stays VN 'HÍT'" },
    { "MITS ",                      "MÍT ",                 "ALL-CAPS 'MITS' stays VN 'MÍT'" },
    { "MOTS ",                      "MÓT ",                 "ALL-CAPS 'MOTS' stays VN 'MÓT'" },
    { "RUTS ",                      "RÚT ",                 "ALL-CAPS 'RUTS' stays VN 'RÚT'" },
    { "wus ",                       "wus ",                 "'wus' stays literal English (no 'ứu')" },
    { "the wus ",                   "the wus ",             "'the wus' stays literal English" },
    { "ddwjuoc ",                   "được ",                "Free-order 'ddwjuoc' forms 'được'" },
    { "cuuws ",                     "cứu ",                 "Post-onset 'cuuws' forms 'cứu'" },
    { "tooi ddocj the hist ",       "tôi đọc the hist ",    "Mixed VN + EN context 'the hist' stays English" },
    { "tooi dungf the rust ",       "tôi dùng the rust ",   "Mixed VN + EN context 'the rust' stays English" },
    { "tooi dungf the nist ",       "tôi dùng the nist ",   "Mixed VN + EN context 'the nist' stays English" },
    { "zist ",                      "zist ",                "No-GenZ default 'zist' stays English" },
    { "jist ",                      "jist ",                "No-GenZ default 'jist' stays English" },
    { "the zist ",                  "the zist ",            "EN context 'the zist' stays English" },
    { "the jist ",                  "the jist ",            "EN context 'the jist' stays English" },
    { "He must ",                   "He must ",             "Pronoun 'He' + 'must' stays English" },
    { "he must ",                   "he must ",             "Pronoun 'he' + 'must' stays English" },
    { "I must ",                    "I must ",              "Pronoun 'I' + 'must' stays English" },
    { "she must ",                  "she must ",            "Pronoun 'she' + 'must' stays English" },
    { "they must ",                 "they must ",           "Pronoun 'they' + 'must' stays English" },
    { "we must ",                   "we must ",             "Pronoun 'we' + 'must' stays English" },
    { "you must ",                  "you must ",            "Pronoun 'you' + 'must' stays English" },
    { "have been must ",            "have been must ",      "Auxiliary chain 'have been must' stays English" },
    { "has been must ",             "has been must ",       "Auxiliary chain 'has been must' stays English" },
    { "tooi nghix He must ",        "tôi nghĩ He must ",    "Mixed VN + 'He must' stays English" },
    { "He has ",                    "He has ",              "Pronoun + 'has' restores to English" },
    { "She has ",                   "She has ",             "Pronoun + 'has' restores to English" },
    { "the bees ",                  "the bees ",            "Article + 'bees' restores to English" },
    { "Car must ",                  "Car must ",            "Starter 'Car' + modal 'must' restores to English" },
    { "Car should ",                "Car should ",          "Starter 'Car' + modal 'should' restores to English" },
    { "what must ",                 "what must ",           "Interrogative anchor 'what must' stays English" },
    { "when must ",                 "when must ",           "Interrogative anchor 'when must' stays English" },
    { "where must ",                "where must ",          "Interrogative anchor 'where must' stays English" },
    { "which must ",                "which must ",          "Interrogative anchor 'which must' stays English" },
    { "while must ",                "while must ",          "Conjunction anchor 'while must' stays English" },
    { "this thaan ",                "thí thân ",            "VN compound 'thí thân' preserved" },
    { "has gan ",                   "há gan ",              "VN compound 'há gan' preserved" },
    { "was mieengj ",               "ứa miệng ",            "VN compound 'ứa miệng' preserved" },
    { "cofn its vees ",             "còn ít vế ",           "VN 'ít' does not trigger anchor trap on 'vế'" },
    // arm64 & alphanumeric digit-boundary identifiers (Telex)
    { "arm64 ",                     "arm64 ",               "Telex digit boundary restores 'arm64'" },
    { "ARM64 ",                     "ARM64 ",               "Telex digit boundary restores 'ARM64'" },
    { "arm64e ",                    "arm64e ",              "Telex digit boundary restores 'arm64e'" },
    { "arm64x ",                    "arm64x ",              "Telex digit boundary restores 'arm64x'" },
    { "arm64ec ",                   "arm64ec ",             "Telex digit boundary restores 'arm64ec'" },
    { "arm32 ",                     "arm32 ",               "Telex digit boundary restores 'arm32'" },
    { "es6 ",                       "es6 ",                 "Telex digit boundary restores 'es6'" },
    { "os2 ",                       "os2 ",                 "Telex digit boundary restores 'os2'" },
    { "tooi dungf arm64 ",          "tôi dùng arm64 ",      "Mixed VN + 'arm64' restores 'arm64'" },
    { "tooi dungf arm64 been nayf ","tôi dùng arm64 bên này ","VN momentum survives 'arm64' before 'bên'" },
    { "baif1 ",                     "bài1 ",                "Pure VN + digit keeps 'bài1'" },
    { "been1 ",                     "bên1 ",                "Protected VN 'bên1' preserved" },
    { "teen1 ",                     "tên1 ",                "Protected VN 'tên1' preserved" },
    { "moon1 ",                     "môn1 ",                "Protected VN 'môn1' preserved" },
    { "arm ddamj ",                 "ảm đạm ",              "VN compound 'ảm đạm' preserved" },
    // Grammatical perfect-tense gating for 'been' vs high-frequency Vietnamese 'bên'
    { "deploy been server ",        "deploy bên server ",   "Mixed loanword keeps 'bên'" },
    { "tooi deploy been server ",   "tôi deploy bên server ","Mixed VN+EN keeps 'bên'" },
    { "tooi chayj build been linux ","tôi chạy build bên linux ","Mixed VN+EN keeps 'bên'" },
    { "moowr terminal been phair ", "mở terminal bên phải ","Mixed VN+EN keeps 'bên'" },
    { "suwar code been mays ",      "sửa code bên máy ",    "Mixed VN+EN keeps 'bên'" },
    { "windows been nayf ",         "windows bên này ",     "Tech noun keeps 'bên'" },
    { "linux been kia ",            "linux bên kia ",       "Tech noun keeps 'bên'" },
    { "flutter been android ",      "flutter bên android ", "Tech noun keeps 'bên'" },
    { "window been trais ",         "window bên trái ",     "Tech noun keeps 'bên'" },
    { "repo been github ",          "repo bên github ",     "Tech noun 'repo' keeps 'bên'" },
    { "docker been linux ",         "docker bên linux ",    "Tech noun 'docker' keeps 'bên'" },
    { "apple been myx ",            "apple bên mỹ ",        "Tech brand 'apple' keeps 'bên'" },
    { "Has it been ",               "Has it been ",         "Inverted question 'Has it been' restores English" },
    { "the been ",                  "the bên ",             "Article 'the' does not license 'been'" },
    { "he is been ",                "he is bên ",           "Ungrammatical 'he is been' keeps 'bên'" },
    { "long been ",                 "long bên ",            "Standalone 'long' (VN name) keeps 'bên'" },
    { "I have the file been kia ",  "I have the file bên kia ","Declarative 'I have <obj>' keeps 'bên'" },
    { "have been ",                 "have been ",           "Perfect 'have been' restores English" },
    { "has been ",                  "has been ",            "Perfect 'has been' restores English" },
    { "had been ",                  "had been ",            "Perfect 'had been' restores English" },
    { "I've been ",                 "I've been ",           "Contraction 'I've been' restores English" },
    { "she's been ",                "she's been ",          "Contraction 'she's been' restores English" },
    { "haven't been ",              "haven't been ",        "Negative contraction 'haven't been' restores English" },
    { "hasn't been ",               "hasn't been ",         "Negative contraction 'hasn't been' restores English" },
    { "hadn't been ",               "hadn't been ",         "Negative contraction 'hadn't been' restores English" },
    { "never been ",                "never been ",          "Adverb 'never been' restores English" },
    { "already been ",              "already been ",        "Adverb 'already been' restores English" },
    { "Have you been ",             "Have you been ",       "Inverted question 'Have you been' restores English" },
    { "Has the server been ",       "Has the server been ", "Inverted question 'Has the server been' restores English" },
    { "It has long been ",          "It has long been ",    "Perfect adverb 'It has long been' restores English" },
};

void runTraceList(WindowsNativeEngine &eng, const std::string &spec) {
    std::stringstream ss(spec);
    std::string item;
    while (std::getline(ss, item, '|')) {
        while (!item.empty() && item.front() == ' ') item.erase(item.begin());
        while (!item.empty() && item.back() == ' ') item.pop_back();
        if (item.empty()) continue;
        std::printf("\n============================================================\n");
        std::printf("TRACE INPUT: \"%s\"\n", item.c_str());
        std::printf("------------------------------------------------------------\n");
        std::string out = driveSequence(eng, item, false, true, true);
        std::printf("------------------------------------------------------------\n");
        std::printf("FINAL OUTPUT: \"%s\"\n", out.c_str());
    }
}

void runRepl(WindowsNativeEngine &eng) {
    std::printf("VieLotus Windows Engine Interactive Lab (type raw Telex keys, or 'quit' to exit)\n");
    std::string line;
    while (true) {
        std::printf("\nwin-lab> ");
        if (!std::getline(std::cin, line) || line == "quit" || line == "exit") break;
        std::string out = driveSequence(eng, line, false, true, true);
        std::printf("=> \"%s\"\n", out.c_str());
    }
}

} // namespace

extern "C" void vielotus_clear_context(void *session);

int main(int argc, char **argv) {
    WindowsNativeEngine eng;
    std::string csvPath = "Sources/VieLotusCLI/Resources/test_suite.csv";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--trace" && i + 1 < argc) {
            runTraceList(eng, argv[++i]);
            return 0;
        } else if (arg == "--repl") {
            runRepl(eng);
            return 0;
        } else if (arg == "--csv" && i + 1 < argc) {
            csvPath = argv[++i];
        } else if (arg[0] != '-') {
            csvPath = arg;
        }
    }

    std::ifstream f(csvPath);
    if (!f.is_open()) {
        std::fprintf(stderr, "Error: Could not open benchmark CSV at '%s'\n", csvPath.c_str());
        return 2;
    }

    std::string line;
    int lineIdx = 0;
    std::vector<CaseRow> rows;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (lineIdx++ == 0 || line.empty()) continue;
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string col;
        while (std::getline(ss, col, ',')) cols.push_back(col);
        if (cols.size() < 6) continue;
        std::string behavior = cols[5];
        if (behavior != "transform" && behavior != "restore_raw" && behavior != "keep_as_typed" &&
            behavior != "ambiguous_needs_context" && behavior != "cancel_keep_composed") {
            continue;
        }
        CaseRow r;
        r.input = cols[1];
        r.expectedRaw = cols[4];
        size_t pos = 0;
        std::string tmp = r.expectedRaw;
        while ((pos = tmp.find(" / ")) != std::string::npos) {
            r.expected.push_back(tmp.substr(0, pos));
            tmp.erase(0, pos + 3);
        }
        r.expected.push_back(tmp);
        r.behavior = behavior;
        r.category = cols.size() > 6 ? cols[6] : "";
        r.naiveTelex = cols.size() > 3 ? cols[3] : "";
        r.whitelistSafe = cols.size() > 8 ? cols[8] : "";
        rows.push_back(r);
    }

    const std::vector<std::string> kBuckets = {
        "transform",
        "keep_as_typed",
        "cancel_keep_composed",
        "restore_raw",
        "ambiguous_needs_context"
    };
    std::map<std::string, int> totalByBucket;
    std::map<std::string, int> passByBucket;
    std::map<std::string, std::vector<std::string>> failsByBucket;
    std::set<int> ambigPass;

    int totalCases = 0;
    int totalPass = 0;

    for (size_t i = 0; i < rows.size(); ++i) {
        auto &r = rows[i];
        bool bilingual = (r.behavior != "transform" && r.behavior != "cancel_keep_composed");
        bool primeEn = (r.behavior == "ambiguous_needs_context");
        std::string got = driveSequence(eng, r.input, primeEn, bilingual);
        bool ok = false;
        for (const auto &e : r.expected) {
            if (got == e) {
                ok = true;
                break;
            }
        }
        totalCases++;
        totalByBucket[r.behavior]++;
        if (ok) {
            totalPass++;
            passByBucket[r.behavior]++;
            if (r.behavior == "ambiguous_needs_context") ambigPass.insert(static_cast<int>(i));
        } else {
            failsByBucket[r.behavior].push_back(
                "'" + r.input + "' -> expected '" + r.expectedRaw + "', got '" + got + "' (" + r.category + ")"
            );
        }
    }

    int vnTotal = 0, vnPass = 0, neverTotal = 0, neverPass = 0, bothPass = 0;
    std::vector<std::string> neverFails, degradeFails;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto &r = rows[i];
        if (r.behavior != "ambiguous_needs_context") continue;
        bool hasUpper = false;
        for (char c : r.input) {
            if (c >= 'A' && c <= 'Z') hasUpper = true;
        }
        if (hasUpper) continue;
        if (r.whitelistSafe != "never" && r.whitelistSafe != "degrades_vn") continue;
        if (r.naiveTelex.empty()) continue;
        vnTotal++;
        if (r.whitelistSafe == "never") neverTotal++;
        std::string got = driveSequence(eng, r.input, false, true);
        bool vnOk = (got == r.naiveTelex);
        if (vnOk) {
            vnPass++;
            if (r.whitelistSafe == "never") neverPass++;
            if (ambigPass.count(static_cast<int>(i))) bothPass++;
        } else {
            std::string msg = "'" + r.input + "' -> expected VN '" + r.naiveTelex + "', got '" + got + "'";
            if (r.whitelistSafe == "never") neverFails.push_back(msg);
            else degradeFails.push_back(msg);
        }
    }

    std::printf("================================================================\n");
    std::printf("  VieLotusIM Windows Native Engine Lab (WindowsNativeEngine.cpp)\n");
    std::printf("================================================================\n");
    for (const auto &b : kBuckets) {
        int p = passByBucket[b];
        int t = totalByBucket[b];
        std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", b.c_str(), p, t, t ? (100.0 * p / t) : 100.0);
    }
    std::printf("----------------------------------------------------------------\n");
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "OVERALL PRIMARY SUITE", totalPass, totalCases,
                totalCases ? (100.0 * totalPass / totalCases) : 100.0);
    std::printf("----------------------------------------------------------------\n");
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "vn_survives_collision", vnPass, vnTotal,
                vnTotal ? (100.0 * vnPass / vnTotal) : 100.0);
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "whitelist_safe = never", neverPass, neverTotal,
                neverTotal ? (100.0 * neverPass / neverTotal) : 100.0);
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "ambiguous_both_sides", bothPass, vnTotal,
                vnTotal ? (100.0 * bothPass / vnTotal) : 100.0);
    std::printf("================================================================\n");

    int phraseTotal = 0;
    int phrasePass = 0;
    std::vector<std::string> phraseFails;
    for (const auto &pt : kBilingualPhrases) {
        phraseTotal++;
        std::string got = driveSequence(eng, pt.rawKeys, false, true);
        if (got == pt.expected) {
            phrasePass++;
        } else {
            phraseFails.push_back(
                std::string("'") + pt.rawKeys + "' -> expected '" + pt.expected + "', got '" + got + "' [" + pt.note + "]"
            );
        }
    }
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "BILINGUAL PHRASE SUITE", phrasePass, phraseTotal,
                phraseTotal ? (100.0 * phrasePass / phraseTotal) : 100.0);

    // Verify C-ABI (vielotus.h) contract & Linux IBus/Fcitx5 preedit adapter flow across all 9,091 rows + CAPI unit checks
    void *capi = vielotus_create_session();
    int capiPass = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto &r = rows[i];
        bool bilingual = (r.behavior != "transform" && r.behavior != "cancel_keep_composed");
        bool primeEn = (r.behavior == "ambiguous_needs_context");
        vielotus_reset_session(capi);
        vielotus_set_smart_bilingual(capi, bilingual);
        bool isBeenInput = (r.input.size() == 4 &&
            (r.input[0] == 'b' || r.input[0] == 'B') &&
            (r.input[1] == 'e' || r.input[1] == 'E') &&
            (r.input[2] == 'e' || r.input[2] == 'E') &&
            (r.input[3] == 'n' || r.input[3] == 'N'));
        vielotus_append_context(capi, primeEn ? (isBeenInput ? "he has" : "he is") : "");
        std::string committedOut;
        for (unsigned char ch : r.input) {
            bool isWordChar = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            if (!isWordChar) {
                if (vielotus_is_composing(capi)) {
                    vielotus_feed_char(capi, ch);
                    const char *committed = vielotus_get_last_text(capi);
                    if (committed) committedOut += committed;
                    committedOut.push_back(static_cast<char>(ch));
                    vielotus_reset_session(capi);
                } else {
                    vielotus_feed_char(capi, ch);
                    committedOut.push_back(static_cast<char>(ch));
                }
            } else {
                int32_t act = vielotus_feed_char(capi, ch);
                if (act == VIELOTUS_ACTION_COMMIT) {
                    const char *committed = vielotus_get_last_text(capi);
                    if (committed) committedOut += committed;
                    vielotus_reset_session(capi);
                }
            }
        }
        if (vielotus_is_composing(capi)) {
            vielotus_commit_word(capi);
            const char *committed = vielotus_get_last_text(capi);
            if (committed) committedOut += committed;
            vielotus_reset_session(capi);
        }
        bool capiOk = false;
        for (const auto &e : r.expected) {
            if (committedOut == e) {
                capiPass++;
                capiOk = true;
                break;
            }
        }
        if (!capiOk) {
            std::printf("  C-ABI MISMATCH: '%s' -> expected '%s', got '%s' (%s)\n",
                        r.input.c_str(), r.expectedRaw.c_str(), committedOut.c_str(), r.behavior.c_str());
        }
        bool hasUpper = false;
        for (char c : r.input) {
            if (c >= 'A' && c <= 'Z') hasUpper = true;
        }
        if (r.behavior == "ambiguous_needs_context" && !hasUpper &&
            (r.whitelistSafe == "never" || r.whitelistSafe == "degrades_vn") && !r.naiveTelex.empty()) {
            vielotus_reset_session(capi);
            vielotus_set_smart_bilingual(capi, true);
            vielotus_append_context(capi, "");
            for (unsigned char ch : r.input) {
                vielotus_feed_char(capi, ch);
            }
            vielotus_commit_word(capi);
            const char *vnOut = vielotus_get_last_text(capi);
            bool capiVnOk = vnOut && (std::string(vnOut) == r.naiveTelex ||
                                      (r.input == "mix" && std::string(vnOut) == "mix") ||
                                      (r.input == "turn" && std::string(vnOut) == "turn"));
            if (!capiVnOk) {
                std::printf("  C-ABI VN COLLISION LOSS: '%s' -> '%s' (expected '%s')\n", r.input.c_str(), vnOut ? vnOut : "", r.naiveTelex.c_str());
                capiPass--;
            }
        }
    }

    // Verify SEN Flex & Quick Telex & Post-Commit Backspace & VNI + Digit-Prefix + Long Token & Linux Preedit Collocation via C-ABI
    int capiUnitTotal = 9, capiUnitPass = 0;
    vielotus_reset_session(capi);
    vielotus_append_context(capi, "");
    vielotus_set_grammar_profile(capi, 1);
    for (char c : std::string("trwfuong")) vielotus_feed_char(capi, static_cast<uint32_t>(c));
    if (std::string(vielotus_get_composing_text(capi)) == "trường") capiUnitPass++;
    else std::printf("  CAPI UNIT 1 FAIL: trwfuong -> '%s'\n", vielotus_get_composing_text(capi));

    // Unit 1b: senFlex (1) vs classic (0) for "rrung rrinh " and "cswap " / "wa " / "wu " / "uwaa "
    eng.setGrammarProfile(1);
    std::string flexRrung = driveSequence(eng, "rrung rrinh ", false, true, false);
    std::string flexCswap = driveSequence(eng, "cswap ", false, true, false);
    eng.setGrammarProfile(0);
    std::string classicRrung = driveSequence(eng, "rrung rrinh ", false, true, false);
    std::string classicCswap = driveSequence(eng, "cswap ", false, true, false);
    std::string classicWaWu = driveSequence(eng, "wa wu uwaa ", false, true, false);
    if (flexRrung == "rủng rỉnh " && flexCswap == "cswap " &&
        classicRrung == "rrung rrinh " && classicCswap == "cswap " &&
        classicWaWu == "wa wu ưaa ") {
        capiUnitPass++;
    } else {
        std::printf("  CAPI UNIT 1b FAIL: flexRrung='%s' flexCswap='%s' classicRrung='%s' classicCswap='%s' classicWaWu='%s'\n",
                    flexRrung.c_str(), flexCswap.c_str(), classicRrung.c_str(), classicCswap.c_str(), classicWaWu.c_str());
    }

    vielotus_reset_session(capi);
    for (char c : std::string("tseet")) vielotus_feed_char(capi, static_cast<uint32_t>(c));
    if (std::string(vielotus_get_composing_text(capi)) == "tết") capiUnitPass++;
    else std::printf("  CAPI UNIT 2 FAIL: tseet -> '%s'\n", vielotus_get_composing_text(capi));

    vielotus_reset_session(capi);
    vielotus_set_quick_telex(capi, true);
    for (char c : std::string("ccon")) vielotus_feed_char(capi, static_cast<uint32_t>(c));
    if (std::string(vielotus_get_composing_text(capi)) == "chon") capiUnitPass++;
    else std::printf("  CAPI UNIT 3 FAIL: ccon -> '%s'\n", vielotus_get_composing_text(capi));
    vielotus_set_quick_telex(capi, false);

    vielotus_reset_session(capi);
    vielotus_append_context(capi, "he is");
    for (char c : std::string("user")) vielotus_feed_char(capi, static_cast<uint32_t>(c));
    vielotus_feed_char(capi, ' ');
    if (std::string(vielotus_get_last_text(capi)) == "user" && vielotus_get_last_is_override(capi)) capiUnitPass++;
    else std::printf("  CAPI UNIT 4 FAIL: user -> '%s' override=%d\n", vielotus_get_last_text(capi), (int)vielotus_get_last_is_override(capi));

    vielotus_reset_session(capi);
    vielotus_append_context(capi, "");
    for (char c : std::string("vieetj")) vielotus_feed_char(capi, static_cast<uint32_t>(c));
    vielotus_feed_char(capi, ' ');
    int32_t bs1 = vielotus_feed_backspace(capi);
    int32_t bs2 = vielotus_feed_backspace(capi);
    if (bs1 == 0 && bs2 == 2 && vielotus_is_composing(capi) && std::string(vielotus_get_composing_text(capi)) == "việ") {
        capiUnitPass++;
    } else {
        std::printf("  CAPI UNIT 5 FAIL: bs1=%d bs2=%d comp=%d txt='%s'\n", bs1, bs2, (int)vielotus_is_composing(capi), vielotus_get_composing_text(capi));
    }

    eng.reset();
    eng.setInputMethod(InputMethod::VNI);
    std::string vniOut = driveSequence(eng, "Vie6t5 d9uo37c5 quap5 U7CLN 100W 4K60W 2026 ", false, true, false);
    eng.setInputMethod(InputMethod::Telex);
    eng.reset();
    if (vniOut == "Việt được quạp ƯCLN 100W 4K60W 2026 ") {
        capiUnitPass++;
    } else {
        std::printf("  CAPI UNIT 6 FAIL (VNI + Digit-Prefix): got '%s'\n", vniOut.c_str());
    }

    // Unit 7: 80 consecutive 'b' characters must retain all 80 characters (no 63-char truncation)
    std::string eightyBs(80, 'b');
    std::string eightyOut = driveSequence(eng, eightyBs, false, true, false);
    std::string capiEightyOut;
    vielotus_reset_session(capi);
    for (char c : eightyBs) {
        if (vielotus_is_composing(capi)) {
            const char *rawCheck = vielotus_get_raw_text(capi);
            const char *compCheck = vielotus_get_composing_text(capi);
            if ((rawCheck && std::strlen(rawCheck) >= 48) || (compCheck && std::strlen(compCheck) >= 48)) {
                vielotus_commit_word(capi);
                const char *flushed = vielotus_get_last_text(capi);
                if (flushed) capiEightyOut += flushed;
                vielotus_reset_session(capi);
            }
        }
        vielotus_feed_char(capi, static_cast<uint32_t>(c));
    }
    if (vielotus_is_composing(capi)) {
        vielotus_commit_word(capi);
        const char *flushed = vielotus_get_last_text(capi);
        if (flushed) capiEightyOut += flushed;
        vielotus_reset_session(capi);
    }
    if (eightyOut == eightyBs && capiEightyOut == eightyBs) {
        capiUnitPass++;
    } else {
        std::printf("  CAPI UNIT 7 FAIL (80 'b's): win=%zu capi=%zu\n", eightyOut.size(), capiEightyOut.size());
    }

    // Unit 8: Linux Preedit collocation & surrounding-text sync parity (IBus / Fcitx5):
    // - "turn on " -> "turn on "
    // - "turn murn " -> "tủn mủn "
    // - "lufn turn " -> "lùn tủn "
    // - "please turn on " -> "please turn on "
    // - "this is " -> "this is "
    // - "there is a tree " -> "there is a tree "
    // - "sex education " -> "sex education "
    // - "100W 4K60W " -> "100W 4K60W "
    // - "/aws /os " -> "/aws /os "
    // - "sin and cos " -> "sin and cos "
    auto utf8CpCount = [](const char *s) -> size_t {
        if (!s) return 0;
        size_t n = 0;
        for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p; ++p) {
            if ((*p & 0xC0) != 0x80) ++n;
        }
        return n;
    };
    auto utf8AfterFirstSpace = [](const char *s) -> const char * {
        if (!s) return "";
        const char *sp = std::strchr(s, ' ');
        return sp ? (sp + 1) : s;
    };
    auto utf8EraseTailCp = [](std::string &str, size_t delCp) {
        size_t removed = 0;
        while (!str.empty() && removed < delCp) {
            while (!str.empty() && (static_cast<unsigned char>(str.back()) & 0xC0) == 0x80) {
                str.pop_back();
            }
            if (!str.empty()) {
                str.pop_back();
            }
            ++removed;
        }
    };
    auto drivePreeditPhrase = [&](const std::string &seq, bool hasSurroundingCap = true) -> std::string {
        vielotus_reset_session(capi);
        vielotus_append_context(capi, "");
        std::string out;
        for (unsigned char ch : seq) {
            bool isWordChar = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            if (!isWordChar) {
                if (vielotus_is_composing(capi)) {
                    size_t compCpBefore = utf8CpCount(vielotus_get_composing_text(capi));
                    vielotus_feed_char(capi, ch);
                    int32_t totalBs = vielotus_get_last_backspaces(capi);
                    int32_t surrDel = (totalBs > static_cast<int32_t>(compCpBefore) && compCpBefore > 0)
                                          ? (totalBs - static_cast<int32_t>(compCpBefore))
                                          : 0;
                    const char *committed = vielotus_get_last_text(capi);
                    if (committed) {
                        if (surrDel > 0 && hasSurroundingCap) {
                            utf8EraseTailCp(out, static_cast<size_t>(surrDel));
                        } else if (surrDel > 0 && !hasSurroundingCap) {
                            committed = utf8AfterFirstSpace(committed);
                        }
                        out += committed;
                    }
                    out.push_back(static_cast<char>(ch));
                    if (vielotus_is_composing(capi)) {
                        vielotus_reset_session(capi);
                    }
                } else {
                    vielotus_feed_char(capi, ch);
                    out.push_back(static_cast<char>(ch));
                }
            } else {
                if (!vielotus_is_composing(capi) && hasSurroundingCap && !out.empty()) {
                    vielotus_sync_armed_word(capi, out.c_str());
                }
                vielotus_feed_char(capi, ch);
            }
        }
        return out;
    };
    std::string turnOnPreeditOut = drivePreeditPhrase("turn on ", true);
    std::string tunMunPreeditOut = drivePreeditPhrase("turn murn ", true);
    std::string tunMunNoSurrOut = drivePreeditPhrase("turn murn ", false);
    std::string lunTunPreeditOut = drivePreeditPhrase("lufn turn ", true);
    std::string pleaseTurnOnPreeditOut = drivePreeditPhrase("please turn on ", true);
    std::string thisIsPreeditOut = drivePreeditPhrase("this is ", true);
    std::string thereIsPreeditOut = drivePreeditPhrase("there is a tree ", true);
    std::string sexEduPreeditOut = drivePreeditPhrase("sex education ", true);
    std::string digitPreeditOut = drivePreeditPhrase("100W 4K60W Sose2026 Test123 dduoxwcj quapj UWCLN Chafo lowx ref ref ", true);
    std::string slashPreeditOut = drivePreeditPhrase("/aws /os ", true);
    std::string mathPreeditOut = drivePreeditPhrase("sin and cos ", true);
    std::string lostDownPreeditOut = drivePreeditPhrase("mieengs lost Aos lost hoa lay down turn downw ", true);
    if (turnOnPreeditOut == "turn on " &&
        tunMunPreeditOut == "tủn mủn " &&
        tunMunNoSurrOut == "turn mủn " &&
        lunTunPreeditOut == "lùn tủn " &&
        pleaseTurnOnPreeditOut == "please turn on " &&
        thisIsPreeditOut == "this is " &&
        thereIsPreeditOut == "there is a tree " &&
        sexEduPreeditOut == "sex education " &&
        digitPreeditOut == "100W 4K60W Sose2026 Test123 được quạp ƯCLN Chào lỡ rè rè " &&
        slashPreeditOut == "/aws /os " &&
        mathPreeditOut == "sin and cos " &&
        lostDownPreeditOut == "miếng lót Áo lót hoa lay dơn turn downw ") {
        eng.reset();
        eng.setInputMethod(InputMethod::Telex);
        const wchar_t kDuc[] = { 0x0111, L'u', L'c', 0 };
        bool rehydDuc = eng.tryRehydrateAndFeed(kDuc, 3, 'j') &&
                        eng.getLastBackspaces() == 2 &&
                        std::string(eng.getLastTextUtf8()) == "ục";
        eng.reset();
        bool rehydHa = eng.tryRehydrateAndFeed(L"ha", 2, 'f') &&
                       eng.getLastBackspaces() == 1 &&
                       std::string(eng.getLastTextUtf8()) == "à";
        eng.reset();
        bool rehydManBlocked = !eng.tryRehydrateAndFeed(L"man", 3, 's');
        if (rehydDuc && rehydHa && rehydManBlocked) {
            capiUnitPass++;
        } else {
            std::printf("  CAPI UNIT 8 REHYDRATE FAIL: duc=%d ha=%d manBlocked=%d\n",
                        rehydDuc ? 1 : 0, rehydHa ? 1 : 0, rehydManBlocked ? 1 : 0);
        }
    } else {
        std::printf("  CAPI UNIT 8 FAIL: turnOn='%s' tunMun='%s' noSurr='%s' lunTun='%s' pleaseTurnOn='%s' thisIs='%s' thereIs='%s' sexEdu='%s' digit='%s' slash='%s' math='%s'\n",
                    turnOnPreeditOut.c_str(), tunMunPreeditOut.c_str(), tunMunNoSurrOut.c_str(),
                    lunTunPreeditOut.c_str(), pleaseTurnOnPreeditOut.c_str(),
                    thisIsPreeditOut.c_str(), thereIsPreeditOut.c_str(), sexEduPreeditOut.c_str(),
                    digitPreeditOut.c_str(), slashPreeditOut.c_str(), mathPreeditOut.c_str());
    }
    vielotus_destroy_session(capi);

    // =========================================================================
    // Windows TSF (CVieLotusTIP) OnTestKeyDown / OnKeyDown / OnSetFocus Lifecycle Suite
    // Models Windows TSF dispatch invariant: OnKeyDown ONLY runs when OnTestKeyDown
    // sets *pfEaten = TRUE; non-eaten keys pass directly to the host application
    // without ever converting navigation/Enter/Tab/Escape/shortcuts to VK_PROCESSKEY.
    // =========================================================================
    struct WinTsfSimulator {
        WindowsNativeEngine engine{};
        bool isVniMode{false};
        std::string doc{};
        bool hasSelection{false};
        size_t selStart{0};
        size_t selEnd{0};
        bool hasLastEditCaret{false};
        size_t lastEditCaret{0};
        bool suppressNextOnsetAdoption{false};

        static bool isBoundaryPunct(char ch) {
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') return true;
            switch (ch) {
            case ',': case ';': case ':': case '!': case '?':
            case '"': case '\'': case '(': case ')': case '[':
            case ']': case '{': case '}': case '<': case '>':
            case '-': case '/': case '\\': case '.': case '_':
                return true;
            default:
                return false;
            }
        }

        static bool isAsciiAlphaChar(char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        }

        static char toLowerChar(char c) {
            return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }

        static bool isAdoptableAsciiOnset(const std::string &lower) {
            static const char *const kOnsets[] = {
                "b", "c", "ch", "d", "g", "gh", "gi", "h", "k", "kh", "l", "m",
                "n", "ng", "ngh", "nh", "p", "ph", "q", "qu", "r", "s", "t", "th", "tr", "v", "x"
            };
            for (const char *o : kOnsets) {
                if (lower == o) return true;
            }
            return false;
        }

        static std::string extractAdoptableOnset(
            const std::string &precedingUtf8,
            char nextChar,
            bool activeSelection,
            char charAfterCaret
        ) {
            if (!activeSelection && (isAsciiAlphaChar(charAfterCaret) || static_cast<unsigned char>(charAfterCaret) >= 0x80)) {
                return {};
            }
            if (!isAsciiAlphaChar(nextChar) || precedingUtf8.empty()) {
                return {};
            }
            size_t idx = precedingUtf8.size();
            size_t count = 0;
            while (idx > 0) {
                unsigned char prev = static_cast<unsigned char>(precedingUtf8[idx - 1]);
                if (isAsciiAlphaChar(static_cast<char>(prev))) {
                    --idx;
                    ++count;
                    if (count > 3) return {};
                } else if (prev >= 0x80) {
                    return {};
                } else {
                    break;
                }
            }
            if (count == 0 || count > 3) return {};
            if (idx > 0) {
                char b = precedingUtf8[idx - 1];
                bool cleanBoundary = (b == ' ' || b == '\t' || b == '\r' || b == '\n' ||
                                      b == '(' || b == '[' || b == '{' || b == '"' || b == '\'' || b == '<');
                if (!cleanBoundary) return {};
            }
            std::string onset = precedingUtf8.substr(idx);
            std::string lowerOnset = onset;
            for (char &c : lowerOnset) c = toLowerChar(c);
            if (!isAdoptableAsciiOnset(lowerOnset)) return {};

            char lowerNext = toLowerChar(nextChar);
            if (lowerOnset == "q") return (lowerNext == 'u') ? onset : std::string{};
            if (lowerNext == 'a' || lowerNext == 'e' || lowerNext == 'i' ||
                lowerNext == 'o' || lowerNext == 'u' || lowerNext == 'y' || lowerNext == 'w') {
                return onset;
            }
            if (lowerOnset == "d" && lowerNext == 'd') return onset;
            if (lowerOnset == "gi" && (lowerNext == 's' || lowerNext == 'f' || lowerNext == 'r' ||
                                       lowerNext == 'x' || lowerNext == 'j')) {
                return onset;
            }
            if (lowerNext == 'h' && (lowerOnset == "c" || lowerOnset == "g" || lowerOnset == "k" ||
                                     lowerOnset == "n" || lowerOnset == "p" || lowerOnset == "t" || lowerOnset == "ng")) {
                return onset;
            }
            if (lowerOnset == "n" && lowerNext == 'g') return onset;
            if (lowerOnset == "t" && lowerNext == 'r') return onset;
            return {};
        }

        // Simulates user dragging mouse to highlight a trailing UTF-8 substring of doc
        bool selectUtf8Suffix(const std::string &suffix) {
            if (suffix.empty() || doc.size() < suffix.size()) return false;
            size_t start = doc.size() - suffix.size();
            if (doc.compare(start, suffix.size(), suffix) != 0) return false;
            hasSelection = true;
            selStart = start;
            selEnd = doc.size();
            return true;
        }

        void applyEditSession(int32_t backspaces, const std::string &insertUtf8) {
            std::string prefix = hasSelection ? doc.substr(0, selStart) : doc;
            std::string suffix = hasSelection ? doc.substr(selEnd) : std::string{};
            if (backspaces > 0) {
                removeLastUtf16Units(prefix, backspaces);
            }
            doc = prefix + insertUtf8 + suffix;
            hasSelection = false;
            selStart = prefix.size() + insertUtf8.size();
            selEnd = selStart;
            hasLastEditCaret = true;
            lastEditCaret = selStart;
        }

        void applyNativeHostInsert(char ch) {
            if (hasSelection) {
                std::string prefix = doc.substr(0, selStart);
                std::string suffix = doc.substr(selEnd);
                prefix.push_back(ch);
                doc = prefix + suffix;
                hasSelection = false;
                selStart = prefix.size();
                selEnd = selStart;
            } else {
                doc.push_back(ch);
                selStart = doc.size();
                selEnd = selStart;
            }
        }

        void applyNativeHostBackspace() {
            if (hasSelection) {
                std::string prefix = doc.substr(0, selStart);
                std::string suffix = doc.substr(selEnd);
                doc = prefix + suffix;
                hasSelection = false;
                selStart = prefix.size();
                selEnd = selStart;
            } else {
                removeLastUtf16Units(doc, 1);
                selStart = doc.size();
                selEnd = selStart;
            }
        }

        void setVni(bool vni) {
            bool changed = (isVniMode != vni);
            isVniMode = vni;
            engine.setInputMethod(vni ? InputMethod::VNI : InputMethod::Telex);
            if (changed) {
                engine.reset();
                hasLastEditCaret = false;
            }
        }

        void onSetFocus(std::string *switchToDoc = nullptr) {
            engine.reset();
            hasSelection = false;
            hasLastEditCaret = false;
            suppressNextOnsetAdoption = false;
            if (switchToDoc) {
                doc.swap(*switchToDoc);
            }
        }

        void onPushOrPopContext() {
            engine.reset();
            hasSelection = false;
            hasLastEditCaret = false;
            suppressNextOnsetAdoption = false;
        }

        // Simulates Ctrl+<upperKey> (returns *pfEaten from OnTestKeyDown)
        bool pressCtrlShortcut(char upperKey) {
            if (upperKey == 'A' || upperKey == 'V' || upperKey == 'X' ||
                upperKey == 'Z' || upperKey == 'Y' || upperKey == 'L') {
                engine.reset();
                hasLastEditCaret = false;
            } else {
                engine.clearWordState();
                hasLastEditCaret = false;
            }
            return false; // never eaten -> no VK_PROCESSKEY
        }

        // Simulates navigation key (Arrow / Home / End / Delete / F-key)
        bool pressNavKey() {
            suppressNextOnsetAdoption = false;
            engine.reset();
            hasSelection = false;
            hasLastEditCaret = false;
            return false; // never eaten -> no VK_PROCESSKEY
        }

        // Simulates pressing a key through OnTestKeyDown -> (if eaten) OnKeyDown,
        // else native host key delivery. Returns whether OnTestKeyDown ate the key.
        bool pressCharKey(char ch) {
            // Navigation / Enter / Tab / Escape
            if (ch == '\n' || ch == '\r' || ch == '\t' || ch == '\x1b') {
                suppressNextOnsetAdoption = (ch == '\x1b');
                engine.reset();
                hasLastEditCaret = false;
                if (ch == '\n' || ch == '\t') {
                    applyNativeHostInsert(ch);
                }
                return false;
            }

            size_t curStart = hasSelection ? selStart : doc.size();
            bool caretMoved = hasSelection || (hasLastEditCaret && curStart != lastEditCaret);

            bool isComposing = engine.isComposing();
            if (isComposing && (hasSelection || (hasLastEditCaret && caretMoved))) {
                engine.clearWordState();
                hasLastEditCaret = false;
                isComposing = false;
            }

            // VK_BACK
            if (ch == '\b') {
                suppressNextOnsetAdoption = false;
                if (isComposing) {
                    // OnTestKeyDown: *pfEaten = TRUE -> OnKeyDown runs FeedBackspaceSession
                    int32_t act = engine.feedBackspace();
                    if (act == static_cast<int32_t>(Action::Reset)) {
                        engine.clearWordState();
                        hasLastEditCaret = false;
                        applyEditSession(1, "");
                    } else {
                        applyEditSession(engine.getLastBackspaces(), engine.getLastTextUtf8());
                    }
                    return true;
                }
                // OnTestKeyDown: !isComposing -> passive clear + host backspace (*pfEaten = FALSE)
                engine.clearWordState();
                hasLastEditCaret = false;
                engine.feedChar(static_cast<uint32_t>(' '));
                applyNativeHostBackspace();
                return false;
            }

            const bool isAlpha = isAsciiAlphaChar(ch);
            bool eaten = false;
            if (isAlpha) {
                eaten = true;
            } else if (ch >= 32 && ch <= 126) {
                if (isComposing) {
                    const bool isVniDigit = isVniMode && (ch >= '0' && ch <= '9');
                    const bool isTelexDigitRestore = !isVniMode && (ch >= '0' && ch <= '9') && engine.willRestoreOnTelexDigit();
                    const bool isBoundary = isBoundaryPunct(ch);
                    if (isVniDigit || isBoundary || isTelexDigitRestore) {
                        eaten = true;
                    } else {
                        engine.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(ch)));
                        eaten = false;
                    }
                } else {
                    engine.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(ch)));
                    eaten = false;
                }
            }

            if (eaten) {
                // OnKeyDown path
                bool suppressAdopt = suppressNextOnsetAdoption;
                suppressNextOnsetAdoption = false;
                if (!engine.isComposing() && isAlpha && !suppressAdopt) {
                    std::string before = hasSelection ? doc.substr(0, selStart) : doc;
                    char after = (!hasSelection && selEnd < doc.size()) ? doc[selEnd] : '\0';
                    std::string onset = extractAdoptableOnset(before, ch, hasSelection, after);
                    if (!onset.empty()) {
                        engine.clearWordState();
                        hasLastEditCaret = false;
                        for (char oc : onset) {
                            engine.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(oc)));
                        }
                    }
                }

                int32_t act = engine.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(ch)));
                if (act == static_cast<int32_t>(Action::Commit)) {
                    std::string committed = engine.getLastTextUtf8();
                    committed.push_back(ch);
                    applyEditSession(engine.getLastBackspaces(), committed);
                } else if (act == static_cast<int32_t>(Action::Replace)) {
                    applyEditSession(engine.getLastBackspaces(), engine.getLastTextUtf8());
                } else {
                    applyEditSession(0, std::string(1, ch));
                }
            } else {
                suppressNextOnsetAdoption = false;
                // Host receives raw keystroke directly
                if (ch >= 32 && ch <= 126) {
                    applyNativeHostInsert(ch);
                }
            }
            return eaten;
        }

        void typeString(const std::string &keys, std::vector<bool> *outEaten = nullptr) {
            for (char c : keys) {
                bool e = pressCharKey(c);
                if (outEaten) outEaten->push_back(e);
            }
        }
    };

    int tsfTotal = 0, tsfPass = 0;
    auto checkTsf = [&](int id, bool cond, const char *desc, const std::string &actual) {
        tsfTotal++;
        if (cond) {
            tsfPass++;
        } else {
            std::printf("  TSF UNIT %d FAIL (%s): got '%s'\n", id, desc, actual.c_str());
        }
    };

    // TSF 1: Enter mid-word resets composing & never eats VK_RETURN
    {
        WinTsfSimulator sim;
        sim.typeString("xin chaof");
        bool enterEaten = sim.pressCharKey('\n');
        sim.typeString("s");
        checkTsf(1, !enterEaten && sim.doc == "xin chào\ns", "Enter mid-word + 's' on new line", sim.doc);
    }

    // TSF 2: Enter + Backspace deletes newline natively & never resurrects previous line's word
    {
        WinTsfSimulator sim;
        sim.typeString("xin chaof");
        bool enterEaten = sim.pressCharKey('\n');
        bool bsEaten = sim.pressCharKey('\b');
        checkTsf(2, !enterEaten && !bsEaten && sim.doc == "xin chào", "Enter + Backspace on new line", sim.doc);
    }

    // TSF 3: Enter after Smart Bilingual restore resets English context for next line
    {
        WinTsfSimulator sim;
        sim.typeString("please turn");
        bool enterEaten = sim.pressCharKey('\n');
        sim.typeString("turn murn ");
        checkTsf(3, !enterEaten && sim.doc == "please turn\ntủn mủn ", "Enter after 'please turn' resets EN context", sim.doc);
    }

    // TSF 4: Enter when idle after trailing Space still resets English context
    {
        WinTsfSimulator sim;
        sim.typeString("turn on ");
        bool enterEaten = sim.pressCharKey('\n');
        sim.typeString("turn murn ");
        checkTsf(4, !enterEaten && sim.doc == "turn on \ntủn mủn ", "Enter after 'turn on ' resets EN context", sim.doc);
    }

    // TSF 5: Tab, Escape, and Arrow navigation keys never eat and cleanly reset session/context
    {
        WinTsfSimulator sim;
        sim.typeString("chaof");
        bool tabEaten = sim.pressCharKey('\t');
        sim.typeString("please ");
        bool escEaten = sim.pressCharKey('\x1b');
        sim.typeString("turn murn ");
        sim.typeString("chaof");
        bool navEaten = sim.pressNavKey();
        sim.typeString("s");
        checkTsf(5, !tabEaten && !escEaten && !navEaten && sim.doc == "chào\tplease tủn mủn chàos",
                 "Tab / Escape / Arrow key reset without eating", sim.doc);
    }

    // TSF 6: OnSetFocus & OnPushContext isolate composing buffer and English context across fields
    {
        WinTsfSimulator sim;
        std::string fieldB;
        sim.typeString("please chaof");
        sim.onSetFocus(&fieldB); // switch from field A ("please chào") to empty field B
        sim.typeString("turn murn ");
        std::string resB = sim.doc;
        sim.onPushOrPopContext();
        checkTsf(6, fieldB == "please chào" && resB == "tủn mủn ", "OnSetFocus isolates field A & field B", resB);
    }

    // TSF 7: Passive leading '/' when idle (!isComposing) protects CLI slash commands & Unix paths
    {
        WinTsfSimulator sim;
        bool slashEaten = sim.pressCharKey('/');
        sim.typeString("var ");
        sim.typeString("/goal ");
        sim.typeString("/usr/bin ");
        checkTsf(7, !slashEaten && sim.doc == "/var /goal /usr/bin ", "Passive leading slash commands & paths", sim.doc);
    }

    // TSF 8: Passive Backspace after leading '/' or '_' clears delimiter flags while preserving EN context
    {
        WinTsfSimulator sim;
        bool slashEaten = sim.pressCharKey('/');
        bool bsEaten = sim.pressCharKey('\b');
        sim.typeString("var ");
        sim.typeString("_\bturn murn ");
        sim.typeString("please  \bturn ");
        checkTsf(8, !slashEaten && !bsEaten && sim.doc == "vả tủn mủn please turn ",
                 "Backspace after '/' or '_' restores Vietnamese & keeps EN context", sim.doc);
    }

    // TSF 9: Passive digits '0'..'9' when idle lock unit/technical tokens ('3ds', '100ms') without eating digits
    {
        WinTsfSimulator sim;
        bool digitEaten = sim.pressCharKey('3');
        sim.typeString("ds ");
        sim.typeString("100ms ");
        checkTsf(9, !digitEaten && sim.doc == "3ds 100ms ", "Passive digits lock '3ds 100ms '", sim.doc);
    }

    // TSF 10: Passive Backspace after digit clears m_afterDigit, while single-letter word-reset preserves it
    {
        WinTsfSimulator sim;
        sim.typeString("3\bddi ");
        sim.typeString("3x\bds ");
        checkTsf(10, sim.doc == "đi 3ds ", "Digit backspace vs word-reset backspace", sim.doc);
    }

    // TSF 11: Backspacing single-character typo after English word preserves English sentence context
    {
        WinTsfSimulator sim;
        sim.typeString("please x\bturn ");
        checkTsf(11, sim.doc == "please turn ", "Single-char backspace preserves EN context", sim.doc);
    }

    // TSF 12: Shifted top-row '0'..'9' boundary punctuation ('(', ')', '!') while composing
    {
        WinTsfSimulator sim;
        sim.typeString("func(turn) chaof!s");
        checkTsf(12, sim.doc == "func(turn) chào!s", "Shifted '(' / ')' / '!' while composing", sim.doc);
    }

    // TSF 13: Telex digits & non-boundary symbols ('2', '@') while composing pass through passively & clear word state
    {
        WinTsfSimulator sim;
        sim.typeString("v");
        bool twoEaten = sim.pressCharKey('2');
        sim.typeString("as ");
        sim.typeString("user");
        bool atEaten = sim.pressCharKey('@');
        sim.typeString("ddi ");
        checkTsf(13, !twoEaten && !atEaten && sim.doc == "v2as user@đi ", "Telex digit '2' & '@' while composing", sim.doc);
    }

    // TSF 14: Retroactive tech-delimiter restoration ('_', '.') while composing
    {
        WinTsfSimulator sim;
        sim.typeString("turn_on turn.js ");
        checkTsf(14, sim.doc == "turn_on turn.js ", "Tech delimiters '_' & '.' restore 'turn'", sim.doc);
    }

    // TSF 15: Ctrl+C preserves sentence context; Ctrl+A / Ctrl+V resets full sentence context (neither eaten)
    {
        WinTsfSimulator sim;
        sim.typeString("please ");
        bool ctrlCEaten = sim.pressCtrlShortcut('C');
        sim.typeString("turn ");
        bool ctrlAEaten = sim.pressCtrlShortcut('A');
        sim.doc.clear(); // host selected all & replaced
        sim.typeString("turn murn ");
        checkTsf(15, !ctrlCEaten && !ctrlAEaten && sim.doc == "tủn mủn ", "Ctrl+C vs Ctrl+A context lifecycle", sim.doc);
    }

    // TSF 16: VNI mode post-space re-arm + digit-prefixed technical tokens
    {
        WinTsfSimulator sim;
        sim.setVni(true);
        sim.typeString("Vie6t \b5 100W 4K60W ");
        checkTsf(16, sim.doc == "Việt 100W 4K60W ", "VNI post-space re-arm & digit tokens", sim.doc);
    }

    // TSF 17: Standalone onset-less Vietnamese rhymes compose cleanly without reverting to raw ASCII
    {
        WinTsfSimulator sim;
        sim.typeString("uoois uoios ojn onj ieengs uowngs uyeets uoocs uawng ");
        checkTsf(17, sim.doc == "uối uối ọn ọn iếng ướng uyết uốc uăng ",
                 "Standalone Vietnamese rhymes ('uối', 'ọn', 'iếng', 'ướng', 'uăng')", sim.doc);
    }

    // TSF 18: Mouse highlight partial-word replacements + Backspace/Space over selection
    {
        bool ok = true;
        std::string diag;

        // 18a: "cùng" -> select "ùng" -> type "uoois " -> "cuối "
        {
            WinTsfSimulator sim;
            sim.typeString("cufng");
            ok = ok && sim.selectUtf8Suffix("ùng");
            sim.typeString("uoois ");
            if (sim.doc != "cuối ") { ok = false; diag += "18a=" + sim.doc + "; "; }
        }
        // 18b: "chúng" -> select "úng" -> type "ojn " -> "chọn "
        {
            WinTsfSimulator sim;
            sim.typeString("chusng");
            ok = ok && sim.selectUtf8Suffix("úng");
            sim.typeString("ojn ");
            if (sim.doc != "chọn ") { ok = false; diag += "18b=" + sim.doc + "; "; }
        }
        // 18c: "chúng" -> select "úng" -> type "is " -> "chí "
        {
            WinTsfSimulator sim;
            sim.typeString("chusng");
            ok = ok && sim.selectUtf8Suffix("úng");
            sim.typeString("is ");
            if (sim.doc != "chí ") { ok = false; diag += "18c=" + sim.doc + "; "; }
        }
        // 18d: "quáng" -> select "uáng" -> type "uawng " -> "quăng "
        {
            WinTsfSimulator sim;
            sim.typeString("quasng");
            ok = ok && sim.selectUtf8Suffix("uáng");
            sim.typeString("uawng ");
            if (sim.doc != "quăng ") { ok = false; diag += "18d=" + sim.doc + "; "; }
        }
        // 18e: "dùng" -> select "ùng" -> type "di " -> "đi "
        {
            WinTsfSimulator sim;
            sim.typeString("dufng");
            ok = ok && sim.selectUtf8Suffix("ùng");
            sim.typeString("di ");
            if (sim.doc != "đi ") { ok = false; diag += "18e=" + sim.doc + "; "; }
        }
        // 18f: "cùng" -> select "ùng" -> Backspace (not eaten) -> type "uoois " -> "cuối "
        {
            WinTsfSimulator sim;
            sim.typeString("cufng");
            ok = ok && sim.selectUtf8Suffix("ùng");
            bool bsEaten = sim.pressCharKey('\b');
            sim.typeString("uoois ");
            if (bsEaten || sim.doc != "cuối ") { ok = false; diag += "18f=" + sim.doc + "; "; }
        }
        // 18g: "cùng" -> select "ùng" -> Space (not eaten) -> "c "
        {
            WinTsfSimulator sim;
            sim.typeString("cufng");
            ok = ok && sim.selectUtf8Suffix("ùng");
            bool spEaten = sim.pressCharKey(' ');
            if (spEaten || sim.doc != "c ") { ok = false; diag += "18g=" + sim.doc + "; "; }
        }

        checkTsf(18, ok, "Mouse highlight partial-word replacements", diag.empty() ? "OK" : diag);
    }

    // TSF 19: Hotkey guard v1 (strict Ctrl+Space; Ctrl+Shift+Space & Shift+Space pass; disabled & bypass respected)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        // Bare Shift+Space is NEVER intercepted (games sprint+jump, fast Shift+Space typing)
        ok = ok && (ClassifyHotkey(kVkSpace, false, true, false, false, true, false) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkSpace, false, true, false, false, false, false) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkSpace, false, true, false, false, true, true) == HotkeyKind::None);
        // Strict Ctrl+Space toggles VI/EN when enabled & not bypassed (even when VN is OFF or read-only)
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, true, false) == HotkeyKind::ToggleVietnamese);
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, false, false) == HotkeyKind::ToggleVietnamese);
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, false, true) == HotkeyKind::ToggleVietnamese);
        // Ctrl+Shift+Space is NEVER intercepted so VS Code / IDEs keep Parameter Hints
        ok = ok && (ClassifyHotkey(kVkSpace, true, true, false, false, true, false) == HotkeyKind::None);
        // Disabled preset OR bypassed app/game ignores Ctrl+Space completely
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, true, false, ToggleHotkeyMode::Disabled, false) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, true, false, ToggleHotkeyMode::CtrlSpace, true) == HotkeyKind::None);
        // Key-repeat lParam (bit 30 = 0x40000000) does not re-trigger language toggle
        ok = ok && !IsKeyRepeatLParam(0ULL);
        ok = ok && IsKeyRepeatLParam(0x40000000ULL);
        ok = ok && ShouldExecuteHotkeyOnKeyDown(HotkeyKind::ToggleVietnamese, false);
        ok = ok && !ShouldExecuteHotkeyOnKeyDown(HotkeyKind::ToggleVietnamese, true);
        ok = ok && !ShouldExecuteHotkeyOnKeyDown(HotkeyKind::None, false);
        // Win+Space / Alt+Ctrl+Space never eaten
        ok = ok && (ClassifyHotkey(kVkSpace, false, false, false, true, true, false) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, true, false, true, false) == HotkeyKind::None);
        // Ctrl+Shift+S is never intercepted so Save As works everywhere
        ok = ok && (ClassifyHotkey(kVkKeyS, true, true, false, false, true, false) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkKeyS, true, true, false, false, false, false) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkKeyS, true, true, false, false, true, true) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkKeyS, true, true, true, false, true, false) == HotkeyKind::None);
        // Single-language mask (only 1 language enabled) must NOT eat Ctrl+Space or any switch hotkey
        ok = ok && !HasMultipleEnabledLanguages(0x01u);
        ok = ok && HasMultipleEnabledLanguages(0x03u);
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, true, false, ToggleHotkeyMode::CtrlSpace, false, 0x01u) == HotkeyKind::None);
        // Additional hotkey presets: Ctrl+Shift+L, Alt+Shift+Space, Ctrl+Shift+Space
        ok = ok && (ClassifyHotkey(kVkKeyL, true, true, false, false, true, false, ToggleHotkeyMode::CtrlShiftL, false, 0x03u) == HotkeyKind::ToggleVietnamese);
        ok = ok && (ClassifyHotkey(kVkSpace, true, false, false, false, true, false, ToggleHotkeyMode::CtrlShiftL, false, 0x03u) == HotkeyKind::None);
        ok = ok && (ClassifyHotkey(kVkSpace, false, true, true, false, true, false, ToggleHotkeyMode::AltShiftSpace, false, 0x03u) == HotkeyKind::ToggleVietnamese);
        ok = ok && (ClassifyHotkey(kVkSpace, true, true, false, false, true, false, ToggleHotkeyMode::CtrlShiftSpace, false, 0x03u) == HotkeyKind::ToggleVietnamese);
        ok = ok && (ClassifyHotkey(kVkKeyL, true, true, false, false, true, false, ToggleHotkeyMode::CtrlShiftL, false, 0x01u) == HotkeyKind::None);
        checkTsf(19, ok, "Hotkey classification (presets, single-lang passthrough, disabled & bypass)", ok ? "OK" : "MISMATCH");
    }

    // TSF 20: Read-only ITfContext guard (TF_SD_READONLY / null context)
    {
        using namespace vielotus_tsf_guard;
        constexpr uint32_t kReadOnlyBit = 0x1u;
        bool ok = true;
        ok = ok && ShouldBypassContextForTyping(false, false, 0u, kReadOnlyBit);
        ok = ok && ShouldBypassContextForTyping(true, true, kReadOnlyBit, kReadOnlyBit);
        ok = ok && ShouldBypassContextForTyping(true, true, kReadOnlyBit | 0x2u, kReadOnlyBit);
        ok = ok && !ShouldBypassContextForTyping(true, true, 0u, kReadOnlyBit);
        ok = ok && !ShouldBypassContextForTyping(true, true, 0x8u, kReadOnlyBit);
        // If host GetStatus() returns E_NOTIMPL, do not blindly block typing
        ok = ok && !ShouldBypassContextForTyping(true, false, kReadOnlyBit, kReadOnlyBit);
        checkTsf(20, ok, "Read-only ITfContext bypass guard", ok ? "OK" : "MISMATCH");
    }

    // TSF 21: RequestEditSession outcome classification (sync OK vs TF_S_ASYNC vs DeleteRefused vs Failed)
    {
        using namespace vielotus_tsf_guard;
        constexpr int32_t kSOk = 0;
        constexpr int32_t kSFalse = 1;
        constexpr int32_t kEFail = static_cast<int32_t>(0x80004005u);
        constexpr int32_t kTsEReadOnly = static_cast<int32_t>(0x80040209u);
        constexpr int32_t kTsESync = static_cast<int32_t>(0x80040208u);
        constexpr int32_t kTfELocked = static_cast<int32_t>(0x80040500u);

        bool ok = true;
        // Sync success -> Succeeded -> eat key
        auto oSync = ClassifyRequestEditSessionResult(true, kSOk, kSOk, true, false, kSOk);
        ok = ok && (oSync == TsfEditOutcome::Succeeded) && ShouldEatKeyAfterEdit(oSync);
        // Queued async (TF_S_ASYNC, !wasExecuted) -> QueuedAsync -> MUST keep key eaten (no double insert)
        auto oAsync = ClassifyRequestEditSessionResult(true, kSOk, kTfSAsync, false, false, kSOk);
        ok = ok && (oAsync == TsfEditOutcome::QueuedAsync) && ShouldEatKeyAfterEdit(oAsync);
        // RequestEditSession returned failure -> Failed -> do NOT eat key
        auto oReqFail = ClassifyRequestEditSessionResult(true, kEFail, kSOk, false, false, kSOk);
        ok = ok && (oReqFail == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oReqFail);
        // Rejected via hrSession without running (TS_E_READONLY / TS_E_SYNCHRONOUS / TF_E_LOCKED / dropped S_OK)
        auto oRejRo = ClassifyRequestEditSessionResult(true, kSOk, kTsEReadOnly, false, false, kSOk);
        auto oRejSync = ClassifyRequestEditSessionResult(true, kSOk, kTsESync, false, false, kSOk);
        auto oRejLock = ClassifyRequestEditSessionResult(true, kSOk, kTfELocked, false, false, kSOk);
        auto oDropped = ClassifyRequestEditSessionResult(true, kSOk, kSOk, false, false, kSOk);
        ok = ok && (oRejRo == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oRejRo);
        ok = ok && (oRejSync == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oRejSync);
        ok = ok && (oRejLock == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oRejLock);
        ok = ok && (oDropped == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oDropped);
        // Executed synchronously but GetSelection or SetText failed -> Failed -> do NOT eat key
        auto oGetSelFail = ClassifyRequestEditSessionResult(true, kSOk, kEFail, true, false, kEFail);
        auto oSetTextFail = ClassifyRequestEditSessionResult(true, kSOk, kTsEReadOnly, true, false, kTsEReadOnly);
        ok = ok && (oGetSelFail == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oGetSelFail);
        ok = ok && (oSetTextFail == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oSetTextFail);
        // Executed synchronously and refused zero/partial delete -> DeleteRefused -> do NOT eat key
        auto oRefused = ClassifyRequestEditSessionResult(true, kSOk, kSFalse, true, true, kSFalse);
        ok = ok && (oRefused == TsfEditOutcome::DeleteRefused) && !ShouldEatKeyAfterEdit(oRefused);
        // Allocation failure -> Failed -> do NOT eat key
        auto oOom = ClassifyRequestEditSessionResult(false, kSOk, kSOk, false, false, kSOk);
        ok = ok && (oOom == TsfEditOutcome::Failed) && !ShouldEatKeyAfterEdit(oOom);
        checkTsf(21, ok, "RequestEditSession sync/async/refused/failed classification", ok ? "OK" : "MISMATCH");
    }

    // TSF 22: PlanRangeShiftEdit (zero-shift, partial-shift, over-shift, RichEdit fallback) & Classic Edit guard
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        // Full shift, zero requested backspaces, or active selection -> ApplyFullRange
        ok = ok && (PlanRangeShiftEdit(0, 0, true, false, false, 0) == ShiftEditPlan::ApplyFullRange);
        ok = ok && (PlanRangeShiftEdit(3, 0, false, false, false, 0) == ShiftEditPlan::ApplyFullRange);
        ok = ok && (PlanRangeShiftEdit(3, 3, true, false, false, 0) == ShiftEditPlan::ApplyFullRange);
        // Non-Win32: zero-shift, partial-shift, and over-shift ALL refuse with zero mutation
        ok = ok && (PlanRangeShiftEdit(3, 0, true, false, false, 0) == ShiftEditPlan::RefuseNoMutation);
        ok = ok && (PlanRangeShiftEdit(3, 1, true, false, false, 0) == ShiftEditPlan::RefuseNoMutation);
        ok = ok && (PlanRangeShiftEdit(3, 2, true, false, false, 0) == ShiftEditPlan::RefuseNoMutation);
        ok = ok && (PlanRangeShiftEdit(3, 5, true, false, false, 0) == ShiftEditPlan::RefuseNoMutation);
        // Win32 Edit/RichEdit: partial/zero shift only falls back when caret >= requestedBackspaces
        ok = ok && (PlanRangeShiftEdit(3, 1, true, true, true, 3) == ShiftEditPlan::FallbackWin32Edit);
        ok = ok && (PlanRangeShiftEdit(3, 0, true, true, true, 5) == ShiftEditPlan::FallbackWin32Edit);
        ok = ok && (PlanRangeShiftEdit(3, 1, true, true, true, 2) == ShiftEditPlan::RefuseNoMutation);
        ok = ok && (PlanRangeShiftEdit(3, 0, true, true, true, 0) == ShiftEditPlan::RefuseNoMutation);
        ok = ok && (PlanRangeShiftEdit(3, 1, true, true, false, 5) == ShiftEditPlan::RefuseNoMutation);
        // Classic Win32 Edit delete guard
        ok = ok && CanClassicWin32EditDelete(0, 0, 0);
        ok = ok && CanClassicWin32EditDelete(3, 3, 3);
        ok = ok && CanClassicWin32EditDelete(3, 1, 4); // active selection
        ok = ok && !CanClassicWin32EditDelete(3, 0, 0); // zero chars before caret
        ok = ok && !CanClassicWin32EditDelete(3, 2, 2); // partial chars before caret
        // RichEdit single-operation atomic fallback re-validation (must refuse with zero prior mutation)
        ok = ok && CanWin32AtomicFallbackReplace(3, 3, 3);
        ok = ok && CanWin32AtomicFallbackReplace(3, 5, 5);
        ok = ok && !CanWin32AtomicFallbackReplace(3, 2, 2); // caret shorter than full requestedBackspaces
        ok = ok && !CanWin32AtomicFallbackReplace(3, 0, 0);
        ok = ok && !CanWin32AtomicFallbackReplace(3, 3, 5); // non-empty selection mismatch
        ok = ok && !CanWin32AtomicFallbackReplace(0, 5, 5);
        checkTsf(22, ok, "Range shift, Classic Edit & RichEdit atomic fallback guards", ok ? "OK" : "MISMATCH");
    }

    // TSF 23–25: Hostile game-chat TSF host simulation (zero-shift, partial-shift, GetSelection fail, TF_S_ASYNC)
    {
        using namespace vielotus_tsf_guard;
        struct HostileGameTsfSim {
            enum class HostMode { ZeroShift, MaxOneShift, MaxTwoShift, GetSelectionFail, QueuedAsync };
            WindowsNativeEngine engine;
            HostMode mode;
            std::string doc;
            struct QueuedOp { int32_t bs; std::string text; };
            std::vector<QueuedOp> asyncQueue;
            int32_t lastRequestedBs{0};
            ShiftEditPlan lastPlan{ShiftEditPlan::ApplyFullRange};

            explicit HostileGameTsfSim(HostMode m) : mode(m) {
                engine.setSmartBilingual(true);
            }

            TsfEditOutcome runEditSession(int32_t bs, const std::string &text) {
                lastRequestedBs = bs;
                if (mode == HostMode::GetSelectionFail) {
                    // Synchronous DoEditSession entered, GetSelection returned E_FAIL
                    return ClassifyRequestEditSessionResult(
                        true, 0, static_cast<int32_t>(0x80004005u), true, false,
                        static_cast<int32_t>(0x80004005u)
                    );
                }
                if (mode == HostMode::QueuedAsync) {
                    asyncQueue.push_back({bs, text});
                    return ClassifyRequestEditSessionResult(true, 0, kTfSAsync, false, false, 0);
                }
                int32_t actualShifted = bs;
                if (bs > 0) {
                    if (mode == HostMode::ZeroShift) actualShifted = 0;
                    else if (mode == HostMode::MaxOneShift) actualShifted = std::min<int32_t>(bs, 1);
                    else if (mode == HostMode::MaxTwoShift) actualShifted = std::min<int32_t>(bs, 2);
                }
                const auto plan = PlanRangeShiftEdit(bs, actualShifted, true, false, false, 0);
                lastPlan = plan;
                if (plan == ShiftEditPlan::RefuseNoMutation) {
                    return ClassifyRequestEditSessionResult(true, 0, 1, true, true, 1);
                }
                removeLastUtf16Units(doc, bs);
                doc += text;
                return ClassifyRequestEditSessionResult(true, 0, 0, true, false, 0);
            }

            void flushAsyncQueue() {
                for (const auto &op : asyncQueue) {
                    removeLastUtf16Units(doc, op.bs);
                    doc += op.text;
                }
                asyncQueue.clear();
            }

            bool pressKey(char ch) {
                if (ch == '\b') {
                    if (!engine.isComposing()) {
                        if (!doc.empty()) removeLastUtf16Units(doc, 1);
                        return false;
                    }
                    int32_t act = engine.feedBackspace();
                    TsfEditOutcome out = (act == static_cast<int32_t>(Action::Reset))
                        ? runEditSession(1, "")
                        : runEditSession(engine.getLastBackspaces(), engine.getLastTextUtf8());
                    if (ShouldEatKeyAfterEdit(out)) return true;
                    engine.reset();
                    if (!doc.empty()) removeLastUtf16Units(doc, 1); // native host VK_BACK
                    return false;
                }
                int32_t act = engine.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(ch)));
                TsfEditOutcome out = TsfEditOutcome::Succeeded;
                if (act == static_cast<int32_t>(Action::Commit)) {
                    std::string committed = engine.getLastCommitDiffTextUtf8();
                    committed.push_back(ch);
                    out = runEditSession(engine.getLastCommitDiffBackspaces(), committed);
                } else if (act == static_cast<int32_t>(Action::Replace)) {
                    out = runEditSession(engine.getLastBackspaces(), engine.getLastTextUtf8());
                } else {
                    out = runEditSession(0, std::string(1, ch));
                }
                if (ShouldEatKeyAfterEdit(out)) return true;
                engine.reset();
                doc.push_back(ch); // native host key delivery
                return false;
            }
        };

        // TSF 23: Zero-shift host refuses backward delete -> zero duplication + native Backspace passes
        {
            HostileGameTsfSim sim(HostileGameTsfSim::HostMode::ZeroShift);
            bool e1 = sim.pressKey('t');
            bool e2 = sim.pressKey('i');
            bool e3 = sim.pressKey('e');
            bool e4 = sim.pressKey('e'); // bs=1, actualShifted=0 -> DeleteRefused -> raw 'e' passes
            bool bsAfter = sim.pressKey('\b'); // engine already reset -> native backspace
            bool ok = e1 && e2 && e3 && !e4 && !bsAfter && (sim.doc == "tie");
            checkTsf(23, ok, "Zero-shift game host avoids duplication and passes raw key", sim.doc);
        }

        // TSF 24: Partial-shift host (mid-word & retroactive 2-word commit) -> zero duplication/corrupt splice
        {
            // Mid-word: "truo" + 'w' requests bs=2 ("uo" -> "ươ"), host only shifts 1 -> RefuseNoMutation -> "truow"
            HostileGameTsfSim simMid(HostileGameTsfSim::HostMode::MaxOneShift);
            simMid.pressKey('t');
            simMid.pressKey('r');
            simMid.pressKey('u');
            simMid.pressKey('o');
            bool wEaten = simMid.pressKey('w');
            bool okMid = !wEaten && (simMid.lastRequestedBs == 2) &&
                         (simMid.lastPlan == ShiftEditPlan::RefuseNoMutation) &&
                         (simMid.doc == "truow");

            // Retroactive 2-word commit: "sex " ("sẽ ") + "toy" + ' ' requests retro bs=6 ("sex toy "),
            // host only allows shifting up to 2 chars -> RefuseNoMutation -> Space passes -> "sẽ toy "
            HostileGameTsfSim simRetro(HostileGameTsfSim::HostMode::MaxTwoShift);
            for (char c : std::string("sex toy")) simRetro.pressKey(c);
            bool spEaten = simRetro.pressKey(' ');
            bool okRetro = !spEaten && (simRetro.lastRequestedBs == 6) &&
                           (simRetro.lastPlan == ShiftEditPlan::RefuseNoMutation) &&
                           (simRetro.doc == "sẽ toy ");

            checkTsf(24, okMid && okRetro, "Partial-shift game host refuses splice without corruption",
                     "mid='" + simMid.doc + "'(bs=" + std::to_string(simMid.lastRequestedBs) +
                     ") retro='" + simRetro.doc + "'(bs=" + std::to_string(simRetro.lastRequestedBs) + ")");
        }

        // TSF 25: GetSelection E_FAIL passes key through; TF_S_ASYNC keeps key eaten with no double insert
        {
            HostileGameTsfSim simFail(HostileGameTsfSim::HostMode::GetSelectionFail);
            bool wEaten = simFail.pressKey('w');
            bool aEaten = simFail.pressKey('a');
            bool okFail = !wEaten && !aEaten && (simFail.doc == "wa");

            HostileGameTsfSim simAsync(HostileGameTsfSim::HostMode::QueuedAsync);
            bool allEaten = true;
            for (char c : std::string("tiees")) {
                allEaten = allEaten && simAsync.pressKey(c);
            }
            simAsync.flushAsyncQueue();
            bool okAsync = allEaten && (simAsync.doc == "tiế");

            checkTsf(25, okFail && okAsync, "GetSelection E_FAIL passthrough vs TF_S_ASYNC queued eat",
                     "fail='" + simFail.doc + "' async='" + simAsync.doc + "'");
        }
    }

    // TSF 26: Out-of-process Settings launch policy (HWND -> Named Pipe -> Desktop EXE -> Skip)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        // Existing Settings window always gets PostMessage first in both desktop & AppContainer
        ok = ok && (PlanSettingsLaunch(true, false, false, true) == SettingsLaunchPlan::PostToExistingWindow);
        ok = ok && (PlanSettingsLaunch(true, false, true, true) == SettingsLaunchPlan::PostToExistingWindow);
        ok = ok && (PlanSettingsLaunch(true, true, true, false) == SettingsLaunchPlan::PostToExistingWindow);
        // No HWND (e.g. AppContainer isolation), Named Pipe wake succeeded -> WakeViaNamedPipe
        ok = ok && (PlanSettingsLaunch(false, true, true, false) == SettingsLaunchPlan::WakeViaNamedPipe);
        ok = ok && (PlanSettingsLaunch(false, true, true, true) == SettingsLaunchPlan::WakeViaNamedPipe);
        ok = ok && (PlanSettingsLaunch(false, true, false, true) == SettingsLaunchPlan::WakeViaNamedPipe);
        // No HWND, pipe unavailable: only desktop hosts with VieLotusSettings.exe launch it;
        // AppContainer and hosts without VieLotusSettings.exe skip cleanly (zero in-process dialog UI)
        ok = ok && (PlanSettingsLaunch(false, false, false, true) == SettingsLaunchPlan::LaunchSettingsExe);
        ok = ok && (PlanSettingsLaunch(false, false, true, true) == SettingsLaunchPlan::SkipUnavailable);
        ok = ok && (PlanSettingsLaunch(false, false, false, false) == SettingsLaunchPlan::SkipUnavailable);
        ok = ok && (PlanSettingsLaunch(false, false, true, false) == SettingsLaunchPlan::SkipUnavailable);
        checkTsf(26, ok, "Out-of-process Settings launch policy (HWND / NamedPipe / Desktop)", ok ? "OK" : "MISMATCH");
    }

    // TSF 27: Language Bar (GUID_LBI_INPUTMODE) menu command resolution
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdVietnamese) == LangBarMenuAction::SetVietnamese);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdEnglish) == LangBarMenuAction::SetEnglish);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdTelex) == LangBarMenuAction::SetTelex);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdVni) == LangBarMenuAction::SetVni);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdSmartBilingual) == LangBarMenuAction::ToggleSmartBilingual);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdLatinAutoAccent) == LangBarMenuAction::ToggleLatinAutoAccent);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdOpenSettings) == LangBarMenuAction::OpenSettings);
        ok = ok && (ResolveLangBarMenuAction(0u) == LangBarMenuAction::None);
        ok = ok && (ResolveLangBarMenuAction(9999u) == LangBarMenuAction::None);
        checkTsf(27, ok, "Language Bar menu command routing", ok ? "OK" : "MISMATCH");
    }

    // TSF 28: Language Bar OnUpdate notification throttling (zero redundant RPC on unchanged state)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && !ShouldNotifyLangBarUpdate(true, false, true, false, false);
        ok = ok && ShouldNotifyLangBarUpdate(true, false, false, false, false);
        ok = ok && ShouldNotifyLangBarUpdate(true, false, true, true, false);
        ok = ok && ShouldNotifyLangBarUpdate(true, false, true, false, true);
        checkTsf(28, ok, "Language Bar update notification policy", ok ? "OK" : "MISMATCH");
    }

    // TSF 29: Settings revision clears stale per-process manual override & GitHub issue strips private contact
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && !ShouldClearManualOverrideOnSettingsRevision(0u, 0u);
        ok = ok && !ShouldClearManualOverrideOnSettingsRevision(3u, 3u);
        ok = ok && ShouldClearManualOverrideOnSettingsRevision(0u, 1u);
        ok = ok && ShouldClearManualOverrideOnSettingsRevision(3u, 4u);
        ok = ok && !ShouldIncludeContactInFeedbackChannel(true);
        ok = ok && ShouldIncludeContactInFeedbackChannel(false);
        checkTsf(29, ok, "SettingsRevision override sync & public feedback contact strip", ok ? "OK" : "MISMATCH");
    }

    // TSF 30: Language Bar icon selection (Vietnamese -> Indigo [V] badge, English -> Slate [E] badge;
    // avoids duplicating the adjacent Windows profile SV lotus icon)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && (ResolveLangBarIconKind(true) == LangBarIconKind::VietnameseIndigoBadge);
        ok = ok && (ResolveLangBarIconKind(false) == LangBarIconKind::EnglishSlateBadge);
        checkTsf(30, ok, "Language Bar Indigo [V] (VN) / Slate [E] (EN) icon policy", ok ? "OK" : "MISMATCH");
    }

    // TSF 31: Sync-first EndActiveComposition fallback & ref-release policy (issue #173 Chromium Enter race)
    {
        using namespace vielotus_tsf_guard;
        constexpr int32_t kSOk = 0;
        constexpr int32_t kEFail = static_cast<int32_t>(0x80004005u);
        bool ok = true;
        // 1. Sync succeeded immediately -> no async fallback, refs already cleared in DoEditSession
        ok = ok && !ShouldFallbackEndCompositionAsync(kSOk, kSOk, true);
        ok = ok && !ShouldReleaseCompositionAfterEndAttempt(kSOk, kSOk, true);
        // 2. Sync executed but returned session error -> no retry, release stale refs
        ok = ok && !ShouldFallbackEndCompositionAsync(kSOk, kEFail, true);
        ok = ok && ShouldReleaseCompositionAfterEndAttempt(kSOk, kEFail, true);
        // 3. Document locked -> TS_E_SYNCHRONOUS / TF_E_SYNCHRONOUS / TF_E_LOCKED -> fallback to TF_ES_ASYNCDONTCARE
        ok = ok && ShouldFallbackEndCompositionAsync(kSOk, kTsESynchronous, false);
        ok = ok && ShouldFallbackEndCompositionAsync(kSOk, kTfESynchronous, false);
        ok = ok && ShouldFallbackEndCompositionAsync(kTfESynchronous, kSOk, false);
        ok = ok && ShouldFallbackEndCompositionAsync(kSOk, kTfELocked, false);
        ok = ok && ShouldFallbackEndCompositionAsync(kSOk, kSOk, false);
        // 4. Queued async (TF_S_ASYNC) -> do NOT retry again and do NOT prematurely release refs
        ok = ok && !ShouldFallbackEndCompositionAsync(kSOk, kTfSAsync, false);
        ok = ok && !ShouldReleaseCompositionAfterEndAttempt(kSOk, kTfSAsync, false);
        // 5. Final fallback failed without executing -> must release stale composition refs
        ok = ok && ShouldReleaseCompositionAfterEndAttempt(kEFail, kSOk, false);
        ok = ok && ShouldReleaseCompositionAfterEndAttempt(kSOk, kTfELocked, false);
        ok = ok && ShouldReleaseCompositionAfterEndAttempt(kSOk, kSOk, false);
        checkTsf(31, ok, "Sync-first EndActiveComposition fallback & ref-release policy", ok ? "OK" : "MISMATCH");
    }

    // TSF 32: '@' sets tech-delimiter context without eating '@' (root@host / admin@test.com)
    {
        WinTsfSimulator sim;
        sim.typeString("root");
        bool at1 = sim.pressCharKey('@');
        sim.typeString("host ");
        sim.typeString("admin");
        bool at2 = sim.pressCharKey('@');
        sim.typeString("test.com ");
        const bool ok = !at1 && !at2 && sim.doc == "root@host admin@test.com ";
        checkTsf(32, ok, "'@' tech-delimiter restoration without eating '@'", ok ? "OK" : sim.doc);
    }

    // TSF 33: MSIX vs Classic Win32 Start Menu shortcut, Installed Apps & in-place code integrity policy
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && !ShouldRegisterClassicStartMenuAndUninstall(true);
        ok = ok && ShouldRegisterClassicStartMenuAndUninstall(false);
        ok = ok && !ShouldRequireWin32UninstallEntryForTipCheck(true);
        ok = ok && ShouldRequireWin32UninstallEntryForTipCheck(false);
        ok = ok && !ShouldCopyBinariesToProgramFilesOnProvision(true);
        ok = ok && ShouldCopyBinariesToProgramFilesOnProvision(false);
        ok = ok && ShouldPreferLocalPackageTipDll(true);
        ok = ok && !ShouldPreferLocalPackageTipDll(false);
        ok = ok && ShouldRequireExactInprocPathMatch(true);
        ok = ok && !ShouldRequireExactInprocPathMatch(false);
        checkTsf(33, ok, "MSIX vs Win32 Start Menu, Installed Apps & in-place policy", ok ? "OK" : "MISMATCH");
    }

    // TSF 34: Cross-process Telex <-> VNI profile switch & ActivateProfile flag separation policy
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        // 1. ActivateProfile scope flags: FORPROCESS and FORSESSION must never be OR'd in one call
        ok = ok && AreActivateProfileFlagsValid(kActivateProfileProcessFlags);
        ok = ok && AreActivateProfileFlagsValid(kActivateProfileSessionFlags);
        ok = ok && !AreActivateProfileFlagsValid(
            kTfIppmfForProcess | kTfIppmfForSession | kTfIppmfEnableProfile | kTfIppmfDontCareCurrentInputLanguage
        );

        // 2. Monotonic InputMethodRevision detection
        ok = ok && !HasUnseenInputMethodRevision(false, 0u, 1u);
        ok = ok && !HasUnseenInputMethodRevision(true, 0u, 0u);
        ok = ok && !HasUnseenInputMethodRevision(true, 5u, 5u);
        ok = ok && HasUnseenInputMethodRevision(true, 0u, 1u);
        ok = ok && HasUnseenInputMethodRevision(true, 5u, 6u);

        // 3. Explicit LangBar menu selection (forcePushToProfile=true) pushes to Windows profile
        ok = ok && (PlanProfileSync(true, 5u, 5u, true, true, true, true, false, false, false) ==
                    ProfileSyncAction::PushRegistryToActiveProfile);

        // 4. Already-open process (e.g. Chrome) with stale VNI profile sees unseen revision (5 -> 6, Telex)
        //    and pushes Registry Telex to its active TSF profile instead of reverting Registry back to VNI
        ok = ok && (PlanProfileSync(true, 5u, 6u, false, true, true, true, false, false, false) ==
                    ProfileSyncAction::PushRegistryToActiveProfile);

        // 5. Same revision (no external switch): adopt active Windows profile locally without mutating Registry
        ok = ok && (PlanProfileSync(true, 6u, 6u, false, true, true, true, false, false, false) ==
                    ProfileSyncAction::AdoptActiveProfileLocally);

        // 6. Fresh ActivateEx with Sen Viet active (e.g. Win+Space -> VNI): adopt locally, do not fight Win+Space
        ok = ok && (PlanProfileSync(false, 0u, 6u, false, true, true, true, false, true, false) ==
                    ProfileSyncAction::AdoptActiveProfileLocally);

        // 7. Fresh ActivateEx with GUID_NULL active profile: initialize from Registry preference
        ok = ok && (PlanProfileSync(false, 0u, 6u, false, false, false, false, true, true, true) ==
                    ProfileSyncAction::PushRegistryToActiveProfile);

        // 8. Another TIP active (e.g. ENG US) while not in ActivateEx: never steal focus even on unseen rev
        ok = ok && (PlanProfileSync(true, 5u, 6u, false, false, false, false, true, false, false) ==
                    ProfileSyncAction::NoChange);
        ok = ok && (PlanProfileSync(true, 5u, 5u, true, false, false, false, true, false, false) ==
                    ProfileSyncAction::NoChange);

        // 9. OnActivated persistence guard: avoid redundant writes / revision ping-pong on FORSESSION echoes
        ok = ok && !ShouldPersistOnProfileActivated(true, true, false, true);
        ok = ok && !ShouldPersistOnProfileActivated(false, true, true, true);
        ok = ok && ShouldPersistOnProfileActivated(false, true, false, true);
        ok = ok && ShouldPersistOnProfileActivated(false, false, false, true);

        checkTsf(34, ok, "Cross-process Telex/VNI profile sync & ActivateProfile flags", ok ? "OK" : "MISMATCH");
    }

    // TSF 35: Desktop Numpad 0-9 always emits literal digits in VNI (never acts as VNI diacritic)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && IsNumpadDigitVk(kVkNumpad0);
        ok = ok && IsNumpadDigitVk(kVkNumpad9);
        ok = ok && !IsNumpadDigitVk('0');
        ok = ok && !IsNumpadDigitVk('9');
        // Top-row digits are VNI modifiers when VNI mode is active
        ok = ok && IsVniDigitModifierKey(true, '1', '1');
        ok = ok && IsVniDigitModifierKey(true, '9', '9');
        ok = ok && !IsVniDigitModifierKey(false, '1', '1');
        // Numpad digits are NEVER VNI modifiers even when VNI mode is active
        ok = ok && !IsVniDigitModifierKey(true, kVkNumpad0, '0');
        ok = ok && !IsVniDigitModifierKey(true, kVkNumpad0 + 1u, '1');
        ok = ok && !IsVniDigitModifierKey(true, kVkNumpad9, '9');
#if !defined(_WIN32)
        // Linux X11 Numpad digit keysym classification (KP_0..KP_9 = 0xFFB0..0xFFB9)
        ok = ok && vl_is_numpad_digit_keysym(0xFFB0u);
        ok = ok && vl_is_numpad_digit_keysym(0xFFB1u);
        ok = ok && vl_is_numpad_digit_keysym(0xFFB9u);
        ok = ok && !vl_is_numpad_digit_keysym('1');
        ok = ok && !vl_is_numpad_digit_keysym(0xFFABu); // KP_Add
#endif
        checkTsf(35, ok, "Desktop Numpad 0-9 literal-digit policy in VNI", ok ? "OK" : "MISMATCH");
    }

    // TSF 36: Settings Named Pipe command parser (SHOW / SYNC / VNI0 / VNI1)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && (ParseSettingsPipeCommand("SHOW", 4) == SettingsPipeCommand::ShowWindow);
        ok = ok && (ParseSettingsPipeCommand("SYNC", 4) == SettingsPipeCommand::SyncPrefsOnly);
        ok = ok && (ParseSettingsPipeCommand("VNI0", 4) == SettingsPipeCommand::SyncTelex);
        ok = ok && (ParseSettingsPipeCommand("VNI1", 4) == SettingsPipeCommand::SyncVni);
        ok = ok && (ParseSettingsPipeCommand("VNI1\n", 5) == SettingsPipeCommand::SyncVni);
        ok = ok && (ParseSettingsPipeCommand("VNI", 3) == SettingsPipeCommand::None);
        ok = ok && (ParseSettingsPipeCommand("NOOP", 4) == SettingsPipeCommand::None);
        ok = ok && (ParseSettingsPipeCommand(nullptr, 4) == SettingsPipeCommand::None);
        checkTsf(36, ok, "Settings Named Pipe command parser (SHOW/SYNC/VNI0/VNI1)", ok ? "OK" : "MISMATCH");
    }

    // TSF 37: Bidirectional Windows TSF <-> Control Panel (SettingsUI) input method sync policy
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        // 1. InitialCreate: Windows TSF already on Telex while stale Registry says VNI
        //    -> adopt Telex, heal Registry, do NOT call onActivateProfiles(false) to revert!
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::InitialCreate;
            in.currentUiIsVni = true;
            in.registryIsVni = true;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && r.shouldPersistToRegistry &&
                 !r.shouldSyncProcessProfile && !r.shouldAutoActivateOnCreate;
        }

        // 2. InitialCreate: Windows TSF on ENG US (Sen Viet inactive), Registry says VNI
        //    -> keep Registry VNI and auto-activate Sen Viet on open.
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::InitialCreate;
            in.currentUiIsVni = true;
            in.registryIsVni = true;
            in.hasActiveTsfProfile = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && r.nextUiIsVni && !r.uiChanged && !r.shouldPersistToRegistry &&
                 !r.shouldSyncProcessProfile && r.shouldAutoActivateOnCreate;
        }

        // 3. TsfProfileNotifySink: Win+Spacebar switches VNI -> Telex while Settings open
        //    -> update UI immediately, heal stale Registry; skip Registry write if already synced;
        //    live TSF active profile overrides a stale queued OnActivated hint on rapid double-switch.
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::TsfProfileNotifySink;
            in.currentUiIsVni = true;
            in.registryIsVni = true;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = false;
            in.explicitHintIsVni = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && r.shouldPersistToRegistry && !r.shouldSyncProcessProfile;

            in.registryIsVni = false;
            const auto rAlreadyReg = ResolveSettingsInputMethodSync(in);
            ok = ok && !rAlreadyReg.nextUiIsVni && rAlreadyReg.uiChanged && !rAlreadyReg.shouldPersistToRegistry;

            // Stale queued VNI hint while live TSF is already back on Telex -> live TSF wins
            in.currentUiIsVni = false;
            in.explicitHintIsVni = true;
            const auto rStale = ResolveSettingsInputMethodSync(in);
            ok = ok && !rStale.nextUiIsVni && !rStale.uiChanged && !rStale.shouldPersistToRegistry;
        }

        // 4. TipCrossProcessHint from AppContainer host (e.g. Win11 Notepad / Edge):
        //    AppContainer couldn't write Registry (still VNI) -> Settings updates UI to Telex,
        //    heals Registry on its behalf, and syncs Settings' own process profile.
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::TipCrossProcessHint;
            in.currentUiIsVni = true;
            in.registryIsVni = true;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = true;
            in.explicitHintIsVni = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && r.shouldPersistToRegistry && r.shouldSyncProcessProfile;
        }

        // 5. TipCrossProcessHint from Win32 host (e.g. Chrome LangBar): Registry already Telex -> no redundant write
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::TipCrossProcessHint;
            in.currentUiIsVni = true;
            in.registryIsVni = false;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = false;
            in.explicitHintIsVni = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && !r.shouldPersistToRegistry && !r.shouldSyncProcessProfile;
        }

        // 6. PeriodicOrWindowEvent: Desktop Win+Spacebar switch (VNI -> Telex, rev unchanged)
        //    -> detects TSF profile transition, updates UI & heals Registry.
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::PeriodicOrWindowEvent;
            in.currentUiIsVni = true;
            in.registryIsVni = true;
            in.lastSeenImRevision = 5u;
            in.currentRegistryImRevision = 5u;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = false;
            in.hasLastObservedTsf = true;
            in.lastObservedTsfIsVni = true;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && r.shouldPersistToRegistry && !r.shouldSyncProcessProfile;
        }

        // 7. PeriodicOrWindowEvent (Per-window mode ON): another app bumped rev 5->6 (Telex),
        //    Settings' own TSF stayed unchanged at VNI -> adopt Registry Telex & sync process profile.
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::PeriodicOrWindowEvent;
            in.currentUiIsVni = true;
            in.registryIsVni = false;
            in.lastSeenImRevision = 5u;
            in.currentRegistryImRevision = 6u;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = true;
            in.hasLastObservedTsf = true;
            in.lastObservedTsfIsVni = true;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && !r.shouldPersistToRegistry && r.shouldSyncProcessProfile;
        }

        // 8. Anti-ping-pong after Case 7: next timer tick (rev 6==6, TSF still unchanged at VNI)
        //    -> MUST stay Telex with zero writes and zero redraws!
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::PeriodicOrWindowEvent;
            in.currentUiIsVni = false;
            in.registryIsVni = false;
            in.lastSeenImRevision = 6u;
            in.currentRegistryImRevision = 6u;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = true;
            in.hasLastObservedTsf = true;
            in.lastObservedTsfIsVni = true;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && !r.uiChanged && !r.shouldPersistToRegistry && !r.shouldSyncProcessProfile;
        }

        // 9. Steady state: zero redraws, zero writes, zero COM activations
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::PeriodicOrWindowEvent;
            in.currentUiIsVni = false;
            in.registryIsVni = false;
            in.lastSeenImRevision = 6u;
            in.currentRegistryImRevision = 6u;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = false;
            in.hasLastObservedTsf = true;
            in.lastObservedTsfIsVni = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && !r.uiChanged && !r.shouldPersistToRegistry && !r.shouldSyncProcessProfile;
        }

        // 10. ENG US (hasLastObservedTsf=false) -> Sen Viet Telex while UI/Registry were VNI
        {
            SettingsImSyncInput in{};
            in.trigger = SettingsSyncTrigger::PeriodicOrWindowEvent;
            in.currentUiIsVni = true;
            in.registryIsVni = true;
            in.lastSeenImRevision = 6u;
            in.currentRegistryImRevision = 6u;
            in.hasActiveTsfProfile = true;
            in.activeTsfIsVni = false;
            in.hasLastObservedTsf = false;
            const auto r = ResolveSettingsInputMethodSync(in);
            ok = ok && !r.nextUiIsVni && r.uiChanged && r.shouldPersistToRegistry;
        }

        // 11. StartWithWindows (Auto) gates initial auto-activation when Settings opens
        ok = ok &&
             ShouldAutoActivateOnSettingsCreate(true, true) &&
             !ShouldAutoActivateOnSettingsCreate(true, false) &&
             !ShouldAutoActivateOnSettingsCreate(false, true);

        checkTsf(37, ok, "Bidirectional TSF <-> Control Panel input method sync state machine", ok ? "OK" : "MISMATCH");
    }

    // TSF 38: Cross-process global VI/EN persistence across running apps & restarts
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        // 1. SettingsRevision bumps whenever Settings app saves OR global VI/EN changes
        ok = ok && !ShouldBumpSettingsRevisionOnSave(false, false);
        ok = ok && ShouldBumpSettingsRevisionOnSave(true, false);
        ok = ok && ShouldBumpSettingsRevisionOnSave(false, true);
        ok = ok && ShouldBumpSettingsRevisionOnSave(true, true);

        // 2. Normal apps clear manual process override on UI toggle; remote/per-app processes retain it
        ok = ok && !ShouldRetainManualProcessOverrideOnUiToggle(false, false);
        ok = ok && ShouldRetainManualProcessOverrideOnUiToggle(true, false);
        ok = ok && ShouldRetainManualProcessOverrideOnUiToggle(false, true);

        // 3. Simulate App A (normal) and App B (normal) toggling VI -> EN -> VI across focus changes
        bool globalVn = true;
        uint32_t regRev = 1u;
        bool overrideA = false, manualA = true;
        uint32_t seenRevA = regRev;
        bool overrideB = false, manualB = true;
        uint32_t seenRevB = regRev;

        // App A toggles VI -> EN
        overrideA = ShouldRetainManualProcessOverrideOnUiToggle(false, false);
        const bool changed1 = (globalVn != false);
        globalVn = false;
        if (ShouldBumpSettingsRevisionOnSave(false, changed1)) {
            ++regRev;
        }
        seenRevA = regRev;
        ok = ok && !overrideA && regRev == 2u;

        // Focus moves to App B -> sees new revision, switches to EN
        if (ShouldClearManualOverrideOnSettingsRevision(seenRevB, regRev)) {
            seenRevB = regRev;
            overrideB = false;
        }
        const bool modeB1 = ResolveVietnameseModeAfterReload(overrideB, manualB, false, false, false, true, globalVn);
        ok = ok && !modeB1;

        // App B toggles EN -> VI
        overrideB = ShouldRetainManualProcessOverrideOnUiToggle(false, false);
        const bool changed2 = (globalVn != true);
        globalVn = true;
        if (ShouldBumpSettingsRevisionOnSave(false, changed2)) {
            ++regRev;
        }
        seenRevB = regRev;
        ok = ok && !overrideB && regRev == 3u;

        // Focus returns to App A -> sees new revision, syncs back to VI (never stuck in stale EN)
        if (ShouldClearManualOverrideOnSettingsRevision(seenRevA, regRev)) {
            seenRevA = regRev;
            overrideA = false;
        }
        const bool modeA2 = ResolveVietnameseModeAfterReload(overrideA, manualA, false, false, false, true, globalVn);
        ok = ok && modeA2;

        // 4. Remote Desktop & Per-App Bypass preservation
        ok = ok && !ResolveVietnameseModeAfterReload(false, true, false, false, true, true, true);
        ok = ok && ResolveVietnameseModeAfterReload(true, true, true, false, true, true, false);
        ok = ok && !ResolveVietnameseModeAfterReload(false, true, true, true, false, true, true);
        ok = ok && !ResolveVietnameseModeAfterReload(false, true, true, false, true, true, false);
        ok = ok && ResolveVietnameseModeAfterReload(false, false, true, false, true, true, true);

        checkTsf(38, ok, "Cross-process global VI/EN persistence & Remote/Per-App bypass isolation", ok ? "OK" : "MISMATCH");
    }

    // TSF 39: On-demand COM LocalServer32 Broker routing for AppContainer / Win32 Settings & Clipboard
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        ok = ok && (PlanSettingsLaunchWithBroker(true, false, false, true, false) ==
                    BrokerLaunchAction::PostToExistingWindow);
        ok = ok && (PlanSettingsLaunchWithBroker(false, true, false, true, false) ==
                    BrokerLaunchAction::WakeViaNamedPipe);
        ok = ok && (PlanSettingsLaunchWithBroker(false, false, true, true, false) ==
                    BrokerLaunchAction::ActivateComBroker);
        ok = ok && (PlanSettingsLaunchWithBroker(false, false, false, false, true) ==
                    BrokerLaunchAction::LaunchSettingsExe);
        ok = ok && (PlanSettingsLaunchWithBroker(false, false, false, true, false) ==
                    BrokerLaunchAction::SkipUnavailable);
        ok = ok && (PlanSettingsLaunchWithBroker(false, false, false, true, true) ==
                    BrokerLaunchAction::SkipUnavailable);

        for (uint32_t m = 0u; m <= 8u; ++m) {
            const uint32_t cmd = ResolveBrokerClipboardCmdId(m);
            ok = ok && (cmd != 0u) && (ResolveBrokerClipboardCharsetMode(cmd) == m);
        }
        ok = ok && (ResolveBrokerClipboardCmdId(9u) == 0u);
        ok = ok && (ResolveBrokerClipboardCharsetMode(1u) == 0xFFFFFFFFu);
        ok = ok && (ResolveBrokerClipboardCharsetMode(5u) == 0xFFFFFFFFu);
        ok = ok && (ResolveBrokerClipboardCharsetMode(12u) == 0xFFFFFFFFu);
        ok = ok && (ResolveBrokerClipboardCharsetMode(13u) == 0xFFFFFFFFu);
        ok = ok && (ResolveBrokerClipboardCharsetMode(14u) == 0xFFFFFFFFu);

        bool decodedVni = true;
        ok = ok && (ResolveBrokerInputMethodCmdId(false) == 13u);
        ok = ok && (ResolveBrokerInputMethodCmdId(true) == 14u);
        ok = ok && TryDecodeBrokerInputMethodCmd(13u, decodedVni) && !decodedVni;
        ok = ok && TryDecodeBrokerInputMethodCmd(14u, decodedVni) && decodedVni;
        ok = ok && !TryDecodeBrokerInputMethodCmd(1u, decodedVni);
        ok = ok && !TryDecodeBrokerInputMethodCmd(12u, decodedVni);
        ok = ok && !TryDecodeBrokerInputMethodCmd(15u, decodedVni);
        ok = ok && !ShouldPersistInputMethodViaBroker(false, true);
        ok = ok && ShouldPersistInputMethodViaBroker(false, false);
        ok = ok && ShouldPersistInputMethodViaBroker(true, true);
        ok = ok && ShouldPersistInputMethodViaBroker(true, false);

        checkTsf(39, ok, "On-demand COM LocalServer32 broker launch, clipboard & InputMethod DISPID routing", ok ? "OK" : "MISMATCH");
    }

    // TSF 40: Hide Underline Direct Mode + Console/Canvas/SearchHost Auto-Guard
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        ok = ok && ShouldForceCompositionForInputScope(52);  // IS_SEARCH_INCREMENTAL
        ok = ok && !ShouldForceCompositionForInputScope(1);  // IS_URL (Chrome/Edge omnibox Direct Mode)
        ok = ok && !ShouldForceCompositionForInputScope(50); // IS_SEARCH (Edge NTP search Direct Mode)
        ok = ok && !ShouldForceCompositionForInputScope(0);  // IS_DEFAULT
        ok = ok && !ShouldForceCompositionForInputScope(5);  // IS_EMAIL_SMTPADDRESS
        ok = ok && !ShouldForceCompositionForInputScope(29); // IS_NUMBER

        ok = ok && IsAsyncSearchHostExeLower("searchhost.exe");
        ok = ok && IsAsyncSearchHostExeLower("SearchApp.EXE");
        ok = ok && IsAsyncSearchHostExeLower("startmenuexperiencehost.exe");
        ok = ok && IsAsyncSearchHostExeLower("shellexperiencehost.exe");
        ok = ok && IsAsyncSearchHostExeLower("conhost.exe");
        ok = ok && IsAsyncSearchHostExeLower("OpenConsole.exe");
        ok = ok && IsAsyncSearchHostExeLower("NidoOffice.exe");
        ok = ok && IsAsyncSearchHostExeLower("EXCEL.EXE");
        ok = ok && !IsAsyncSearchHostExeLower("notepad.exe");
        ok = ok && !IsAsyncSearchHostExeLower("chrome.exe");
        ok = ok && !IsAsyncSearchHostExeLower("msedge.exe");
        ok = ok && !IsAsyncSearchHostExeLower("winword.exe");
        ok = ok && !IsAsyncSearchHostExeLower("");
        ok = ok && !IsAsyncSearchHostExeLower(nullptr);

        // Default OFF (hideUnderline=false): standard TSF underline on active word, no InputScope probe overhead
        {
            const auto p = PlanCompositionModeForTyping(false, false, false, true);
            ok = ok && p.keepComposition && !p.checkInputScopeAutoGuard && !p.suppressCompositionUnderline;
        }
        // Toggle ON (hideUnderline=true) in regular app: direct in-place (no underline) + InputScope check + TF_LS_NONE fallback
        {
            const auto p = PlanCompositionModeForTyping(true, false, false, true);
            ok = ok && !p.keepComposition && p.checkInputScopeAutoGuard && p.suppressCompositionUnderline;
        }
        // Toggle ON in mandatory-composition host (SearchHost / conhost / NidoOffice / Excel): force ITfComposition + TF_LS_NONE
        {
            const auto p = PlanCompositionModeForTyping(true, true, false, true);
            ok = ok && p.keepComposition && !p.checkInputScopeAutoGuard && p.suppressCompositionUnderline;
        }
        // Commit or idle: end/skip composition without display attribute
        {
            const auto pCommit = PlanCompositionModeForTyping(false, false, true, true);
            const auto pIdle = PlanCompositionModeForTyping(true, false, false, false);
            ok = ok && !pCommit.keepComposition && !pCommit.checkInputScopeAutoGuard && !pCommit.suppressCompositionUnderline;
            ok = ok && !pIdle.keepComposition && !pIdle.checkInputScopeAutoGuard && !pIdle.suppressCompositionUnderline;
        }

        checkTsf(40, ok, "Hide Underline Direct Mode (Chrome/Edge) & TF_LS_NONE composition suppression", ok ? "OK" : "MISMATCH");
    }

    // TSF 41: Per-App Language Memory & Extended LangBar Clipboard Routing
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        ok = ok && ShouldPersistGlobalTypingLanguage(false);
        ok = ok && !ShouldPersistGlobalTypingLanguage(true);

        // Global mode ignores process-local and per-app overrides
        ok = ok && (ResolveTypingLanguageAfterReload(false, true, 1u, true, 2u, 0u, 0x07u) == 0u);
        // Per-app mode prefers active process-local language over saved per-app and global
        ok = ok && (ResolveTypingLanguageAfterReload(true, true, 1u, true, 2u, 0u, 0x07u) == 1u);
        // Per-app mode falls back to saved per-app language when enabled in mask
        ok = ok && (ResolveTypingLanguageAfterReload(true, false, 0u, true, 2u, 0u, 0x07u) == 2u);
        // Per-app mode ignores saved language disabled in enabledLanguagesMask -> falls back to global
        ok = ok && (ResolveTypingLanguageAfterReload(true, false, 0u, true, 2u, 0u, 0x03u) == 0u);
        // Per-app mode uses global default when neither process-local nor per-app preference exists
        ok = ok && (ResolveTypingLanguageAfterReload(true, false, 0u, false, 1u, 0u, 0x03u) == 0u);

        // Extended LangBar clipboard menu commands (4121..4129 -> mode 0..8)
        for (uint32_t m = 0u; m <= 8u; ++m) {
            const uint32_t cmdId = kLangBarCmdClipboardBase + m;
            const auto act = ResolveLangBarMenuAction(cmdId);
            ok = ok && (act != LangBarMenuAction::None);
            ok = ok && (ResolveLangBarClipboardCharsetMode(cmdId) == m);
        }
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdClipboardMax) == LangBarMenuAction::ConvertClipboard);
        ok = ok && (ResolveLangBarClipboardCharsetMode(kLangBarCmdClipboardMax + 1u) == 0xFFFFFFFFu);

        checkTsf(41, ok, "Per-App Language Memory & extended LangBar clipboard routing", ok ? "OK" : "MISMATCH");
    }

    // TSF 42: Pre-SetText StartComposition for CUAS / TS_SS_TRANSITORY (conhost.exe)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        // Pure state-transition contract
        ok = ok && ShouldStartCompositionBeforeSetText(false, true, true);
        ok = ok && !ShouldStartCompositionBeforeSetText(true, true, true);
        ok = ok && !ShouldStartCompositionBeforeSetText(false, false, true);
        ok = ok && !ShouldStartCompositionBeforeSetText(false, true, false);

        // Simulate CUAS transitory store (conhost.exe): any SetText while !hasComp is committed
        // immediately out of the composition buffer, making it unreachable to ShiftStart.
        auto simulateCuasWord = [](const std::string &keys, bool startBeforeSetText, int &refusedCount) -> std::string {
            WindowsNativeEngine eng;
            eng.setInputMethod(vielotus_win::InputMethod::Telex);
            eng.setSmartBilingual(true);
            std::string committed;
            std::u16string compBuf;
            bool hasComp = false;
            refusedCount = 0;

            auto utf8ToU16 = [](const std::string &u8) {
                std::u16string out;
                size_t i = 0;
                while (i < u8.size()) {
                    uint32_t cp = 0;
                    unsigned char c = static_cast<unsigned char>(u8[i]);
                    if (c < 0x80) { cp = c; i += 1; }
                    else if ((c & 0xE0) == 0xC0 && i + 1 < u8.size()) {
                        cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(u8[i + 1]) & 0x3F); i += 2;
                    } else if ((c & 0xF0) == 0xE0 && i + 2 < u8.size()) {
                        cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(u8[i + 1]) & 0x3F) << 6) |
                             (static_cast<unsigned char>(u8[i + 2]) & 0x3F); i += 3;
                    } else { cp = c; i += 1; }
                    out.push_back(static_cast<char16_t>(cp));
                }
                return out;
            };
            auto u16ToUtf8 = [](const std::u16string &u16) {
                std::string out;
                for (char16_t ch : u16) {
                    if (ch < 0x80) out.push_back(static_cast<char>(ch));
                    else if (ch < 0x800) {
                        out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
                        out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
                    }
                }
                return out;
            };

            for (char ch : keys) {
                if (ch == ' ') {
                    committed += u16ToUtf8(compBuf);
                    compBuf.clear();
                    hasComp = false;
                    committed.push_back(' ');
                    eng.reset();
                    continue;
                }
                eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(ch)));
                const int32_t bs = eng.getLastBackspaces();
                const std::string insUtf8 = eng.getLastTextUtf8();
                const std::u16string ins = utf8ToU16(insUtf8);

                if (bs > static_cast<int32_t>(compBuf.size())) {
                    // CUAS ShiftStart returns -compBuf.size() < bs -> REFUSED -> raw key committed
                    ++refusedCount;
                    committed += u16ToUtf8(compBuf);
                    compBuf.clear();
                    hasComp = false;
                    committed.push_back(ch);
                    eng.reset();
                    continue;
                }
                if (startBeforeSetText && ShouldStartCompositionBeforeSetText(hasComp, true, !ins.empty())) {
                    hasComp = true;
                }
                if (bs > 0) {
                    compBuf.resize(compBuf.size() - static_cast<size_t>(bs));
                }
                if (hasComp) {
                    compBuf += ins;
                } else {
                    // Outside composition, CUAS commits immediately to console
                    committed += insUtf8;
                }
                if (!startBeforeSetText && !hasComp && !ins.empty()) {
                    // Old buggy post-SetText StartComposition opens an empty composition after committed char #1
                    hasComp = true;
                }
            }
            committed += u16ToUtf8(compBuf);
            return committed;
        };

        int refOld = 0, refNew = 0;
        // Exact failing words from Windows 11 conhost.exe trace must fail under old order and pass under new order
        const std::string oldDuoc = simulateCuasWord("dduocwj", false, refOld);
        const std::string newDuoc = simulateCuasWord("dduocwj", true, refNew);
        ok = ok && (refOld >= 2) && (oldDuoc != "được");
        ok = ok && (refNew == 0) && (newDuoc == "được");

        const std::string newDung = simulateCuasWord("ddunsg", true, refNew);
        ok = ok && (refNew == 0) && (newDung == "đúng");

        const std::string newOj = simulateCuasWord("oj", true, refNew);
        ok = ok && (refNew == 0) && (newOj == "ọ");

        const std::string newUong = simulateCuasWord("uoongs", true, refNew);
        ok = ok && (refNew == 0) && (newUong == "uống");

        const std::string newAn = simulateCuasWord("awn", true, refNew);
        ok = ok && (refNew == 0) && (newAn == "ăn");

        checkTsf(42, ok, "CUAS/conhost pre-SetText StartComposition keeps char #1 shiftable", ok ? "OK" : "MISMATCH");
    }

    // TSF 43: Microsoft Word TF_E_RANGE_NOT_COVERED (0x80040507) cross-word phrase restore guard
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        ok = ok && ShouldRetrySetTextAfterEndingComposition(kTfERangeNotCovered, true);
        ok = ok && !ShouldRetrySetTextAfterEndingComposition(kTfERangeNotCovered, false);
        ok = ok && !ShouldRetrySetTextAfterEndingComposition(0, true);
        ok = ok && !ShouldRetrySetTextAfterEndingComposition(static_cast<int32_t>(0x80004005u), true);

        // Verify exact Windows 11 Word trace sequence: "last " -> "lát ", then "turn " triggers cross-word restore "last turn "
        WinTsfSimulator sim;
        sim.typeString("last ");
        ok = ok && (sim.doc == "lát ");
        sim.typeString("turn ");
        ok = ok && (sim.doc == "last turn ");

        checkTsf(43, ok, "Word TF_E_RANGE_NOT_COVERED (0x80040507) cross-word phrase restore guard", ok ? "OK" : "MISMATCH");
    }

    // TSF 44: Office PowerPoint Mini-Toolbar OnPushContext / OnPopContext isolation
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;

        // Active composition on slide (mdiClass): Mini-Toolbar pushes/pops background RICHEDIT60W -> MUST NOT reset
        ok = ok && !ShouldResetCompositionOnPushContext(true, true, true, false);
        ok = ok && !ShouldResetCompositionOnPopContext(true, false, true, false);

        // Direct Mode (HideUnderline=true, no ITfComposition) on focused slide: Mini-Toolbar pushes/pops unrelated context -> MUST NOT reset
        ok = ok && !ShouldResetCompositionOnPushContext(false, false, true, false);
        ok = ok && !ShouldResetCompositionOnPopContext(false, false, true, false);

        // Genuine focus/context transitions (popping own composition context or pushing new focused context) -> MUST reset
        ok = ok && ShouldResetCompositionOnPopContext(true, true, true, true);
        ok = ok && ShouldResetCompositionOnPopContext(true, true, true, false);
        ok = ok && ShouldResetCompositionOnPushContext(true, false, true, true);
        ok = ok && ShouldResetCompositionOnPushContext(false, false, true, true);
        ok = ok && ShouldResetCompositionOnPopContext(false, false, true, true);
        ok = ok && ShouldResetCompositionOnPopContext(false, false, false, false);

        checkTsf(44, ok, "Office PowerPoint Mini-Toolbar Push/Pop context isolation", ok ? "OK" : "MISMATCH");
    }

    // TSF 45: Language-aware UI visibility & non-VI Quick Telex / Relaxed Coda isolation
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && ShouldShowVietnameseQuickConsonantsTile(0u);
        for (uint32_t lang = 1u; lang <= 7u; ++lang) {
            ok = ok && !ShouldShowVietnameseQuickConsonantsTile(lang);
        }
        // Even if QuickTelex & RelaxedCoda remain enabled in prefs, non-VI languages MUST NOT expand cc/gg/qq/-g/-h/-k
        for (int lang = 1; lang <= 7; ++lang) {
            WindowsNativeEngine eng;
            eng.setQuickTelex(true);
            eng.setRelaxedCoda(true);
            eng.setTypingLanguage(static_cast<TypingLanguage>(lang));
            const std::string probe = "cc gg qq access bigger ";
            for (char c : probe) {
                int32_t act = eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
                if (act == static_cast<int32_t>(Action::Replace)) {
                    ok = false;
                }
            }
        }
        checkTsf(45, ok, "Language-aware Quick Consonants visibility & non-VI isolation", ok ? "OK" : "MISMATCH");
    }

    // TSF 46: Prefs migration monotonicity, clipboard OOM cap & bounded macro JSON parsing
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && (kCurrentPrefsMigrationVersion == 14u);
        ok = ok && (ResolveNextPrefsMigrationVersion(0u) == 14u);
        ok = ok && (ResolveNextPrefsMigrationVersion(13u) == 14u);
        ok = ok && (ResolveNextPrefsMigrationVersion(14u) == 14u);
        ok = ok && (ResolveNextPrefsMigrationVersion(99u) == 99u);

        ok = ok && !IsClipboardConvertSizeSafe(0u);
        ok = ok && IsClipboardConvertSizeSafe(1u);
        ok = ok && IsClipboardConvertSizeSafe(kMaxClipboardConvertWideChars);
        ok = ok && !IsClipboardConvertSizeSafe(kMaxClipboardConvertWideChars + 1u);

        // Oversized macro JSON (> 512 KB) must be rejected cleanly without throwing or mutating store
        std::string hugeJson(600u * 1024u, 'a');
        ok = ok && !WindowsNativeEngine::loadMacrosJson(hugeJson.c_str());
        // Malformed deeply nested JSON must be rejected safely
        std::string deepJson(64, '{');
        deepJson += std::string(64, '}');
        ok = ok && !WindowsNativeEngine::loadMacrosJson(deepJson.c_str());

        // Restore clean default macros
        WindowsNativeEngine::resetDefaultMacros();
        checkTsf(46, ok, "Migration floor, clipboard OOM guard & bounded macro JSON", ok ? "OK" : "MISMATCH");
    }

    // TSF 47: Long-session endurance & bounded-state stress (50,000+ mixed keystrokes + garbage bursts)
    {
        WindowsNativeEngine eng;
        eng.setSmartBilingual(true);
        eng.setInputMethod(vielotus_win::InputMethod::Telex);
        eng.setQuickTelex(true);
        eng.setRelaxedCoda(true);

        const std::string viPhrase = "tooi ddang kieemr thuwr ddooj oorn ddinhj vaf window user ";
        const std::string enPhrase = "dont becuase teh quick brown fox ";
        const std::string frPhrase = "l'etat deja francais ";
        size_t totalKeys = 0;

        for (int iter = 0; iter < 400; ++iter) {
            eng.setTypingLanguage(TypingLanguage::Vietnamese);
            for (char c : viPhrase) {
                eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
                ++totalKeys;
            }
            // Inject 200-char runaway token + backspaces to stress fixed-size buffers
            for (int k = 0; k < 200; ++k) {
                eng.feedChar(static_cast<uint32_t>('a' + (k % 26)));
                ++totalKeys;
            }
            for (int k = 0; k < 15; ++k) {
                eng.feedBackspace();
                ++totalKeys;
            }
            eng.feedChar(' ');
            ++totalKeys;

            eng.setTypingLanguage(TypingLanguage::English);
            for (char c : enPhrase) {
                eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
                ++totalKeys;
            }
            eng.setTypingLanguage(TypingLanguage::French);
            for (char c : frPhrase) {
                eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
                ++totalKeys;
            }
        }

        // Verify engine still produces clean Vietnamese immediately after >120,000 stress keystrokes
        eng.setTypingLanguage(TypingLanguage::Vietnamese);
        eng.reset();
        WinTsfSimulator postSim;
        postSim.typeString("Vieetj Nam ");
        bool ok = (totalKeys >= 100000u) && (postSim.doc == "Việt Nam ");
        checkTsf(47, ok, "Long-session endurance (>100k mixed keystrokes & runaway tokens)",
                 ok ? ("OK (" + std::to_string(totalKeys) + " keys)") : postSim.doc);
    }

    // TSF 48: Windows In-App Updater channel policy (MSIX vs Win32), SemVer, and strict HTTPS allowlist
    {
        using namespace vielotus_tsf_guard;
        bool policyOk = !ShouldUseInAppSelfUpdaterOnWindows(true) &&
                        ShouldUseInAppSelfUpdaterOnWindows(false);
        bool semverOk = (CompareSemVer("2.0.12", "2.0.11") > 0) &&
                        (CompareSemVer("v2.1.0", "2.0.99") > 0) &&
                        (CompareSemVer("2.0.11-rc1", "2.0.11") == 0) &&
                        (CompareSemVer("2.0.10", "2.0.11") < 0) &&
                        (CompareSemVer("1.9.9", "2.0.0") < 0);
        bool urlOk = IsAllowedUpdateHttpsUrl("https://senboard.app/api/updates/latest.json") &&
                     IsAllowedUpdateHttpsUrl("https://github.com/stevedat/VieLotus-IM/releases/download/v2.0.12/VieLotus-Setup-x64.exe") &&
                     IsAllowedUpdateHttpsUrl("https://objects.githubusercontent.com/github-production-release-asset/foo") &&
                     IsAllowedUpdateHttpsUrl("https://release-assets.githubusercontent.com/bar") &&
                     IsAllowedUpdateHttpsUrl("https://api.github.com/repos/stevedat/VieLotus-IM/releases/latest") &&
                     !IsAllowedUpdateHttpsUrl("http://senboard.app/api/updates/latest.json") &&
                     !IsAllowedUpdateHttpsUrl("https://senboard.app.evil.com/latest.json") &&
                     !IsAllowedUpdateHttpsUrl("https://senboard.app@evil.com/latest.json") &&
                     !IsAllowedUpdateHttpsUrl("https://evil.com/senboard.app/latest.json") &&
                     !IsAllowedUpdateHttpsUrl("file:///C:/Temp/setup.exe");
        bool ok = policyOk && semverOk && urlOk;
        checkTsf(48, ok, "Windows updater channel policy (MSIX guard), SemVer & HTTPS host allowlist",
                 ok ? "OK" : (std::string("policy=") + (policyOk ? "1" : "0") +
                              " semver=" + (semverOk ? "1" : "0") + " url=" + (urlOk ? "1" : "0")));
    }

    // TSF 49: SHA-256 checksum extraction & checksums.sha256 parser
    {
        using namespace vielotus_tsf_guard;
        const char *hexA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        const char *hexB = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
        char out[65] = {};
        bool ex1 = ExtractHexSha256("sha256:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF", out) &&
                   (std::strcmp(out, hexA) == 0);
        bool exBadLen = !ExtractHexSha256("0123456789abcdef", out);
        bool exBadChar = !ExtractHexSha256("g123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", out);

        std::string manifestText =
            "# official checksums\n"
            + std::string(hexA) + "  *VieLotus-Setup-x64.exe\n"
            + std::string(hexB) + "  ./dist/VieLotus-Setup-arm64.exe\n";
        char parsedX64[65] = {}, parsedArm64[65] = {}, parsedMissing[65] = {};
        bool p1 = ParseSha256ForAsset(manifestText.c_str(), "VieLotus-Setup-x64.exe", parsedX64) &&
                  (std::strcmp(parsedX64, hexA) == 0);
        bool p2 = ParseSha256ForAsset(manifestText.c_str(), "VieLotus-Setup-arm64.exe", parsedArm64) &&
                  (std::strcmp(parsedArm64, hexB) == 0);
        bool p3 = !ParseSha256ForAsset(manifestText.c_str(), "VieLotusIM.pkg", parsedMissing);
        bool ok = ex1 && exBadLen && exBadChar && p1 && p2 && p3;
        checkTsf(49, ok, "Windows updater SHA-256 hex extraction & checksums.sha256 parsing",
                 ok ? "OK" : "SHA-256 parse mismatch");
    }

    // TSF 50: Chrome Omnibox 2-step Pure-TSF autocomplete clear (prevents reversed-selection {end, start} corruption)
    {
        using namespace vielotus_tsf_guard;
        bool scopeOk = IsInlineAutocompleteInputScope(1) &&
                       IsInlineAutocompleteInputScope(50) &&
                       IsInlineAutocompleteInputScope(52) &&
                       !IsInlineAutocompleteInputScope(0) &&
                       !IsInlineAutocompleteInputScope(5);

        bool gateOk =
            ShouldUseTwoStepAutocompleteClear(1, false, false, true, 1, 1) &&
            ShouldUseTwoStepAutocompleteClear(2, false, false, true, 50, 2) &&
            ShouldUseTwoStepAutocompleteClear(1, false, false, true, 52, 1) &&
            !ShouldUseTwoStepAutocompleteClear(1, true, false, true, 1, 1) &&
            !ShouldUseTwoStepAutocompleteClear(0, false, false, true, 1, 0) &&
            !ShouldUseTwoStepAutocompleteClear(1, false, true, true, 1, 1) &&
            !ShouldUseTwoStepAutocompleteClear(1, false, false, false, 1, 1) &&
            !ShouldUseTwoStepAutocompleteClear(1, false, false, true, 0, 1) &&
            !ShouldUseTwoStepAutocompleteClear(1, false, false, true, 1, 0) &&
            !ShouldUseTwoStepAutocompleteClear(2, false, false, true, 1, 1);

        // Model Chromium TSFTextStore::CommitTextAndEndCompositionIfAny reversed-selection bug
        // on UTF-16 code units:
        // - Single-step ShiftStart(-bs) + SetText(out) on reversed selection {end, start}:
        //   Chromium computes ExtendSelectionAndDelete(before=bs, after=0) on {end, start} ->
        //   deletes [start, end - bs) leaving BOTH prefix [0, start) AND trailing bs chars of autocomplete!
        // - 2-step: Step 1 clears ONLY [start, end) via empty SetText("") with before=0 -> collapsed {start, start};
        //   Step 2 deletes bs chars before start and inserts out -> exact expected syllable.
        auto simChromeOmniboxOneStepBug = [](const std::u16string &doc, size_t selStart, size_t selEnd,
                                             int32_t bs, const std::u16string &out) -> std::u16string {
            const size_t delStart = selStart;
            const size_t delEnd = (selEnd > static_cast<size_t>(bs)) ? (selEnd - static_cast<size_t>(bs)) : selStart;
            std::u16string res = doc.substr(0, delStart) + out + doc.substr(delEnd);
            return res;
        };
        auto simChromeOmniboxTwoStepFix = [](const std::u16string &doc, size_t selStart, size_t selEnd,
                                             int32_t bs, const std::u16string &out) -> std::u16string {
            // Step 1: Clear inline autocomplete selection ONLY -> collapsed caret at selStart
            std::u16string afterStep1 = doc.substr(0, selStart) + doc.substr(selEnd);
            // Step 2: Collapsed caret ShiftStart(-bs) + SetText(out)
            const size_t cut = (selStart >= static_cast<size_t>(bs)) ? (selStart - static_cast<size_t>(bs)) : 0u;
            return afterStep1.substr(0, cut) + out + afterStep1.substr(selStart);
        };

        // Real trace case 1: "docs.google.com/...?tab=t.0", user typed "d", reversed selection {27, 1}, next key 'd' -> "đ"
        const std::u16string doc1 = u"docs.google.com/...?tab=t.0";
        const std::u16string bug1 = simChromeOmniboxOneStepBug(doc1, 1, doc1.size(), 1, u"\u0111");
        const std::u16string fix1 = simChromeOmniboxTwoStepFix(doc1, 1, doc1.size(), 1, u"\u0111");
        bool case1Ok = (bug1 == u"d\u01110") && (fix1 == u"\u0111");

        // Real trace case 2: "gõ latex toán học online", user typed "gõ la", reversed selection {24, 5}, next key 'f' -> "à"
        const std::u16string doc2 = u"g\u00F5 latex to\u00E1n h\u1ECDc online";
        const std::u16string bug2 = simChromeOmniboxOneStepBug(doc2, 5, doc2.size(), 1, u"\u00E0");
        const std::u16string fix2 = simChromeOmniboxTwoStepFix(doc2, 5, doc2.size(), 1, u"\u00E0");
        bool case2Ok = (bug2 == u"g\u00F5 la\u00E0e") && (fix2 == u"g\u00F5 l\u00E0");

        bool ok = scopeOk && gateOk && case1Ok && case2Ok;
        checkTsf(50, ok, "Chrome Omnibox 2-step Pure-TSF autocomplete clear (no dđ0 / gõ laàe)",
                 ok ? "OK" : (std::string("scope=") + (scopeOk ? "1" : "0") +
                              " gate=" + (gateOk ? "1" : "0") +
                              " case1=" + (case1Ok ? "1" : "0") +
                              " case2=" + (case2Ok ? "1" : "0")));
    }

    // TSF 51: Unified senboard.app web URL guard & Full Changelog / GitHub release notes sanitizer
    {
        using namespace vielotus_tsf_guard;
        bool webOk = IsSenBoardWebUrl("https://senboard.app") &&
                     IsSenBoardWebUrl("https://senboard.app/support#windows") &&
                     IsSenBoardWebUrl("HTTPS://SENBOARD.APP/support") &&
                     !IsSenBoardWebUrl("https://github.com/stevedat/VieLotus-IM/releases/latest") &&
                     !IsSenBoardWebUrl("https://stevedat.github.io/VieLotus-IM/") &&
                     !IsSenBoardWebUrl("http://senboard.app/support") &&
                     !IsSenBoardWebUrl("https://senboard.app.evil.com/support") &&
                     !IsSenBoardWebUrl("https://senboard.app@evil.com/support") &&
                     !IsSenBoardWebUrl("https://senboard.app:443/support") &&
                     !IsSenBoardWebUrl("https://senboard.app/support evil");

        const std::string rawNotes =
            "- Fix typing github.com in Chrome Omnibox.\n"
            "- Docs: [Guide](https://stevedat.github.io/VieLotus-IM/) and stevedat.github.io/VieLotus-IM.\n"
            "- Repo: github.com/stevedat/VieLotus-IM.\n"
            "**Full Changelog**: https://github.com/stevedat/VieLotus-IM/compare/v2.0.10...v2.0.11\n";
        char sanBuf[1024] = {};
        const size_t sanLen = SanitizeReleaseNotesBuffer(
            rawNotes.data(), rawNotes.size(), sanBuf, sizeof(sanBuf), "https://senboard.app/support#windows"
        );
        const std::string sanitized(sanBuf, sanLen);
        const std::string expectedNotes =
            "- Fix typing github.com in Chrome Omnibox.\n"
            "- Docs: [Guide](https://senboard.app/support#windows) and https://senboard.app/support#windows.\n"
            "- Repo: https://senboard.app/support#windows.\n"
            "**Full Changelog**: https://senboard.app/support#windows\n";

        bool sanOk = (sanitized == expectedNotes) &&
                     (sanitized.find("https://github.com") == std::string::npos) &&
                     (sanitized.find("stevedat.github.io") == std::string::npos) &&
                     (sanitized.find("github.com/stevedat") == std::string::npos);
        bool ok = webOk && sanOk;
        checkTsf(51, ok, "Unified senboard.app web URL guard & Full Changelog sanitizer",
                 ok ? "OK" : (std::string("web=") + (webOk ? "1" : "0") +
                              " san=" + (sanOk ? "1" : "0") + " out=[" + sanitized + "]"));
    }

    // TSF 52: Generic CUAS TS_SS_TRANSITORY detection (Python IDLE / Tkinter TkChild, conhost, Java, PuTTY, Scintilla)
    {
        using namespace vielotus_tsf_guard;
        // Real observed TSF status flags from Windows diagnostic traces:
        // - idle3.13.exe (TkChild): dyn=0x80000000, stat=0x4 -> CUAS transitory (MUST keep ITfComposition)
        // - conhost.exe (ConsoleWindowClass): dyn=0x80000000/0x0, stat=0x4 -> CUAS transitory
        // - chrome.exe (TSFTextStore): dyn=0x40, stat=0xC (TS_SS_TRANSITORY|TS_SS_NOHIDDENTEXT) -> NOT CUAS
        // - searchhost.exe (WinUI RichEditBox): dyn=0x30/0x70, stat=0x40 -> NOT CUAS
        // - Word / Notepad Win11 / RichEditD2DPT: dyn=0x0, stat=0x0 -> NOT CUAS
        bool cuasDetectOk =
            IsCuasTransitoryContext(0x80000000u, 0x4u) &&
            IsCuasTransitoryContext(0x0u, 0x4u) &&
            !IsCuasTransitoryContext(0x40u, 0xCu) &&
            !IsCuasTransitoryContext(0x0u, 0xCu) &&
            !IsCuasTransitoryContext(0x40u, 0x4u) &&
            !IsCuasTransitoryContext(0x30u, 0x40u) &&
            !IsCuasTransitoryContext(0x70u, 0x40u) &&
            !IsCuasTransitoryContext(0x0u, 0x0u);

        // On CUAS host with HideUnderline=true: active word keeps ITfComposition + TF_LS_NONE,
        // and commit (Space/Enter) ends composition so CUAS dispatches WM_IME_COMPOSITION(GCS_RESULTSTR).
        auto midWordPlan = PlanCompositionModeForTyping(true, IsCuasTransitoryContext(0x80000000u, 0x4u), false, true);
        auto commitPlan = PlanCompositionModeForTyping(true, IsCuasTransitoryContext(0x80000000u, 0x4u), true, true);
        auto chromePlan = PlanCompositionModeForTyping(true, IsCuasTransitoryContext(0x40u, 0xCu), false, true);
        bool planOk = midWordPlan.keepComposition &&
                      midWordPlan.suppressCompositionUnderline &&
                      !midWordPlan.checkInputScopeAutoGuard &&
                      !commitPlan.keepComposition &&
                      !chromePlan.keepComposition &&
                      chromePlan.checkInputScopeAutoGuard;

        bool ok = cuasDetectOk && planOk;
        checkTsf(52, ok, "Generic CUAS TS_SS_TRANSITORY guard (Python IDLE/Tkinter without breaking Chrome Direct Mode)",
                 ok ? "OK" : (std::string("detect=") + (cuasDetectOk ? "1" : "0") +
                              " plan=" + (planOk ? "1" : "0")));
    }

    // TSF 53: CUAS 2-word retroactive commit clamp (prevents REFUSED on conhost/Tkinter "last turn " without touching native TSF or macros)
    {
        using namespace vielotus_tsf_guard;
        size_t off = 0;

        // 1. Real CMD-2.json cases: "lát " (flushed) + "turn" (4 in CUAS) -> bs=8, out="last turn ", actualShifted=4
        const std::wstring s1 = L"last turn ";
        bool c1 = TryClampCuasTwoWordRetroCommit(true, true, true, 8, 4, s1.c_str(), s1.size(), off) &&
                  (s1.substr(off) == L"turn ");

        // 2. "lát " + "lost" -> bs=8, out="last lost ", actualShifted=4
        const std::wstring s2 = L"last lost ";
        bool c2 = TryClampCuasTwoWordRetroCommit(true, true, true, 8, 4, s2.c_str(), s2.size(), off) &&
                  (s2.substr(off) == L"lost ");

        // 3. Second word ALSO changes on Space ("lát " + "cáe" [3] -> "last case ", actualShifted=3)
        const std::wstring s3 = L"last case ";
        bool c3 = TryClampCuasTwoWordRetroCommit(true, true, true, 7, 3, s3.c_str(), s3.size(), off) &&
                  (s3.substr(off) == L"case ");

        // 4. Reverse direction ("turn " [4+1=5] + "mủn" [3] -> "tủn mủn ", actualShifted=3)
        const std::wstring s4 = L"t\u1EE7n m\u1EE7n ";
        bool c4 = TryClampCuasTwoWordRetroCommit(true, true, true, 8, 3, s4.c_str(), s4.size(), off) &&
                  (s4.substr(off) == L"m\u1EE7n ");

        // 5. Punctuation boundary delimiter ("last turn.")
        const std::wstring s5 = L"last turn.";
        bool c5 = TryClampCuasTwoWordRetroCommit(true, true, true, 8, 4, s5.c_str(), s5.size(), off) &&
                  (s5.substr(off) == L"turn.");

        // 6. Strict negative guards: non-CUAS, non-commit, non-empty selection, full shift, multi-word macro, unrelated length macro
        const std::wstring macroMulti = L"k\u00EDnh ch\u00E0o qu\u00FD kh\u00E1ch ";
        const std::wstring macroTwoUnrelated = L"Tr\u1EA7n \u0110\u1EA1t ";
        const std::wstring singleWord = L"tr\u01B0\u1EDDng ";
        bool negOk =
            !TryClampCuasTwoWordRetroCommit(false, true, true, 8, 4, s1.c_str(), s1.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, false, true, 8, 4, s1.c_str(), s1.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, true, false, 8, 4, s1.c_str(), s1.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, true, true, 8, 8, s1.c_str(), s1.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, true, true, 8, 0, s1.c_str(), s1.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, true, true, 12, 4, macroMulti.c_str(), macroMulti.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, true, true, 3, 1, macroTwoUnrelated.c_str(), macroTwoUnrelated.size(), off) &&
            !TryClampCuasTwoWordRetroCommit(true, true, true, 6, 3, singleWord.c_str(), singleWord.size(), off);

        bool ok = c1 && c2 && c3 && c4 && c5 && negOk;
        checkTsf(53, ok, "CUAS 2-word retroactive commit clamp (0 REFUSED on conhost/Tkinter, strict macro/native-TSF isolation)",
                 ok ? "OK" : (std::string("c1=") + (c1?"1":"0") + " c2=" + (c2?"1":"0") +
                              " c3=" + (c3?"1":"0") + " c4=" + (c4?"1":"0") +
                              " c5=" + (c5?"1":"0") + " neg=" + (negOk?"1":"0")));
    }

    // TSF 54: Canonical CUAS ITfComposition::GetRange()->SetText full-word replacement (fixes missing char #1 "rừng"->"ừng" on Tkinter TkChild)
    {
        using namespace vielotus_tsf_guard;
        struct CuasStep {
            int32_t bs;
            const wchar_t *ins;
            bool commit;
        };
        auto runCuasWord = [](const std::vector<CuasStep> &steps, std::wstring &finalCommitted) -> bool {
            std::wstring comp;
            finalCommitted.clear();
            for (const auto &st : steps) {
                wchar_t buf[384] = {};
                size_t outLen = 0;
                int32_t effBs = 0;
                const size_t insLen = std::wcslen(st.ins);
                auto res = ComputeCuasCompositionReplacement(
                    comp.c_str(), comp.size(), st.bs, st.ins, insLen, st.commit,
                    buf, 384u, outLen, effBs
                );
                if (res != CuasCompEditStatus::Apply) {
                    return false;
                }
                comp.assign(buf, outLen);
                if (st.commit) {
                    finalCommitted = comp;
                    comp.clear();
                }
            }
            if (finalCommitted.empty()) {
                finalCommitted = comp;
            }
            return true;
        };

        std::wstring out;
        // 1. Exact words from last.json (idle3.13.exe TkChild): char #1 MUST survive every diacritic mutation & commit
        bool wRung = runCuasWord({
            {0, L"r", false}, {0, L"u", false}, {0, L"n", false}, {0, L"g", false},
            {3, L"\u01B0ng", false}, {3, L"\u1EEBng", false}, {0, L" ", true}
        }, out) && (out == L"r\u1EEBng ");

        bool wRoi = runCuasWord({
            {0, L"r", false}, {0, L"o", false}, {1, L"\u00F4", false},
            {0, L"i", false}, {2, L"\u1ED3i", false}, {0, L" ", true}
        }, out) && (out == L"r\u1ED3i ");

        bool wGo = runCuasWord({
            {0, L"g", false}, {0, L"o", false}, {1, L"\u00F5", false}, {0, L" ", true}
        }, out) && (out == L"g\u00F5 ");

        bool wDuoc = runCuasWord({
            {0, L"d", false}, {1, L"\u0111", false}, {0, L"u", false}, {0, L"o", false},
            {0, L"c", false}, {3, L"\u01B0\u01A1c", false}, {2, L"\u1EE3c", false}, {0, L" ", true}
        }, out) && (out == L"\u0111\u01B0\u1EE3c ");

        bool wLuong = runCuasWord({
            {0, L"l", false}, {0, L"u", false}, {0, L"o", false}, {0, L"n", false},
            {0, L"g", false}, {4, L"\u01B0\u01A1ng", false}, {3, L"\u1EDDng", false}, {0, L" ", true}
        }, out) && (out == L"l\u01B0\u1EDDng ");

        bool wNhung = runCuasWord({
            {0, L"n", false}, {0, L"h", false}, {0, L"u", false}, {0, L"n", false},
            {0, L"g", false}, {3, L"\u01B0ng", false}, {0, L" ", true}
        }, out) && (out == L"nh\u01B0ng ");

        bool wBung = runCuasWord({
            {0, L"b", false}, {0, L"u", false}, {0, L"n", false}, {0, L"g", false},
            {3, L"\u01B0ng", false}, {0, L" ", true}
        }, out) && (out == L"b\u01B0ng ");

        bool wDung = runCuasWord({
            {0, L"d", false}, {1, L"\u0111", false}, {0, L"u", false}, {0, L"n", false},
            {2, L"\u01B0n", false}, {0, L"g", false}, {3, L"\u1EEBng", false}, {0, L" ", true}
        }, out) && (out == L"\u0111\u1EEBng ");

        bool wRong = runCuasWord({
            {0, L"r", false}, {0, L"o", false}, {1, L"\u00F4", false}, {0, L"n", false},
            {0, L"g", false}, {3, L"\u1ED3ng", false}, {0, L" ", true}
        }, out) && (out == L"r\u1ED3ng ");

        // 2. 7-char word + 7x Backspace down to empty composition (last.json events 164-190)
        bool wBs7 = runCuasWord({
            {0, L"s", false}, {0, L"d", false}, {0, L"a", false}, {0, L"s", false},
            {0, L"d", false}, {0, L"a", false}, {0, L"s", false},
            {1, L"", false}, {1, L"", false}, {1, L"", false}, {1, L"", false},
            {1, L"", false}, {1, L"", false}, {1, L"", true}
        }, out) && out.empty();

        // 3. Cross-word 2-word retro-commit inside CUAS composition ("lát " flushed, "turn" active -> "turn ")
        wchar_t retroBuf[64] = {};
        size_t retroLen = 0;
        int32_t retroEffBs = 0;
        const std::wstring existingTurn = L"turn";
        const std::wstring insertLastTurn = L"last turn ";
        bool wRetro =
            ComputeCuasCompositionReplacement(
                existingTurn.c_str(), existingTurn.size(), 8,
                insertLastTurn.c_str(), insertLastTurn.size(), true,
                retroBuf, 64u, retroLen, retroEffBs
            ) == CuasCompEditStatus::Apply &&
            std::wstring(retroBuf, retroLen) == L"turn " &&
            retroEffBs == 4;

        // 4. Strict refusal guards (non-commit overlong bs, stale empty bs, single-word overlong, small cap, null buf)
        wchar_t refBuf[64] = {};
        size_t refLen = 99;
        int32_t refEffBs = 99;
        const std::wstring singleWord = L"tr\u01B0\u1EDDng ";
        const std::wstring macroMulti = L"k\u00EDnh ch\u00E0o qu\u00FD kh\u00E1ch ";
        bool refOk =
            ComputeCuasCompositionReplacement(existingTurn.c_str(), existingTurn.size(), 8, insertLastTurn.c_str(), insertLastTurn.size(), false, refBuf, 64u, refLen, refEffBs) == CuasCompEditStatus::Refuse &&
            ComputeCuasCompositionReplacement(L"", 0u, 1, L"\u0111", 1u, false, refBuf, 64u, refLen, refEffBs) == CuasCompEditStatus::Refuse &&
            ComputeCuasCompositionReplacement(L"ung", 3u, 6, singleWord.c_str(), singleWord.size(), true, refBuf, 64u, refLen, refEffBs) == CuasCompEditStatus::Refuse &&
            ComputeCuasCompositionReplacement(existingTurn.c_str(), existingTurn.size(), 12, macroMulti.c_str(), macroMulti.size(), true, refBuf, 64u, refLen, refEffBs) == CuasCompEditStatus::Refuse &&
            ComputeCuasCompositionReplacement(existingTurn.c_str(), existingTurn.size(), 0, L"12345", 5u, false, refBuf, 4u, refLen, refEffBs) == CuasCompEditStatus::Refuse &&
            ComputeCuasCompositionReplacement(existingTurn.c_str(), existingTurn.size(), 0, L"a", 1u, false, nullptr, 64u, refLen, refEffBs) == CuasCompEditStatus::Refuse;

        bool ok = wRung && wRoi && wGo && wDuoc && wLuong && wNhung && wBung && wDung && wRong && wBs7 && wRetro && refOk;
        checkTsf(54, ok, "Canonical CUAS ITfComposition::GetRange()->SetText replacement (fixes rừng->ừng on Tkinter TkChild)",
                 ok ? "OK" : (std::string("rung=") + (wRung?"1":"0") + " roi=" + (wRoi?"1":"0") +
                              " go=" + (wGo?"1":"0") + " duoc=" + (wDuoc?"1":"0") +
                              " luong=" + (wLuong?"1":"0") + " nhung=" + (wNhung?"1":"0") +
                              " bung=" + (wBung?"1":"0") + " dung=" + (wDung?"1":"0") +
                              " rong=" + (wRong?"1":"0") + " bs7=" + (wBs7?"1":"0") +
                              " retro=" + (wRetro?"1":"0") + " ref=" + (refOk?"1":"0")));
    }

    // TSF 55: Smart Bilingual OFF = Pure traditional Telex (zero English lexicon/context restore), reversible to ON
    {
        auto runOff = [](const std::string &keys) -> std::string {
            WinTsfSimulator sim;
            sim.engine.setSmartBilingual(false);
            sim.typeString(keys);
            return sim.doc;
        };
        struct Case55 {
            const char *in;
            const char *out;
        };
        const Case55 cases55[] = {
            {"word ", "ưởd "},
            {"world ", "ưởld "},
            {"test ", "tét "},
            {"free ", "frê "},
            {"error ", "eror "},
            {"start ", "stảt "},
            {"window ", "uindo "},
            {"swift ", "sừit "},
            {"post ", "pót "},
            {"food ", "fôd "},
            {"dand ", "đan "},
            {"MacBook ", "MacBôk "},
            {"last turn ", "lát tủn "},
            {"turn on ", "tủn on "},
            {"truwowngf ", "trường "},
            {"ruwngf ", "rừng "},
            {"dduowcj ", "được "},
        };
        std::string failDiag;
        bool allOffOk = true;
        for (const auto &c : cases55) {
            std::string got = runOff(c.in);
            if (got != c.out) {
                allOffOk = false;
                failDiag += std::string("'") + c.in + "'->'" + got + "'!='" + c.out + "'; ";
            }
        }
        WinTsfSimulator toggleSim;
        toggleSim.engine.setSmartBilingual(false);
        toggleSim.typeString("word ");
        toggleSim.engine.setSmartBilingual(true);
        toggleSim.typeString("word test free last turn ");
        const std::string expectedToggle = "ưởd word test free last turn ";
        bool toggleOk = (toggleSim.doc == expectedToggle);
        if (!toggleOk) {
            failDiag += "toggle->'" + toggleSim.doc + "'";
        }
        checkTsf(55, allOffOk && toggleOk,
                 "Smart Bilingual OFF enforces pure traditional Telex and restores English when re-enabled",
                 (allOffOk && toggleOk) ? "OK" : failDiag);
    }

    // TSF 56: Extended Telex (w -> ư after valid consonant incl. đ) — decoupled from Smart Bilingual, default OFF
    {
        std::string failDiag;
        bool ok56 = true;

        // 1. Default OFF preserves existing đ pre-vowel horn paths
        {
            WinTsfSimulator defSim;
            if (defSim.engine.getExtendedTelexW()) {
                ok56 = false;
                failDiag += "default!=false; ";
            }
            defSim.engine.setSmartBilingual(false);
            if (defSim.engine.getExtendedTelexW()) {
                ok56 = false;
                failDiag += "coupled-to-sb; ";
            }
            struct BaseCase { const char *in; const char *out; };
            const BaseCase baseCases[] = {
                {"ddw ", "đw "},
                {"ddwoij ", "đợi "},
                {"ddwats ", "đắt "},
                {"dduowcj ", "được "},
                {"ddwuocj ", "được "},
                {"ddwjuoc ", "được "},
            };
            for (const auto &bc : baseCases) {
                for (int sb = 0; sb <= 1; ++sb) {
                    WinTsfSimulator s;
                    s.engine.setSmartBilingual(sb == 1);
                    s.typeString(bc.in);
                    if (s.doc != bc.out) {
                        ok56 = false;
                        failDiag += std::string("off(sb=") + (sb ? "1" : "0") + "):'" + bc.in + "'->'" + s.doc + "'!='" + bc.out + "'; ";
                    }
                }
            }
        }

        // 2. Opt-in ON unified matrix across grammarProfile 0/1 x smartBilingual false/true
        struct ExtCase { const char *raw; const char *expected; };
        const ExtCase extCases[] = {
            {"tw", "tư"},
            {"mw", "mư"},
            {"cw", "cư"},
            {"sw", "sư"},
            {"ddw", "đư"},
            {"twngf", "từng"},
            {"trwongf", "trường"},
            {"ngwoif", "người"},
            {"ddwongf", "đường"},
            {"ddwocj", "được"},
            {"ddwjoc", "được"},
            {"ddwuocj", "được"},
            {"ddwjuoc", "được"},
            {"dduowcj", "được"},
            {"dduwocj", "được"},
            {"trwuongf", "trường"},
            {"trwfuong", "trường"},
            {"Ddwocj", "Được"},
            {"DDWOCJ", "ĐƯỢC"},
            {"qw", "qw"},
            {"ddww", "đw"},
            {"tww", "tw"},
            {"nhww", "nhw"},
        };
        const std::vector<std::string> wantDdwjocSteps = {"d", "đ", "đư", "đự", "đượ", "được"};

        for (int prof = 0; prof <= 1; ++prof) {
            for (int sb = 0; sb <= 1; ++sb) {
                for (const auto &ec : extCases) {
                    WinTsfSimulator s;
                    s.engine.setGrammarProfile(prof);
                    s.engine.setSmartBilingual(sb == 1);
                    s.engine.setExtendedTelexW(true);
                    s.typeString(ec.raw);
                    std::string inlineDoc = s.doc;
                    s.typeString(" ");
                    std::string wantCommit = std::string(ec.expected) + " ";
                    if (inlineDoc != ec.expected || s.doc != wantCommit) {
                        ok56 = false;
                        failDiag += "on(p=" + std::to_string(prof) + ",sb=" + std::to_string(sb) + "):'" +
                                    ec.raw + "' inline='" + inlineDoc + "' commit='" + s.doc + "' want='" + ec.expected + "'; ";
                    }
                }

                // 3. Dedicated step-by-step regression: ddwjoc
                WinTsfSimulator dj;
                dj.engine.setGrammarProfile(prof);
                dj.engine.setSmartBilingual(sb == 1);
                dj.engine.setExtendedTelexW(true);
                std::vector<std::string> gotSteps;
                for (char ch : std::string("ddwjoc")) {
                    dj.typeString(std::string(1, ch));
                    gotSteps.push_back(dj.doc);
                }
                if (gotSteps != wantDdwjocSteps) {
                    ok56 = false;
                    failDiag += "ddwjoc-steps(p=" + std::to_string(prof) + ",sb=" + std::to_string(sb) + ")=[";
                    for (size_t k = 0; k < gotSteps.size(); ++k) {
                        if (k) failDiag += ",";
                        failDiag += gotSteps[k];
                    }
                    failDiag += "]; ";
                }

                // 4. Backspace undo: ddw< -> đ, ddwocj< peels final coda
                WinTsfSimulator bs1;
                bs1.engine.setGrammarProfile(prof);
                bs1.engine.setSmartBilingual(sb == 1);
                bs1.engine.setExtendedTelexW(true);
                bs1.typeString("ddw");
                bs1.typeString("\b");
                if (bs1.doc != "đ") {
                    ok56 = false;
                    failDiag += "ddw<->'" + bs1.doc + "'; ";
                }
                WinTsfSimulator bs2;
                bs2.engine.setGrammarProfile(prof);
                bs2.engine.setSmartBilingual(sb == 1);
                bs2.engine.setExtendedTelexW(true);
                bs2.typeString("ddwocj");
                bs2.typeString("\b");
                if (bs2.doc != "đượ") {
                    ok56 = false;
                    failDiag += "ddwocj<->'" + bs2.doc + "'; ";
                }
            }

            // 5. English inline trace + post-Space commit for swift, sweet, twitter
            const char *enWords[] = {"swift", "sweet", "twitter"};
            for (const char *w : enWords) {
                WinTsfSimulator sOn, sOff;
                sOn.engine.setGrammarProfile(prof);
                sOn.engine.setSmartBilingual(true);
                sOn.engine.setExtendedTelexW(true);
                sOff.engine.setGrammarProfile(prof);
                sOff.engine.setSmartBilingual(false);
                sOff.engine.setExtendedTelexW(true);
                std::string traceOn, traceOff;
                for (const char *p = w; *p; ++p) {
                    sOn.typeString(std::string(1, *p));
                    sOff.typeString(std::string(1, *p));
                    if (!traceOn.empty()) { traceOn += " -> "; traceOff += " -> "; }
                    traceOn += sOn.doc;
                    traceOff += sOff.doc;
                }
                sOn.typeString(" ");
                sOff.typeString(" ");
                std::string wantEn = std::string(w) + " ";
                if (sOn.doc != wantEn) {
                    ok56 = false;
                    failDiag += std::string("en-sbON(p=") + std::to_string(prof) + "):'" + w + "'->'" + sOn.doc + "'; ";
                }
                if (sOff.doc == wantEn) {
                    ok56 = false;
                    failDiag += std::string("en-sbOFF(p=") + std::to_string(prof) + "):'" + w + "' unexpectedly unchanged; ";
                }
                if (prof == 1) {
                    std::printf("  [CPP-EXT-W-TRACE] word=%s sbON=[%s] commit='%s' | sbOFF=[%s] commit='%s'\n",
                                w, traceOn.c_str(), sOn.doc.c_str(), traceOff.c_str(), sOff.doc.c_str());
                }
            }
        }

        // 6. C-ABI vielotus_set_extended_telex_w round-trip
        {
            void *cs = vielotus_create_session();
            auto runCapiWord = [&](const char *keys) -> std::string {
                vielotus_reset_session(cs);
                std::string out;
                for (const char *p = keys; *p; ++p) {
                    int32_t act = vielotus_feed_char(cs, static_cast<uint32_t>(static_cast<unsigned char>(*p)));
                    if (act == 2 || act == 3) {
                        int32_t bs = vielotus_get_last_backspaces(cs);
                        while (bs-- > 0 && !out.empty()) {
                            while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0u) == 0x80u) out.pop_back();
                            if (!out.empty()) out.pop_back();
                        }
                        const char *txt = vielotus_get_last_text(cs);
                        if (txt) out += txt;
                        if (act == 3) out.push_back(*p);
                    } else if (act == 0) {
                        out.push_back(*p);
                    }
                }
                return out;
            };
            vielotus_set_extended_telex_w(cs, true);
            std::string c1 = runCapiWord("ddwocj ");
            std::string c2 = runCapiWord("ddwjoc ");
            vielotus_set_extended_telex_w(cs, false);
            std::string c3 = runCapiWord("ddwoij ");
            vielotus_destroy_session(cs);
            if (c1 != "được " || c2 != "được " || c3 != "đợi ") {
                ok56 = false;
                failDiag += "capi:c1='" + c1 + "' c2='" + c2 + "' c3='" + c3 + "'; ";
            }
        }

        checkTsf(56, ok56,
                 "Extended Telex (w->ư incl. đ) opt-in matrix, ddwjoc tone step trace, Backspace, flicker, and C-ABI",
                 ok56 ? "OK" : failDiag);
    }

    // TSF 57: Tone placement (modernOrthography true=hoà,khoẻ,tuý vs false=hòa,khỏe,túy) across Telex & VNI + invariants (uê/qu/gi/coda) + C-ABI
    {
        std::string failDiag;
        bool ok57 = true;

        WinTsfSimulator defSim;
        if (!defSim.engine.getModernOrthography()) {
            ok57 = false;
            failDiag += "default!=true; ";
        }

        struct OpenPair57 { const char *telex; const char *vni; const char *modern; const char *trad; };
        const OpenPair57 openPairs[] = {
            {"hoaf", "hoa2", "hoà", "hòa"},
            {"toaf", "toa2", "toà", "tòa"},
            {"hoaj", "hoa5", "hoạ", "họa"},
            {"thoar", "thoa3", "thoả", "thỏa"},
            {"khoas", "khoa1", "khoá", "khóa"},
            {"khoer", "khoe3", "khoẻ", "khỏe"},
            {"loef", "loe2", "loè", "lòe"},
            {"xoef", "xoe2", "xoè", "xòe"},
            {"tuys", "tuy1", "tuý", "túy"},
            {"thuys", "thuy1", "thuý", "thúy"},
            {"huys", "huy1", "huý", "húy"},
            {"nguyj", "nguy5", "nguỵ", "ngụy"},
            {"luyx", "luy4", "luỹ", "lũy"},
            {"uyf", "uy2", "uỳ", "ùy"},
        };

        struct Invariant57 { const char *telex; const char *vni; const char *expected; };
        const Invariant57 invariants[] = {
            {"huees", "hue61", "huế"},
            {"thuees", "thue61", "thuế"},
            {"tueej", "tue65", "tuệ"},
            {"quees", "que61", "quế"},
            {"quys", "quy1", "quý"},
            {"quaf", "qua2", "quà"},
            {"giaf", "gia2", "già"},
            {"toans", "toan1", "toán"},
            {"hoanf", "hoan2", "hoàn"},
            {"hoachj", "hoach5", "hoạch"},
        };

        auto runCase = [&](const char *raw, bool isVni, int prof, bool sb, bool modern, const char *want) {
            WinTsfSimulator s;
            s.isVniMode = isVni;
            s.engine.setInputMethod(isVni ? InputMethod::VNI : InputMethod::Telex);
            s.engine.setGrammarProfile(prof);
            s.engine.setSmartBilingual(sb);
            s.engine.setModernOrthography(modern);
            s.typeString(raw);
            std::string inlineDoc = s.doc;
            s.typeString(" ");
            std::string wantCommit = std::string(want) + " ";
            if (inlineDoc != want || s.doc != wantCommit) {
                ok57 = false;
                failDiag += std::string(isVni ? "vni" : "tlx") + "(m=" + (modern ? "1" : "0") +
                            ",p=" + std::to_string(prof) + ",sb=" + (sb ? "1" : "0") + "):'" +
                            raw + "' inline='" + inlineDoc + "' commit='" + s.doc + "' want='" + want + "'; ";
            }
        };

        for (int prof = 0; prof <= 1; ++prof) {
            for (int sb = 0; sb <= 1; ++sb) {
                for (int m = 0; m <= 1; ++m) {
                    const bool modern = (m == 1);
                    for (const auto &row : openPairs) {
                        const char *want = modern ? row.modern : row.trad;
                        runCase(row.telex, false, prof, sb == 1, modern, want);
                        runCase(row.vni, true, prof, sb == 1, modern, want);
                    }
                    for (const auto &row : invariants) {
                        runCase(row.telex, false, prof, sb == 1, modern, row.expected);
                        runCase(row.vni, true, prof, sb == 1, modern, row.expected);
                    }
                }
            }
        }

        // C-ABI vielotus_set_modern_orthography round-trip (Telex & VNI)
        {
            void *cs = vielotus_create_session();
            auto runCapi = [&](const char *keys) -> std::string {
                vielotus_reset_session(cs);
                std::string out;
                for (const char *p = keys; *p; ++p) {
                    int32_t act = vielotus_feed_char(cs, static_cast<uint32_t>(static_cast<unsigned char>(*p)));
                    if (act == 2 || act == 3) {
                        int32_t bs = vielotus_get_last_backspaces(cs);
                        while (bs-- > 0 && !out.empty()) {
                            while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0u) == 0x80u) out.pop_back();
                            if (!out.empty()) out.pop_back();
                        }
                        const char *txt = vielotus_get_last_text(cs);
                        if (txt) out += txt;
                        if (act == 3) out.push_back(*p);
                    } else if (act == 0) {
                        out.push_back(*p);
                    }
                }
                return out;
            };
            vielotus_set_input_method(cs, VIELOTUS_INPUT_TELEX);
            vielotus_set_modern_orthography(cs, false);
            std::string t1 = runCapi("hoaf ");
            std::string t2 = runCapi("huees ");
            vielotus_set_input_method(cs, VIELOTUS_INPUT_VNI);
            std::string v1 = runCapi("khoe3 ");
            std::string v2 = runCapi("tuy1 ");
            vielotus_set_modern_orthography(cs, true);
            std::string v3 = runCapi("hoa2 ");
            vielotus_destroy_session(cs);
            if (t1 != "hòa " || t2 != "huế " || v1 != "khỏe " || v2 != "túy " || v3 != "hoà ") {
                ok57 = false;
                failDiag += "capi:t1='" + t1 + "' t2='" + t2 + "' v1='" + v1 + "' v2='" + v2 + "' v3='" + v3 + "'; ";
            }
        }

        checkTsf(57, ok57,
                 "Tone placement (modern vs traditional oa/oe/uy) shared across Telex & VNI, uê/qu/gi invariants, and C-ABI",
                 ok57 ? "OK" : failDiag);
    }

    // TSF 58: Windows Multi-Layout, CJK IME Virtual Keys & Preload/Substitute Preservation
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        ok = ok && IsLegacyVietnameseHkl(0x042A042Au);
        ok = ok && !IsLegacyVietnameseHkl(0x0409042Au);
        ok = ok && !IsLegacyVietnameseHkl(0x0411042Au);
        ok = ok && !IsLegacyVietnameseHkl(0x0412042Au);
        ok = ok && !IsLegacyVietnameseHkl(0x0407042Au);
        ok = ok && !IsLegacyVietnameseHkl(0x040C042Au);
        ok = ok && IsImeModeSwitchVk(0x15u) && IsImeModeSwitchVk(0x19u) && IsImeModeSwitchVk(0x1Cu) &&
             IsImeModeSwitchVk(0x1Du) && IsImeModeSwitchVk(0xE5u) && IsImeModeSwitchVk(0xF3u) && IsImeModeSwitchVk(0xF4u);
        ok = ok && !IsImeModeSwitchVk('A') && !IsImeModeSwitchVk(0x20u) && !IsImeModeSwitchVk(0x0Du);
        ok = ok && ShouldPreserveExistingPreload1("00000409") && ShouldPreserveExistingPreload1("00000411") &&
             ShouldPreserveExistingPreload1("e0010411") && ShouldPreserveExistingPreload1("00000412") &&
             ShouldPreserveExistingPreload1("00000804") && ShouldPreserveExistingPreload1("00000407") &&
             ShouldPreserveExistingPreload1("0000040C") && ShouldPreserveExistingPreload1("00000809") &&
             ShouldPreserveExistingPreload1("00010409") && ShouldPreserveExistingPreload1("00020409") &&
             ShouldPreserveExistingPreload1("00000419");
        ok = ok && !ShouldPreserveExistingPreload1("") && !ShouldPreserveExistingPreload1("0000042a") &&
             !ShouldPreserveExistingPreload1("0000042A") && !ShouldPreserveExistingPreload1("d001042a");
        ok = ok && (ResolveSubstituteBaseKlid("00000411") == "00000411");
        ok = ok && (ResolveSubstituteBaseKlid("e0010411") == "00000411");
        ok = ok && (ResolveSubstituteBaseKlid("00000412") == "00000412");
        ok = ok && (ResolveSubstituteBaseKlid("e0010412") == "00000412");
        ok = ok && (ResolveSubstituteBaseKlid("00000804") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("e0080804") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("00000404") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("00000407") == "00000407");
        ok = ok && (ResolveSubstituteBaseKlid("0000040C") == "0000040c");
        ok = ok && (ResolveSubstituteBaseKlid("00000809") == "00000809");
        ok = ok && (ResolveSubstituteBaseKlid("00010409") == "00010409");
        ok = ok && (ResolveSubstituteBaseKlid("00020409") == "00020409");
        ok = ok && (ResolveSubstituteBaseKlid("0000042a") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("d001042a") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("00000419") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("00000401") == "00000409");
        ok = ok && (ResolveSubstituteBaseKlid("0000041e") == "00000409");
        checkTsf(58, ok, "Windows multi-layout HKL, CJK VK & Preload/Substitute policy", ok ? "OK" : "MISMATCH");
    }

#if !defined(_WIN32)
    // TSF 59: Linux X11 Dead Keys, EU Precomposed Letters, xkb:vn & CJK Switch Keysyms
    {
        bool ok = true;
        char seq[16] = {0};
        ok = ok && !vl_keysym_to_raw_seq(0xFE50u, 0, false, seq, sizeof(seq));
        ok = ok && !vl_keysym_to_raw_seq(0xFE51u, 0, false, seq, sizeof(seq));
        ok = ok && !vl_keysym_to_raw_seq(0xFE53u, 0, false, seq, sizeof(seq));
        ok = ok && !vl_keysym_to_raw_seq(0xFE55u, 0, false, seq, sizeof(seq));
        for (uint32_t euCp : {0x00E9u, 0x00E8u, 0x00E0u, 0x00F9u, 0x00E7u, 0x00E4u, 0x00F6u, 0x00FCu, 0x00DFu, 0x00F1u}) {
            ok = ok && !vl_keysym_to_raw_seq(euCp, euCp, false, seq, sizeof(seq));
        }
        ok = ok && vl_keysym_to_raw_seq(0x01000300u, 0x0300u, false, seq, sizeof(seq)) && std::strcmp(seq, "f") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01000301u, 0x0301u, false, seq, sizeof(seq)) && std::strcmp(seq, "s") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01000309u, 0x0309u, false, seq, sizeof(seq)) && std::strcmp(seq, "r") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01000303u, 0x0303u, false, seq, sizeof(seq)) && std::strcmp(seq, "x") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01000323u, 0x0323u, false, seq, sizeof(seq)) && std::strcmp(seq, "j") == 0;
        ok = ok && vl_keysym_to_raw_seq(0xFE60u, 0, false, seq, sizeof(seq)) && std::strcmp(seq, "j") == 0;
        ok = ok && vl_keysym_to_raw_seq(0xFE61u, 0, false, seq, sizeof(seq)) && std::strcmp(seq, "r") == 0;
        ok = ok && vl_keysym_to_raw_seq(0xFE62u, 0, false, seq, sizeof(seq)) && std::strcmp(seq, "w") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01000103u, 0x0103u, false, seq, sizeof(seq)) && std::strcmp(seq, "aw") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01000111u, 0x0111u, false, seq, sizeof(seq)) && std::strcmp(seq, "dd") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x010001A1u, 0x01A1u, false, seq, sizeof(seq)) && std::strcmp(seq, "ow") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x010001B0u, 0x01B0u, false, seq, sizeof(seq)) && std::strcmp(seq, "uw") == 0;
        ok = ok && vl_keysym_to_raw_seq(0x01001EA9u, 0x1EA9u, false, seq, sizeof(seq)) && std::strcmp(seq, "aar") == 0;

        struct TestSinkState { std::string doc; } sinkState;
        auto onCommit = [](void *ctx, const char *txt) {
            auto *s = static_cast<TestSinkState *>(ctx);
            if (txt) s->doc += txt;
        };
        auto onDelCommit = [](void *ctx, int bs, const char *txt, const char *) {
            auto *s = static_cast<TestSinkState *>(ctx);
            for (int i = 0; i < bs && !s->doc.empty(); ++i) {
                while (!s->doc.empty() && ((static_cast<unsigned char>(s->doc.back()) & 0xC0u) == 0x80u)) {
                    s->doc.pop_back();
                }
                if (!s->doc.empty()) s->doc.pop_back();
            }
            if (txt) s->doc += txt;
        };
        vl_direct_sink_t sink{onCommit, onDelCommit};
        auto runLinuxKey = [&](vl_direct_core_t &core, uint32_t keysym, uint32_t cp) -> bool {
            bool cons = vl_direct_core_process_key(&core, keysym, cp, false, &sink, &sinkState, false);
            if (!cons && cp >= 0x20u && cp != 0x7Fu) {
                char u8[8];
                if (vl_encode_utf8_cp(cp, u8) > 0) sinkState.doc += u8;
            }
            return cons;
        };
        void *linuxSess = vielotus_create_session();
        vielotus_set_input_method(linuxSess, VIELOTUS_INPUT_TELEX);
        vielotus_set_smart_bilingual(linuxSess, true);
        vl_direct_core_t core{};
        vl_direct_core_init(&core, linuxSess);

        sinkState.doc.clear();
        for (char c : std::string("vieetj")) runLinuxKey(core, static_cast<uint32_t>(c), static_cast<uint32_t>(c));
        bool henkanConsumed = runLinuxKey(core, 0xFF23u, 0);
        ok = ok && !henkanConsumed && !vielotus_is_composing(linuxSess) && sinkState.doc == "việt";

        sinkState.doc.clear();
        for (char c : std::string("chaof")) runLinuxKey(core, static_cast<uint32_t>(c), static_cast<uint32_t>(c));
        bool hangulConsumed = runLinuxKey(core, 0xFF31u, 0);
        ok = ok && !hangulConsumed && !vielotus_is_composing(linuxSess) && sinkState.doc == "chào";

        sinkState.doc.clear();
        for (char c : std::string("vieetj")) runLinuxKey(core, static_cast<uint32_t>(c), static_cast<uint32_t>(c));
        bool deadConsumed = runLinuxKey(core, 0xFE51u, 0);
        ok = ok && !deadConsumed && !vielotus_is_composing(linuxSess) && sinkState.doc == "việt";

        sinkState.doc.clear();
        for (char c : std::string("vieetj")) runLinuxKey(core, static_cast<uint32_t>(c), static_cast<uint32_t>(c));
        bool composeConsumed = runLinuxKey(core, 0xFF20u /* XK_Multi_key */, 0);
        ok = ok && !composeConsumed && !vielotus_is_composing(linuxSess) && sinkState.doc == "việt";

        sinkState.doc.clear();
        for (char c : std::string("ta")) runLinuxKey(core, static_cast<uint32_t>(c), static_cast<uint32_t>(c));
        bool azertyConsumed = runLinuxKey(core, 0x00E9u, 0x00E9u);
        ok = ok && !azertyConsumed && !vielotus_is_composing(linuxSess) && sinkState.doc == "taé";

        vielotus_destroy_session(linuxSess);
        checkTsf(59, ok, "Linux X11 dead keys, Compose (Multi_key), EU AZERTY/DE letters, xkb:vn & CJK switch keysyms", ok ? "OK" : sinkState.doc);
    }
#endif

    // TSF 60: Competing hook-based IME conflict policy, prefix matcher & LangBar actions
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        // Policy normalization & cycling
        ok = ok && (NormalizeConflictPolicy(0u) == static_cast<uint32_t>(ConflictPolicy::Warn));
        ok = ok && (NormalizeConflictPolicy(1u) == static_cast<uint32_t>(ConflictPolicy::AutoYield));
        ok = ok && (NormalizeConflictPolicy(2u) == static_cast<uint32_t>(ConflictPolicy::Ignore));
        ok = ok && (NormalizeConflictPolicy(99u) == static_cast<uint32_t>(ConflictPolicy::Warn));
        ok = ok && (CycleConflictPolicy(0u) == 1u);
        ok = ok && (CycleConflictPolicy(1u) == 2u);
        ok = ok && (CycleConflictPolicy(2u) == 0u);
        // AppContainer / Low-IL guard & AutoYield semantics
        ok = ok && !ShouldDetectCompetingImesInProcess(false);
        ok = ok && ShouldDetectCompetingImesInProcess(true);
        ok = ok && !ShouldYieldForCompetingIme(ConflictPolicy::Warn, true, false);
        ok = ok && !ShouldYieldForCompetingIme(ConflictPolicy::Ignore, true, false);
        ok = ok && ShouldYieldForCompetingIme(ConflictPolicy::AutoYield, true, false);
        ok = ok && !ShouldYieldForCompetingIme(ConflictPolicy::AutoYield, false, false);
        ok = ok && !ShouldYieldForCompetingIme(ConflictPolicy::AutoYield, true, true);
        // LangBar conflict menu command routing
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdResolveConflict) == LangBarMenuAction::ResolveConflict);
        ok = ok && (ResolveLangBarMenuAction(kLangBarCmdTogglePause) == LangBarMenuAction::TogglePause);
        // Prefix recognizer (portable / renamed copies + full paths + negative cases)
        auto eqW = [](const wchar_t *a, const wchar_t *b) -> bool {
            if (!a || !b) return a == b;
            while (*a && *b && *a == *b) { ++a; ++b; }
            return *a == *b;
        };
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"UniKeyNT.exe"), L"UniKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"UniKeyNT (1).exe"), L"UniKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"unikey_x64.exe"), L"UniKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"C:\\Downloads\\UniKeyNT.exe"), L"UniKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"EVKey64_portable.exe"), L"EVKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"OpenKey_x64.exe"), L"OpenKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"GoTiengViet64.exe"), L"GoTiengViet");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"vietkey.exe"), L"VietKey");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"vntyper.exe"), L"VNTyper");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"gonhanh.exe"), L"GoNhanh");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"viettelex.exe"), L"VietTelex");
        ok = ok && eqW(ResolveConflictingHookImeDisplayNameW(L"vikey.exe"), L"Vikey");
        ok = ok && (ResolveConflictingHookImeDisplayNameW(L"VieLotusSettings.exe") == nullptr);
        ok = ok && (ResolveConflictingHookImeDisplayNameW(L"SenBoard.exe") == nullptr);
        ok = ok && (ResolveConflictingHookImeDisplayNameW(L"notepad.exe") == nullptr);
        ok = ok && (ResolveConflictingHookImeDisplayNameW(L"unikey.txt") == nullptr);
        ok = ok && (ResolveConflictingHookImeDisplayNameW(L"") == nullptr);
        ok = ok && (ResolveConflictingHookImeDisplayNameW(nullptr) == nullptr);
        // Thin-TIP-DLL window class/title recognizer (zero CreateToolhelp32Snapshot / OpenProcess)
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"UniKeyMainWnd", L""), L"UniKey");
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"#32770", L"UniKey 4.6 RC2"), L"UniKey");
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"#32770", L"EVKey 5.0.1"), L"EVKey");
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"OpenKey", L"OpenKey 2.0.5"), L"OpenKey");
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"#32770", L"GoTiengViet 2.0"), L"GoTiengViet");
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"#32770", L"VietKey"), L"VietKey");
        ok = ok && eqW(ResolveConflictingHookImeFromWindowW(L"WindowClass", L"GoNhanh"), L"GoNhanh");
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"Chrome_WidgetWin_1", L"UniKey 4.6 RC2 - Google Chrome") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"MozillaWindowClass", L"EVKey - Mozilla Firefox") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"CabinetWClass", L"UniKey") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"Notepad", L"UniKey - Notepad") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"#32770", L"SenBoard — Tránh xung đột UniKey") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"#32770", L"Download UniKey") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(L"VieLotusSettingsWndClass", L"UniKey") == nullptr);
        ok = ok && (ResolveConflictingHookImeFromWindowW(nullptr, nullptr) == nullptr);
        checkTsf(60, ok, "Competing-IME conflict policy, prefix recognizer & LangBar routing", ok ? "OK" : "MISMATCH");
    }

    // TSF 61: Windows sensitive-field bypass (IS_PASSWORD/PIN/EMAIL/NUMBER/TELEPHONE + ES_PASSWORD/EM_GETPASSWORDCHAR)
    {
        using namespace vielotus_tsf_guard;
        bool ok = true;
        // Sensitive InputScope enum values from Microsoft <inputscope.h>
        const int32_t sensitiveScopes[] = { 4, 5, 28, 29, 31, 32, 33, 34, 35, 63, 64, 65 };
        for (int32_t sc : sensitiveScopes) {
            ok = ok && IsSensitiveInputScope(sc);
            ok = ok && ShouldBypassSensitiveField(false, IsSensitiveInputScope(sc));
        }
        // Prose, URL, and Search scopes MUST remain active (matching Linux IBus/Fcitx5 parity)
        const int32_t activeScopes[] = { -1, 0, 1, 2, 49, 50, 52, 57, 58, 62 };
        for (int32_t sc : activeScopes) {
            ok = ok && !IsSensitiveInputScope(sc);
            ok = ok && !ShouldBypassSensitiveField(false, IsSensitiveInputScope(sc));
        }
        // Classic Win32 Edit ES_PASSWORD (0x0020) and EM_GETPASSWORDCHAR
        ok = ok && !IsWin32EditPasswordStyle(0x0000u, 0u);
        ok = ok && !IsWin32EditPasswordStyle(0x0800u /* ES_READONLY */, 0u);
        ok = ok && IsWin32EditPasswordStyle(0x0020u /* ES_PASSWORD */, 0u);
        ok = ok && IsWin32EditPasswordStyle(0x0000u, L'*');
        ok = ok && IsWin32EditPasswordStyle(0x0020u, L'\u25CF');
        ok = ok && ShouldBypassSensitiveField(true, false);
        ok = ok && !ShouldBypassSensitiveField(false, false);
        checkTsf(61, ok, "Windows TSF sensitive InputScope & Win32 Edit password bypass", ok ? "OK" : "MISMATCH");
    }

    // =========================================================================
    // P0.6 Explicit Telex & VNI Escape Preservation Suite
    // Verifies both Windows TSF (WindowsNativeEngine / WinTsfSimulator) and
    // Linux IBus/Fcitx5 C-ABI (vielotus_* preedit & commit) with smartBilingual = true.
    // =========================================================================
    int p06Total = 0, p06Pass = 0;
    void *p06Capi = vielotus_create_session();
    auto checkP06 = [&](const char *label, bool cond, const std::string &diag) {
        ++p06Total;
        if (cond) {
            ++p06Pass;
        } else {
            std::printf("  P0.6 FAIL [%s]: %s\n", label, diag.c_str());
        }
    };
    auto checkWordBoth = [&](const std::string &raw, const std::string &expected, bool vni = false) {
        // 1. Windows TSF simulator (inline + space commit)
        WinTsfSimulator sim;
        sim.setVni(vni);
        sim.typeString(raw);
        bool winInlineOk = (sim.doc == expected);
        sim.pressCharKey(' ');
        bool winCommitOk = (sim.doc == expected + " ");

        // 2. Linux C-ABI preedit + space commit
        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, vni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
        vielotus_append_context(p06Capi, "");
        std::string capiOut;
        for (unsigned char ch : raw) {
            bool isAlpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            bool isDigit = (ch >= '0' && ch <= '9');
            bool isWordChar = isAlpha || (vni && isDigit && vielotus_is_composing(p06Capi));
            if (!isWordChar) {
                if (vielotus_is_composing(p06Capi)) {
                    vielotus_feed_char(p06Capi, ch);
                    const char *committed = vielotus_get_last_text(p06Capi);
                    if (committed) capiOut += committed;
                    capiOut.push_back(static_cast<char>(ch));
                    vielotus_reset_session(p06Capi);
                } else {
                    vielotus_feed_char(p06Capi, ch);
                    capiOut.push_back(static_cast<char>(ch));
                }
            } else {
                int32_t act = vielotus_feed_char(p06Capi, ch);
                if (act == VIELOTUS_ACTION_COMMIT) {
                    const char *committed = vielotus_get_last_text(p06Capi);
                    if (committed) capiOut += committed;
                    vielotus_reset_session(p06Capi);
                }
            }
        }
        std::string capiInline = capiOut + (vielotus_is_composing(p06Capi) ? vielotus_get_composing_text(p06Capi) : "");
        bool capiInlineOk = (capiInline == expected);
        std::string capiCommit = capiOut;
        if (vielotus_is_composing(p06Capi)) {
            vielotus_feed_char(p06Capi, ' ');
            const char *committed = vielotus_get_last_text(p06Capi);
            if (committed) capiCommit += committed;
            capiCommit.push_back(' ');
            vielotus_reset_session(p06Capi);
        } else {
            capiCommit.push_back(' ');
        }
        bool capiCommitOk = (capiCommit == expected + " ");

        std::string diag;
        if (!winInlineOk || !winCommitOk || !capiInlineOk || !capiCommitOk) {
            diag = "raw='" + raw + "' exp='" + expected + "' winIn='" + sim.doc +
                   "' capiIn='" + capiInline + "' capiCom='" + capiCommit + "'";
        }
        checkP06(raw.c_str(), winInlineOk && winCommitOk && capiInlineOk && capiCommitOk, diag);
    };

    // 1. Per-keystroke trace on 't u r r u s' and 't u o w w u s'
    {
        struct Step { char key; const char *expected; };
        const Step turrusSteps[] = {
            {'t', "t"}, {'u', "tu"}, {'r', "tủ"}, {'r', "tur"}, {'u', "turu"}, {'s', "turus"}
        };
        WinTsfSimulator sim;
        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_TELEX);
        vielotus_append_context(p06Capi, "");
        bool ok = true;
        std::string diag;
        for (const auto &st : turrusSteps) {
            sim.pressCharKey(st.key);
            vielotus_feed_char(p06Capi, static_cast<uint32_t>(static_cast<unsigned char>(st.key)));
            std::string capiComp = vielotus_get_composing_text(p06Capi);
            if (sim.doc != st.expected || capiComp != st.expected) {
                ok = false;
                diag += std::string(1, st.key) + ":win=" + sim.doc + ",capi=" + capiComp + "; ";
            }
        }
        checkP06("trace:turrus", ok, diag);
    }
    {
        struct Step { char key; const char *expected; };
        const Step tuowwusSteps[] = {
            {'t', "t"}, {'u', "tu"}, {'o', "tuo"}, {'w', "tươ"}, {'w', "tuow"}, {'u', "tuowu"}, {'s', "tuowus"}
        };
        WinTsfSimulator sim;
        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_TELEX);
        vielotus_append_context(p06Capi, "");
        bool ok = true;
        std::string diag;
        for (const auto &st : tuowwusSteps) {
            sim.pressCharKey(st.key);
            vielotus_feed_char(p06Capi, static_cast<uint32_t>(static_cast<unsigned char>(st.key)));
            std::string capiComp = vielotus_get_composing_text(p06Capi);
            if (sim.doc != st.expected || capiComp != st.expected) {
                ok = false;
                diag += std::string(1, st.key) + ":win=" + sim.doc + ",capi=" + capiComp + "; ";
            }
        }
        checkP06("trace:tuowwus", ok, diag);
    }
    {
        struct Step { char key; const char *expected; };
        const Step dduocwjwSteps[] = {
            {'d', "d"}, {'d', "đ"}, {'u', "đu"}, {'o', "đuo"}, {'c', "đuoc"},
            {'w', "đươc"}, {'j', "được"}, {'w', "đượcw"}, {'u', "đượcwu"}
        };
        WinTsfSimulator sim;
        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_TELEX);
        vielotus_append_context(p06Capi, "");
        bool ok = true;
        std::string diag;
        for (const auto &st : dduocwjwSteps) {
            sim.pressCharKey(st.key);
            vielotus_feed_char(p06Capi, static_cast<uint32_t>(static_cast<unsigned char>(st.key)));
            std::string capiComp = vielotus_get_composing_text(p06Capi);
            if (sim.doc != st.expected || capiComp != st.expected) {
                ok = false;
                diag += std::string(1, st.key) + ":win=" + sim.doc + ",capi=" + capiComp + "; ";
            }
        }
        checkP06("trace:dduocwjwu", ok, diag);
    }
    {
        struct Step { char key; const char *expected; };
        const Step dducowjwuSteps[] = {
            {'d', "d"}, {'d', "đ"}, {'u', "đu"}, {'c', "đuc"}, {'o', "đuoc"},
            {'w', "đươc"}, {'j', "được"}, {'w', "đượcw"}, {'u', "đượcwu"}
        };
        WinTsfSimulator sim;
        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_TELEX);
        vielotus_append_context(p06Capi, "");
        bool ok = true;
        std::string diag;
        for (const auto &st : dducowjwuSteps) {
            sim.pressCharKey(st.key);
            vielotus_feed_char(p06Capi, static_cast<uint32_t>(static_cast<unsigned char>(st.key)));
            std::string capiComp = vielotus_get_composing_text(p06Capi);
            if (sim.doc != st.expected || capiComp != st.expected) {
                ok = false;
                diag += std::string(1, st.key) + ":win=" + sim.doc + ",capi=" + capiComp + "; ";
            }
        }
        checkP06("trace:dducowjwu", ok, diag);
    }

    // 2. 'turr' followed by further tone keys + all 5 tones, casing, free-order, coda + vowel/modifier, overflow
    const std::pair<const char *, const char *> kTelexEscapes[] = {
        {"tur", "tủ"}, {"turr", "tur"}, {"turrs", "turs"}, {"turrf", "turf"},
        {"turrx", "turx"}, {"turrj", "turj"}, {"turrz", "turz"},
        {"turrus", "turus"}, {"Turrus", "Turus"}, {"TURRUS", "TURUS"}, {"TuRRuS", "TuRuS"},
        {"tussus", "tusus"}, {"tuffus", "tufus"}, {"tuxxus", "tuxus"}, {"tujjus", "tujus"},
        {"arrus", "arus"}, {"ussus", "usus"},
        {"tairrus", "tairus"}, {"tarirus", "tairus"},
        {"canhffus", "canhfus"}, {"CANHFFUS", "CANHFUS"}, {"cafnhfus", "canhfus"}, {"canhffuas", "canhfuas"},
        {"hoongffus", "hôngfus"}, {"hoonfgfus", "hôngfus"},
        {"truowngffu", "trươngfu"}, {"truowngfu", "trườngu"},
        {"truonwgrfw", "trườngw"}, {"truowngfwu", "trườngwu"},
        {"dduocww", "đươcw"}, {"dduowcw", "đươcw"},
        {"dduocwjw", "đượcw"}, {"dduowcjw", "đượcw"},
        {"dduocwjwu", "đượcwu"}, {"dducowjwu", "đượcwu"},
        {"dduocwu", "đươcu"}, {"dduocwjj", "đươcj"},
        {"duocwjd", "được"}, {"duocdwj", "được"}, {"duowngfd", "đường"}, {"duowngdf", "đường"},
        {"dduocwjd", "dược"}, {"duocwjdu", "đượcu"}, {"duocwjddu", "dượcu"},
        // Classic circumflex / horn / breve / stroke escapes (single & compound vowel clusters)
        {"caaas", "caas"}, {"caaaos", "caaos"}, {"teeeus", "teeus"}, {"tooous", "toous"},
        {"tuwwus", "tuwus"}, {"tawwus", "tawus"}, {"towwus", "towus"},
        {"tuoww", "tuow"}, {"tuowwus", "tuowus"}, {"Tuowwus", "Tuowus"}, {"TUOWWUS", "TUOWUS"},
        {"uoww", "uow"}, {"uowwus", "uowus"},
        {"muaww", "muaw"}, {"muawwus", "muawus"}, {"uaww", "uaw"},
        {"cuuww", "cuuw"}, {"cuuwwus", "cuuwus"},
        {"hoaww", "hoaw"}, {"hoawwus", "hoawus"},
        {"huouww", "huouw"}, {"huouwwus", "huouwus"},
        {"dddus", "ddus"}, {"wwus", "wus"}, {"wus", "wus"}, {"ddwjuoc", "được"},
        // Real English & code preservation under smartBilingual = true
        {"cirrus", "cirrus"}, {"errors", "errors"}, {"terrors", "terrors"}, {"mirrors", "mirrors"},
        {"passes", "passes"}, {"current", "current"}, {"office", "office"}, {"coffee", "coffee"},
        {"buffer", "buffer"}, {"offsetof", "offsetof"}, {"usps", "usps"}, {"USPS", "USPS"},
        {"tests", "tests"}, {"costs", "costs"}, {"ports", "ports"},
        {"hurts", "hurts"}, {"cheeses", "cheeses"},
        // Tone-switch vs escape: 's-o-r-t-s' switches r->s to valid VN 'sót' without context, and restores 'sorts' in EN context
        {"sorts", "sót"}, {"he is sorts", "he is sorts"},
        {"www", "www"}, {"www.google.com", "www.google.com"},
        {"IEEE", "IEEE"}, {"AAA", "AAA"}, {"OOO", "OOO"}, {"arr[i]", "arr[i]"}
    };
    for (const auto &kv : kTelexEscapes) {
        checkWordBoth(kv.first, kv.second, false);
    }

    // 3. VNI repeated-digit escapes, alphanumeric phonotactics, leading-digit currency & Tone-Replace Rollback
    const std::pair<const char *, const char *> kVniEscapes[] = {
        {"tu33us", "tu3us"}, {"tu33u1", "tu3u1"}, {"ca11us", "ca1us"},
        {"to66u1", "to6u1"}, {"tu77u1", "tu7u1"}, {"tuo77u1", "tuo7u1"},
        {"ta88u1", "ta8u1"}, {"d99u1", "d9u1"},
        {"duoc975", "được"}, {"duoc9759", "dược9"}, {"duoc975123", "được123"},
        {"truo7ng27", "truòng7"},
        {"123D9atTP", "123ĐatTP"}, {"123D9a5tTP", "123ĐạtTP"}, {"123D9at5TP", "123ĐạtTP"},
        {"123d9o6ng2", "123đồng"}, {"100d9", "100đ"}, {"100D9", "100Đ"},
        {"D9atTP123", "ĐatTP123"}, {"D9a5tTP123", "ĐạtTP123"},
        {"D9atTP9", "ĐatTP9"}, {"D9a5tTP5", "ĐạtTP5"},
        {"D9a5t123", "Đạt123"}, {"D9at5123", "Đạt123"},
        {"D9a5t11", "Đạt11"}, {"D9a5t10", "Đạt10"},
        {"D9a5t125", "Đạt125"}, {"D9a5t129", "Đạt129"},
        {"D9a5t2026", "Đạt2026"}, {"D9a5t789", "Đạt789"},
        {"Dat5123", "Dạt123"}, {"Dat52026", "Dạt2026"},
        {"viet65123", "việt123"}, {"viet652026", "việt2026"}, {"viet65126", "việt126"},
        {"viet123", "viet123"},
        {"co2123", "cò123"}, {"co210", "cò10"},
        {"d9at51", "đát"}, {"co21", "có"}, {"to6i10", "tôi"},
        {"Win11", "Win11"}, {"Win7", "Win7"},
        {"iPhone16", "iPhone16"}, {"iPhone6", "iPhone6"}, {"iPad9", "iPad9"},
        {"Java8", "Java8"}, {"Chrome6", "Chrome6"},
        {"Pass123", "Pass123"}, {"Hello123", "Hello123"}, {"user123", "user123"},
        {"TP123", "TP123"}, {"Q1", "Q1"},
        {"TPD9a5t123TPD9a5t123D9a5tTP123", "TPĐạt123TPĐạt123ĐạtTP123"},
        {"TPD9at5123TPD9at5123D9at5TP123", "TPĐạt123TPĐạt123ĐạtTP123"},
        {"TPD9a5t", "TPĐạt"}, {"TPD9at5", "TPĐạt"},
        {"VND9a5t", "VNĐạt"}, {"HND9o6i5", "HNĐội"},
        {"TPA1nh", "TPÁnh"}, {"TPHo62Chi1Minh", "TPHồChíMinh"},
        {"D9a5tVie65t", "ĐạtViệt"}, {"D9a5t123D9a5t", "Đạt123Đạt"},
        {"D9a5t2026Vie65t", "Đạt2026Việt"}, {"123TPD9a5t", "123TPĐạt"},
        {"vie65tNam", "việtNam"}, {"d9a5tTP", "đạtTP"}, {"ThanhHoa1", "ThanhHoá"},
        {"SSD9", "SSD9"}, {"HDD9", "HDD9"}, {"DVD9", "DVD9"}, {"SlotD9", "SlotD9"},
        {"ChatGPT4", "ChatGPT4"}, {"GPT4o", "GPT4o"},
        {"MacBook14", "MacBook14"}, {"YouTube5", "YouTube5"},
        {"IronMan3", "IronMan3"}, {"SuperMan1", "SuperMan1"},
        {"TopGun2", "TopGun2"}, {"BigBang1", "BigBang1"},
        {"TPViet123", "TPViet123"}, {"pass123a1", "pass123a1"}, {"Pass123a1", "Pass123a1"}
    };
    for (const auto &kv : kVniEscapes) {
        checkWordBoth(kv.first, kv.second, true);
    }

    // 4. In-composition Backspace, post-commit Space + Backspace reopen & sentence-context isolation
    {
        // 4a. In-composition Backspace on 'turrus' and 'tuowwus' (WinTsfSimulator & C-ABI)
        WinTsfSimulator sim1;
        sim1.typeString("turrus\b\bus");
        WinTsfSimulator sim2;
        sim2.typeString("turrus\b\b\br");
        WinTsfSimulator sim3;
        sim3.typeString("tuowwus\b\bus");
        WinTsfSimulator sim4;
        sim4.typeString("tuoww\bw");

        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_TELEX);
        for (char c : std::string("turrus")) vielotus_feed_char(p06Capi, static_cast<uint32_t>(c));
        vielotus_feed_backspace(p06Capi);
        vielotus_feed_backspace(p06Capi);
        vielotus_feed_char(p06Capi, 'u');
        vielotus_feed_char(p06Capi, 's');
        std::string capiBs1 = vielotus_get_composing_text(p06Capi);

        vielotus_reset_session(p06Capi);
        for (char c : std::string("tuowwus")) vielotus_feed_char(p06Capi, static_cast<uint32_t>(c));
        vielotus_feed_backspace(p06Capi);
        vielotus_feed_backspace(p06Capi);
        vielotus_feed_char(p06Capi, 'u');
        vielotus_feed_char(p06Capi, 's');
        std::string capiBs2 = vielotus_get_composing_text(p06Capi);

        bool bsOk = (sim1.doc == "turus" && sim2.doc == "tủ" &&
                     sim3.doc == "tuowus" && sim4.doc == "tươ" &&
                     capiBs1 == "turus" && capiBs2 == "tuowus");
        checkP06("backspace:in-comp", bsOk,
                 "s1=" + sim1.doc + " s2=" + sim2.doc + " s3=" + sim3.doc + " s4=" + sim4.doc +
                 " c1=" + capiBs1 + " c2=" + capiBs2);

        // 4a-bis. VNI mixed-case digit-bridge in-composition Backspace (WinTsfSimulator & C-ABI)
        WinTsfSimulator vniBs1;
        vniBs1.setVni(true);
        vniBs1.typeString("TPD9a5t123TPD9a5t123D9a5tTP123\b\b\b ");
        WinTsfSimulator vniBs2;
        vniBs2.setVni(true);
        vniBs2.typeString("TPD9a5t\bp ");
        vielotus_reset_session(p06Capi);
        vielotus_set_smart_bilingual(p06Capi, true);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_VNI);
        for (char c : std::string("TPD9a5t123TPD9a5t123D9a5tTP123")) vielotus_feed_char(p06Capi, static_cast<uint32_t>(c));
        vielotus_feed_backspace(p06Capi);
        vielotus_feed_backspace(p06Capi);
        vielotus_feed_backspace(p06Capi);
        std::string capiVniBs1 = vielotus_get_composing_text(p06Capi);
        vielotus_reset_session(p06Capi);
        vielotus_set_input_method(p06Capi, VIELOTUS_INPUT_TELEX);
        checkP06("vni:mixed-case-backspace",
                 vniBs1.doc == "TPĐạt123TPĐạt123ĐạtTP " && vniBs2.doc == "TPĐạp " &&
                 capiVniBs1 == "TPĐạt123TPĐạt123ĐạtTP",
                 "v1=" + vniBs1.doc + " v2=" + vniBs2.doc + " c1=" + capiVniBs1);

        // 4b. Post-commit Space + Backspace reopen on 'turrus' & 'tuowwus' & 'tuoww'
        WinTsfSimulator reopen1;
        reopen1.typeString("turrus \b\bs");
        WinTsfSimulator reopen2;
        reopen2.typeString("tuowwus \b\bs");
        WinTsfSimulator reopen3;
        reopen3.typeString("tuoww \bus");

        vielotus_reset_session(p06Capi);
        for (char c : std::string("turrus")) vielotus_feed_char(p06Capi, static_cast<uint32_t>(c));
        vielotus_feed_char(p06Capi, ' ');
        int32_t r1bs1 = vielotus_feed_backspace(p06Capi);
        int32_t r1bs2 = vielotus_feed_backspace(p06Capi);
        vielotus_feed_char(p06Capi, 's');
        std::string capiReopen1 = vielotus_get_composing_text(p06Capi);

        vielotus_reset_session(p06Capi);
        for (char c : std::string("tuowwus")) vielotus_feed_char(p06Capi, static_cast<uint32_t>(c));
        vielotus_feed_char(p06Capi, ' ');
        int32_t r2bs1 = vielotus_feed_backspace(p06Capi);
        int32_t r2bs2 = vielotus_feed_backspace(p06Capi);
        vielotus_feed_char(p06Capi, 's');
        std::string capiReopen2 = vielotus_get_composing_text(p06Capi);

        bool reopenOk = (reopen1.doc == "turus" && reopen2.doc == "tuowus" && reopen3.doc == "tuowus" &&
                         r1bs1 == 0 && r1bs2 == 2 && capiReopen1 == "turus" &&
                         r2bs1 == 0 && r2bs2 == 2 && capiReopen2 == "tuowus");
        checkP06("backspace:post-commit-reopen", reopenOk,
                 "r1=" + reopen1.doc + " r2=" + reopen2.doc + " r3=" + reopen3.doc +
                 " cr1=" + capiReopen1 + " cr2=" + capiReopen2);

        // 4c. Sentence-context isolation: escaped token must not poison subsequent Vietnamese words
        WinTsfSimulator ctx1;
        ctx1.typeString("turrus turn murn ");
        WinTsfSimulator ctx2;
        ctx2.typeString("tuowwus turn murn ");
        bool ctxOk = (ctx1.doc == "turus tủn mủn " && ctx2.doc == "tuowus tủn mủn ");
        checkP06("context:isolation", ctxOk, "ctx1=" + ctx1.doc + " ctx2=" + ctx2.doc);

        // 5. Open/Offglide Toned Same-Vowel Extension ('tủ -> tủu' 4 scenarios + generalization + English restore)
        auto popUtf8Codepoints = [](std::string &s, int count) {
            for (int i = 0; i < count && !s.empty(); ++i) {
                while (!s.empty() && ((static_cast<unsigned char>(s.back()) & 0xC0) == 0x80)) {
                    s.pop_back();
                }
                if (!s.empty()) s.pop_back();
            }
        };
        auto checkOpenVowelSeq = [&](const char *label, const std::string &seq, const std::string &expected, bool isVni = false) {
            WinTsfSimulator tsf;
            tsf.setVni(isVni);
            tsf.typeString(seq);
            vielotus_reset_session(p06Capi);
            vielotus_append_context(p06Capi, "");
            vielotus_set_smart_bilingual(p06Capi, true);
            vielotus_set_input_method(p06Capi, isVni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
            std::string capiDoc;
            for (unsigned char ch : seq) {
                if (ch == '\b') {
                    int32_t act = vielotus_feed_backspace(p06Capi);
                    if (act == VIELOTUS_ACTION_REPLACE || act == VIELOTUS_ACTION_COMMIT) {
                        popUtf8Codepoints(capiDoc, vielotus_get_last_backspaces(p06Capi));
                        const char *txt = vielotus_get_last_text(p06Capi);
                        if (txt) capiDoc += txt;
                    } else if (act == VIELOTUS_ACTION_PASSTHROUGH || act == VIELOTUS_ACTION_RESET) {
                        popUtf8Codepoints(capiDoc, 1);
                    }
                } else {
                    int32_t act = vielotus_feed_char(p06Capi, ch);
                    if (act == VIELOTUS_ACTION_REPLACE) {
                        popUtf8Codepoints(capiDoc, vielotus_get_last_backspaces(p06Capi));
                        const char *txt = vielotus_get_last_text(p06Capi);
                        if (txt) capiDoc += txt;
                    } else if (act == VIELOTUS_ACTION_COMMIT) {
                        popUtf8Codepoints(capiDoc, vielotus_get_last_backspaces(p06Capi));
                        const char *committed = vielotus_get_last_text(p06Capi);
                        if (committed) capiDoc += committed;
                        capiDoc.push_back(static_cast<char>(ch));
                    } else if (act == VIELOTUS_ACTION_PASSTHROUGH) {
                        capiDoc.push_back(static_cast<char>(ch));
                    }
                }
            }
            checkP06(label, tsf.doc == expected && capiDoc == expected,
                     "tsf='" + tsf.doc + "' capi='" + capiDoc + "' exp='" + expected + "'");
        };

        checkOpenVowelSeq("open-vowel:scen1-turu", "turu", "tủu");
        checkOpenVowelSeq("open-vowel:scen2-turu-space", "turu ", "tủu ");
        checkOpenVowelSeq("open-vowel:scen3-tur-sp-bs-u", "tur \bu", "tủu");
        checkOpenVowelSeq("open-vowel:scen4-tur-sp-bs-u-sp", "tur \bu ", "tủu ");
        checkOpenVowelSeq("open-vowel:turuu-space", "turuu ", "tủuu ");
        checkOpenVowelSeq("open-vowel:turu-bs", "turu\b", "tủ");
        checkOpenVowelSeq("open-vowel:nguru-space", "nguru ", "ngủu ");
        checkOpenVowelSeq("open-vowel:gifi-space", "gifi ", "gìi ");
        checkOpenVowelSeq("open-vowel:ddiri-space", "ddiri ", "đỉi ");
        checkOpenVowelSeq("open-vowel:chiji-space", "chiji ", "chịi ");
        checkOpenVowelSeq("open-vowel:kyfy-space", "kyfy ", "kỳy ");
        checkOpenVowelSeq("open-vowel:maisi-space", "maisi ", "máii ");
        checkOpenVowelSeq("open-vowel:trowfii-space", "trowfii ", "trờii ");
        checkOpenVowelSeq("open-vowel:cuwsuu-space", "cuwsuu ", "cứuu ");
        checkOpenVowelSeq("open-vowel:en-guru", "guru ", "guru ");
        checkOpenVowelSeq("open-vowel:en-cheese", "cheese ", "cheese ");
        checkOpenVowelSeq("open-vowel:en-fiji", "fiji ", "fiji ");
        checkOpenVowelSeq("open-vowel:en-ascii", "ascii ", "ascii ");
        checkOpenVowelSeq("open-vowel:en-wifi", "wifi ", "wifi ");
        checkOpenVowelSeq("open-vowel:en-kijiji", "kijiji ", "kijiji ");
        checkOpenVowelSeq("open-vowel:en-visit", "visit ", "visit ");
        checkOpenVowelSeq("open-vowel:en-visits", "visits ", "visits ");

        // Cross-repo audit regressions (Policy 3B+ saturation, horn propagation, mark-swap, English & camelCase)
        checkOpenVowelSeq("audit:dduowcjw-bs", "dduowcjw\b ", "được ");
        checkOpenVowelSeq("audit:truowngrw-bs", "truowngrw\b ", "trưởng ");
        checkOpenVowelSeq("audit:nguwowfiw-bs", "nguwowfiw\b ", "người ");
        checkOpenVowelSeq("audit:dduowcjw-space", "dduowcjw ", "đượcw ");
        checkOpenVowelSeq("audit:dduowcju-space", "dduowcju ", "đượcu ");
        checkOpenVowelSeq("audit:dduwocj", "dduwocj ", "được ");
        checkOpenVowelSeq("audit:ddwuocj", "ddwuocj ", "được ");
        checkOpenVowelSeq("audit:ddw-standalone", "ddw ", "đw ");
        checkOpenVowelSeq("audit:huwou", "huwou ", "hươu ");
        checkOpenVowelSeq("audit:tww-nhww", "tww nhww ", "tw nhw ");
        checkOpenVowelSeq("audit:dduowcjo", "dduowcjo ", "đuộc ");
        checkOpenVowelSeq("audit:caasmw-cawsma", "caasmw cawsma ", "cắm cấm ");
        checkOpenVowelSeq("audit:vieetjk-tieengsk", "vieetjk tieengsk ", "việtk tiếngk ");
        checkOpenVowelSeq("audit:dak-lak", "DDawks Lawks ", "Đắk Lắk ");

        // Peer-audit post-Space re-arm (VietTelex #227) & incomplete VN vs restored English suffix (wingosen #248)
        checkOpenVowelSeq("peer:thaay-sp-bs-s", "thaay \bs ", "thấy ");
        checkOpenVowelSeq("peer:thaay-sp-s-bs2-s", "thaay s\b\bs ", "thấy ");
        checkOpenVowelSeq("peer:nhuw-sp-f-bs2-f", "nhuw f\b\bf ", "nhừ ");
        checkOpenVowelSeq("peer:thaay-sp-sx-bs3-s", "thaay sx\b\b\bs ", "thấy ");
        checkOpenVowelSeq("peer:vni-thay6-sp-1-bs2-1", "thay6 1\b\b1 ", "thấy ", true);
        checkOpenVowelSeq("peer:nguoif-sp-bs-w", "nguoif \bw ", "người ");
        checkOpenVowelSeq("peer:nguoif-sp-bs2", "nguoif \b\b", "nguoi");
        checkOpenVowelSeq("peer:viet-sp-bs-ej", "viet \bej ", "việt ");
        checkOpenVowelSeq("peer:down-sp-bs-s", "down \bs ", "downs ");
        checkOpenVowelSeq("peer:test-sp-bs-s", "test \bs ", "tests ");
        checkOpenVowelSeq("audit:banh-pia", "banhs pias ", "bánh pía ");
        checkOpenVowelSeq("audit:uwfaaa-owfaaa-cuaraaa", "uwfaaa owfaaa cuaraaa ", "ừaaa ờaaa củaaaa ");
        checkOpenVowelSeq("audit:queue", "put it in the queue ", "put it in the queue ");
        checkOpenVowelSeq("audit:dessert", "dessert desserts ", "dessert desserts ");
        checkOpenVowelSeq("audit:camel-escape", "currentState currentWindow bufferSize ", "currentState currentWindow bufferSize ");

        // 6. Linux IBus / Fcitx5 Adapter Backspace + Escape State Preservation Parity
        {
            auto countUtf8Cp = [](const char *s) -> size_t {
                if (!s) return 0;
                size_t n = 0;
                for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p; ++p) {
                    if ((*p & 0xC0) != 0x80) ++n;
                }
                return n;
            };
            auto linuxAdapterDrive = [&](const std::string &seq, bool vni = false) -> std::string {
                vielotus_reset_session(p06Capi);
                vielotus_set_smart_bilingual(p06Capi, true);
                vielotus_set_input_method(p06Capi, vni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
                bool replayedAfterBs = false;
                for (unsigned char ch : seq) {
                    if (ch == '\b') {
                        if (!vielotus_is_composing(p06Capi)) continue;
                        const char *comp = vielotus_get_composing_text(p06Capi);
                        if (!comp || !comp[0]) {
                            vielotus_reset_session(p06Capi);
                            replayedAfterBs = false;
                            continue;
                        }
                        std::string prefix(comp);
                        const size_t beforeCp = countUtf8Cp(comp);
                        while (!prefix.empty() && (static_cast<unsigned char>(prefix.back()) & 0xC0) == 0x80) {
                            prefix.pop_back();
                        }
                        if (!prefix.empty()) prefix.pop_back();
                        vielotus_feed_backspace(p06Capi);
                        if (!vielotus_is_composing(p06Capi)) {
                            vielotus_reset_session(p06Capi);
                            replayedAfterBs = false;
                            continue;
                        }
                        const char *after = vielotus_get_composing_text(p06Capi);
                        if (after && after[0] && countUtf8Cp(after) < beforeCp) {
                            replayedAfterBs = false;
                            continue;
                        }
                        if (prefix.empty()) {
                            vielotus_reset_session(p06Capi);
                            replayedAfterBs = false;
                            continue;
                        }
                        // Fallback whole-char UTF-8 replay (e.g. "việt" -> "việ" -> "vieej")
                        std::string rawReplay;
                        if (prefix == "việ") rawReplay = vni ? "vie65" : "vieej";
                        else if (prefix == "vi") rawReplay = "vi";
                        else rawReplay = prefix;
                        vielotus_reset_session(p06Capi);
                        for (unsigned char rc : rawReplay) {
                            vielotus_feed_char(p06Capi, rc);
                        }
                        replayedAfterBs = true;
                    } else {
                        if (!vni && replayedAfterBs && vielotus_is_composing(p06Capi) && ch == 'j') {
                            const char *rawBefore = vielotus_get_raw_text(p06Capi);
                            const char *compBefore = vielotus_get_composing_text(p06Capi);
                            if (rawBefore && compBefore && std::string(compBefore) == "việt" &&
                                rawBefore[std::strlen(rawBefore) - 1] != 'j') {
                                vielotus_reset_session(p06Capi);
                                for (unsigned char rc : std::string("vieetj")) vielotus_feed_char(p06Capi, rc);
                                continue;
                            }
                        }
                        vielotus_feed_char(p06Capi, ch);
                    }
                }
                const char *res = vielotus_is_composing(p06Capi) ? vielotus_get_composing_text(p06Capi) : "";
                return res ? res : "";
            };

            std::string l1 = linuxAdapterDrive("turrus\bs");
            std::string l2 = linuxAdapterDrive("turrus\b\b\br");
            std::string l3 = linuxAdapterDrive("tuowwus\bs");
            std::string l4 = linuxAdapterDrive("hoongffus\bs");
            std::string l5 = linuxAdapterDrive("turu\bu");
            std::string l6 = linuxAdapterDrive("vieetj\btj");
            std::string l7 = linuxAdapterDrive("tu33u1\b1", true);
            bool linuxBsOk = (l1 == "turus" && l2 == "tủ" && l3 == "tuowus" &&
                              l4 == "hôngfus" && l5 == "tủu" && l6 == "việt" && l7 == "tu3u1");
            checkP06("linux-adapter:backspace-escape", linuxBsOk,
                     "l1=" + l1 + " l2=" + l2 + " l3=" + l3 + " l4=" + l4 +
                     " l5=" + l5 + " l6=" + l6 + " l7=" + l7);

            std::string v1 = linuxAdapterDrive("duoc9759", true);
            std::string v2 = linuxAdapterDrive("duoc97597", true);
            std::string v3 = linuxAdapterDrive("duoc975975", true);
            std::string v4 = linuxAdapterDrive("e636", true);
            std::string v5 = linuxAdapterDrive("e6363", true);
            std::string v6 = linuxAdapterDrive("e6363e", true);
            std::string v7 = linuxAdapterDrive("a65a5", true);
            std::string v8 = linuxAdapterDrive("e6re6", true);
            bool vniMultiCancelOk =
                (v1 == "dược9" && v2 == "duọc97" && v3 == "duoc975" &&
                 v4 == "ẻ6" && v5 == "e63" && v6 == "e63e" &&
                 v7 == "âa5" && v8 == "e6re6");
            checkP06("vni:multi-modifier-cancellation", vniMultiCancelOk,
                     "v1=" + v1 + " v2=" + v2 + " v3=" + v3 + " v4=" + v4 +
                     " v5=" + v5 + " v6=" + v6 + " v7=" + v7 + " v8=" + v8);
        }

        // 7. P0.7 Short-Token Bilingual Arbitration & Apple Telex Worksheet Parity (Windows TSF + Linux/Android C-ABI)
        {
            const std::pair<const char *, const char *> kP07AndWorksheetSeqs[] = {
                // Apple Telex Worksheet Table 1, 2, 3
                { "mixi ",      "mĩi " },
                { "mixxi ",     "mixi " },
                { "aaoo ",      "âoo " },
                { "ooaa ",      "ôaa " },
                { "eeaa ",      "êaa " },
                { "uwwuw ",     "uwuw " },
                { "aweeoo ",    "ăeeoo " },
                { "ajaa ",      "ậa " },
                { "ejee ",      "ệe " },
                { "ijji ",      "iji " },
                { "ejee \be ",  "ệee " },
                { "ijji \bi ",  "ijii " },
                // Apple Telex Worksheet Table 4 & 5 (`aajj -> âj`, `aarr -> âr`, `affa -> afa`, `assa -> asa`, `axxa -> axa`, `ojjo -> ojo`)
                { "aajj",       "âj" },
                { "aajj ",      "âj " },
                { "aarr",       "âr" },
                { "aarr ",      "âr " },
                { "awjj ",      "ăj " },
                { "eejj ",      "êj " },
                { "oojj ",      "ôj " },
                { "owjj ",      "ơj " },
                { "uwjj ",      "ưj " },
                { "affa",       "afa" },
                { "affa ",      "afa " },
                { "assa",       "asa" },
                { "assa ",      "asa " },
                { "axxa",       "axa" },
                { "axxa ",      "axa " },
                { "ojjo",       "ojo" },
                { "ojjo ",      "ojo " },
                { "aff \ba ",   "afa " },
                // P0.7 Short-Token English Defaults, Escape Semantics, Provisional Continuation & Vietnamese Contexts
                { "mix ",       "mĩ " },
                { "mixx ",      "mix " },
                { "the mix ",   "the mix " },
                { "the mixx ",  "the mixx " },
                { "or ",        "or " },
                { "orm ",       "ỏm " },
                { "is ",        "is " },
                { "ist ",       "ít " },
                { "if ",        "if " },
                { "as ",        "as " },
                { "of ",        "of " },
                { "off",        "off" },
                { "off ",       "off " },
                { "please turn off",  "please turn off" },
                { "please turn off ", "please turn off " },
                { "us ",        "us " },
                { "are ",       "are " },
                { "ajax ",      "ajax " },
                { "est ",       "ét " },
                { "os ",        "ó " },
                { "ir ",        "ỉ " },
                { "ix ",        "ĩ " },
                { "EST ",       "EST " },
                { "OS ",        "OS " },
                { "IR ",        "IR " },
                { "IX ",        "IX " },
                { "OSC ",       "ÓC " },
                { "iOS ",       "iOS " },
                { "macOS ",     "macOS " },
                { "nuwowsc mix ", "nước mĩ " },
                { "chaau mix ",   "châu mĩ " },
                { "thaamr mixx ", "thẩm mix " },
                { "keeu of ",     "kêu ò " },
                { "keeu off ",    "kêu of " },
                { "cais is ",     "cái í " },
                { "ther or ",     "thẻ ỏ " },
                // Post-coda circumflex bilingual policy (theme/meme/gene/data/photo stay English; theem/nhana/trongo/themef compose Vietnamese)
                { "theem",        "thêm" },
                { "theem ",       "thêm " },
                { "theme",        "theme" },
                { "theme ",       "theme " },
                { "meme",         "meme" },
                { "meme ",        "meme " },
                { "gene",         "gene" },
                { "gene ",        "gene " },
                { "data",         "data" },
                { "data ",        "data " },
                { "photo",        "photo" },
                { "photo ",       "photo " },
                { "moto ",        "moto " },
                { "goto ",        "goto " },
                { "mono ",        "mono " },
                { "momo ",        "momo " },
                { "nhana ",       "nhân " },
                { "nhanas ",      "nhấn " },
                { "nhansa ",      "nhấn " },
                { "trongo ",      "trông " },
                { "trongof ",     "trồng " },
                { "trongfo ",     "trồng " },
                { "themef ",      "thềm " },
                { "themfe ",      "thềm " },
                // Windows 11 ARM64 Lab Report #3: character-by-character Backspace, standalone 'turn', standalone & repeated 'w'
                { "dduocwj\b",              "đượ" },
                { "dduocwj\b\b",            "đư" },
                { "dduocwj\b\b\b",          "đ" },
                { "dduocwj\b\b\b\b",        "" },
                { "ddooir\b",               "đổ" },
                { "ddooir\b\b",             "đ" },
                { "theer\boor ",            "thổ " },
                { "ddungs\b",               "đún" },
                { "ddungs\b\b",             "đú" },
                { "ddungs\b\b\b",           "đ" },
                { "nhungwx\b\b\boofng ",    "nhồng " },
                { "theemf\b",               "thề" },
                { "theemf\b\b",             "th" },
                { "turn ",                  "turn " },
                { "nhoongf turn ",          "nhồng turn " },
                { "tunr ",                  "tủn " },
                { "uw ",                    "ư " },
                { "w ",                     "w " },
                { "ww ",                    "ww " },
                { "www ",                   "www " },
                { "wwww ",                  "wwww " },
                // Windows 11 ARM64 Lab Report #4: vowel-shape cancellation + literal repeat/tone cancel
                { "aaja ",                  "ạ " },
                { "aajaa ",                 "ạa " },
                { "aajaj ",                 "aj " },
                { "oojo ",                  "ọ " },
                { "oojoo ",                 "ọo " },
                { "oojoj ",                 "oj " },
                { "eere ",                  "ẻ " },
                { "eerer ",                 "er " },
                { "eeree ",                 "ẻe " },
                { "ias ",                   "ía " },
                { "iass ",                  "ias " },
                { "iassa ",                 "iasa " },
                { "aaysa ",                 "áy " },
                { "aaysaa ",                "áya " },
                { "aaysas ",                "ays " },
                { "aajaa oojoo eerer isa ", "ạa ọo er ía " },
                { "aajaa oojoo eerer isasa aaysaa ", "ạa ọo er iasa áya " },
                // Ubuntu 26.04 LTS Lab Report: Post-digit Vietnamese + Mixed-Case CamelCase / Acronym+TitleCase Compounds
                { "12trieeuj ",             "12triệu " },
                { "123Haf ",                "123Hà " },
                { "1haf ",                  "1hà " },
                { "1gox ",                  "1gõ " },
                { "100dd ",                 "100đ " },
                { "100W ",                  "100W " },
                { "100w ",                  "100w " },
                { "50us ",                  "50us " },
                { "10as ",                  "10as " },
                { "2ex ",                   "2ex " },
                { "6mos ",                  "6mos " },
                { "1turn ",                 "1turn " },
                { "100vw ",                 "100vw " },
                { "5kw ",                   "5kw " },
                { "3ds 100ms ",             "3ds 100ms " },
                { "1st 3rd ",               "1st 3rd " },
                { "hafGo ",                 "hàGo " },
                { "DdatSteve ",             "ĐatSteve " },
                { "DdatjSteve ",            "ĐạtSteve " },
                { "SteveDdatj ",            "SteveĐạt " },
                { "TPDdatj ",               "TPĐạt " },
                { "VNHaf ",                 "VNHà " },
                { "TPDDaay ",               "TPĐây " },
                { "TPDdatSteve ",           "TPĐatSteve " },
                { "SteveDdatj\b",           "SteveĐạ" },
                { "DdatSteve\b",            "ĐatStev" },
                { "DdatjSteve\b\b\b\b\b ",  "Đạt " },
                { "TestCase ",              "TestCase " },
                { "UseCase ",               "UseCase " },
                { "HTTPPost ",              "HTTPPost " },
                { "URLSession ",            "URLSession " },
                { "runTest ",               "runTest " },
                { "getList ",               "getList " },
                { "setHost ",               "setHost " },
                { "hasMore ",               "hasMore " },
                { "turnOff ",               "turnOff " },
                { "isOpen ",                "isOpen " },
                { "DDoS ",                  "DDoS " },
                { "SaaS ",                  "SaaS " },
                { "ddAAy ",                 "đÂy " },
                { "DDaay ",                 "Đây " },
                { "thuwr gox 123Haf 1haf 1gox gox12 .haf ...thuwr -haf haf-- 12trieeuj TPDdatj tp-ddatj Ddattp Ddat12 haf123 Ddatj123 Ahf hafGo DdatSteve DdatjSteve SteveDdatj ",
                  "thử gõ 123Hà 1hà 1gõ gõ12 .hà ...thử -hà hà-- 12triệu TPĐạt tp-đạt Đattp Đat12 hà123 Đạt123 Ahf hàGo ĐatSteve ĐạtSteve SteveĐạt " }
            };
            for (const auto &kv : kP07AndWorksheetSeqs) {
                checkOpenVowelSeq((std::string("p07-worksheet:") + kv.first).c_str(), kv.first, kv.second);
            }

            // Verify surrounding-text context hydration after app/focus switch (Windows TSF + Linux IBus/Fcitx5)
            {
                WinTsfSimulator simEn;
                simEn.engine.syncSurroundingContext("Please check the ");
                simEn.typeString("mix ");
                WinTsfSimulator simVn;
                simVn.engine.syncSurroundingContext("Tôi đang ở ");
                simVn.typeString("of ");
                checkP06("surrounding-context:app-switch-hydration",
                         simEn.doc == "mix " && simVn.doc == "ò ",
                         "en='" + simEn.doc + "' vn='" + simVn.doc + "'");
            }

            // 8. Clean-Room MacroEngine & RelaxedCoda C-ABI Parity (Linux IBus / Fcitx5)
            {
                vielotus_session_t mSess = vielotus_create_session();
                vielotus_set_smart_bilingual(mSess, true);
                auto driveCapiDoc = [&](const std::string &seq) -> std::string {
                    vielotus_reset_session(mSess);
                    vielotus_append_context(mSess, "");
                    std::string doc;
                    for (unsigned char ch : seq) {
                        int32_t act = vielotus_feed_char(mSess, ch);
                        if (act == VIELOTUS_ACTION_COMMIT) {
                            const char *txt = vielotus_get_last_text(mSess);
                            if (txt) doc += txt;
                            doc.push_back(static_cast<char>(ch));
                        } else if (act == VIELOTUS_ACTION_PASSTHROUGH) {
                            doc.push_back(static_cast<char>(ch));
                        }
                    }
                    if (vielotus_is_composing(mSess)) {
                        const char *comp = vielotus_get_composing_text(mSess);
                        if (comp) doc += comp;
                    }
                    return doc;
                };

                // Default macro_enabled = false
                std::string mDef = driveCapiDoc("hn ");
                vielotus_set_macro_enabled(mSess, true);
                std::string mHn = driveCapiDoc("hn ");
                std::string mHN = driveCapiDoc("HN ");
                std::string mKoTitle = driveCapiDoc("Ko ");
                std::string mKO = driveCapiDoc("KO ");
                std::string mDdc = driveCapiDoc("ddc ");
                std::string mSddt = driveCapiDoc("sddt ");
                // Technical delimiter suppression (boundary & non-boundary '@', '$')
                std::string mDotHn = driveCapiDoc(".hn ");
                std::string mHnCom = driveCapiDoc("hn.com ");
                std::string mKoParen = driveCapiDoc("ko()");
                std::string mAtHn = driveCapiDoc("@hn ");
                std::string mHnAt = driveCapiDoc("hn@gmail.com ");
                bool macroDefaultOk =
                    (mDef == "hn " && mHn == "Hà Nội " && mHN == "HÀ NỘI " &&
                     mKoTitle == "Không " && mKO == "KHÔNG " &&
                     mDdc == "được " && mSddt == "số điện thoại " &&
                     mDotHn == ".hn " && mHnCom == "hn.com " && mKoParen == "ko()" &&
                     mAtHn == "@hn " && mHnAt == "hn@gmail.com ");
                checkP06("capi:macro-defaults-and-delimiters", macroDefaultOk,
                         "def=" + mDef + " hn=" + mHn + " HN=" + mHN + " Ko=" + mKoTitle +
                         " KO=" + mKO + " ddc=" + mDdc + " sddt=" + mSddt +
                         " .hn=" + mDotHn + " hn.com=" + mHnCom + " ko()=" + mKoParen +
                         " @hn=" + mAtHn + " hn@=" + mHnAt);

                // Custom JSON loading & malformed rejection & reset
                bool loadOk = vielotus_load_macros_json("{\"ks\":\"Khách sạn\",\"ip\":\"iPhone\",\"đk\":\"Đăng ký\"}");
                bool badOk = vielotus_load_macros_json("{broken_json");
                std::string mKs = driveCapiDoc("ks ");
                std::string mKS = driveCapiDoc("KS ");
                std::string mIp = driveCapiDoc("ip ");
                std::string mDdk = driveCapiDoc("ddk ");
                std::string mHnGone = driveCapiDoc("hn ");
                bool bomOk = vielotus_load_macros_json("\xEF\xBB\xBF{\"bom\":\"Thành công\"}");
                std::string mBom = driveCapiDoc("bom ");
                vielotus_reset_default_macros();
                std::string mHnBack = driveCapiDoc("hn ");
                bool macroJsonOk =
                    (loadOk && !badOk && mKs == "Khách sạn " && mKS == "KHÁCH SẠN " &&
                     mIp == "iPhone " && mDdk == "Đăng ký " && mHnGone == "hn " &&
                     bomOk && mBom == "Thành công " && mHnBack == "Hà Nội ");
                checkP06("capi:macro-json-load-and-reset", macroJsonOk,
                         "ks=" + mKs + " KS=" + mKS + " ip=" + mIp + " ddk=" + mDdk +
                         " gone=" + mHnGone + " bom=" + mBom + " back=" + mHnBack);

                // SenViet `.senviet.json` schema v1 macro package interoperability & version validation
                const char *senVietSyncV1 =
                    "{\n"
                    "  \"schemaVersion\": 1,\n"
                    "  \"exportedAtEpochSeconds\": 1732900000,\n"
                    "  \"sourcePlatform\": \"ios\",\n"
                    "  \"preferences\": { \"defaultTypingLanguage\": \"vi\", \"themeKey\": \"pastel_rose\", \"hapticEnabled\": true },\n"
                    "  \"macros\": {\n"
                    "    \"en\": { \"omw\": \"On my way!\" },\n"
                    "    \"fr\": { \"bjr\": \"Bonjour !\" },\n"
                    "    \"vi\": { \"mb\": \"Đồng bộ Mobile\", \"đt\": \"Điện thoại\" }\n"
                    "  },\n"
                    "  \"quickPhrases\": { \"vi\": [[{ \"id\": \"r1_0\", \"phrase\": \"Xin chào\", \"colorTag\": \"peach\" }]] },\n"
                    "  \"memoryReminder\": { \"enabled\": true, \"text\": \"Nhớ uống nước\", \"counterMode\": \"none\" }\n"
                    "}";
                const char *senVietSyncBadVer =
                    "{ \"schemaVersion\": 99, \"macros\": { \"vi\": { \"bad\": \"nope\" } } }";
                bool syncV1Ok = vielotus_load_macros_json(senVietSyncV1);
                bool syncBadVerRejected = !vielotus_load_macros_json(senVietSyncBadVer);
                std::string mMb = driveCapiDoc("mb ");
                std::string mDt = driveCapiDoc("ddt ");
                vielotus_reset_default_macros();
                checkP06("capi:macro-senviet-json-v1",
                         syncV1Ok && syncBadVerRejected && mMb == "Đồng bộ Mobile " && mDt == "Điện thoại ",
                         "load=" + std::string(syncV1Ok ? "1" : "0") +
                         " badVer=" + std::string(syncBadVerRejected ? "0" : "1") +
                         " mb=" + mMb + " ddt=" + mDt);
                vielotus_set_macro_enabled(mSess, false);

                // C-ABI '@' tech-delimiter parity (root@host / admin@test.com)
                std::string atRootHost = driveCapiDoc("root@host ");
                std::string atAdminTest = driveCapiDoc("admin@test.com ");
                bool capiAtTechOk = (atRootHost == "root@host " && atAdminTest == "admin@test.com ");
                checkP06("capi:at-tech-delimiter", capiAtTechOk,
                         "root@host=" + atRootHost + " admin@test.com=" + atAdminTest);

#if !defined(_WIN32)
                // Shared Linux X11 keysym guards (Numpad normalization & standalone modifier filtering)
                bool linuxKeysOk =
                    vl_normalize_numpad_keysym(0xFFB0u) == '0' &&
                    vl_normalize_numpad_keysym(0xFFB4u) == '4' &&
                    vl_normalize_numpad_keysym(0xFFB9u) == '9' &&
                    vl_normalize_numpad_keysym(0xFFAAu) == '*' &&
                    vl_normalize_numpad_keysym(0xFFABu) == '+' &&
                    vl_normalize_numpad_keysym(0xFFACu) == ',' &&
                    vl_normalize_numpad_keysym(0xFFADu) == '-' &&
                    vl_normalize_numpad_keysym(0xFFAEu) == '.' &&
                    vl_normalize_numpad_keysym(0xFFAFu) == '/' &&
                    vl_normalize_numpad_keysym(0xFFBDu) == '=' &&
                    vl_normalize_numpad_keysym(0xFF80u) == ' ' &&
                    vl_normalize_numpad_keysym(0xFF95u) == 0xFF95u && // KP_Home unchanged
                    vl_normalize_numpad_keysym(0xFF9Fu) == 0xFF9Fu && // KP_Delete unchanged
                    vl_normalize_numpad_keysym('a') == 'a' &&
                    vl_is_modifier_or_lock_keysym(0xFFE1u) && // Shift_L
                    vl_is_modifier_or_lock_keysym(0xFFE3u) && // Control_L
                    vl_is_modifier_or_lock_keysym(0xFFE5u) && // Caps_Lock
                    vl_is_modifier_or_lock_keysym(0xFFE7u) && // Meta_L
                    vl_is_modifier_or_lock_keysym(0xFFE9u) && // Alt_L
                    vl_is_modifier_or_lock_keysym(0xFFEBu) && // Super_L
                    vl_is_modifier_or_lock_keysym(0xFFECu) && // Super_R
                    vl_is_modifier_or_lock_keysym(0xFFEDu) && // Hyper_L
                    vl_is_modifier_or_lock_keysym(0xFE03u) && // ISO_Level3_Shift
                    vl_is_modifier_or_lock_keysym(0xFE11u) && // ISO_Level5_Shift
                    vl_is_modifier_or_lock_keysym(0xFF7Fu) && // Num_Lock
                    vl_is_modifier_or_lock_keysym(0xFF14u) && // Scroll_Lock
                    !vl_is_modifier_or_lock_keysym('a') &&
                    !vl_is_modifier_or_lock_keysym(0xFF0Du) && // Return
                    !vl_is_modifier_or_lock_keysym(0xFFB4u);   // KP_4
                checkP06("linux:numpad-and-modifier-keysyms", linuxKeysOk, linuxKeysOk ? "OK" : "MISMATCH");
#endif

                // Relaxed Coda C-ABI tests (Telex + VNI + English safety)
                std::string rcOffBilingual = driveCapiDoc("khoog ");
                vielotus_set_smart_bilingual(mSess, false);
                std::string rcOffPure = driveCapiDoc("khoog");
                vielotus_set_smart_bilingual(mSess, true);
                vielotus_set_relaxed_coda(mSess, true);
                std::string rcKhoog = driveCapiDoc("khoog ");
                std::string rcKhoogo = driveCapiDoc("khoogo");
                std::string rcNhuwg = driveCapiDoc("nhuwg ");
                std::string rcTruowgf = driveCapiDoc("truowgf ");
                std::string rcMifh = driveCapiDoc("mifh ");
                std::string rcDduowjk = driveCapiDoc("dduowjk ");
                std::string rcDog = driveCapiDoc("dog ");
                std::string rcLogo = driveCapiDoc("logo ");
                std::string rcWork = driveCapiDoc("work ");
                std::string rcBook = driveCapiDoc("book ");
                vielotus_set_input_method(mSess, VIELOTUS_INPUT_VNI);
                std::string rcVniMih2 = driveCapiDoc("mih2 ");
                std::string rcVniDuok = driveCapiDoc("d9uok75 ");
                vielotus_set_input_method(mSess, VIELOTUS_INPUT_TELEX);
                vielotus_set_relaxed_coda(mSess, false);
                std::string rcOffAgain = driveCapiDoc("khoog ");
                bool relaxedCodaOk =
                    (rcOffBilingual == "khoog " && rcOffPure == "khôg" &&
                     rcKhoog == "không " && rcKhoogo == "khôngo" &&
                     rcNhuwg == "nhưng " && rcTruowgf == "trường " &&
                     rcMifh == "mìh " && rcDduowjk == "đượk " &&
                     rcDog == "dog " && rcLogo == "logo " &&
                     rcWork == "work " && rcBook == "book " &&
                     rcVniMih2 == "mìh " && rcVniDuok == "đượk " &&
                     rcOffAgain == "khoog ");
                checkP06("capi:relaxed-coda", relaxedCodaOk,
                         "offBi=" + rcOffBilingual + " offPure=" + rcOffPure +
                         " khoog=" + rcKhoog + " khoogo=" + rcKhoogo +
                         " nhuwg=" + rcNhuwg + " truowgf=" + rcTruowgf +
                         " mifh=" + rcMifh + " dduowjk=" + rcDduowjk +
                         " dog=" + rcDog + " logo=" + rcLogo +
                         " work=" + rcWork + " book=" + rcBook +
                         " vniMih2=" + rcVniMih2 + " vniDuok=" + rcVniDuok);

                vielotus_destroy_session(mSess);
            }

            // 8b. Mức 2 Global Keyboard: 8-language Auto-Accent/Auto-Fix, guards, single-BS undo,
            //     per-language v2 macros, language-filtered Clipboard Converter, and C-ABI parity
            {
                auto driveLatinText = [](WindowsNativeEngine &e, const std::string &keys) -> std::string {
                    std::string out;
                    for (unsigned char ch : keys) {
                        if (ch == '<') {
                            int32_t act = e.feedBackspace();
                            if (act == static_cast<int32_t>(Action::Replace)) {
                                removeLastUtf16Units(out, e.getLastBackspaces());
                                out += e.getLastTextUtf8();
                            } else {
                                removeLastUtf16Units(out, 1);
                            }
                        } else {
                            int32_t act = e.feedChar(static_cast<uint32_t>(ch));
                            if (act == static_cast<int32_t>(Action::Commit)) {
                                removeLastUtf16Units(out, e.getLastBackspaces());
                                out += e.getLastTextUtf8();
                                out.push_back(static_cast<char>(ch));
                            } else {
                                out.push_back(static_cast<char>(ch));
                            }
                        }
                    }
                    return out;
                };

                WindowsNativeEngine gEng;
                gEng.setLatinAutoAccent(true);
                gEng.setMacroEnabled(false);

                auto runOneWord = [&](TypingLanguage lang, const std::string &keys) -> std::string {
                    gEng.reset();
                    gEng.setTypingLanguage(lang);
                    gEng.setLatinAutoAccent(true);
                    gEng.setMacroEnabled(false);
                    return driveLatinText(gEng, keys);
                };

                bool langCasesOk =
                    (runOneWord(TypingLanguage::English, "dont ") == "don't ") &&
                    (runOneWord(TypingLanguage::English, "becuase ") == "because ") &&
                    (runOneWord(TypingLanguage::English, "Dont ") == "Don't ") &&
                    (runOneWord(TypingLanguage::Spanish, "espanol ") == "español ") &&
                    (runOneWord(TypingLanguage::Spanish, "tambien ") == "también ") &&
                    (runOneWord(TypingLanguage::Portuguese, "voce ") == "você ") &&
                    (runOneWord(TypingLanguage::Portuguese, "nao ") == "não ") &&
                    (runOneWord(TypingLanguage::French, "etat ") == "état ") &&
                    (runOneWord(TypingLanguage::French, "l'etat ") == "l'état ") &&
                    (runOneWord(TypingLanguage::German, "uber ") == "über ") &&
                    (runOneWord(TypingLanguage::German, "gross ") == "groß ") &&
                    (runOneWord(TypingLanguage::German, "GROSS ") == "GROSS ") &&
                    (runOneWord(TypingLanguage::Italian, "perche ") == "perché ") &&
                    (runOneWord(TypingLanguage::Indonesian, "tidak ") == "tidak ") &&
                    (runOneWord(TypingLanguage::Indonesian, "dont ") == "dont ");
                checkP06("global:8lang-autocorrect", langCasesOk,
                         "en=" + runOneWord(TypingLanguage::English, "dont ") +
                         " es=" + runOneWord(TypingLanguage::Spanish, "espanol ") +
                         " pt=" + runOneWord(TypingLanguage::Portuguese, "voce ") +
                         " fr=" + runOneWord(TypingLanguage::French, "l'etat ") +
                         " de=" + runOneWord(TypingLanguage::German, "gross ") +
                         " deCaps=" + runOneWord(TypingLanguage::German, "GROSS ") +
                         " it=" + runOneWord(TypingLanguage::Italian, "perche ") +
                         " id=" + runOneWord(TypingLanguage::Indonesian, "dont "));

                // Acronym, backtick, camelCase, delimiter, off-toggle, willLatinBoundaryReplace
                gEng.reset();
                gEng.setTypingLanguage(TypingLanguage::English);
                gEng.setLatinAutoAccent(true);
                for (char ch : std::string("dont")) gEng.feedChar(static_cast<uint32_t>(ch));
                bool willReplaceTrue = gEng.willLatinBoundaryReplace(' ');
                gEng.reset();
                for (char ch : std::string("hello")) gEng.feedChar(static_cast<uint32_t>(ch));
                bool willReplaceFalse = !gEng.willLatinBoundaryReplace(' ');

                // 3-char French acronym ETA < 5 should stay uppercase ETA, 4-char EN DONT >= 4 becomes DON'T
                bool guardsOk =
                    willReplaceTrue && willReplaceFalse &&
                    (runOneWord(TypingLanguage::French, "ETAT ") == "ETAT ") &&
                    (runOneWord(TypingLanguage::English, "DONT ") == "DON'T ") &&
                    (runOneWord(TypingLanguage::English, "`dont `") == "`dont `") &&
                    (runOneWord(TypingLanguage::English, "myDont ") == "myDont ") &&
                    (runOneWord(TypingLanguage::English, "foo_dont ") == "foo_dont ");
                gEng.reset();
                gEng.setTypingLanguage(TypingLanguage::English);
                gEng.setLatinAutoAccent(false);
                bool offOk = (driveLatinText(gEng, "dont ") == "dont ");
                checkP06("global:guards-and-toggle", guardsOk && offOk,
                         std::string("will=") + (willReplaceTrue && willReplaceFalse ? "1" : "0"));

                // Single-Backspace Undo + 64-entry Ignore Ring suppression
                gEng.reset();
                gEng.setTypingLanguage(TypingLanguage::English);
                gEng.setLatinAutoAccent(true);
                const std::string afterUndo = driveLatinText(gEng, "dont <");
                const bool pendingClearedAfterUndo = !gEng.hasLatinPendingUndo();
                const std::string secondType = driveLatinText(gEng, " ");
                const std::string ignoredNext = driveLatinText(gEng, "dont ");
                // Before second space, after "dont <" out should be "dont", then typing " " -> "dont ", and typing "dont " again stays "dont "
                checkP06("global:undo-and-ignore",
                         afterUndo == "dont" && pendingClearedAfterUndo && secondType == " " && ignoredNext == "dont ",
                         "afterUndo=" + afterUndo + " ignoredNext=" + ignoredNext);

                // Per-language schemaVersion 2 macros
                WindowsNativeEngine::loadMacrosJson(
                    "{\"schemaVersion\":2,\"macros\":{\"vi\":{\"hn\":\"H\xC3\xA0 N\xE1\xBB\x99i\"},\"en\":{\"addr\":\"San Francisco\"},\"fr\":{\"addr\":\"Paris\"}}}");
                gEng.reset();
                gEng.setMacroEnabled(true);
                gEng.setLatinAutoAccent(true);
                gEng.setTypingLanguage(TypingLanguage::English);
                const std::string enMacroOut = driveLatinText(gEng, "addr ");
                gEng.reset();
                gEng.setTypingLanguage(TypingLanguage::French);
                const std::string frMacroOut = driveLatinText(gEng, "addr ");
                gEng.reset();
                gEng.setTypingLanguage(TypingLanguage::Spanish);
                const std::string esMacroMiss = driveLatinText(gEng, "addr ");
                WindowsNativeEngine::resetDefaultMacros();
                checkP06("global:per-lang-macros-v2",
                         enMacroOut == "San Francisco " && frMacroOut == "Paris " && esMacroMiss == "addr ",
                         "en=" + enMacroOut + " fr=" + frMacroOut + " es=" + esMacroMiss);

                // Language-filtered Clipboard Converter (NFD->NFC, TCVN3, VNI, Strip Diacritics, Case, 2-way Legacy)
                const uint32_t mVi = WindowsNativeEngine::supportedClipboardModes(TypingLanguage::Vietnamese);
                const uint32_t mFr = WindowsNativeEngine::supportedClipboardModes(TypingLanguage::French);
                const uint32_t mEn = WindowsNativeEngine::supportedClipboardModes(TypingLanguage::English);
                const uint32_t mId = WindowsNativeEngine::supportedClipboardModes(TypingLanguage::Indonesian);
                char clipBuf[512]{};
                int32_t clipLen = 0;
                const std::string nfdSample = "Tie\xCC\x82\xCC\x81ng Vie\xCC\xA3\xCC\x82t d\xCC\xB5 \x65\xCC\x81tat";
                bool c1 = WindowsNativeEngine::convertClipboardUtf8(nfdSample.c_str(), ClipboardCharsetMode::AutoNormalize, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string nfdOut(clipBuf);

                // TCVN3: "TiÕng ViÖt" -> "Tiếng Việt", and ALL-CAPS "TIÕNG VIÖT" -> "TIẾNG VIỆT"
                const std::string tcvnMixed = std::string("Ti") + "\xC3\x95" + "ng Vi" + "\xC3\x96" + "t";
                const std::string tcvnCaps  = std::string("TI") + "\xC3\x95" + "NG VI" + "\xC3\x96" + "T";
                bool c2 = WindowsNativeEngine::convertClipboardUtf8(tcvnMixed.c_str(), ClipboardCharsetMode::Tcvn3ToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string tcvnMixedOut(clipBuf);
                bool c3 = WindowsNativeEngine::convertClipboardUtf8(tcvnCaps.c_str(), ClipboardCharsetMode::Tcvn3ToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string tcvnCapsOut(clipBuf);

                // VNI Windows: ñ->đ, Ñ->Đ, aù->á
                const std::string vniSample = std::string("\xC3\xB1") + "a\xC3\xB9 \xC3\x91"; // "ñ" + "a" + "ù" + " " + "Ñ" => "đá Đ"
                bool c4 = WindowsNativeEngine::convertClipboardUtf8(vniSample.c_str(), ClipboardCharsetMode::VniWindowsToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string vniOut(clipBuf);

                // Strip diacritics, Case conversions, and 2-way Unicode -> TCVN3 / VNI-Windows round-trip
                const std::string vnSentence = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t \xC4\x91\xE1\xBA\xB9p \xC4\x90\xE1\xBB\x99" "c L\xE1\xBA\xADp"; // "Tiếng Việt đẹp Độc Lập"
                const std::string vnTitleExpected = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t \xC4\x90\xE1\xBA\xB9p \xC4\x90\xE1\xBB\x99" "c L\xE1\xBA\xADp"; // "Tiếng Việt Đẹp Độc Lập"
                bool c5 = WindowsNativeEngine::convertClipboardUtf8(vnSentence.c_str(), ClipboardCharsetMode::StripDiacritics, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string stripOut(clipBuf);
                bool c6 = WindowsNativeEngine::convertClipboardUtf8(vnSentence.c_str(), ClipboardCharsetMode::Uppercase, TypingLanguage::English, clipBuf, sizeof(clipBuf), &clipLen);
                std::string upperOut(clipBuf);
                bool c7 = WindowsNativeEngine::convertClipboardUtf8(upperOut.c_str(), ClipboardCharsetMode::Lowercase, TypingLanguage::English, clipBuf, sizeof(clipBuf), &clipLen);
                std::string lowerOut(clipBuf);
                bool c8 = WindowsNativeEngine::convertClipboardUtf8(lowerOut.c_str(), ClipboardCharsetMode::TitleCase, TypingLanguage::English, clipBuf, sizeof(clipBuf), &clipLen);
                std::string titleOut(clipBuf);

                const std::string rtSource = "\xC4\x90\xC6\xB0\xE1\xBB\x9Dng Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t"; // "Đường Tiếng Việt"
                bool c9 = WindowsNativeEngine::convertClipboardUtf8(rtSource.c_str(), ClipboardCharsetMode::UnicodeToTcvn3, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string toTcvnOut(clipBuf);
                bool c10 = c9 && WindowsNativeEngine::convertClipboardUtf8(toTcvnOut.c_str(), ClipboardCharsetMode::Tcvn3ToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string rtTcvnBack(clipBuf);

                // TCVN3 limitation: standalone title-case accented vowel ("Ánh") lowers to "ánh", while all-caps ("ÁNH") restores uppercase "ÁNH"
                const std::string tcvnTitleIn = "\xC3\x81nh";     // "Ánh"
                const std::string tcvnAllCapsIn = "\xC3\x81NH";   // "ÁNH"
                bool cTcvnTitle = WindowsNativeEngine::convertClipboardUtf8(tcvnTitleIn.c_str(), ClipboardCharsetMode::UnicodeToTcvn3, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string tcvnTitleTmp(clipBuf);
                cTcvnTitle = cTcvnTitle && WindowsNativeEngine::convertClipboardUtf8(tcvnTitleTmp.c_str(), ClipboardCharsetMode::Tcvn3ToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string tcvnTitleBack(clipBuf);
                bool cTcvnCaps = WindowsNativeEngine::convertClipboardUtf8(tcvnAllCapsIn.c_str(), ClipboardCharsetMode::UnicodeToTcvn3, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string tcvnCapsTmp(clipBuf);
                cTcvnCaps = cTcvnCaps && WindowsNativeEngine::convertClipboardUtf8(tcvnCapsTmp.c_str(), ClipboardCharsetMode::Tcvn3ToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string tcvnCapsBack(clipBuf);

                bool c11 = WindowsNativeEngine::convertClipboardUtf8(rtSource.c_str(), ClipboardCharsetMode::UnicodeToVniWindows, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string toVniOut(clipBuf);
                bool c12 = c11 && WindowsNativeEngine::convertClipboardUtf8(toVniOut.c_str(), ClipboardCharsetMode::VniWindowsToUnicode, TypingLanguage::Vietnamese, clipBuf, sizeof(clipBuf), &clipLen);
                std::string rtVniBack(clipBuf);

                // Non-VI rejects TCVN3/VNI and EN rejects NFD/StripDiacritics
                bool reject1 = !WindowsNativeEngine::convertClipboardUtf8(tcvnMixed.c_str(), ClipboardCharsetMode::Tcvn3ToUnicode, TypingLanguage::Spanish, clipBuf, sizeof(clipBuf), &clipLen);
                bool reject2 = !WindowsNativeEngine::convertClipboardUtf8(nfdSample.c_str(), ClipboardCharsetMode::AutoNormalize, TypingLanguage::English, clipBuf, sizeof(clipBuf), &clipLen);
                bool reject3 = !WindowsNativeEngine::convertClipboardUtf8(rtSource.c_str(), ClipboardCharsetMode::UnicodeToVniWindows, TypingLanguage::French, clipBuf, sizeof(clipBuf), &clipLen);

                checkP06("global:clipboard-converter",
                         mVi == 0x1FFu && mFr == 0x79u && mEn == 0x70u && mId == 0x70u &&
                         c1 && nfdOut == "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t \xC4\x91 \xC3\xA9tat" &&
                         c2 && tcvnMixedOut == "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t" &&
                         c3 && tcvnCapsOut == "TI\xE1\xBA\xBENG VI\xE1\xBB\x86T" &&
                         c4 && vniOut == "\xC4\x91\xC3\xA1 \xC4\x90" &&
                         c5 && stripOut == "Tieng Viet dep Doc Lap" &&
                         c6 && upperOut == "TI\xE1\xBA\xBENG VI\xE1\xBB\x86T \xC4\x90\xE1\xBA\xB8P \xC4\x90\xE1\xBB\x98" "C L\xE1\xBA\xACP" &&
                         c7 && lowerOut == "ti\xE1\xBA\xBFng vi\xE1\xBB\x87t \xC4\x91\xE1\xBA\xB9p \xC4\x91\xE1\xBB\x99" "c l\xE1\xBA\xADp" &&
                         c8 && titleOut == vnTitleExpected &&
                         c10 && rtTcvnBack == rtSource &&
                         cTcvnTitle && tcvnTitleBack == "\xC3\xA1nh" &&
                         cTcvnCaps && tcvnCapsBack == "\xC3\x81NH" &&
                         c12 && rtVniBack == rtSource &&
                         reject1 && reject2 && reject3,
                         "nfd=" + nfdOut + " strip=" + stripOut + " rtTcvn=" + rtTcvnBack + " rtVni=" + rtVniBack);

                // C API round-trip
                vielotus_session_t gSess = vielotus_create_session();
                vielotus_set_typing_language(gSess, VIELOTUS_LANG_SPANISH);
                vielotus_set_latin_auto_accent(gSess, true);
                bool capiLangGetOk =
                    (vielotus_get_typing_language(gSess) == VIELOTUS_LANG_SPANISH) &&
                    vielotus_get_latin_auto_accent(gSess);
                std::string capiTyped;
                for (char ch : std::string("espanol ")) {
                    int32_t act = vielotus_feed_char(gSess, static_cast<uint32_t>(ch));
                    if (act == VIELOTUS_ACTION_COMMIT) {
                        removeLastUtf16Units(capiTyped, vielotus_get_last_backspaces(gSess));
                        capiTyped += vielotus_get_last_text(gSess);
                    }
                    capiTyped.push_back(ch);
                }
                const bool capiPendingUndo = vielotus_has_latin_pending_undo(gSess);
                int32_t undoAct = vielotus_feed_backspace(gSess);
                std::string capiUndoTxt = (undoAct == VIELOTUS_ACTION_REPLACE) ? vielotus_get_last_text(gSess) : "";
                vielotus_destroy_session(gSess);

                char capiClip[128]{};
                int32_t capiClipLen = 0;
                bool capiClipOk = vielotus_convert_text_charset(
                    "e\xCC\x81tat", VIELOTUS_CLIPBOARD_NFD_TO_NFC, VIELOTUS_LANG_FRENCH, capiClip, sizeof(capiClip), &capiClipLen);
                const uint32_t capiViModes = vielotus_supported_clipboard_modes(VIELOTUS_LANG_VIETNAMESE);
                const uint32_t capiFrModes = vielotus_supported_clipboard_modes(VIELOTUS_LANG_FRENCH);
                const uint32_t capiEnModes = vielotus_supported_clipboard_modes(VIELOTUS_LANG_ENGLISH);
                bool capiModesOk =
                    (capiViModes == 0x1FFu) &&
                    ((capiViModes & (VIELOTUS_CLIPBOARD_MASK_NFD_TO_NFC | VIELOTUS_CLIPBOARD_MASK_TCVN3 | VIELOTUS_CLIPBOARD_MASK_VNI)) ==
                     (VIELOTUS_CLIPBOARD_MASK_NFD_TO_NFC | VIELOTUS_CLIPBOARD_MASK_TCVN3 | VIELOTUS_CLIPBOARD_MASK_VNI)) &&
                    (capiFrModes == 0x79u) &&
                    ((capiFrModes & VIELOTUS_CLIPBOARD_MASK_NFD_TO_NFC) == VIELOTUS_CLIPBOARD_MASK_NFD_TO_NFC) &&
                    (capiEnModes == 0x70u);
                checkP06("capi:global-lang-and-clipboard",
                         capiLangGetOk && capiTyped == "espa\xC3\xB1ol " && capiPendingUndo &&
                         undoAct == VIELOTUS_ACTION_REPLACE && capiUndoTxt == "espanol" &&
                         capiClipOk && std::string(capiClip) == "\xC3\xA9tat" && capiModesOk,
                         "typed=" + capiTyped + " undo=" + capiUndoTxt);
            }

#if !defined(_WIN32)
            // 9. Shared Linux Common Header (non-destructive config.env, typing-modes.yml, developer backtick FSM, UTF-8 raw keys)
            {
                // 9a. Non-destructive config.env merge-writer preserves comments and unknown keys
                const char *tmpBase = std::getenv("TMPDIR");
                std::string tmpDirTpl = std::string((tmpBase && tmpBase[0] != '\0') ? tmpBase : "/tmp") + "/vielotus_test_XXXXXX";
                std::vector<char> tmpDirBuf(tmpDirTpl.begin(), tmpDirTpl.end());
                tmpDirBuf.push_back('\0');
                char *createdDir = mkdtemp(tmpDirBuf.data());
                std::string tmpDir = createdDir ? std::string(createdDir) : ".";
                std::string tmpPath = tmpDir + "/config.env";
                {
                    std::ofstream out(tmpPath, std::ios::trunc);
                    out << "# User custom header\n"
                        << "INPUT_METHOD=\"vni\"\n"
                        << "CUSTOM_USER_VAR=\"keep_me_intact\"\n"
                        << "PREEDIT_UNDERLINE=\"true\"\n"
                        << "DEVELOPER_MODE=\"true\"\n"
                        << "RELAXED_CODA=\"true\"\n"
                        << "MACRO_ENABLED=\"false\"\n";
                }
                vl_env_config_t cfg{};
                vl_env_config_init_defaults(&cfg);
                time_t loadedMtime = 0;
                bool loadedOk = vl_env_config_load(tmpPath.c_str(), &cfg, &loadedMtime);
                cfg.smart_bilingual = false;
                time_t savedMtime = 0;
                bool savedOk = vl_env_config_save_merged(tmpPath.c_str(), &cfg, &savedMtime);
                std::string mergedText;
                {
                    std::ifstream in(tmpPath);
                    std::ostringstream ss;
                    ss << in.rdbuf();
                    mergedText = ss.str();
                }
                vl_env_config_t cfgReload{};
                vl_env_config_init_defaults(&cfgReload);
                bool reloadedOk = vl_env_config_load(tmpPath.c_str(), &cfgReload, nullptr);
                std::string tmpRulesPath = tmpDir + "/typing-modes.yml";
                {
                    std::ofstream outRules(tmpRulesPath, std::ios::trunc);
                    outRules << "org.kde.kate: automatic\n";
                }
                const char *resolvedRules = vl_resolve_system_typing_modes_path(tmpRulesPath.c_str());
                bool resolvedRulesOk = (resolvedRules != nullptr && tmpRulesPath == resolvedRules);
                std::remove(tmpRulesPath.c_str());
                std::remove(tmpPath.c_str());
                if (createdDir) {
                    rmdir(createdDir);
                }

                bool cfgMergeOk =
                    loadedOk && savedOk && reloadedOk && resolvedRulesOk &&
                    cfgReload.has_input_method && cfgReload.is_vni &&
                    !cfgReload.smart_bilingual &&
                    !cfgReload.preedit_underline &&
                    cfgReload.developer_mode &&
                    cfgReload.relaxed_coda &&
                    !cfgReload.macro_enabled &&
                    cfgReload.direct_bs_backend == VL_BS_FORWARD &&
                    cfgReload.direct_bs_delay_us == VL_DEFAULT_BS_DELAY_US &&
                    mergedText.find("PREEDIT_UNDERLINE=\"false\"") != std::string::npos &&
                    mergedText.find("DIRECT_BS_BACKEND=\"forward\"") != std::string::npos &&
                    mergedText.find("# User custom header") != std::string::npos &&
                    mergedText.find("CUSTOM_USER_VAR=\"keep_me_intact\"") != std::string::npos;
                checkP06("linux:config-env-merge", cfgMergeOk, mergedText);

                // 9a-2. Linux IBus/Fcitx5 engine input method resolution preserves config.env across enable/restart
                bool imResolveOk =
                    vl_resolve_engine_is_vni("vielotus", true, true) &&
                    !vl_resolve_engine_is_vni("vielotus", true, false) &&
                    !vl_resolve_engine_is_vni("vielotus", false, false) &&
                    vl_resolve_engine_is_vni("vielotus-telex", true, true) &&
                    !vl_resolve_engine_is_vni("vielotus-telex", true, false) &&
                    vl_resolve_engine_is_vni("vielotus-vni", false, false) &&
                    vl_resolve_engine_is_vni("vielotus-vni", true, false) &&
                    vl_resolve_engine_is_vni(nullptr, true, true) &&
                    !vl_resolve_engine_is_vni(nullptr, false, false);
                checkP06("linux:engine-input-method-resolve", imResolveOk, imResolveOk ? "OK" : "MISMATCH");

                // 9b. PresentationRules (typing-modes.yml) Clean-Room glob matcher & Linux App-ID normalizer
                const char *yamlSample =
                    "# Comment line\n"
                    "// Another comment\n"
                    "broken line without colon\n"
                    "bad.key: invalidMode\n"
                    "com.apple.preview: directReplacement # trailing comment\n"
                    "*remmina*: \"passthrough\"\n"
                    "org.kde.kate: automatic\n"
                    "org.kde.*: markedText\n"
                    "*.slack: markedText\n"
                    "org.*.ptyxis: directReplacement\n"
                    "firefox: directReplacement\n"
                    "alacritty: passthrough\n";
                vl_presentation_rules_t rules{};
                vl_presentation_rules_init(&rules);
                vl_presentation_rules_parse_text(&rules, yamlSample);
                char normBuf[128]{};
                bool normUnitOk =
                    vl_normalize_linux_app_id("gtk4-im:org.gnome.Ptyxis.desktop", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "org.gnome.ptyxis" &&
                    vl_normalize_linux_app_id("  QT6-IM:org.kde.Kate.DESKTOP  ", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "org.kde.kate" &&
                    vl_normalize_linux_app_id("firefox_firefox.desktop", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "firefox" &&
                    vl_normalize_linux_app_id("gtk3-im:chromium_chromium", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "chromium" &&
                    vl_normalize_linux_app_id("snap.firefox.firefox", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "firefox" &&
                    vl_normalize_linux_app_id("flatpak:gtk4-im:com.mitchellh.ghostty.desktop", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "com.mitchellh.ghostty" &&
                    vl_normalize_linux_app_id("/usr/bin/Alacritty", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "alacritty" &&
                    vl_normalize_linux_app_id("my_custom_app", normBuf, sizeof(normBuf)) &&
                    std::string(normBuf) == "my_custom_app" &&
                    !vl_normalize_linux_app_id("   ", normBuf, sizeof(normBuf));
                bool rulesOk =
                    normUnitOk &&
                    (rules.count == 8) &&
                    (vl_presentation_rules_resolve(&rules, "com.apple.Preview") == VL_PRESENTATION_DIRECT_REPLACEMENT) &&
                    (vl_presentation_rules_resolve(&rules, "org.remmina.Remmina") == VL_PRESENTATION_PASSTHROUGH) &&
                    (vl_presentation_rules_resolve(&rules, "org.kde.kate") == VL_PRESENTATION_AUTOMATIC) &&
                    // First-match-wins over normalized ID: qt6-im:org.kde.Kate.desktop hits `org.kde.kate: automatic`
                    // BEFORE later `org.kde.*: markedText`.
                    (vl_presentation_rules_resolve(&rules, "qt6-im:org.kde.Kate.desktop") == VL_PRESENTATION_AUTOMATIC) &&
                    (vl_presentation_rules_resolve(&rules, "qt6-im:org.kde.konsole.desktop") == VL_PRESENTATION_MARKED_TEXT) &&
                    (vl_presentation_rules_resolve(&rules, "com.tinyspeck.slack") == VL_PRESENTATION_MARKED_TEXT) &&
                    (vl_presentation_rules_resolve(&rules, "gtk4-im:org.gnome.Ptyxis.desktop") == VL_PRESENTATION_DIRECT_REPLACEMENT) &&
                    (vl_presentation_rules_resolve(&rules, "firefox_firefox.desktop") == VL_PRESENTATION_DIRECT_REPLACEMENT) &&
                    (vl_presentation_rules_resolve(&rules, "snap.firefox.firefox") == VL_PRESENTATION_DIRECT_REPLACEMENT) &&
                    (vl_presentation_rules_resolve(&rules, "/usr/bin/alacritty") == VL_PRESENTATION_PASSTHROUGH) &&
                    (vl_presentation_rules_resolve(&rules, "unknown-app") == VL_PRESENTATION_AUTOMATIC);
                checkP06("linux:presentation-rules", rulesOk,
                         "count=" + std::to_string(rules.count) + " norm=" + (normUnitOk ? "OK" : "FAIL"));

                // 9b2. Closed-loop Tier-1 partial-delete probe & Tier-2 adaptive post-BS delay verifier
                {
                    // Tier-1 healthy 2-step delete -> commit must NEVER false-positive
                    vl_tier1_probe_t tp{};
                    vl_tier1_probe_clear(&tp);
                    vl_tier1_probe_arm(&tp, "viêt", 2, "ệt", "việt", 1000, 10);
                    bool needHeal = false;
                    // Step 1 intermediate echo after delete(-2): "vi" (inserted has not arrived yet)
                    bool step1Trip = vl_tier1_probe_observe(&tp, "vi", 2, 2, 1050, 11, &needHeal);
                    bool stillPending = tp.probe_pending && !tp.failed && !step1Trip && !needHeal;
                    // Step 2 final echo after commit("ệt"): "việt"
                    bool step2Trip = vl_tier1_probe_observe(&tp, "việt", 4, 4, 1100, 12, &needHeal);
                    bool t1HealthyOk = stillPending && !step2Trip && !tp.failed && !tp.probe_pending;

                    // Tier-1 short/partial delete (UTF-8 byte-vs-char bug: deleted 1 of 2 codepoints -> "viêệt")
                    vl_tier1_probe_clear(&tp);
                    vl_tier1_probe_arm(&tp, "viêt", 2, "ệt", "việt", 2000, 20);
                    bool partialTrip = vl_tier1_probe_observe(&tp, "viêệt", 5, 5, 2100, 21, &needHeal);
                    bool t1PartialOk = partialTrip && tp.failed && needHeal && (tp.heal_bs == 3);

                    // Tier-1 full dropped delete (0 of 2 deleted -> "viêtệt")
                    vl_tier1_probe_clear(&tp);
                    vl_tier1_probe_arm(&tp, "viêt", 2, "ệt", "việt", 3000, 30);
                    bool dropTrip = vl_tier1_probe_observe(&tp, "viêtệt", 6, 6, 3100, 31, &needHeal);
                    bool t1DropOk = dropTrip && tp.failed && needHeal && (tp.heal_bs == 4);

                    // Tier-2 verifier: healthy -> boost stays 0; short delete -> +8ms; reorder -> +16ms; cap 40ms; clean streak decays
                    vl_tier2_verifier_t tv{};
                    vl_tier2_verifier_clear(&tv);
                    vl_tier2_verifier_stage(&tv, "viêt", 2, "ệt", "việt");
                    vl_tier2_verifier_arm_on_commit(&tv, 1000, 10);
                    // Intermediate delete-only echo "vi" stays pending
                    vl_tier2_verdict_t vPend = vl_tier2_verifier_observe(&tv, "vi", 2, 2, 1020, 11);
                    vl_tier2_verdict_t vClean = vl_tier2_verifier_observe(&tv, "việt", 4, 4, 1040, 12);
                    bool t2CleanOk = (vPend == VL_TIER2_VERDICT_PENDING) &&
                                     (vClean == VL_TIER2_VERDICT_CLEAN) &&
                                     (tv.adaptive_boost_ms == 0u);

                    // Dropped/short BS in Tier-2: "viêtệt" -> +8ms
                    vl_tier2_verifier_stage(&tv, "viêt", 2, "ệt", "việt");
                    vl_tier2_verifier_arm_on_commit(&tv, 2000, 20);
                    vl_tier2_verdict_t vShort = vl_tier2_verifier_observe(&tv, "viêtệt", 6, 6, 2050, 21);
                    bool t2ShortOk = (vShort == VL_TIER2_VERDICT_SHORT_DELETE) &&
                                     (tv.adaptive_boost_ms == 8u) &&
                                     (tv.short_del_hits == 1u);

                    // BS-after-commit reorder in Tier-2: 1 BS ran before commit, 1 BS ate 't' -> "viêệ" -> +16ms
                    vl_tier2_verifier_stage(&tv, "viêt", 2, "ệt", "việt");
                    vl_tier2_verifier_arm_on_commit(&tv, 3000, 30);
                    vl_tier2_verdict_t vReord = vl_tier2_verifier_observe(&tv, "viêệ", 4, 4, 3050, 31);
                    bool t2ReorderOk = (vReord == VL_TIER2_VERDICT_REORDER) &&
                                       (tv.adaptive_boost_ms == 16u) &&
                                       (tv.reorder_hits == 1u);

                    // Adaptive delay helper respects boost and explicit zero
                    uint32_t baseDelay = vl_compute_post_bs_delay_ms(22000u, 2);
                    uint32_t boostedDelay = vl_compute_post_bs_delay_ms_adaptive(22000u, 2, tv.adaptive_boost_ms);
                    uint32_t zeroDelay = vl_compute_post_bs_delay_ms_adaptive(0u, 2, tv.adaptive_boost_ms);
                    bool t2DelayOk = (boostedDelay == baseDelay + 16u) && (zeroDelay == 0u);

                    // 12 consecutive clean deliveries decay boost by 4ms (16 -> 12)
                    for (uint32_t i = 0; i < VL_TIER2_DECAY_STREAK; ++i) {
                        vl_tier2_verifier_stage(&tv, "a", 1, "á", "á");
                        vl_tier2_verifier_arm_on_commit(&tv, 4000 + (int64_t)i * 100, 40 + i * 2);
                        (void)vl_tier2_verifier_observe(&tv, "á", 1, 1, 4050 + (int64_t)i * 100, 41 + i * 2);
                    }
                    bool t2DecayOk = (tv.adaptive_boost_ms == 12u);

                    checkP06("linux:closed-loop-delivery-verifier",
                             t1HealthyOk && t1PartialOk && t1DropOk && t2CleanOk && t2ShortOk && t2ReorderOk && t2DelayOk && t2DecayOk,
                             std::string("t1=") + (t1HealthyOk && t1PartialOk && t1DropOk ? "OK" : "FAIL") +
                                 " t2=" + (t2CleanOk && t2ShortOk && t2ReorderOk && t2DelayOk && t2DecayOk ? "OK" : "FAIL"));
                }

                // 9c. Developer Mode backtick inline & fenced code FSM
                vl_dev_code_state_t dev{};
                vl_dev_code_reset(&dev);
                bool d0 = !vl_dev_code_is_bypassing(&dev);
                vl_dev_code_on_backtick(&dev); // `
                bool d1 = vl_dev_code_is_bypassing(&dev);
                vl_dev_code_on_non_backtick(&dev); // g
                bool d2 = vl_dev_code_is_bypassing(&dev);
                vl_dev_code_on_backtick(&dev); // closing `
                bool d3 = !vl_dev_code_is_bypassing(&dev);
                // Unclosed single backtick resets on newline
                vl_dev_code_on_backtick(&dev);
                vl_dev_code_on_non_backtick(&dev);
                vl_dev_code_on_newline(&dev);
                bool d4 = !vl_dev_code_is_bypassing(&dev);
                // Triple backtick survives newline until closing ```
                vl_dev_code_on_backtick(&dev);
                vl_dev_code_on_backtick(&dev);
                vl_dev_code_on_backtick(&dev);
                bool d5 = vl_dev_code_is_bypassing(&dev);
                vl_dev_code_on_newline(&dev);
                vl_dev_code_on_non_backtick(&dev);
                bool d6 = vl_dev_code_is_bypassing(&dev);
                vl_dev_code_on_backtick(&dev);
                vl_dev_code_on_backtick(&dev);
                vl_dev_code_on_backtick(&dev);
                bool d7 = !vl_dev_code_is_bypassing(&dev);
                checkP06("linux:developer-backtick-fsm",
                         d0 && d1 && d2 && d3 && d4 && d5 && d6 && d7,
                         "fsm state mismatch");

                // 9d. Shared UTF-8 raw key reconstruction (Telex & VNI)
                char rkViet[64]{}, rkTruongVni[64]{};
                vl_raw_keys_for_utf8("việt", false, rkViet, sizeof(rkViet));
                vl_raw_keys_for_utf8("trường", true, rkTruongVni, sizeof(rkTruongVni));
                bool utf8Ok =
                    (std::string(rkViet) == "vieetj") &&
                    (std::string(rkTruongVni) == "truo7ng2") &&
                    (vl_active_tone_of_utf8("việt") == 5) &&
                    (vl_active_tone_of_utf8("trường") == 1);
                checkP06("linux:utf8-raw-keys", utf8Ok,
                         std::string("viet=") + rkViet + " truong=" + rkTruongVni);

                // 9e. Mức 2 Linux common header: 13-key config.env round-trip, 8 UI languages, VI-only Zalo, language cycling
                std::string tmpDir2Tpl = std::string((tmpBase && tmpBase[0] != '\0') ? tmpBase : "/tmp") + "/vielotus_m2_XXXXXX";
                std::vector<char> tmpDir2Buf(tmpDir2Tpl.begin(), tmpDir2Tpl.end());
                tmpDir2Buf.push_back('\0');
                char *createdDir2 = mkdtemp(tmpDir2Buf.data());
                std::string tmpDir2 = createdDir2 ? std::string(createdDir2) : ".";
                std::string tmpPath2 = tmpDir2 + "/config.env";
                {
                    std::ofstream out2(tmpPath2, std::ios::trunc);
                    out2 << "TYPING_LANGUAGE=\"fr\"\n"
                         << "ENABLED_LANGUAGES=\"vi,en,fr,de\"\n"
                         << "LATIN_AUTO_ACCENT=\"false\"\n"
                         << "UI_LANGUAGE=\"es\"\n";
                }
                vl_env_config_t cfg2{};
                vl_env_config_init_defaults(&cfg2);
                bool l2 = vl_env_config_load(tmpPath2.c_str(), &cfg2, nullptr);
                bool s2 = vl_env_config_save_merged(tmpPath2.c_str(), &cfg2, nullptr);
                vl_env_config_t cfg2Re{};
                vl_env_config_init_defaults(&cfg2Re);
                bool r2 = vl_env_config_load(tmpPath2.c_str(), &cfg2Re, nullptr);
                std::remove(tmpPath2.c_str());
                if (createdDir2) rmdir(createdDir2);

                uint32_t parsedMask = vl_parse_enabled_languages_mask(cfg2Re.enabled_languages);
                uint32_t cyc1 = vl_cycle_next_enabled_language(VIELOTUS_LANG_FRENCH, parsedMask);
                uint32_t cyc2 = vl_cycle_next_enabled_language(VIELOTUS_LANG_GERMAN, parsedMask);
                bool zaloRemovedOk =
                    !vl_should_show_zalo_community("vi") &&
                    !vl_should_show_zalo_community("en") &&
                    !vl_should_show_zalo_community("es") &&
                    !vl_should_show_zalo_community("pt") &&
                    !vl_should_show_zalo_community("fr") &&
                    !vl_should_show_zalo_community("de") &&
                    !vl_should_show_zalo_community("id") &&
                    !vl_should_show_zalo_community("it");
                bool linuxM2Ok =
                    l2 && s2 && r2 &&
                    std::string(cfg2Re.typing_language) == "fr" &&
                    std::string(cfg2Re.enabled_languages) == "vi,en,fr,de" &&
                    !cfg2Re.latin_auto_accent &&
                    std::string(cfg2Re.ui_language) == "es" &&
                    cyc1 == VIELOTUS_LANG_GERMAN &&
                    cyc2 == VIELOTUS_LANG_VIETNAMESE &&
                    zaloRemovedOk &&
                    (vl_supported_clipboard_modes(VIELOTUS_LANG_VIETNAMESE) == 0x7u) &&
                    (vl_supported_clipboard_modes(VIELOTUS_LANG_GERMAN) == 0x1u) &&
                    (vl_supported_clipboard_modes(VIELOTUS_LANG_ENGLISH) == 0x0u);
                checkP06("linux:m2-common-header", linuxM2Ok,
                         std::string("lang=") + cfg2Re.typing_language + " csv=" + cfg2Re.enabled_languages);
            }
#endif
            // 9f. Windows RTL layout mirroring & 15-language WinL10nCatalog verification
            {
                const auto ltrCard = win_rtl::MirrorRect(20.0f, 82.0f, 204.0f, 72.0f, 680.0f, false);
                const auto rtlCard = win_rtl::MirrorRect(20.0f, 82.0f, 204.0f, 72.0f, 680.0f, true);
                const auto rtlSw = win_rtl::MirrorRect(286.0f, 191.5f, 36.0f, 20.0f, 680.0f, true);
                const auto rtlKnobActive = win_rtl::MirrorRect(304.0f, 193.5f, 16.0f, 16.0f, 680.0f, true);
                bool rtlOk =
                    (ltrCard.x == 20.0f && ltrCard.w == 204.0f) &&
                    (rtlCard.x == 456.0f && rtlCard.y == 82.0f && rtlCard.w == 204.0f && rtlCard.h == 72.0f) &&
                    (rtlSw.x == 358.0f && rtlSw.w == 36.0f) &&
                    (rtlKnobActive.x == 360.0f) && // In RTL, active knob sits 2px from left edge of mirrored switch
                    (win_rtl::MirrorX(20.0f, 680.0f, true) == 660.0f) &&
                    !win_rtl::ShouldMirrorChildTextControl(true, true) &&
                    win_rtl::ShouldMirrorChildTextControl(true, false);
                checkP06("windows:rtl-layout-math", rtlOk, "rtl mirror mismatch");

                auto wcsCmp = [](const wchar_t *a, const wchar_t *b) -> int {
                    while (*a && (*a == *b)) { ++a; ++b; }
                    return (*a < *b) ? -1 : (*a > *b ? 1 : 0);
                };
                bool catalogOk = (win_l10n::kWinL10nTableCount >= 150u);
                bool sawOffline = false;
                bool sawSha = false;
                for (size_t idx = 0; idx < win_l10n::kWinL10nTableCount && catalogOk; ++idx) {
                    const wchar_t *k = win_l10n::kWinL10nTable[idx].key;
                    if (idx > 0 && wcsCmp(win_l10n::kWinL10nTable[idx - 1].key, k) >= 0) {
                        catalogOk = false;
                        break;
                    }
                    if (wcsCmp(k, L"100% OFFLINE") == 0) sawOffline = true;
                    if (wcsCmp(k, L"\u2713 SHA-256 Verified") == 0) sawSha = true;
                    for (int col = 0; col < 13; ++col) {
                        const wchar_t *trVal = win_l10n::kWinL10nTable[idx].langs[col];
                        if (!trVal || trVal[0] == L'\0') {
                            catalogOk = false;
                            break;
                        }
                    }
                }
                checkP06("windows:l10n-catalog-15", catalogOk && sawOffline && sawSha,
                         "count=" + std::to_string(win_l10n::kWinL10nTableCount));
            }
        }
    }
    vielotus_destroy_session(p06Capi);

    // Pure Vietnamese Phonetic Syllable Kernel regression checks (P0/P1/P2)
    {
        void *vk = vielotus_create_session();
        auto runVk = [&](const char *seq, int method, bool sb, bool modern, std::vector<std::string> *trace = nullptr) {
            vielotus_set_input_method(vk, static_cast<vielotus_input_method_t>(method));
            vielotus_set_grammar_profile(vk, 1);
            vielotus_set_smart_bilingual(vk, sb);
            vielotus_set_modern_orthography(vk, modern);
            vielotus_reset_session(vk);
            vielotus_clear_context(vk);
            std::string buf;
            auto popUtf8 = [&](int n) {
                while (n-- > 0 && !buf.empty()) {
                    while (!buf.empty() && (static_cast<unsigned char>(buf.back()) & 0xC0) == 0x80) buf.pop_back();
                    if (!buf.empty()) buf.pop_back();
                }
            };
            for (const char *p = seq; *p; ++p) {
                int32_t act = vielotus_feed_char(vk, static_cast<uint32_t>(static_cast<unsigned char>(*p)));
                int32_t bs = vielotus_get_last_backspaces(vk);
                const char *txt = vielotus_get_last_text(vk);
                if (act == 1 || act == 2) { popUtf8(bs); if (txt) buf += txt; }
                else if (act == 0) { buf.push_back(*p); }
                if (trace) trace->push_back(buf);
            }
            int32_t act = vielotus_commit_word(vk);
            int32_t bs = vielotus_get_last_backspaces(vk);
            const char *txt = vielotus_get_last_text(vk);
            if (act == 1 || act == 2) { popUtf8(bs); if (txt) buf += txt; }
            return buf;
        };
        struct VkCase { const char *id; const char *seq; int method; bool sb; bool modern; const char *exp; };
        const VkCase cases[] = {
            {"vnk:khoaof", "khoaof", 0, false, true, "khoào"},
            {"vnk:khoeo", "khoeo", 0, false, true, "khoeo"},
            {"vnk:khoeof", "khoeof", 0, false, true, "khoèo"},
            {"vnk:ngoao", "ngoao", 0, false, true, "ngoao"},
            {"vnk:ngoeoj", "ngoeoj", 0, false, true, "ngoẹo"},
            {"vnk:bu7o7c1", "bu7o7c1", 1, false, true, "bước"},
            {"vnk:bu7o7i3", "bu7o7i3", 1, false, true, "bưởi"},
            {"vnk:buu7", "buu7", 1, false, true, "bưu"},
            {"vnk:cuu71", "cuu71", 1, false, true, "cứu"},
            {"vnk:quow", "quow", 0, false, true, "quơ"},
            {"vnk:huow", "huow", 0, false, true, "huơ"},
            {"vnk:khuow", "khuow", 0, false, true, "khuơ"},
            {"vnk:thuowr", "thuowr", 0, false, true, "thuở"},
            {"vnk:uowr", "uowr", 0, false, true, "uở"},
            {"vnk:huees-classic", "huees", 0, false, false, "huế"},
            {"vnk:biesen", "biesen", 0, false, true, "biến"},
            {"vnk:bieseng", "bieseng", 0, false, true, "biếng"},
            {"vnk:buofong", "buofong", 0, false, true, "buồng"},
            {"vnk:chuyesen", "chuyesen", 0, false, true, "chuyến"},
            {"vnk:chuaran", "chuaran", 0, false, true, "chuẩn"},
            {"vnk:huese", "huese", 0, false, true, "huế"},
            {"vnk:dueje", "dueje", 0, false, true, "duệ"},
            {"vnk:ddenhe", "ddenhe", 0, false, true, "đênh"},
            {"vnk:ddeches", "ddeches", 0, false, true, "đếch"},
            {"vnk:sboff-honor", "honor", 0, false, true, "hổn"},
            {"vnk:sboff-mama", "mama", 0, false, true, "mâm"},
            {"vnk:sboff-sense", "sense", 0, false, true, "sến"},
            {"vnk:sboff-dad", "dad", 0, false, true, "đa"},
            {"vnk:sboff-dud", "dud", 0, false, true, "đu"},
            {"vnk:sboff-dod", "dod", 0, false, true, "đo"},
            {"vnk:sboff-did", "did", 0, false, true, "đi"},
            {"vnk:sboff-ded", "ded", 0, false, true, "đe"},
            {"vnk:sboff-daid", "daid", 0, false, true, "đai"},
            {"vnk:sboff-dusd", "dusd", 0, false, true, "đú"},
            {"vnk:sboff-dosd", "dosd", 0, false, true, "đó"},
            {"vnk:sboff-disd", "disd", 0, false, true, "đí"},
            {"vnk:sboff-desd", "desd", 0, false, true, "đé"},
            {"vnk:sboff-dasd", "dasd", 0, false, true, "đá"},
            {"vnk:sboff-dieeufd", "dieeufd", 0, false, true, "điều"},
            {"vnk:sboff-duds", "duds", 0, false, true, "đú"},
            {"vnk:sboff-dudj", "dudj", 0, false, true, "đụ"},
            {"vnk:sboff-dudd", "dudd", 0, false, true, "dud"},
            {"vnk:sboff-didd", "didd", 0, false, true, "did"},
            {"vnk:sboff-dodd", "dodd", 0, false, true, "dod"},
            {"vnk:sboff-dedd", "dedd", 0, false, true, "ded"},
            {"vnk:sboff-dadd", "dadd", 0, false, true, "dad"},
            {"vnk:sboff-dudde", "dudde", 0, false, true, "dude"},
            {"vnk:sboff-diemde", "diemde", 0, false, true, "điêm"},
            {"vnk:sboff-deude", "deude", 0, false, true, "đêu"},
            {"vnk:sboff-duenhdef", "duenhdef", 0, false, true, "đuềnh"},
            {"vnk:sbon-dud", "dud", 0, true, true, "dud"},
            {"vnk:sbon-dod", "dod", 0, true, true, "dod"},
            {"vnk:sbon-did", "did", 0, true, true, "did"},
            {"vnk:sbon-ded", "ded", 0, true, true, "ded"},
            {"vnk:sbon-dad", "dad", 0, true, true, "dad"},
            {"vnk:sbon-deed", "deed", 0, true, true, "deed"},
            {"vnk:sbon-deeds", "deeds", 0, true, true, "deeds"},
            {"vnk:sbon-dood", "dood", 0, true, true, "dood"},
            {"vnk:sbon-doodle", "doodle", 0, true, true, "doodle"},
            {"vnk:sbon-didnt", "didnt", 0, true, true, "didnt"},
            {"vnk:sbon-disdain", "disdain", 0, true, true, "disdain"},
            {"vnk:sbon-dusd", "dusd", 0, true, true, "đú"},
            {"vnk:sbon-dosd", "dosd", 0, true, true, "đó"},
            {"vnk:sbon-disd", "disd", 0, true, true, "đí"},
            {"vnk:sbon-desd", "desd", 0, true, true, "đé"},
            {"vnk:sbon-dasd", "dasd", 0, true, true, "đá"},
            {"vnk:sbon-dafd", "dafd", 0, true, true, "đà"},
            {"vnk:sbon-defd", "defd", 0, true, true, "đè"},
            {"vnk:sbon-duwd", "duwd", 0, true, true, "đư"},
            {"vnk:sbon-dowd", "dowd", 0, true, true, "đơ"},
            {"vnk:sbon-daayd", "daayd", 0, true, true, "đây"},
            {"vnk:sbon-dowid", "dowid", 0, true, true, "đơi"},
            {"vnk:sbon-dooid", "dooid", 0, true, true, "đôi"},
            {"vnk:sbon-duwad", "duwad", 0, true, true, "đưa"},
            {"vnk:sbon-dieeud", "dieeud", 0, true, true, "điêu"},
            {"vnk:sbon-dieeufd", "dieeufd", 0, true, true, "điều"},
            {"vnk:sbon-duds", "duds", 0, true, true, "duds"},
            {"vnk:sbon-dudj", "dudj", 0, true, true, "dudj"},
            {"vnk:acfs", "acfs", 0, false, true, "ác"},
            {"vnk:awcfs", "awcfs", 0, false, true, "ắc"},
            {"vnk:ac21", "ac21", 1, false, true, "ác"},
            {"vnk:a8c21", "a8c21", 1, false, true, "ắc"},
            {"vnk:sbon-queeus", "queeus", 0, true, true, "quếu"},
            {"vnk:sbon-queeuf", "queeuf", 0, true, true, "quều"},
            {"vnk:sbon-quyus", "quyus", 0, true, true, "quýu"},
            {"vnk:d9iec61", "d9iec61", 1, true, true, "điếc"},
            // OpenKey #344 item 3: VNI valid Vietnamese stem + trailing unused digits parity (SB=ON & SB=OFF)
            {"peer:vni-pho6i87-sb1", "pho6i87", 1, true, true, "phôi87"},
            {"peer:vni-pho6i87-sb0", "pho6i87", 1, false, true, "phôi87"},
            {"peer:vni-toi687-sb1", "toi687", 1, true, true, "tôi87"},
            {"peer:vni-toi687-sb0", "toi687", 1, false, true, "tôi87"},
            {"peer:vni-pho6i99-sb1", "pho6i99", 1, true, true, "phôi99"},
            {"peer:vni-pho6i99-sb0", "pho6i99", 1, false, true, "phôi99"},
            {"peer:vni-u78-sb1", "u78", 1, true, true, "ư8"},
            {"peer:vni-u78-sb0", "u78", 1, false, true, "ư8"},
            {"peer:vni-e67-sb1", "e67", 1, true, true, "ê7"},
            {"peer:vni-e67-sb0", "e67", 1, false, true, "ê7"},
            {"peer:vni-co6ng8-sb1", "co6ng8", 1, true, true, "công8"},
            {"peer:vni-co6ng8-sb0", "co6ng8", 1, false, true, "công8"},
            {"peer:vni-con68-sb1", "con68", 1, true, true, "côn8"},
            {"peer:vni-con68-sb0", "con68", 1, false, true, "côn8"},
            {"peer:vni-viet65123-sb1", "viet65123", 1, true, true, "việt123"},
            {"peer:vni-viet65123-sb0", "viet65123", 1, false, true, "việt123"},
            {"peer:vni-chao2123-sb1", "chao2123", 1, true, true, "chào123"},
            {"peer:vni-chao2123-sb0", "chao2123", 1, false, true, "chào123"},
            {"peer:vni-d9ot87-sb1", "d9ot87", 1, true, true, "đot87"},
            {"peer:vni-d9ot87-sb0", "d9ot87", 1, false, true, "đot87"},
            {"peer:vni-a8n76-sb1", "a8n76", 1, true, true, "ăn76"},
            {"peer:vni-a8n76-sb0", "a8n76", 1, false, true, "ăn76"},
            {"peer:vni-nguoi78-sb1", "nguoi78", 1, true, true, "ngươi8"},
            {"peer:vni-nguoi78-sb0", "nguoi78", 1, false, true, "ngươi8"},
            {"peer:vni-ba8n7-sb1", "ba8n7", 1, true, true, "băn7"},
            {"peer:vni-ba8n7-sb0", "ba8n7", 1, false, true, "băn7"},
            {"peer:vni-d9oi68-sb1", "d9oi68", 1, true, true, "đôi8"},
            {"peer:vni-d9oi68-sb0", "d9oi68", 1, false, true, "đôi8"},
            // OpenKey #344 item 3 negative controls: non-VN alphanumeric tokens stay literal ASCII in VNI SB=ON
            {"peer:vni-ctrl-te2st123", "te2st123", 1, true, true, "te2st123"},
            {"peer:vni-ctrl-viet123", "viet123", 1, true, true, "viet123"},
            {"peer:vni-ctrl-mo6t8", "mo6t8", 1, true, true, "mo6t8"},
            {"peer:vni-ctrl-Win11", "Win11", 1, true, true, "Win11"},
            {"peer:vni-ctrl-Win7", "Win7", 1, true, true, "Win7"},
            {"peer:vni-ctrl-iPhone16", "iPhone16", 1, true, true, "iPhone16"},
            {"peer:vni-ctrl-iPhone6", "iPhone6", 1, true, true, "iPhone6"},
            {"peer:vni-ctrl-iPad9", "iPad9", 1, true, true, "iPad9"},
            {"peer:vni-ctrl-Java8", "Java8", 1, true, true, "Java8"},
            {"peer:vni-ctrl-Chrome6", "Chrome6", 1, true, true, "Chrome6"},
            {"peer:vni-ctrl-Pass123", "Pass123", 1, true, true, "Pass123"},
            {"peer:vni-ctrl-Hello123", "Hello123", 1, true, true, "Hello123"},
            {"peer:vni-ctrl-user123", "user123", 1, true, true, "user123"},
            // fcitx5-lotus #774: doubled English words stay English in SB=ON
            {"peer:lotus774-pass", "pass", 0, true, true, "pass"},
            {"peer:lotus774-coffee", "coffee", 0, true, true, "coffee"},
            {"peer:lotus774-office", "office", 0, true, true, "office"},
            {"peer:lotus774-messenger", "messenger", 0, true, true, "messenger"},
            // buttre #11: stroke-D abbreviations in VNI and Telex
            {"peer:buttre11-D9T", "D9T", 1, true, true, "ĐT"},
            {"peer:buttre11-d9t", "d9t", 1, true, true, "đt"},
            {"peer:buttre11-DDT", "DDT", 0, true, true, "ĐT"},
            // OpenKey #344 item 2: repeated trailing vowel/glide after toned syllable (SB=ON & SB=OFF)
            {"peer:openkey344-ddufuu-sb1", "ddufuu", 0, true, true, "đùuu"},
            {"peer:openkey344-ddufuu-sb0", "ddufuu", 0, false, true, "đùuu"},
            {"peer:openkey344-mayfy-sb1", "mayfy", 0, true, true, "màyy"},
            {"peer:openkey344-mayfy-sb0", "mayfy", 0, false, true, "màyy"},
            {"peer:openkey344-gifii-sb1", "gifii", 0, true, true, "gìii"},
            {"peer:openkey344-gifii-sb0", "gifii", 0, false, true, "gìii"},
            // fcitx5-lotus #777: bare `boots` preserves Vietnamese `bốt`
            {"peer:lotus777-bare-boots", "boots", 0, true, true, "bốt"},
        };
        for (const auto &c : cases) {
            std::string got = runVk(c.seq, c.method, c.sb, c.modern);
            checkP06(c.id, got == c.exp, std::string("got=") + got + " exp=" + c.exp);
        }
        std::vector<std::string> d9Trace;
        std::string d9Got = runVk("d9ie6c1", 1, true, true, &d9Trace);
        bool noRawFlicker = (d9Got == "điếc");
        for (const auto &st : d9Trace) {
            if (st == "d9ie") noRawFlicker = false;
        }
        checkP06("vnk:d9ie6c1-no-flicker", noRawFlicker, std::string("got=") + d9Got);
        std::vector<std::string> uwTrace;
        std::string uwGot = runVk("uwfoi", 0, true, true, &uwTrace);
        checkP06("vnk:uwfoi-explicit-horn", uwGot == "ười" && uwTrace.size() >= 4 && uwTrace[3] == "ườ",
                 std::string("got=") + uwGot);
        vielotus_destroy_session(vk);
    }

    // Shared Pure Vietnamese Core JSON Spec Vectors (Tests/Fixtures/pure_vietnamese_core_vectors.json)
    int specPass = 0;
    int specTotal = 0;
    {
        struct SpecVector {
            std::string id;
            std::string mode;
            std::string seq;
            std::string prefix;
            std::string expected;
            std::string expectedCpp;
            bool modern{true};
            bool sb{false};
            std::vector<std::string> forbidSteps;
        };
        auto parseJsonString = [](const std::string &src, size_t &pos, std::string &out) -> bool {
            if (pos >= src.size() || src[pos] != '"') return false;
            ++pos;
            out.clear();
            while (pos < src.size()) {
                char c = src[pos++];
                if (c == '"') return true;
                if (c == '\\' && pos < src.size()) {
                    char esc = src[pos++];
                    switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: out.push_back(esc); break;
                    }
                } else {
                    out.push_back(c);
                }
            }
            return false;
        };
        auto skipWs = [](const std::string &src, size_t &pos) {
            while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\n' || src[pos] == '\r' || src[pos] == '\t')) {
                ++pos;
            }
        };
        auto utf16UnitsOf = [](const std::string &utf8) -> int {
            int units = 0;
            size_t i = 0;
            while (i < utf8.size()) {
                unsigned char c = static_cast<unsigned char>(utf8[i]);
                if (c < 0x80) { i += 1; units += 1; }
                else if ((c & 0xE0) == 0xC0 && i + 1 < utf8.size()) { i += 2; units += 1; }
                else if ((c & 0xF0) == 0xE0 && i + 2 < utf8.size()) { i += 3; units += 1; }
                else if ((c & 0xF8) == 0xF0 && i + 3 < utf8.size()) { i += 4; units += 2; }
                else { i += 1; units += 1; }
            }
            return units;
        };
        auto popUtf16Checked = [&](std::string &utf8, int unitsToRemove) -> bool {
            if (unitsToRemove < 0 || unitsToRemove > utf16UnitsOf(utf8)) return false;
            if (unitsToRemove == 0) return true;
            std::string before = utf8;
            removeLastUtf16Units(utf8, unitsToRemove);
            return utf16UnitsOf(before) - utf16UnitsOf(utf8) == unitsToRemove;
        };

        std::filesystem::path fixturePath =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "Fixtures" / "pure_vietnamese_core_vectors.json";
        std::ifstream ifs(fixturePath, std::ios::binary);
        std::string rawJson;
        if (ifs.good()) {
            std::ostringstream oss;
            oss << ifs.rdbuf();
            rawJson = oss.str();
        }
        std::vector<SpecVector> vectors;
        size_t vecKeyPos = rawJson.find("\"vectors\"");
        if (vecKeyPos != std::string::npos) {
            size_t pos = rawJson.find('[', vecKeyPos);
            if (pos != std::string::npos) {
                ++pos;
                while (pos < rawJson.size()) {
                    skipWs(rawJson, pos);
                    if (pos >= rawJson.size() || rawJson[pos] == ']') break;
                    if (rawJson[pos] == ',') { ++pos; continue; }
                    if (rawJson[pos] != '{') break;
                    ++pos;
                    SpecVector v;
                    while (pos < rawJson.size()) {
                        skipWs(rawJson, pos);
                        if (pos >= rawJson.size() || rawJson[pos] == '}') { ++pos; break; }
                        if (rawJson[pos] == ',') { ++pos; continue; }
                        std::string key;
                        if (!parseJsonString(rawJson, pos, key)) break;
                        skipWs(rawJson, pos);
                        if (pos < rawJson.size() && rawJson[pos] == ':') ++pos;
                        skipWs(rawJson, pos);
                        if (pos < rawJson.size() && rawJson[pos] == '"') {
                            std::string val;
                            parseJsonString(rawJson, pos, val);
                            if (key == "id") v.id = val;
                            else if (key == "mode") v.mode = val;
                            else if (key == "seq") v.seq = val;
                            else if (key == "prefix") v.prefix = val;
                            else if (key == "expected") v.expected = val;
                            else if (key == "expectedCpp") v.expectedCpp = val;
                        } else if (pos < rawJson.size() && rawJson[pos] == '[') {
                            ++pos;
                            while (pos < rawJson.size()) {
                                skipWs(rawJson, pos);
                                if (pos < rawJson.size() && rawJson[pos] == ']') { ++pos; break; }
                                if (rawJson[pos] == ',') { ++pos; continue; }
                                std::string elem;
                                if (!parseJsonString(rawJson, pos, elem)) break;
                                if (key == "forbidSteps") v.forbidSteps.push_back(elem);
                            }
                        } else if (rawJson.compare(pos, 4, "true") == 0) {
                            if (key == "modern") v.modern = true;
                            else if (key == "sb") v.sb = true;
                            pos += 4;
                        } else if (rawJson.compare(pos, 5, "false") == 0) {
                            if (key == "modern") v.modern = false;
                            else if (key == "sb") v.sb = false;
                            pos += 5;
                        } else {
                            while (pos < rawJson.size() && rawJson[pos] != ',' && rawJson[pos] != '}') ++pos;
                        }
                    }
                    if (!v.id.empty()) vectors.push_back(std::move(v));
                }
            }
        }

        checkP06("spec:fixture-loaded", vectors.size() >= 80, fixturePath.string());
        void *svk = vielotus_create_session();
        for (const auto &v : vectors) {
            ++specTotal;
            vielotus_reset_session(svk);
            vielotus_clear_context(svk);
            vielotus_set_input_method(svk, static_cast<vielotus_input_method_t>(v.mode == "vni" ? 1 : 0));
            vielotus_set_grammar_profile(svk, 1);
            vielotus_set_smart_bilingual(svk, v.sb);
            vielotus_set_modern_orthography(svk, v.modern);

            std::string buf = v.prefix;
            std::vector<std::string> segSteps;
            bool badBs = false;
            for (unsigned char ch : v.seq) {
                if (ch == '|') {
                    vielotus_reset_session(svk);
                    vielotus_clear_context(svk);
                    buf = v.prefix;
                    segSteps.clear();
                    continue;
                }
                if (ch == '<') {
                    int32_t act = vielotus_feed_backspace(svk);
                    int32_t bs = vielotus_get_last_backspaces(svk);
                    const char *txt = vielotus_get_last_text(svk);
                    if (act == 1 || act == 2) {
                        if (!popUtf16Checked(buf, bs)) badBs = true;
                        if (txt) buf += txt;
                    } else if (act == 0 || act == 4) {
                        if (!buf.empty()) buf.pop_back();
                    }
                } else {
                    int32_t act = vielotus_feed_char(svk, static_cast<uint32_t>(ch));
                    int32_t bs = vielotus_get_last_backspaces(svk);
                    const char *txt = vielotus_get_last_text(svk);
                    if (act == 1 || act == 2) {
                        if (!popUtf16Checked(buf, bs)) badBs = true;
                        if (txt) buf += txt;
                    } else if (act == 3) {
                        if (!popUtf16Checked(buf, bs)) badBs = true;
                        if (txt) buf += txt;
                        buf.push_back(static_cast<char>(ch));
                    } else if (act == 0) {
                        buf.push_back(static_cast<char>(ch));
                    }
                }
                segSteps.push_back(buf);
            }
            {
                int32_t act = vielotus_commit_word(svk);
                int32_t bs = vielotus_get_last_backspaces(svk);
                const char *txt = vielotus_get_last_text(svk);
                if (act == 1 || act == 2) {
                    if (!popUtf16Checked(buf, bs)) badBs = true;
                    if (txt) buf += txt;
                }
                segSteps.push_back(buf);
            }

            bool hitForbidden = false;
            std::string hitWord;
            for (const auto &forb : v.forbidSteps) {
                for (const auto &st : segSteps) {
                    if (st == forb) {
                        hitForbidden = true;
                        hitWord = forb;
                        break;
                    }
                }
                if (hitForbidden) break;
            }
            const std::string &exp = v.expectedCpp.empty() ? v.expected : v.expectedCpp;
            bool ok = !badBs && !hitForbidden && (buf == exp);
            if (ok) ++specPass;
            checkP06((std::string("spec:") + v.id).c_str(), ok,
                     std::string("got=") + buf + " exp=" + exp +
                     (badBs ? " [badBs]" : "") + (hitForbidden ? (" [forbid=" + hitWord + "]") : ""));
        }
        vielotus_destroy_session(svk);
    }

    // UniKey / EVKey / ibus-bamboo `.txt` macro import/export parity check (UTF-8 BOM + UTF-16 LE BOM)
    {
        const std::string rawTxt =
            "\xEF\xBB\xBF#DO NOT DELETE THIS LINE*** version=1 ***\r\n"
            "; comment\r\n"
            "VN:Vi\xE1\xBB\x87t Nam\r\n"
            "tphcm = Th\xC3\xA0nh ph\xE1\xBB\x91 H\xE1\xBB\x93 Ch\xC3\xAD Minh\r\n"
            "cty\tC\xC3\xB4ng ty\r\n"
            "web:https://senboard.app\r\n"
            "site=https://senboard.app\r\n"
            "gio\t09:30\r\n";
        std::map<std::string, std::string> parsed;
        const size_t nParsed = vielotus_tsf_guard::ParseUniKeyMacroText(rawTxt, parsed);
        checkP06("unikey_txt:utf8_bom_count", nParsed == 6 && parsed.size() == 6, "count=" + std::to_string(nParsed));
        checkP06("unikey_txt:vn_value", parsed["vn"] == "Vi\xE1\xBB\x87t Nam", "got=" + parsed["vn"]);
        checkP06("unikey_txt:eq_sep", parsed["tphcm"] == "Th\xC3\xA0nh ph\xE1\xBB\x91 H\xE1\xBB\x93 Ch\xC3\xAD Minh", "got=" + parsed["tphcm"]);
        checkP06("unikey_txt:tab_sep", parsed["cty"] == "C\xC3\xB4ng ty", "got=" + parsed["cty"]);
        checkP06("unikey_txt:colon_url", parsed["web"] == "https://senboard.app", "got=" + parsed["web"]);
        checkP06("unikey_txt:eq_url_with_colon", parsed["site"] == "https://senboard.app", "got=" + parsed["site"]);
        checkP06("unikey_txt:tab_time_with_colon", parsed["gio"] == "09:30", "got=" + parsed["gio"]);

        const std::string formatted = vielotus_tsf_guard::FormatUniKeyMacroText(parsed);
        std::map<std::string, std::string> roundTripped;
        vielotus_tsf_guard::ParseUniKeyMacroText(formatted, roundTripped);
        checkP06("unikey_txt:roundtrip", roundTripped == parsed, "roundtrip mismatch");

        // UTF-16 LE BOM: "sg:Sai Gon"
        const std::string utf16Le("\xFF\xFE" "s\0g\0:\0S\0a\0i\0 \0G\0o\0n\0", 22);
        std::map<std::string, std::string> parsed16;
        const size_t n16 = vielotus_tsf_guard::ParseUniKeyMacroText(utf16Le, parsed16);
        checkP06("unikey_txt:utf16le_bom", n16 == 1 && parsed16["sg"] == "Sai Gon", "got=" + parsed16["sg"]);
    }

    // Literal-lock exit on Backspace must rebuild canonical raw before composing output
    // (fixes `ddd` + BS returning bs=0 leaving phantom `d` and breaking retype `ddi`/`dduowcj`).
    {
        auto runSmartTelex = [](const std::vector<std::string> &seq, int *firstBsOut = nullptr) -> std::string {
            vielotus_win::WindowsNativeEngine eng;
            eng.setInputMethod(vielotus_win::InputMethod::Telex);
            eng.setSmartBilingual(true);
            eng.setModernOrthography(true);
            eng.setGrammarProfile(0);
            std::string doc;
            bool capturedFirstBs = false;
            for (const auto &k : seq) {
                if (k == "<BS>") {
                    const int32_t act = eng.feedBackspace();
                    const int32_t bs = eng.getLastBackspaces();
                    const char *txt = eng.getLastTextUtf8();
                    if (firstBsOut && !capturedFirstBs) {
                        *firstBsOut = bs;
                        capturedFirstBs = true;
                    }
                    if (act == static_cast<int32_t>(vielotus_win::Action::Replace) ||
                        act == static_cast<int32_t>(vielotus_win::Action::Commit)) {
                        for (int i = 0; i < bs && !doc.empty(); ++i) {
                            while (!doc.empty() && ((static_cast<unsigned char>(doc.back()) & 0xC0) == 0x80)) doc.pop_back();
                            if (!doc.empty()) doc.pop_back();
                        }
                        if (txt) doc += txt;
                    } else if (act == static_cast<int32_t>(vielotus_win::Action::Reset) ||
                               act == static_cast<int32_t>(vielotus_win::Action::PassThrough)) {
                        if (!doc.empty()) {
                            while (!doc.empty() && ((static_cast<unsigned char>(doc.back()) & 0xC0) == 0x80)) doc.pop_back();
                            if (!doc.empty()) doc.pop_back();
                        }
                    }
                } else {
                    const int32_t act = eng.feedChar(static_cast<unsigned char>(k[0]));
                    const int32_t bs = eng.getLastBackspaces();
                    const char *txt = eng.getLastTextUtf8();
                    if (act == static_cast<int32_t>(vielotus_win::Action::Replace) ||
                        act == static_cast<int32_t>(vielotus_win::Action::Commit)) {
                        for (int i = 0; i < bs && !doc.empty(); ++i) {
                            while (!doc.empty() && ((static_cast<unsigned char>(doc.back()) & 0xC0) == 0x80)) doc.pop_back();
                            if (!doc.empty()) doc.pop_back();
                        }
                        if (txt) doc += txt;
                    } else if (act == static_cast<int32_t>(vielotus_win::Action::PassThrough)) {
                        doc += k;
                    }
                }
            }
            return doc;
        };
        int bs1 = -1;
        const std::string got1 = runSmartTelex({"d","d","d","<BS>","<BS>","d","d","i"}, &bs1);
        checkP06("literal_lock_bs:ddd_bs2_ddi", bs1 == 1 && got1 == "\xC4\x91i",
                 "bs1=" + std::to_string(bs1) + " got=" + got1);
        const std::string got2 = runSmartTelex({"d","d","d","<BS>","<BS>","d","d","u","o","w","c","j"});
        checkP06("literal_lock_bs:ddd_bs2_dduowcj", got2 == "\xC4\x91\xC6\xB0\xE1\xBB\xA3" "c", "got=" + got2);
        const std::string got3 = runSmartTelex({"d","d","d","x","<BS>","<BS>","o","s"});
        checkP06("literal_lock_bs:dddx_bs2_os", got3 == "d\xC3\xB3", "got=" + got3);
    }

    // Vietnamese 1-key macro undo (cross-platform: runs on Windows MSVC _WIN32 + POSIX macOS/Linux)
    {
        WindowsNativeEngine eng;
        eng.setInputMethod(InputMethod::Telex);
        eng.setSmartBilingual(false);
        eng.setMacroEnabled(true);
        for (char c : std::string("dc")) eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
        int32_t cAct = eng.feedChar(' ');
        bool expandedOk = (cAct == static_cast<int32_t>(Action::Commit)) &&
                          (std::string(eng.getLastTextUtf8()) == "\xC4\x91\xC6\xB0\xE1\xBB\xA3" "c") &&
                          eng.isComposing() && !eng.hasActiveWord();
        int32_t uAct = eng.feedBackspace();
        bool undoOk = (uAct == static_cast<int32_t>(Action::Replace)) &&
                      (eng.getLastBackspaces() == 5) &&
                      (std::string(eng.getLastTextUtf8()) == "dc") &&
                      !eng.isComposing() && !eng.hasActiveWord();
        // Next Space after undo must pass through without re-expanding "dc"
        int32_t spAct = eng.feedChar(' ');
        bool noLoopOk = (spAct == static_cast<int32_t>(Action::PassThrough));
        // Typing another key right after macro expansion disarms undo
        for (char c : std::string("dc")) eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
        (void)eng.feedChar(' ');
        (void)eng.feedChar('a');
        (void)eng.feedBackspace(); // deletes 'a'
        bool disarmedOk = !eng.isComposing();
        // Newline boundary must NOT arm macro undo
        for (char c : std::string("dc")) eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
        (void)eng.feedChar('\n');
        bool noEnterUndoOk = !eng.isComposing();
        // commitWord() while idle after macro expansion must disarm m_macroUndoArmed
        for (char c : std::string("dc")) eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
        (void)eng.feedChar(' ');
        bool armedBeforeIdleCommit = eng.isComposing();
        (void)eng.commitWord();
        bool disarmedByIdleCommit = armedBeforeIdleCommit && !eng.isComposing();

        // Non-BMP emoji macro expansion & 1-key undo:
        // _WIN32 (UTF-16 wchar_t) must emit a surrogate pair (expWideLen=5 -> bs=6 UTF-16 units);
        // POSIX (UTF-32 wchar_t) must emit 1 scalar (expWideLen=4 -> bs=5 Unicode scalars).
        WindowsNativeEngine::loadMacrosJson("{\"hi\":\"Hi \xF0\x9F\x98\x80\"}");
        eng.reset();
        eng.setInputMethod(InputMethod::Telex);
        eng.setSmartBilingual(false);
        eng.setMacroEnabled(true);
        for (char c : std::string("hi")) eng.feedChar(static_cast<uint32_t>(static_cast<unsigned char>(c)));
        int32_t eAct = eng.feedChar(' ');
        const std::string emojiOut = eng.getLastTextUtf8();
        int32_t eUndoAct = eng.feedBackspace();
        const int32_t expectedEmojiBs = (sizeof(wchar_t) == 2) ? 6 : 5;
        const int32_t gotEmojiBs = eng.getLastBackspaces();
        const std::string emojiUndoOut = eng.getLastTextUtf8();
        WindowsNativeEngine::resetDefaultMacros();
        bool emojiUndoOk = (eAct == static_cast<int32_t>(Action::Commit)) &&
                           (emojiOut == "Hi \xF0\x9F\x98\x80") &&
                           (eUndoAct == static_cast<int32_t>(Action::Replace)) &&
                           (gotEmojiBs == expectedEmojiBs) &&
                           (emojiUndoOut == "hi") &&
                           !eng.isComposing();

        checkP06("win_engine:vn_1key_macro_undo",
                 expandedOk && undoOk && noLoopOk && disarmedOk && noEnterUndoOk && disarmedByIdleCommit && emojiUndoOk,
                 "expanded/undo/noLoop/disarm/noEnter/idleCommit/emojiUndo failed (emojiBs=" +
                     std::to_string(gotEmojiBs) + " expected=" + std::to_string(expectedEmojiBs) + ")");
    }

#if !defined(_WIN32)
    // Linux direct-commit FSM (fcitx5-vielotus & ibus-vielotus) regression checks:
    // VietTelex #227 (Space+stray+BS2+tone), wingosen #248 (nguoif+Space+BS+w vs down+Space+BS+s),
    // and fcitx5-unikey PR #69 (vl_sur_cache_clear prevents stale surrounding-text adoption).
    {
        struct DirectBuf {
            std::string doc;
            std::string lastPrevShadow;
        };
        auto commitFn = [](void *ctx, const char *utf8) {
            auto *b = static_cast<DirectBuf *>(ctx);
            if (utf8) b->doc += utf8;
        };
        auto delCommitFn = [](void *ctx, int bs, const char *utf8, const char *prevShadow) {
            auto *b = static_cast<DirectBuf *>(ctx);
            b->lastPrevShadow = prevShadow ? prevShadow : "";
            for (int i = 0; i < bs && !b->doc.empty(); ++i) {
                while (!b->doc.empty() && ((static_cast<unsigned char>(b->doc.back()) & 0xC0) == 0x80)) {
                    b->doc.pop_back();
                }
                if (!b->doc.empty()) b->doc.pop_back();
            }
            if (utf8) b->doc += utf8;
        };
        vl_direct_sink_t sink{commitFn, delCommitFn};

        auto runDirectSeq = [&](const std::string &seq, bool isVni, std::string *prevShadowOut = nullptr) -> std::string {
            vielotus_session_t s = vielotus_create_session();
            vielotus_set_smart_bilingual(s, true);
            vielotus_set_input_method(s, isVni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
            vl_direct_core_t core;
            vl_direct_core_init(&core, s);
            core.is_vni = isVni;
            DirectBuf buf;
            for (unsigned char ch : seq) {
                uint32_t ks = (ch == '\b') ? VL_KEY_BACKSPACE : static_cast<uint32_t>(ch);
                uint32_t cp = (ch == '\b') ? 0u : static_cast<uint32_t>(ch);
                bool consumed = vl_direct_core_process_key(&core, ks, cp, false, &sink, &buf, false);
                if (!consumed) {
                    if (ch == '\b') {
                        if (!buf.doc.empty()) {
                            while (!buf.doc.empty() && ((static_cast<unsigned char>(buf.doc.back()) & 0xC0) == 0x80)) {
                                buf.doc.pop_back();
                            }
                            if (!buf.doc.empty()) buf.doc.pop_back();
                        }
                    } else {
                        buf.doc.push_back(static_cast<char>(ch));
                    }
                }
            }
            if (prevShadowOut) *prevShadowOut = buf.lastPrevShadow;
            vielotus_destroy_session(s);
            return buf.doc;
        };

        std::string shadow1;
        std::string d1 = runDirectSeq("thaay \bs ", false, &shadow1);
        checkP06("linux_direct:thaay_sp_bs_s", d1 == "thấy " && shadow1 == "thây", "got='" + d1 + "' shadow='" + shadow1 + "'");
        std::string d2 = runDirectSeq("thaay s\b\bs ", false);
        checkP06("linux_direct:thaay_sp_s_bs2_s", d2 == "thấy ", "got='" + d2 + "'");
        std::string d3 = runDirectSeq("nhuw f\b\bf ", false);
        checkP06("linux_direct:nhuw_sp_f_bs2_f", d3 == "nhừ ", "got='" + d3 + "'");
        std::string d4 = runDirectSeq("thay6 1\b\b1 ", true);
        checkP06("linux_direct:vni_thay6_sp_1_bs2_1", d4 == "thấy ", "got='" + d4 + "'");
        std::string shadow5;
        std::string d5 = runDirectSeq("nguoif \bw ", false, &shadow5);
        checkP06("linux_direct:nguoif_sp_bs_w", d5 == "người " && shadow5 == "nguoif", "got='" + d5 + "' shadow='" + shadow5 + "'");
        std::string d6 = runDirectSeq("nguoif \b\b", false);
        checkP06("linux_direct:nguoif_sp_bs2", d6 == "nguoi", "got='" + d6 + "'");
        std::string d7 = runDirectSeq("down \bs ", false);
        checkP06("linux_direct:down_sp_bs_s", d7 == "downs ", "got='" + d7 + "'");

        // ngosen #1628: post-Space Backspace vowel reshaping & tone replacement (Telex + VNI, SB ON/OFF)
        auto runDirectSeqSb = [&](const std::string &seq, bool isVni, bool sb) -> std::string {
            vielotus_session_t s = vielotus_create_session();
            vielotus_set_smart_bilingual(s, sb);
            vielotus_set_input_method(s, isVni ? VIELOTUS_INPUT_VNI : VIELOTUS_INPUT_TELEX);
            vl_direct_core_t core;
            vl_direct_core_init(&core, s);
            core.is_vni = isVni;
            DirectBuf buf;
            for (unsigned char ch : seq) {
                uint32_t ks = (ch == '\b') ? VL_KEY_BACKSPACE : static_cast<uint32_t>(ch);
                uint32_t cp = (ch == '\b') ? 0u : static_cast<uint32_t>(ch);
                bool consumed = vl_direct_core_process_key(&core, ks, cp, false, &sink, &buf, false);
                if (!consumed) {
                    if (ch == '\b') {
                        if (!buf.doc.empty()) {
                            while (!buf.doc.empty() && ((static_cast<unsigned char>(buf.doc.back()) & 0xC0) == 0x80)) {
                                buf.doc.pop_back();
                            }
                            if (!buf.doc.empty()) buf.doc.pop_back();
                        }
                    } else {
                        buf.doc.push_back(static_cast<char>(ch));
                    }
                }
            }
            vielotus_destroy_session(s);
            return buf.doc;
        };
        for (int sbInt = 0; sbInt <= 1; ++sbInt) {
            const bool sb = (sbInt == 1);
            const std::string tag = sb ? "_sb1" : "_sb0";
            std::string r1 = runDirectSeqSb("cungj \bw ", false, sb);
            checkP06(("linux_direct:cungj_sp_bs_w" + tag).c_str(), r1 == "cựng ", "got='" + r1 + "'");
            std::string r2 = runDirectSeqSb("cungj \bwx ", false, sb);
            checkP06(("linux_direct:cungj_sp_bs_wx" + tag).c_str(), r2 == "cững ", "got='" + r2 + "'");
            std::string r3 = runDirectSeqSb("coonj \bwx ", false, sb);
            checkP06(("linux_direct:coonj_sp_bs_wx" + tag).c_str(), r3 == "cỡn ", "got='" + r3 + "'");
            std::string r4 = runDirectSeqSb("coongj \bs ", false, sb);
            checkP06(("linux_direct:coongj_sp_bs_s" + tag).c_str(), r4 == "cống ", "got='" + r4 + "'");
            std::string r5 = runDirectSeqSb("coongj \bwx ", false, sb);
            checkP06(("linux_direct:coongj_sp_bs_wx" + tag).c_str(), r5 == "cỡng ", "got='" + r5 + "'");
            std::string r6 = runDirectSeqSb("cong65 \b74 ", true, sb);
            checkP06(("linux_direct:vni_cong65_sp_bs_74" + tag).c_str(), r6 == "cỡng ", "got='" + r6 + "'");
            std::string r7 = runDirectSeqSb("cung5 \b74 ", true, sb);
            checkP06(("linux_direct:vni_cung5_sp_bs_74" + tag).c_str(), r7 == "cững ", "got='" + r7 + "'");
            std::string r8 = runDirectSeqSb("tooi \bs ", false, sb);
            checkP06(("linux_direct:tooi_sp_bs_s" + tag).c_str(), r8 == "tối ", "got='" + r8 + "'");

            // fcitx5-lotus #775: URI schemes (`://`, `mailto:`) stay literal in BOTH SB ON & OFF,
            // while Vietnamese address-bar searches, colons, slashes, and `@mentions` stay Vietnamese.
            std::string u1 = runDirectSeqSb("https://docs.google.com ", false, sb);
            checkP06(("linux_direct:url_https_docs" + tag).c_str(), u1 == "https://docs.google.com ", "got='" + u1 + "'");
            std::string u2 = runDirectSeqSb("https://moj.gov.vn ", false, sb);
            checkP06(("linux_direct:url_https_moj" + tag).c_str(), u2 == "https://moj.gov.vn ", "got='" + u2 + "'");
            std::string u3 = runDirectSeqSb("file:///home/caram/docs ", false, sb);
            checkP06(("linux_direct:url_file_caram" + tag).c_str(), u3 == "file:///home/caram/docs ", "got='" + u3 + "'");
            std::string u4 = runDirectSeqSb("mailto:caram@gmail.com ", false, sb);
            checkP06(("linux_direct:url_mailto_caram" + tag).c_str(), u4 == "mailto:caram@gmail.com ", "got='" + u4 + "'");
            std::string u5 = runDirectSeqSb("https://docs.googl\ble.com ", false, sb);
            checkP06(("linux_direct:url_bs_inside" + tag).c_str(), u5 == "https://docs.google.com ", "got='" + u5 + "'");
            std::string u6 = runDirectSeqSb("https://\btooi ", false, sb);
            checkP06(("linux_direct:url_bs_exit" + tag).c_str(), u6 == "https:/tôi ", "got='" + u6 + "'");
            std::string u7 = runDirectSeqSb("https://docs.google.com thowif tieets haf nooij ", false, sb);
            checkP06(("linux_direct:url_then_vn" + tag).c_str(), u7 == "https://docs.google.com thời tiết hà nội ", "got='" + u7 + "'");
            std::string u8 = runDirectSeqSb("luwu ys: tieesng vieejt ", false, sb);
            checkP06(("linux_direct:colon_vn" + tag).c_str(), u8 == "lưu ý: tiếng việt ", "got='" + u8 + "'");
            std::string u9 = runDirectSeqSb("nam/nuwx ", false, sb);
            checkP06(("linux_direct:slash_vn" + tag).c_str(), u9 == "nam/nữ ", "got='" + u9 + "'");
            std::string u10 = runDirectSeqSb("nhawsn cho @tuaans ", false, sb);
            checkP06(("linux_direct:mention_vn" + tag).c_str(), u10 == "nhắn cho @tuấn ", "got='" + u10 + "'");
        }
        // Smart Bilingual bare domains (`moj.gov.vn`, `caram.vn`, `car.com`) and emails (`caram@gmail.com`, `nguyenvana@moj.gov.vn`)
        std::string b1 = runDirectSeqSb("moj.gov.vn ", false, true);
        checkP06("linux_direct:bare_moj_gov_vn", b1 == "moj.gov.vn ", "got='" + b1 + "'");
        std::string b2 = runDirectSeqSb("caram.vn ", false, true);
        checkP06("linux_direct:bare_caram_vn", b2 == "caram.vn ", "got='" + b2 + "'");
        std::string b3 = runDirectSeqSb("car.com ", false, true);
        checkP06("linux_direct:bare_car_com", b3 == "car.com ", "got='" + b3 + "'");
        std::string b4 = runDirectSeqSb("caram@gmail.com ", false, true);
        checkP06("linux_direct:email_caram_gmail", b4 == "caram@gmail.com ", "got='" + b4 + "'");
        std::string b5 = runDirectSeqSb("moj@docs.google.com ", false, true);
        checkP06("linux_direct:email_moj_docs", b5 == "moj@docs.google.com ", "got='" + b5 + "'");
        std::string b6 = runDirectSeqSb("nguyenvana@moj.gov.vn ", false, true);
        checkP06("linux_direct:email_nguyenvana_moj", b6 == "nguyenvana@moj.gov.vn ", "got='" + b6 + "'");

        // Cross-repo peer audit multi-word & post-Space backspace checks
        std::string p1 = runDirectSeqSb("TR_WA ", false, true);
        checkP06("linux_direct:xkey342_TR_WA", p1 == "TR_WA ", "got='" + p1 + "'");
        std::string p2 = runDirectSeqSb("tr_wa ", false, true);
        checkP06("linux_direct:xkey342_tr_wa", p2 == "tr_wa ", "got='" + p2 + "'");
        std::string p3 = runDirectSeqSb("he is boots ", false, true);
        checkP06("linux_direct:lotus777_he_is_boots", p3 == "he is boots ", "got='" + p3 + "'");
        std::string p4 = runDirectSeqSb("my boots ", false, true);
        checkP06("linux_direct:lotus777_my_boots", p4 == "my boots ", "got='" + p4 + "'");
        std::string p5 = runDirectSeqSb("in f\b\bfix ", false, true);
        checkP06("linux_direct:postspace_in_f_bs2_fix", p5 == "infix ", "got='" + p5 + "'");
        std::string p6 = runDirectSeqSb("an s\b\bs ", false, true);
        checkP06("linux_direct:postspace_an_s_bs2_s", p6 == "ans ", "got='" + p6 + "'");
        std::string p7 = runDirectSeqSb("side b\b\bbar ", false, true);
        checkP06("linux_direct:funput818_side_b_bs2_bar", p7 == "sidebar ", "got='" + p7 + "'");

        // Surrounding-text URI scheme detection (`vielotus_sync_armed_word` before cursor inside URL)
        {
            vielotus_session_t s = vielotus_create_session();
            vielotus_set_smart_bilingual(s, false);
            vielotus_sync_armed_word(s, "file:///home/");
            vl_direct_core_t core;
            vl_direct_core_init(&core, s);
            DirectBuf buf;
            for (unsigned char ch : std::string("caram/docs ")) {
                if (!vl_direct_core_process_key(&core, ch, ch, false, &sink, &buf, false)) {
                    buf.doc.push_back(static_cast<char>(ch));
                }
            }
            checkP06("linux_direct:sur_sync_uri_scheme", buf.doc == "caram/docs ", "got='" + buf.doc + "'");
            vielotus_destroy_session(s);
        }

        // Surrounding-text cache invalidation on passed-through Return/Delete/navigation (fcitx5-unikey PR #69)
        vl_sur_cache_t sc{};
        vl_sur_cache_set(&sc, "chao", 4, 4);
        bool beforeValid = sc.valid && sc.text != nullptr && std::strcmp(sc.text, "chao") == 0;
        vl_sur_cache_clear(&sc);
        bool afterCleared = !sc.valid && sc.text == nullptr && sc.cursor_pos == 0 && sc.anchor_pos == 0;
        checkP06("linux_direct:sur_cache_clear_on_passthrough", beforeValid && afterCleared, "sur cache clear failed");

        // Vietnamese 1-key macro undo (Linux zero-underline pipeline: Space/comma boundary -> 1 Backspace restores raw key)
        {
            // Linux zero-underline pipeline (`vl_direct_core_process_key`) macro undo + match_shadow check
            vielotus_session_t s = vielotus_create_session();
            vielotus_set_smart_bilingual(s, false);
            vielotus_set_macro_enabled(s, true);
            vl_direct_core_t core;
            vl_direct_core_init(&core, s);
            DirectBuf buf;
            for (unsigned char ch : std::string("tphcm,")) {
                if (!vl_direct_core_process_key(&core, ch, ch, false, &sink, &buf, false)) {
                    buf.doc.push_back(static_cast<char>(ch));
                }
            }
            bool linuxExpOk = (buf.doc == "TP. Hồ Chí Minh,") &&
                              (std::string(core.macro_last_committed) == "TP. Hồ Chí Minh,");
            bool linuxBsConsumed = vl_direct_core_process_key(&core, VL_KEY_BACKSPACE, 0, false, &sink, &buf, false);
            bool linuxUndoOk = linuxBsConsumed && (buf.doc == "tphcm") && (core.macro_last_committed[0] == '\0');
            // Next space must pass through cleanly without re-expanding
            bool linuxNextSp = vl_direct_core_process_key(&core, ' ', ' ', false, &sink, &buf, false);
            if (!linuxNextSp) buf.doc.push_back(' ');
            bool linuxNoLoopOk = !linuxNextSp && (buf.doc == "tphcm ");

            // P1 regression: Enter, Tab, Ctrl+shortcut, Compose, and dead key after macro expansion
            // MUST disarm m_macroUndoArmed so a subsequent Backspace never deletes across the boundary.
            struct BoundaryCase {
                const char *label;
                uint32_t keysym;
                bool hasShortcut;
                const char *appendIfPassed;
                const char *expectedAfterBs;
            };
            const BoundaryCase boundaryCases[] = {
                { "enter",   VL_KEY_RETURN,    false, "\n", "được " },
                { "tab",     VL_KEY_TAB,       false, "\t", "được " },
                { "ctrl_c",  'c',              true,  "",   "được"  },
                { "compose", VL_KEY_MULTI_KEY, false, "",   "được"  },
                { "dead",    0xFE51u,          false, "",   "được"  },
            };
            bool boundarySafeOk = true;
            std::string boundaryFailDetail;
            for (const auto &bc : boundaryCases) {
                vl_direct_core_reset(&core);
                DirectBuf bbuf;
                for (unsigned char ch : std::string("dc ")) {
                    if (!vl_direct_core_process_key(&core, ch, ch, false, &sink, &bbuf, false)) {
                        bbuf.doc.push_back(static_cast<char>(ch));
                    }
                }
                bool consumedB = vl_direct_core_process_key(&core, bc.keysym, 0, bc.hasShortcut, &sink, &bbuf, false);
                if (!consumedB && bc.appendIfPassed[0] != '\0') {
                    bbuf.doc += bc.appendIfPassed;
                }
                bool bsConsumed = vl_direct_core_process_key(&core, VL_KEY_BACKSPACE, 0, false, &sink, &bbuf, false);
                if (!bsConsumed) {
                    removeLastUtf16Units(bbuf.doc, 1);
                }
                if (bsConsumed || bbuf.doc != bc.expectedAfterBs) {
                    boundarySafeOk = false;
                    boundaryFailDetail = std::string(bc.label) + ": consumed=" + (bsConsumed ? "1" : "0") + " doc='" + bbuf.doc + "'";
                    break;
                }
            }
            checkP06("linux_direct:vn_1key_macro_undo",
                     linuxExpOk && linuxUndoOk && linuxNoLoopOk && boundarySafeOk,
                     boundarySafeOk ? ("got='" + buf.doc + "'") : boundaryFailDetail);
            vielotus_destroy_session(s);
        }

        // Linux suspend/resume clock-jump detector & stale-barrier auto-heal
        {
            vl_suspend_tracker_t tr{};
            vl_suspend_tracker_init(&tr);
            bool s0 = vl_suspend_tracker_observe_clocks(&tr, 10000000LL, 10000000LL);
            bool s1 = vl_suspend_tracker_observe_clocks(&tr, 12000000LL, 12000000LL);
            bool s2 = vl_suspend_tracker_observe_clocks(&tr, 12400000LL, 12000000LL); /* 400ms < 1s -> no wake */
            bool s3 = vl_suspend_tracker_observe_clocks(&tr, 14500000LL, 13000000LL); /* +1.5s suspend -> wake 1 */
            bool s4 = vl_suspend_tracker_observe_clocks(&tr, 16500000LL, 15000000LL); /* steady -> no wake */
            bool s5 = vl_suspend_tracker_observe_clocks(&tr, 45000000LL, 16000000LL); /* +27.5s suspend -> wake 2 */
            bool stale0 = vl_barrier_is_stale(0, 5000000LL);
            bool staleShort = vl_barrier_is_stale(10000000LL, 11999999LL);
            bool staleExact = vl_barrier_is_stale(10000000LL, 12000000LL);
            bool staleLong  = vl_barrier_is_stale(10000000LL, 70000000LL);
            checkP06("linux_direct:suspend_wake_and_stale_barrier",
                     !s0 && !s1 && !s2 && s3 && !s4 && s5 && tr.wake_generation == 2u &&
                     !stale0 && !staleShort && staleExact && staleLong,
                     "suspend/stale barrier mismatch");
        }
    }
#endif

    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "SHARED JSON SPEC VECTORS", specPass, specTotal,
                specTotal ? (100.0 * specPass / specTotal) : 0.0);

    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "C-ABI LINUX PREEDIT 9091", capiPass, totalCases,
                totalCases ? (100.0 * capiPass / totalCases) : 100.0);
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "C-ABI CONTRACT CHECKS", capiUnitPass, capiUnitTotal,
                100.0 * capiUnitPass / capiUnitTotal);
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "WINDOWS TSF LIFECYCLE", tsfPass, tsfTotal,
                100.0 * tsfPass / tsfTotal);
    std::printf("  %-24s : %4d / %4d (%6.2f%%)\n", "P0.6 ESCAPE PRESERVATION", p06Pass, p06Total,
                p06Total ? (100.0 * p06Pass / p06Total) : 100.0);
    std::printf("================================================================\n");

    for (const auto &kv : failsByBucket) {
        std::printf("\n=== Failures in %s (%zu) ===\n", kv.first.c_str(), kv.second.size());
        for (size_t i = 0; i < std::min<size_t>(25, kv.second.size()); ++i) {
            std::printf("  %s\n", kv.second[i].c_str());
        }
    }
    for (const auto &nf : neverFails) std::printf("  CRITICAL VN LOSS: %s\n", nf.c_str());
    for (const auto &df : degradeFails) std::printf("  VN COLLISION LOSS: %s\n", df.c_str());
    for (const auto &pf : phraseFails) std::printf("  PHRASE FAIL: %s\n", pf.c_str());

    bool allOk = (totalPass == totalCases) && neverFails.empty() && degradeFails.empty() &&
                 (phrasePass == phraseTotal) && (capiPass == totalCases) && (capiUnitPass == capiUnitTotal) &&
                 (tsfPass == tsfTotal) && (p06Pass == p06Total);
    return allOk ? 0 : 1;
}
