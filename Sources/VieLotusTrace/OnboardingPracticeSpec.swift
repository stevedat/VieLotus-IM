// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation

public enum OnboardingStep: Int, CaseIterable, Sendable {
    case welcome = 0
    case inputSource = 1
    case practice = 2
    case preferences = 3
}

public enum OnboardingTypingLanguage: String, CaseIterable, Identifiable, Sendable {
    case vietnamese = "vi"
    case english = "en"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"

    public var id: String { rawValue }

    public var flagEmoji: String {
        switch self {
        case .vietnamese: return "🇻🇳"
        case .english: return "🇬🇧"
        case .spanish: return "🇪🇸"
        case .portuguese: return "🇧🇷"
        case .french: return "🇫🇷"
        case .german: return "🇩🇪"
        case .indonesian: return "🇮🇩"
        case .italian: return "🇮🇹"
        }
    }

    public var nativeName: String {
        switch self {
        case .vietnamese: return "Tiếng Việt"
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Indonesia"
        case .italian: return "Italiano"
        }
    }

    public var shortBadge: String {
        rawValue.uppercased()
    }

    /// True for English and Indonesian (word-boundary Auto-Fix spelling).
    public var isAutoFixLanguage: Bool {
        self == .english || self == .indonesian
    }

    /// True for ES/PT/FR/DE/IT (US-QWERTY word-boundary Auto-Accent).
    public var isAutoAccentLanguage: Bool {
        switch self {
        case .spanish, .portuguese, .french, .german, .italian:
            return true
        case .vietnamese, .english, .indonesian:
            return false
        }
    }

    /// Six verified word-boundary transformation pairs shown in Step 1 for non-Vietnamese languages.
    public var quickExamples: [(raw: String, expected: String)] {
        switch self {
        case .vietnamese:
            return []
        case .english:
            return [
                ("im", "I'm"), ("dont", "don't"), ("didnt", "didn't"),
                ("youre", "you're"), ("recieve", "receive"), ("becuase", "because"),
            ]
        case .spanish:
            return [
                ("espanol", "español"), ("espana", "España"), ("manana", "mañana"),
                ("tambien", "también"), ("cafe", "café"), ("corazon", "corazón"),
            ]
        case .portuguese:
            return [
                ("voce", "você"), ("nao", "não"), ("coracao", "coração"),
                ("portugues", "português"), ("cafe", "café"), ("abraco", "abraço"),
            ]
        case .french:
            return [
                ("francais", "français"), ("deja", "déjà"), ("l'ete", "l'été"),
                ("ecole", "école"), ("bientot", "bientôt"), ("voila", "voilà"),
            ]
        case .german:
            return [
                ("fuer", "für"), ("strasse", "Straße"), ("gruesse", "Grüße"),
                ("spass", "Spaß"), ("offnen", "öffnen"), ("naturlich", "natürlich"),
            ]
        case .indonesian:
            return [
                ("terimakasi", "terima kasih"), ("banyk", "banyak"), ("dengna", "dengan"),
                ("belmu", "belum"), ("bagaiman", "bagaimana"), ("adlah", "adalah"),
            ]
        case .italian:
            return [
                ("perche", "perché"), ("citta", "città"), ("caffe", "caffè"),
                ("c'e", "c'è"), ("piu", "più"), ("cosi", "così"),
            ]
        }
    }
}

public struct OnboardingPracticePrompt: Equatable, Identifiable, Sendable {
    public let id: Int
    public let keys: String
    public let expected: String
    public let acceptedVariants: [String]

    public init(id: Int, keys: String, expected: String, acceptedVariants: [String] = []) {
        self.id = id
        self.keys = keys
        self.expected = expected
        self.acceptedVariants = acceptedVariants
    }
}

public enum OnboardingPracticeSpec {
    public static let preferredWindowWidth: Double = 640
    public static let preferredWindowHeight: Double = 580
    public static let minimumWindowWidth: Double = 560
    public static let minimumWindowHeight: Double = 480

