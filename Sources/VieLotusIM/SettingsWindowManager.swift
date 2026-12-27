// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Cocoa
import SwiftUI

final class SettingsWindowManager: NSObject, NSWindowDelegate {
    static let shared = SettingsWindowManager()
    static let preferredContentSize = NSSize(width: 740, height: 624)
    static let openFeedbackSheetNotification = Notification.Name("org.vielotus.inputmethod.openFeedbackSheet")

    private var window: NSWindow?
    private var languageObserver: NSObjectProtocol?

    var isSettingsWindowVisible: Bool {
        window?.isVisible == true
    }

    func showFeedbackSheet() {
        showSettingsWindow()
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) {
            NotificationCenter.default.post(name: Self.openFeedbackSheetNotification, object: nil)
        }
    }

    func showSettingsWindow() {
        DispatchQueue.main.async {
            if let frontID = NSWorkspace.shared.frontmostApplication?.bundleIdentifier {
                VieLotusIMController.recordExternalAppBundleID(frontID)
            }
            NSApp.setActivationPolicy(.regular)

            if let existingWindow = self.window {
                existingWindow.setContentSize(Self.preferredContentSize)
                self.bringWindowToFront(existingWindow)
                return
            }

            let settingsView = SettingsView()
            let hostingController = NSHostingController(rootView: settingsView)

            let newWindow = NSWindow(
                contentRect: NSRect(origin: .zero, size: Self.preferredContentSize),
                styleMask: [.titled, .closable, .miniaturizable],
                backing: .buffered,
                defer: false
            )

            newWindow.title = L10n.tr("Cài đặt SenBoard", "SenBoard Settings")
            newWindow.titlebarAppearsTransparent = false
            newWindow.isMovableByWindowBackground = true
            newWindow.collectionBehavior.insert([.moveToActiveSpace, .fullScreenAuxiliary])
            newWindow.contentViewController = hostingController
            newWindow.setContentSize(Self.preferredContentSize)
            newWindow.contentMinSize = Self.preferredContentSize
            self.centerWindowOnActiveScreen(newWindow)
            newWindow.isReleasedWhenClosed = false
            newWindow.delegate = self

            self.window = newWindow
            if self.languageObserver == nil {
                self.languageObserver = NotificationCenter.default.addObserver(
                    forName: .vieLotusUILanguageDidChange,
                    object: nil,
                    queue: .main
                ) { [weak newWindow] _ in
                    newWindow?.title = L10n.tr("Cài đặt SenBoard", "SenBoard Settings")
                }
            }
            self.bringWindowToFront(newWindow)
        }
    }

    private func centerWindowOnActiveScreen(_ targetWindow: NSWindow) {
        let mouseLocation = NSEvent.mouseLocation
        if let activeScreen = NSScreen.screens.first(where: { NSMouseInRect(mouseLocation, $0.frame, false) }) ?? NSScreen.main {
            let visible = activeScreen.visibleFrame
            let size = targetWindow.frame.size
            let origin = NSPoint(
                x: visible.midX - size.width / 2.0,
                y: visible.midY - size.height / 2.0
            )
            targetWindow.setFrameOrigin(origin)
        } else {
            targetWindow.center()
        }
    }

    private func bringWindowToFront(_ targetWindow: NSWindow) {
        targetWindow.collectionBehavior.insert([.moveToActiveSpace, .fullScreenAuxiliary])
        if targetWindow.isMiniaturized {
            targetWindow.deminiaturize(nil)
        }
        activateApp()
        targetWindow.orderFrontRegardless()
        targetWindow.makeKeyAndOrderFront(nil)

        // TextInputMenuAgent finishes dismissing the Input Menu dropdown ~20–60ms after
        // invoking openSettings() and can restore focus to the host app; the .accessory -> .regular
        // activation policy transform also settles asynchronously. Re-assert foreground once.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.08) { [weak self, weak targetWindow] in
            guard let self, let targetWindow, self.window === targetWindow, targetWindow.isVisible else {
                return
            }
            self.activateApp()
            targetWindow.orderFrontRegardless()
            targetWindow.makeKeyAndOrderFront(nil)
        }
    }

    private func activateApp() {
        // Cooperative NSApp.activate() on macOS 14+ is silently ignored when an InputMethodKit
        // server is invoked from TextInputMenuAgent without cooperative yield from the active app.
        NSRunningApplication.current.activate(options: [.activateAllWindows, .activateIgnoringOtherApps])
        NSApp.activate(ignoringOtherApps: true)
    }
    
    func windowWillClose(_ notification: Notification) {
        if !OnboardingWindowManager.shared.isOnboardingWindowVisible {
            NSApp.setActivationPolicy(.accessory)
        }
        guard let closedWindow = notification.object as? NSWindow,
              closedWindow === self.window else {
            return
        }
        closedWindow.delegate = nil
        if let observer = self.languageObserver {
            NotificationCenter.default.removeObserver(observer)
            self.languageObserver = nil
        }
        DispatchQueue.main.async { [weak self] in
            guard let self, self.window === closedWindow else { return }
            closedWindow.contentViewController = nil
            self.window = nil
        }
    }
}
