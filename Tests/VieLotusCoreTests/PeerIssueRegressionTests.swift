// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import XCTest
@testable import VieLotusCore
import VieLotusTrace

/// Permanent regression guards derived from real-world Vietnamese IME issues across
/// desktop macOS, Windows, and Linux (Telex/VNI edge cases, bilingual restoration,
/// UniKey/EVKey `.txt` macro import/export, and sandboxed macOS `IntlDataCache` repair).
final class PeerIssueRegressionTests: XCTestCase {

    private static func driveText(
        _ session: InputSessionManager,
        input: String,
        smartBilingual: Bool = true
    ) -> String {
        var screen: [UInt16] = []
        let isVni = (session.inputMethod == .vni)
        let applyAction: (SessionAction, Character?) -> Void = { act, fallbackChar in
            switch act {
            case .replace(let bs, let text):
                if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                screen.append(contentsOf: text.utf16)
            case .commit(let bs, let text, _):
                if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                screen.append(contentsOf: text.utf16)
            case .passThrough:
                if let fc = fallbackChar {
                    screen.append(contentsOf: String(fc).utf16)
                }
            case .consumed, .reset:
                break
            }
        }

        for ch in input {
            let isWordChar = ch.isLetter || (isVni && ch.isASCII && ch.isNumber)
            if !isWordChar {
                let act = session.commitWord(
                    smartBilingualEnabled: smartBilingual,
                    boundaryChar: ch
                )
                applyAction(act, nil)
                screen.append(contentsOf: String(ch).utf16)
            } else {
                let act = session.handleCharacter(ch)
                applyAction(act, ch)
            }
        }
        if session.isComposing {
            let act = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: nil)
            applyAction(act, nil)
        }
        return String(utf16CodeUnits: screen, count: screen.count)
    }

    func testPeerDesktopEngineEdgeCases() {
        let cases: [(name: String, vni: Bool, extW: Bool, input: String, expected: String)] = [
            // VietTelex #127: -k coda must not override English words
            ("k-coda English words", false, false, "task ask risk disk", "task ask risk disk"),
            // ngosen #959: repeated-key undo must not bring removed 'o' back when 's' follows
            ("booots repeated undo", false, false, "booots", "boots"),
            // ngosen #615: flexible Telex & VNI ordering for "được"
            ("Telex dduoxwcj", false, false, "dduoxwcj", "được"),
            ("VNI d9uo37c5", true, false, "d9uo37c5", "được"),
            // ngosen #613: alphanumeric token restored before digit
            ("Sose2026 alphanumeric", false, false, "Sose2026", "Sose2026"),
            // ngosen #1359: valid Vietnamese syllable "duẩn" (Lê Duẩn) must survive
            ("Lee Duaanr", false, false, "Lee Duaanr duaanr", "Lê Duẩn duẩn"),
            // ngosen #769: slash commands/paths stay literal English
            ("slash commands", false, false, "/cost /list /test", "/cost /list /test"),
            // Vikey #110: Telex tone immediately after vowel
            ("Chafo immediate tone", false, false, "Chafo", "Chào"),
            // Vikey #140: predictable double-key cancel
            ("inffra err morr", false, false, "inffra err morr", "infra err mor"),
            // Vikey #160: circumflex + tones
            ("neenf neens neenj", false, false, "neenf neens neenj", "nền nến nện"),
            // VietTelex #168: Vim :wq / :wwq with extended Telex W enabled
            ("Vim :wq extW", false, true, ":wq", ":wq"),
            ("Vim :wwq extW", false, true, ":wwq", ":wq"),
            // VietTelex #188: standalone w + Space must not leak quick-consonant state into next word
            ("w space an extW", false, true, "w an", "w an"),
        ]

        for tc in cases {
            let session = InputSessionManager()
            session.setGrammarProfile(.senFlex)
            session.setInputMethod(tc.vni ? .vni : .telex)
            session.setExtendedTelexW(tc.extW)
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = true

            let actual = Self.driveText(session, input: tc.input, smartBilingual: true)
            XCTAssertEqual(actual, tc.expected, "Failed peer case '\(tc.name)' for input '\(tc.input)'")
        }
    }

    func testMacroSuppressionInsideEmailAndPaths() {
        // ngosen #1267: chat shorthand must not expand inside emails or slash paths
        XCTAssertTrue(MacroEngine.shouldSuppressMacroExpansion(precededByTechnicalDelimiter: false, boundaryChar: "/"))
        XCTAssertTrue(MacroEngine.shouldSuppressMacroExpansion(precededByTechnicalDelimiter: false, boundaryChar: "@"))
        XCTAssertTrue(MacroEngine.shouldSuppressMacroExpansion(precededByTechnicalDelimiter: true, boundaryChar: " "))
        XCTAssertFalse(MacroEngine.shouldSuppressMacroExpansion(precededByTechnicalDelimiter: false, boundaryChar: " "))
    }

    func testUniKeyAndEVKeyMacroTextRoundTripAndEncodings() throws {
        let sample = """
        #DO NOT DELETE THIS LINE*** version=1 ***
        ; comment line
        # another comment
        VN:Việt Nam
        tphcm = Thành phố Hồ Chí Minh
        cty\tCông ty Cổ phần
        web:https://senboard.app
        site=https://senboard.app
        gio\t09:30
        invalid_line_without_separator
        """

        // UTF-8 with BOM
        let bomData = Data([0xEF, 0xBB, 0xBF]) + Data(sample.utf8)
        let decodedUtf8 = try XCTUnwrap(MacroEngine.decodeUniKeyTextData(bomData))
        let parsedUtf8 = MacroEngine.parseUniKeyText(decodedUtf8)
        XCTAssertEqual(parsedUtf8["vn"], "Việt Nam")
        XCTAssertEqual(parsedUtf8["tphcm"], "Thành phố Hồ Chí Minh")
        XCTAssertEqual(parsedUtf8["cty"], "Công ty Cổ phần")
        XCTAssertEqual(parsedUtf8["web"], "https://senboard.app")
        XCTAssertEqual(parsedUtf8["site"], "https://senboard.app")
        XCTAssertEqual(parsedUtf8["gio"], "09:30")
        XCTAssertEqual(parsedUtf8.count, 6)

        // CRLF line endings must also preserve all entries cleanly
        let crlfSample = sample.replacingOccurrences(of: "\n", with: "\r\n")
        XCTAssertEqual(MacroEngine.parseUniKeyText(crlfSample), parsedUtf8)

        // UTF-16 LE with BOM (common on Windows UniKey exports)
        let utf16Body = try XCTUnwrap(sample.data(using: .utf16LittleEndian))
        let utf16BomData = Data([0xFF, 0xFE]) + utf16Body
        let decodedUtf16 = try XCTUnwrap(MacroEngine.decodeUniKeyTextData(utf16BomData))
        XCTAssertEqual(MacroEngine.parseUniKeyText(decodedUtf16), parsedUtf8)

        // Round-trip via isolated MacroEngine instance
        let tmpDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("vielotus-macro-txt-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: tmpDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tmpDir) }

        let engine = MacroEngine(storageURL: tmpDir.appendingPathComponent("macros.json"))
        let imported = engine.importUniKeyText(sample, language: .vietnamese, replaceExisting: true)
        XCTAssertEqual(imported, 6)

        let exported = engine.exportUniKeyText(language: .vietnamese)
        XCTAssertTrue(exported.hasPrefix("#DO NOT DELETE THIS LINE*** version=1 ***\n"))
        XCTAssertEqual(MacroEngine.parseUniKeyText(exported), parsedUtf8)
    }

    func testSandboxIntlDataCacheInspectionAndRepair() throws {
        let tmpRoot = FileManager.default.temporaryDirectory
            .appendingPathComponent("vielotus-sandbox-cache-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: tmpRoot, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tmpRoot) }

        // 1. Stale container (missing VieLotusIM bundle ID)
        let staleCacheDir = tmpRoot
            .appendingPathComponent("com.example.staleapp/Data/Library/Caches", isDirectory: true)
        try FileManager.default.createDirectory(at: staleCacheDir, withIntermediateDirectories: true)
        let staleFile = staleCacheDir.appendingPathComponent("com.apple.IntlDataCache.le.kbdx")
        try Data("com.apple.keylayout.ABC\0com.apple.inputmethod.VietnameseIM".utf8).write(to: staleFile)

        // 2. Fresh container (already contains VieLotusIM)
        let freshCacheDir = tmpRoot
            .appendingPathComponent("com.example.freshapp/Data/Library/Caches", isDirectory: true)
        try FileManager.default.createDirectory(at: freshCacheDir, withIntermediateDirectories: true)
        let freshFile = freshCacheDir.appendingPathComponent("com.apple.IntlDataCache.le.kbdx")
        try Data("com.apple.keylayout.ABC\0org.vielotus.inputmethod.VieLotusIM".utf8).write(to: freshFile)

        // 3. Symlink decoy (must never be followed or deleted)
        let symlinkTarget = tmpRoot.appendingPathComponent("do-not-delete.dat")
        try Data("precious-user-data".utf8).write(to: symlinkTarget)
        let symlinkCacheDir = tmpRoot
            .appendingPathComponent("com.example.symlinkapp/Data/Library/Caches", isDirectory: true)
        try FileManager.default.createDirectory(at: symlinkCacheDir, withIntermediateDirectories: true)
        let symlinkFile = symlinkCacheDir.appendingPathComponent("com.apple.IntlDataCache.le.kbdx")
        try FileManager.default.createSymbolicLink(at: symlinkFile, withDestinationURL: symlinkTarget)

        let detected = InputSourceDoctor.inspectStaleSandboxCaches(containersDirectory: tmpRoot)
        XCTAssertEqual(detected.map(\.lastPathComponent), ["com.apple.IntlDataCache.le.kbdx"])
        XCTAssertEqual(
            detected.first?.resolvingSymlinksInPath().path,
            staleFile.resolvingSymlinksInPath().path
        )

        let report = InputSourceDoctor.repairStaleSandboxCaches(
            containersDirectory: tmpRoot,
            skipRunningApps: false,
            requireRegistered: false
        )
        XCTAssertEqual(report.staleFilesFound, 1)
        XCTAssertEqual(report.removedFiles, 1)
        XCTAssertEqual(report.failedRemovals, 0)
        XCTAssertFalse(FileManager.default.fileExists(atPath: staleFile.path))
        XCTAssertTrue(FileManager.default.fileExists(atPath: freshFile.path))
        XCTAssertTrue(FileManager.default.fileExists(atPath: symlinkTarget.path))
    }

    /// Drives a full stream with `<` as Backspace through `InputSessionManager`.
    private static func driveTextWithBackspace(
        _ session: InputSessionManager,
        input: String,
        smartBilingual: Bool = true
    ) -> String {
        var screen: [UInt16] = []
        let isVni = (session.inputMethod == .vni)
        let applyAction: (SessionAction, Character?) -> Void = { act, fallbackChar in
            switch act {
            case .replace(let bs, let text):
                if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                screen.append(contentsOf: text.utf16)
            case .commit(let bs, let text, _):
                if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                screen.append(contentsOf: text.utf16)
            case .passThrough:
                if let fc = fallbackChar {
                    screen.append(contentsOf: String(fc).utf16)
                }
            case .consumed, .reset:
                break
            }
        }

        for ch in input {
            if ch == "<" {
                let act = session.handleBackspace()
                switch act {
                case .replace(let bs, let text):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .reset, .passThrough:
                    if !screen.isEmpty { screen.removeLast() }
                case .commit(let bs, let text, _):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .consumed:
                    break
                }
                continue
            }
            let isWordChar = ch.isLetter || (isVni && ch.isASCII && ch.isNumber && session.isComposing)
            if !isWordChar {
                let act = session.commitWord(
                    smartBilingualEnabled: smartBilingual,
                    boundaryChar: ch
                )
                applyAction(act, nil)
                screen.append(contentsOf: String(ch).utf16)
            } else {
                let act = session.handleCharacter(ch)
                applyAction(act, ch)
            }
        }
        if session.isComposing {
            let act = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: nil)
            applyAction(act, nil)
        }
        return String(utf16CodeUnits: screen, count: screen.count)
    }

    func testPostSpaceEnglishSuffixDoesNotResurrectRejectedVietnamese() {
        // wingosen #248: `down` + Space + BS + `s` must produce `downs`, never `dớn`,
        // while incomplete/Vietnamese words still reopen cleanly after Space + BS.
        let cases: [(name: String, inline: Bool, input: String, expected: String)] = [
            ("down + s (inline ON)", true, "down <s ", "downs "),
            ("down + s (inline OFF)", false, "down <s ", "downs "),
            ("test + s (inline ON)", true, "test <s ", "tests "),
            ("list + s (inline ON)", true, "list <s ", "lists "),
            ("post + s (inline ON)", true, "post <s ", "posts "),
            ("nguoif + w still recovers Vietnamese", true, "nguoif <w ", "người "),
            ("viet + ej still recovers Vietnamese", true, "viet <ej ", "việt "),
            ("ddaay + s still modifies Vietnamese", true, "ddaay <s ", "đấy "),
        ]
        for tc in cases {
            let session = InputSessionManager()
            session.setGrammarProfile(.senFlex)
            session.setInputMethod(.telex)
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = tc.inline
            let actual = Self.driveTextWithBackspace(session, input: tc.input, smartBilingual: true)
            XCTAssertEqual(actual, tc.expected, "Failed case '\(tc.name)'")
        }
    }

    func testPostSpaceAccidentalToneRearmAfterBackspace() {
        // VietTelex #227: typing Space too early, typing a stray tone key (`s`/`f`), then pressing
        // Backspace twice and retyping the tone key must re-arm the prior Vietnamese word.
        let cases: [(name: String, input: String, expected: String)] = [
            ("thaay + Space + s + BS + BS + s -> thấy", "thaay s<<s ", "thấy "),
            ("nhuw + Space + f + BS + BS + f -> nhừ", "nhuw f<<f ", "nhừ "),
            ("thaay + Space + sx + BS*3 + s -> thấy", "thaay sx<<<s ", "thấy "),
            ("3-char next word does not re-arm prior word", "thaay abc<<<<s ", "thâys "),
        ]
        for tc in cases {
            let session = InputSessionManager()
            session.setGrammarProfile(.senFlex)
            session.setInputMethod(.telex)
            session.setSmartBilingualEnabled(true)
            session.inlineBilingualEnabled = true
            let actual = Self.driveTextWithBackspace(session, input: tc.input, smartBilingual: true)
            XCTAssertEqual(actual, tc.expected, "Failed case '\(tc.name)'")
        }
    }

    func testOfficeCommunSearchClassifiedAsBrowser() {
        // VietTelex #226: WebKit-based browser `com.officecommun.search` must route as a browser app.
        XCTAssertTrue(ClientAdapter.isBrowserApp(bundleIdentifier: "com.officecommun.search"))
        XCTAssertTrue(ClientAdapter.isBrowserApp(bundleIdentifier: "COM.OFFICECOMMUN.SEARCH"))
    }
}
