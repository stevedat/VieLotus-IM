// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#if !os(Android)
import Foundation

public enum PortableSyncMergeMode: String, CaseIterable, Sendable {
    case merge
    case replace
}

public enum PortableSyncError: Error, LocalizedError, Equatable {
    case emptyPayload
    case invalidJSON
    case unsupportedSchemaVersion(Int)

    public var errorDescription: String? {
        switch self {
        case .emptyPayload:
            return "Tệp đồng bộ SenBoard trống."
        case .invalidJSON:
            return "Tệp đồng bộ SenBoard không hợp lệ."
        case .unsupportedSchemaVersion(let version):
            return "Phiên bản tệp đồng bộ (\(version)) chưa được hỗ trợ."
        }
    }
}

public struct PortableSyncImportSummary: Equatable, Sendable {
    public let macrosByLanguage: [MacroLanguage: Int]
    public let totalMacrosApplied: Int
    public let quickPhrasesUpdated: Int
    public let sourcePlatform: String

    public init(
        macrosByLanguage: [MacroLanguage: Int],
        totalMacrosApplied: Int,
        quickPhrasesUpdated: Int,
        sourcePlatform: String
    ) {
        self.macrosByLanguage = macrosByLanguage
        self.totalMacrosApplied = totalMacrosApplied
        self.quickPhrasesUpdated = quickPhrasesUpdated
        self.sourcePlatform = sourcePlatform
    }
}

/// Wire-compatible, 100% offline `.senviet.json` (schema v1) codec in `VieLotusCore` (MIT-clean)
/// for syncing 8-language Text Shortcuts (Macros) and Quick Phrases symmetrically between
/// Desktop (macOS, Windows, Linux) and Mobile (iOS, Android).
public struct SenBoardPortableSyncPackage: Codable, Equatable, Sendable {
    public static let currentSchemaVersion = 1
    public static let supportedSchemaVersions: ClosedRange<Int> = 1...2

    public struct PreferencesPayload: Codable, Equatable, Sendable {
        public var defaultTypingLanguage: String
        public var enabledTypingLanguages: [String]?
        public var inputMethod: String
        public var languageLayoutVariants: [String: String]?
        public var showNumberRow: Bool
        public var showCommaKey: Bool
        public var smartBilingual: Bool
        public var extendedTelexW: Bool?
        public var modernOrthography: Bool?
        public var wordSuggestions: Bool
        public var autoCorrect: Bool
        public var autoCap: Bool
        public var periodShortcut: Bool
        public var macroEnabled: Bool
        public var genZMode: Bool
        public var glideTyping: Bool
        public var hapticEnabled: Bool
        public var autoDarkTheme: Bool
        public var themeKey: String
        public var uiLanguage: String

        public init(
            defaultTypingLanguage: String = "vi",
            enabledTypingLanguages: [String]? = nil,
            inputMethod: String = "telex",
            languageLayoutVariants: [String: String]? = nil,
            showNumberRow: Bool = false,
            showCommaKey: Bool = false,
            smartBilingual: Bool = true,
            extendedTelexW: Bool? = nil,
            modernOrthography: Bool? = nil,
            wordSuggestions: Bool = true,
            autoCorrect: Bool = true,
            autoCap: Bool = true,
            periodShortcut: Bool = true,
            macroEnabled: Bool = false,
            genZMode: Bool = false,
            glideTyping: Bool = false,
            hapticEnabled: Bool = false,
            autoDarkTheme: Bool = true,
            themeKey: String = "system_auto",
            uiLanguage: String = "auto"
        ) {
            self.defaultTypingLanguage = defaultTypingLanguage
            self.enabledTypingLanguages = enabledTypingLanguages
            self.inputMethod = inputMethod
            self.languageLayoutVariants = languageLayoutVariants
            self.showNumberRow = showNumberRow
            self.showCommaKey = showCommaKey
            self.smartBilingual = smartBilingual
            self.extendedTelexW = extendedTelexW
            self.modernOrthography = modernOrthography
            self.wordSuggestions = wordSuggestions
            self.autoCorrect = autoCorrect
            self.autoCap = autoCap
            self.periodShortcut = periodShortcut
            self.macroEnabled = macroEnabled
            self.genZMode = genZMode
            self.glideTyping = glideTyping
            self.hapticEnabled = hapticEnabled
            self.autoDarkTheme = autoDarkTheme
            self.themeKey = themeKey
            self.uiLanguage = uiLanguage
        }
    }

