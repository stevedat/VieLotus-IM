// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation

/// Latin-script desktop typing languages supported by the offline word-boundary auto-accent
/// and auto-fix engine (`en`, `es`, `pt`, `fr`, `de`, `id`, `it`).
public enum DesktopLatinLanguage: String, CaseIterable, Sendable, Equatable {
    case english = "en"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"

    public var macroLanguage: MacroLanguage {
        switch self {
        case .english: return .english
        case .spanish: return .spanish
        case .portuguese: return .portuguese
        case .french: return .french
        case .german: return .german
        case .indonesian: return .indonesian
        case .italian: return .italian
        }
    }
}

/// Deterministic offline replacement candidate produced at a word boundary.
public struct DesktopLatinAutocorrectMatch: Equatable, Sendable {
    public let originalWord: String
    public let replacement: String

    public init(originalWord: String, replacement: String) {
        self.originalWord = originalWord
        self.replacement = replacement
    }
}

/// Thread-safe, 100% offline multilingual Latin auto-accent & auto-fix lexicon backed by
/// the MIT/DFSG-clean `global-latin-autocorrect.txt` TSV resource bundled inside `VieLotusCore`.
/// Matches the cross-platform C++20 desktop rules in `WindowsNativeEngine.cpp` (case preservation,
/// short ALL-CAPS acronym guard, CamelCase/digit guard, German `ß` uppercase guard, and French/Italian elision).
public final class DesktopLatinAutoAccentLexicon: @unchecked Sendable {
    public static let shared = DesktopLatinAutoAccentLexicon()

    private let lock = NSLock()
    private var tables: [DesktopLatinLanguage: [String: String]] = [:]
    private var isLoaded: Bool = false

    private init() {}

    /// Deterministic initializer for unit tests using an in-memory TSV payload.
    public init(tsvContent: String) {
        self.tables = Self.parseTSV(tsvContent)
        self.isLoaded = true
    }

    /// Number of loaded entries for a specific language (triggers lazy load if needed).
    public func entryCount(for language: DesktopLatinLanguage) -> Int {
        ensureLoaded()
        lock.lock()
        defer { lock.unlock() }
        return tables[language]?.count ?? 0
    }

    /// Checks whether `prefix` before an apostrophe is a standard French or Italian elision clitic.
    public static func isElisionPrefix(language: DesktopLatinLanguage, prefix: String) -> Bool {
        let lower = prefix.lowercased()
        switch language {
        case .french:
            switch lower {
            case "l", "d", "j", "c", "m", "t", "s", "n", "qu":
                return true
            default:
                return false
            }
        case .italian:
            switch lower {
            case "l", "d", "c", "s", "un", "all", "nell", "dall", "sull", "dell", "coll":
                return true
            default:
                return false
            }
        default:
            return false
        }
    }

    /// Looks up a word-boundary replacement for `rawWord` in `language`.
    /// Returns `nil` for technical tokens, CamelCase identifiers, digits, short ALL-CAPS acronyms,
    /// or when no canonical replacement differs from `rawWord`.
    public func lookupMatch(
        rawWord: String,
        language: DesktopLatinLanguage
    ) -> DesktopLatinAutocorrectMatch? {
        guard !rawWord.isEmpty else { return nil }
        ensureLoaded()

        // 1. Direct lookup (handles normal words and explicit apostrophe forms like Italian `c'e` -> `c'è`).
        if let direct = lookupSingleToken(rawWord, language: language), direct != rawWord {
            return DesktopLatinAutocorrectMatch(originalWord: rawWord, replacement: direct)
        }

        // 2. French / Italian elision split (`l'ete` -> `l'été`, `dell'universita` -> `dell'università`).
        if language == .french || language == .italian,
           let aposIdx = rawWord.firstIndex(where: { $0 == "'" || $0 == "’" }) {
            let prefix = String(rawWord[..<aposIdx])
            let apos = rawWord[aposIdx]
            let stemStart = rawWord.index(after: aposIdx)
            let stem = String(rawWord[stemStart...])
            if !stem.isEmpty,
               Self.isElisionPrefix(language: language, prefix: prefix),
               let replacedStem = lookupSingleToken(stem, language: language),
               replacedStem != stem {
                let combined = prefix + String(apos) + replacedStem
                if combined != rawWord {
                    return DesktopLatinAutocorrectMatch(originalWord: rawWord, replacement: combined)
                }
            }
        }

        return nil
    }

