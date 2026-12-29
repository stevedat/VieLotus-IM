import XCTest
@testable import VieLotusCore

final class MacroEngineTests: XCTestCase {
    override func setUp() {
        super.setUp()
        MacroEngine.shared.resetToDefaults()
        MacroEngine.shared.isEnabled = true
    }

    func testNewSessionDoesNotExpandUntilEnabledAndCanDisableAgain() {
        let session = InputSessionManager()
        session.smartBilingualEnabled = false
        session.macroEngine = MacroEngine(initialMacros: ["hn": "Hà Nội"])
        XCTAssertFalse(session.macroEnabled)
        func commit() -> String {
            for ch in "hn" { _ = session.handleCharacter(ch) }
            if case let .commit(_, text, _) = session.commitWord(smartBilingualEnabled: false, boundaryChar: " ") { return text }
            return ""
        }
        XCTAssertEqual(commit(), "hn")
        session.macroEnabled = true
        XCTAssertEqual(commit(), "Hà Nội")
        session.macroEnabled = false
        XCTAssertEqual(commit(), "hn")
    }

    func testDefaultMacroLookups() {
        let engine = MacroEngine.shared
        // "vn" and single-letter "k" must remain unexpanded by default to preserve .vn domains, standalone letters, and code identifiers
        XCTAssertNil(engine.lookup(word: "vn"))
        XCTAssertNil(engine.lookup(word: "k"))
        XCTAssertEqual(engine.lookup(word: "sg"), "Sài Gòn")
        XCTAssertEqual(engine.lookup(word: "hn"), "Hà Nội")
        XCTAssertEqual(engine.lookup(word: "dc"), "được")
        XCTAssertEqual(engine.lookup(word: "ko"), "không")
        XCTAssertEqual(engine.lookup(word: "vs"), "với")
        XCTAssertEqual(engine.lookup(word: "ng"), "người")
    }

    func testCasePreservation() {
        let engine = MacroEngine.shared
        engine.setMacro(key: "vn", value: "Việt Nam")
        // All uppercase
        XCTAssertEqual(engine.lookup(word: "VN"), "VIỆT NAM")
        XCTAssertEqual(engine.lookup(word: "SG"), "SÀI GÒN")

        // Titlecase (Capital first letter)
        XCTAssertEqual(engine.lookup(word: "Vn"), "Việt Nam")
        XCTAssertEqual(engine.lookup(word: "Sg"), "Sài Gòn")

        // Lowercase
        XCTAssertEqual(engine.lookup(word: "vn"), "Việt Nam")
    }

    func testAddAndRemoveCustomMacro() {
        let engine = MacroEngine.shared
        XCTAssertNil(engine.lookup(word: "agl"))

        engine.setMacro(key: "agl", value: "Apple Global Logistics")
        XCTAssertEqual(engine.lookup(word: "agl"), "Apple Global Logistics")
        XCTAssertEqual(engine.lookup(word: "AGL"), "APPLE GLOBAL LOGISTICS")

        engine.removeMacro(key: "agl")
        XCTAssertNil(engine.lookup(word: "agl"))
    }

    func testDisabledMacroReturnsNil() {
        let engine = MacroEngine.shared
        XCTAssertNotNil(engine.lookup(word: "sg"))

        engine.isEnabled = false
        XCTAssertNil(engine.lookup(word: "sg"))
        XCTAssertNil(engine.lookup(word: "SG"))
    }

    func testJSONExportAndImport() throws {
        let engine = MacroEngine(initialMacros: [
            "t1": "Test One",
            "t2": "Test Two"
        ])

        let data = try engine.exportJSON()
        XCTAssertFalse(data.isEmpty)

        let newEngine = MacroEngine(initialMacros: [:])
        XCTAssertNil(newEngine.lookup(word: "t1"))

        try newEngine.importJSON(data: data)
        XCTAssertEqual(newEngine.lookup(word: "t1"), "Test One")
        XCTAssertEqual(newEngine.lookup(word: "t2"), "Test Two")
    }