    public struct MacrosPayload: Codable, Equatable, Sendable {
        public var vi: [String: String]
        public var en: [String: String]
        public var es: [String: String]
        public var pt: [String: String]
        public var fr: [String: String]
        public var de: [String: String]
        public var id: [String: String]
        public var it: [String: String]

        enum CodingKeys: String, CodingKey {
            case vi, en, es, pt, fr, de, id, it
        }

        public init(
            vi: [String: String] = [:],
            en: [String: String] = [:],
            es: [String: String] = [:],
            pt: [String: String] = [:],
            fr: [String: String] = [:],
            de: [String: String] = [:],
            id: [String: String] = [:],
            it: [String: String] = [:]
        ) {
            self.vi = vi
            self.en = en
            self.es = es
            self.pt = pt
            self.fr = fr
            self.de = de
            self.id = id
            self.it = it
        }

        public init(from decoder: Decoder) throws {
            let c = try decoder.container(keyedBy: CodingKeys.self)
            self.vi = try c.decodeIfPresent([String: String].self, forKey: .vi) ?? [:]
            self.en = try c.decodeIfPresent([String: String].self, forKey: .en) ?? [:]
            self.es = try c.decodeIfPresent([String: String].self, forKey: .es) ?? [:]
            self.pt = try c.decodeIfPresent([String: String].self, forKey: .pt) ?? [:]
            self.fr = try c.decodeIfPresent([String: String].self, forKey: .fr) ?? [:]
            self.de = try c.decodeIfPresent([String: String].self, forKey: .de) ?? [:]
            self.id = try c.decodeIfPresent([String: String].self, forKey: .id) ?? [:]
            self.it = try c.decodeIfPresent([String: String].self, forKey: .it) ?? [:]
        }

        public func map(for language: MacroLanguage) -> [String: String] {
            switch language {
            case .vietnamese: return vi
            case .english: return en
            case .spanish: return es
            case .portuguese: return pt
            case .french: return fr
            case .german: return de
            case .indonesian: return id
            case .italian: return it
            }
        }
    }

    public struct QuickPhrasePayloadItem: Codable, Equatable, Sendable {
        public var id: String
        public var phrase: String
        public var colorTag: String

        public init(id: String, phrase: String, colorTag: String = "none") {
            self.id = id
            self.phrase = phrase
            self.colorTag = colorTag
        }
    }

    public struct QuickPhrasesPayload: Codable, Equatable, Sendable {
        public var vi: [[QuickPhrasePayloadItem]]
        public var en: [[QuickPhrasePayloadItem]]
        public var es: [[QuickPhrasePayloadItem]]
        public var pt: [[QuickPhrasePayloadItem]]
        public var fr: [[QuickPhrasePayloadItem]]
        public var de: [[QuickPhrasePayloadItem]]
        public var id: [[QuickPhrasePayloadItem]]
        public var it: [[QuickPhrasePayloadItem]]

        enum CodingKeys: String, CodingKey {
            case vi, en, es, pt, fr, de, id, it
        }

        public init(
            vi: [[QuickPhrasePayloadItem]] = [],
            en: [[QuickPhrasePayloadItem]] = [],
            es: [[QuickPhrasePayloadItem]] = [],
            pt: [[QuickPhrasePayloadItem]] = [],
            fr: [[QuickPhrasePayloadItem]] = [],
            de: [[QuickPhrasePayloadItem]] = [],
            id: [[QuickPhrasePayloadItem]] = [],
            it: [[QuickPhrasePayloadItem]] = []
        ) {
            self.vi = vi
            self.en = en
            self.es = es
            self.pt = pt
            self.fr = fr
            self.de = de
            self.id = id
            self.it = it
        }

