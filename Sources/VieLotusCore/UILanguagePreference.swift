// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation

/// Concrete resolved UI display language (15 global languages).
public enum ResolvedUILanguage: String, CaseIterable, Sendable, Equatable {
    case vietnamese = "vi"
    case english = "en"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"
    case chineseSimplified = "zh-hans"
    case chineseTraditional = "zh-hant"
    case japanese = "ja"
    case korean = "ko"
    case thai = "th"
    case arabic = "ar"
    case russian = "ru"

    public var isRTL: Bool { self == .arabic }

    public var resourceFileSuffix: String {
        rawValue.replacingOccurrences(of: "-", with: "_")
    }
}

/// Persisted UI language preference for SenBoard desktop and mobile surfaces.
/// Does not affect typing engine behavior, regression suites, or machine-readable CLI keys.
public enum UILanguagePreference: String, CaseIterable, Sendable, Equatable {
    case auto = "auto"
    case english = "en"
    case vietnamese = "vi"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"
    case chineseSimplified = "zh-hans"
    case chineseTraditional = "zh-hant"
    case japanese = "ja"
    case korean = "ko"
    case thai = "th"
    case arabic = "ar"
    case russian = "ru"

    public static let userDefaultsKey = "VieLotusIM.uiLanguage"

    public static func fromStored(_ raw: String?) -> UILanguagePreference {
        guard let raw else { return .auto }
        let normalized = raw
            .trimmingCharacters(in: .whitespacesAndNewlines)
            .lowercased()
            .replacingOccurrences(of: "_", with: "-")
        if normalized == "in" { return .indonesian }
        switch normalized {
        case "zh", "zh-cn", "zh-sg", "zh-hans":
            return .chineseSimplified
        case "zh-tw", "zh-hk", "zh-mo", "zh-hant":
            return .chineseTraditional
        default:
            return UILanguagePreference(rawValue: normalized) ?? .auto
        }
    }

    public func resolvedLanguage(preferredLanguages: [String] = Locale.preferredLanguages) -> ResolvedUILanguage {
        switch self {
        case .vietnamese: return .vietnamese
        case .english: return .english
        case .spanish: return .spanish
        case .portuguese: return .portuguese
        case .french: return .french
        case .german: return .german
        case .indonesian: return .indonesian
        case .italian: return .italian
        case .chineseSimplified: return .chineseSimplified
        case .chineseTraditional: return .chineseTraditional
        case .japanese: return .japanese
        case .korean: return .korean
        case .thai: return .thai
        case .arabic: return .arabic
        case .russian: return .russian
        case .auto:
            guard let first = preferredLanguages.first(where: {
                !$0.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
            }) else {
                return .english
            }
            return Self.resolveSystemLocaleTag(first)
        }
    }

    public static func resolveSystemLocaleTag(_ tag: String) -> ResolvedUILanguage {
        var cleaned = tag.trimmingCharacters(in: .whitespacesAndNewlines)
        if let dotIdx = cleaned.firstIndex(of: ".") {
            cleaned = String(cleaned[..<dotIdx])
        }
        if let atIdx = cleaned.firstIndex(of: "@") {
            cleaned = String(cleaned[..<atIdx])
        }
        let subtags = cleaned
            .lowercased()
            .split(whereSeparator: { $0 == "-" || $0 == "_" })
            .map(String.init)
        guard let primary = subtags.first else { return .english }
        switch primary {
        case "vi": return .vietnamese
        case "en": return .english
        case "es": return .spanish
        case "pt": return .portuguese
        case "fr": return .french
        case "de": return .german
        case "id", "in": return .indonesian
        case "it": return .italian
        case "ja": return .japanese
        case "ko": return .korean
        case "th": return .thai
        case "ar": return .arabic
        case "ru": return .russian
        case "zh":
            let hasTraditional = subtags.dropFirst().contains {
                $0 == "hant" || $0 == "tw" || $0 == "hk" || $0 == "mo"
            }
            return hasTraditional ? .chineseTraditional : .chineseSimplified
        default: return .english
        }
    }

    public func resolvedIsEnglish(preferredLanguages: [String] = Locale.preferredLanguages) -> Bool {
        resolvedLanguage(preferredLanguages: preferredLanguages) != .vietnamese
    }

    public var shortBadge: String {
        switch self {
        case .auto: return "Auto"
        case .vietnamese: return "VI"
        case .english: return "EN"
        case .spanish: return "ES"
        case .portuguese: return "PT"
        case .french: return "FR"
        case .german: return "DE"
        case .indonesian: return "ID"
        case .italian: return "IT"
        case .chineseSimplified: return "简中"
        case .chineseTraditional: return "繁中"
        case .japanese: return "JA"
        case .korean: return "KO"
        case .thai: return "TH"
        case .arabic: return "AR"
        case .russian: return "RU"
        }
    }

    public var nativeDisplayName: String {
        switch self {
        case .auto: return "Auto"
        case .vietnamese: return "Tiếng Việt"
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        case .chineseSimplified: return "简体中文"
        case .chineseTraditional: return "繁體中文"
        case .japanese: return "日本語"
        case .korean: return "한국어"
        case .thai: return "ไทย"
        case .arabic: return "العربية"
        case .russian: return "Русский"
        }
    }

    public var flagEmoji: String {
        switch self {
        case .auto: return "🌐"
        case .vietnamese: return "🇻🇳"
        case .english: return "🇬🇧"
        case .spanish: return "🇪🇸"
        case .portuguese: return "🇧🇷"
        case .french: return "🇫🇷"
        case .german: return "🇩🇪"
        case .indonesian: return "🇮🇩"
        case .italian: return "🇮🇹"
        case .chineseSimplified: return "🇨🇳"
        case .chineseTraditional: return "🇹🇼"
        case .japanese: return "🇯🇵"
        case .korean: return "🇰🇷"
        case .thai: return "🇹🇭"
        case .arabic: return "🇸🇦"
        case .russian: return "🇷🇺"
        }
    }
}