    func testInputSessionManagerMacroCommit() {
        let session = InputSessionManager()
        session.setInputMethod(.telex)
        session.macroEnabled = true

        // 1. Default behavior: "vn" must remain "vn" without unsolicited expansion
        _ = session.handleCharacter("v")
        _ = session.handleCharacter("n")
        XCTAssertTrue(session.isComposing)
        let defaultVnAction = session.commitWord(smartBilingualEnabled: true)
        if case .commit(let backspaces, let text, let isOverride) = defaultVnAction {
            XCTAssertEqual(text, "vn")
            XCTAssertEqual(backspaces, 2)
            XCTAssertFalse(isOverride)
        } else {
            XCTFail("Expected .commit action for default vn, got \(defaultVnAction)")
        }

        // 2. When user explicitly configures "vn" -> "Việt Nam":
        MacroEngine.shared.setMacro(key: "vn", value: "Việt Nam")

        // Type "v" "n" standalone
        _ = session.handleCharacter("v")
        _ = session.handleCharacter("n")
        XCTAssertTrue(session.isComposing)

        // Commit word with macro enabled
        let action = session.commitWord(smartBilingualEnabled: true)
        if case .commit(let backspaces, let text, let isOverride) = action {
            XCTAssertEqual(text, "Việt Nam")
            XCTAssertEqual(backspaces, 2)
            XCTAssertTrue(isOverride)
        } else {
            XCTFail("Expected .commit action, got \(action)")
        }

        // Test uppercase "V" "N"
        _ = session.handleCharacter("V")
        _ = session.handleCharacter("N")
        let actionUpper = session.commitWord(smartBilingualEnabled: true)
        if case .commit(let backspaces, let text, let isOverride) = actionUpper {
            XCTAssertEqual(text, "VIỆT NAM")
            XCTAssertEqual(backspaces, 2)
            XCTAssertTrue(isOverride)
        } else {
            XCTFail("Expected .commit action, got \(actionUpper)")
        }

        // Test when macro disabled
        session.macroEnabled = false
        _ = session.handleCharacter("v")
        _ = session.handleCharacter("n")
        let actionDisabled = session.commitWord(smartBilingualEnabled: true)
        if case .commit(_, let text, _) = actionDisabled {
            XCTAssertEqual(text, "vn")
        } else {
            XCTFail("Expected .commit action, got \(actionDisabled)")
        }

        // Test transformed macro keys: "ddc" -> "đc" -> "được"
        session.macroEnabled = true
        _ = session.handleCharacter("d")
        _ = session.handleCharacter("d")
        _ = session.handleCharacter("c")
        let actionDdc = session.commitWord(smartBilingualEnabled: true)
        if case .commit(let backspaces, let text, let isOverride) = actionDdc {
            XCTAssertEqual(text, "được")
            XCTAssertEqual(backspaces, 2)
            XCTAssertTrue(isOverride)
        } else {
            XCTFail("Expected .commit action for ddc -> được, got \(actionDdc)")
        }

        // Test "sddt" -> "sđt" -> "số điện thoại"
        _ = session.handleCharacter("s")
        _ = session.handleCharacter("d")
        _ = session.handleCharacter("d")
        _ = session.handleCharacter("t")
        let actionSddt = session.commitWord(smartBilingualEnabled: true)
        if case .commit(let backspaces, let text, let isOverride) = actionSddt {
            XCTAssertEqual(text, "số điện thoại")
            XCTAssertEqual(backspaces, 3)
            XCTAssertTrue(isOverride)
        } else {
            XCTFail("Expected .commit action for sddt -> số điện thoại, got \(actionSddt)")
        }
    }

    func testMacroEntriesSortedList() {
        let engine = MacroEngine(initialMacros: [
            "hn": "Hà Nội",
            "sg": "Sài Gòn",
            "abc": "ABC Group"
        ])
        let entries = engine.getMacroEntries()
        XCTAssertEqual(entries.count, 3)
        XCTAssertEqual(entries[0].key, "abc")
        XCTAssertEqual(entries[0].value, "ABC Group")
        XCTAssertEqual(entries[1].key, "hn")
        XCTAssertEqual(entries[2].key, "sg")
    }

