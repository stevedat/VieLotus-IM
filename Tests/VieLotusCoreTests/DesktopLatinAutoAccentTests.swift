// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import XCTest
@testable import VieLotusCore

final class DesktopLatinAutoAccentTests: XCTestCase {
    func testBundledLexiconLoadsAllSevenLatinLanguages() {
        let lexicon = DesktopLatinAutoAccentLexicon.shared
        for lang in DesktopLatinLanguage.allCases {
            XCTAssertGreaterThan(
                lexicon.entryCount(for: lang),
                0,
                "Expected bundled global-latin-autocorrect.txt to contain entries for \(lang.rawValue)"
            )
        }
    }

    func testCoreWordBoundaryLookupsAcrossLanguages() {
        let lexicon = DesktopLatinAutoAccentLexicon.shared

        XCTAssertEqual(lexicon.lookupMatch(rawWord: "i", language: .english)?.replacement, "I")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "im", language: .english)?.replacement, "I'm")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "dont", language: .english)?.replacement, "don't")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "cant", language: .english)?.replacement, "can't")

        XCTAssertEqual(lexicon.lookupMatch(rawWord: "tambien", language: .spanish)?.replacement, "también")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "espana", language: .spanish)?.replacement, "España")

        XCTAssertEqual(lexicon.lookupMatch(rawWord: "nao", language: .portuguese)?.replacement, "não")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "acao", language: .portuguese)?.replacement, "ação")

        XCTAssertEqual(lexicon.lookupMatch(rawWord: "ete", language: .french)?.replacement, "été")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "francais", language: .french)?.replacement, "français")

        XCTAssertEqual(lexicon.lookupMatch(rawWord: "fuer", language: .german)?.replacement, "für")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "strasse", language: .german)?.replacement, "Straße")

        XCTAssertEqual(lexicon.lookupMatch(rawWord: "banyk", language: .indonesian)?.replacement, "banyak")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "perche", language: .italian)?.replacement, "perché")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "c'e", language: .italian)?.replacement, "c'è")
    }

    func testCasePreservationAndSafetyGuards() {
        let lexicon = DesktopLatinAutoAccentLexicon.shared

        // Capitalized & ALL-CAPS preservation
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "Tambien", language: .spanish)?.replacement, "También")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "TAMBIEN", language: .spanish)?.replacement, "TAMBIÉN")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "Dont", language: .english)?.replacement, "Don't")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "DONT", language: .english)?.replacement, "DON'T")

        // Short ALL-CAPS acronyms remain untouched
        XCTAssertNil(lexicon.lookupMatch(rawWord: "IM", language: .english))
        XCTAssertNil(lexicon.lookupMatch(rawWord: "ETE", language: .french))
        XCTAssertNil(lexicon.lookupMatch(rawWord: "NAO", language: .portuguese))

        // German ß protection in ALL-CAPS
        XCTAssertNil(lexicon.lookupMatch(rawWord: "STRASSE", language: .german))

        // CamelCase and numeric tokens remain untouched
        XCTAssertNil(lexicon.lookupMatch(rawWord: "myDont", language: .english))
        XCTAssertNil(lexicon.lookupMatch(rawWord: "ete2", language: .french))
    }

    func testFrenchAndItalianElisionPrefixes() {
        let lexicon = DesktopLatinAutoAccentLexicon.shared
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "l'ete", language: .french)?.replacement, "l'été")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "L'ete", language: .french)?.replacement, "L'été")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "l'attivita", language: .italian)?.replacement, "l'attività")
        XCTAssertEqual(lexicon.lookupMatch(rawWord: "dell'attivita", language: .italian)?.replacement, "dell'attività")
        XCTAssertNil(lexicon.lookupMatch(rawWord: "xyz'ete", language: .french))
    }

    func testExtendedTelexWConsonantToUHorn() {
        let session = InputSessionManager()
        session.setInputMethod(.telex)
        session.setExtendedTelexW(true)
        session.setSmartBilingualEnabled(false)

        func typeWord(_ keys: String) -> String {
            session.reset()
            for ch in keys {
                _ = session.handleCharacter(ch)
            }
            return session.composingWord
        }

        XCTAssertEqual(typeWord("tw"), "tư")
        XCTAssertEqual(typeWord("trwongf"), "trường")
        XCTAssertEqual(typeWord("ddwocj"), "được")
        XCTAssertEqual(typeWord("ddwjoc"), "được")
        XCTAssertEqual(typeWord("tww"), "tw")
    }
}
