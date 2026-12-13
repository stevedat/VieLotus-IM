// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import VieLotusCore
import Foundation
import Combine
#if os(macOS)
import ServiceManagement
#endif

public enum EngineBackend: String, CaseIterable, Sendable {
    case pureSwift = "pureSwift" // LotusEngine (Pure Swift 6)
}

final class Preferences: ObservableObject {
    static let shared = Preferences()
    private let defaults = UserDefaults.standard
    private var isReloading = false
    
    private enum Key {
        static let inputMethod = "VieLotusIM.inputMethod"
        static let modernOrthography = "VieLotusIM.modernOrthography"
        static let relaxedCoda = "VieLotusIM.relaxedCoda"
        static let quickTelex = "VieLotusIM.quickTelex"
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
        static let uiLanguage = UILanguagePreference.userDefaultsKey
    }
    
    private func flushDefaults() {
        CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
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
            defaults.set(modernOrthography, forKey: Key.modernOrthography)
            flushDefaults()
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
    
    @Published var vietnameseEnabled: Bool {
        didSet {
            defaults.set(vietnameseEnabled, forKey: Key.vietnameseEnabled)
            flushDefaults()
        }
    }
    
    @Published var smartBilingual: Bool {
        didSet {
            guard !isReloading else { return }
            defaults.set(smartBilingual, forKey: Key.smartBilingual)
            CFPreferencesSetAppValue(
                Key.smartBilingual as CFString,
                (smartBilingual as CFBoolean),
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

    var isEnglishUI: Bool {
        uiLanguage.resolvedIsEnglish()
    }

    func tr(_ vi: String, _ en: String) -> String {
        isEnglishUI ? en : vi
    }

    @Published var engineBackend: EngineBackend {
        didSet {
            defaults.set(engineBackend.rawValue, forKey: Key.engineBackend)
            flushDefaults()
        }
    }
    
    private init() {
        CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
        let rawMethod: Int
        if let cfNum = CFPreferencesCopyAppValue(Key.inputMethod as CFString, kCFPreferencesCurrentApplication) as? NSNumber {
            rawMethod = cfNum.intValue
        } else {
            rawMethod = defaults.integer(forKey: Key.inputMethod)
        }
        self.inputMethod = InputMethodType(rawValue: Int32(rawMethod)) ?? .telex
        
        self.modernOrthography = true
        self.relaxedCoda = defaults.bool(forKey: Key.relaxedCoda)
        self.quickTelex = defaults.bool(forKey: Key.quickTelex)
        self.vietnameseEnabled = defaults.object(forKey: Key.vietnameseEnabled) as? Bool ?? true
        self.smartBilingual = (CFPreferencesCopyAppValue(Key.smartBilingual as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.smartBilingual) as? Bool)
            ?? true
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
        
        let rawGrammarProfile: String
        if let cfStr = CFPreferencesCopyAppValue(Key.grammarProfile as CFString, kCFPreferencesCurrentApplication) as? String {
            rawGrammarProfile = cfStr
        } else {
            rawGrammarProfile = defaults.string(forKey: Key.grammarProfile) ?? GrammarProfile.senFlex.rawValue
        }
        let initialProfile: GrammarProfile = (rawGrammarProfile == GrammarProfile.classic.rawValue) ? .classic : .senFlex
        self.grammarProfile = initialProfile
        defaults.set(initialProfile.rawValue, forKey: Key.grammarProfile)
        defaults.set(true, forKey: Key.modernOrthography)
        // genZMode defaults to false (opt-in via VieLotusIM.genZModeV2).
        
        let rawBackend = defaults.string(forKey: Key.engineBackend) ?? EngineBackend.pureSwift.rawValue
        self.engineBackend = EngineBackend(rawValue: rawBackend) ?? .pureSwift

        let rawUILanguage = (CFPreferencesCopyAppValue(Key.uiLanguage as CFString, kCFPreferencesCurrentApplication) as? String)
            ?? defaults.string(forKey: Key.uiLanguage)
        let resolvedUILanguage = UILanguagePreference.fromStored(rawUILanguage)
        self.uiLanguage = resolvedUILanguage
        L10n.setPreference(resolvedUILanguage)

        DistributedNotificationCenter.default().addObserver(
            self,
            selector: #selector(handleExternalPreferencesChange),
            name: Self.preferencesChangedNotification,
            object: nil
        )
    }

    public static let preferencesChangedNotification = Notification.Name("org.vielotus.inputmethod.preferencesChanged")

    @objc private func handleExternalPreferencesChange() {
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

        self.modernOrthography = true
        self.relaxedCoda = defaults.bool(forKey: Key.relaxedCoda)
        self.quickTelex = defaults.bool(forKey: Key.quickTelex)
        self.vietnameseEnabled = defaults.object(forKey: Key.vietnameseEnabled) as? Bool ?? true
        let resolvedSmartBilingual = (CFPreferencesCopyAppValue(Key.smartBilingual as CFString, kCFPreferencesCurrentApplication) as? Bool)
            ?? (defaults.object(forKey: Key.smartBilingual) as? Bool)
            ?? true
        if self.smartBilingual != resolvedSmartBilingual {
            self.smartBilingual = resolvedSmartBilingual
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
