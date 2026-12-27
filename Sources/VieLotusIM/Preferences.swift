// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import VieLotusCore
import VieLotusTrace
import Foundation
import Combine
#if os(macOS)
import AppKit
import ServiceManagement
#endif

public enum EngineBackend: String, CaseIterable, Sendable {
    case pureSwift = "pureSwift" // LotusEngine (Pure Swift 6)
}

enum DesktopTypingLanguage: String, CaseIterable, Identifiable, Sendable {
    case vietnamese = "vi"
    case english = "en"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"

    var id: String { rawValue }

    static var supportsLatinAutoAccent: Bool {
        return true
    }

    static var availableCases: [DesktopTypingLanguage] {
        supportsLatinAutoAccent ? allCases : [.vietnamese]
    }

    var shortBadge: String {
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

    var flagEmoji: String {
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

    var macroLanguage: MacroLanguage {
        switch self {
        case .vietnamese: return .vietnamese
        case .english: return .english
        case .spanish: return .spanish
        case .portuguese: return .portuguese
        case .french: return .french
        case .german: return .german
        case .indonesian: return .indonesian
        case .italian: return .italian
        }
    }

    var quickPhraseLanguage: QuickPhraseLanguage {
        switch self {
        case .vietnamese: return .vietnamese
        case .english: return .english
        case .spanish: return .spanish
        case .portuguese: return .portuguese
        case .french: return .french
        case .german: return .german
        case .indonesian: return .indonesian
        case .italian: return .italian
        }
    }

    func shortTitle(uiLanguage: ResolvedUILanguage) -> String {
        switch self {
        case .vietnamese: return L10n.tr("Tiếng Việt", "Vietnamese", language: uiLanguage)
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        }
    }

    func shortTitle(isEnglishUI: Bool) -> String {
        shortTitle(uiLanguage: isEnglishUI ? .english : .vietnamese)
    }

    func displayName(uiLanguage: ResolvedUILanguage) -> String {
        switch self {
        case .vietnamese: return L10n.tr("Tiếng Việt (Telex / VNI)", "Vietnamese (Telex / VNI)", language: uiLanguage)
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        }
    }

    func displayName(isEnglishUI: Bool) -> String {
        displayName(uiLanguage: isEnglishUI ? .english : .vietnamese)
    }

    var supportedClipboardCharsetModes: [ClipboardCharsetMode] {
        switch self {
        case .vietnamese:
            return [.nfdToNFC, .tcvn3ToUnicode, .vniWindowsToUnicode]
        case .spanish, .portuguese, .french, .german, .italian:
            return [.nfdToNFC]
        case .english, .indonesian:
            return []
        }
    }

    var latinLanguage: DesktopLatinLanguage? {
        switch self {
        case .vietnamese: return nil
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

enum LanguageSwitchHotkey: String, CaseIterable, Identifiable, Sendable {
    case ctrlShiftL = "ctrl_shift_l"
    case optionShiftSpace = "option_shift_space"
    case ctrlShiftSpace = "ctrl_shift_space"
    case ctrlOptionSpace = "ctrl_option_space"
    case disabled = "disabled"

    var id: String { rawValue }

    var shortBadge: String {
        switch self {
        case .ctrlShiftL: return "⌃⇧L"
        case .optionShiftSpace: return "⌥⇧Space"
        case .ctrlShiftSpace: return "⌃⇧Space"
        case .ctrlOptionSpace: return "⌃⌥Space"
        case .disabled: return ""
        }
    }

    func displayTitle(uiLanguage: ResolvedUILanguage) -> String {
        switch self {
        case .ctrlShiftL:
            return "⌃⇧L (Control + Shift + L)"
        case .optionShiftSpace:
            return L10n.tr("⌥⇧Space (Option + Shift + Cách)", "⌥⇧Space (Option + Shift + Space)", language: uiLanguage)
        case .ctrlShiftSpace:
            return L10n.tr("⌃⇧Space (Control + Shift + Cách)", "⌃⇧Space (Control + Shift + Space)", language: uiLanguage)
        case .ctrlOptionSpace:
            return L10n.tr("⌃⌥Space (Control + Option + Cách)", "⌃⌥Space (Control + Option + Space)", language: uiLanguage)
        case .disabled:
            return L10n.tr("Tắt phím tắt", "Disabled", language: uiLanguage)
        }
    }

    func displayTitle(isEnglishUI: Bool) -> String {
        displayTitle(uiLanguage: isEnglishUI ? .english : .vietnamese)
    }

    #if os(macOS)
    func matches(keyCode: UInt16, modifierFlags: NSEvent.ModifierFlags) -> Bool {
        matches(keyCode: keyCode, charactersIgnoringModifiers: nil, modifierFlags: modifierFlags)
    }

    func matches(
        keyCode: UInt16,
        charactersIgnoringModifiers: String?,
        modifierFlags: NSEvent.ModifierFlags
    ) -> Bool {
        let relevant = modifierFlags.intersection([.command, .control, .option, .shift])
        switch self {
        case .ctrlShiftL:
            guard relevant == [.control, .shift] else { return false }
            if let chars = charactersIgnoringModifiers, !chars.isEmpty,
               chars.unicodeScalars.allSatisfy({ $0.isASCII && CharacterSet.letters.contains($0) }) {
                return chars.lowercased() == "l"
            }
            return keyCode == 37
        case .optionShiftSpace:
            return keyCode == 49 && relevant == [.option, .shift]
        case .ctrlShiftSpace:
            return keyCode == 49 && relevant == [.control, .shift]
        case .ctrlOptionSpace:
            return keyCode == 49 && relevant == [.control, .option]
        case .disabled:
            return false
        }
    }

    /// Detects whether this hotkey is already captured by an enabled macOS Symbolic Hotkey
    /// (for example Hotkey 61 = ⌃⌥Space "Select next source in Input menu"), which WindowServer
    /// intercepts before InputMethodKit receives any keyDown event.
    func systemSymbolicHotkeyConflict(
        uiLanguage: ResolvedUILanguage,
        symbolicHotKeys: [String: Any]? = nil
    ) -> String? {
        let targetKeyCode: Int
        let targetMask: Int
        switch self {
        case .ctrlShiftL:
            targetKeyCode = 37
            targetMask = Int(NSEvent.ModifierFlags([.control, .shift]).rawValue)
        case .optionShiftSpace:
            targetKeyCode = 49
            targetMask = Int(NSEvent.ModifierFlags([.option, .shift]).rawValue)
        case .ctrlShiftSpace:
            targetKeyCode = 49
            targetMask = Int(NSEvent.ModifierFlags([.control, .shift]).rawValue)
        case .ctrlOptionSpace:
            targetKeyCode = 49
            targetMask = Int(NSEvent.ModifierFlags([.control, .option]).rawValue)
        case .disabled:
            return nil
        }

        let table: [String: Any]? = symbolicHotKeys
            ?? UserDefaults(suiteName: "com.apple.symbolichotkeys")?.dictionary(forKey: "AppleSymbolicHotKeys")
        guard let table else { return nil }

        let relevantBits = Int(NSEvent.ModifierFlags([.command, .control, .option, .shift]).rawValue)
        for (hotkeyID, rawEntry) in table {
            guard let entry = rawEntry as? [String: Any],
                  (entry["enabled"] as? Bool) == true,
                  let value = entry["value"] as? [String: Any],
                  (value["type"] as? String) == "standard",
                  let params = value["parameters"] as? [Any],
                  params.count >= 3,
                  let code = (params[1] as? NSNumber)?.intValue,
                  let mods = (params[2] as? NSNumber)?.intValue else {
                continue
            }
            if code == targetKeyCode && (mods & relevantBits) == targetMask {
                switch hotkeyID {
                case "60":
                    return L10n.tr("Chọn nguồn nhập trước (macOS)", "Select previous input source (macOS)", language: uiLanguage)
                case "61":
                    return L10n.tr("Chọn nguồn nhập tiếp theo (macOS)", "Select next source in Input menu (macOS)", language: uiLanguage)
                case "64":
                    return "Spotlight (macOS)"
                case "65":
                    return L10n.tr("Cửa sổ tìm kiếm Finder (macOS)", "Finder search window (macOS)", language: uiLanguage)
                default:
                    return L10n.fmt("Phím tắt hệ thống macOS (#%@)", "macOS System Shortcut (#%@)", hotkeyID, language: uiLanguage)
                }
            }
        }
        return nil
    }
    #endif
}

enum SettingsMenuShortcut: String, CaseIterable, Identifiable, Sendable {
    case disabled = "disabled"
    case commandComma = "cmd_comma"
    case optionCommandComma = "opt_cmd_comma"
    case shiftCommandComma = "shift_cmd_comma"

    var id: String { rawValue }

    var keyEquivalent: String {
        switch self {
        case .disabled: return ""
        case .commandComma, .optionCommandComma, .shiftCommandComma: return ","
        }
    }

    #if os(macOS)
    var modifierMask: NSEvent.ModifierFlags {
        switch self {
        case .disabled: return []
        case .commandComma: return [.command]
        case .optionCommandComma: return [.option, .command]
        case .shiftCommandComma: return [.shift, .command]
        }
    }

    func matches(
        keyCode: UInt16,
        charactersIgnoringModifiers: String?,
        modifierFlags: NSEvent.ModifierFlags
    ) -> Bool {
        guard self != .disabled else { return false }
        let relevant = modifierFlags.intersection([.command, .control, .option, .shift])
        guard relevant == modifierMask else { return false }
        if let chars = charactersIgnoringModifiers, !chars.isEmpty {
            return chars == "," || keyCode == 43
        }
        return keyCode == 43
    }
    #endif

    func displayTitle(uiLanguage: ResolvedUILanguage) -> String {
        switch self {
        case .disabled:
            return L10n.tr("Tắt phím tắt", "Disabled", language: uiLanguage)
        case .commandComma:
            return "⌘, (Command + ,)"
        case .optionCommandComma:
            return "⌥⌘, (Option + Command + ,)"
        case .shiftCommandComma:
            return "⇧⌘, (Shift + Command + ,)"
        }
    }
}

final class Preferences: ObservableObject {
    static let shared = Preferences()
    static let localPreferencesChangedNotification = Notification.Name("org.vielotus.inputmethod.localPreferencesChanged")
    static let processNotificationObject = "pid-\(ProcessInfo.processInfo.processIdentifier)-\(UUID().uuidString)"
    private let defaults: UserDefaults
    private var isReloading = false
    private var isBatchingPreferenceWrites = false
    private let usesStandardDefaults: Bool
    
    private enum Key {
        static let inputMethod = "VieLotusIM.inputMethod"
        static let modernOrthography = "VieLotusIM.modernOrthography"
        static let relaxedCoda = "VieLotusIM.relaxedCoda"
        static let quickTelex = "VieLotusIM.quickTelex"
        static let extendedTelexW = "VieLotusIM.extendedTelexW"
        static let vietnameseEnabled = "VieLotusIM.vietnameseEnabled"
        static let smartBilingual = "VieLotusIM.smartBilingual"
        static let terminalDirectMode = "VieLotusIM.terminalDirectMode"
        static let presentationModePreference = "VieLotusIM.presentationModePreference"
        static let stealthMarkedTextStyle = "VieLotusIM.stealthMarkedTextStyle"
        static let experimentalVerifiedExplicitRange = "VieLotusIM.experimentalVerifiedExplicitRange"
        static let appModeOverrides = "VieLotusIM.appModeOverrides"
        static let developerMode = "VieLotusIM.developerMode"
        static let genZMode = "VieLotusIM.genZModeV2"
        static let engineBackend = "VieLotusIM.engineBackend"
        static let passthroughRemoteApps = "VieLotusIM.passthroughRemoteApps"
        static let enforceABCBaseLayout = "VieLotusIM.enforceABCBaseLayoutV2"
        static let macroEnabled = "VieLotusIM.macroEnabledV2"
        static let grammarProfile = "VieLotusIM.grammarProfile"
        static let launchAtLogin = "VieLotusIM.launchAtLogin"
        static let desktopTypingLanguage = "VieLotusIM.desktopTypingLanguage"
        static let latinAutoAccentEnabled = "VieLotusIM.latinAutoAccentEnabled"
        static let enabledDesktopLanguages = "VieLotusIM.enabledDesktopLanguages"
        static let languageSwitchHotkey = "VieLotusIM.languageSwitchHotkey"
        static let settingsMenuShortcut = "VieLotusIM.settingsMenuShortcut"
        static let rememberLanguagePerApp = "VieLotusIM.rememberLanguagePerApp"
        static let appLanguageMap = "VieLotusIM.appLanguageMap"
        static let onboardingCompleted = "VieLotusIM.onboardingCompleted"
        static let uiLanguage = UILanguagePreference.userDefaultsKey
    }
    
    private func flushDefaults() {
        if usesStandardDefaults {
            CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
        }
    }

    private func notifyPreferencesChanged() {
        guard usesStandardDefaults else { return }
        flushDefaults()
        NotificationCenter.default.post(name: Self.localPreferencesChangedNotification, object: nil)
        DistributedNotificationCenter.default().postNotificationName(
            Self.preferencesChangedNotification,
            object: Self.processNotificationObject,
            userInfo: nil,
            deliverImmediately: true
        )
    }

    private func writeAppPreference(_ value: Any?, forKey key: String) {
        defaults.set(value, forKey: key)
        guard usesStandardDefaults else { return }
        CFPreferencesSetAppValue(key as CFString, value as CFPropertyList?, kCFPreferencesCurrentApplication)
        if !isBatchingPreferenceWrites {
            notifyPreferencesChanged()
        }
    }

    private static func readAppPreference<T>(_ key: String, as type: T.Type, defaults: UserDefaults, usesStandardDefaults: Bool) -> T? {
        if usesStandardDefaults,
           let cfVal = CFPreferencesCopyAppValue(key as CFString, kCFPreferencesCurrentApplication) as? T {
            return cfVal
        }
        return defaults.object(forKey: key) as? T
    }

    private func readAppPreference<T>(_ key: String, as type: T.Type) -> T? {
        Self.readAppPreference(key, as: type, defaults: defaults, usesStandardDefaults: usesStandardDefaults)
    }

    @Published var inputMethod: InputMethodType {
        didSet {
            guard !isReloading else { return }
            defaults.set(Int(inputMethod.rawValue), forKey: Key.inputMethod)
            CFPreferencesSetAppValue(
                Key.inputMethod as CFString,
                NSNumber(value: inputMethod.rawValue),
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
            DistributedNotificationCenter.default().postNotificationName(
                Self.preferencesChangedNotification,
                object: nil,
                userInfo: nil,
                deliverImmediately: true
            )
        }
    }
    
    @Published var grammarProfile: GrammarProfile {
        didSet {
            guard !isReloading else { return }
            defaults.set(grammarProfile.rawValue, forKey: Key.grammarProfile)
            CFPreferencesSetAppValue(
                Key.grammarProfile as CFString,
                grammarProfile.rawValue as CFString,
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
            DistributedNotificationCenter.default().postNotificationName(
                Self.preferencesChangedNotification,
                object: nil,
                userInfo: nil,
                deliverImmediately: true
            )
        }
    }
    
    @Published var modernOrthography: Bool {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(modernOrthography, forKey: Key.modernOrthography)
        }
    }
    
    @Published var relaxedCoda: Bool {
        didSet {
            defaults.set(relaxedCoda, forKey: Key.relaxedCoda)
            flushDefaults()
        }
    }
    
    @Published var quickTelex: Bool {
        didSet {
            defaults.set(quickTelex, forKey: Key.quickTelex)
            flushDefaults()
        }
    }

    @Published var extendedTelexW: Bool {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(extendedTelexW, forKey: Key.extendedTelexW)
        }
    }
    
    @Published var vietnameseEnabled: Bool {
        didSet {
            defaults.set(vietnameseEnabled, forKey: Key.vietnameseEnabled)
            flushDefaults()
        }
    }
    
    @Published var smartBilingual: Bool {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(smartBilingual, forKey: Key.smartBilingual)
        }
    }

    @Published var terminalDirectMode: Bool {
        didSet {
            defaults.set(terminalDirectMode, forKey: Key.terminalDirectMode)
            flushDefaults()
        }
    }

    @Published var presentationModePreference: PresentationModePreference {
        didSet {
            defaults.set(presentationModePreference.rawValue, forKey: Key.presentationModePreference)
            flushDefaults()
            ClientAdapter.resetDynamicMarkedText()
        }
    }

    @Published var stealthMarkedTextStyle: StealthMarkedTextStyle {
        didSet {
            guard !isReloading else { return }
            defaults.set(stealthMarkedTextStyle.rawValue, forKey: Key.stealthMarkedTextStyle)
            CFPreferencesSetAppValue(
                Key.stealthMarkedTextStyle as CFString,
                stealthMarkedTextStyle.rawValue as CFString,
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
        }
    }

    /// Experimental opt-in R&D flag: keeps all Chromium Direct Replacement appends,
    /// diacritic edits, and Space commits on Chromium's explicit-range `ImeCommitText` path
    /// (`replacementRange.location != NSNotFound`) with monotonic `virtualCursorLocation`
    /// tracking to account for Chromium's skipped synchronous `_textSelectionRange` update
    /// (`render_widget_host_view_cocoa.mm:3078`). Disabled by default in production.
    @Published var experimentalVerifiedExplicitRange: Bool {
        didSet {
            guard !isReloading else { return }
            defaults.set(experimentalVerifiedExplicitRange, forKey: Key.experimentalVerifiedExplicitRange)
            CFPreferencesSetAppValue(
                Key.experimentalVerifiedExplicitRange as CFString,
                (experimentalVerifiedExplicitRange as CFBoolean),
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
        }
    }

    @Published var appModeOverrides: [String: PresentationModePreference] {
        didSet {
            defaults.set(appModeOverrides.mapValues(\.rawValue), forKey: Key.appModeOverrides)
            flushDefaults()
            ClientAdapter.resetDynamicMarkedText()
        }
    }
    
    @Published var genZMode: Bool {
        didSet {
            guard !isReloading else { return }
            defaults.set(genZMode, forKey: Key.genZMode)
            CFPreferencesSetAppValue(
                Key.genZMode as CFString,
                (genZMode as CFBoolean),
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
            DistributedNotificationCenter.default().postNotificationName(
                Self.preferencesChangedNotification,
                object: nil,
                userInfo: nil,
                deliverImmediately: true
            )
        }
    }
    
    @Published var passthroughRemoteApps: Bool {
        didSet {
            defaults.set(passthroughRemoteApps, forKey: Key.passthroughRemoteApps)
            flushDefaults()
        }
    }

    @Published var enforceABCBaseLayout: Bool {
        didSet {
            defaults.set(enforceABCBaseLayout, forKey: Key.enforceABCBaseLayout)
            flushDefaults()
        }
    }

    @Published var macroEnabled: Bool {
        didSet {
            defaults.set(macroEnabled, forKey: Key.macroEnabled)
            flushDefaults()
        }
    }

    @Published var developerMode: Bool {
        didSet {
            defaults.set(developerMode, forKey: Key.developerMode)
            flushDefaults()
        }
    }

    @Published var desktopTypingLanguage: DesktopTypingLanguage {
        didSet {
            guard !isReloading else { return }
            let resolved: DesktopTypingLanguage = DesktopTypingLanguage.supportsLatinAutoAccent ? desktopTypingLanguage : .vietnamese
            if resolved != desktopTypingLanguage {
                desktopTypingLanguage = resolved
                return
            }
            writeAppPreference(resolved.rawValue, forKey: Key.desktopTypingLanguage)
        }
    }

    @Published var latinAutoAccentEnabled: Bool {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(latinAutoAccentEnabled, forKey: Key.latinAutoAccentEnabled)
        }
    }

    @Published var enabledDesktopLanguages: [DesktopTypingLanguage] {
        didSet {
            guard !isReloading else { return }
            let normalized = Self.normalizeEnabledLanguages(enabledDesktopLanguages)
            if normalized != enabledDesktopLanguages {
                enabledDesktopLanguages = normalized
                return
            }
            writeAppPreference(normalized.map(\.rawValue), forKey: Key.enabledDesktopLanguages)
        }
    }

    @Published var languageSwitchHotkey: LanguageSwitchHotkey {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(languageSwitchHotkey.rawValue, forKey: Key.languageSwitchHotkey)
        }
    }

    @Published var settingsMenuShortcut: SettingsMenuShortcut {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(settingsMenuShortcut.rawValue, forKey: Key.settingsMenuShortcut)
        }
    }

    @Published var rememberLanguagePerApp: Bool {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(rememberLanguagePerApp, forKey: Key.rememberLanguagePerApp)
        }
    }

    @Published var appLanguageMap: [String: DesktopTypingLanguage] {
        didSet {
            guard !isReloading else { return }
            let sanitized = Self.sanitizeAppLanguageMap(appLanguageMap)
            if sanitized != appLanguageMap {
                appLanguageMap = sanitized
                return
            }
            writeAppPreference(sanitized.mapValues(\.rawValue), forKey: Key.appLanguageMap)
        }
    }

    static func defaultEnabledLanguages() -> [DesktopTypingLanguage] {
        DesktopTypingLanguage.supportsLatinAutoAccent ? [.vietnamese, .english] : [.vietnamese]
    }

    /// Added languages shown in Menu Bar, Settings selector, and Shortcuts/Quick Phrases.
    /// Always includes `desktopTypingLanguage` and contains no duplicates.
    var activeMenuLanguages: [DesktopTypingLanguage] {
        var list = Self.normalizeEnabledLanguages(enabledDesktopLanguages)
        if !list.contains(desktopTypingLanguage), DesktopTypingLanguage.availableCases.contains(desktopTypingLanguage) {
            list.append(desktopTypingLanguage)
        }
        return list
    }

    static func normalizeEnabledLanguages(_ raw: [DesktopTypingLanguage]) -> [DesktopTypingLanguage] {
        let allowed = Set(DesktopTypingLanguage.availableCases)
        var seen = Set<DesktopTypingLanguage>()
        var result: [DesktopTypingLanguage] = []
        for lang in raw where allowed.contains(lang) && !seen.contains(lang) {
            seen.insert(lang)
            result.append(lang)
        }
        return result.isEmpty ? [.vietnamese] : result
    }

    static func isTrackableAppBundleID(_ bundleID: String?) -> Bool {
        guard let norm = bundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased(),
              !norm.isEmpty else {
            return false
        }
        if norm.hasPrefix("org.vielotus.inputmethod") {
            return false
        }
        let ignoredSystemAgents: Set<String> = [
            "com.apple.textinputmenuagent",
            "com.apple.loginwindow",
            "com.apple.systemuiserver",
            "com.apple.controlcenter",
            "com.apple.notificationcenterui"
        ]
        return !ignoredSystemAgents.contains(norm)
    }

    static func sanitizeAppLanguageMap(_ map: [String: DesktopTypingLanguage]) -> [String: DesktopTypingLanguage] {
        let allowed = Set(DesktopTypingLanguage.availableCases)
        var cleaned: [String: DesktopTypingLanguage] = [:]
        for (rawID, lang) in map {
            let norm = rawID.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            guard isTrackableAppBundleID(norm), allowed.contains(lang) else { continue }
            cleaned[norm] = lang
            if cleaned.count >= 256 { break }
        }
        return cleaned
    }

    static func nextLanguage(after current: DesktopTypingLanguage, enabled: [DesktopTypingLanguage]) -> DesktopTypingLanguage {
        let ring = normalizeEnabledLanguages(enabled)
        guard ring.count >= 2 else {
            return ring.first ?? current
        }
        guard let idx = ring.firstIndex(of: current) else {
            return ring.first ?? .vietnamese
        }
        return ring[(idx + 1) % ring.count]
    }

    func resolvedLanguage(forBundleID bundleID: String?) -> DesktopTypingLanguage {
        guard DesktopTypingLanguage.supportsLatinAutoAccent else { return .vietnamese }
        if rememberLanguagePerApp,
           Self.isTrackableAppBundleID(bundleID),
           let norm = bundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased(),
           let mapped = appLanguageMap[norm],
           DesktopTypingLanguage.availableCases.contains(mapped) {
            return mapped
        }
        return desktopTypingLanguage
    }

    func selectLanguage(_ language: DesktopTypingLanguage, forBundleID bundleID: String?) {
        let target: DesktopTypingLanguage = DesktopTypingLanguage.supportsLatinAutoAccent ? language : .vietnamese
        let wasBatching = isBatchingPreferenceWrites
        isBatchingPreferenceWrites = true
        if !enabledDesktopLanguages.contains(target) {
            enabledDesktopLanguages = enabledDesktopLanguages + [target]
        }
        desktopTypingLanguage = target
        if rememberLanguagePerApp,
           Self.isTrackableAppBundleID(bundleID),
           let norm = bundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() {
            appLanguageMap[norm] = target
        }
        isBatchingPreferenceWrites = wasBatching
        if !wasBatching {
            notifyPreferencesChanged()
        }
    }

    func applyRuntimeLanguageFromAppSwitch(_ language: DesktopTypingLanguage) {
        let target: DesktopTypingLanguage = DesktopTypingLanguage.supportsLatinAutoAccent ? language : .vietnamese
        guard desktopTypingLanguage != target else { return }
        desktopTypingLanguage = target
    }

    @discardableResult
    func cycleNextLanguage(forBundleID bundleID: String?) -> DesktopTypingLanguage {
        let current = resolvedLanguage(forBundleID: bundleID)
        let next = Self.nextLanguage(after: current, enabled: enabledDesktopLanguages)
        selectLanguage(next, forBundleID: bundleID)
        return next
    }

    func setLanguageEnabled(_ language: DesktopTypingLanguage, enabled: Bool) {
        if enabled {
            if !enabledDesktopLanguages.contains(language) {
                enabledDesktopLanguages = enabledDesktopLanguages + [language]
            }
        } else {
            let remaining = enabledDesktopLanguages.filter { $0 != language }
            guard !remaining.isEmpty else { return }
            enabledDesktopLanguages = remaining
            if desktopTypingLanguage == language, let fallback = remaining.first {
                desktopTypingLanguage = fallback
            }
        }
    }

    func clearAppLanguageHistory() {
        appLanguageMap = [:]
    }

    @Published var onboardingCompleted: Bool {
        didSet {
            guard !isReloading else { return }
            writeAppPreference(onboardingCompleted, forKey: Key.onboardingCompleted)
        }
    }

    let hadPriorInstallPrefsAtInit: Bool

    @Published var launchAtLogin: Bool {
        didSet {
            guard !isReloading else { return }
            defaults.set(launchAtLogin, forKey: Key.launchAtLogin)
            CFPreferencesSetAppValue(
                Key.launchAtLogin as CFString,
                (launchAtLogin as CFBoolean),
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
            applyLaunchAtLoginRegistration(enabled: launchAtLogin)
        }
    }

    public func applyLaunchAtLoginRegistration(enabled: Bool) {
        #if os(macOS)
        guard Bundle.main.bundleURL.pathExtension.lowercased() == "app" else { return }
        if #available(macOS 13.0, *) {
            let service = SMAppService.mainApp
            if enabled {
                if service.status != .enabled {
                    try? service.register()
                }
            } else {
                if service.status == .enabled {
                    try? service.unregister()
                }
            }
        }
        #endif
    }
    
    @Published var uiLanguage: UILanguagePreference {
        didSet {
            guard !isReloading else { return }
            defaults.set(uiLanguage.rawValue, forKey: Key.uiLanguage)
            CFPreferencesSetAppValue(
                Key.uiLanguage as CFString,
                uiLanguage.rawValue as CFString,
                kCFPreferencesCurrentApplication
            )
            flushDefaults()
            L10n.setPreference(uiLanguage)
            NotificationCenter.default.post(name: .vieLotusUILanguageDidChange, object: nil)
            DistributedNotificationCenter.default().postNotificationName(
                Self.preferencesChangedNotification,
                object: nil,
                userInfo: nil,
                deliverImmediately: true
            )
        }
    }

    var resolvedUILanguage: ResolvedUILanguage {
        uiLanguage.resolvedLanguage()
    }

    var isEnglishUI: Bool {
        uiLanguage.resolvedIsEnglish()
    }

    func tr(_ vi: String, _ en: String) -> String {
        SenBoardUIStrings.translate(vi: vi, en: en, language: resolvedUILanguage)
    }

    func fmt(_ vi: String, _ en: String, _ args: CVarArg...) -> String {
        SenBoardUIStrings.format(vi: vi, en: en, language: resolvedUILanguage, arguments: args)
    }

    @Published var engineBackend: EngineBackend {
        didSet {
            defaults.set(engineBackend.rawValue, forKey: Key.engineBackend)
            flushDefaults()
        }
    }
    
    convenience init(defaults: UserDefaults, observeDistributedNotifications: Bool = false) {
        self.init(storageDefaults: defaults, observeDistributedNotifications: observeDistributedNotifications)
    }

    private convenience init() {
        self.init(storageDefaults: .standard, observeDistributedNotifications: true)
    }

    private init(storageDefaults: UserDefaults, observeDistributedNotifications: Bool) {
        self.defaults = storageDefaults
        self.usesStandardDefaults = (storageDefaults === UserDefaults.standard)
        if usesStandardDefaults {
            CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
        }
        let rawMethod: Int
        if usesStandardDefaults,
           let cfNum = CFPreferencesCopyAppValue(Key.inputMethod as CFString, kCFPreferencesCurrentApplication) as? NSNumber {
            rawMethod = cfNum.intValue
        } else {
            rawMethod = defaults.integer(forKey: Key.inputMethod)
        }
        self.inputMethod = InputMethodType(rawValue: Int32(rawMethod)) ?? .telex
        
        self.modernOrthography = Self.readAppPreference(Key.modernOrthography, as: Bool.self, defaults: storageDefaults, usesStandardDefaults: usesStandardDefaults) ?? true
        self.relaxedCoda = defaults.bool(forKey: Key.relaxedCoda)
        self.quickTelex = defaults.bool(forKey: Key.quickTelex)
        self.extendedTelexW = Self.readAppPreference(Key.extendedTelexW, as: Bool.self, defaults: storageDefaults, usesStandardDefaults: usesStandardDefaults) ?? false
        self.vietnameseEnabled = defaults.object(forKey: Key.vietnameseEnabled) as? Bool ?? true
        let storedSmartBilingual = Self.readAppPreference(
            Key.smartBilingual,
            as: Bool.self,
            defaults: storageDefaults,
            usesStandardDefaults: usesStandardDefaults
        )
        let hasPriorInstallPrefs =
            storedSmartBilingual != nil ||
            Self.readAppPreference(Key.grammarProfile, as: String.self, defaults: storageDefaults, usesStandardDefaults: usesStandardDefaults) != nil ||
            Self.readAppPreference(Key.inputMethod, as: Int.self, defaults: storageDefaults, usesStandardDefaults: usesStandardDefaults) != nil ||
            storageDefaults.object(forKey: Key.vietnameseEnabled) != nil
        self.hadPriorInstallPrefsAtInit = hasPriorInstallPrefs
        if let storedSmartBilingual {
            self.smartBilingual = storedSmartBilingual
        } else {
            self.smartBilingual = hasPriorInstallPrefs
            storageDefaults.set(hasPriorInstallPrefs, forKey: Key.smartBilingual)
            if usesStandardDefaults {
                CFPreferencesSetAppValue(
                    Key.smartBilingual as CFString,
                    (hasPriorInstallPrefs as CFBoolean),
                    kCFPreferencesCurrentApplication
                )
            }
        }
        let storedOnboardingCompleted = Self.readAppPreference(
            Key.onboardingCompleted,
            as: Bool.self,
            defaults: storageDefaults,
            usesStandardDefaults: usesStandardDefaults
        )
        if let storedOnboardingCompleted {
            self.onboardingCompleted = storedOnboardingCompleted
        } else {
            self.onboardingCompleted = hasPriorInstallPrefs
            storageDefaults.set(hasPriorInstallPrefs, forKey: Key.onboardingCompleted)
            if usesStandardDefaults {
                CFPreferencesSetAppValue(
                    Key.onboardingCompleted as CFString,
                    (hasPriorInstallPrefs as CFBoolean),
                    kCFPreferencesCurrentApplication
                )
            }
        }
        self.terminalDirectMode = defaults.object(forKey: Key.terminalDirectMode) as? Bool ?? true
        self.passthroughRemoteApps = defaults.object(forKey: Key.passthroughRemoteApps) as? Bool ?? true
        self.enforceABCBaseLayout = defaults.object(forKey: Key.enforceABCBaseLayout) as? Bool ?? false
        self.macroEnabled = defaults.object(forKey: Key.macroEnabled) as? Bool ?? false
        let rawPresentationMode = defaults.string(forKey: Key.presentationModePreference) ?? PresentationModePreference.automatic.rawValue
        self.presentationModePreference = PresentationModePreference(rawValue: rawPresentationMode) ?? .automatic
        let rawStealthStyle = (CFPreferencesCopyAppValue(Key.stealthMarkedTextStyle as CFString, kCFPreferencesCurrentApplication) as? String)
            ?? defaults.string(forKey: Key.stealthMarkedTextStyle)
            ?? StealthMarkedTextStyle.appleStandardSingle.rawValue
        self.stealthMarkedTextStyle = StealthMarkedTextStyle(rawValue: rawStealthStyle) ?? .appleStandardSingle
        self.experimentalVerifiedExplicitRange = (CFPreferencesCopyAppValue(Key.experimentalVerifiedExplicitRange as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.experimentalVerifiedExplicitRange) as? Bool)
            ?? false
        let storedOverrides = defaults.dictionary(forKey: Key.appModeOverrides) as? [String: String] ?? [:]
        self.appModeOverrides = storedOverrides.reduce(into: [:]) { result, entry in
            let bundleID = entry.key.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            if let preference = PresentationModePreference(rawValue: entry.value),
               preference != .automatic,
               !bundleID.isEmpty {
                result[bundleID] = preference
            }
        }
        self.genZMode = (CFPreferencesCopyAppValue(Key.genZMode as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.genZMode) as? Bool)
            ?? false
        self.developerMode = defaults.object(forKey: Key.developerMode) as? Bool ?? false
        self.launchAtLogin = (CFPreferencesCopyAppValue(Key.launchAtLogin as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.launchAtLogin) as? Bool)
            ?? true

        let isStandard = (storageDefaults === UserDefaults.standard)
        let rawDesktopLang = Self.readAppPreference(Key.desktopTypingLanguage, as: String.self, defaults: storageDefaults, usesStandardDefaults: isStandard)
        let parsedDesktopLang = rawDesktopLang.flatMap(DesktopTypingLanguage.init(rawValue:)) ?? .vietnamese
        self.desktopTypingLanguage = DesktopTypingLanguage.supportsLatinAutoAccent ? parsedDesktopLang : .vietnamese
        self.latinAutoAccentEnabled = Self.readAppPreference(Key.latinAutoAccentEnabled, as: Bool.self, defaults: storageDefaults, usesStandardDefaults: isStandard) ?? true
        let rawEnabledLangs = Self.readAppPreference(Key.enabledDesktopLanguages, as: [String].self, defaults: storageDefaults, usesStandardDefaults: isStandard)
        let parsedEnabledLangs = rawEnabledLangs?.compactMap(DesktopTypingLanguage.init(rawValue:)) ?? Self.defaultEnabledLanguages()
        self.enabledDesktopLanguages = Self.normalizeEnabledLanguages(parsedEnabledLangs)
        let rawHotkey = Self.readAppPreference(Key.languageSwitchHotkey, as: String.self, defaults: storageDefaults, usesStandardDefaults: isStandard)
        self.languageSwitchHotkey = rawHotkey.flatMap(LanguageSwitchHotkey.init(rawValue:)) ?? .ctrlShiftL
        let rawSettingsShortcut = Self.readAppPreference(Key.settingsMenuShortcut, as: String.self, defaults: storageDefaults, usesStandardDefaults: isStandard)
        self.settingsMenuShortcut = rawSettingsShortcut.flatMap(SettingsMenuShortcut.init(rawValue:)) ?? .disabled
        self.rememberLanguagePerApp = Self.readAppPreference(Key.rememberLanguagePerApp, as: Bool.self, defaults: storageDefaults, usesStandardDefaults: isStandard) ?? false
        let rawAppMap = Self.readAppPreference(Key.appLanguageMap, as: [String: String].self, defaults: storageDefaults, usesStandardDefaults: isStandard) ?? [:]
        self.appLanguageMap = Self.sanitizeAppLanguageMap(
            rawAppMap.compactMapValues { DesktopTypingLanguage(rawValue: $0) }
        )
        
        let rawGrammarProfile: String
        if let cfStr = CFPreferencesCopyAppValue(Key.grammarProfile as CFString, kCFPreferencesCurrentApplication) as? String {
            rawGrammarProfile = cfStr
        } else {
            rawGrammarProfile = defaults.string(forKey: Key.grammarProfile) ?? GrammarProfile.senFlex.rawValue
        }
        let initialProfile: GrammarProfile = (rawGrammarProfile == GrammarProfile.classic.rawValue) ? .classic : .senFlex
        self.grammarProfile = initialProfile
        defaults.set(initialProfile.rawValue, forKey: Key.grammarProfile)
        // genZMode defaults to false (opt-in via VieLotusIM.genZModeV2).
        
        let rawBackend = defaults.string(forKey: Key.engineBackend) ?? EngineBackend.pureSwift.rawValue
        self.engineBackend = EngineBackend(rawValue: rawBackend) ?? .pureSwift

        let rawUILanguage = (CFPreferencesCopyAppValue(Key.uiLanguage as CFString, kCFPreferencesCurrentApplication) as? String)
            ?? defaults.string(forKey: Key.uiLanguage)
        let resolvedUILanguage = UILanguagePreference.fromStored(rawUILanguage)
        self.uiLanguage = resolvedUILanguage
        L10n.setPreference(resolvedUILanguage)

        if observeDistributedNotifications {
            DistributedNotificationCenter.default().addObserver(
                self,
                selector: #selector(handleExternalPreferencesChange(_:)),
                name: Self.preferencesChangedNotification,
                object: nil
            )
        }
    }

    public static let preferencesChangedNotification = Notification.Name("org.vielotus.inputmethod.preferencesChanged")

    @objc private func handleExternalPreferencesChange(_ notification: Notification) {
        if let sender = notification.object as? String, sender == Self.processNotificationObject {
            return
        }
        if Thread.isMainThread {
            reload()
        } else {
            DispatchQueue.main.async { [weak self] in
                self?.reload()
            }
        }
    }

    public func reload() {
        isReloading = true
        defer { isReloading = false }
        CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
        let rawMethod: Int
        if let cfNum = CFPreferencesCopyAppValue(Key.inputMethod as CFString, kCFPreferencesCurrentApplication) as? NSNumber {
            rawMethod = cfNum.intValue
        } else {
            rawMethod = defaults.integer(forKey: Key.inputMethod)
        }
        let resolvedMethod = InputMethodType(rawValue: Int32(rawMethod)) ?? .telex
        if self.inputMethod != resolvedMethod {
            self.inputMethod = resolvedMethod
        }

        let rawGrammarProfile: String
        if let cfStr = CFPreferencesCopyAppValue(Key.grammarProfile as CFString, kCFPreferencesCurrentApplication) as? String {
            rawGrammarProfile = cfStr
        } else {
            rawGrammarProfile = defaults.string(forKey: Key.grammarProfile) ?? GrammarProfile.senFlex.rawValue
        }
        let resolvedProfile: GrammarProfile = (rawGrammarProfile == GrammarProfile.classic.rawValue) ? .classic : .senFlex
        if self.grammarProfile != resolvedProfile {
            self.grammarProfile = resolvedProfile
        }

        let resolvedModernOrthography = readAppPreference(Key.modernOrthography, as: Bool.self) ?? true
        if self.modernOrthography != resolvedModernOrthography {
            self.modernOrthography = resolvedModernOrthography
        }
        self.relaxedCoda = defaults.bool(forKey: Key.relaxedCoda)
        self.quickTelex = defaults.bool(forKey: Key.quickTelex)
        let resolvedExtendedTelexW = readAppPreference(Key.extendedTelexW, as: Bool.self) ?? false
        if self.extendedTelexW != resolvedExtendedTelexW {
            self.extendedTelexW = resolvedExtendedTelexW
        }
        self.vietnameseEnabled = defaults.object(forKey: Key.vietnameseEnabled) as? Bool ?? true
        let resolvedSmartBilingual = readAppPreference(Key.smartBilingual, as: Bool.self) ?? false
        if self.smartBilingual != resolvedSmartBilingual {
            self.smartBilingual = resolvedSmartBilingual
        }
        if let resolvedOnboarding = readAppPreference(Key.onboardingCompleted, as: Bool.self),
           self.onboardingCompleted != resolvedOnboarding {
            self.onboardingCompleted = resolvedOnboarding
        }
        self.terminalDirectMode = defaults.object(forKey: Key.terminalDirectMode) as? Bool ?? true
        self.passthroughRemoteApps = defaults.object(forKey: Key.passthroughRemoteApps) as? Bool ?? true
        self.enforceABCBaseLayout = defaults.object(forKey: Key.enforceABCBaseLayout) as? Bool ?? false
        self.macroEnabled = defaults.object(forKey: Key.macroEnabled) as? Bool ?? false
        let rawPresentationMode = defaults.string(forKey: Key.presentationModePreference) ?? PresentationModePreference.automatic.rawValue
        self.presentationModePreference = PresentationModePreference(rawValue: rawPresentationMode) ?? .automatic
        let rawStealthStyle = (CFPreferencesCopyAppValue(Key.stealthMarkedTextStyle as CFString, kCFPreferencesCurrentApplication) as? String)
            ?? defaults.string(forKey: Key.stealthMarkedTextStyle)
            ?? StealthMarkedTextStyle.appleStandardSingle.rawValue
        self.stealthMarkedTextStyle = StealthMarkedTextStyle(rawValue: rawStealthStyle) ?? .appleStandardSingle
        self.experimentalVerifiedExplicitRange = (CFPreferencesCopyAppValue(Key.experimentalVerifiedExplicitRange as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.experimentalVerifiedExplicitRange) as? Bool)
            ?? false
        let storedOverrides = defaults.dictionary(forKey: Key.appModeOverrides) as? [String: String] ?? [:]
        self.appModeOverrides = storedOverrides.reduce(into: [:]) { result, entry in
            let bundleID = entry.key.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            if let preference = PresentationModePreference(rawValue: entry.value),
               preference != .automatic,
               !bundleID.isEmpty {
                result[bundleID] = preference
            }
        }
        self.genZMode = (CFPreferencesCopyAppValue(Key.genZMode as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.genZMode) as? Bool)
            ?? false
        self.developerMode = defaults.object(forKey: Key.developerMode) as? Bool ?? false
        self.launchAtLogin = (CFPreferencesCopyAppValue(Key.launchAtLogin as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.launchAtLogin) as? Bool)
            ?? true

        let rawDesktopLang = readAppPreference(Key.desktopTypingLanguage, as: String.self)
        let resolvedDesktopLang: DesktopTypingLanguage = DesktopTypingLanguage.supportsLatinAutoAccent
            ? (rawDesktopLang.flatMap(DesktopTypingLanguage.init(rawValue:)) ?? .vietnamese)
            : .vietnamese
        if self.desktopTypingLanguage != resolvedDesktopLang {
            self.desktopTypingLanguage = resolvedDesktopLang
        }
        let resolvedLatinAutoAccent = readAppPreference(Key.latinAutoAccentEnabled, as: Bool.self) ?? true
        if self.latinAutoAccentEnabled != resolvedLatinAutoAccent {
            self.latinAutoAccentEnabled = resolvedLatinAutoAccent
        }
        let rawEnabledLangs = readAppPreference(Key.enabledDesktopLanguages, as: [String].self)
        let resolvedEnabledLangs = Self.normalizeEnabledLanguages(
            rawEnabledLangs?.compactMap(DesktopTypingLanguage.init(rawValue:)) ?? Self.defaultEnabledLanguages()
        )
        if self.enabledDesktopLanguages != resolvedEnabledLangs {
            self.enabledDesktopLanguages = resolvedEnabledLangs
        }
        let rawHotkey = readAppPreference(Key.languageSwitchHotkey, as: String.self)
        let resolvedHotkey = rawHotkey.flatMap(LanguageSwitchHotkey.init(rawValue:)) ?? .ctrlShiftL
        if self.languageSwitchHotkey != resolvedHotkey {
            self.languageSwitchHotkey = resolvedHotkey
        }
        let rawSettingsShortcut = readAppPreference(Key.settingsMenuShortcut, as: String.self)
        let resolvedSettingsShortcut = rawSettingsShortcut.flatMap(SettingsMenuShortcut.init(rawValue:)) ?? .disabled
        if self.settingsMenuShortcut != resolvedSettingsShortcut {
            self.settingsMenuShortcut = resolvedSettingsShortcut
        }
        let resolvedRemember = readAppPreference(Key.rememberLanguagePerApp, as: Bool.self) ?? false
        if self.rememberLanguagePerApp != resolvedRemember {
            self.rememberLanguagePerApp = resolvedRemember
        }
        let rawAppMap = readAppPreference(Key.appLanguageMap, as: [String: String].self) ?? [:]
        let resolvedAppMap = Self.sanitizeAppLanguageMap(
            rawAppMap.compactMapValues { DesktopTypingLanguage(rawValue: $0) }
        )
        if self.appLanguageMap != resolvedAppMap {
            self.appLanguageMap = resolvedAppMap
        }

        let rawBackend = defaults.string(forKey: Key.engineBackend) ?? EngineBackend.pureSwift.rawValue
        self.engineBackend = EngineBackend(rawValue: rawBackend) ?? .pureSwift

        let rawUILanguage = (CFPreferencesCopyAppValue(Key.uiLanguage as CFString, kCFPreferencesCurrentApplication) as? String)
            ?? defaults.string(forKey: Key.uiLanguage)
        let resolvedUILanguage = UILanguagePreference.fromStored(rawUILanguage)
        self.uiLanguage = resolvedUILanguage
        L10n.setPreference(resolvedUILanguage)
        ClientAdapter.resetDynamicMarkedText()
    }
}
