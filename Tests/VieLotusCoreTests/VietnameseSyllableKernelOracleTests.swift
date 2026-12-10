// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)

import XCTest
@testable import VieLotusCore

/// Permanent regression and 7,088-syllable phonetic oracle gate for `VietnameseSyllableKernel`.
/// Exercises pure Vietnamese typing (`smartBilingualEnabled == false`) across Telex and VNI in both
/// modern and traditional orthographies, plus targeted P0/P1/P2 keystroke-by-keystroke traces.
final class VietnameseSyllableKernelOracleTests: XCTestCase {

    private struct CharSpec {
        let base: Character
        let shape: Character? // "c" = circumflex, "b" = breve, "h" = horn, "d" = stroke
        let tone: Int         // 0..5
    }

    private static let loanwordOutliers: Set<String> = ["basoi", "palăng"]

    private static let vowelRows: [(base: Character, shape: Character?, chars: [Character])] = [
        ("a", nil, Array("aáàảãạ")),
        ("a", "c", Array("âấầẩẫậ")),
        ("a", "b", Array("ăắằẳẵặ")),
        ("e", nil, Array("eéèẻẽẹ")),
        ("e", "c", Array("êếềểễệ")),
        ("i", nil, Array("iíìỉĩị")),
        ("o", nil, Array("oóòỏõọ")),
        ("o", "c", Array("ôốồổỗộ")),
        ("o", "h", Array("ơớờởỡợ")),
        ("u", nil, Array("uúùủũụ")),
        ("u", "h", Array("ưứừửữự")),
        ("y", nil, Array("yýỳỷỹỵ")),
    ]

    private static let charMap: [Character: CharSpec] = {
        var map: [Character: CharSpec] = ["đ": CharSpec(base: "d", shape: "d", tone: 0)]
        for row in vowelRows {
            for (tone, ch) in row.chars.enumerated() {
                map[ch] = CharSpec(base: row.base, shape: row.shape, tone: tone)
            }
        }
        return map
    }()

    private static let composeMap: [String: Character] = {
        var map: [String: Character] = [:]
        for row in vowelRows {
            let sh = row.shape.map(String.init) ?? ""
            for (tone, ch) in row.chars.enumerated() {
                map["\(row.base)|\(sh)|\(tone)"] = ch
            }
        }
        return map
    }()

    private static let telexTones: [Int: String] = [1: "s", 2: "f", 3: "r", 4: "x", 5: "j"]
    private static let vniTones: [Int: String] = [1: "1", 2: "2", 3: "3", 4: "4", 5: "5"]
    private static let asciiVowels: Set<Character> = ["a", "e", "i", "o", "u", "y"]

    private static func shapeKey(base: Character, shape: Character, isVNI: Bool) -> String {
        if !isVNI {
            if shape == "d" { return "d" }
            if shape == "c" { return String(base) }
            return "w"
        }
        switch shape {
        case "d": return "9"
        case "c": return "6"
        case "b": return "8"
        default: return "7"
        }
    }

