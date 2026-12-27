// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation

/// Typing language namespace for shorthand macros so Vietnamese, English, Spanish, Portuguese, French, and German modes
/// each maintain their own defaults, user customizations, and storage files without cross-bleeding.
public enum MacroLanguage: String, Codable, CaseIterable, Sendable, Identifiable {
    case vietnamese = "vi"
    case english = "en"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"

    public var id: String { rawValue }

    public var shortBadge: String {
        switch self {
        case .vietnamese: return "VI"
        case .english: return "EN"
        case .spanish: return "ES"
        case .portuguese: return "PT"
        case .french: return "FR"
        case .german: return "DE"
        case .indonesian: return "ID"
        case .italian: return "IT"
        }
    }

    public var displayName: String {
        switch self {
        case .vietnamese: return "Tiếng Việt"
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        }
    }

    public func localizedDisplayName(isEnglishUI: Bool) -> String {
        switch self {
        case .vietnamese: return isEnglishUI ? "Vietnamese" : "Tiếng Việt"
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        }
    }
}

/// One macro entry item suitable for SwiftUI List/Table and data binding.
public struct MacroEntry: Identifiable, Equatable, Sendable {
    public var id: String { key }
    public let key: String
    public let value: String

    public init(key: String, value: String) {
        self.key = key
        self.value = value
    }
}

/// Thread-safe shorthand / macro replacement engine for Vietnamese, English, Spanish, Portuguese, French & German typing.
public final class MacroEngine: @unchecked Sendable {
    public static let shared = MacroEngine(autoLoadFromDisk: true)

    public static let macrosDidChangeNotification = Notification.Name("org.vielotus.inputmethod.macrosDidChange")

    private var macros: [String: String] = [:]
    private var englishMacros: [String: String] = [:]
    private var spanishMacros: [String: String] = [:]
    private var portugueseMacros: [String: String] = [:]
    private var frenchMacros: [String: String] = [:]
    private var germanMacros: [String: String] = [:]
    private var indonesianMacros: [String: String] = [:]
    private var italianMacros: [String: String] = [:]
    private var supplementaryShortcuts: [String: String] = [:]
    private var _userDefinedKeys: Set<String> = []
    private var _isEnabled: Bool = true
    private var _autoSaveToDisk: Bool = true
    private var _storageURL: URL?
    private var _englishStorageURL: URL?
    private var _spanishStorageURL: URL?
    private var _portugueseStorageURL: URL?
    private var _frenchStorageURL: URL?
    private var _germanStorageURL: URL?
    private var _indonesianStorageURL: URL?
    private var _italianStorageURL: URL?
    private var fileModificationDate: Date? = nil
    private var englishFileModificationDate: Date? = nil
    private var spanishFileModificationDate: Date? = nil
    private var portugueseFileModificationDate: Date? = nil
    private var frenchFileModificationDate: Date? = nil
    private var germanFileModificationDate: Date? = nil
    private var indonesianFileModificationDate: Date? = nil
    private var italianFileModificationDate: Date? = nil
    private let lock = NSLock()
    private static let userDefinedKeysDefaultsKey = "VieLotus_UserDefinedMacroKeys_v1"

    public var userDefinedKeys: Set<String> {
        lock.lock()
        defer { lock.unlock() }
        return _userDefinedKeys
    }

    public var isEnabled: Bool {
        get {
            lock.lock()
            defer { lock.unlock() }
            return _isEnabled
        }
        set {
            lock.lock()
            _isEnabled = newValue
            lock.unlock()
        }
    }

    public var autoSaveToDisk: Bool {
        get {
            lock.lock()
            defer { lock.unlock() }
            return _autoSaveToDisk
        }
        set {
            lock.lock()
            _autoSaveToDisk = newValue
            lock.unlock()
        }
    }

    public var storageURL: URL? {
        get {
            lock.lock()
            defer { lock.unlock() }
            return _storageURL
        }
        set {
            lock.lock()
            _storageURL = newValue
            lock.unlock()
        }
    }

    /// Returns `true` only when `macros` contains the legacy factory-seeded `"vn": "Việt Nam"` or `"k": "không"` entry
    /// AND the user has neither explicitly authored that key nor added custom macros to the dictionary.
    public static func isLegacyFactorySeededVNMacro(
        macros: [String: String],
        userDefinedKeys: Set<String> = []
    ) -> Bool {
        let hasLegacyVN = !userDefinedKeys.contains("vn") && macros["vn"] == "Việt Nam"
        let hasLegacyK = !userDefinedKeys.contains("k") && macros["k"] == "không"
        guard hasLegacyVN || hasLegacyK else {
            return false
        }
        for (k, v) in macros where k != "vn" && k != "k" {
            if Self.defaultMacros[k] != v {
                return false
            }
        }
        return !macros.isEmpty
    }

