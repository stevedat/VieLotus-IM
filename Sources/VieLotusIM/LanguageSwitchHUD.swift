// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#if os(macOS)
import AppKit
import Foundation
import VieLotusCore

/// Non-activating translucent HUD pill shown briefly when switching Desktop typing languages.
/// Pure AppKit (`NSPanel`), zero focus stealing and zero Accessibility permissions.
final class LanguageSwitchHUD {
    static let shared = LanguageSwitchHUD()

    private var panel: NSPanel?
    private var flagLabel: NSTextField?
    private var badgeLabel: NSTextField?
    private var titleLabel: NSTextField?
    private var subtitleLabel: NSTextField?
    private var hideWorkItem: DispatchWorkItem?

    private static var isRunningTests: Bool {
        ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] != nil || NSClassFromString("XCTestCase") != nil
    }

    private init() {}

    func show(language: DesktopTypingLanguage, uiLanguage: ResolvedUILanguage = L10n.resolvedLanguage, hotkeyHint: String = "") {
        guard !Self.isRunningTests else { return }
        DispatchQueue.main.async { [weak self] in
            self?.presentOnMain(language: language, uiLanguage: uiLanguage, hotkeyHint: hotkeyHint)
        }
    }

    private func presentOnMain(language: DesktopTypingLanguage, uiLanguage: ResolvedUILanguage, hotkeyHint: String) {
        let hudPanel = ensurePanel()
        flagLabel?.stringValue = language.flagEmoji
        badgeLabel?.stringValue = language.shortBadge
        titleLabel?.stringValue = language.shortTitle(uiLanguage: uiLanguage)

        if let sub = subtitleLabel {
            if hotkeyHint.isEmpty {
                sub.isHidden = true
            } else {
                sub.stringValue = hotkeyHint
                sub.isHidden = false
            }
        }

        if let contentView = hudPanel.contentView {
            contentView.layoutSubtreeIfNeeded()
            let fitting = contentView.fittingSize
            let width = max(210, ceil(fitting.width) + 28)
            let height = CGFloat(54)

            let mouse = NSEvent.mouseLocation
            let screen = NSScreen.screens.first(where: { NSMouseInRect(mouse, $0.frame, false) })
                ?? NSScreen.main
                ?? NSScreen.screens.first
            let visible = screen?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1280, height: 800)
            let originX = visible.midX - (width / 2.0)
            let originY = visible.minY + max(84, visible.height * 0.16)
            hudPanel.setFrame(NSRect(x: originX, y: originY, width: width, height: height), display: true)
        }

        hideWorkItem?.cancel()
        hudPanel.alphaValue = 0.0
        hudPanel.orderFrontRegardless()
        NSAnimationContext.runAnimationGroup { ctx in
            ctx.duration = 0.08
            hudPanel.animator().alphaValue = 1.0
        }

        let work = DispatchWorkItem { [weak self] in
            guard let self, let activePanel = self.panel else { return }
            NSAnimationContext.runAnimationGroup({ ctx in
                ctx.duration = 0.18
                activePanel.animator().alphaValue = 0.0
            }, completionHandler: {
                if activePanel.alphaValue <= 0.01 {
                    activePanel.orderOut(nil)
                }
            })
        }
        hideWorkItem = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.85, execute: work)
    }

    private func ensurePanel() -> NSPanel {
        if let existing = panel {
            return existing
        }
        let p = NSPanel(
            contentRect: NSRect(x: 0, y: 0, width: 240, height: 54),
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        p.level = .statusBar
        p.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .transient, .ignoresCycle]
        p.isOpaque = false
        p.backgroundColor = .clear
        p.ignoresMouseEvents = true
        p.hasShadow = true
        p.hidesOnDeactivate = false

        let fx = NSVisualEffectView(frame: NSRect(x: 0, y: 0, width: 240, height: 54))
        fx.material = .hudWindow
        fx.blendingMode = .behindWindow
        fx.state = .active
        fx.wantsLayer = true
        fx.layer?.cornerRadius = 14
        fx.layer?.masksToBounds = true
        fx.layer?.borderWidth = 0.75
        fx.layer?.borderColor = NSColor.white.withAlphaComponent(0.18).cgColor

        let flag = NSTextField(labelWithString: "🇻🇳")
        flag.font = .systemFont(ofSize: 22)

        let badge = NSTextField(labelWithString: "VI")
        badge.font = .systemFont(ofSize: 11, weight: .heavy)
        badge.textColor = .white
        badge.alignment = .center
        badge.wantsLayer = true
        badge.layer?.backgroundColor = NSColor(red: 0.043, green: 0.302, blue: 0.263, alpha: 1.0).cgColor
        badge.layer?.cornerRadius = 5
        badge.translatesAutoresizingMaskIntoConstraints = false
        NSLayoutConstraint.activate([
            badge.widthAnchor.constraint(greaterThanOrEqualToConstant: 26),
            badge.heightAnchor.constraint(equalToConstant: 20),
        ])

        let title = NSTextField(labelWithString: "Tiếng Việt")
        title.font = .systemFont(ofSize: 13.5, weight: .semibold)
        title.textColor = .labelColor

        let subtitle = NSTextField(labelWithString: "")
        subtitle.font = .monospacedSystemFont(ofSize: 10.5, weight: .medium)
        subtitle.textColor = .secondaryLabelColor
        subtitle.isHidden = true

        let stack = NSStackView(views: [flag, badge, title, subtitle])
        stack.orientation = .horizontal
        stack.alignment = .centerY
        stack.spacing = 8
        stack.edgeInsets = NSEdgeInsets(top: 10, left: 16, bottom: 10, right: 16)
        stack.translatesAutoresizingMaskIntoConstraints = false

        fx.addSubview(stack)
        NSLayoutConstraint.activate([
            stack.leadingAnchor.constraint(equalTo: fx.leadingAnchor),
            stack.trailingAnchor.constraint(equalTo: fx.trailingAnchor),
            stack.topAnchor.constraint(equalTo: fx.topAnchor),
            stack.bottomAnchor.constraint(equalTo: fx.bottomAnchor),
        ])

        p.contentView = fx
        self.panel = p
        self.flagLabel = flag
        self.badgeLabel = badge
        self.titleLabel = title
        self.subtitleLabel = subtitle
        return p
    }
}
#endif
