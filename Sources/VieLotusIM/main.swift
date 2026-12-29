// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Cocoa
import InputMethodKit
import VieLotusCore
import VieLotusTrace

final class VieLotusIMAppDelegate: NSObject, NSApplicationDelegate {
    private var server: IMKServer?
    private var checkinGate = IMKServerCheckinGate(maxWaitSeconds: 1.0)
    private var launchGateStartTime: TimeInterval = 0
    private var retainedRunningApp: NSRunningApplication?
    private var launchObserver: NSKeyValueObservation?
    private var checkinTimer: Timer?
    private var memoryPressureSource: DispatchSourceMemoryPressure?
    private var workspaceObservers: [NSObjectProtocol] = []
    private let explicitOnboardingLaunch: Bool
    private let initialOnboardingStep: OnboardingStep

    init(explicitOnboardingLaunch: Bool = false, initialOnboardingStep: OnboardingStep = .welcome) {
        self.explicitOnboardingLaunch = explicitOnboardingLaunch
        self.initialOnboardingStep = initialOnboardingStep
        super.init()

        // 1. Inject macOS Spell Checker Provider immediately
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
    }

    private func startIMKServerIfReady(runningApp: NSRunningApplication) {
        let elapsed = max(0, ProcessInfo.processInfo.systemUptime - launchGateStartTime)
        let action = checkinGate.evaluate(
            isFinishedLaunching: runningApp.isFinishedLaunching,
            elapsedSeconds: elapsed
        )
        guard action == .startNow else { return }

        launchObserver?.invalidate()
        launchObserver = nil
        checkinTimer?.invalidate()
        checkinTimer = nil
        retainedRunningApp = nil

        let connectionName = Bundle.main.infoDictionary?["InputMethodConnectionName"] as? String ?? "org.vielotus.inputmethod.VieLotusIM_Connection"
        let bundleID = Bundle.main.bundleIdentifier ?? "org.vielotus.inputmethod.VieLotusIM"
        server = IMKServer(name: connectionName, bundleIdentifier: bundleID)
        NSLog("SenBoard (VieLotusIM): InputMethodKit server started (isFinishedLaunching=\(runningApp.isFinishedLaunching), elapsed=\(String(format: "%.3f", elapsed))s, connection=\(connectionName), bundleID=\(bundleID))")
    }

