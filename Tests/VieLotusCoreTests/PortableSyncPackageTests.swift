import XCTest
@testable import VieLotusCore

final class PortableSyncPackageTests: XCTestCase {
    func testEncodeDecodeAllEightLanguagesAndQuickPhrasesRoundTrip() throws {
        let suite = "PortableSyncRoundTrip.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }

        let srcMacro = MacroEngine(
            initialMacros: ["dc": "được", "hn": "Hà Nội"],
            initialEnglishMacros: ["omw": "On my way!"],
            initialSpanishMacros: ["pfv": "por favor"],
            initialPortugueseMacros: ["obg": "Obrigado!"],
            initialFrenchMacros: ["bjr": "Bonjour !"],
            initialGermanMacros: ["mfg": "Mit freundlichen Grüßen,"],
            initialIndonesianMacros: ["mksh": "Terima kasih banyak!"],
            initialItalianMacros: ["grz": "Grazie mille!"],
            autoSaveToDisk: false
        )
        let srcQuick = QuickPhraseStore(defaults: defaults)
        srcQuick.updatePhrase(forID: "r1_0", newPhrase: "Xin chào từ macOS!", colorTag: .peach, language: .vietnamese)
        srcQuick.updatePhrase(forID: "r1_0", newPhrase: "Hello from macOS!", colorTag: .sky, language: .english)
        srcQuick.updatePhrase(forID: "r1_0", newPhrase: "¡Hola desde macOS!", colorTag: .sage, language: .spanish)
        srcQuick.updatePhrase(forID: "r1_0", newPhrase: "Ciao da macOS!", colorTag: .lavender, language: .italian)

        let pkg = SenBoardPortableSyncPackage.exportCurrent(
            sourcePlatform: "macos",
            macroEngine: srcMacro,
            quickPhraseStore: srcQuick
        )
        let jsonData = try pkg.encodeJSONData()
        let decoded = try SenBoardPortableSyncPackage.decodeJSONData(jsonData)
        XCTAssertEqual(decoded.schemaVersion, 1)
        XCTAssertEqual(decoded.sourcePlatform, "macos")

        let dstSuite = "PortableSyncDst.\(UUID().uuidString)"
        let dstDefaults = UserDefaults(suiteName: dstSuite)!
        defer { dstDefaults.removePersistentDomain(forName: dstSuite) }

        let dstMacro = MacroEngine(
            initialMacros: ["cu": "giữ nguyên"],
            initialEnglishMacros: [:],
            initialSpanishMacros: [:],
            initialPortugueseMacros: [:],
            initialFrenchMacros: [:],
            initialGermanMacros: [:],
            initialIndonesianMacros: [:],
            initialItalianMacros: [:],
            autoSaveToDisk: false
        )
        let dstQuick = QuickPhraseStore(defaults: dstDefaults)

        let summary = decoded.apply(to: dstMacro, quickPhraseStore: dstQuick, mode: .merge)
        XCTAssertEqual(summary.sourcePlatform, "macos")
        XCTAssertEqual(summary.macrosByLanguage[.vietnamese], 2)
        XCTAssertEqual(summary.macrosByLanguage[.italian], 1)
        // Merge mode preserves existing non-colliding entries while adding imported entries
        XCTAssertEqual(dstMacro.getAllMacros(language: .vietnamese)["cu"], "giữ nguyên")
        XCTAssertEqual(dstMacro.getAllMacros(language: .vietnamese)["dc"], "được")
        XCTAssertEqual(dstMacro.getAllMacros(language: .english)["omw"], "On my way!")
        XCTAssertEqual(dstMacro.getAllMacros(language: .spanish)["pfv"], "por favor")
        XCTAssertEqual(dstMacro.getAllMacros(language: .portuguese)["obg"], "Obrigado!")
        XCTAssertEqual(dstMacro.getAllMacros(language: .french)["bjr"], "Bonjour !")
        XCTAssertEqual(dstMacro.getAllMacros(language: .german)["mfg"], "Mit freundlichen Grüßen,")
        XCTAssertEqual(dstMacro.getAllMacros(language: .indonesian)["mksh"], "Terima kasih banyak!")
        XCTAssertEqual(dstMacro.getAllMacros(language: .italian)["grz"], "Grazie mille!")

        XCTAssertEqual(dstQuick.loadRows(language: .vietnamese)[0][0].phrase, "Xin chào từ macOS!")
        XCTAssertEqual(dstQuick.loadRows(language: .vietnamese)[0][0].colorTag, .peach)
        XCTAssertEqual(dstQuick.loadRows(language: .english)[0][0].phrase, "Hello from macOS!")
        XCTAssertEqual(dstQuick.loadRows(language: .spanish)[0][0].colorTag, .sage)
        XCTAssertEqual(dstQuick.loadRows(language: .italian)[0][0].colorTag, .lavender)

        // Replace mode drops prior non-present keys
        _ = decoded.apply(to: dstMacro, quickPhraseStore: dstQuick, mode: .replace)
        XCTAssertNil(dstMacro.getAllMacros(language: .vietnamese)["cu"])
        XCTAssertEqual(dstMacro.getAllMacros(language: .vietnamese)["hn"], "Hà Nội")
    }

    func testDecodeErrorsAndValidation() {
        XCTAssertThrowsError(try SenBoardPortableSyncPackage.decodeJSONData(Data())) { err in
            XCTAssertEqual(err as? PortableSyncError, .emptyPayload)
        }
        XCTAssertThrowsError(try SenBoardPortableSyncPackage.decodeJSONData(Data("{bad json".utf8))) { err in
            XCTAssertEqual(err as? PortableSyncError, .invalidJSON)
        }
        let wrongVersion = Data(#"{"schemaVersion": 99}"#.utf8)
        XCTAssertThrowsError(try SenBoardPortableSyncPackage.decodeJSONData(wrongVersion)) { err in
            XCTAssertEqual(err as? PortableSyncError, .unsupportedSchemaVersion(99))
        }
    }
}