    /// Returns 3 interactive practice prompts tailored to the chosen primary language
    /// (plus input method, Smart Bilingual, and orthography when Vietnamese is selected).
    public static func prompts(
        language: OnboardingTypingLanguage,
        isVNI: Bool = false,
        smartBilingual: Bool = false,
        modernOrthography: Bool = true
    ) -> [OnboardingPracticePrompt] {
        switch language {
        case .vietnamese:
            return vietnamesePrompts(
                isVNI: isVNI,
                smartBilingual: smartBilingual,
                modernOrthography: modernOrthography
            )
        case .english:
            return [
                OnboardingPracticePrompt(id: 0, keys: "im ready to type", expected: "I'm ready to type"),
                OnboardingPracticePrompt(id: 1, keys: "i dont miss words", expected: "I don't miss words"),
                OnboardingPracticePrompt(id: 2, keys: "youre all set now", expected: "you're all set now"),
            ]
        case .spanish:
            return [
                OnboardingPracticePrompt(id: 0, keys: "hablo espanol facil", expected: "hablo español fácil"),
                OnboardingPracticePrompt(id: 1, keys: "nos vemos manana", expected: "nos vemos mañana"),
                OnboardingPracticePrompt(id: 2, keys: "cafe aqui tambien", expected: "café aquí también"),
            ]
        case .portuguese:
            return [
                OnboardingPracticePrompt(id: 0, keys: "voce fala portugues", expected: "você fala português"),
                OnboardingPracticePrompt(id: 1, keys: "cafe com acucar", expected: "café com açúcar"),
                OnboardingPracticePrompt(id: 2, keys: "um grande abraco", expected: "um grande abraço"),
            ]
        case .french:
            return [
                OnboardingPracticePrompt(id: 0, keys: "parler francais deja", expected: "parler français déjà"),
                OnboardingPracticePrompt(id: 1, keys: "voila notre ecole", expected: "voilà notre école"),
                OnboardingPracticePrompt(id: 2, keys: "tres bien l'ete", expected: "très bien l'été"),
            ]
        case .german:
            return [
                OnboardingPracticePrompt(id: 0, keys: "gruesse aus der strasse", expected: "Grüße aus der Straße"),
                OnboardingPracticePrompt(id: 1, keys: "viel spass fuer dich", expected: "viel Spaß für dich"),
                OnboardingPracticePrompt(id: 2, keys: "naturlich offnen", expected: "natürlich öffnen"),
            ]
        case .indonesian:
            return [
                OnboardingPracticePrompt(id: 0, keys: "terimakasi banyk", expected: "terima kasih banyak"),
                OnboardingPracticePrompt(id: 1, keys: "dengna senang hati", expected: "dengan senang hati"),
                OnboardingPracticePrompt(id: 2, keys: "bagaiman kabarnya", expected: "bagaimana kabarnya"),
            ]
        case .italian:
            return [
                OnboardingPracticePrompt(id: 0, keys: "un caffe in citta", expected: "un caffè in città"),
                OnboardingPracticePrompt(id: 1, keys: "perche c'e gia", expected: "perché c'è già"),
                OnboardingPracticePrompt(id: 2, keys: "cosi piu facile", expected: "così più facile"),
            ]
        }
    }

    public static func prompts(
        isVNI: Bool,
        smartBilingual: Bool,
        modernOrthography: Bool = true
    ) -> [OnboardingPracticePrompt] {
        prompts(
            language: .vietnamese,
            isVNI: isVNI,
            smartBilingual: smartBilingual,
            modernOrthography: modernOrthography
        )
    }