    public static let defaultMacros: [String: String] = [
        // Địa danh Việt Nam phổ biến (lưu ý: không mặc định "vn" -> "Việt Nam" hay chữ đơn "k" -> "không" để bảo toàn từ đơn / mã nguồn)
        "sg": "Sài Gòn",
        "hn": "Hà Nội",
        "dn": "Đà Nẵng",
        "hp": "Hải Phòng",
        "ct": "Cần Thơ",
        "dl": "Đà Lạt",
        "vt": "Vũng Tàu",
        "bd": "Bình Dương",
        "đn": "Đồng Nai",
        "qn": "Quảng Ninh",
        "hue": "Thừa Thiên Huế",
        "ntr": "Nha Trang",
        "hl": "Hạ Long",
        "hcm": "Hồ Chí Minh",
        "tphcm": "TP. Hồ Chí Minh",
        // Từ giao tiếp & đời sống
        "dc": "được",
        "đc": "được",
        "ko": "không",
        "vs": "với",
        "ng": "người",
        "ch": "chưa",
        "nt": "nhắn tin",
        "kb": "không biết",
        "tn": "thế nào",
        "bh": "bây giờ",
        "tc": "tất cả",
        // Từ công việc & văn phòng
        "cty": "công ty",
        "sđt": "số điện thoại",
        "sdt": "số điện thoại",
        "tk": "tài khoản",
        "kh": "khách hàng",
        "sp": "sản phẩm",
        "dv": "dịch vụ",
        "tg": "thời gian",
        "tt": "thông tin",
        "lh": "liên hệ",
        "kn": "kinh nghiệm",
        "pt": "phát triển",
        "nv": "nhân viên",
        "ql": "quản lý",
        "gd": "giám đốc"
    ]

    /// Curated zero-collision English text shortcuts (never collide with ordinary English words or common code keywords).
    public static let defaultEnglishMacros: [String: String] = [
        "omw": "On my way!",
        "brb": "Be right back",
        "tysm": "Thank you so much!",
        "tyvm": "Thank you very much!",
        "thx": "Thanks!",
        "yw": "You're welcome!",
        "pls": "please",
        "lmk": "Let me know",
        "fyi": "For your information",
        "asap": "as soon as possible",
        "wfh": "working from home",
        "eod": "end of day",
        "tbd": "to be determined",
        "idk": "I don't know",
        "imo": "in my opinion",
        "imho": "in my humble opinion",
        "tbh": "to be honest",
        "ttyl": "Talk to you later",
        "hbd": "Happy birthday!",
        "nvm": "Never mind"
    ]

    public static let defaultSpanishMacros: [String: String] = [
        "xq": "porque",
        "pq": "porque",
        "tmb": "también",
        "pfv": "por favor",
        "grcs": "¡Muchas gracias!",
        "ntp": "no te preocupes",
        "qtl": "¿Qué tal?",
        "dnd": "¿dónde?",
        "cnd": "cuando",
        "dsp": "después",
        "msj": "mensaje",
        "hlv": "¡Hasta luego!",
        "bns": "¡Buenas!",
        "bds": "¡Buenos días!",
        "bts": "¡Buenas tardes!",
        "fcm": "¡Feliz cumpleaños!"
    ]

    public static let defaultPortugueseMacros: [String: String] = [
        "vc": "você",
        "vcs": "vocês",
        "pq": "porque",
        "tbm": "também",
        "pfv": "por favor",
        "obg": "Obrigado!",
        "blz": "Beleza!",
        "tdb": "Tudo bem?",
        "qnd": "quando",
        "dps": "depois",
        "fds": "fim de semana",
        "bjs": "Beijos!",
        "flw": "Falou!",
        "cmg": "comigo",
        "hj": "hoje",
        "agr": "agora",
        "mto": "muito",
        "tmj": "Tamo junto!"
    ]

    public static let defaultFrenchMacros: [String: String] = [
        "bjr": "Bonjour !",
        "bsr": "Bonsoir !",
        "mrc": "Merci beaucoup !",
        "stp": "s'il te plaît",
        "svp": "s'il vous plaît",
        "bcp": "beaucoup",
        "tkt": "t'inquiète pas",
        "dcr": "D'accord !",
        "rdv": "rendez-vous",
        "ajd": "aujourd'hui",
        "bnt": "bientôt",
        "pdt": "pendant",
        "prq": "pourquoi",
        "qdn": "Quoi de neuf ?",
        "cdlt": "Cordialement,",
        "jtm": "Je t'aime"
    ]

    public static let defaultGermanMacros: [String: String] = [
        "mfg": "Mit freundlichen Grüßen,",
        "lg": "Liebe Grüße,",
        "vg": "Viele Grüße,",
        "glg": "Ganz liebe Grüße,",
        "bzw": "beziehungsweise",
        "ggf": "gegebenenfalls",
        "evtl": "eventuell",
        "vllt": "vielleicht",
        "eigtl": "eigentlich",
        "kp": "kein Problem",
        "mmn": "meiner Meinung nach",
        "bspw": "beispielsweise",
        "usw": "und so weiter",
        "dke": "Danke schön!",
        "gw": "Herzlichen Glückwunsch!",
        "bg": "Bis gleich!"
    ]

