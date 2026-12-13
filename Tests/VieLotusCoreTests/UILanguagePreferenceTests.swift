import XCTest
@testable import VieLotusCore

final class UILanguagePreferenceTests: XCTestCase {
    func testFromStoredNormalizesAllSixteenModesAliasesAndUnknownValues() {
        XCTAssertEqual(UILanguagePreference.allCases.count, 16)
        XCTAssertEqual(ResolvedUILanguage.allCases.count, 15)

        XCTAssertEqual(UILanguagePreference.fromStored(nil), .auto)
        XCTAssertEqual(UILanguagePreference.fromStored(""), .auto)
        XCTAssertEqual(UILanguagePreference.fromStored("   "), .auto)
        XCTAssertEqual(UILanguagePreference.fromStored("AUTO"), .auto)
        XCTAssertEqual(UILanguagePreference.fromStored(" vi "), .vietnamese)
        XCTAssertEqual(UILanguagePreference.fromStored("VI"), .vietnamese)
        XCTAssertEqual(UILanguagePreference.fromStored("en"), .english)
        XCTAssertEqual(UILanguagePreference.fromStored(" EN "), .english)
        XCTAssertEqual(UILanguagePreference.fromStored("es"), .spanish)
        XCTAssertEqual(UILanguagePreference.fromStored("PT"), .portuguese)
        XCTAssertEqual(UILanguagePreference.fromStored("fr"), .french)
        XCTAssertEqual(UILanguagePreference.fromStored("de"), .german)
        XCTAssertEqual(UILanguagePreference.fromStored("id"), .indonesian)
        XCTAssertEqual(UILanguagePreference.fromStored("in"), .indonesian)
        XCTAssertEqual(UILanguagePreference.fromStored("it"), .italian)
        XCTAssertEqual(UILanguagePreference.fromStored("zh-hans"), .chineseSimplified)
        XCTAssertEqual(UILanguagePreference.fromStored("zh_Hans"), .chineseSimplified)
        XCTAssertEqual(UILanguagePreference.fromStored("zh-CN"), .chineseSimplified)
        XCTAssertEqual(UILanguagePreference.fromStored("zh"), .chineseSimplified)
        XCTAssertEqual(UILanguagePreference.fromStored("zh-hant"), .chineseTraditional)
        XCTAssertEqual(UILanguagePreference.fromStored("zh-TW"), .chineseTraditional)
        XCTAssertEqual(UILanguagePreference.fromStored("zh-HK"), .chineseTraditional)
        XCTAssertEqual(UILanguagePreference.fromStored("ja"), .japanese)
        XCTAssertEqual(UILanguagePreference.fromStored("ko"), .korean)
        XCTAssertEqual(UILanguagePreference.fromStored("th"), .thai)
        XCTAssertEqual(UILanguagePreference.fromStored("ar"), .arabic)
        XCTAssertEqual(UILanguagePreference.fromStored("ru"), .russian)
        XCTAssertEqual(UILanguagePreference.fromStored("xx-unknown"), .auto)
        XCTAssertEqual(UILanguagePreference.fromStored("vi-VN"), .auto)
    }

    func testResolvedIsEnglishRespectsExplicitOverrides() {
        XCTAssertFalse(UILanguagePreference.vietnamese.resolvedIsEnglish(preferredLanguages: ["en-US"]))
        XCTAssertFalse(UILanguagePreference.vietnamese.resolvedIsEnglish(preferredLanguages: []))
        XCTAssertTrue(UILanguagePreference.english.resolvedIsEnglish(preferredLanguages: ["vi-VN"]))
        XCTAssertTrue(UILanguagePreference.english.resolvedIsEnglish(preferredLanguages: []))
        XCTAssertTrue(UILanguagePreference.arabic.resolvedIsEnglish(preferredLanguages: ["vi-VN"]))
        XCTAssertTrue(UILanguagePreference.japanese.resolvedIsEnglish(preferredLanguages: ["vi-VN"]))
    }

