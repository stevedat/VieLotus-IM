// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)

import Foundation

/// Pure phonetic configuration for Vietnamese syllable shaping.
/// Contains zero bilingual, spell-checker, or English lexicon dependencies.
internal struct SyllableKernelOptions: Equatable, Sendable {
    let inputMethod: InputMethodType
    let grammarProfile: GrammarProfile
    let modernOrthography: Bool
    let relaxedCoda: Bool
    let quickTelex: Bool
    let genZMode: Bool
    let simpleTelex: Bool
    /// When `true` (`smartBilingualEnabled == false`), deferred modifiers and initial `đ`
    /// operate strictly according to Vietnamese phonetics without English collision suppression.
    let pureVietnameseMode: Bool

    internal init(
        inputMethod: InputMethodType,
        grammarProfile: GrammarProfile,
        modernOrthography: Bool,
        relaxedCoda: Bool,
        quickTelex: Bool,
        genZMode: Bool,
        simpleTelex: Bool,
        pureVietnameseMode: Bool
    ) {
        self.inputMethod = inputMethod
        self.grammarProfile = grammarProfile
        self.modernOrthography = modernOrthography
        self.relaxedCoda = relaxedCoda
        self.quickTelex = quickTelex
        self.genZMode = genZMode
        self.simpleTelex = simpleTelex
        self.pureVietnameseMode = pureVietnameseMode
    }
}

/// Canonical decomposition of a Vietnamese syllable token array into contiguous ranges
/// (`onset`, `nucleus`, `coda`) respecting labialized `qu-` and palatal `gi-` initial digraphs.
internal struct SyllableComponents: Equatable, Sendable {
    let onsetRange: Range<Int>
    let nucleusRange: Range<Int>
    let codaRange: Range<Int>

    var hasNucleus: Bool { !nucleusRange.isEmpty }
    var hasCoda: Bool { !codaRange.isEmpty }
}

/// Pure, stateless Vietnamese Phonetic Syllable Kernel shared across `VietnameseEngine`
/// (Telex + VNI) and `InputGrammarParser` (SenFlex).
///
/// Architectural boundary invariant: this file MUST NOT import or call `SmartBilingualDetector`,
/// `BilingualIntentArbiter`, `SpellCheckerProvider`, `NSSpellChecker`, or any English lexicon.
/// Bilingual detection and English restoration remain strictly layered outside this kernel.
internal enum VietnameseSyllableKernel {

    /// Onsets whose codaless, glideless open syllable with horn is spelled `uơ` rather than `ươ`
    /// (`uở`, `huơ`, `khuơ`, `thuở`, and `quơ`/`quớ`/`quờ`/`quở`).
    /// Mid-word prefixes on all other onsets (`trươ-`, `đươ-`, `lươ-`, ...) stay `ươ`.
    private static let openUnhornedUOOnsets: Set<String> = ["", "h", "kh", "th", "q"]

    private static let lateCircumflexCodasE: Set<String> = [
        "", "c", "ch", "m", "n", "ng", "nh", "p", "t", "u"
    ]

    private static let lateCircumflexCodasAO: Set<String> = [
        "", "c", "ch", "m", "n", "ng", "nh", "p", "t", "u", "y", "i", "o"
    ]

    private static let toneChangingDiphthongsModifiedSecond: Set<String> = [
        "uê", "iê", "yê", "uô", "ươ", "ưo", "uơ", "oă", "uâ"
    ]

    private static let orthographyDependentOpenDiphthongs: Set<String> = [
        "oa", "oe", "uy"
    ]

    /// Returns `true` when `uIndex` holds the labial glide `u` immediately following initial `q`/`Q`.
    @inline(__always)
    internal static func isAfterQ(_ chars: [Character], uIndex: Int) -> Bool {
        uIndex >= 1 && Character(chars[uIndex - 1].lowercased()) == "q"
    }