    public static let defaultIndonesianMacros: [String: String] = [
        "yg": "yang",
        "dg": "dengan",
        "dgn": "dengan",
        "utk": "untuk",
        "tdk": "tidak",
        "bgt": "banget",
        "bkn": "bukan",
        "sdh": "sudah",
        "blm": "belum",
        "lg": "lagi",
        "jd": "jadi",
        "krn": "karena",
        "makasih": "Terima kasih!",
        "mksh": "Terima kasih banyak!",
        "otw": "Sedang di jalan!",
        "slmt": "Selamat pagi!"
    ]

    public static let defaultItalianMacros: [String: String] = [
        "cmq": "comunque",
        "xke": "perché",
        "xche": "perché",
        "grz": "Grazie mille!",
        "pfr": "per favore",
        "nn": "non",
        "qlc": "qualcosa",
        "qnd": "quando",
        "dp": "dopo",
        "tt": "tutto",
        "msg": "messaggio",
        "tel": "telefono",
        "app": "appena posso",
        "okg": "Ok, grazie!",
        "bg": "Buongiorno!",
        "bs": "Buonasera!"
    ]

    public static func defaultMacros(for language: MacroLanguage) -> [String: String] {
        switch language {
        case .vietnamese: return defaultMacros
        case .english: return defaultEnglishMacros
        case .spanish: return defaultSpanishMacros
        case .portuguese: return defaultPortugueseMacros
        case .french: return defaultFrenchMacros
        case .german: return defaultGermanMacros
        case .indonesian: return defaultIndonesianMacros
        case .italian: return defaultItalianMacros
        }
    }

