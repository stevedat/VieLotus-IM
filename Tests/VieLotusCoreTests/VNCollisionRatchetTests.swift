import XCTest
@testable import VieLotusCore

/// Ratchet guard for the Vietnamese side of the English/Vietnamese ambiguity trade.
///
/// `VieLotusCLI --benchmark` reports `vn_survives_collision`: the lowercase
/// `ambiguous_needs_context` rows replayed with NO English context, where the expected
/// result is the Vietnamese syllable rather than the English word. That bucket is the
/// cost side of Smart Bilingual and the headline pass rate does not show it.
///
/// This test pins the set of words that currently lose their Vietnamese syllable so the
/// set can only shrink. A new loss fails the build even when every headline number still
/// looks green; a healed word also fails, forcing the accepted list down.
final class VNCollisionRatchetTests: XCTestCase {

    /// Words labeled `whitelist_safe = never` in `test_suite.csv` that are currently allowed
    /// to lose their Vietnamese syllable. Must remain empty (`[]`) per `AGENTS.md`.
    ///
    /// Never add an entry to make an undocumented failure go away.
    private static let acceptedCriticalLosses: Set<String> = []

    private struct Probe {
        let input: String
        let vietnamese: String
        let safety: String
    }

    /// Reads the same CSV the CLI benchmark uses, so the two never drift apart.
    private func loadProbes() throws -> [Probe] {
        let csvURL = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent()   // VieLotusCoreTests
            .deletingLastPathComponent()   // Tests
            .deletingLastPathComponent()   // repository root
            .appendingPathComponent("Sources/VieLotusCLI/Resources/test_suite.csv")
        let content = try String(contentsOf: csvURL, encoding: .utf8)

        var probes: [Probe] = []
        for (index, line) in content.components(separatedBy: .newlines).enumerated() {
            guard index > 0, !line.trimmingCharacters(in: .whitespaces).isEmpty else { continue }
            let columns = line.components(separatedBy: ",")
            guard columns.count >= 9, columns[5] == "ambiguous_needs_context" else { continue }
            guard columns[8] == "never" || columns[8] == "degrades_vn" else { continue }

            let input = columns[1]
            // Cased rows are excluded on purpose: capitalisation is itself an English
            // signal, and whether it should restore without a context is an open policy
            // question, not a defect. See the `case_signal_restores` bucket in the CLI.
            guard !input.isEmpty, !input.contains(where: { $0.isUppercase }) else { continue }
            guard !columns[3].isEmpty else { continue }

            probes.append(Probe(input: input, vietnamese: columns[3], safety: columns[8]))
        }
        return probes
    }

    /// Replays one word with an empty context and Smart Bilingual enabled, mirroring
    /// `driveInput(primeEnglish: false, bilingualEnabled: true)` in the CLI harness.
    private func composeWithoutContext(_ input: String) -> String {
        let session = InputSessionManager()
        session.context = ""
        for char in input { _ = session.handleCharacter(char) }
        guard session.isComposing else { return session.currentOutput() }
        if case let .commit(_, text, _) = session.commitWord(smartBilingualEnabled: true) {
            return text
        }
        return session.currentOutput()
    }

    func testCriticalVietnameseLossesDoNotGrow() throws {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()

        let probes = try loadProbes()
        XCTAssertGreaterThan(probes.count, 300, "Expected the full lowercase ambiguous probe set from test_suite.csv")

        var criticalLosses: Set<String> = []
        var allLosses: Set<String> = []
        for probe in probes {
            guard composeWithoutContext(probe.input) != probe.vietnamese else { continue }
            allLosses.insert(probe.input)
            if probe.safety == "never" { criticalLosses.insert(probe.input) }
        }

        let newLosses = criticalLosses.subtracting(Self.acceptedCriticalLosses)
        XCTAssertTrue(
            newLosses.isEmpty,
            """
            NEW words lost their only keystroke path to a Vietnamese syllable: \
            \(newLosses.sorted().joined(separator: ", ")).
            Fix the engine — do not add them to acceptedCriticalLosses.
            """
        )

        let healed = Self.acceptedCriticalLosses.subtracting(criticalLosses)
        XCTAssertTrue(
            healed.isEmpty,
            """
            These words now keep their Vietnamese syllable: \
            \(healed.sorted().joined(separator: ", ")).
            Delete them from acceptedCriticalLosses so the ratchet moves down.
            """
        )

        // Non-critical losses are reported, not gated: those rows keep at least one other
        // keystroke path to the Vietnamese syllable (`degrades_vn`).
        let degraded = allLosses.subtracting(criticalLosses).sorted()
        if !degraded.isEmpty {
            print("vn_survives_collision — \(degraded.count) `degrades_vn` words restored to English without context: \(degraded.joined(separator: ", "))")
        }
        #endif
    }