    /// Defers `IMKServer` creation until `NSRunningApplication.current.isFinishedLaunching` is
    /// `true` so Apple's `_IMKServerModern` 10 ms one-shot check-in timer cannot miss
    /// `NSApplicationDidFinishLaunchingNotification` when `launchservicesd` lags during login.
    /// On normal launches (`isFinishedLaunching == true`), creates `IMKServer` immediately with 0 ms delay.
    private func armIMKServerCheckin() {
        let currentApp = NSRunningApplication.current
        launchGateStartTime = ProcessInfo.processInfo.systemUptime

        startIMKServerIfReady(runningApp: currentApp)
        guard !checkinGate.hasStarted else { return }

        retainedRunningApp = currentApp
        launchObserver = currentApp.observe(\.isFinishedLaunching, options: [.initial, .new]) { [weak self] app, _ in
            DispatchQueue.main.async {
                self?.startIMKServerIfReady(runningApp: app)
            }
        }
        let timer = Timer(timeInterval: 0.05, repeats: true) { [weak self] _ in
            guard let self else { return }
            self.startIMKServerIfReady(runningApp: self.retainedRunningApp ?? NSRunningApplication.current)
        }
        RunLoop.main.add(timer, forMode: .common)
        checkinTimer = timer
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        // Register IMKServer immediately once LaunchServices reports isFinishedLaunching == true
        armIMKServerCheckin()
        NSLog("SenBoard (VieLotusIM): Application finished launching and ready for input")

        // Pre-warm NaturalLanguage recognizer & bilingual lookup tables off the main thread
        SmartBilingualDetector.warmUpModelsAsync()

        let prefs = Preferences.shared
        let shouldShowOnboarding = OnboardingPracticeSpec.shouldAutoShowOnLaunch(
            onboardingCompleted: prefs.onboardingCompleted,
            hasPriorInstallPrefs: prefs.hadPriorInstallPrefsAtInit,
            isAppBundle: Bundle.main.bundleURL.pathExtension.lowercased() == "app",
            systemUptimeSeconds: ProcessInfo.processInfo.systemUptime,
            suppressedByEnvironment: ProcessInfo.processInfo.environment["VIELOTUS_NO_ONBOARDING"] == "1",
            explicitLaunchRequested: explicitOnboardingLaunch
        )
        if shouldShowOnboarding {
            let delay: TimeInterval = explicitOnboardingLaunch ? 0.15 : 0.6
            let targetStep = initialOnboardingStep
            DispatchQueue.main.asyncAfter(deadline: .now() + delay) {
                OnboardingWindowManager.shared.show(initialStep: targetStep)
            }
        }

        // Proactively release bilingual/NLP caches when macOS signals memory pressure
        let pressureSource = DispatchSource.makeMemoryPressureSource(
            eventMask: [.warning, .critical],
            queue: DispatchQueue.global(qos: .utility)
        )
        pressureSource.setEventHandler {
            SmartBilingualDetector.purgeMemoryForLowMemoryWarning()
            ClientAdapter.purgeTransientCaches()
        }
        pressureSource.resume()
        memoryPressureSource = pressureSource

        // Handle macOS sleep, hibernation wake, screen lock, and Fast User Switch cleanly
        // so weeks-long daemon uptime never retains stale composing buffers, stuck stall
        // breakers, or stale SecureInput caches.
        let wsCenter = NSWorkspace.shared.notificationCenter
        let sleepOrResignNames: [NSNotification.Name] = [
            NSWorkspace.willSleepNotification,
            NSWorkspace.screensDidSleepNotification,
            NSWorkspace.sessionDidResignActiveNotification,
        ]
        for name in sleepOrResignNames {
            let obs = wsCenter.addObserver(forName: name, object: nil, queue: .main) { _ in
                ClientStallBreaker.shared.clear()
                SecureInputMonitor.shared.invalidate()
                ClientAdapter.purgeTransientCaches()
                NotificationCenter.default.post(name: VieLotusIMController.systemLifecycleResetNotification, object: nil)
                CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
            }
            workspaceObservers.append(obs)
        }
        let wakeOrResumeNames: [NSNotification.Name] = [
            NSWorkspace.didWakeNotification,
            NSWorkspace.screensDidWakeNotification,
            NSWorkspace.sessionDidBecomeActiveNotification,
        ]
        for name in wakeOrResumeNames {
            let obs = wsCenter.addObserver(forName: name, object: nil, queue: .main) { _ in
                ClientStallBreaker.shared.clear()
                SecureInputMonitor.shared.invalidate()
                ClientAdapter.reloadPresentationRulesIfChanged()
                MacroEngine.shared.reloadAllFromDiskIfChanged()
                NotificationCenter.default.post(name: VieLotusIMController.systemLifecycleResetNotification, object: nil)
            }
            workspaceObservers.append(obs)
        }
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        if !flag {
            if !Preferences.shared.onboardingCompleted {
                OnboardingWindowManager.shared.show()
            } else {
                SettingsWindowManager.shared.showSettingsWindow()
            }
        }
        return true
    }

    func applicationWillTerminate(_ notification: Notification) {
        NSLog("SenBoard (VieLotusIM): InputMethodKit server terminating")
        launchObserver?.invalidate()
        launchObserver = nil
        checkinTimer?.invalidate()
        checkinTimer = nil
        retainedRunningApp = nil
        let wsCenter = NSWorkspace.shared.notificationCenter
        for obs in workspaceObservers {
            wsCenter.removeObserver(obs)
        }
        workspaceObservers.removeAll()
        memoryPressureSource?.cancel()
        memoryPressureSource = nil
        CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication)
    }
}