    func testSaveAndLoadDiskPersistence() throws {
        let tempDir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tempDir) }
        let tempFileURL = tempDir.appendingPathComponent("macros.json")

        let engine1 = MacroEngine(initialMacros: [
            "hn": "Hà Nội",
            "sg": "Sài Gòn"
        ], storageURL: tempFileURL, autoSaveToDisk: false)

        try engine1.saveToDisk(url: tempFileURL)
        XCTAssertTrue(FileManager.default.fileExists(atPath: tempFileURL.path))

        let engine2 = MacroEngine(initialMacros: [:], storageURL: tempFileURL, autoSaveToDisk: false)
        XCTAssertNil(engine2.lookup(word: "hn"))
        let loaded = engine2.loadFromDisk(url: tempFileURL)
        XCTAssertTrue(loaded)
        XCTAssertEqual(engine2.lookup(word: "hn"), "Hà Nội")
        XCTAssertEqual(engine2.lookup(word: "sg"), "Sài Gòn")
    }

    func testAutoSaveOnSetAndRemove() throws {
        let tempDir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tempDir) }
        let tempFileURL = tempDir.appendingPathComponent("macros.json")

        let engine = MacroEngine(initialMacros: [:], storageURL: tempFileURL, autoSaveToDisk: true)
        engine.setMacro(key: "dn", value: "Đà Nẵng")
        XCTAssertTrue(FileManager.default.fileExists(atPath: tempFileURL.path))

        let reader = MacroEngine(initialMacros: [:], storageURL: tempFileURL, autoSaveToDisk: false)
        XCTAssertTrue(reader.loadFromDisk())
        XCTAssertEqual(reader.lookup(word: "dn"), "Đà Nẵng")

        engine.removeMacro(key: "dn")
        XCTAssertTrue(reader.loadFromDisk())
        XCTAssertNil(reader.lookup(word: "dn"))
    }

    func testReloadFromDiskIfChanged() throws {
        let tempDir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tempDir) }
        let tempFileURL = tempDir.appendingPathComponent("macros.json")

        let engine = MacroEngine(initialMacros: ["k1": "v1"], storageURL: tempFileURL, autoSaveToDisk: false)
        try engine.saveToDisk(url: tempFileURL)
        engine.loadFromDisk(url: tempFileURL)

        // No change yet
        XCTAssertFalse(engine.reloadFromDiskIfChanged(url: tempFileURL))

        // Modify the file externally
        Thread.sleep(forTimeInterval: 0.05)
        let modifiedJSON = "{\"k1\":\"v1_updated\",\"k2\":\"v2\"}".data(using: .utf8)!
        try modifiedJSON.write(to: tempFileURL, options: .atomic)

        // Now reload should detect mtime change and succeed
        XCTAssertTrue(engine.reloadFromDiskIfChanged(url: tempFileURL))
        XCTAssertEqual(engine.lookup(word: "k1"), "v1_updated")
        XCTAssertEqual(engine.lookup(word: "k2"), "v2")
    }

    func testImportJSONReplaceAll() throws {
        let engine = MacroEngine(initialMacros: [
            "old": "Old Word",
            "keep": "Keep Word"
        ])
        let newData = "{\"new\":\"New Word\"}".data(using: .utf8)!
        try engine.importJSON(data: newData, replaceAll: true)

        XCTAssertNil(engine.lookup(word: "old"))
        XCTAssertNil(engine.lookup(word: "keep"))
        XCTAssertEqual(engine.lookup(word: "new"), "New Word")
    }

    func testNotificationPostedOnMacroChange() {
        let expectation = expectation(description: "macrosDidChangeNotification posted")
        let token = NotificationCenter.default.addObserver(
            forName: MacroEngine.macrosDidChangeNotification,
            object: nil,
            queue: .main
        ) { _ in
            expectation.fulfill()
        }
        defer { NotificationCenter.default.removeObserver(token) }

        let engine = MacroEngine(initialMacros: [:], autoSaveToDisk: false)
        engine.setMacro(key: "test", value: "Value")

        wait(for: [expectation], timeout: 1.0)
    }

    func testViEnMacroIsolationDiskPersistenceAndLiteralModeNoCrossLanguageBleed() throws {
        // 1. Default EN set is distinct, non-empty, and never collides with VI-only keys like "hue", "vs", "ko", "dc"
        XCTAssertFalse(MacroEngine.defaultEnglishMacros.isEmpty)
        XCTAssertEqual(MacroEngine.defaultEnglishMacros["omw"], "On my way!")
        XCTAssertNil(MacroEngine.defaultEnglishMacros["hue"])
        XCTAssertNil(MacroEngine.defaultEnglishMacros["vs"])
        XCTAssertNil(MacroEngine.defaultEnglishMacros["ko"])
        XCTAssertNil(MacroEngine.defaultEnglishMacros["dc"])

        // 2. Separate VI and EN storage files & isolated mutations/resets
        let tempDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("MacroViEnTest_\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tempDir) }
        let viURL = tempDir.appendingPathComponent("macros.json")
        let enURL = tempDir.appendingPathComponent("macros_en.json")

        let engine = MacroEngine(storageURL: viURL, englishStorageURL: enURL, autoSaveToDisk: true)
        engine.setMacro(key: "testvi", value: "Kiểm thử Việt", language: .vietnamese)
        engine.setMacro(key: "testen", value: "English Test", language: .english)

        XCTAssertEqual(engine.lookup(word: "testvi", language: .vietnamese), "Kiểm thử Việt")
        XCTAssertNil(engine.lookup(word: "testvi", language: .english))
        XCTAssertEqual(engine.lookup(word: "testen", language: .english), "English Test")
        XCTAssertNil(engine.lookup(word: "testen", language: .vietnamese))
        XCTAssertEqual(engine.lookup(word: "OMW", language: .english), "ON MY WAY!")
        XCTAssertEqual(engine.lookup(word: "Asap", language: .english), "As soon as possible")

        // Reloading from disk restores both files independently
        let reader = MacroEngine(
            initialMacros: [:],
            initialEnglishMacros: [:],
            storageURL: viURL,
            englishStorageURL: enURL,
            autoSaveToDisk: false
        )
        XCTAssertTrue(reader.reloadAllFromDiskIfChanged())
        XCTAssertEqual(reader.lookup(word: "testvi", language: .vietnamese), "Kiểm thử Việt")
        XCTAssertEqual(reader.lookup(word: "testen", language: .english), "English Test")

        // Resetting EN preserves VI customizations
        engine.resetToDefaults(language: .english)
        XCTAssertNil(engine.lookup(word: "testen", language: .english))
        XCTAssertEqual(engine.lookup(word: "omw", language: .english), "On my way!")
        XCTAssertEqual(engine.lookup(word: "testvi", language: .vietnamese), "Kiểm thử Việt")

        // 3. InputSessionManager: ABC/EN literal mode expands ONLY English macros and NEVER bleeds Vietnamese macros
        let session = InputSessionManager()
        session.macroEnabled = true
        session.macroEngine = engine

        // In ABC/EN literal mode: "hue", "vs", "ko", "dc" must remain untouched English/raw words
        session.literalOverrideEnabled = true
        for word in ["hue", "vs", "ko", "dc"] {
            session.reset()
            for ch in word { _ = session.handleCharacter(ch) }
            let action = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
            switch action {
            case .commit(_, let committed, _):
                XCTAssertEqual(committed, word, "VI macro must not bleed into ABC/EN mode for '\(word)'")
            case .replace(_, let replacement):
                XCTAssertEqual(replacement, word, "VI macro must not bleed into ABC/EN mode for '\(word)'")
            default:
                break
            }
        }

        // In ABC/EN literal mode: English shortcut "omw" expands cleanly
        session.reset()
        for ch in "omw" { _ = session.handleCharacter(ch) }
        let enAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = enAction {
            XCTAssertEqual(replacement, "On my way!")
        } else if case .commit(_, let committed, _) = enAction {
            XCTAssertEqual(committed, "On my way!")
        } else {
            XCTFail("Expected English macro expansion for 'omw', got \(enAction)")
        }

        // In VI mode: "hue" expands to Vietnamese macro while English-only "omw" does NOT expand
        session.literalOverrideEnabled = false
        session.reset()
        for ch in "hue" { _ = session.handleCharacter(ch) }
        let viAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = viAction {
            XCTAssertEqual(replacement, "Thừa Thiên Huế")
        } else if case .commit(_, let committed, _) = viAction {
            XCTAssertEqual(committed, "Thừa Thiên Huế")
        } else {
            XCTFail("Expected Vietnamese macro expansion for 'hue', got \(viAction)")
        }

        session.reset()
        for ch in "omw" { _ = session.handleCharacter(ch) }
        let viOmwAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        switch viOmwAction {
        case .replace(_, let replacement):
            XCTAssertNotEqual(replacement, "On my way!")
        case .commit(_, let committed, _):
            XCTAssertNotEqual(committed, "On my way!")
        default:
            break
        }
    }

    func testConcurrentReadWriteAndPropertyAccessThreadSafety() {
        let engine = MacroEngine(initialMacros: ["hn": "Hà Nội", "sg": "Sài Gòn"], autoSaveToDisk: false)
        let group = DispatchGroup()
        let queue = DispatchQueue(label: "org.vielotus.tests.macro.concurrent", attributes: .concurrent)

        for worker in 0..<8 {
            group.enter()
            queue.async {
                defer { group.leave() }
                for iteration in 0..<250 {
                    let key = "k\(worker)_\(iteration % 16)"
                    if iteration % 5 == 0 {
                        engine.isEnabled = (iteration % 10 != 0)
                        _ = engine.isEnabled
                        _ = engine.autoSaveToDisk
                        _ = engine.userDefinedKeys
                    } else if iteration % 3 == 0 {
                        engine.setMacro(key: key, value: "Val \(iteration)")
                    } else if iteration % 7 == 0 {
                        engine.removeMacro(key: key)
                    } else {
                        _ = engine.lookup(word: "hn")
                        _ = engine.lookup(word: key)
                        _ = engine.getAllMacros()
                    }
                }
            }
        }

        XCTAssertEqual(group.wait(timeout: .now() + 5.0), .success)
        engine.isEnabled = true
        XCTAssertEqual(engine.lookup(word: "hn"), "Hà Nội")
    }

    func testSpanishAndPortugueseMacrosAreIsolatedAndExpandViaLanguageOverride() {
        XCTAssertEqual(MacroEngine.defaultSpanishMacros.count, 16)
        XCTAssertEqual(MacroEngine.defaultPortugueseMacros.count, 18)

        let tempDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("vielotus-macro-4lang-\(UUID().uuidString)", isDirectory: true)
        try? FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tempDir) }

        let baseURL = tempDir.appendingPathComponent("macros.json")
        let engine = MacroEngine(storageURL: baseURL, autoSaveToDisk: true)
        engine.setMacro(key: "custom_es", value: "¡Vale perfecto!", language: .spanish)
        engine.setMacro(key: "custom_pt", value: "Com certeza!", language: .portuguese)

        XCTAssertEqual(engine.lookup(word: "pfv", language: .spanish), "por favor")
        XCTAssertEqual(engine.lookup(word: "custom_es", language: .spanish), "¡Vale perfecto!")
        XCTAssertNil(engine.lookup(word: "pfv", language: .vietnamese))
        XCTAssertNil(engine.lookup(word: "custom_es", language: .portuguese))

        XCTAssertEqual(engine.lookup(word: "obg", language: .portuguese), "Obrigado!")
        XCTAssertEqual(engine.lookup(word: "custom_pt", language: .portuguese), "Com certeza!")
        XCTAssertNil(engine.lookup(word: "obg", language: .spanish))
        XCTAssertNil(engine.lookup(word: "omw", language: .spanish))

        // Reload in a fresh instance sharing baseURL and verify disk persistence isolation
        let reloaded = MacroEngine(autoLoadFromDisk: true, storageURL: baseURL, autoSaveToDisk: false)
        XCTAssertTrue(reloaded.loadFromDisk(language: .spanish))
        XCTAssertTrue(reloaded.loadFromDisk(language: .portuguese))
        XCTAssertEqual(reloaded.lookup(word: "custom_es", language: .spanish), "¡Vale perfecto!")
        XCTAssertEqual(reloaded.lookup(word: "custom_pt", language: .portuguese), "Com certeza!")

        // InputSessionManager respects macroLanguageOverride for ES and PT
        let session = InputSessionManager()
        session.macroEngine = engine
        session.macroEnabled = true
        session.literalOverrideEnabled = true

        session.macroLanguageOverride = .spanish
        session.reset()
        for ch in "pfv" { _ = session.handleCharacter(ch) }
        let esAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = esAction {
            XCTAssertEqual(replacement, "por favor")
        } else if case .commit(_, let committed, _) = esAction {
            XCTAssertEqual(committed, "por favor")
        } else {
            XCTFail("Expected Spanish macro expansion for 'pfv', got \(esAction)")
        }

        session.macroLanguageOverride = .portuguese
        session.reset()
        for ch in "obg" { _ = session.handleCharacter(ch) }
        let ptAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = ptAction {
            XCTAssertEqual(replacement, "Obrigado!")
        } else if case .commit(_, let committed, _) = ptAction {
            XCTAssertEqual(committed, "Obrigado!")
        } else {
            XCTFail("Expected Portuguese macro expansion for 'obg', got \(ptAction)")
        }
    }

    func testFrenchAndGermanMacroDefaultsPersistenceAndSessionOverride() {
        let baseURL = FileManager.default.temporaryDirectory.appendingPathComponent("MacroWave3_\(UUID().uuidString)")
        try? FileManager.default.createDirectory(at: baseURL, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: baseURL) }

        let engine = MacroEngine(autoLoadFromDisk: false, storageURL: baseURL, autoSaveToDisk: true)
        engine.isEnabled = true

        XCTAssertEqual(engine.lookup(word: "bjr", language: .french), "Bonjour !")
        XCTAssertEqual(engine.lookup(word: "mfg", language: .german), "Mit freundlichen Grüßen,")
        XCTAssertNil(engine.lookup(word: "mfg", language: .french))

        engine.setMacro(key: "sv", value: "SenBoard France", language: .french)
        engine.setMacro(key: "gr", value: "Schöne Grüße!", language: .german)

        let reloaded = MacroEngine(autoLoadFromDisk: true, storageURL: baseURL, autoSaveToDisk: false)
        XCTAssertTrue(reloaded.loadFromDisk(language: .french))
        XCTAssertTrue(reloaded.loadFromDisk(language: .german))
        XCTAssertEqual(reloaded.lookup(word: "sv", language: .french), "SenBoard France")
        XCTAssertEqual(reloaded.lookup(word: "gr", language: .german), "Schöne Grüße!")

        let session = InputSessionManager()
        session.macroEngine = engine
        session.macroEnabled = true
        session.literalOverrideEnabled = true

        session.macroLanguageOverride = .french
        session.reset()
        for ch in "bjr" { _ = session.handleCharacter(ch) }
        let frAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = frAction {
            XCTAssertEqual(replacement, "Bonjour !")
        } else if case .commit(_, let committed, _) = frAction {
            XCTAssertEqual(committed, "Bonjour !")
        } else {
            XCTFail("Expected French macro expansion for 'bjr', got \(frAction)")
        }

        session.macroLanguageOverride = .german
        session.reset()
        for ch in "mfg" { _ = session.handleCharacter(ch) }
        let deAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = deAction {
            XCTAssertEqual(replacement, "Mit freundlichen Grüßen,")
        } else if case .commit(_, let committed, _) = deAction {
            XCTAssertEqual(committed, "Mit freundlichen Grüßen,")
        } else {
            XCTFail("Expected German macro expansion for 'mfg', got \(deAction)")
        }
    }

    func testIndonesianAndItalianMacroDefaultsPersistenceAndSessionOverride() {
        let baseURL = FileManager.default.temporaryDirectory.appendingPathComponent("MacroWave4_\(UUID().uuidString)")
        try? FileManager.default.createDirectory(at: baseURL, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: baseURL) }

        let engine = MacroEngine(autoLoadFromDisk: false, storageURL: baseURL, autoSaveToDisk: true)
        engine.isEnabled = true

        XCTAssertEqual(engine.lookup(word: "mksh", language: .indonesian), "Terima kasih banyak!")
        XCTAssertEqual(engine.lookup(word: "grz", language: .italian), "Grazie mille!")
        XCTAssertNil(engine.lookup(word: "grz", language: .indonesian))

        engine.setMacro(key: "sb", value: "SenBoard ID", language: .indonesian)
        engine.setMacro(key: "ciao", value: "Ciao a tutti!", language: .italian)

        let reloaded = MacroEngine(autoLoadFromDisk: true, storageURL: baseURL, autoSaveToDisk: false)
        XCTAssertTrue(reloaded.loadFromDisk(language: .indonesian))
        XCTAssertTrue(reloaded.loadFromDisk(language: .italian))
        XCTAssertEqual(reloaded.lookup(word: "sb", language: .indonesian), "SenBoard ID")
        XCTAssertEqual(reloaded.lookup(word: "ciao", language: .italian), "Ciao a tutti!")

        let session = InputSessionManager()
        session.macroEngine = engine
        session.macroEnabled = true
        session.literalOverrideEnabled = true

        session.macroLanguageOverride = .indonesian
        session.reset()
        for ch in "mksh" { _ = session.handleCharacter(ch) }
        let idAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = idAction {
            XCTAssertEqual(replacement, "Terima kasih banyak!")
        } else if case .commit(_, let committed, _) = idAction {
            XCTAssertEqual(committed, "Terima kasih banyak!")
        } else {
            XCTFail("Expected Indonesian macro expansion for 'mksh', got \(idAction)")
        }

        session.macroLanguageOverride = .italian
        session.reset()
        for ch in "grz" { _ = session.handleCharacter(ch) }
        let itAction = session.commitWord(smartBilingualEnabled: true, boundaryChar: " ")
        if case .replace(_, let replacement) = itAction {
            XCTAssertEqual(replacement, "Grazie mille!")
        } else if case .commit(_, let committed, _) = itAction {
            XCTAssertEqual(committed, "Grazie mille!")
        } else {
            XCTFail("Expected Italian macro expansion for 'grz', got \(itAction)")
        }
    }

    func testVietnameseOneKeyMacroUndoAndNoReexpansionLoop() {
        let session = InputSessionManager()
        session.setInputMethod(.telex)
        session.smartBilingualEnabled = false
        session.macroEngine = MacroEngine(initialMacros: [
            "dc": "được",
            "tphcm": "TP. Hồ Chí Minh",
            "đc": "được"
        ])
        session.macroEnabled = true

        // 1. Space boundary: dc + ' ' -> "được " -> 1 Backspace restores "dc" (deletes 5 UTF-16 units)
        for ch in "dc" { _ = session.handleCharacter(ch) }
        let c1 = session.commitWord(smartBilingualEnabled: false, boundaryChar: " ")
        XCTAssertEqual(c1, .commit(backspaces: 2, text: "được", isOverride: true))
        XCTAssertEqual(session.pendingMacroUndo, PendingMacroUndo(rawKey: "dc", expandedText: "được", boundary: " "))

        let u1 = session.handleBackspace()
        XCTAssertEqual(u1, .replace(backspaces: "được ".utf16.count, text: "dc"))
        XCTAssertNil(session.pendingMacroUndo)
        XCTAssertFalse(session.isComposing, "Session must stay idle after macro undo so next Space does not re-expand")
        XCTAssertFalse(session.context.contains("được"), "Undoing a macro must pop its expanded text from session context")

        // Next Backspace after undo passes through natively (single-shot)
        XCTAssertEqual(session.handleBackspace(), .passThrough)

        // 2. Punctuation boundary: tphcm + ',' -> "TP. Hồ Chí Minh," -> 1 Backspace restores "tphcm"
        for ch in "tphcm" { _ = session.handleCharacter(ch) }
        let c2 = session.commitWord(smartBilingualEnabled: false, boundaryChar: ",")
        XCTAssertEqual(c2, .commit(backspaces: 5, text: "TP. Hồ Chí Minh", isOverride: true))
        let u2 = session.handleBackspace()
        XCTAssertEqual(u2, .replace(backspaces: "TP. Hồ Chí Minh,".utf16.count, text: "tphcm"))
        XCTAssertNil(session.pendingMacroUndo)

        // 3. Transformed macro key: ddc ("đc") + ' ' -> "được " -> 1 Backspace restores "đc"
        for ch in "ddc" { _ = session.handleCharacter(ch) }
        let c3 = session.commitWord(smartBilingualEnabled: false, boundaryChar: " ")
        XCTAssertEqual(c3, .commit(backspaces: 2, text: "được", isOverride: true))
        XCTAssertEqual(session.handleBackspace(), .replace(backspaces: "được ".utf16.count, text: "đc"))

        // 4. Typing another character disarms pending macro undo
        for ch in "dc" { _ = session.handleCharacter(ch) }
        _ = session.commitWord(smartBilingualEnabled: false, boundaryChar: " ")
        XCTAssertNotNil(session.pendingMacroUndo)
        _ = session.handleCharacter("a")
        XCTAssertNil(session.pendingMacroUndo)

        // 5. Enter / Tab boundaries must NOT arm macro undo
        session.reset()
        for ch in "dc" { _ = session.handleCharacter(ch) }
        _ = session.commitWord(smartBilingualEnabled: false, boundaryChar: "\n")
        XCTAssertNil(session.pendingMacroUndo)
        for ch in "dc" { _ = session.handleCharacter(ch) }
        _ = session.commitWord(smartBilingualEnabled: false, boundaryChar: "\t")
        XCTAssertNil(session.pendingMacroUndo)
    }
}
