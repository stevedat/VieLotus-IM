// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Cocoa
import InputMethodKit
import VieLotusCore
import VieLotusTrace

final class VieLotusIMAppDelegate: NSObject, NSApplicationDelegate {
    private var server: IMKServer?
    private var memoryPressureSource: DispatchSourceMemoryPressure?
    private var workspaceObservers: [NSObjectProtocol] = []

    override init() {
        super.init()

        // 1. Inject macOS Spell Checker Provider immediately
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()

        // 2. Register IMKServer synchronously before runloop starts to prevent cold-start IPC drop
        let connectionName = Bundle.main.infoDictionary?["InputMethodConnectionName"] as? String ?? "org.vielotus.inputmethod.VieLotusIM_Connection"
        let bundleID = Bundle.main.bundleIdentifier ?? "org.vielotus.inputmethod.VieLotusIM"
        server = IMKServer(name: connectionName, bundleIdentifier: bundleID)
        NSLog("SenBoard (VieLotusIM): InputMethodKit server started synchronously with connection: \(connectionName), bundleID: \(bundleID)")
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        NSLog("SenBoard (VieLotusIM): Application finished launching and ready for input")

        // Pre-warm NaturalLanguage recognizer & bilingual lookup tables off the main thread
        SmartBilingualDetector.warmUpModelsAsync()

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

    func applicationWillTerminate(_ notification: Notification) {
        NSLog("SenBoard (VieLotusIM): InputMethodKit server terminating")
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

    let app = NSApplication.shared
    let delegate = VieLotusIMAppDelegate()
    app.delegate = delegate
    withExtendedLifetime(delegate) {
        app.run()
    }
    exit(0)
}

runVieLotusIMMain()