    /// Segments `chars` into canonical `(onset, nucleus, coda)` ranges with `qu-` and `gi-` handling.
    internal static func segment(_ chars: [Character]) -> SyllableComponents {
        let count = chars.count
        var i = 0
        while i < count && !VietnameseEngine.isVietnameseVowel(chars[i]) {
            i += 1
        }
        guard i < count else {
            return SyllableComponents(onsetRange: 0..<count, nucleusRange: count..<count, codaRange: count..<count)
        }

        let firstLower = Character(chars[i].lowercased())
        if i == 1 && Character(chars[0].lowercased()) == "q" && firstLower == "u" {
            if i + 1 < count && VietnameseEngine.isVietnameseVowel(chars[i + 1]) {
                i += 1
            }
        } else if i == 1 && Character(chars[0].lowercased()) == "g" && firstLower == "i" {
            if i + 1 < count && VietnameseEngine.isVietnameseVowel(chars[i + 1]) &&
               Character(chars[i + 1].lowercased()) != "i" {
                i += 1
            }
        }

        let nucleusStart = i
        while i < count && VietnameseEngine.isVietnameseVowel(chars[i]) {
            i += 1
        }
        return SyllableComponents(
            onsetRange: 0..<nucleusStart,
            nucleusRange: nucleusStart..<i,
            codaRange: i..<count
        )
    }

    /// Returns `true` if the lowercase onset uses unhorned open `uơ` when no coda or offglide follows.
    @inline(__always)
    internal static func shouldUseOpenUnhornedUO(onsetLower: String) -> Bool {
        openUnhornedUOOnsets.contains(onsetLower)
    }

    /// Returns `true` when the raw keystroke stream explicitly placed a horn modifier on `u`
    /// (`uw` in Telex, `u7` in VNI) before `o` was typed (e.g. `uwfo -> ườ`, `thuwowngr -> thưởng`),
    /// distinguishing explicit compound `ươ` input from `uo + w` / `uo + 7` (`huow -> huơ`, `thuowr -> thuở`).
    internal static func hasExplicitUHornBeforeO(_ chars: [Character], inputMethod: InputMethodType) -> Bool {
        let hornKey: Character = (inputMethod == .vni) ? "7" : "w"
        var seenU = false
        var seenHornAfterU = false
        for ch in chars {
            let lower = Character(ch.lowercased())
            if lower == "u" {
                seenU = true
            } else if lower == hornKey && seenU {
                seenHornAfterU = true
            } else if lower == "o" {
                return seenHornAfterU
            }
        }
        return false
    }

    /// Single authoritative horn cluster normalization for both Telex and VNI:
    /// 1. When `harmonizeUPlusO` is `true`, upgrades adjacent `ưo` → `ươ` (never crossing `qu-`).
    /// 2. Always repairs accidental `qươ` → `quơ`.
    /// 3. When `normalizeOpenUO` is `true`, spells codaless, glideless open `ươ` as `uơ`
    ///    for the orthographic onset set `{"", "h", "kh", "th", "q"}` (`uở`, `huơ`, `khuơ`, `thuở`, `quơ`).
    internal static func harmonizeAndNormalizeUO(
        _ chars: inout [Character],
        harmonizeUPlusO: Bool,
        normalizeOpenUO: Bool
    ) {
        guard chars.count >= 2 else { return }

        if harmonizeUPlusO {
            for idx in 0..<(chars.count - 1) {
                if !isAfterQ(chars, uIndex: idx),
                   Character(chars[idx].lowercased()) == "ư",
                   Character(chars[idx + 1].lowercased()) == "o" {
                    chars[idx + 1] = chars[idx + 1].isUppercase ? "Ơ" : "ơ"
                }
            }
        }

        // Labialized `qu-` onset never carries a horn on `u` (qươ -> quơ).
        if chars.count >= 3,
           Character(chars[0].lowercased()) == "q",
           Character(chars[1].lowercased()) == "ư" {
            let third = Character(chars[2].lowercased())
            if third == "ơ" || third == "o" || VietnameseEngine.isVietnameseVowel(chars[2]) {
                chars[1] = chars[1].isUppercase ? "U" : "u"
            }
        }

        guard normalizeOpenUO else { return }
        let parts = segment(chars)
        guard !parts.hasCoda, parts.nucleusRange.count == 2 else { return }
        let uIdx = parts.nucleusRange.lowerBound
        let oIdx = uIdx + 1
        guard Character(chars[uIdx].lowercased()) == "ư",
              Character(chars[oIdx].lowercased()) == "ơ" else {
            return
        }
        let onsetLower = String(chars[parts.onsetRange]).lowercased()
        if shouldUseOpenUnhornedUO(onsetLower: onsetLower) {
            chars[uIdx] = chars[uIdx].isUppercase ? "U" : "u"
        }
    }