    func testRelaxedCodaAndIncompleteVietnameseSyllablesSurvive() {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif

        let cases: [(raw: String, expected: String)] = [
            ("khoog", "khôg"),
            ("khogo", "khôg"),
            ("keeh", "kêh"),
            ("kehe", "kêh"),
            ("uwg", "ưg"),
            ("nhuwg", "nhưg"),
            ("cuxg", "cũg"),
            ("cuwxg", "cữg"),
            ("mifh", "mìh"),
            ("tifh", "tìh"),
            ("dduwowk", "đươk"),
            ("dduwowkj", "đượk"),
            ("truwow", "trươ"),
            ("nguwow", "ngươ"),
            ("viee", "viê")
        ]

        for (raw, expected) in cases {
            XCTAssertEqual(
                composeWithoutContext(raw),
                expected,
                "Expected relaxed-coda/incomplete Vietnamese '\(raw)' to stay '\(expected)' instead of reverting to raw ASCII"
            )
        }
    }

    func testTransformBucketCommitWithSmartBilingualDisabled() {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif

        let session = InputSessionManager()
        session.smartBilingualEnabled = true
        session.context = ""
        for char in "is" { _ = session.handleCharacter(char) }
        if case let .commit(_, text, _) = session.commitWord(smartBilingualEnabled: false) {
            XCTAssertEqual(text, "í", "When smartBilingualEnabled is false, 'is' must commit as pure Telex transform 'í'")
        } else {
            XCTFail("Expected commit action for 'is'")
        }
    }

