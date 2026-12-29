import XCTest
@testable import VieLotusCore

final class SmartBilingualDetectorTests: XCTestCase {
    func testCoreVietnameseWords() {
        // "gì" should not be restored to "gif"
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "gif", rendered: "gì"))
        // "đó" should not be restored to "ddos"
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddos", rendered: "đó"))
        // "có" should not be restored to "cos"
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "cos", rendered: "có"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "coong", context: "cồn", rendered: "công"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "coong", context: "cồn công", rendered: "công"))
        // "coong" ("công") is not a valid English word and must stay Vietnamese even after English context,
        // whereas a real English collision word like "room" ("rôm") restores in English context.
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "coong", context: "the latest deployment", rendered: "công"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "room", context: "the latest deployment", rendered: "rôm"))
    }

    func testCoongCommitsAsVietnameseAfterVietnameseContext() {
        let session = InputSessionManager()
        session.appendContext("cồn")
        for character in "coong" { _ = session.handleCharacter(character) }
        XCTAssertEqual(session.currentOutput(), "công")

        guard case let .commit(_, committed, isOverride) = session.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected công to commit")
        }
        XCTAssertFalse(isOverride)
        XCTAssertEqual(committed, "công")
    }

    func testAmbiguousTelexEndingPrefersVietnameseWithoutEnglishContext() {
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "toots", rendered: "tốt"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "toots", context: "được và được", rendered: "tốt"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "toots", context: "I like listening to music", rendered: "tốt"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "This", context: "he is", rendered: "Thí"))
    }

    func testTelexToneBeforeFinalConsonantKeepsPlausibleVietnameseWithoutEnglishContext() {
        for (raw, rendered) in [("tuyeern", "tuyển"), ("toost", "tốt")] {
            XCTAssertFalse(
                SmartBilingualDetector.isEnglishWord(raw: raw, context: "biến thể", rendered: rendered),
                "A valid Vietnamese syllable should not be restored to \(raw)"
            )
        }

        // "tuyeern" ("tuyển") is an unambiguous Vietnamese Telex word and must not revert to raw ASCII even in English context,
        // whereas a genuine English word like "cheers" ("chế") restores in English context.
        XCTAssertFalse(
            SmartBilingualDetector.isEnglishWord(raw: "tuyeern", context: "I saw this in the latest deployment", rendered: "tuyển")
        )
        XCTAssertTrue(
            SmartBilingualDetector.isEnglishWord(raw: "cheers", context: "I saw this in the latest deployment", rendered: "chế")
        )
    }

    func testMangledEnglishWithImpossibleVietnameseSyllableShape() {
        let examples = [
            ("superadmin", "supeadmỉn"),
            ("super", "sủpe"),
            ("clever", "clẻve"),
            ("detector", "detẻcto"),
            ("tractor", "trảcto"),
            ("center", "cẻnte"),
            ("advantages", "advantáge")
        ]

        for (raw, rendered) in examples {
            XCTAssertTrue(
                SmartBilingualDetector.isEnglishWord(raw: raw, rendered: rendered),
                "Expected \(raw) to be restored from \(rendered)"
            )
        }
    }

    func testMangledEnglishWordsRestoreOnCommitButKeepValidVietnamese() {
        // With the non-plausible tone rejection fix, words where tone would produce
        // non-plausible Vietnamese now stay as raw ASCII directly (no mangling).
        // SmartBilingual override is no longer needed for these words.
        let noLongerMangledExamples = [
            "superadmin", "super", "clever", "detector", "tractor", "center", "advantages"
        ]

        for raw in noLongerMangledExamples {
            let session = InputSessionManager()
            for character in raw {
                _ = session.handleCharacter(character)
            }
            // Engine now produces raw ASCII output directly (non-plausible tone rejected)
            XCTAssertEqual(session.currentOutput(), raw,
                           "\(raw) should stay as raw ASCII (non-plausible tone rejected)")
            guard case let .commit(_, committed, _) = session.commitWord(smartBilingualEnabled: true) else {
                return XCTFail("Expected \(raw) to commit")
            }
            XCTAssertEqual(committed, raw)
        }

        let vietnameseSession = InputSessionManager()
        for character in "toots" {
            _ = vietnameseSession.handleCharacter(character)
        }
        guard case let .commit(_, vietnamese, isOverride) = vietnameseSession.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected tốt to commit")
        }
        XCTAssertFalse(isOverride)
        XCTAssertEqual(vietnamese, "tốt")
    }

    func testTuyenCommitsVietnameseWhenToneKeyPrecedesCoda() {
        let session = InputSessionManager()
        for character in "tuyeern" { _ = session.handleCharacter(character) }
        XCTAssertEqual(session.currentOutput(), "tuyển")

        guard case let .commit(_, committed, isOverride) = session.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected tuyển to commit")
        }
        XCTAssertFalse(isOverride)
        XCTAssertEqual(committed, "tuyển")
    }

    func testChuongFreeToneWFormsSurviveSpaceCommit() {
        for raw in ["chuongw", "chuowng"] {
            let session = InputSessionManager()
            for character in raw {
                _ = session.handleCharacter(character)
            }
            guard case let .commit(_, committed, isOverride) = session.commitWord(smartBilingualEnabled: true) else {
                return XCTFail("Expected \(raw) to commit")
            }
            XCTAssertFalse(isOverride, raw)
            XCTAssertEqual(committed, "chương", raw)
        }
    }

    func testTelexxRemainsEnglishAfterSpaceCommit() {
        let session = InputSessionManager()
        for character in "telexx" {
            _ = session.handleCharacter(character)
        }
        guard case let .commit(_, committed, _) = session.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected telexx to commit")
        }
        XCTAssertEqual(committed, "telexx")
    }

    func testWebPrefixCommitsExactlyThreeWs() {
        let session = InputSessionManager()
        for character in "www" {
            _ = session.handleCharacter(character)
        }
        XCTAssertEqual(session.currentOutput(), "www")
        guard case let .commit(_, committed, isOverride) = session.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected www to commit")
        }
        XCTAssertFalse(isOverride)
        XCTAssertEqual(committed, "www")
    }

    func testDoubleWTypesSingleLiteralWAndSurvivesSpace() {
        // 1. Default Simple Telex: 'w' -> 'w', 'ww' -> 'ww'
        let simpleSession = InputSessionManager()
        for character in "ww" {
            _ = simpleSession.handleCharacter(character)
        }
        XCTAssertEqual(simpleSession.currentOutput(), "ww")
        guard case let .commit(_, simpleCommitted, simpleIsOverride) = simpleSession.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected literal ww to commit")
        }
        XCTAssertFalse(simpleIsOverride)
        XCTAssertEqual(simpleCommitted, "ww")

        // 2. Classic Telex (simpleTelex = false): 'w' -> 'ư', 'ww' -> 'w'
        let classicSession = InputSessionManager()
        classicSession.setSimpleTelex(false)
        for character in "ww" {
            _ = classicSession.handleCharacter(character)
        }
        XCTAssertEqual(classicSession.currentOutput(), "w")
        guard case let .commit(_, committed, isOverride) = classicSession.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected literal w to commit")
        }
        XCTAssertFalse(isOverride)
        XCTAssertEqual(committed, "w")
    }

    func testUserEnglishFormsAndRepeatedKeyEscapesCommitCanonicalWord() {
        for (raw, expected) in [("user", "user"), ("users", "users"), ("usserr", "user"), ("usserrss", "users")] {
            let session = InputSessionManager()
            for character in raw {
                _ = session.handleCharacter(character)
            }
            guard case let .commit(_, committed, _) = session.commitWord(smartBilingualEnabled: true) else {
                return XCTFail("Expected \(raw) to commit")
            }
            XCTAssertEqual(committed, expected, raw)
        }
    }
    
    func testStructuralHeuristics() {
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "MAX_SIZE"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "/usr/local/bin"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "senprints.com"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "config.json"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "localhost:8080"))
    }

    func testWordsStartingWithDdAreNotFalselyRestoredToEnglish() {
        // Vietnamese words or incomplete syllables starting with "dd" must keep their transformed shape
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddacw", rendered: "đăc"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddac", rendered: "đac"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddacwj", rendered: "đặc"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddi", rendered: "đi"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddung", rendered: "đung"))

        // Pure consonant abbreviations like DDR (đr) with no vowels should restore to DDR
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "ddr", rendered: "đr"))
    }

    func testStrokeDConsonantAbbreviationsArePreservedInlineAndOnSpace() {
        let cases: [(raw: String, expected: String)] = [
            ("DDH", "ĐH"),
            ("DDT", "ĐT"),
            ("DDW", "ĐW"),
            ("DDQ", "ĐQ"),
            ("ddh", "đh"),
            ("ddt", "đt"),
            ("ddw", "đw"),
            ("ddq", "đq"),
            ("DDC", "ĐC"),
            ("ddc", "đc"),
            ("DDB", "ĐB"),
            ("DDK", "ĐK"),
            ("DDL", "ĐL"),
            ("DDM", "ĐM"),
            ("DDN", "ĐN"),
            ("DDP", "ĐP"),
            ("DDS", "ĐS"),
            ("DDV", "ĐV"),
            ("DDX", "ĐX"),
            ("DDG", "ĐG"),
            ("DDR", "ĐR"),
            ("SDDT", "SĐT"),
            ("sddt", "sđt"),
            ("BDDS", "BĐS"),
            ("bdds", "bđs"),
            ("HDD", "HĐ"),
            ("QDD", "QĐ"),
            ("HDDND", "HĐND"),
            ("DDHQG", "ĐHQG")
        ]

        let previousProvider = SmartBilingualDetector.spellCheckerProvider
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        defer {
            SmartBilingualDetector.spellCheckerProvider = previousProvider
            SmartBilingualDetector.resetCache()
        }

        for (raw, expected) in cases {
            XCTAssertFalse(
                SmartBilingualDetector.isInlineEnglishWord(raw: raw, rendered: expected),
                "Inline bilingual should not revert \(raw) (\(expected))"
            )
            XCTAssertFalse(
                SmartBilingualDetector.isEnglishWord(raw: raw, rendered: expected),
                "Commit bilingual should not revert \(raw) (\(expected))"
            )

            let session = InputSessionManager()
            session.smartBilingualEnabled = true
            session.inlineBilingualEnabled = true
            for ch in raw {
                _ = session.handleCharacter(ch)
            }
            XCTAssertEqual(session.composingWord, expected, "Composing \(raw) should produce \(expected)")
            XCTAssertFalse(
                session.shouldSelectRawEnglishOnCommit(rawWord: session.rawWord, rendered: session.composingWord),
                "Pressing Space after \(raw) (\(expected)) must not revert to raw \(raw)"
            )
        }
    }

    func testGenZTeenCodePreservation() {
        // Teen code words in Gen-Z mode should not be treated as English words (keep rendered teen code)
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "thix", rendered: "thix", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "bik", rendered: "bik", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "mun", rendered: "mún", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "fai", rendered: "fải", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddc", rendered: "đc", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ko", rendered: "ko", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "ddug", rendered: "đug", genZMode: true))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "tieg", rendered: "tiếg", genZMode: true))
    }

    func testGenZEnglishWordsWithDiacriticsAreRestored() {
        let previousProvider = SmartBilingualDetector.spellCheckerProvider
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        defer {
            SmartBilingualDetector.spellCheckerProvider = previousProvider
            SmartBilingualDetector.resetCache()
        }
        // Critical regression test: In Gen-Z mode, English words that received diacritics
        // MUST still be detected as English and restored to raw keystrokes!
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "more", rendered: "mỏ", genZMode: true), "more must be restored in Gen-Z mode")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "users", rendered: "usẻ", genZMode: true), "users must be restored in Gen-Z mode")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "does", rendered: "doé", genZMode: true), "does must be restored in Gen-Z mode")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "life", rendered: "lìe", genZMode: true), "life must be restored in Gen-Z mode")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "care", rendered: "caẻ", genZMode: true), "care must be restored in Gen-Z mode")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "database", rendered: "databáe", genZMode: true), "database must be restored in Gen-Z mode")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "release", rendered: "releáe", genZMode: true), "release must be restored in Gen-Z mode")
    }

    func testCacheEvictionUnderPressure() {
        // Reset cache to a clean baseline
        SmartBilingualDetector.resetCache()
        let previousLimit = SmartBilingualDetector.maxCacheEntries
        defer {
            SmartBilingualDetector.maxCacheEntries = previousLimit
            SmartBilingualDetector.resetCache()
        }

        // Temporarily lower cache limit to 20 for deterministic fast test
        SmartBilingualDetector.maxCacheEntries = 20

        // Insert 25 unique test keys through dictionary check
        for i in 0..<25 {
            let word = "testword\(i)"
            _ = SmartBilingualDetector.isEnglishWord(raw: word)
        }

        // Verify cache capacity stayed under or at limit
        XCTAssertLessThanOrEqual(SmartBilingualDetector.cacheCount, 20)
        XCTAssertGreaterThan(SmartBilingualDetector.cacheCount, 0)

        // Verify earliest inserted keys (e.g. testword0) were evicted
        SmartBilingualDetector.lockForTesting {
            XCTAssertNil(SmartBilingualDetector.spellCheckCache["testword0"])
            // Verify newer keys exist
            XCTAssertNotNil(SmartBilingualDetector.spellCheckCache["testword24"])
        }
    }

    func testDirectLexiconCompoundSplitsRespectCacheLimitAndPurgeClearsAllCaches() {
        SmartBilingualDetector.resetCache()
        let previousLimit = SmartBilingualDetector.maxCacheEntries
        defer {
            SmartBilingualDetector.maxCacheEntries = previousLimit
            SmartBilingualDetector.resetCache()
        }

        // Exercise isKnownEnglishWord -> isInflectedOrCompoundDoubleConsonantEnglishWord -> isDirectEnglishLexiconWord
        // with a tight cap so compound splits must never bypass maxCacheEntries or leak out of cacheKeys.
        SmartBilingualDetector.maxCacheEntries = 16
        for i in 0..<24 {
            let token = "zzbb\(String(repeating: "a", count: (i % 4) + 1))xx\(Character(UnicodeScalar(97 + (i % 26))!))ing"
            _ = SmartBilingualDetector.isKnownEnglishWord(token)
        }
        XCTAssertLessThanOrEqual(SmartBilingualDetector.cacheCount, 16)
        SmartBilingualDetector.lockForTesting {
            XCTAssertEqual(SmartBilingualDetector.spellCheckCache.count, SmartBilingualDetector.cacheKeys.count)
        }

        // Verify configureCacheLimit clamps minimum to 64 and evicts overflow cleanly
        SmartBilingualDetector.maxCacheEntries = 128
        for i in 0..<100 {
            _ = SmartBilingualDetector.isEnglishWord(raw: "limitprobe\(i)")
        }
        SmartBilingualDetector.configureCacheLimit(64)
        XCTAssertLessThanOrEqual(SmartBilingualDetector.cacheCount, 64)
        SmartBilingualDetector.configureCacheLimit(10)
        XCTAssertEqual(SmartBilingualDetector.maxCacheEntries, 64)

        // Verify low-memory purge drains spell-check and context caches completely
        _ = SmartBilingualDetector.isEnglishWord(raw: "test", context: "please check the server status")
        SmartBilingualDetector.purgeMemoryForLowMemoryWarning()
        XCTAssertEqual(SmartBilingualDetector.cacheCount, 0)
        SmartBilingualDetector.lockForTesting {
            XCTAssertTrue(SmartBilingualDetector.cacheKeys.isEmpty)
            XCTAssertTrue(SmartBilingualDetector.contextConfidenceCache.isEmpty)
        }
    }

    func testEnglishDiacriticCollisionWordsRestoredWithoutContext() {
        let testWords = [
            ("test", "tét"),
            ("toast", "toát"),
            ("turn", "tủn"),
            ("cost", "cót"),
            ("best", "bét"),
            ("list", "lít"),
            ("host", "hót"),
            ("fast", "fát"),
            ("last", "lát")
        ]
        for (raw, rendered) in testWords {
            XCTAssertTrue(
                SmartBilingualDetector.isEnglishWord(raw: raw, context: "", rendered: rendered),
                "English word '\(raw)' should be restored even without English context instead of remaining '\(rendered)'"
            )
        }
        // 'rest' -> 'rét' is a critical Vietnamese syllable path (`whitelist_safe = never`) that survives without context and restores with English context:
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "rest", context: "", rendered: "rét"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "rest", context: "the", rendered: "rét"))
    }

    func testEnglishOffInContextAndVietnameseTurnReduplicatives() {
        func drivePhrase(_ input: String, inlineBilingual: Bool) -> String {
            let session = InputSessionManager()
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = inlineBilingual
            var out = ""
            for ch in input {
                if ch == " " {
                    if session.isComposing {
                        let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
                        if case let .commit(bs, text, isOverride) = act, isOverride {
                            out.removeLast(min(bs, out.count))
                            out += text
                        }
                    }
                    out.append(" ")
                } else {
                    let act = session.handleCharacter(ch)
                    switch act {
                    case let .replace(bs, text):
                        out.removeLast(min(bs, out.count))
                        out += text
                    case let .commit(bs, text, isOverride):
                        if isOverride {
                            out.removeLast(min(bs, out.count))
                            out += text
                        } else {
                            out.append(ch)
                        }
                    case .passThrough:
                        out.append(ch)
                    case .consumed, .reset:
                        break
                    }
                }
            }
            return out
        }

        for inlineMode in [false, true] {
            XCTAssertEqual(drivePhrase("turn off ", inlineBilingual: inlineMode), "turn off ")
            XCTAssertEqual(drivePhrase("he is off ", inlineBilingual: inlineMode), "he is off ")
            XCTAssertEqual(drivePhrase("please turn off ", inlineBilingual: inlineMode), "please turn off ")
            XCTAssertEqual(drivePhrase("switch off ", inlineBilingual: inlineMode), "switch off ")
            XCTAssertEqual(drivePhrase("log off ", inlineBilingual: inlineMode), "log off ")
            XCTAssertEqual(drivePhrase("day off ", inlineBilingual: inlineMode), "day off ")
            // Commit-mode standalone 'off' keeps Telex double-f cancel_keep_composed ('of');
            // inline-bilingual mode already locks 'of' inline and appends 'f' -> 'off ' (matching C++ P0.7).
            XCTAssertEqual(drivePhrase("off ", inlineBilingual: inlineMode), inlineMode ? "off " : "of ")
            // Vietnamese tone-primitive context keeps 'of'
            XCTAssertEqual(drivePhrase("keeu off ", inlineBilingual: inlineMode), "kêu of ")
            // Vietnamese reduplicatives with 'turn' -> 'tủn'
            XCTAssertEqual(drivePhrase("lufn turn ", inlineBilingual: inlineMode), "lùn tủn ")
            XCTAssertEqual(drivePhrase("nhor turn ", inlineBilingual: inlineMode), "nhỏ tủn ")
        }
    }

    func testToneEscapeSequencesAreNotInlineRestored() {
        // Repeated tone keys used to cancel diacritics in Telex should NOT trigger inline English override
        XCTAssertFalse(SmartBilingualDetector.isInlineEnglishWord(raw: "orr", rendered: "or"))
        XCTAssertFalse(SmartBilingualDetector.isInlineEnglishWord(raw: "iff", rendered: "if"))
        XCTAssertFalse(SmartBilingualDetector.isInlineEnglishWord(raw: "ass", rendered: "as"))
        // Policy exception: "err" resolves to English "err" consistently across Swift & C++20
        XCTAssertTrue(SmartBilingualDetector.isInlineEnglishWord(raw: "err", rendered: "er"))

        // Genuine inline English words must continue to be restored inline
        XCTAssertTrue(SmartBilingualDetector.isInlineEnglishWord(raw: "post", rendered: "pót"))
        XCTAssertTrue(SmartBilingualDetector.isInlineEnglishWord(raw: "fast", rendered: "fát"))
        XCTAssertTrue(SmartBilingualDetector.isInlineEnglishWord(raw: "docker", rendered: "đockẻ"))
    }

    func testReversibleAmbiguityAndExplicitEscape() {
        // Rule B: Repeated tone keys explicitly escape Telex and commit the cancelled form
        let escapeCases = [
            ("carr", "car"),
            ("cass", "cas"),
            ("giff", "gif"),
            ("sexx", "sex"),
            ("tess", "tes"),
            ("coss", "cos")
        ]
        for (raw, expected) in escapeCases {
            let session = InputSessionManager()
            for char in raw { _ = session.handleCharacter(char) }
            guard case let .commit(_, committed, _) = session.commitWord(smartBilingualEnabled: true) else {
                XCTFail("Expected \(raw) to commit")
                continue
            }
            XCTAssertEqual(committed, expected, "Typing '\(raw)' should escape Telex and commit '\(expected)'")
        }

        // Rule A & Double Consonants: Genuine English words with double consonants preserve raw
        let englishDoubles = [
            ("class", "class"),
            ("pass", "pass"),
            ("boss", "boss"),
            ("less", "less"),
            ("card", "card"),
            ("case", "case"),
            ("test", "test")
        ]
        for (raw, expected) in englishDoubles {
            let session = InputSessionManager()
            for char in raw { _ = session.handleCharacter(char) }
            guard case let .commit(_, committed, _) = session.commitWord(smartBilingualEnabled: true) else {
                XCTFail("Expected \(raw) to commit")
                continue
            }
            XCTAssertEqual(committed, expected, "Typing '\(raw)' should commit '\(expected)'")
        }
    }

    func testSingleWordEnglishAnchorContextRestoresWord() {
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "post", context: "the", rendered: "pót"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "list", context: "this", rendered: "lít"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "user", context: "for", rendered: "usẻ"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "test", context: "a", rendered: "tét"))
    }

    func testVietnameseAnchorContextProtectsVietnamese() {
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "toots", context: "những", rendered: "tốt"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "lams", context: "đang", rendered: "lắm"))
    }

    func testCandidateResolverIntentScoring() {
        let arbiter = SyllableCandidateResolver.shared
        let vnIntent = SyllableIntent(onset: "v", nucleus: "iê", coda: "t", tone: .dot, isValidVietnamese: true)
        let vnScore = arbiter.calculateIntentScore(lowerRaw: "vieetj", intent: vnIntent, rendered: "việt")
        XCTAssertGreaterThan(vnScore, 30)

        let engIntent = SyllableIntent(onset: "b", nucleus: "o", coda: "s", tone: .acute, isValidVietnamese: false)
        let engScore = arbiter.calculateIntentScore(lowerRaw: "boss", intent: engIntent, rendered: "bó")
        XCTAssertLessThan(engScore, 0)
    }

    func testNeutralLoanwordsDoNotHijackFollowingVietnameseSyllable() {
        // Common loanwords borrowed in Vietnamese sentences ("gui email", "check email", "tai app", "ok wifi")
        // must NOT force the subsequent Vietnamese word ("bán" = bans, "còn" = conf, "có" = cos) into English.
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "bans", context: "gui email", rendered: "bán"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "conf", context: "check email", rendered: "còn"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "cos", context: "tai app", rendered: "có"))
        XCTAssertFalse(SmartBilingualDetector.isEnglishWord(raw: "toots", context: "ok wifi", rendered: "tốt"))

        // However, when the loanword is preceded by an English function word ("the email", "this app"),
        // the sentence is genuinely English and the next word restores to English.
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "was", context: "the email", rendered: "ứa"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "has", context: "this app", rendered: "há"))
    }

    func testEnglishContractionsOpenEnglishContextWithStraightAndCurlyApostrophes() {
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "been", context: "I've", rendered: "bên"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "been", context: "I\u{2019}ve", rendered: "bên"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "been", context: "haven't", rendered: "bên"))
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "more", context: "don't", rendered: "mỏ"))
    }

    func testDoubleVowelEnglishCollisionWordsSupportTripleAndPostCodaEscape() {
        let escapeCases: [(raw: String, expected: String)] = [
            // Triple-vowel Telex escape (eee -> ee, ooo -> oo)
            ("seeen", "seen"),
            ("teeen", "teen"),
            ("keeen", "keen"),
            ("queeen", "queen"),
            ("beeen", "been"),
            ("peee", "pee"),
            ("reeef", "reef"),
            ("seee", "see"),
            ("beee", "bee"),
            ("treee", "tree"),
            ("greeen", "green"),
            ("rooom", "room"),
            ("tooo", "too"),
            ("mooon", "moon"),
            ("nooon", "noon"),
            ("booom", "boom"),
            ("rooof", "roof"),
            ("rooots", "roots"),
            // Post-coda / post-tone escape (sên + e -> seen, rề + e/f -> reef)
            ("seene", "seen"),
            ("teene", "teen"),
            ("keene", "keen"),
            ("queene", "queen"),
            ("beene", "been"),
            ("reefe", "reef"),
            ("reeff", "reef"),
            ("roomo", "room"),
            ("moono", "moon"),
            ("noono", "noon"),
            ("boomo", "boom"),
            ("roofo", "roof"),
            ("rooff", "roof")
        ]

        for profile in GrammarProfile.allCases {
            for inlineBilingual in [false, true] {
                for (raw, expected) in escapeCases {
                    let session = InputSessionManager()
                    session.setGrammarProfile(profile)
                    session.inlineBilingualEnabled = inlineBilingual
                    for ch in raw {
                        _ = session.handleCharacter(ch)
                    }
                    XCTAssertEqual(
                        session.currentOutput(),
                        expected,
                        "Inline output for '\(raw)' with profile=\(profile) inlineBilingual=\(inlineBilingual) should be '\(expected)'"
                    )
                    guard case let .commit(_, committed, isOverride) = session.commitWord(smartBilingualEnabled: true) else {
                        XCTFail("Expected '\(raw)' to commit")
                        continue
                    }
                    XCTAssertFalse(isOverride, "Commit for '\(raw)' must not override '\(expected)' back to '\(raw)'")
                    XCTAssertEqual(
                        committed,
                        expected,
                        "Committed output for '\(raw)' with profile=\(profile) inlineBilingual=\(inlineBilingual) should be '\(expected)'"
                    )
                }
            }
        }
    }

    func testPostCommitBackspaceAndVowelUndoResurrectsDoubleVowelEnglish() {
        for (raw, vnWord, undoChar, expected) in [
            ("see", "sê", Character("e"), "see"),
            ("bee", "bê", Character("e"), "bee"),
            ("pee", "pê", Character("e"), "pee"),
            ("too", "tô", Character("o"), "too")
        ] {
            let session = InputSessionManager()
            for ch in raw { _ = session.handleCharacter(ch) }
            guard case let .commit(_, committed, _) = session.commitWord(smartBilingualEnabled: true) else {
                XCTFail("Expected \(raw) to commit")
                continue
            }
            XCTAssertEqual(committed, vnWord)
            // First backspace deletes trailing Space and arms post-commit editing (editCaretBack = 0)
            _ = session.handleBackspace()
            // Typing the vowel again undoes the circumflex (sê + e -> see)
            _ = session.handleCharacter(undoChar)
            XCTAssertEqual(session.currentOutput(), expected)
            guard case let .commit(_, finalCommitted, isOverride) = session.commitWord(smartBilingualEnabled: true) else {
                XCTFail("Expected \(expected) to commit")
                continue
            }
            XCTAssertFalse(isOverride)
            XCTAssertEqual(finalCommitted, expected)
        }
    }

    func testMixedVietnameseAndEnglishSentenceContextRestoresDoubleVowelEnglishWords() {
        let session = InputSessionManager()
        // Type Vietnamese words with diacritics first, then switch to English mid-sentence
        for word in ["gõ", "sên", "là", "Việt", "còn", "I", "have"] {
            session.appendContext(word)
        }
        for ch in "seen" { _ = session.handleCharacter(ch) }
        guard case let .commit(_, committedSeen, isOverrideSeen) = session.commitWord(smartBilingualEnabled: true) else {
            return XCTFail("Expected seen to commit")
        }
        XCTAssertTrue(isOverrideSeen)
        XCTAssertEqual(committedSeen, "seen")

        for (context, raw) in [
            ("tôi thấy the", "teen"),
            ("cô ấy rất is", "keen"),
            ("nữ hoàng là the", "queen"),
            ("tôi đã I've", "been"),
            ("đi vệ sinh I need to", "pee"),
            ("rạn san hô the", "reef"),
            ("nhìn kìa I can", "see"),
            ("con ong là a", "bee")
        ] {
            XCTAssertTrue(
                SmartBilingualDetector.isEnglishWord(raw: raw, context: context, rendered: "sên"),
                "Expected '\(raw)' after mixed Vietnamese+English context '\(context)' to restore as English"
            )
        }
    }

    func testNarrowSlashCommandsAndVietnameseSlashCompounds() {
        let cases: [(input: String, expected: String)] = [
            ("/aws", "/aws"),
            ("/os", "/os"),
            ("/var", "/var"),
            ("/clear", "/clear"),
            ("/compact", "/compact"),
            ("/model", "/model"),
            ("--help", "--help"),
            ("anh/chij", "anh/chị"),
            ("nam/nuwx", "nam/nữ"),
            ("coj/las", "cọ/lá"),
            ("las/coj", "lá/cọ"),
            ("100W", "100W"),
            ("100w", "100w"),
            ("50W", "50W"),
            ("4K60W", "4K60W"),
            ("20W-50", "20W-50")
        ]

        for (input, expected) in cases {
            let session = InputSessionManager()
            var screen = ""
            for ch in input {
                if session.isWordBoundary(ch) {
                    let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: ch)
                    if case let .commit(bs, txt, isOverride) = act, isOverride {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    }
                    screen.append(ch)
                } else {
                    let act = session.handleCharacter(ch)
                    if case let .replace(bs, txt) = act {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    } else if case .passThrough = act {
                        screen.append(ch)
                    }
                }
            }
            if session.isComposing {
                let act = session.commitWord(smartBilingualEnabled: true)
                if case let .commit(bs, txt, isOverride) = act, isOverride {
                    if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                    screen += txt
                }
            }
            XCTAssertEqual(screen, expected, "Input '\(input)' expected '\(expected)', got '\(screen)'")
        }
    }

    func testStandaloneVietnameseRhymesComposeAndCommitWithoutRevertingToRaw() {
        let standardTelexRhymes: [(raw: String, expected: String)] = [
            ("uoois", "uối"),
            ("uooif", "uồi"),
            ("uooir", "uổi"),
            ("uooix", "uỗi"),
            ("uooij", "uội"),
            ("onj", "ọn"),
            ("ieengs", "iếng"),
            ("ieets", "iết"),
            ("uowngs", "ướng"),
            ("uoocs", "uốc"),
            ("uyeens", "uyến"),
            ("uyeets", "uyết"),
            ("oangs", "oáng"),
            ("uawng", "uăng")
        ]

        let flexOrderRhymes: [(raw: String, expected: String)] = [
            ("ojn", "ọn"),
            ("ojp", "ọp"),
            ("uoios", "uối"),
            ("uosio", "uối"),
            ("uangw", "uăng")
        ]

        func runWord(_ raw: String, profile: GrammarProfile, inlineBilingual: Bool) -> String {
            let session = InputSessionManager()
            session.setGrammarProfile(profile)
            session.inlineBilingualEnabled = inlineBilingual
            var screen = ""
            for ch in raw {
                let act = session.handleCharacter(ch)
                if case let .replace(bs, txt) = act {
                    if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                    screen += txt
                } else if case .passThrough = act {
                    screen.append(ch)
                }
            }
            if session.isComposing {
                let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
                if case let .commit(bs, txt, isOverride) = act, isOverride {
                    if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                    screen += txt
                }
            }
            return screen
        }

        for inlineBilingual in [false, true] {
            for profile in [GrammarProfile.senFlex, GrammarProfile.classic] {
                for (raw, expected) in standardTelexRhymes {
                    let actual = runWord(raw, profile: profile, inlineBilingual: inlineBilingual)
                    XCTAssertEqual(
                        actual,
                        expected,
                        "Standalone rhyme '\(raw)' (\(profile), inline=\(inlineBilingual)) expected '\(expected)', got '\(actual)'"
                    )
                }
            }

            for (raw, expected) in flexOrderRhymes {
                let actual = runWord(raw, profile: .senFlex, inlineBilingual: inlineBilingual)
                XCTAssertEqual(
                    actual,
                    expected,
                    "Flex standalone rhyme '\(raw)' (.senFlex, inline=\(inlineBilingual)) expected '\(expected)', got '\(actual)'"
                )
            }
        }

        // Non-regression: vowel-initial English words & tech acronyms must continue restoring to raw ASCII
        let protectedEnglishTokens = [
            "isp", "ips", "aus", "airfare", "ons", "isa", "url", "urls",
            "uses", "user", "ours", "ios", "aes", "art", "erp", "war", "wax"
        ]
        for token in protectedEnglishTokens {
            let actual = runWord(token, profile: .senFlex, inlineBilingual: false)
            XCTAssertEqual(
                actual,
                token,
                "Expected vowel-initial English/tech token '\(token)' to restore to raw ASCII, got '\(actual)'"
            )
        }

        // 'oops' is a single-path collision with Vietnamese 'ốp': preserves 'ốp' without context, restores 'oops' in English context
        XCTAssertEqual(runWord("oops", profile: .senFlex, inlineBilingual: false), "ốp")
        XCTAssertTrue(SmartBilingualDetector.isEnglishWord(raw: "oops", context: "I said", rendered: "ốp"))
    }

    func testAllCapsAcronymsPreserveSurroundingLanguageMomentumBilateral() {
        let previousProvider = SmartBilingualDetector.spellCheckerProvider
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        defer {
            SmartBilingualDetector.spellCheckerProvider = previousProvider
        }

        // 1. Vietnamese clauses with `.vietnamese` momentum keep `.vietnamese` after ALL-CAPS acronyms
        for vnCtx in ["team bên US", "đang ở VN", "học IT", "ngành IT", "gọi API", "làm BE", "phòng HR", "đang xem TV", "gửi CV"] {
            let state = BilingualIntentArbiter.evaluateSentenceLanguageState(vnCtx)
            XCTAssertEqual(state.momentum, .vietnamese, "Expected Vietnamese momentum for '\(vnCtx)', got \(state.momentum)")
            let arbTheme = BilingualIntentArbiter.arbitrate(raw: "theme", rendered: "thêm", context: vnCtx)
            XCTAssertEqual(arbTheme.primaryCandidate.text, "thêm", "Arbiter must preserve 'thêm' after '\(vnCtx)'")
            let arbSex = BilingualIntentArbiter.arbitrate(raw: "sex", rendered: "sẽ", context: vnCtx)
            XCTAssertEqual(arbSex.primaryCandidate.text, "sẽ", "Arbiter must preserve 'sẽ' after '\(vnCtx)'")
        }

        // Untoned ASCII Vietnamese clauses (`xem` -> `.neutral`) stay `.neutral` (never flip to `.english`) after ALL-CAPS acronyms
        for neutralVnCtx in ["xem TV", "lam BE"] {
            let state = BilingualIntentArbiter.evaluateSentenceLanguageState(neutralVnCtx)
            XCTAssertEqual(state.momentum, .neutral, "Expected neutral (non-English) momentum for '\(neutralVnCtx)', got \(state.momentum)")
            XCTAssertEqual(BilingualIntentArbiter.arbitrate(raw: "theme", rendered: "thêm", context: neutralVnCtx).primaryCandidate.text, "thêm")
            XCTAssertEqual(BilingualIntentArbiter.arbitrate(raw: "sex", rendered: "sẽ", context: neutralVnCtx).primaryCandidate.text, "sẽ")
        }

        // 2. English clauses with embedded ALL-CAPS acronyms (and Caps-Lock English prose) keep `.english` momentum
        for enCtx in ["living in the US", "the new API", "working in IT", "I will check API", "THIS IS THE", "IT IS"] {
            let state = BilingualIntentArbiter.evaluateSentenceLanguageState(enCtx)
            XCTAssertEqual(state.momentum, .english, "Expected English momentum for '\(enCtx)', got \(state.momentum)")
            let arbRest = BilingualIntentArbiter.arbitrate(raw: "rest", rendered: "rét", context: enCtx)
            XCTAssertEqual(arbRest.primaryCandidate.text, "rest", "Arbiter must prefer 'rest' after '\(enCtx)'")
        }
        XCTAssertEqual(BilingualIntentArbiter.arbitrate(raw: "rest", rendered: "rét", context: "I am").primaryCandidate.text, "rest")

        // 3. End-to-end typing across macOS (commit + inline) and iOS (`UIKitInputSessionAdapter`)
        func driveMac(_ input: String, inlineBilingual: Bool) -> String {
            let session = InputSessionManager()
            session.clearContext()
            session.macroEnabled = false
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = inlineBilingual
            var screen = ""
            for ch in input {
                if session.isWordBoundary(ch) {
                    let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: ch)
                    if case let .commit(bs, txt, true) = act {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    }
                    screen.append(ch)
                } else {
                    let act = session.handleCharacter(ch)
                    if case let .replace(bs, txt) = act {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    } else if case .passThrough = act {
                        screen.append(ch)
                    }
                }
            }
            return screen
        }


        let bilateralPhrases: [(raw: String, expected: String)] = [
            ("hocj IT sex ", "học IT sẽ "),
            ("hocj IT theem ", "học IT thêm "),
            ("hocj IT theme ", "học IT theme "),
            ("nganhf IT been ", "ngành IT bên "),
            ("nganhf IT moon ", "ngành IT môn "),
            ("ddang lamf BE sex ", "đang làm BE sẽ "),
            ("ddang lamf BE theem ", "đang làm BE thêm "),
            ("ddang lamf BE theme ", "đang làm BE theme "),
            ("team been USS ddang ", "team bên US đang "),
            ("team been USS sex ", "team bên US sẽ "),
            ("goij API xong ", "gọi API xong "),
            ("goij API sex ", "gọi API sẽ "),
            ("goij API theem ", "gọi API thêm "),
            ("goij API theme ", "gọi API theme "),
            // Symmetric English controls (P0.7 Section 1: `US` resolves directly as English in English context)
            ("living in the US is ", "living in the US is "),
            ("the new API rest ", "the new API rest "),
            ("working in IT theme ", "working in IT theme "),
            ("I will rest ", "I will rest "),
            ("It is rest ", "It is rest ")
        ]

        for (raw, expected) in bilateralPhrases {
            XCTAssertEqual(driveMac(raw, inlineBilingual: false), expected, "macOS commit failed for \(raw.debugDescription)")
            XCTAssertEqual(driveMac(raw, inlineBilingual: true), expected, "macOS inline failed for \(raw.debugDescription)")
        }
    }

    private func driveMacSentence(_ input: String, inlineBilingual: Bool, genZMode: Bool = false) -> String {
        let session = InputSessionManager()
        session.clearContext()
        session.macroEnabled = false
        session.setGrammarProfile(.senFlex)
        session.setGenZMode(genZMode)
        session.inlineBilingualEnabled = inlineBilingual
        var screen = ""
        for ch in input {
            if session.isWordBoundary(ch) {
                let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: ch)
                if case let .commit(bs, txt, true) = act {
                    if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                    screen += txt
                }
                screen.append(ch)
            } else {
                switch session.handleCharacter(ch) {
                case let .replace(bs, txt):
                    if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                    screen += txt
                case .passThrough:
                    screen.append(ch)
                case let .commit(bs, txt, _):
                    if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                    screen += txt
                case .consumed, .reset:
                    break
                }
            }
        }
        return screen
    }

    func testGenZDefaultOffAndZjHardeningContract() {

        // Default off: z-/j- stay English both inline and on commit
        for word in ["zist ", "jist ", "zest ", "zero ", "fast ", "west "] {
            XCTAssertEqual(driveMacSentence(word, inlineBilingual: true, genZMode: false), word)
            XCTAssertEqual(driveMacSentence(word, inlineBilingual: false, genZMode: false), word)
        }

        // Opt-in genZMode = true: z-/j- words ending in -st and known z- English words still stay English,
        // and confident English context keeps them English; valid teen-code remains working.
        for word in ["zist ", "jist ", "zest ", "zero ", "zip ", "zone ", "the zist ", "the jist "] {
            XCTAssertEqual(driveMacSentence(word, inlineBilingual: true, genZMode: true), word, "inline genZ=true for \(word)")
            XCTAssertEqual(driveMacSentence(word, inlineBilingual: false, genZMode: true), word, "commit genZ=true for \(word)")
        }
        XCTAssertEqual(driveMacSentence("zaayj ", inlineBilingual: false, genZMode: true), "zậy ")
        XCTAssertEqual(driveMacSentence("dzoo ", inlineBilingual: false, genZMode: true), "dzô ")
        XCTAssertEqual(driveMacSentence("zui ", inlineBilingual: false, genZMode: true), "zui ")
    }

    func testWuInitialStaysEnglishWhileDdwjuocProducesDuoc() {
        for inline in [false, true] {
            XCTAssertEqual(driveMacSentence("wu ", inlineBilingual: inline), "wu ")
            XCTAssertEqual(driveMacSentence("wus ", inlineBilingual: inline), "wus ")
            XCTAssertEqual(driveMacSentence("the wus ", inlineBilingual: inline), "the wus ")
            XCTAssertEqual(driveMacSentence("wuz ", inlineBilingual: inline), "wuz ")
            XCTAssertEqual(driveMacSentence("ddwjuoc ", inlineBilingual: inline), "được ")
            XCTAssertEqual(driveMacSentence("cwuus ", inlineBilingual: inline), "cứu ")
            XCTAssertEqual(driveMacSentence("uuw ", inlineBilingual: inline), "ưu ")
            XCTAssertEqual(driveMacSentence("uwu ", inlineBilingual: inline), "ưu ")
        }
        XCTAssertFalse(VietnameseSyllableDictionary.shared.isValidSyllable("ứu"))
    }

    func testIstOstUstBilingualAndAllCapsArbitration() {
        let cases: [(raw: String, expected: String)] = [
            // Standalone most & pist -> English; VN still reachable via s-at-end & compound heads
            ("most ", "most "),
            ("Most ", "Most "),
            ("MOST ", "MOST "),
            ("pist ", "pist "),
            ("PIST ", "PIST "),
            ("mots ", "mót "),
            ("pits ", "pít "),
            ("ddi most ", "đi mót "),
            ("DDI MOST ", "ĐI MÓT "),
            // Standalone lowercase attested VN syllables survive
            ("hist ", "hít "),
            ("mist ", "mít "),
            ("kist ", "kít "),
            ("tist ", "tít "),
            ("rist ", "rít "),
            ("nist ", "nít "),
            ("bist ", "bít "),
            ("vist ", "vít "),
            ("dist ", "dít "),
            ("rust ", "rút "),
            ("tust ", "tút "),
            ("must ", "mút "),
            ("dust ", "dút "),
            // English context preserves English
            ("the hist ", "the hist "),
            ("the mist ", "the mist "),
            ("the kist ", "the kist "),
            ("the tist ", "the tist "),
            ("the pist ", "the pist "),
            ("the rist ", "the rist "),
            ("the nist ", "the nist "),
            ("the bist ", "the bist "),
            ("the vist ", "the vist "),
            ("the dist ", "the dist "),
            ("the rust ", "the rust "),
            ("the tust ", "the tust "),
            ("the must ", "the must "),
            ("the dust ", "the dust "),
            ("tooi ddocj the hist ", "tôi đọc the hist "),
            ("tooi dungf the rust ", "tôi dùng the rust "),
            ("tooi dungf the nist ", "tôi dùng the nist "),
            // ALL-CAPS standalone -> English outside ALL-CAPS VN prose
            ("NIST ", "NIST "),
            ("BIST ", "BIST "),
            ("VIST ", "VIST "),
            ("TIST ", "TIST "),
            ("RIST ", "RIST "),
            ("ZIST ", "ZIST "),
            ("JIST ", "JIST "),
            ("DIST ", "DIST "),
            ("HIST ", "HIST "),
            ("MIST ", "MIST "),
            ("KIST ", "KIST "),
            ("RUST ", "RUST "),
            ("TUST ", "TUST "),
            ("TOOI HIST ", "TÔI HÍT "),
            ("DDIST ", "ĐÍT "),
            ("HITS ", "HÍT "),
            ("MITS ", "MÍT "),
            ("MOTS ", "MÓT "),
            ("RUTS ", "RÚT "),
        ]

        for (raw, expected) in cases {
            XCTAssertEqual(driveMacSentence(raw, inlineBilingual: false), expected, "commit mismatch for \(raw.debugDescription)")
            XCTAssertEqual(driveMacSentence(raw, inlineBilingual: true), expected, "inline mismatch for \(raw.debugDescription)")
        }
    }

    func testMustAndRelatedWordsAcrossPronounAndAuxiliaryContexts() {
        func driveSession(_ input: String, profile: GrammarProfile, inlineBilingual: Bool) -> String {
            let session = InputSessionManager()
            session.clearContext()
            session.macroEnabled = false
            session.setGrammarProfile(profile)
            session.setGenZMode(false)
            session.inlineBilingualEnabled = inlineBilingual
            var screen = ""
            for ch in input {
                if session.isWordBoundary(ch) {
                    let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: ch)
                    if case let .commit(bs, txt, true) = act {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    }
                    screen.append(ch)
                } else {
                    switch session.handleCharacter(ch) {
                    case let .replace(bs, txt):
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    case .passThrough:
                        screen.append(ch)
                    case let .commit(bs, txt, _):
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    case .consumed, .reset:
                        break
                    }
                }
            }
            return screen
        }


        let englishCases: [String] = [
            // Pronouns & auxiliaries with "must"
            "He must ", "he must ", "I must ", "i must ",
            "she must ", "She must ", "they must ", "They must ",
            "we must ", "We must ", "you must ", "You must ",
            "it must ", "who must ", "have been must ", "has been must ",
            "Has been must ", "was must ", "is must ",
            // Mixed VN + English (both after sentence boundary and mid-sentence)
            "tooi ddang. He must ", "tooi ddang. I must ", "tooi ddang. she must ",
            "tooi ddang. we must ", "tooi ddang. you must ", "tooi ddang. they must ",
            "tooi ddang He must ", "tooi ddang he must ", "tooi ddang I must ",
            "tooi ddang she must ", "tooi ddang we must ", "tooi ddang they must ",
            "tooi ddang you must ", "tooi ddang have been must ",
            // Related English collision words across pronoun & auxiliary contexts
            "He rust ", "I hist ", "she mist ", "we dust ", "you best ",
            "they chest ", "He burn ", "I burst ", "she these ", "we terms ",
            "they virus ", "tooi ddang He rust ", "tooi ddang she mist ",
            "tooi ddang the nest ", "tooi ddang the cast ", "tooi ddang the burn ",
            "tooi ddang they chest ", "tooi ddang we burst ", "because must ",
            "should must ", "would must ", "could must ", "never must ",
            // Cross-platform synchronized anchor & auxiliary cases
            "He has ", "She has ", "they has ", "the bees ", "Car must ", "Car should ",
            "what must ", "when must ", "where must ", "which must ", "while must "
        ]

        for profile in [GrammarProfile.classic, GrammarProfile.senFlex] {
            for phrase in englishCases {
                let expected = phrase.replacingOccurrences(of: "tooi ddang", with: "tôi đang")
                XCTAssertEqual(driveSession(phrase, profile: profile, inlineBilingual: false), expected, "commit fail profile=\(profile) phrase=\(phrase)")
                XCTAssertEqual(driveSession(phrase, profile: profile, inlineBilingual: true), expected, "inline fail profile=\(profile) phrase=\(phrase)")
            }
        }

        // Vietnamese preservation must remain intact when context or standalone input is Vietnamese
        let vnCases: [(raw: String, expected: String)] = [
            ("must ", "mút "),
            ("has ", "há "),
            ("has mieengj ", "há miệng "),
            ("has moofm ", "há mồm "),
            ("has gan ", "há gan "),
            ("has leej ", "há lệ "),
            ("has maus ", "há máu "),
            ("has maatj ", "há mật "),
            ("was nuowcs mawts ", "ứa nước mắt "),
            ("was mieengj ", "ứa miệng "),
            ("was moofm ", "ứa mồm "),
            ("was hoocs ", "ứa hốc "),
            ("This sinh ", "Thí sinh "),
            ("this thaan ", "thí thân "),
            ("cofn its vees ", "còn ít vế "),
            ("cais is ", "cái í "),
            ("he hes ", "he hé ")
        ]
        for (raw, expected) in vnCases {
            XCTAssertEqual(driveSession(raw, profile: .senFlex, inlineBilingual: false), expected, "VN commit fail for \(raw)")
            XCTAssertEqual(driveSession(raw, profile: .senFlex, inlineBilingual: true), expected, "VN inline fail for \(raw)")
        }
    }

    func testSiriTechWordsAndSupplementaryTokens() {
        let session = InputSessionManager()
        session.setGrammarProfile(.senFlex)
        session.smartBilingualEnabled = true
        session.inlineBilingualEnabled = true

        for token in ["siri", "Siri", "iphone", "ipad", "macos", "airpods", "carplay", "chatgpt", "zalo"] {
            session.reset()
            session.context = ""
            for ch in token {
                _ = session.handleCharacter(ch)
            }
            XCTAssertEqual(session.currentOutput(), token, "Inline output for '\(token)' must preserve English/tech word")
            _ = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
            XCTAssertEqual(session.engine.lastCommittedWord ?? token, token)
        }

        // Dynamic supplementary token injection (mirroring iOS UILexicon Contacts/system words)
        defer { SmartBilingualDetector.updateSupplementaryKnownTokens([]) }
        SmartBilingualDetector.updateSupplementaryKnownTokens(["fujitsu", "siri"])
        XCTAssertTrue(SmartBilingualDetector.isKnownEnglishWord("fujitsu"))
        session.reset()
        session.context = ""
        for ch in "fujitsu" {
            _ = session.handleCharacter(ch)
        }
        XCTAssertEqual(session.currentOutput(), "fujitsu")
    }

    #if canImport(NaturalLanguage)
    func testAppleLanguageRecognizerConstrainedBilingualContextAndCache() {
        let provider = AppleLanguageRecognizerProvider()

        // Short English & developer contexts must pass the constrained binary threshold (>= 0.95)
        for enContext in [
            "please check the",
            "the car is",
            "pull request",
            "git commit",
            "code review",
            "unit test",
            "check code",
            "fix bug",
            "deploy server"
        ] {
            XCTAssertTrue(
                provider.isConfidentEnglishContext(enContext),
                "Expected confident English context for '\(enContext)'"
            )
            // Second call exercises the bounded cache
            XCTAssertTrue(
                provider.isConfidentEnglishContext(enContext),
                "Cached lookup mismatch for '\(enContext)'"
            )
        }

        // Unaccented Vietnamese, mixed Vietnamese sentences, single loanwords, and 3rd-language phrases
        // must NOT trigger confident English context.
        for nonEnglishContext in [
            "tôi đang",
            "deploy server nó",
            "merge PR này",
            "khong sao",
            "an com",
            "cam on",
            "ban be",
            "ban an com chua",
            "hom nay",
            "di choi",
            "server",
            "error",
            "bonjour monsieur",
            "hola amigo"
        ] {
            XCTAssertFalse(
                provider.isConfidentEnglishContext(nonEnglishContext),
                "Must NOT classify '\(nonEnglishContext)' as confident English context"
            )
            XCTAssertFalse(
                provider.isConfidentEnglishContext(nonEnglishContext),
                "Cached lookup mismatch for '\(nonEnglishContext)'"
            )
        }
    }
    #endif

    func testArm64DigitBoundaryAndBeenPerfectContextParity() {
        let arm64Cases: [(raw: String, expected: String)] = [
            ("arm64 ", "arm64 "),
            ("ARM64 ", "ARM64 "),
            ("arm64e ", "arm64e "),
            ("arm64x ", "arm64x "),
            ("arm64ec ", "arm64ec "),
            ("arm32 ", "arm32 "),
            ("aarch64 ", "aarch64 "),
            ("es6 ", "es6 "),
            ("os2 ", "os2 "),
            ("tooi dungf arm64 ", "tôi dùng arm64 "),
            ("build arm64 ", "build arm64 "),
            ("chayj treen arm64 ", "chạy trên arm64 "),
            ("tooi dungf arm64 been nayf ", "tôi dùng arm64 bên này "),
            // Protected Vietnamese words with trailing digits & normal Vietnamese `ảm đạm`
            ("baif1 ", "bài1 "),
            ("caau2 ", "câu2 "),
            ("soos1 ", "số1 "),
            ("tooi1 ", "tôi1 "),
            ("been1 ", "bên1 "),
            ("teen1 ", "tên1 "),
            ("moon1 ", "môn1 "),
            ("amr ddamj ", "ảm đạm "),
            ("arm ddamj ", "ảm đạm ")
        ]

        let beenVietnameseCases: [(raw: String, expected: String)] = [
            ("been ", "bên "),
            ("Been ", "Bên "),
            ("BEEN ", "BÊN "),
            ("owr been ", "ở bên "),
            ("deploy been server ", "deploy bên server "),
            ("tooi deploy been server ", "tôi deploy bên server "),
            ("tooi chayj build been linux ", "tôi chạy build bên linux "),
            ("moowr terminal been phair ", "mở terminal bên phải "),
            ("suwar code been mays ", "sửa code bên máy "),
            ("caif chrome been mac ", "cài chrome bên mac "),
            ("taoj branch been github ", "tạo branch bên github "),
            ("banj check been nayf ", "bạn check bên này "),
            ("windows been nayf ", "windows bên này "),
            ("linux been kia ", "linux bên kia "),
            ("apple been myx ", "apple bên mỹ "),
            ("iphone been nayf ", "iphone bên này "),
            ("flutter been android ", "flutter bên android "),
            ("react been client ", "react bên client "),
            ("window been trais ", "window bên trái "),
            ("test been emulator ", "test bên emulator "),
            ("repo been github ", "repo bên github "),
            ("the been ", "the bên "),
            ("this been ", "thí bên "),
            ("he is been ", "he is bên "),
            ("long been ", "long bên "),
            ("I have the file been kia ", "I have the file bên kia ")
        ]

        let beenEnglishCases: [(raw: String, expected: String)] = [
            ("have been ", "have been "),
            ("has been ", "has been "),
            ("Has been ", "Has been "),
            ("had been ", "had been "),
            ("I have been ", "I have been "),
            ("it has been ", "it has been "),
            ("I've been ", "I've been "),
            ("we've been ", "we've been "),
            ("she's been ", "she's been "),
            ("he's been ", "he's been "),
            ("it's been ", "it's been "),
            ("there's been ", "there's been "),
            ("haven't been ", "haven't been "),
            ("hasn't been ", "hasn't been "),
            ("hadn't been ", "hadn't been "),
            ("never been ", "never been "),
            ("always been ", "always been "),
            ("not been ", "not been "),
            ("already been ", "already been "),
            ("just been ", "just been "),
            ("ever been ", "ever been "),
            ("still been ", "still been "),
            ("also been ", "also been "),
            ("really been ", "really been "),
            ("Have you been ", "Have you been "),
            ("Has it been ", "Has it been "),
            ("Has the server been ", "Has the server been "),
            ("It has long been ", "It has long been "),
            ("would have been ", "would have been "),
            ("could have been ", "could have been "),
            ("tooi ddax I have been ", "tôi đã I have been ")
        ]

        for (raw, expected) in arm64Cases + beenVietnameseCases + beenEnglishCases {
            XCTAssertEqual(driveMacSentence(raw, inlineBilingual: false), expected, "commit mismatch for \(raw.debugDescription)")
            XCTAssertEqual(driveMacSentence(raw, inlineBilingual: true), expected, "inline mismatch for \(raw.debugDescription)")
        }

        // VNI non-regression for arm64 family
        for token in ["arm64 ", "ARM64 ", "arm64e ", "arm32 "] {
            let s = InputSessionManager()
            s.setInputMethod(.vni)
            s.setGrammarProfile(.senFlex)
            var screen = ""
            for ch in token {
                if s.isWordBoundary(ch) {
                    if case let .commit(bs, txt, true) = s.commitWord(smartBilingualEnabled: true, boundaryChar: ch) {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    }
                    screen.append(ch)
                } else {
                    switch s.handleCharacter(ch) {
                    case let .replace(bs, txt):
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    case .passThrough:
                        screen.append(ch)
                    default: break
                    }
                }
            }
            XCTAssertEqual(screen, token, "VNI mismatch for \(token.debugDescription)")
        }
    }

    func testMakeSexCollocationAfterVietnameseAndEnglishContextPreservesSexAndVietnameseSe() {
        func drive(_ input: String, inlineBilingual: Bool) -> String {
            let s = InputSessionManager()
            s.clearContext()
            s.macroEnabled = false
            s.setSmartBilingualEnabled(true)
            s.inlineBilingualEnabled = inlineBilingual
            var screen = ""
            for ch in input {
                if ch == " " {
                    if case let .commit(bs, txt, true) = s.commitWord(smartBilingualEnabled: true, boundaryChar: ch) {
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    }
                    screen.append(ch)
                } else {
                    switch s.handleCharacter(ch) {
                    case let .replace(bs, txt):
                        if bs > 0 { screen.removeLast(min(bs, screen.count)) }
                        screen += txt
                    case .passThrough:
                        screen.append(ch)
                    default: break
                    }
                }
            }
            return screen
        }

        for inline in [false, true] {
            XCTAssertEqual(drive("make sex ", inlineBilingual: inline), "make sex ")
            XCTAssertEqual(drive("dduocwj laf nhunwgx thuws last make sex ", inlineBilingual: inline), "được là những thứ last make sex ")
            XCTAssertEqual(drive("tooi nghix we can make sex ", inlineBilingual: inline), "tôi nghĩ we can make sex ")
            XCTAssertEqual(drive("tooi dungf iPhone sex ddepj ", inlineBilingual: inline), "tôi dùng iPhone sẽ đẹp ")
            XCTAssertEqual(drive("tooi dungf React Native sex nhanh ", inlineBilingual: inline), "tôi dùng React Native sẽ nhanh ")
            XCTAssertEqual(drive("tooi sex ddi ", inlineBilingual: inline), "tôi sẽ đi ")
        }
    }
}