    /// Returns `true` when `u` at `idx` in VNI (`7`) is the trailing semivowel offglide of `uou`/`ươu`/`uôu`
    /// and the backward scan should continue to `o`/`ơ`/`ô`.
    @inline(__always)
    internal static func isVNITrailingOffglideU(precededByLower prevLower: Character) -> Bool {
        prevLower == "o" || prevLower == "ơ" || prevLower == "ô"
    }

    /// Valid deferred Telex circumflex patterns across a single open falling offglide:
    /// `au + a -> âu`, `ay + a -> ây`, `eu + e -> êu` (incl. `iêu`/`yêu`), `oi + o -> ôi` (incl. `uôi`).
    /// Explicitly rejects `oa + o` (`khoao`, `ngoao`) and `oe + o` (`khoeo`, `ngoeo`).
    @inline(__always)
    internal static func isValidDeferredOffglideCircumflex(
        modifierLower: Character,
        midLower: Character,
        lastLower: Character
    ) -> Bool {
        guard midLower == modifierLower else { return false }
        switch modifierLower {
        case "a": return lastLower == "u" || lastLower == "y"
        case "e": return lastLower == "u"
        case "o": return lastLower == "i"
        default: return false
        }
    }

    /// Allowed trailing codas when attaching a late circumflex after an inline tone key
    /// (e.g. `bieseng -> biếng`, `buofong -> buồng`, `chuyesen -> chuyến`, `huese -> huế`).
    @inline(__always)
    internal static func validLateCircumflexCodas(for modifierLower: Character) -> Set<String> {
        modifierLower == "e" ? lateCircumflexCodasE : lateCircumflexCodasAO
    }

    /// Returns `true` when extending a plain-`e` stem ending in `n`/`c` with `h` (`đenh`, `đech`)
    /// so post-coda overflow locking waits for a deferred Telex `e` (`ddenhe -> đênh`, `ddeches -> đếch`).
    internal static func isPendingPalatalCodaBeforeCircumflexE(
        stemChars: [Character],
        nextChar: Character
    ) -> Bool {
        guard nextChar.lowercased() == "h",
              let last = stemChars.last else {
            return false
        }
        let lastLower = Character(last.lowercased())
        guard lastLower == "n" || lastLower == "c" else {
            return false
        }
        let parts = segment(stemChars)
        guard parts.nucleusRange.count == 1 else { return false }
        return Character(stemChars[parts.nucleusRange.lowerBound].lowercased()) == "e"
    }