    private static func encodeCanonical(_ word: String, isVNI: Bool, modern: Bool) -> (raw: String, expected: String)? {
        let nfc = word.precomposedStringWithCanonicalMapping
        guard !loanwordOutliers.contains(nfc) else { return nil }
        let specs = nfc.map { charMap[$0] ?? CharSpec(base: $0, shape: nil, tone: 0) }
        guard !specs.isEmpty else { return nil }

        // Skip double ASCII base vowels like "boong"/"cooc" in Telex (raw "oo" maps to "ô").
        if !isVNI {
            for idx in 0..<(specs.count - 1) {
                if specs[idx].base == specs[idx + 1].base &&
                   ["a", "e", "o"].contains(specs[idx].base) &&
                   specs[idx].shape == nil && specs[idx + 1].shape == nil {
                    return nil
                }
            }
        }

        var i = 0
        if specs.count >= 2 && specs[0].base == "q" && specs[1].base == "u" && specs[1].shape == nil && specs[1].tone == 0 {
            i = 2
        } else if specs.count >= 3 && specs[0].base == "g" && specs[1].base == "i" && specs[1].shape == nil && specs[1].tone == 0 && asciiVowels.contains(specs[2].base) {
            i = 2
        } else {
            while i < specs.count && !asciiVowels.contains(specs[i].base) { i += 1 }
        }
        var j = i
        while j < specs.count && asciiVowels.contains(specs[j].base) { j += 1 }

        let onset = Array(specs[0..<i])
        let nucleus = Array(specs[i..<j])
        let coda = Array(specs[j..<specs.count])
        let tone = nucleus.first(where: { $0.tone != 0 })?.tone ?? 0

        var expected = nfc
        if coda.isEmpty && nucleus.count == 2 && tone != 0 && nucleus[0].shape == nil && nucleus[1].shape == nil {
            let pair = "\(nucleus[0].base)\(nucleus[1].base)"
            if pair == "oa" || pair == "oe" || pair == "uy" {
                let onsetStr = String(onset.map { $0.shape == "d" ? Character("đ") : $0.base })
                let c0 = modern ? nucleus[0].base : (composeMap["\(nucleus[0].base)||\(tone)"] ?? nucleus[0].base)
                let c1 = modern ? (composeMap["\(nucleus[1].base)||\(tone)"] ?? nucleus[1].base) : nucleus[1].base
                expected = onsetStr + String([c0, c1])
            }
        }

        var raw = ""
        for sp in onset {
            raw.append(sp.base)
            if let sh = sp.shape { raw.append(shapeKey(base: sp.base, shape: sh, isVNI: isVNI)) }
        }
        var k = 0
        while k < nucleus.count {
            let sp = nucleus[k]
            if k + 1 < nucleus.count && sp.base == "u" && sp.shape == "h" && nucleus[k + 1].base == "o" && nucleus[k + 1].shape == "h" {
                raw.append("uo")
                raw.append(isVNI ? "7" : "w")
                k += 2
                continue
            }
            raw.append(sp.base)
            if let sh = sp.shape { raw.append(shapeKey(base: sp.base, shape: sh, isVNI: isVNI)) }
            k += 1
        }
        for sp in coda { raw.append(sp.base) }
        if tone != 0 { raw.append((isVNI ? vniTones : telexTones)[tone] ?? "") }
        return (raw, expected)
    }