    func testResolvedLanguageAutoMatchesAllFifteenLocalesAndDefaultsToEnglish() {
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["vi-VN", "en-US"]), .vietnamese)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["en-US"]), .english)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["es-ES"]), .spanish)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["pt-BR"]), .portuguese)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["fr-FR"]), .french)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["de-DE"]), .german)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["id-ID"]), .indonesian)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["in-ID"]), .indonesian)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["it-IT"]), .italian)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["zh-Hans-CN"]), .chineseSimplified)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["zh-SG"]), .chineseSimplified)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["zh-Hant-TW"]), .chineseTraditional)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["zh-HK"]), .chineseTraditional)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["zh-MO"]), .chineseTraditional)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["ja-JP"]), .japanese)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["ko-KR"]), .korean)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["th-TH"]), .thai)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["ar-SA"]), .arabic)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["ru-RU"]), .russian)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["C"]), .english)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["POSIX"]), .english)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: ["tl-PH"]), .english)
        XCTAssertEqual(UILanguagePreference.auto.resolvedLanguage(preferredLanguages: []), .english)
    }

    func testResolvedLanguageRTLAndResourceFileSuffix() {
        for lang in ResolvedUILanguage.allCases {
            XCTAssertEqual(lang.isRTL, lang == .arabic)
            XCTAssertFalse(lang.resourceFileSuffix.isEmpty)
        }
        XCTAssertEqual(ResolvedUILanguage.chineseSimplified.resourceFileSuffix, "zh_hans")
        XCTAssertEqual(ResolvedUILanguage.chineseTraditional.resourceFileSuffix, "zh_hant")
        XCTAssertEqual(ResolvedUILanguage.japanese.resourceFileSuffix, "ja")
    }

    func testResolvedIsEnglishAutoMatchesPrimaryLocaleSubtag() {
        XCTAssertFalse(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["vi-VN", "en-US"]))
        XCTAssertFalse(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["vi"]))
        XCTAssertFalse(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["vi_VN"]))
        XCTAssertFalse(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["VI-vn"]))

        XCTAssertTrue(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["en-US", "vi-VN"]))
        XCTAssertTrue(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["en-GB"]))
        XCTAssertTrue(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["ja-JP"]))
        XCTAssertTrue(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: ["ar-EG"]))
        XCTAssertTrue(UILanguagePreference.auto.resolvedIsEnglish(preferredLanguages: []))
    }

    func testShortBadgesAndNativeDisplayNames() {
        XCTAssertEqual(UILanguagePreference.auto.shortBadge, "Auto")
        XCTAssertEqual(UILanguagePreference.vietnamese.shortBadge, "VI")
        XCTAssertEqual(UILanguagePreference.english.shortBadge, "EN")
        XCTAssertEqual(UILanguagePreference.spanish.shortBadge, "ES")
        XCTAssertEqual(UILanguagePreference.portuguese.shortBadge, "PT")
        XCTAssertEqual(UILanguagePreference.french.shortBadge, "FR")
        XCTAssertEqual(UILanguagePreference.german.shortBadge, "DE")
        XCTAssertEqual(UILanguagePreference.indonesian.shortBadge, "ID")
        XCTAssertEqual(UILanguagePreference.italian.shortBadge, "IT")
        XCTAssertEqual(UILanguagePreference.chineseSimplified.shortBadge, "简中")
        XCTAssertEqual(UILanguagePreference.chineseTraditional.shortBadge, "繁中")
        XCTAssertEqual(UILanguagePreference.japanese.shortBadge, "JA")
        XCTAssertEqual(UILanguagePreference.korean.shortBadge, "KO")
        XCTAssertEqual(UILanguagePreference.thai.shortBadge, "TH")
        XCTAssertEqual(UILanguagePreference.arabic.shortBadge, "AR")
        XCTAssertEqual(UILanguagePreference.russian.shortBadge, "RU")

        for pref in UILanguagePreference.allCases {
            XCTAssertFalse(pref.nativeDisplayName.isEmpty)
            XCTAssertFalse(pref.flagEmoji.isEmpty)
        }
    }
}