    private func composeWithContext(_ input: String, context: String) -> (inline: String, committed: String) {
        let session = InputSessionManager()
        session.setSmartBilingualEnabled(true)
        session.context = context
        for char in input { _ = session.handleCharacter(char) }
        let inline = session.currentOutput()
        guard session.isComposing else { return (inline, inline) }
        if case let .commit(_, text, _) = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ") {
            return (inline, text)
        }
        return (inline, inline)
    }

    func testUnambiguousVietnameseTelexSurvivesAfterEnglishContext() {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        SmartBilingualDetector.resetCache()

        let vietnamesePairs: [(raw: String, expected: String)] = [
            // `uoo -> uô` family (user-reported `"is" + "luoon" -> "is luôn"`)
            ("luoon", "luôn"), ("muoon", "muôn"), ("muoons", "muốn"), ("buoonf", "buồn"),
            ("cuoons", "cuốn"), ("nguoonf", "nguồn"), ("chuoonf", "chuồn"), ("khuoon", "khuôn"),
            ("uoongs", "uống"), ("xuoongs", "xuống"), ("chuoong", "chuông"), ("cuoocj", "cuộc"),
            ("buoocj", "buộc"), ("thuoocs", "thuốc"), ("suoots", "suốt"), ("ruoongj", "ruộng"),
            // `uow / uwo -> ươ` family
            ("truowngf", "trường"), ("nguowif", "người"), ("dduowcj", "được"), ("nuowcs", "nước"),
            ("duowis", "dưới"), ("huowngs", "hướng"), ("luowng", "lương"), ("phuowng", "phương"),
            ("thuowng", "thương"), ("chuowng", "chương"), ("muowif", "mười"), ("cuowif", "cười"),
            ("tuowi", "tươi"), ("truowcs", "trước"), ("buowcs", "bước"),
            // `iee / yee -> iê / yê` family
            ("tieengs", "tiếng"), ("vieetj", "việt"), ("hieenj", "hiện"), ("bieets", "biết"),
            ("dieenj", "diện"), ("kieens", "kiến"), ("tieenf", "tiền"), ("nhieeuf", "nhiều"),
            ("ddieeuf", "điều"), ("hieeur", "hiểu"), ("yeeu", "yêu"), ("quyeets", "quyết"),
            // `ooi / oong / ooc -> ôi / ông / ôc` family
            ("tooi", "tôi"), ("ddooi", "đôi"), ("ngooi", "ngôi"), ("thooi", "thôi"),
            ("tuooir", "tuổi"), ("cuoois", "cuối"), ("nuooi", "nuôi"), ("nooij", "nội"),
            ("hooij", "hội"), ("khoong", "không"), ("ddoong", "đông"), ("coong", "công"),
            ("soongs", "sống"), ("gioongs", "giống"), ("goocs", "gốc"), ("ddoocj", "độc"),
            // `aa -> â` family
            ("caan", "cân"), ("taan", "tân"), ("daan", "dân"), ("nhaan", "nhân"),
            ("chaan", "chân"), ("caafn", "cần"), ("laafn", "lần"), ("ddaafu", "đầu"), ("daafu", "dầu"),
            ("raats", "rất"), ("nhaats", "nhất"), ("chaats", "chất"), ("thaatj", "thật"),
            ("maats", "mất"), ("caay", "cây"), ("thaays", "thấy"), ("laays", "lấy"), ("vaayj", "vậy"),
            // `uw -> ư` and `aw -> ă` families
            ("nhuwng", "nhưng"), ("nhuwngx", "những"), ("tuwf", "từ"), ("nhuw", "như"),
            ("chuwa", "chưa"), ("muwa", "mưa"), ("thuwcj", "thực"), ("luwcj", "lực"),
            ("duwngf", "dừng"), ("tuwngf", "từng"), ("awn", "ăn"), ("nawm", "năm"),
            ("trawm", "trăm"), ("cawts", "cắt"), ("mawts", "mắt"), ("bawts", "bắt"),
            ("thawngs", "thắng"), ("chawcs", "chắc"), ("gawpj", "gặp"), ("tawng", "tăng"),
            // `dd- -> đ-` and common tone-marked Vietnamese words
            ("ddax", "đã"), ("ddang", "đang"), ("ddi", "đi"), ("ddos", "đó"),
            ("ddeer", "để"), ("ddeens", "đến"), ("ddungs", "đúng"), ("ddejp", "đẹp"),
            ("ddawtj", "đặt"), ("ddatj", "đạt"), ("lamf", "làm"), ("vaf", "và"), ("laf", "là"),
            ("hocj", "học"), ("banj", "bạn"), ("minhf", "mình"), ("thanhf", "thành"),
            ("hoanf", "hoàn"), ("cuar", "của"), ("phair", "phải"), ("cungx", "cũng"),
            ("ngayf", "ngày"), ("nayf", "này"), ("nhaf", "nhà"), ("quas", "quá"), ("taos", "táo")
        ]

        let contexts = ["is", "the", "this is"]
        for ctx in contexts {
            for (raw, expected) in vietnamesePairs {
                let (inline, committed) = composeWithContext(raw, context: ctx)
                XCTAssertEqual(
                    inline,
                    expected,
                    "Inline Vietnamese Telex '\(raw)' after English context '\(ctx)' must compose as '\(expected)', got '\(inline)'"
                )
                XCTAssertEqual(
                    committed,
                    expected,
                    "Committed Vietnamese Telex '\(raw)' after English context '\(ctx)' must stay '\(expected)', got '\(committed)'"
                )
            }
        }

        // Verify genuine English words after 'is' still restore to raw English
        let englishAfterIs = ["here", "there", "more", "best", "test", "tree", "room", "moon"]
        for word in englishAfterIs {
            let (_, committed) = composeWithContext(word, context: "is")
            XCTAssertEqual(
                committed,
                word,
                "English word '\(word)' after 'is' must restore to '\(word)'"
            )
        }
    }

    func testMidSentenceEnglishPhraseResumesVietnameseDiacritics() {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        SmartBilingualDetector.resetCache()

        func typeSentence(_ input: String, inlineBilingual: Bool) -> String {
            let session = InputSessionManager()
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = inlineBilingual
            var screen: [UInt16] = []
            for ch in input {
                if session.isWordBoundary(ch) {
                    let act = session.commitWord(smartBilingualEnabled: true, boundaryChar: ch)
                    if case let .commit(bs, text, isOverride) = act, isOverride {
                        if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                        screen.append(contentsOf: text.utf16)
                    }
                    screen.append(contentsOf: String(ch).utf16)
                } else {
                    let act = session.handleCharacter(ch)
                    switch act {
                    case .passThrough:
                        screen.append(contentsOf: String(ch).utf16)
                    case .consumed:
                        break
                    case .replace(let bs, let text):
                        if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                        screen.append(contentsOf: text.utf16)
                    case .commit(let bs, let text, _):
                        if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                        screen.append(contentsOf: text.utf16)
                        screen.append(contentsOf: String(ch).utf16)
                    case .reset:
                        break
                    }
                }
            }
            return String(utf16CodeUnits: screen, count: screen.count)
        }

        for inlineBilingual in [false, true] {
            XCTAssertEqual(
                typeSentence("caafn cos kijch banr plan thees nafo a good plan thees ", inlineBilingual: inlineBilingual),
                "cần có kịch bản plan thế nào a good plan thế ",
                "inlineBilingual=\(inlineBilingual)"
            )
            XCTAssertEqual(
                typeSentence("caafn cos kijch banr plan thees nafo a good plan theer ", inlineBilingual: inlineBilingual),
                "cần có kịch bản plan thế nào a good plan thể ",
                "inlineBilingual=\(inlineBilingual)"
            )
            XCTAssertEqual(
                typeSentence("a good plan thees ", inlineBilingual: inlineBilingual),
                "a good plan thế ",
                "inlineBilingual=\(inlineBilingual)"
            )
            XCTAssertEqual(
                typeSentence("a good plan theer ", inlineBilingual: inlineBilingual),
                "a good plan thể ",
                "inlineBilingual=\(inlineBilingual)"
            )
        }

        // Verify Vietnamese syllables that previously collided with NSSpellChecker or archaic dictionary entries
        // compose with full diacritics even immediately after an English phrase ("a good plan").
        let protectedPairs: [(raw: String, expected: String)] = [
            ("thees", "thế"),
            ("theer", "thể"),
            ("chungs", "chúng"),
            ("thangs", "tháng"),
            ("thanhs", "thánh"),
            ("boons", "bốn"),
            ("toons", "tốn"),
            ("toor", "tổ"),
            ("boos", "bố"),
            ("coos", "cố"),
            ("deef", "dề"),
            ("moof", "mồ"),
            ("trows", "trớ"),
            ("sown", "sơn"),
            ("mow", "mơ"),
            ("gias", "giá"),
            ("giar", "giả"),
            ("chins", "chín"),
            ("tams", "tám"),
            ("buns", "bún"),
            ("chats", "chát"),
            ("chems", "chém")
        ]
        for (raw, expected) in protectedPairs {
            let session = InputSessionManager()
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = true
            session.context = "a good plan"
            for char in raw {
                _ = session.handleCharacter(char)
            }
            XCTAssertEqual(session.composingWord, expected, "Inline composingWord for '\(raw)' after 'a good plan'")
            var committed = session.composingWord
            if case let .commit(_, text, _) = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ") {
                committed = text
            }
            XCTAssertEqual(committed, expected, "Committed word for '\(raw)' after 'a good plan'")
        }
    }

    func testSmartBilingualDisabledPureTraditionalTelex() {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        SmartBilingualDetector.resetCache()

        func typeText(_ input: String, smartBilingual: Bool, inlineBilingual: Bool) -> String {
            let session = InputSessionManager()
            session.setSmartBilingualEnabled(smartBilingual)
            session.inlineBilingualEnabled = inlineBilingual
            var screen: [UInt16] = []
            for ch in input {
                if session.isWordBoundary(ch) {
                    let act = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: ch)
                    if case let .commit(bs, text, isOverride) = act, isOverride {
                        if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                        screen.append(contentsOf: text.utf16)
                    }
                    screen.append(contentsOf: String(ch).utf16)
                } else {
                    let act = session.handleCharacter(ch)
                    switch act {
                    case .passThrough:
                        screen.append(contentsOf: String(ch).utf16)
                    case .consumed:
                        break
                    case .replace(let bs, let text):
                        if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                        screen.append(contentsOf: text.utf16)
                    case .commit(let bs, let text, _):
                        if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                        screen.append(contentsOf: text.utf16)
                        screen.append(contentsOf: String(ch).utf16)
                    case .reset:
                        break
                    }
                }
            }
            return String(utf16CodeUnits: screen, count: screen.count)
        }

        let singleWordCases: [(input: String, expected: String)] = [
            ("word ", "ưởd "),
            ("world ", "ưởld "),
            ("test ", "tét "),
            ("free ", "frê "),
            ("feel ", "fêl "),
            ("error ", "eror "),
            ("start ", "stảt "),
            ("just ", "jút "),
            ("window ", "ưindơ "),
            ("swift ", "swift "),
            ("for ", "fỏ "),
            ("post ", "pót "),
            ("food ", "fôd "),
            ("last ", "lát "),
            ("turn ", "tủn "),
            ("text ", "tẽt "),
            ("case ", "cáe "),
            ("is ", "í "),
            ("as ", "á "),
            ("lost ", "lót "),
            ("good ", "gôd "),
            ("blood ", "blôd "),
            ("MacBook ", "MacBôk "),
            ("seene ", "sêne "),
            ("roomo ", "rômo "),
        ]

        let multiWordCases: [(input: String, expected: String)] = [
            ("last turn ", "lát tủn "),
            ("turn on ", "tủn on "),
            ("error log ", "eror log "),
            ("truwowngf dduowcj ruwngf ", "trường được rừng "),
            ("turr tuoww caaa ", "tur tuow caa "),
        ]

        for inlineBilingual in [false, true] {
            for (input, expected) in singleWordCases + multiWordCases {
                XCTAssertEqual(
                    typeText(input, smartBilingual: false, inlineBilingual: inlineBilingual),
                    expected,
                    "Pure Telex failed for '\(input)' (inlineBilingual=\(inlineBilingual))"
                )
            }
            XCTAssertEqual(
                typeText("word test free the last turn ", smartBilingual: true, inlineBilingual: inlineBilingual),
                "word test free the last turn ",
                "Smart Bilingual ON must still preserve English (inlineBilingual=\(inlineBilingual))"
            )
        }
    }

    func testExtendedTelexWUnifiedMatrixAndInlineFlicker() {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        SmartBilingualDetector.resetCache()

        func traceWord(
            _ raw: String,
            profile: GrammarProfile,
            smartBilingual: Bool,
            extendedTelexW: Bool,
            inlineBilingual: Bool = false
        ) -> (steps: [String], finalInline: String, committed: String) {
            let session = InputSessionManager()
            session.setInputMethod(.telex)
            session.setGrammarProfile(profile)
            session.setSmartBilingualEnabled(smartBilingual)
            session.setExtendedTelexW(extendedTelexW)
            session.inlineBilingualEnabled = inlineBilingual

            var screen: [UInt16] = []
            var steps: [String] = []
            for ch in raw {
                let act = session.handleCharacter(ch)
                switch act {
                case .passThrough:
                    screen.append(contentsOf: String(ch).utf16)
                case .consumed:
                    break
                case .replace(let bs, let text):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .commit(let bs, let text, _):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .reset:
                    break
                }
                steps.append(String(utf16CodeUnits: screen, count: screen.count))
            }
            let finalInline = String(utf16CodeUnits: screen, count: screen.count)
            let commitAct = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: " ")
            if case let .commit(bs, text, isOverride) = commitAct, isOverride {
                if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                screen.append(contentsOf: text.utf16)
            }
            let committed = String(utf16CodeUnits: screen, count: screen.count)
            return (steps, finalInline, committed)
        }

        // 1. Default OFF invariant (decoupled from smartBilingual)
        let defaultSession = InputSessionManager()
        XCTAssertFalse(defaultSession.extendedTelexW, "extendedTelexW must default to false")
        defaultSession.setSmartBilingualEnabled(false)
        XCTAssertFalse(defaultSession.extendedTelexW, "Toggling smartBilingual must NOT enable extendedTelexW")

        for smartBi in [true, false] {
            // Existing baseline paths preserved with extendedTelexW == false
            for profile in [GrammarProfile.classic, .senFlex] {
                XCTAssertEqual(traceWord("dduowcj", profile: profile, smartBilingual: smartBi, extendedTelexW: false).committed, "được")
                XCTAssertEqual(traceWord("ddw", profile: profile, smartBilingual: smartBi, extendedTelexW: false).committed, "đw")
                XCTAssertEqual(traceWord("tw", profile: profile, smartBilingual: smartBi, extendedTelexW: false).finalInline, "tw")
                // Zero inline flicker on swift/sweet/twitter when extendedTelexW == false
                XCTAssertEqual(traceWord("swift", profile: profile, smartBilingual: smartBi, extendedTelexW: false).steps[1], "sw")
                XCTAssertEqual(traceWord("sweet", profile: profile, smartBilingual: smartBi, extendedTelexW: false).steps[1], "sw")
                XCTAssertEqual(traceWord("twitter", profile: profile, smartBilingual: smartBi, extendedTelexW: false).steps[1], "tw")
            }
            // senFlex pre-vowel horn after đ preserved when extendedTelexW == false
            XCTAssertEqual(traceWord("ddwoij", profile: .senFlex, smartBilingual: smartBi, extendedTelexW: false).committed, "đợi")
            XCTAssertEqual(traceWord("ddwats", profile: .senFlex, smartBilingual: smartBi, extendedTelexW: false).committed, "đắt")
        }

        // 2. Opt-in ON unified matrix across classic + senFlex and smartBilingual ON + OFF
        let vnMatrix: [(raw: String, expected: String)] = [
            ("tw", "tư"),
            ("mwa", "mưa"),
            ("mwngf", "mừng"),
            ("cw", "cư"),
            ("sw", "sư"),
            ("ddw", "đư"),
            ("twngf", "từng"),
            ("trwongf", "trường"),
            ("ngwoif", "người"),
            ("ddwongf", "đường"),
            ("ddwocj", "được"),
            ("ddwjoc", "được"),
            ("ddwuocj", "được"),
            ("ddwjuoc", "được"),
            ("dduowcj", "được"),
            ("dduwocj", "được"),
            ("trwuongf", "trường"),
            ("trwfuong", "trường"),
            ("Ddwocj", "Được"),
            ("DDWOCJ", "ĐƯỢC"),
            ("qw", "qw"),
            ("ddww", "đw"),
            ("tww", "tw"),
            ("nhww", "nhw"),
        ]

        for profile in [GrammarProfile.classic, .senFlex] {
            for smartBi in [true, false] {
                for (raw, expected) in vnMatrix {
                    let res = traceWord(raw, profile: profile, smartBilingual: smartBi, extendedTelexW: true)
                    XCTAssertEqual(
                        res.finalInline,
                        expected,
                        "Inline mismatch for '\(raw)' (profile=\(profile), smartBi=\(smartBi)): steps=\(res.steps)"
                    )
                    XCTAssertEqual(
                        res.committed,
                        expected,
                        "Post-Space mismatch for '\(raw)' (profile=\(profile), smartBi=\(smartBi)): steps=\(res.steps)"
                    )
                }

                // Standalone 'mw': inline is always 'mư' (so mwa->mưa, mwngf->mừng compose cleanly);
                // post-Space keeps 'mư' when smartBilingual is OFF, while smartBilingual ON restores non-word abbreviation 'mw'.
                let mwRes = traceWord("mw", profile: profile, smartBilingual: smartBi, extendedTelexW: true)
                XCTAssertEqual(mwRes.finalInline, "mư", "Inline 'mw' must be 'mư' (profile=\(profile), smartBi=\(smartBi))")
                XCTAssertEqual(mwRes.committed, smartBi ? "mw" : "mư", "Post-Space 'mw' mismatch (profile=\(profile), smartBi=\(smartBi))")

                // 3. Dedicated step-by-step regression: ddwjoc preserves dot tone before ươ completes
                let ddwjocTrace = traceWord("ddwjoc", profile: profile, smartBilingual: smartBi, extendedTelexW: true)
                XCTAssertEqual(
                    ddwjocTrace.steps,
                    ["d", "đ", "đư", "đự", "đượ", "được"],
                    "Step-by-step ddwjoc regression failed (profile=\(profile), smartBi=\(smartBi))"
                )
                XCTAssertEqual(ddwjocTrace.committed, "được")

                // 4. Backspace undo sanity on ddw<, ddwj<, and ddwocj< (both .appleSemantic and .gboardCharacter)
                let bsSession1 = InputSessionManager()
                bsSession1.setGrammarProfile(profile)
                bsSession1.setSmartBilingualEnabled(smartBi)
                bsSession1.setExtendedTelexW(true)
                for ch in "ddw" { _ = bsSession1.handleCharacter(ch) }
                XCTAssertEqual(bsSession1.composingWord, "đư")
                _ = bsSession1.handleBackspace()
                XCTAssertEqual(bsSession1.composingWord, "đ", "ddw< should peel synthetic 'ư' back to 'đ' (profile=\(profile), smartBi=\(smartBi))")

                let bsTone = InputSessionManager()
                bsTone.setGrammarProfile(profile)
                bsTone.setSmartBilingualEnabled(smartBi)
                bsTone.setExtendedTelexW(true)
                for ch in "ddwj" { _ = bsTone.handleCharacter(ch) }
                XCTAssertEqual(bsTone.composingWord, "đự")
                _ = bsTone.handleBackspace()
                XCTAssertEqual(bsTone.composingWord, "đư", "ddwj< (.appleSemantic) should strip dot tone to 'đư' (profile=\(profile), smartBi=\(smartBi))")

                let bsSemantic = InputSessionManager()
                bsSemantic.setGrammarProfile(profile)
                bsSemantic.setSmartBilingualEnabled(smartBi)
                bsSemantic.setExtendedTelexW(true)
                for ch in "ddwocj" { _ = bsSemantic.handleCharacter(ch) }
                XCTAssertEqual(bsSemantic.composingWord, "được")
                _ = bsSemantic.handleBackspace()
                XCTAssertEqual(bsSemantic.composingWord, "đươc", "ddwocj< (.appleSemantic) should undo tone mark first (profile=\(profile), smartBi=\(smartBi))")

                let bsChar = InputSessionManager()
                bsChar.setGrammarProfile(profile)
                bsChar.setSmartBilingualEnabled(smartBi)
                bsChar.setExtendedTelexW(true)
                bsChar.setBackspaceStyle(.gboardCharacter)
                for ch in "ddwocj" { _ = bsChar.handleCharacter(ch) }
                XCTAssertEqual(bsChar.composingWord, "được")
                _ = bsChar.handleBackspace()
                XCTAssertEqual(bsChar.composingWord, "đượ", "ddwocj< (.gboardCharacter) should drop final coda 'c' (profile=\(profile), smartBi=\(smartBi))")
            }

            // 5. English flicker + post-Space commit inspection on swift, sweet, twitter
            for word in ["swift", "sweet", "twitter"] {
                let onRes = traceWord(word, profile: profile, smartBilingual: true, extendedTelexW: true, inlineBilingual: true)
                let offRes = traceWord(word, profile: profile, smartBilingual: false, extendedTelexW: true, inlineBilingual: false)
                XCTAssertEqual(onRes.committed, word, "With smartBilingual ON, '\(word)' must commit as '\(word)' (profile=\(profile), steps=\(onRes.steps))")
                XCTAssertNotEqual(offRes.committed, word, "With smartBilingual OFF + extendedTelexW ON, '\(word)' should retain Telex transform (profile=\(profile), steps=\(offRes.steps))")
                print("[SWIFT-EXT-W-TRACE] profile=\(profile) word=\(word) sbON.steps=\(onRes.steps) sbON.commit=\(onRes.committed) | sbOFF.steps=\(offRes.steps) sbOFF.commit=\(offRes.committed)")
            }
        }
    }

    func testModernOrthographyTonePlacementMatrixTelexAndVNIAndPortableSync() throws {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        SmartBilingualDetector.resetCache()

        func commitWord(
            _ raw: String,
            method: InputMethodType,
            profile: GrammarProfile,
            smartBilingual: Bool,
            modern: Bool
        ) -> (inline: String, committed: String) {
            let session = InputSessionManager()
            session.setInputMethod(method)
            session.setGrammarProfile(profile)
            session.setSmartBilingualEnabled(smartBilingual)
            session.setModernOrthography(modern)

            var screen: [UInt16] = []
            for ch in raw {
                let act = session.handleCharacter(ch)
                switch act {
                case .passThrough:
                    screen.append(contentsOf: String(ch).utf16)
                case .consumed:
                    break
                case .replace(let bs, let text), .commit(let bs, let text, _):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .reset:
                    break
                }
            }
            let inline = String(utf16CodeUnits: screen, count: screen.count)
            let commitAct = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: " ")
            if case let .commit(bs, text, isOverride) = commitAct, isOverride {
                if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                screen.append(contentsOf: text.utf16)
            }
            return (inline, String(utf16CodeUnits: screen, count: screen.count))
        }

        // Open oa/oe/uy diphthongs: flip between modern (oà/oè/uý) and traditional (òa/òe/úy)
        let openPairs: [(telex: String, vni: String, modern: String, trad: String)] = [
            ("hoaf", "hoa2", "hoà", "hòa"),
            ("toaf", "toa2", "toà", "tòa"),
            ("hoaj", "hoa5", "hoạ", "họa"),
            ("thoar", "thoa3", "thoả", "thỏa"),
            ("khoas", "khoa1", "khoá", "khóa"),
            ("khoer", "khoe3", "khoẻ", "khỏe"),
            ("loef", "loe2", "loè", "lòe"),
            ("xoef", "xoe2", "xoè", "xòe"),
            ("tuys", "tuy1", "tuý", "túy"),
            ("thuys", "thuy1", "thuý", "thúy"),
            ("huys", "huy1", "huý", "húy"),
            ("nguyj", "nguy5", "nguỵ", "ngụy"),
            ("luyx", "luy4", "luỹ", "lũy"),
            ("uyf", "uy2", "uỳ", "ùy"),
        ]

        // Invariant syllables (incl. uê regression: huế/thuế/tuệ must NEVER become húê/thúê/tụê)
        let invariants: [(telex: String, vni: String, expected: String)] = [
            ("huees", "hue61", "huế"),
            ("thuees", "thue61", "thuế"),
            ("tueej", "tue65", "tuệ"),
            ("quees", "que61", "quế"),
            ("quys", "quy1", "quý"),
            ("quaf", "qua2", "quà"),
            ("giaf", "gia2", "già"),
            ("toans", "toan1", "toán"),
            ("hoanf", "hoan2", "hoàn"),
            ("hoachj", "hoach5", "hoạch"),
        ]

        for profile in [GrammarProfile.classic, .senFlex] {
            for smartBi in [true, false] {
                for modern in [true, false] {
                    for row in openPairs {
                        let want = modern ? row.modern : row.trad
                        let tx = commitWord(row.telex, method: .telex, profile: profile, smartBilingual: smartBi, modern: modern)
                        XCTAssertEqual(tx.inline, want, "Telex inline '\(row.telex)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                        XCTAssertEqual(tx.committed, want, "Telex commit '\(row.telex)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                        let vn = commitWord(row.vni, method: .vni, profile: profile, smartBilingual: smartBi, modern: modern)
                        XCTAssertEqual(vn.inline, want, "VNI inline '\(row.vni)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                        XCTAssertEqual(vn.committed, want, "VNI commit '\(row.vni)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                    }
                    for row in invariants {
                        let tx = commitWord(row.telex, method: .telex, profile: profile, smartBilingual: smartBi, modern: modern)
                        XCTAssertEqual(tx.inline, row.expected, "Telex inline invariant '\(row.telex)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                        XCTAssertEqual(tx.committed, row.expected, "Telex commit invariant '\(row.telex)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                        let vn = commitWord(row.vni, method: .vni, profile: profile, smartBilingual: smartBi, modern: modern)
                        XCTAssertEqual(vn.inline, row.expected, "VNI inline invariant '\(row.vni)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                        XCTAssertEqual(vn.committed, row.expected, "VNI commit invariant '\(row.vni)' (modern=\(modern), p=\(profile), sb=\(smartBi))")
                    }
                }
            }
        }

        // Portable sync (.senviet.json): explicit false round-trip AND legacy file missing field
        let falsePrefs = SenBoardPortableSyncPackage.PreferencesPayload(
            inputMethod: "telex",
            smartBilingual: true,
            extendedTelexW: true,
            modernOrthography: false
        )
        let exported = SenBoardPortableSyncPackage(
            schemaVersion: 2,
            exportedAtEpochSeconds: 1_700_000_000,
            sourcePlatform: "macos",
            preferences: falsePrefs,
            macros: .init(),
            quickPhrases: .init()
        )
        let encoded = try exported.encodeJSONData()
        let decoded = try SenBoardPortableSyncPackage.decodeJSONData(encoded)
        XCTAssertEqual(decoded.preferences.modernOrthography, false)
        XCTAssertEqual(decoded.preferences.extendedTelexW, true)

        // Legacy payload missing both modernOrthography and extendedTelexW must decode cleanly as nil
        let legacyJSON = """
        {
          "schemaVersion": 1,
          "exportedAtEpochSeconds": 1700000000,
          "sourcePlatform": "macos",
          "preferences": {
            "defaultTypingLanguage": "vi",
            "inputMethod": "telex",
            "showNumberRow": false,
            "showCommaKey": false,
            "smartBilingual": true,
            "wordSuggestions": true,
            "autoCorrect": true,
            "autoCap": true,
            "periodShortcut": true,
            "macroEnabled": false,
            "genZMode": false,
            "glideTyping": false,
            "hapticEnabled": false,
            "autoDarkTheme": true,
            "themeKey": "system_auto",
            "uiLanguage": "auto"
          },
          "macros": { "vi": {} },
          "quickPhrases": { "vi": [] }
        }
        """
        let legacyDecoded = try SenBoardPortableSyncPackage.decodeJSONData(Data(legacyJSON.utf8))
        XCTAssertNil(legacyDecoded.preferences.modernOrthography)
        XCTAssertNil(legacyDecoded.preferences.extendedTelexW)
    }
}