    private func typeSession(
        _ seq: String,
        method: InputMethodType,
        profile: GrammarProfile = .senFlex,
        smartBilingual: Bool = false,
        modern: Bool = true
    ) -> (final: String, steps: [String]) {
        let session = InputSessionManager()
        session.setInputMethod(method)
        session.setGrammarProfile(profile)
        session.setSmartBilingualEnabled(smartBilingual)
        session.setModernOrthography(modern)
        var steps: [String] = []
        for ch in seq {
            _ = session.handleCharacter(ch)
            let out = session.currentOutput()
            XCTAssertEqual(out, out.precomposedStringWithCanonicalMapping, "Non-NFC intermediate output for '\(seq)'")
            steps.append(out)
        }
        let commitAction = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: " ")
        let committed: String
        switch commitAction {
        case .commit(_, let text, _):
            committed = text
        default:
            committed = steps.last ?? ""
        }
        XCTAssertEqual(committed, committed.precomposedStringWithCanonicalMapping, "Non-NFC committed output for '\(seq)'")
        return (committed, steps)
    }

    func testFullDictionaryCanonicalTelexAndVNIBothOrthographies() {
        let syllables = VietnameseSyllableDictionary.shared.syllables.sorted()
        let configs: [(InputMethodType, Bool, String)] = [
            (.telex, true, "telex-modern"),
            (.telex, false, "telex-classic"),
            (.vni, true, "vni-modern"),
            (.vni, false, "vni-classic"),
        ]
        for (method, modern, label) in configs {
            let engine = VietnameseEngine()
            engine.inputMethod = method
            engine.grammarProfile = .senFlex
            engine.smartBilingualEnabled = false
            engine.modernOrthography = modern

            var failures: [String] = []
            for word in syllables {
                guard let pair = Self.encodeCanonical(word, isVNI: method == .vni, modern: modern) else { continue }
                let got = engine.transform(Array(pair.raw))
                if got != pair.expected {
                    failures.append("\(pair.raw)->\(got) (exp \(pair.expected))")
                }
            }
            XCTAssertTrue(
                failures.isEmpty,
                "[\(label)] \(failures.count) failures: \(failures.prefix(15).joined(separator: ", "))"
            )
        }
    }

    func testP0P1P2VietnameseDiacriticRegressions() {
        // P0: Classic orthography 'uê' always places tone on 'ê'.
        for (raw, exp, method) in [
            ("huees", "huế", InputMethodType.telex),
            ("dueej", "duệ", .telex),
            ("thuees", "thuế", .telex),
            ("tueej", "tuệ", .telex),
            ("uees", "uế", .telex),
            ("hue61", "huế", .vni),
            ("hue16", "huế", .vni),
            ("due65", "duệ", .vni),
        ] {
            XCTAssertEqual(typeSession(raw, method: method, smartBilingual: false, modern: false).final, exp, raw)
        }

        // P0: VNI double-o tone placement on the second 'o'.
        for (raw, exp) in [
            ("boong1", "boóng"), ("choong2", "choòng"), ("cooc1", "coóc"), ("goong2", "goòng"),
            ("mooc1", "moóc"), ("phooc1", "phoóc"), ("sooc1", "soóc"), ("toong2", "toòng"),
        ] {
            XCTAssertEqual(typeSession(raw, method: .vni, smartBilingual: false).final, exp, raw)
        }

        // P0: 'quơ' never flashes 'qươ'; open 'uơ' stays 'uơ' without breaking explicit 'uw' compounds.
        let quows = typeSession("quows", method: .telex, smartBilingual: false)
        XCTAssertEqual(quows.final, "quớ")
        XCTAssertFalse(quows.steps.contains("qươ"), "quows flashed 'qươ': \(quows.steps)")
        for (raw, exp, method) in [
            ("quow", "quơ", InputMethodType.telex),
            ("huow", "huơ", .telex),
            ("khuow", "khuơ", .telex),
            ("thuowr", "thuở", .telex),
            ("uowr", "uở", .telex),
            ("huwou", "hươu", .telex),
            ("thuwowngr", "thưởng", .telex),
            ("huo7", "huơ", .vni),
            ("thuo73", "thuở", .vni),
            ("bu7o7c1", "bước", .vni),
        ] {
            XCTAssertEqual(typeSession(raw, method: method, smartBilingual: false).final, exp, raw)
        }

        // P1: Telex deferred offglide circumflex, '-iêng' tone-before-mod, palatal 'đênh'/'đếch', VNI 'ươu'/'ưu'.
        for (raw, exp, method) in [
            ("aua", "âu", InputMethodType.telex),
            ("caya", "cây", .telex),
            ("caua", "câu", .telex),
            ("toio", "tôi", .telex),
            ("neues", "nếu", .telex),
            ("bieues", "biếu", .telex),
            ("khuaya", "khuây", .telex),
            ("yeue", "yêu", .telex),
            ("vayaj", "vậy", .telex),
            ("bieseng", "biếng", .telex),
            ("gieseng", "giếng", .telex),
            ("ddenhe", "đênh", .telex),
            ("ddeches", "đếch", .telex),
            ("khoao", "khoao", .telex),
            ("khoeo", "khoeo", .telex),
            ("buou7", "bươu", .vni),
            ("buou71", "bướu", .vni),
            ("ruou57", "rượu", .vni),
            ("buu7", "bưu", .vni),
            ("cuu71", "cứu", .vni),
        ] {
            XCTAssertEqual(typeSession(raw, method: method, smartBilingual: false).final, exp, raw)
        }

        // P1: Pure Vietnamese mode (SB=OFF) ignores English circumflex blocklist & allows deferred terminal 'd'.
        for (raw, exp) in [
            ("cocos", "cốc"), ("como", "côm"), ("honor", "hổn"), ("lana", "lân"), ("mama", "mâm"), ("sense", "sến"),
            ("dad", "đa"), ("daid", "đai"), ("daod", "đao"), ("daud", "đau"), ("diemde", "điêm"),
        ] {
            XCTAssertEqual(typeSession(raw, method: .telex, smartBilingual: false).final, exp, raw)
        }

        // P1: Stop-coda self-correction when an illegal tone precedes sắc/nặng (without flashing 'àc').
        let acfs = typeSession("acfs", method: .telex, smartBilingual: false)
        XCTAssertEqual(acfs.final, "ác")
        XCTAssertFalse(acfs.steps.contains("àc"), "acfs flashed illegal 'àc': \(acfs.steps)")
        for (raw, exp, method) in [
            ("awcfs", "ắc", InputMethodType.telex),
            ("achfs", "ách", .telex),
            ("apfs", "áp", .telex),
            ("ac21", "ác", .vni),
            ("a8c21", "ắc", .vni),
            ("ap21", "áp", .vni),
        ] {
            XCTAssertEqual(typeSession(raw, method: method, smartBilingual: false).final, exp, raw)
        }

        // P2: Smart Bilingual ON must preserve valid non-English Vietnamese words (no context).
        for (raw, exp) in [
            ("nhoas", "nhoá"), ("nhoes", "nhoé"), ("xoej", "xoẹ"), ("Soaf", "Soà"),
            ("queeus", "quếu"), ("queeuf", "quều"), ("quyus", "quýu"),
        ] {
            XCTAssertEqual(typeSession(raw, method: .telex, smartBilingual: true, modern: true).final, exp, raw)
        }
    }
}