    private func lookupSingleToken(_ token: String, language: DesktopLatinLanguage) -> String? {
        var hasLetter = false
        var seenUpper = false
        var seenLower = false
        var letterOrCharCount = 0

        for scalar in token.unicodeScalars {
            letterOrCharCount += 1
            if CharacterSet.decimalDigits.contains(scalar) {
                return nil
            }
            if CharacterSet.letters.contains(scalar) {
                hasLetter = true
                if CharacterSet.uppercaseLetters.contains(scalar) {
                    if seenLower {
                        // CamelCase identifier (e.g. `myAlso`, `iPhone`) — never touch
                        return nil
                    }
                    seenUpper = true
                } else {
                    seenLower = true
                }
            }
        }

        guard hasLetter else { return nil }

        let allCaps = seenUpper && !seenLower
        let skipShortAcronym = allCaps && (
            (language == .english && letterOrCharCount < 4) ||
            (language != .english && letterOrCharCount < 5)
        )
        if skipShortAcronym {
            return nil
        }

        let lowerKey = token.lowercased().precomposedStringWithCanonicalMapping
        lock.lock()
        let canonical = tables[language]?[lowerKey]
        lock.unlock()

        guard let canonical, !canonical.isEmpty else {
            return nil
        }

        if allCaps {
            // Preserve German ß safety when user types ALL CAPS (e.g. STRASSE != STRAßE)
            if canonical.contains("ß") {
                return nil
            }
            return canonical.uppercased()
        }

        if let firstScalar = token.unicodeScalars.first,
           CharacterSet.uppercaseLetters.contains(firstScalar) {
            return Self.uppercaseFirstCharacter(canonical)
        }

        return canonical
    }

    private static func uppercaseFirstCharacter(_ text: String) -> String {
        guard let first = text.first else { return text }
        let rest = text.dropFirst()
        return String(first).uppercased() + rest
    }

    private func ensureLoaded() {
        lock.lock()
        if isLoaded {
            lock.unlock()
            return
        }
        lock.unlock()

        let loadedTables = Self.loadFromBundle()
        lock.lock()
        if !isLoaded {
            tables = loadedTables
            isLoaded = true
        }
        lock.unlock()
    }

    private static func loadFromBundle() -> [DesktopLatinLanguage: [String: String]] {
        let candidateURLs: [URL?] = [
            Bundle.vieLotusCore.url(forResource: "global-latin-autocorrect", withExtension: "txt"),
            Bundle.main.url(forResource: "global-latin-autocorrect", withExtension: "txt"),
        ]
        for url in candidateURLs.compactMap({ $0 }) {
            if let content = try? String(contentsOf: url, encoding: .utf8), !content.isEmpty {
                return parseTSV(content)
            }
        }
        return [:]
    }

    private static func parseTSV(_ content: String) -> [DesktopLatinLanguage: [String: String]] {
        var result: [DesktopLatinLanguage: [String: String]] = [:]
        content.enumerateLines { line, _ in
            guard !line.isEmpty, !line.hasPrefix("#") else { return }
            let parts = line.split(separator: "\t", maxSplits: 2, omittingEmptySubsequences: false)
            guard parts.count == 3,
                  let lang = DesktopLatinLanguage(rawValue: String(parts[0])) else {
                return
            }
            let rawKey = String(parts[1]).precomposedStringWithCanonicalMapping
            let canonical = String(parts[2]).precomposedStringWithCanonicalMapping
            guard !rawKey.isEmpty, !canonical.isEmpty else { return }
            result[lang, default: [:]][rawKey] = canonical
        }
        return result
    }
}