        public init(from decoder: Decoder) throws {
            let c = try decoder.container(keyedBy: CodingKeys.self)
            self.vi = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .vi) ?? []
            self.en = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .en) ?? []
            self.es = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .es) ?? []
            self.pt = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .pt) ?? []
            self.fr = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .fr) ?? []
            self.de = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .de) ?? []
            self.id = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .id) ?? []
            self.it = try c.decodeIfPresent([[QuickPhrasePayloadItem]].self, forKey: .it) ?? []
        }

        public func rows(for language: QuickPhraseLanguage) -> [[QuickPhrasePayloadItem]] {
            switch language {
            case .vietnamese: return vi
            case .english: return en
            case .spanish: return es
            case .portuguese: return pt
            case .french: return fr
            case .german: return de
            case .indonesian: return id
            case .italian: return it
            }
        }
    }

    public struct MemoryReminderPayload: Codable, Equatable, Sendable {
        public var enabled: Bool
        public var text: String
        public var icon: String
        public var counterMode: String
        public var anchorEpochSeconds: Int64
        public var showPhotoAvatar: Bool
        public var motionMode: String
        public var companionStyle: String
        public var idleDelaySeconds: Int

        public init(
            enabled: Bool = false,
            text: String = "Nhớ uống nước nhé 💧",
            icon: String = "📌",
            counterMode: String = "none",
            anchorEpochSeconds: Int64 = 0,
            showPhotoAvatar: Bool = true,
            motionMode: String = "static_bar",
            companionStyle: String = "photo_avatar",
            idleDelaySeconds: Int = 5
        ) {
            self.enabled = enabled
            self.text = text
            self.icon = icon
            self.counterMode = counterMode
            self.anchorEpochSeconds = anchorEpochSeconds
            self.showPhotoAvatar = showPhotoAvatar
            self.motionMode = motionMode
            self.companionStyle = companionStyle
            self.idleDelaySeconds = idleDelaySeconds
        }
    }

    public var schemaVersion: Int
    public var exportedAtEpochSeconds: Int64
    public var sourcePlatform: String
    public var preferences: PreferencesPayload
    public var macros: MacrosPayload
    public var quickPhrases: QuickPhrasesPayload
    public var memoryReminder: MemoryReminderPayload

    enum CodingKeys: String, CodingKey {
        case schemaVersion
        case exportedAtEpochSeconds
        case sourcePlatform
        case preferences
        case macros
        case quickPhrases
        case memoryReminder
    }

    public init(
        schemaVersion: Int = SenBoardPortableSyncPackage.currentSchemaVersion,
        exportedAtEpochSeconds: Int64,
        sourcePlatform: String = "macos",
        preferences: PreferencesPayload = PreferencesPayload(),
        macros: MacrosPayload,
        quickPhrases: QuickPhrasesPayload,
        memoryReminder: MemoryReminderPayload = MemoryReminderPayload()
    ) {
        self.schemaVersion = schemaVersion
        self.exportedAtEpochSeconds = exportedAtEpochSeconds
        self.sourcePlatform = sourcePlatform
        self.preferences = preferences
        self.macros = macros
        self.quickPhrases = quickPhrases
        self.memoryReminder = memoryReminder
    }

    public init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        self.schemaVersion = try c.decode(Int.self, forKey: .schemaVersion)
        self.exportedAtEpochSeconds = try c.decodeIfPresent(Int64.self, forKey: .exportedAtEpochSeconds) ?? 0
        self.sourcePlatform = try c.decodeIfPresent(String.self, forKey: .sourcePlatform) ?? "unknown"
        self.preferences = try c.decodeIfPresent(PreferencesPayload.self, forKey: .preferences) ?? PreferencesPayload()
        self.macros = try c.decodeIfPresent(MacrosPayload.self, forKey: .macros) ?? MacrosPayload()
        self.quickPhrases = try c.decodeIfPresent(QuickPhrasesPayload.self, forKey: .quickPhrases) ?? QuickPhrasesPayload()
        self.memoryReminder = try c.decodeIfPresent(MemoryReminderPayload.self, forKey: .memoryReminder) ?? MemoryReminderPayload()
    }

    public static func exportCurrent(
        sourcePlatform: String = "macos",
        macroEngine: MacroEngine = .shared,
        quickPhraseStore: QuickPhraseStore = .shared,
        preferences: PreferencesPayload = PreferencesPayload(),
        now: Date = Date()
    ) -> SenBoardPortableSyncPackage {
        func encodeQuickRows(_ lang: QuickPhraseLanguage) -> [[QuickPhrasePayloadItem]] {
            quickPhraseStore.loadRows(language: lang).map { row in
                row.map { QuickPhrasePayloadItem(id: $0.id, phrase: $0.phrase, colorTag: $0.colorTag.rawValue) }
            }
        }

        let macrosPayload = MacrosPayload(
            vi: macroEngine.getAllMacros(language: .vietnamese),
            en: macroEngine.getAllMacros(language: .english),
            es: macroEngine.getAllMacros(language: .spanish),
            pt: macroEngine.getAllMacros(language: .portuguese),
            fr: macroEngine.getAllMacros(language: .french),
            de: macroEngine.getAllMacros(language: .german),
            id: macroEngine.getAllMacros(language: .indonesian),
            it: macroEngine.getAllMacros(language: .italian)
        )

        let quickPayload = QuickPhrasesPayload(
            vi: encodeQuickRows(.vietnamese),
            en: encodeQuickRows(.english),
            es: encodeQuickRows(.spanish),
            pt: encodeQuickRows(.portuguese),
            fr: encodeQuickRows(.french),
            de: encodeQuickRows(.german),
            id: encodeQuickRows(.indonesian),
            it: encodeQuickRows(.italian)
        )

        return SenBoardPortableSyncPackage(
            schemaVersion: currentSchemaVersion,
            exportedAtEpochSeconds: Int64(now.timeIntervalSince1970),
            sourcePlatform: sourcePlatform,
            preferences: preferences,
            macros: macrosPayload,
            quickPhrases: quickPayload,
            memoryReminder: MemoryReminderPayload()
        )
    }

    public func encodeJSONData() throws -> Data {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        return try encoder.encode(self)
    }

    public static func decodeJSONData(_ data: Data) throws -> SenBoardPortableSyncPackage {
        guard !data.isEmpty else { throw PortableSyncError.emptyPayload }
        let decoded: SenBoardPortableSyncPackage
        do {
            decoded = try JSONDecoder().decode(SenBoardPortableSyncPackage.self, from: data)
        } catch {
            throw PortableSyncError.invalidJSON
        }
        guard Self.supportedSchemaVersions.contains(decoded.schemaVersion) else {
            throw PortableSyncError.unsupportedSchemaVersion(decoded.schemaVersion)
        }
        return decoded
    }

    @discardableResult
    public func apply(
        to macroEngine: MacroEngine = .shared,
        quickPhraseStore: QuickPhraseStore = .shared,
        mode: PortableSyncMergeMode = .merge
    ) -> PortableSyncImportSummary {
        var countsByLanguage: [MacroLanguage: Int] = [:]
        var totalMacros = 0

        for language in MacroLanguage.allCases {
            let incoming = macros.map(for: language)
            var cleaned: [String: String] = [:]
            for (k, v) in incoming {
                let ck = k.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
                let cv = v.trimmingCharacters(in: .whitespacesAndNewlines)
                if !ck.isEmpty && !cv.isEmpty {
                    cleaned[ck] = cv
                }
            }
            guard !cleaned.isEmpty else {
                countsByLanguage[language] = 0
                continue
            }
            switch mode {
            case .merge:
                let mergedCount = macroEngine.mergeMacros(cleaned, language: language)
                countsByLanguage[language] = mergedCount
                totalMacros += mergedCount
            case .replace:
                macroEngine.replaceAllMacros(cleaned, language: language)
                countsByLanguage[language] = cleaned.count
                totalMacros += cleaned.count
            }
        }

        var phraseUpdates = 0
        for phraseLanguage in QuickPhraseLanguage.allCases {
            let rows = quickPhrases.rows(for: phraseLanguage)
            for row in rows {
                for item in row {
                    let trimmed = item.phrase.trimmingCharacters(in: .whitespacesAndNewlines)
                    guard !trimmed.isEmpty else { continue }
                    let tag = QuickPhraseColorTag(rawValue: item.colorTag) ?? .none
                    quickPhraseStore.updatePhrase(
                        forID: item.id,
                        newPhrase: trimmed,
                        colorTag: tag,
                        language: phraseLanguage
                    )
                    phraseUpdates += 1
                }
            }
        }

        return PortableSyncImportSummary(
            macrosByLanguage: countsByLanguage,
            totalMacrosApplied: totalMacros,
            quickPhrasesUpdated: phraseUpdates,
            sourcePlatform: sourcePlatform
        )
    }
}
#endif