    /// Authoritative tone-placement target for two-vowel nuclei across Telex & VNI and both orthographies:
    /// - Labialized `qu-` and palatal `gi-` shift tone onto the second vowel.
    /// - Double-`o` monophthong with coda (`boong`, `cooc`, `choong`, `goong`, `mooc`, `phooc`, `sooc`, `toong`)
    ///   places tone on the second `o` (`boóng`, `coóc`).
    /// - Any other non-falling diphthong followed by a valid coda places tone on the second vowel.
    /// - Open `oa`, `oe`, `uy` obey `modern` (`hoà`/`khoẻ`/`tuý` vs. `hòa`/`khỏe`/`túy`).
    /// - Modified open diphthongs (`uê`, `iê`, `yê`, `uô`, `ươ`, `ưo`, `uơ`, `oă`, `uâ`) ALWAYS place tone
    ///   on the modified second vowel in BOTH modern and traditional orthography (`huế`, `thuế`, `tuệ`).
    internal static func resolveDiphthongToneIndex(
        firstVowel: Character,
        secondVowel: Character,
        vowelIndices: [Int],
        chars: [Character],
        modern: Bool,
        trailingIsValidCoda: Bool
    ) -> Int {
        let isFallingOffglide =
            secondVowel == "u" ||
            (secondVowel == "o" && firstVowel != "u" && firstVowel != "o") ||
            (secondVowel == "i" && firstVowel != "u") ||
            (secondVowel == "y" && firstVowel != "u")
        let hasCoda = trailingIsValidCoda && !isFallingOffglide

        if vowelIndices[0] > 0 && Character(chars[vowelIndices[0] - 1].lowercased()) == "q" && firstVowel == "u" {
            return vowelIndices[1]
        }
        if vowelIndices[0] > 0 && Character(chars[vowelIndices[0] - 1].lowercased()) == "g" && firstVowel == "i" && vowelIndices.count > 1 {
            return vowelIndices[1]
        }
        if hasCoda {
            return vowelIndices[1]
        }

        let pair = "\(firstVowel)\(secondVowel)"
        if orthographyDependentOpenDiphthongs.contains(pair) {
            return modern ? vowelIndices[1] : vowelIndices[0]
        }
        if toneChangingDiphthongsModifiedSecond.contains(pair) {
            return vowelIndices[1]
        }
        return vowelIndices[0]
    }

    private static let validToneCodas: Set<String> = ["", "c", "ch", "g", "h", "k", "m", "n", "ng", "nh", "p", "t"]

    /// Returns `true` when `chars` ends in a valid Vietnamese syllable or single informal relaxed coda (`g`, `h`, `k`)
    /// without disjoint vowel runs or trailing rejected modifier/tone consonants (e.g. `"acf"` -> `"cf"`,
    /// `"acfa"` -> `"cfa"`), preventing subsequent tone keys from firing on malformed stems (`acfx`, `acfas`).
    internal static func hasValidTrailingCodaForTone(_ chars: [Character], relaxedCoda: Bool) -> Bool {
        let _ = relaxedCoda
        let parts = segment(chars)
        guard parts.hasNucleus else { return false }
        if parts.codaRange.isEmpty { return true }
        for idx in parts.codaRange {
            if VietnameseEngine.isVietnameseVowel(chars[idx]) {
                return false
            }
        }
        let coda = String(chars[parts.codaRange]).lowercased()
        return validToneCodas.contains(coda)
    }

    /// Checked syllables (`-c`, `-ch`, `-p`, `-t`) admit only level, acute (`sắc`), or dot (`nặng`) tones.
    @inline(__always)
    internal static func isLegalTone(_ tone: VietnameseTone, forStopCoda isStopCoda: Bool) -> Bool {
        !isStopCoda || tone == .none || tone == .acute || tone == .dot
    }

    /// Returns `true` when an immediately following legal stop-coda tone (`s`/`j` or `1`/`5`)
    /// should retract a single previously emitted invalid stop-coda tone (`f`/`r`/`x` or `2`/`3`/`4`)
    /// so self-corrections like `acfs -> ác`, `awcfs -> ắc`, and `ac21 -> ác` succeed without flashing `àc`.
    @inline(__always)
    internal static func canRecoverRejectedStopCodaTone(
        hasPendingRejectedTone: Bool,
        existingTone: VietnameseTone,
        incomingTone: VietnameseTone
    ) -> Bool {
        hasPendingRejectedTone &&
            existingTone == .none &&
            (incomingTone == .acute || incomingTone == .dot)
    }

    /// Returns `true` if deferred Telex vowel modifier characters remain ahead in `remainingChars`.
    @inline(__always)
    internal static func hasDeferredShapeModifierAhead<S: Sequence>(_ remainingChars: S) -> Bool where S.Element == Character {
        remainingChars.contains { ch in
            let c = ch.lowercased()
            return c == "a" || c == "e" || c == "o" || c == "w"
        }
    }

    /// Guarantees canonical precomposed Unicode NFC output for rendered syllables.
    @inline(__always)
    internal static func precomposedNFC(_ chars: [Character]) -> String {
        String(chars).precomposedStringWithCanonicalMapping
    }
}