    private static func vietnamesePrompts(
        isVNI: Bool,
        smartBilingual: Bool,
        modernOrthography: Bool
    ) -> [OnboardingPracticePrompt] {
        let peaceDisplay = modernOrthography ? "hoà bình vui vẻ" : "hòa bình vui vẻ"
        let peaceVariants = ["hoà bình vui vẻ", "hòa bình vui vẻ"]

        if isVNI {
            if smartBilingual {
                return [
                    OnboardingPracticePrompt(id: 0, keys: "xin chao2 Vie65t Nam", expected: "xin chào Việt Nam"),
                    OnboardingPracticePrompt(id: 1, keys: "order tra2 su7a4 nhe1", expected: "order trà sữa nhé"),
                    OnboardingPracticePrompt(id: 2, keys: "deploy server luc1 9 gio72", expected: "deploy server lúc 9 giờ"),
                ]
            }
            return [
                OnboardingPracticePrompt(id: 0, keys: "xin chao2 Vie65t Nam", expected: "xin chào Việt Nam"),
                OnboardingPracticePrompt(id: 1, keys: "nguo7i2 Vie65t d9e5p", expected: "người Việt đẹp"),
                OnboardingPracticePrompt(id: 2, keys: "hoa2 binh2 vui ve3", expected: peaceDisplay, acceptedVariants: peaceVariants),
            ]
        }

        if smartBilingual {
            return [
                OnboardingPracticePrompt(id: 0, keys: "xin chaof Vieetj Nam", expected: "xin chào Việt Nam"),
                OnboardingPracticePrompt(id: 1, keys: "order traf suwax nhes", expected: "order trà sữa nhé"),
                OnboardingPracticePrompt(id: 2, keys: "deploy server lucs 9 giowf", expected: "deploy server lúc 9 giờ"),
            ]
        }

        return [
            OnboardingPracticePrompt(id: 0, keys: "xin chaof Vieetj Nam", expected: "xin chào Việt Nam"),
            OnboardingPracticePrompt(id: 1, keys: "nguowif Vieetj ddepj", expected: "người Việt đẹp"),
            OnboardingPracticePrompt(id: 2, keys: "hoaf binhf vui ver", expected: peaceDisplay, acceptedVariants: peaceVariants),
        ]
    }

    /// Normalizes typed or target text for resilient comparison:
    /// trims whitespace, collapses repeated spaces, converts Unicode NFD -> NFC, and lowercases.
    public static func normalizeForMatch(_ text: String) -> String {
        let nfc = text.precomposedStringWithCanonicalMapping
        let components = nfc
            .trimmingCharacters(in: .whitespacesAndNewlines)
            .split(whereSeparator: { $0.isWhitespace })
        return components.joined(separator: " ").lowercased()
    }

    /// Checks whether `typed` matches the prompt's canonical expected output or any accepted variant.
    public static func matches(typed: String, prompt: OnboardingPracticePrompt) -> Bool {
        let normalizedTyped = normalizeForMatch(typed)
        guard !normalizedTyped.isEmpty else { return false }
        if normalizedTyped == normalizeForMatch(prompt.expected) {
            return true
        }
        return prompt.acceptedVariants.contains { normalizeForMatch($0) == normalizedTyped }
    }

    /// Determines the step immediately following Welcome:
    /// skips the Input Source setup screen if SenBoard is already the active OS input source.
    public static func nextStepAfterWelcome(
        isInputSourceActive: Bool,
        forceShowInputSourceStep: Bool = false
    ) -> OnboardingStep {
        if !forceShowInputSourceStep && isInputSourceActive {
            return .practice
        }
        return .inputSource
    }

    /// Clamps the setup guide window dimensions to fit comfortably inside any screen's visible frame
    /// (including 1280x720 / 1366x768 displays and high-DPI scaling) without clipping header/footer bars.
    public static func clampedWindowSize(
        visibleWidth: Double,
        visibleHeight: Double,
        margin: Double = 48
    ) -> (width: Double, height: Double) {
        let maxW = max(360, visibleWidth - margin)
        let maxH = max(360, visibleHeight - margin)
        let clampedW = min(preferredWindowWidth, maxW)
        let clampedH = min(preferredWindowHeight, maxH)
        return (
            width: max(min(minimumWindowWidth, maxW), clampedW),
            height: max(min(minimumWindowHeight, maxH), clampedH)
        )
    }

    /// Guard governing whether onboarding should auto-open when `VieLotusIM.app` launches.
    /// Existing upgraders (`hasPriorInstallPrefs == true`), CLI/test processes (`!isAppBundle`),
    /// early boot logins (`systemUptimeSeconds < 60`), and env-suppressed runs never auto-open.
    public static func shouldAutoShowOnLaunch(
        onboardingCompleted: Bool,
        hasPriorInstallPrefs: Bool,
        isAppBundle: Bool,
        systemUptimeSeconds: TimeInterval,
        suppressedByEnvironment: Bool,
        explicitLaunchRequested: Bool
    ) -> Bool {
        if explicitLaunchRequested {
            return true
        }
        if suppressedByEnvironment {
            return false
        }
        if onboardingCompleted || hasPriorInstallPrefs {
            return false
        }
        if !isAppBundle {
            return false
        }
        if systemUptimeSeconds < 60 {
            return false
        }
        return true
    }
}