private func runVieLotusIMMain() -> Never {
    if let regIdx = CommandLine.arguments.firstIndex(of: "--register-source") {
        let appPath: String = {
            if regIdx + 1 < CommandLine.arguments.count,
               !CommandLine.arguments[regIdx + 1].hasPrefix("-") {
                return CommandLine.arguments[regIdx + 1]
            }
            return Bundle.main.bundlePath
        }()
        let bundleID = Bundle.main.bundleIdentifier ?? InputSourceStatus.defaultBundleID
        let result = InputSourceDoctor.registerInputSource(appPath: appPath, bundleID: bundleID)
        if !result.succeeded, let msg = result.errorMessage {
            FileHandle.standardError.write(Data("Error: \(msg)\n".utf8))
        }
        exit(result.succeeded ? 0 : 1)
    }

    if CommandLine.arguments.contains("--status") || CommandLine.arguments.contains("--doctor") {
        let bundleID = Bundle.main.bundleIdentifier ?? InputSourceStatus.defaultBundleID
        let status = InputSourceDoctor.inspect(bundleID: bundleID)
        if CommandLine.arguments.contains("--json") {
            print(status.jsonReport())
        } else {
            print(status.humanReadableReport())
        }
        exit(0)
    }

    if let clipIdx = CommandLine.arguments.firstIndex(of: "--convert-clipboard") {
        let modeArg = (clipIdx + 1 < CommandLine.arguments.count && !CommandLine.arguments[clipIdx + 1].hasPrefix("-"))
            ? CommandLine.arguments[clipIdx + 1]
            : "nfd"
        guard let mode = ClipboardCharsetMode.parseCLI(modeArg) else {
            FileHandle.standardError.write(Data("Usage: VieLotusIM --convert-clipboard <nfd|tcvn3|vni|strip|upper|lower|title|to-tcvn3|to-vni>\n".utf8))
            exit(2)
        }
        let pasteboard = NSPasteboard.general
        guard let currentText = pasteboard.string(forType: .string), !currentText.isEmpty else {
            exit(0)
        }
        let converted = ClipboardCharsetConverter.convert(currentText, mode: mode)
        if !converted.utf16.elementsEqual(currentText.utf16) {
            pasteboard.clearContents()
            pasteboard.setString(converted, forType: .string)
        }
        exit(0)
    }

    let prefsDomain = (Bundle.main.bundleIdentifier ?? InputSourceStatus.defaultBundleID) as CFString
    let desktopLangKey = "VieLotusIM.desktopTypingLanguage" as CFString
    let enabledLangsKey = "VieLotusIM.enabledDesktopLanguages" as CFString

    func readActiveLanguageCLI() -> String {
        CFPreferencesAppSynchronize(prefsDomain)
        let raw = CFPreferencesCopyAppValue(desktopLangKey, prefsDomain) as? String ?? "vi"
        return LanguageCLIControl.canonicalCode(for: raw) ?? "vi"
    }

    func applyLanguageCLI(_ rawTarget: String) -> String? {
        CFPreferencesAppSynchronize(prefsDomain)
        let storedEnabled = CFPreferencesCopyAppValue(enabledLangsKey, prefsDomain) as? [String]
        let trimmed = rawTarget.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        let target: String
        if trimmed == "next" {
            let current = readActiveLanguageCLI()
            target = LanguageCLIControl.nextLanguage(current: current, enabledCodes: storedEnabled)
        } else if let canonical = LanguageCLIControl.canonicalCode(for: rawTarget) {
            target = canonical
        } else {
            return nil
        }

        let updatedEnabled = LanguageCLIControl.ensureEnabled(code: target, enabledCodes: storedEnabled)
        CFPreferencesSetAppValue(desktopLangKey, target as CFString, prefsDomain)
        CFPreferencesSetAppValue(enabledLangsKey, updatedEnabled as CFArray, prefsDomain)
        CFPreferencesAppSynchronize(prefsDomain)
        DistributedNotificationCenter.default().postNotificationName(
            Preferences.preferencesChangedNotification,
            object: "cli-pid-\(ProcessInfo.processInfo.processIdentifier)",
            userInfo: nil,
            deliverImmediately: true
        )
        return target
    }

    if CommandLine.arguments.contains("--get-lang") {
        print(readActiveLanguageCLI())
        exit(0)
    }

    if let setLangIdx = CommandLine.arguments.firstIndex(of: "--set-lang") {
        let arg = (setLangIdx + 1 < CommandLine.arguments.count && !CommandLine.arguments[setLangIdx + 1].hasPrefix("-"))
            ? CommandLine.arguments[setLangIdx + 1]
            : ""
        guard !arg.isEmpty, let applied = applyLanguageCLI(arg) else {
            FileHandle.standardError.write(Data("Usage: VieLotusIM --set-lang <vi|en|es|pt|fr|de|id|it|next>\n".utf8))
            exit(2)
        }
        print(applied)
        exit(0)
    }

    if let imSelIdx = CommandLine.arguments.firstIndex(of: "--im-select") {
        if imSelIdx + 1 < CommandLine.arguments.count,
           !CommandLine.arguments[imSelIdx + 1].hasPrefix("-") {
            let arg = CommandLine.arguments[imSelIdx + 1]
            guard let applied = applyLanguageCLI(arg) else {
                FileHandle.standardError.write(Data("Usage: VieLotusIM --im-select [vi|en|es|pt|fr|de|id|it|next]\n".utf8))
                exit(2)
            }
            print(applied)
        } else {
            print(readActiveLanguageCLI())
        }
        exit(0)
    }

    let explicitOnboarding = CommandLine.arguments.contains("--onboarding")
        || UserDefaults.standard.bool(forKey: "showOnboarding")
    let initialStep: OnboardingStep = {
        if let idx = CommandLine.arguments.firstIndex(of: "--onboarding-step"),
           idx + 1 < CommandLine.arguments.count,
           let raw = Int(CommandLine.arguments[idx + 1]),
           let parsed = OnboardingStep(rawValue: raw) {
            return parsed
        }
        return .welcome
    }()

    let app = NSApplication.shared
    let delegate = VieLotusIMAppDelegate(
        explicitOnboardingLaunch: explicitOnboarding,
        initialOnboardingStep: initialStep
    )
    app.delegate = delegate
    withExtendedLifetime(delegate) {
        app.run()
    }
    exit(0)
}

runVieLotusIMMain()