    /// Default path for Vietnamese `macros.json` (App Group on iOS, Application Support on macOS).
    public static var defaultStorageURL: URL? {
        #if os(iOS)
        if let containerURL = FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: "group.com.vietlotus.keyboard") {
            return containerURL.appendingPathComponent("macros.json")
        }
        #endif
        guard let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first else {
            return nil
        }
        return support.appendingPathComponent("VieLotusIM", isDirectory: true).appendingPathComponent("macros.json")
    }

    /// Default path for English `macros_en.json` beside `macros.json`.
    public static var defaultEnglishStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_en.json")
    }

    /// Default path for Spanish `macros_es.json` beside `macros.json`.
    public static var defaultSpanishStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_es.json")
    }

    /// Default path for Portuguese `macros_pt.json` beside `macros.json`.
    public static var defaultPortugueseStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_pt.json")
    }

    /// Default path for French `macros_fr.json` beside `macros.json`.
    public static var defaultFrenchStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_fr.json")
    }

    /// Default path for German `macros_de.json` beside `macros.json`.
    public static var defaultGermanStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_de.json")
    }

    /// Default path for Indonesian `macros_id.json` beside `macros.json`.
    public static var defaultIndonesianStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_id.json")
    }

    /// Default filename for a language's macro JSON file.
    public static func storageFileName(for language: MacroLanguage) -> String {
        switch language {
        case .vietnamese: return "macros.json"
        case .english: return "macros_en.json"
        case .spanish: return "macros_es.json"
        case .portuguese: return "macros_pt.json"
        case .french: return "macros_fr.json"
        case .german: return "macros_de.json"
        case .indonesian: return "macros_id.json"
        case .italian: return "macros_it.json"
        }
    }

    /// Default path for the given `language` macro JSON file.
    public static func defaultStorageURL(for language: MacroLanguage) -> URL? {
        switch language {
        case .vietnamese: return defaultStorageURL
        case .english: return defaultEnglishStorageURL
        case .spanish: return defaultSpanishStorageURL
        case .portuguese: return defaultPortugueseStorageURL
        case .french: return defaultFrenchStorageURL
        case .german: return defaultGermanStorageURL
        case .indonesian: return defaultIndonesianStorageURL
        case .italian: return defaultItalianStorageURL
        }
    }

    /// Default path for Italian `macros_it.json` beside `macros.json`.
    public static var defaultItalianStorageURL: URL? {
        defaultStorageURL?.deletingLastPathComponent().appendingPathComponent("macros_it.json")
    }

    private func resolvedStorageURL(explicit url: URL?, language: MacroLanguage) -> URL? {
        if let url {
            return url
        }
        if language == .vietnamese {
            return storageURL ?? Self.defaultStorageURL
        }
        lock.lock()
        let customForLang: URL?
        let defaultURL: URL?
        let suffix: String
        switch language {
        case .vietnamese:
            customForLang = nil
            defaultURL = Self.defaultStorageURL
            suffix = ""
        case .english:
            customForLang = _englishStorageURL
            defaultURL = Self.defaultEnglishStorageURL
            suffix = "en"
        case .spanish:
            customForLang = _spanishStorageURL
            defaultURL = Self.defaultSpanishStorageURL
            suffix = "es"
        case .portuguese:
            customForLang = _portugueseStorageURL
            defaultURL = Self.defaultPortugueseStorageURL
            suffix = "pt"
        case .french:
            customForLang = _frenchStorageURL
            defaultURL = Self.defaultFrenchStorageURL
            suffix = "fr"
        case .german:
            customForLang = _germanStorageURL
            defaultURL = Self.defaultGermanStorageURL
            suffix = "de"
        case .indonesian:
            customForLang = _indonesianStorageURL
            defaultURL = Self.defaultIndonesianStorageURL
            suffix = "id"
        case .italian:
            customForLang = _italianStorageURL
            defaultURL = Self.defaultItalianStorageURL
            suffix = "it"
        }
        let customVi = _storageURL
        lock.unlock()

        if let customForLang {
            return customForLang
        }
        if let customVi {
            let baseName = customVi.deletingPathExtension().lastPathComponent
            let ext = customVi.pathExtension.isEmpty ? "json" : customVi.pathExtension
            return customVi.deletingLastPathComponent().appendingPathComponent("\(baseName)_\(suffix).\(ext)")
        }
        return defaultURL
    }

    private static var isRunningTests: Bool {
        ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] != nil || NSClassFromString("XCTestCase") != nil
    }

    public init(
        initialMacros: [String: String]? = nil,
        initialEnglishMacros: [String: String]? = nil,
        initialSpanishMacros: [String: String]? = nil,
        initialPortugueseMacros: [String: String]? = nil,
        initialFrenchMacros: [String: String]? = nil,
        initialGermanMacros: [String: String]? = nil,
        initialIndonesianMacros: [String: String]? = nil,
        initialItalianMacros: [String: String]? = nil,
        autoLoadFromDisk: Bool = false,
        storageURL: URL? = nil,
        englishStorageURL: URL? = nil,
        spanishStorageURL: URL? = nil,
        portugueseStorageURL: URL? = nil,
        frenchStorageURL: URL? = nil,
        germanStorageURL: URL? = nil,
        indonesianStorageURL: URL? = nil,
        italianStorageURL: URL? = nil,
        autoSaveToDisk: Bool? = nil
    ) {
        self._storageURL = storageURL
        self._englishStorageURL = englishStorageURL
        self._spanishStorageURL = spanishStorageURL
        self._portugueseStorageURL = portugueseStorageURL
        self._frenchStorageURL = frenchStorageURL
        self._germanStorageURL = germanStorageURL
        self._indonesianStorageURL = indonesianStorageURL
        self._italianStorageURL = italianStorageURL
        self._autoSaveToDisk = autoSaveToDisk ?? (Self.isRunningTests ? false : true)

        func resolvedDict(_ initial: [String: String]?, _ language: MacroLanguage, _ fallback: [String: String]) -> [String: String] {
            if let initial { return initial }
            return fallback
        }

        self.macros = resolvedDict(initialMacros, .vietnamese, Self.defaultMacros)
        self.englishMacros = resolvedDict(initialEnglishMacros, .english, Self.defaultEnglishMacros)
        self.spanishMacros = resolvedDict(initialSpanishMacros, .spanish, Self.defaultSpanishMacros)
        self.portugueseMacros = resolvedDict(initialPortugueseMacros, .portuguese, Self.defaultPortugueseMacros)
        self.frenchMacros = resolvedDict(initialFrenchMacros, .french, Self.defaultFrenchMacros)
        self.germanMacros = resolvedDict(initialGermanMacros, .german, Self.defaultGermanMacros)
        self.indonesianMacros = resolvedDict(initialIndonesianMacros, .indonesian, Self.defaultIndonesianMacros)
        self.italianMacros = resolvedDict(initialItalianMacros, .italian, Self.defaultItalianMacros)

        if autoLoadFromDisk && !Self.isRunningTests {
            if initialMacros == nil { _ = self.loadFromDisk(language: .vietnamese) }
            if initialEnglishMacros == nil { _ = self.loadFromDisk(language: .english) }
            if initialSpanishMacros == nil { _ = self.loadFromDisk(language: .spanish) }
            if initialPortugueseMacros == nil { _ = self.loadFromDisk(language: .portuguese) }
            if initialFrenchMacros == nil { _ = self.loadFromDisk(language: .french) }
            if initialGermanMacros == nil { _ = self.loadFromDisk(language: .german) }
            if initialIndonesianMacros == nil { _ = self.loadFromDisk(language: .indonesian) }
            if initialItalianMacros == nil { _ = self.loadFromDisk(language: .italian) }
        }
    }

    /// Unlocked accessor to the storage dictionary for `language`.
    private func dictionaryUnlocked(for language: MacroLanguage) -> [String: String] {
        switch language {
        case .vietnamese: return macros
        case .english: return englishMacros
        case .spanish: return spanishMacros
        case .portuguese: return portugueseMacros
        case .french: return frenchMacros
        case .german: return germanMacros
        case .indonesian: return indonesianMacros
        case .italian: return italianMacros
        }
    }

    /// Unlocked mutator to replace the storage dictionary for `language`.
    private func setDictionaryUnlocked(_ newDict: [String: String], for language: MacroLanguage) {
        switch language {
        case .vietnamese: macros = newDict
        case .english: englishMacros = newDict
        case .spanish: spanishMacros = newDict
        case .portuguese: portugueseMacros = newDict
        case .french: frenchMacros = newDict
        case .german: germanMacros = newDict
        case .indonesian: indonesianMacros = newDict
        case .italian: italianMacros = newDict
        }
    }

    private func fileModDateUnlocked(for language: MacroLanguage) -> Date? {
        switch language {
        case .vietnamese: return fileModificationDate
        case .english: return englishFileModificationDate
        case .spanish: return spanishFileModificationDate
        case .portuguese: return portugueseFileModificationDate
        case .french: return frenchFileModificationDate
        case .german: return germanFileModificationDate
        case .indonesian: return indonesianFileModificationDate
        case .italian: return italianFileModificationDate
        }
    }

    private func setFileModDateUnlocked(_ date: Date?, for language: MacroLanguage) {
        switch language {
        case .vietnamese: fileModificationDate = date
        case .english: englishFileModificationDate = date
        case .spanish: spanishFileModificationDate = date
        case .portuguese: portugueseFileModificationDate = date
        case .french: frenchFileModificationDate = date
        case .german: germanFileModificationDate = date
        case .indonesian: indonesianFileModificationDate = date
        case .italian: italianFileModificationDate = date
        }
    }

    /// Returns true when shorthand macro expansion must be suppressed due to technical context
    /// (e.g. `.vn`, `google.com.vn`, `https://vn`, `vn.example.com`, `user@vn`, `file_vn.txt`, `vn()`).
    public static func isTechnicalDelimiter(_ char: Character) -> Bool {
        return ".:/@_-#\\=$~`0123456789".contains(char)
    }

    public static func shouldSuppressMacroExpansion(
        precededByTechnicalDelimiter: Bool,
        boundaryChar: Character?
    ) -> Bool {
        if precededByTechnicalDelimiter {
            return true
        }
        if let boundary = boundaryChar {
            if isTechnicalDelimiter(boundary) || "([{<".contains(boundary) {
                return true
            }
        }
        return false
    }

    /// Looks up a shorthand key for `language` and returns the expanded value with intelligent case adaptation.
    public func lookup(word: String, language: MacroLanguage = .vietnamese) -> String? {
        guard !word.isEmpty else { return nil }

        lock.lock()
        defer { lock.unlock() }
        guard _isEnabled else { return nil }

        let activeDict = dictionaryUnlocked(for: language)

        // 1. Direct match
        if let direct = activeDict[word] {
            return direct
        }

        // 2. Case-insensitive lookup with casing transformation (user/default macros take precedence over supplementary system lexicon)
        let lowerKey = word.lowercased()
        guard let expansion = activeDict[lowerKey] ?? supplementaryShortcuts[lowerKey] else { return nil }

        // All-uppercase word (e.g. "VN" -> "VIỆT NAM", "OMW" -> "ON MY WAY!")
        if word == word.uppercased() && word.count >= 2 {
            return expansion.uppercased()
        }

        // Titlecase word (e.g. "Vn" -> "Việt Nam", "Asap" -> "As soon as possible")
        if let first = word.first, first.isUppercase {
            return expansion.prefix(1).uppercased() + expansion.dropFirst()
        }

        return expansion
    }

    /// Updates in-memory supplementary system shortcuts (e.g. from iOS `requestSupplementaryLexicon`),
    /// keeping only valid ASCII-letter shortcuts (`count >= 2`) whose expansion differs from the shortcut
    /// and never overwriting or persisting into `macros.json`.
    public func updateSupplementaryShortcuts(_ entries: [(userInput: String, documentText: String)]) {
        var filtered: [String: String] = [:]
        for entry in entries {
            let rawInput = entry.userInput.trimmingCharacters(in: .whitespacesAndNewlines)
            let rawOutput = entry.documentText.trimmingCharacters(in: .whitespacesAndNewlines)
            let lowerInput = rawInput.lowercased()
            guard lowerInput.count >= 2,
                  !rawOutput.isEmpty,
                  lowerInput != rawOutput.lowercased(),
                  lowerInput.unicodeScalars.allSatisfy({ ($0.value >= 97 && $0.value <= 122) }) else {
                continue
            }
            filtered[lowerInput] = rawOutput
        }
        lock.lock()
        supplementaryShortcuts = filtered
        lock.unlock()
    }

    /// Sets or updates a macro shorthand for the given language set.
    public func setMacro(key: String, value: String, language: MacroLanguage = .vietnamese) {
        let cleanKey = key.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        let cleanVal = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !cleanKey.isEmpty && !cleanVal.isEmpty else { return }

        lock.lock()
        var target = dictionaryUnlocked(for: language)
        target[cleanKey] = cleanVal
        setDictionaryUnlocked(target, for: language)
        if language == .vietnamese {
            _userDefinedKeys.insert(cleanKey)
        }
        let currentKeys = Array(_userDefinedKeys)
        let currentStorageURL = _storageURL
        let shouldAutoSave = _autoSaveToDisk
        lock.unlock()

        if language == .vietnamese && currentStorageURL == nil && !Self.isRunningTests {
            UserDefaults.standard.set(currentKeys, forKey: Self.userDefinedKeysDefaultsKey)
        }

        NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
        if shouldAutoSave {
            try? saveToDisk(language: language)
        }
    }

    /// Removes a macro shorthand for the given language set.
    public func removeMacro(key: String, language: MacroLanguage = .vietnamese) {
        let cleanKey = key.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        lock.lock()
        var target = dictionaryUnlocked(for: language)
        let removed = target.removeValue(forKey: cleanKey) != nil
        if removed {
            setDictionaryUnlocked(target, for: language)
        }
        if language == .vietnamese {
            _userDefinedKeys.remove(cleanKey)
        }
        let currentKeys = Array(_userDefinedKeys)
        let currentStorageURL = _storageURL
        let shouldAutoSave = _autoSaveToDisk
        lock.unlock()

        if language == .vietnamese && currentStorageURL == nil && !Self.isRunningTests {
            UserDefaults.standard.set(currentKeys, forKey: Self.userDefinedKeysDefaultsKey)
        }

        if removed {
            NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
            if shouldAutoSave {
                try? saveToDisk(language: language)
            }
        }
    }

    /// Retrieves a snapshot of all active macros for the given language set.
    public func getAllMacros(language: MacroLanguage = .vietnamese) -> [String: String] {
        lock.lock()
        defer { lock.unlock() }
        return dictionaryUnlocked(for: language)
    }

    /// Returns all macro entries for the given language set sorted alphabetically by shorthand key.
    public func getMacroEntries(language: MacroLanguage = .vietnamese) -> [MacroEntry] {
        lock.lock()
        defer { lock.unlock() }
        let source = dictionaryUnlocked(for: language)
        return source.map { MacroEntry(key: $0.key, value: $0.value) }
            .sorted { $0.key.localizedStandardCompare($1.key) == .orderedAscending }
    }

    /// Merges incoming shortcuts into the existing dictionary for `language` (overwriting collisions, preserving others).
    /// Returns the number of cleaned non-empty entries merged.
    @discardableResult
    public func mergeMacros(_ incoming: [String: String], language: MacroLanguage = .vietnamese) -> Int {
        var cleanedCount = 0
        lock.lock()
        var target = dictionaryUnlocked(for: language)
        for (rawKey, rawValue) in incoming {
            let cleanKey = rawKey.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            let cleanVal = rawValue.trimmingCharacters(in: .whitespacesAndNewlines)
            guard !cleanKey.isEmpty, !cleanVal.isEmpty else { continue }
            target[cleanKey] = cleanVal
            if language == .vietnamese && Self.defaultMacros[cleanKey] != cleanVal {
                _userDefinedKeys.insert(cleanKey)
            }
            cleanedCount += 1
        }
        if cleanedCount > 0 {
            setDictionaryUnlocked(target, for: language)
        }
        let currentKeys = Array(_userDefinedKeys)
        let currentStorageURL = _storageURL
        let shouldAutoSave = _autoSaveToDisk
        lock.unlock()

        if cleanedCount > 0 {
            if language == .vietnamese && currentStorageURL == nil && !Self.isRunningTests {
                UserDefaults.standard.set(currentKeys, forKey: Self.userDefinedKeysDefaultsKey)
            }
            NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
            if shouldAutoSave {
                try? saveToDisk(language: language)
            }
        }
        return cleanedCount
    }

    /// Replaces the entire macro dictionary for the given language set.
    public func replaceAllMacros(_ newMacros: [String: String], language: MacroLanguage = .vietnamese) {
        lock.lock()
        setDictionaryUnlocked(newMacros, for: language)
        let shouldAutoSave = _autoSaveToDisk
        lock.unlock()

        NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
        if shouldAutoSave {
            try? saveToDisk(language: language)
        }
    }

    /// Resets macros for the given language set to its standard factory defaults.
    public func resetToDefaults(language: MacroLanguage = .vietnamese) {
        lock.lock()
        setDictionaryUnlocked(Self.defaultMacros(for: language), for: language)
        if language == .vietnamese {
            supplementaryShortcuts.removeAll()
            _userDefinedKeys.removeAll()
        }
        let currentStorageURL = _storageURL
        let shouldAutoSave = _autoSaveToDisk
        lock.unlock()

        if language == .vietnamese && currentStorageURL == nil && !Self.isRunningTests {
            UserDefaults.standard.removeObject(forKey: Self.userDefinedKeysDefaultsKey)
        }

        NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
        if shouldAutoSave {
            try? saveToDisk(language: language)
        }
    }

    /// Exports macros dictionary for the given language set to JSON Data.
    public func exportJSON(language: MacroLanguage = .vietnamese) throws -> Data {
        lock.lock()
        let copy = dictionaryUnlocked(for: language)
        lock.unlock()
        return try JSONSerialization.data(withJSONObject: copy, options: [.prettyPrinted, .sortedKeys])
    }

    /// Imports macros from JSON Data into the given language set.
    public func importJSON(data: Data, replaceAll: Bool = false, language: MacroLanguage = .vietnamese) throws {
        guard let obj = try JSONSerialization.jsonObject(with: data) as? [String: String] else {
            throw NSError(domain: "MacroEngine", code: 1, userInfo: [NSLocalizedDescriptionKey: "Invalid macro JSON format"])
        }
        lock.lock()
        var target = replaceAll ? [:] : dictionaryUnlocked(for: language)
        if replaceAll && language == .vietnamese {
            _userDefinedKeys.removeAll()
        }
        for (k, v) in obj {
            let cleanK = k.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            let cleanV = v.trimmingCharacters(in: .whitespacesAndNewlines)
            if !cleanK.isEmpty && !cleanV.isEmpty {
                target[cleanK] = cleanV
                if language == .vietnamese && Self.defaultMacros[cleanK] != cleanV {
                    _userDefinedKeys.insert(cleanK)
                }
            }
        }
        setDictionaryUnlocked(target, for: language)
        let currentKeys = Array(_userDefinedKeys)
        let currentStorageURL = _storageURL
        let shouldAutoSave = _autoSaveToDisk
        lock.unlock()

        if language == .vietnamese && currentStorageURL == nil && !Self.isRunningTests {
            UserDefaults.standard.set(currentKeys, forKey: Self.userDefinedKeysDefaultsKey)
        }

        NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
        if shouldAutoSave {
            try? saveToDisk(language: language)
        }
    }

    /// Loads macros for the given language set from disk. Returns true if successfully read from file.
    @discardableResult
    public func loadFromDisk(url: URL? = nil, language: MacroLanguage = .vietnamese) -> Bool {
        let targetURL = resolvedStorageURL(explicit: url, language: language)
        guard let targetURL = targetURL, FileManager.default.fileExists(atPath: targetURL.path) else {
            return false
        }
        do {
            let data = try Data(contentsOf: targetURL)
            let attrs = try? FileManager.default.attributesOfItem(atPath: targetURL.path)
            let mtime = attrs?[.modificationDate] as? Date

            guard let obj = try JSONSerialization.jsonObject(with: data) as? [String: String] else {
                return false
            }
            lock.lock()
            var newMacros: [String: String] = [:]
            for (k, v) in obj {
                let cleanK = k.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
                let cleanVal = v.trimmingCharacters(in: .whitespacesAndNewlines)
                if !cleanK.isEmpty && !cleanVal.isEmpty {
                    newMacros[cleanK] = cleanVal
                }
            }
            var didMigrateLegacyDefaultVN = false
            if language == .vietnamese {
                if url == nil && _storageURL == nil && !Self.isRunningTests {
                    if let savedUserKeys = UserDefaults.standard.stringArray(forKey: Self.userDefinedKeysDefaultsKey) {
                        _userDefinedKeys.formUnion(savedUserKeys)
                    }
                }
                let migrationKey = "VieLotus_DidMigrateDefaultVNMacro_v2"
                let shouldCheckMigration = (url == nil && _storageURL == nil && !Self.isRunningTests)
                    ? !UserDefaults.standard.bool(forKey: migrationKey)
                    : true
                if shouldCheckMigration {
                    if url == nil && _storageURL == nil && !Self.isRunningTests {
                        UserDefaults.standard.set(true, forKey: migrationKey)
                    }
                    if Self.isLegacyFactorySeededVNMacro(macros: newMacros, userDefinedKeys: _userDefinedKeys) {
                        if !_userDefinedKeys.contains("vn") {
                            newMacros.removeValue(forKey: "vn")
                        }
                        if !_userDefinedKeys.contains("k") {
                            newMacros.removeValue(forKey: "k")
                        }
                        didMigrateLegacyDefaultVN = true
                    }
                }
            }
            setDictionaryUnlocked(newMacros, for: language)
            setFileModDateUnlocked(mtime, for: language)
            lock.unlock()

            if didMigrateLegacyDefaultVN {
                try? saveToDisk(url: targetURL, language: .vietnamese)
            }

            NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
            return true
        } catch {
            return false
        }
    }

    /// Saves macros for the given language set to disk as pretty-printed JSON atomically.
    public func saveToDisk(url: URL? = nil, language: MacroLanguage = .vietnamese) throws {
        guard let targetURL = resolvedStorageURL(explicit: url, language: language) else { return }

        let data = try exportJSON(language: language)
        let parentDir = targetURL.deletingLastPathComponent()
        if !FileManager.default.fileExists(atPath: parentDir.path) {
            try FileManager.default.createDirectory(at: parentDir, withIntermediateDirectories: true)
        }
        try data.write(to: targetURL, options: .atomic)

        let attrs = try? FileManager.default.attributesOfItem(atPath: targetURL.path)
        let mtime = attrs?[.modificationDate] as? Date

        lock.lock()
        setFileModDateUnlocked(mtime, for: language)
        lock.unlock()
    }

    /// Re-reads macros for the given language set from disk only when modification date has changed (single `stat`).
    @discardableResult
    public func reloadFromDiskIfChanged(url: URL? = nil, language: MacroLanguage = .vietnamese) -> Bool {
        guard let targetURL = resolvedStorageURL(explicit: url, language: language),
              let attrs = try? FileManager.default.attributesOfItem(atPath: targetURL.path),
              let mtime = attrs[.modificationDate] as? Date else {
            return false
        }

        lock.lock()
        let prevMtime = fileModDateUnlocked(for: language)
        let unchanged = (prevMtime != nil && prevMtime == mtime)
        lock.unlock()

        if unchanged { return false }

        return loadFromDisk(url: targetURL, language: language)
    }

    /// Re-reads all supported language macro files if any changed on disk.
    @discardableResult
    public func reloadAllFromDiskIfChanged() -> Bool {
        var reloaded = false
        for language in MacroLanguage.allCases {
            if reloadFromDiskIfChanged(language: language) {
                reloaded = true
            }
        }
        return reloaded
    }

    // MARK: - UniKey / EVKey / ibus-bamboo `.txt` Import & Export

    /// Decodes a UniKey / EVKey / ibus-bamboo macro `.txt` file supporting UTF-8 (with optional BOM)
    /// and UTF-16 LE/BE (with BOM).
    public static func decodeUniKeyTextData(_ data: Data) -> String? {
        if data.count >= 2 {
            let b0 = data[data.startIndex]
            let b1 = data[data.index(after: data.startIndex)]
            if b0 == 0xFF && b1 == 0xFE {
                return String(data: data.dropFirst(2), encoding: .utf16LittleEndian)
            }
            if b0 == 0xFE && b1 == 0xFF {
                return String(data: data.dropFirst(2), encoding: .utf16BigEndian)
            }
        }
        if data.count >= 3,
           data[data.startIndex] == 0xEF,
           data[data.index(data.startIndex, offsetBy: 1)] == 0xBB,
           data[data.index(data.startIndex, offsetBy: 2)] == 0xBF {
            return String(data: data.dropFirst(3), encoding: .utf8)
        }
        if let utf8 = String(data: data, encoding: .utf8) {
            return utf8
        }
        if let utf16 = String(data: data, encoding: .utf16) {
            return utf16
        }
        return String(data: data, encoding: .isoLatin1)
    }

    /// Parses a UniKey / EVKey / ibus-bamboo `.txt` macro table (`key:value`, `key=value`, or `key<TAB>value`),
    /// skipping `#DO NOT DELETE THIS LINE*** version=1 ***`, `#` / `;` comments, and blank lines.
    public static func parseUniKeyText(_ text: String) -> [String: String] {
        var parsed: [String: String] = [:]
        text.enumerateLines { rawLine, _ in
            let trimmed = rawLine.trimmingCharacters(in: .whitespacesAndNewlines)
            guard !trimmed.isEmpty,
                  !trimmed.hasPrefix("#"),
                  !trimmed.hasPrefix(";") else {
                return
            }
            let separators: [Character] = [":", "=", "\t"]
            var splitIndex: String.Index? = nil
            for sep in separators {
                if let idx = trimmed.firstIndex(of: sep), idx > trimmed.startIndex {
                    if let current = splitIndex {
                        if idx < current { splitIndex = idx }
                    } else {
                        splitIndex = idx
                    }
                }
            }
            guard let idx = splitIndex else { return }
            let rawKey = trimmed[..<idx].trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            let rawVal = trimmed[trimmed.index(after: idx)...].trimmingCharacters(in: .whitespacesAndNewlines)
            if !rawKey.isEmpty && !rawVal.isEmpty {
                parsed[rawKey] = rawVal
            }
        }
        return parsed
    }

    /// Imports shortcuts from UniKey / EVKey / ibus-bamboo `.txt` content into the specified language table.
    /// Returns the number of imported entries.
    @discardableResult
    public func importUniKeyText(
        _ text: String,
        language: MacroLanguage = .vietnamese,
        replaceExisting: Bool = false
    ) -> Int {
        let incoming = Self.parseUniKeyText(text)
        guard !incoming.isEmpty else { return 0 }

        lock.lock()
        var merged = replaceExisting ? [:] : dictionaryUnlocked(for: language)
        for (key, value) in incoming {
            merged[key] = value
            if language == .vietnamese {
                _userDefinedKeys.insert(key)
            }
        }
        setDictionaryUnlocked(merged, for: language)
        let snapshotUserKeys = Array(_userDefinedKeys).sorted()
        lock.unlock()

        if language == .vietnamese && !Self.isRunningTests {
            UserDefaults.standard.set(snapshotUserKeys, forKey: Self.userDefinedKeysDefaultsKey)
        }
        try? saveToDisk(language: language)
        NotificationCenter.default.post(name: Self.macrosDidChangeNotification, object: self)
        return incoming.count
    }

    /// Exports the specified language table in UniKey / EVKey compatible `.txt` format.
    public func exportUniKeyText(language: MacroLanguage = .vietnamese) -> String {
        let entries = getMacroEntries(language: language)
        var lines: [String] = ["#DO NOT DELETE THIS LINE*** version=1 ***"]
        lines.reserveCapacity(entries.count + 1)
        for entry in entries {
            let k = entry.key.trimmingCharacters(in: .whitespacesAndNewlines)
            let v = entry.value.trimmingCharacters(in: .whitespacesAndNewlines)
            if !k.isEmpty && !v.isEmpty {
                lines.append("\(k):\(v)")
            }
        }
        return lines.joined(separator: "\n") + "\n"
    }
}
