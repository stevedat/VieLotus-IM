// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Cocoa
import Combine
import SwiftUI
import VieLotusCore
import VieLotusTrace

final class OnboardingWindowManager: NSObject, NSWindowDelegate {
    static let shared = OnboardingWindowManager()
    static let preferredContentSize = NSSize(
        width: OnboardingPracticeSpec.preferredWindowWidth,
        height: OnboardingPracticeSpec.preferredWindowHeight
    )

    private var window: NSWindow?
    private var languageObserver: NSObjectProtocol?

    var isOnboardingWindowVisible: Bool {
        window?.isVisible == true
    }

    private func activeScreenForCursor() -> NSScreen? {
        let mouseLocation = NSEvent.mouseLocation
        return NSScreen.screens.first(where: { NSMouseInRect(mouseLocation, $0.frame, false) }) ?? NSScreen.main
    }

    private func resolvedContentSize(for screen: NSScreen?) -> NSSize {
        guard let visible = screen?.visibleFrame else {
            return Self.preferredContentSize
        }
        let clamped = OnboardingPracticeSpec.clampedWindowSize(
            visibleWidth: Double(visible.width),
            visibleHeight: Double(visible.height)
        )
        return NSSize(width: clamped.width, height: clamped.height)
    }

    func show(initialStep: OnboardingStep = .welcome, resetToStart: Bool = false) {
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            if let frontID = NSWorkspace.shared.frontmostApplication?.bundleIdentifier {
                VieLotusIMController.recordExternalAppBundleID(frontID)
            }
            NSApp.setActivationPolicy(.regular)

            let screen = self.activeScreenForCursor()
            let targetSize = self.resolvedContentSize(for: screen)

            if let existingWindow = self.window {
                if resetToStart {
                    let onboardingView = OnboardingView(
                        initialStep: initialStep,
                        onClose: { [weak self] openSettingsAfter in
                            self?.closeWindow(openSettingsAfter: openSettingsAfter)
                        }
                    )
                    existingWindow.contentViewController = NSHostingController(rootView: onboardingView)
                }
                existingWindow.setContentSize(targetSize)
                self.centerWindow(existingWindow, on: screen)
                self.bringWindowToFront(existingWindow)
                return
            }

            let onboardingView = OnboardingView(
                initialStep: initialStep,
                onClose: { [weak self] openSettingsAfter in
                    self?.closeWindow(openSettingsAfter: openSettingsAfter)
                }
            )
            let hostingController = NSHostingController(rootView: onboardingView)

            let newWindow = NSWindow(
                contentRect: NSRect(origin: .zero, size: targetSize),
                styleMask: [.titled, .closable, .miniaturizable, .resizable],
                backing: .buffered,
                defer: false
            )
            newWindow.title = L10n.tr("Hướng dẫn thiết lập SenBoard", "SenBoard Setup Guide")
            newWindow.titlebarAppearsTransparent = false
            newWindow.isMovableByWindowBackground = true
            newWindow.collectionBehavior.insert([.moveToActiveSpace, .fullScreenAuxiliary])
            newWindow.contentViewController = hostingController
            newWindow.setContentSize(targetSize)
            newWindow.contentMinSize = NSSize(
                width: min(OnboardingPracticeSpec.minimumWindowWidth, targetSize.width),
                height: min(OnboardingPracticeSpec.minimumWindowHeight, targetSize.height)
            )
            newWindow.contentMaxSize = NSSize(width: 780, height: 740)
            self.centerWindow(newWindow, on: screen)
            newWindow.isReleasedWhenClosed = false
            newWindow.delegate = self

            self.window = newWindow
            if self.languageObserver == nil {
                self.languageObserver = NotificationCenter.default.addObserver(
                    forName: .vieLotusUILanguageDidChange,
                    object: nil,
                    queue: .main
                ) { [weak newWindow] _ in
                    newWindow?.title = L10n.tr("Hướng dẫn thiết lập SenBoard", "SenBoard Setup Guide")
                }
            }
            self.bringWindowToFront(newWindow)
        }
    }

    func closeWindow(openSettingsAfter: Bool = false) {
        DispatchQueue.main.async {
            self.window?.close()
            if openSettingsAfter {
                SettingsWindowManager.shared.showSettingsWindow()
            }
        }
    }

    private func centerWindow(_ targetWindow: NSWindow, on screen: NSScreen?) {
        if let activeScreen = screen ?? self.activeScreenForCursor() {
            let visible = activeScreen.visibleFrame
            let size = targetWindow.frame.size
            let origin = NSPoint(
                x: max(visible.minX, visible.midX - size.width / 2.0),
                y: max(visible.minY, visible.midY - size.height / 2.0)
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
        NSRunningApplication.current.activate(options: [.activateAllWindows, .activateIgnoringOtherApps])
        NSApp.activate(ignoringOtherApps: true)
    }

    func windowWillClose(_ notification: Notification) {
        if !Preferences.shared.onboardingCompleted {
            Preferences.shared.onboardingCompleted = true
        }
        if !SettingsWindowManager.shared.isSettingsWindowVisible {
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

struct OnboardingView: View {
    @ObservedObject var prefs = Preferences.shared
    @Environment(\.colorScheme) private var colorScheme

    let onClose: (_ openSettingsAfter: Bool) -> Void
    private let isFreshFirstRun: Bool

    @State private var step: OnboardingStep
    @State private var selectedLanguage: OnboardingTypingLanguage
    @State private var userManuallyOverrodeUILanguage: Bool = false
    @State private var tisStatus: InputSourceStatus = InputSourceDoctor.inspect()
    @State private var didAutoAdvanceFromInputSource = false
    @State private var registrationFeedback: String? = nil
    @State private var typedLines: [String] = ["", "", ""]
    @FocusState private var focusedLine: Int?

    private let pollTimer = Timer.publish(every: 0.6, on: .main, in: .common).autoconnect()

    init(
        initialStep: OnboardingStep = .welcome,
        initialLanguage: OnboardingTypingLanguage? = nil,
        onClose: @escaping (_ openSettingsAfter: Bool) -> Void
    ) {
        let current = Preferences.shared
        let resolvedInitialLang = initialLanguage
            ?? OnboardingTypingLanguage(rawValue: current.desktopTypingLanguage.rawValue)
            ?? .vietnamese
        _step = State(initialValue: initialStep)
        _selectedLanguage = State(initialValue: resolvedInitialLang)
        self.isFreshFirstRun = !current.onboardingCompleted && !current.hadPriorInstallPrefsAtInit
        self.onClose = onClose
    }

    private var isDark: Bool {
        colorScheme == .dark
    }

    private var brandAccent: Color {
        isDark
            ? Color(red: 0.463, green: 0.875, blue: 0.722)
            : Color(red: 0.043, green: 0.302, blue: 0.263)
    }

    private var windowCanvasColor: Color {
        isDark ? Color(red: 0.082, green: 0.098, blue: 0.094) : Color(red: 0.965, green: 0.969, blue: 0.965)
    }

    private var barSurfaceColor: Color {
        isDark ? Color(red: 0.102, green: 0.122, blue: 0.118) : Color.white
    }

    private var cardSurfaceColor: Color {
        isDark ? Color(red: 0.125, green: 0.149, blue: 0.145) : Color.white
    }

    private var cardBorderColor: Color {
        isDark ? Color.white.opacity(0.11) : Color.black.opacity(0.08)
    }

    private var currentPrompts: [OnboardingPracticePrompt] {
        OnboardingPracticeSpec.prompts(
            language: selectedLanguage,
            isVNI: prefs.inputMethod == .vni,
            smartBilingual: prefs.smartBilingual,
            modernOrthography: prefs.modernOrthography
        )
    }

    private var matchedCount: Int {
        currentPrompts.indices.filter { idx in
            idx < typedLines.count && OnboardingPracticeSpec.matches(typed: typedLines[idx], prompt: currentPrompts[idx])
        }.count
    }

    private var allPromptsMatched: Bool {
        matchedCount == currentPrompts.count
    }

    private var uiLanguageBadgeText: String {
        prefs.uiLanguage.shortBadge
    }

    var body: some View {
        VStack(spacing: 0) {
            headerBar
            Divider()

            GeometryReader { geo in
                ScrollView(.vertical, showsIndicators: true) {
                    Group {
                        switch step {
                        case .welcome:
                            welcomeStepView(availableWidth: geo.size.width)
                        case .inputSource:
                            inputSourceStepView
                        case .practice:
                            practiceStepView
                        case .preferences:
                            preferencesStepView
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .topLeading)
                    .padding(.horizontal, 22)
                    .padding(.vertical, 15)
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .animation(.easeInOut(duration: 0.18), value: step)

            Divider()
            footerBar
        }
        .tint(brandAccent)
        .background(windowCanvasColor)
        .environment(\.layoutDirection, prefs.resolvedUILanguage.isRTL ? .rightToLeft : .leftToRight)
        .frame(
            minWidth: OnboardingPracticeSpec.minimumWindowWidth,
            idealWidth: OnboardingPracticeSpec.preferredWindowWidth,
            maxWidth: .infinity,
            minHeight: OnboardingPracticeSpec.minimumWindowHeight,
            idealHeight: OnboardingPracticeSpec.preferredWindowHeight,
            maxHeight: .infinity
        )
        .onAppear {
            refreshInputSourceStatus(allowAutoAdvance: false)
            if step == .practice {
                schedulePracticeFocus(0)
            }
        }
        .onReceive(pollTimer) { _ in
            if step == .inputSource || step == .practice {
                refreshInputSourceStatus(allowAutoAdvance: step == .inputSource)
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            refreshInputSourceStatus(allowAutoAdvance: step == .inputSource)
        }
        .onReceive(
            DistributedNotificationCenter.default()
                .publisher(for: InputSourceDoctor.selectedInputSourceChangedNotification)
                .receive(on: DispatchQueue.main)
        ) { _ in
            refreshInputSourceStatus(allowAutoAdvance: step == .inputSource)
        }
        .onReceive(
            DistributedNotificationCenter.default()
                .publisher(for: InputSourceDoctor.enabledInputSourcesChangedNotification)
                .receive(on: DispatchQueue.main)
        ) { _ in
            refreshInputSourceStatus(allowAutoAdvance: step == .inputSource)
        }
        .onChange(of: step) { newStep in
            if newStep == .practice {
                refreshInputSourceStatus(allowAutoAdvance: false)
                schedulePracticeFocus(firstUnmatchedIndex() ?? 0)
            } else {
                focusedLine = nil
            }
        }
        .onChange(of: prefs.inputMethod) { _ in
            resetPracticeLines()
        }
        .onChange(of: prefs.smartBilingual) { _ in
            resetPracticeLines()
        }
    }

    // MARK: - Header & Footer

    private var headerBar: some View {
        HStack(spacing: 10) {
            if let appIcon = NSApp.applicationIconImage {
                Image(nsImage: appIcon)
                    .resizable()
                    .interpolation(.high)
                    .frame(width: 32, height: 32)
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            }

            VStack(alignment: .leading, spacing: 1) {
                Text("SenBoard")
                    .font(.system(size: 14, weight: .bold))
                    .lineLimit(1)
                Text(prefs.fmt("Bước %d / %d", "Step %d of %d", step.rawValue + 1, OnboardingStep.allCases.count))
                    .font(.system(size: 11, weight: .medium))
                    .foregroundColor(.secondary)
                    .lineLimit(1)
            }

            Spacer(minLength: 8)

            Menu {
                Button {
                    userManuallyOverrodeUILanguage = true
                    prefs.uiLanguage = .auto
                } label: {
                    if prefs.uiLanguage == .auto {
                        Label(prefs.tr("Tự động (Theo hệ thống)", "Auto (System)"), systemImage: "checkmark")
                    } else {
                        Text(prefs.tr("Tự động (Theo hệ thống)", "Auto (System)"))
                    }
                }
                Divider()
                ForEach(UILanguagePreference.allCases.filter { $0 != .auto }, id: \.rawValue) { lang in
                    Button {
                        userManuallyOverrodeUILanguage = true
                        prefs.uiLanguage = lang
                    } label: {
                        if prefs.uiLanguage == lang {
                            Label("\(lang.flagEmoji) \(lang.nativeDisplayName)", systemImage: "checkmark")
                        } else {
                            Text("\(lang.flagEmoji) \(lang.nativeDisplayName)")
                        }
                    }
                }
            } label: {
                HStack(spacing: 4) {
                    Image(systemName: "globe")
                        .font(.system(size: 10.5, weight: .semibold))
                        .foregroundColor(brandAccent)
                    Text(uiLanguageBadgeText)
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundColor(.primary)
                        .lineLimit(1)
                    Image(systemName: "chevron.up.chevron.down")
                        .font(.system(size: 8, weight: .semibold))
                        .foregroundColor(.secondary)
                }
                .padding(.horizontal, 8)
                .frame(height: 24)
                .background(
                    RoundedRectangle(cornerRadius: 7, style: .continuous)
                        .fill(cardSurfaceColor)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 7, style: .continuous)
                        .strokeBorder(cardBorderColor, lineWidth: 1)
                )
            }
            .menuStyle(.button)
            .buttonStyle(.plain)
            .menuIndicator(.hidden)
            .fixedSize()
            .help(prefs.tr("Ngôn ngữ giao diện", "Interface Language"))

            HStack(spacing: 5) {
                ForEach(OnboardingStep.allCases, id: \.rawValue) { item in
                    Capsule()
                        .fill(item == step ? brandAccent : (item.rawValue < step.rawValue ? brandAccent.opacity(0.45) : Color.secondary.opacity(0.25)))
                        .frame(width: item == step ? 18 : 6, height: 6)
                        .animation(.easeInOut(duration: 0.18), value: step)
                }
            }
        }
        .padding(.horizontal, 18)
        .padding(.vertical, 11)
        .background(barSurfaceColor)
    }

    private var footerBar: some View {
        HStack(spacing: 8) {
            if step == .welcome {
                Button {
                    prefs.onboardingCompleted = true
                    onClose(false)
                } label: {
                    Text(prefs.tr("Để sau", "Later"))
                        .font(.system(size: 12, weight: .medium))
                        .foregroundColor(.secondary)
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.plain)
            } else {
                Button {
                    goBack()
                } label: {
                    Text(prefs.tr("Quay lại", "Back"))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.bordered)
                .controlSize(.regular)
            }

            Spacer(minLength: 8)

            switch step {
            case .welcome:
                Button {
                    applyPrimaryLanguageSelection(selectedLanguage)
                    refreshInputSourceStatus(allowAutoAdvance: false)
                    withAnimation {
                        step = OnboardingPracticeSpec.nextStepAfterWelcome(isInputSourceActive: tisStatus.isActive)
                    }
                } label: {
                    Text(prefs.tr("Bắt đầu", "Get Started"))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.borderedProminent)
                .controlSize(.regular)

            case .inputSource:
                if !tisStatus.isActive {
                    Button {
                        withAnimation {
                            step = .practice
                        }
                    } label: {
                        Text(prefs.tr("Bỏ qua bước này", "Skip for now"))
                            .lineLimit(1)
                            .fixedSize(horizontal: true, vertical: false)
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.regular)
                }
                Button {
                    withAnimation {
                        step = .practice
                    }
                } label: {
                    Text(prefs.tr("Tiếp tục", "Continue"))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.borderedProminent)
                .controlSize(.regular)
                .disabled(!tisStatus.isActive)

            case .practice:
                if typedLines.contains(where: { !$0.isEmpty }) {
                    Button {
                        resetPracticeLines()
                    } label: {
                        Text(prefs.tr("Gõ lại", "Reset"))
                            .lineLimit(1)
                            .fixedSize(horizontal: true, vertical: false)
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.regular)
                }
                Button {
                    withAnimation {
                        step = .preferences
                    }
                } label: {
                    Text(prefs.tr("Tiếp tục", "Continue"))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.borderedProminent)
                .controlSize(.regular)

            case .preferences:
                Button {
                    prefs.onboardingCompleted = true
                    onClose(true)
                } label: {
                    Text(prefs.tr("Mở Cài đặt", "Open Settings"))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.bordered)
                .controlSize(.regular)

                Button {
                    prefs.onboardingCompleted = true
                    onClose(false)
                } label: {
                    Text(prefs.tr("Hoàn tất", "Done"))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                }
                .buttonStyle(.borderedProminent)
                .controlSize(.regular)
            }
        }
        .padding(.horizontal, 18)
        .padding(.vertical, 11)
        .background(barSurfaceColor)
    }

    // MARK: - Step 1: Choose 1 Primary Typing Language + Adaptive Reference Card

    private func welcomeStepView(availableWidth: CGFloat) -> some View {
        let langColumnCount = availableWidth < 575 ? 2 : 4
        return VStack(alignment: .leading, spacing: 12) {
            VStack(alignment: .leading, spacing: 4) {
                Text(prefs.tr("Chọn ngôn ngữ gõ chính của bạn", "Choose your primary typing language"))
                    .font(.system(size: 18, weight: .bold))
                    .fixedSize(horizontal: false, vertical: true)
                Text(prefs.tr(
                    "Chọn 1 ngôn ngữ để thiết lập nhanh ngay bây giờ. Bạn có thể thêm nhiều ngôn ngữ khác trong Cài đặt SenBoard sau khi hoàn tất.",
                    "Pick 1 language for quick setup right now. You can add more languages anytime in SenBoard Settings afterward."
                ))
                .font(.system(size: 12))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            }

            // Adaptive 4x2 (or 2x4 on narrow viewports) single-select primary language grid
            LazyVGrid(
                columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: langColumnCount),
                spacing: 8
            ) {
                ForEach(OnboardingTypingLanguage.allCases) { lang in
                    let isSelected = (lang == selectedLanguage)
                    Button {
                        selectPrimaryLanguage(lang)
                    } label: {
                        HStack(spacing: 5) {
                            Text(lang.flagEmoji)
                                .font(.system(size: 13.5))
                            Text(lang.nativeName)
                                .font(.system(size: 12, weight: isSelected ? .bold : .semibold))
                                .foregroundColor(.primary)
                                .lineLimit(1)
                                .minimumScaleFactor(0.84)
                            Spacer(minLength: 2)
                            Image(systemName: isSelected ? "checkmark.circle.fill" : "circle")
                                .font(.system(size: 12))
                                .foregroundColor(isSelected ? brandAccent : Color.secondary.opacity(0.35))
                        }
                        .padding(.horizontal, 9)
                        .padding(.vertical, 7.5)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .background(isSelected ? brandAccent.opacity(isDark ? 0.18 : 0.1) : cardSurfaceColor)
                        .clipShape(RoundedRectangle(cornerRadius: 9, style: .continuous))
                        .overlay(
                            RoundedRectangle(cornerRadius: 9, style: .continuous)
                                .strokeBorder(isSelected ? brandAccent.opacity(0.75) : cardBorderColor, lineWidth: isSelected ? 1.4 : 1)
                        )
                    }
                    .buttonStyle(.plain)
                }
            }

            // Adaptive reference card for the selected primary language
            if selectedLanguage == .vietnamese {
                vietnameseReferenceCard
            } else {
                latinReferenceCard(for: selectedLanguage)
            }

            HStack(spacing: 8) {
                Image(systemName: "lock.shield")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(brandAccent)
                Text(prefs.tr(
                    "Thuần InputMethodKit • Không cần cấp quyền Trợ năng • Tự động bỏ qua ô mật khẩu",
                    "Pure InputMethodKit • No Accessibility permission • Auto-bypasses password fields"
                ))
                .font(.system(size: 11, weight: .medium))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 8)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(brandAccent.opacity(isDark ? 0.14 : 0.08))
            .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
        }
    }

    private var vietnameseReferenceCard: some View {
        let keyPairs: [(String, String)] = prefs.inputMethod == .vni
            ? [
                ("a6", "â"), ("a8", "ă"), ("e6", "ê"), ("o6", "ô"),
                ("o7", "ơ"), ("u7", "ư"), ("d9", "đ"), ("1", "á"),
                ("2", "à"), ("3", "ả"), ("4", "ã"), ("5", "ạ"),
            ]
            : [
                ("aa", "â"), ("aw", "ă"), ("ee", "ê"), ("oo", "ô"),
                ("ow", "ơ"), ("uw", "ư"), ("dd", "đ"), ("s", "á"),
                ("f", "à"), ("r", "ả"), ("x", "ã"), ("j", "ạ"),
            ]

        return VStack(alignment: .leading, spacing: 9) {
            HStack(spacing: 10) {
                Text(prefs.inputMethod == .vni
                     ? prefs.tr("Bảng phím tắt VNI (1–9)", "VNI Quick Reference (1–9)")
                     : prefs.tr("Bảng phím tắt Telex", "Telex Quick Reference"))
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(.primary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.85)
                Spacer(minLength: 8)
                Picker("", selection: $prefs.inputMethod) {
                    Text("Telex").tag(InputMethodType.telex)
                    Text("VNI (1–9)").tag(InputMethodType.vni)
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .frame(width: 176)
            }

            LazyVGrid(
                columns: Array(repeating: GridItem(.flexible(), spacing: 7), count: 4),
                spacing: 7
            ) {
                ForEach(Array(keyPairs.enumerated()), id: \.offset) { _, pair in
                    HStack(spacing: 4) {
                        Text(pair.0)
                            .font(.system(size: 11.5, weight: .bold, design: .monospaced))
                            .foregroundColor(brandAccent)
                            .lineLimit(1)
                        Text("→")
                            .font(.system(size: 10))
                            .foregroundColor(.secondary)
                        Text(pair.1)
                            .font(.system(size: 12, weight: .semibold))
                            .foregroundColor(.primary)
                            .lineLimit(1)
                    }
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 5)
                    .padding(.horizontal, 6)
                    .background(isDark ? Color.white.opacity(0.05) : Color.black.opacity(0.035))
                    .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                }
            }

            Text(prefs.inputMethod == .vni
                 ? prefs.tr("Phím 0 xoá dấu • Bỏ dấu tự do ở bất kỳ đâu trong từ", "Key 0 clears tone • Free-position tone placement")
                 : prefs.tr("Phím z xoá dấu • Bỏ dấu tự do ở bất kỳ đâu trong từ", "Key z clears tone • Free-position tone placement"))
                .font(.system(size: 11))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
        }
        .padding(13)
        .background(cardSurfaceColor)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(cardBorderColor, lineWidth: 1)
        )
    }

    private func latinReferenceCard(for lang: OnboardingTypingLanguage) -> some View {
        VStack(alignment: .leading, spacing: 9) {
            HStack(spacing: 8) {
                Text(lang.isAutoFixLanguage
                     ? prefs.fmt("Tự sửa chính tả & gõ tắt (%@)", "Auto-Fix Spelling & Shortcuts (%@)", lang.nativeName)
                     : prefs.fmt("US-QWERTY Tự thêm dấu (%@)", "US-QWERTY Auto-Accent (%@)", lang.nativeName))
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(.primary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.84)
                Spacer(minLength: 6)
                Text("US-QWERTY")
                    .font(.system(size: 10, weight: .bold))
                    .foregroundColor(brandAccent)
                    .padding(.horizontal, 7)
                    .padding(.vertical, 3)
                    .background(brandAccent.opacity(isDark ? 0.18 : 0.1))
                    .clipShape(Capsule())
                    .fixedSize()
            }

            Text(lang.isAutoFixLanguage
                 ? prefs.tr(
                    "Tự động sửa từ viết tắt & lỗi gõ phổ biến khi bấm Space • Backspace để hoàn tác",
                    "Automatically fixes common contractions and typos on Space • Backspace to undo"
                 )
                 : prefs.tr(
                    "Gõ không dấu trên bàn phím US-QWERTY, bấm Space tự thêm dấu • Backspace để hoàn tác",
                    "Type plain ASCII on US-QWERTY, press Space to add accents • Backspace to undo"
                 ))
                .font(.system(size: 11))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            LazyVGrid(
                columns: Array(repeating: GridItem(.flexible(), spacing: 7), count: 3),
                spacing: 7
            ) {
                ForEach(Array(lang.quickExamples.enumerated()), id: \.offset) { _, pair in
                    HStack(spacing: 4) {
                        Text(pair.raw)
                            .font(.system(size: 11, weight: .semibold, design: .monospaced))
                            .foregroundColor(brandAccent)
                            .lineLimit(1)
                            .minimumScaleFactor(0.75)
                        Text("→")
                            .font(.system(size: 9.5))
                            .foregroundColor(.secondary)
                        Text(pair.expected)
                            .font(.system(size: 11.5, weight: .semibold))
                            .foregroundColor(.primary)
                            .lineLimit(1)
                            .minimumScaleFactor(0.75)
                    }
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 6)
                    .padding(.horizontal, 6)
                    .background(isDark ? Color.white.opacity(0.05) : Color.black.opacity(0.035))
                    .clipShape(RoundedRectangle(cornerRadius: 6, style: .continuous))
                }
            }
        }
        .padding(13)
        .background(cardSurfaceColor)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(cardBorderColor, lineWidth: 1)
        )
    }

    // MARK: - Step 2: Enable & Select SenBoard Input Source

    private var inputSourceStepView: some View {
        VStack(alignment: .leading, spacing: 12) {
            VStack(alignment: .leading, spacing: 4) {
                Text(prefs.tr("Bật và chọn bộ gõ SenBoard", "Enable & Select SenBoard"))
                    .font(.system(size: 18, weight: .bold))
                    .fixedSize(horizontal: false, vertical: true)
                Text(prefs.tr(
                    "macOS yêu cầu thêm SenBoard vào danh sách Nguồn nhập (Input Sources) một lần duy nhất.",
                    "macOS requires adding SenBoard to your Input Sources once."
                ))
                .font(.system(size: 12))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            }

            HStack(alignment: .top, spacing: 10) {
                Image(systemName: tisStatus.isActive ? "checkmark.circle.fill" : (tisStatus.isEnabled ? "keyboard" : "exclamationmark.circle.fill"))
                    .font(.system(size: 17))
                    .foregroundColor(tisStatus.isActive ? brandAccent : .orange)
                    .padding(.top, 1)
                VStack(alignment: .leading, spacing: 2) {
                    Text(inputSourceHeadline)
                        .font(.system(size: 12.5, weight: .semibold))
                        .fixedSize(horizontal: false, vertical: true)
                    Text(inputSourceSubtitle)
                        .font(.system(size: 11.5))
                        .foregroundColor(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 0)
            }
            .padding(11)
            .background(tisStatus.isActive ? brandAccent.opacity(isDark ? 0.16 : 0.1) : Color.orange.opacity(isDark ? 0.14 : 0.09))
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder((tisStatus.isActive ? brandAccent : Color.orange).opacity(0.35), lineWidth: 1)
            )

            // Prominent location guidance when primary language is non-Vietnamese so international users
            // immediately know to find SenBoard under "Vietnamese" in macOS Keyboard Settings.
            if selectedLanguage != .vietnamese {
                HStack(alignment: .top, spacing: 8) {
                    Image(systemName: "globe")
                        .font(.system(size: 12.5, weight: .semibold))
                        .foregroundColor(.orange)
                        .padding(.top, 1)
                    Text(prefs.fmt(
                        "Lưu ý cho người dùng %@: Trên macOS, nguồn nhập SenBoard nằm dưới mục Tiếng Việt (Vietnamese → SenBoard). Sau khi bật, SenBoard gõ chuẩn ngay bằng %@!",
                        "Tip for %@ users: On macOS, SenBoard is listed under Vietnamese → SenBoard. Once enabled, SenBoard types %@ immediately!",
                        selectedLanguage.nativeName,
                        selectedLanguage.nativeName
                    ))
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundColor(.primary)
                    .fixedSize(horizontal: false, vertical: true)
                }
                .padding(.horizontal, 12)
                .padding(.vertical, 9)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(Color.orange.opacity(isDark ? 0.14 : 0.09))
                .clipShape(RoundedRectangle(cornerRadius: 9, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .strokeBorder(Color.orange.opacity(0.35), lineWidth: 1)
                )
            }

            VStack(alignment: .leading, spacing: 9) {
                setupNumberRow(
                    number: 1,
                    text: prefs.tr(
                        "Nhấn nút bên dưới để mở Cài đặt Bàn phím → Nguồn nhập (Input Sources).",
                        "Click the button below to open Keyboard Settings → Input Sources."
                    )
                )
                setupNumberRow(
                    number: 2,
                    text: prefs.tr(
                        "Nhấn nút + → chọn Tiếng Việt (Vietnamese) → thêm SenBoard (VieLotusIM).",
                        "Click + → choose Vietnamese → add SenBoard (VieLotusIM)."
                    )
                )
                setupNumberRow(
                    number: 3,
                    text: prefs.tr(
                        "Chọn SenBoard trên thanh menu (hoặc nhấn 🌐 / Fn, Control + Space) — bước này sẽ tự chuyển tiếp.",
                        "Select SenBoard in the menu bar (or press 🌐 / Fn, Control + Space) — this step advances automatically."
                    )
                )
            }
            .padding(13)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(cardSurfaceColor)
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder(cardBorderColor, lineWidth: 1)
            )

            HStack(spacing: 10) {
                Button {
                    registerIfNeededAndOpenKeyboardSettings()
                } label: {
                    Label(
                        tisStatus.isRegistered
                            ? prefs.tr("Mở Cài đặt Bàn phím", "Open Keyboard Settings")
                            : prefs.tr("Đăng ký & Mở Cài đặt Bàn phím", "Register & Open Keyboard Settings"),
                        systemImage: "gearshape"
                    )
                    .lineLimit(1)
                }
                .buttonStyle(.borderedProminent)
                .controlSize(.regular)

                if let feedback = registrationFeedback {
                    Text(feedback)
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }

            if tisStatus.hasAnyInputConflict, let conflict = tisStatus.conflictWarningText {
                HStack(alignment: .top, spacing: 8) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 12))
                        .foregroundColor(.orange)
                        .padding(.top, 1)
                    Text(conflict)
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .padding(.horizontal, 12)
                .padding(.vertical, 8)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(Color.orange.opacity(isDark ? 0.12 : 0.08))
                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
            }
        }
    }

    private func setupNumberRow(number: Int, text: String) -> some View {
        HStack(alignment: .top, spacing: 10) {
            Text("\(number)")
                .font(.system(size: 11, weight: .bold))
                .foregroundColor(.white)
                .frame(width: 20, height: 20)
                .background(brandAccent)
                .clipShape(Circle())
            Text(text)
                .font(.system(size: 12))
                .foregroundColor(.primary)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private var inputSourceHeadline: String {
        if tisStatus.isActive {
            return prefs.tr("SenBoard đang hoạt động!", "SenBoard is active!")
        }
        if tisStatus.isEnabled {
            return prefs.tr("Đã thêm SenBoard — hãy chuyển sang SenBoard", "SenBoard is added — switch to SenBoard")
        }
        return prefs.tr("Chưa bật SenBoard trong Cài đặt Bàn phím", "SenBoard is not enabled in Keyboard Settings yet")
    }

    private var inputSourceSubtitle: String {
        if tisStatus.isActive {
            return prefs.tr("Đang chuyển sang bước gõ thử tương tác...", "Advancing to interactive typing practice...")
        }
        let currentName = (tisStatus.activeInputSourceName?.isEmpty == false)
            ? tisStatus.activeInputSourceName!
            : prefs.tr("bộ gõ khác", "another keyboard")
        return prefs.fmt(
            "Nguồn nhập hiện tại: %@. Nhấn 🌐 / Fn hoặc Control + Space để chọn SenBoard.",
            "Current input source: %@. Press 🌐 / Fn or Control + Space to select SenBoard.",
            currentName
        )
    }

    // MARK: - Step 3: Interactive Practice Typing

    private var practiceStepView: some View {
        VStack(alignment: .leading, spacing: 11) {
            VStack(alignment: .leading, spacing: 5) {
                HStack(spacing: 8) {
                    HStack(spacing: 7) {
                        Text(selectedLanguage.flagEmoji)
                            .font(.system(size: 17))
                        Text(prefs.fmt("Thử gõ %@", "Try typing %@", selectedLanguage.nativeName))
                            .font(.system(size: 17.5, weight: .bold))
                            .lineLimit(1)
                            .minimumScaleFactor(0.85)
                    }
                    Spacer(minLength: 8)
                    Text("\(matchedCount) / \(currentPrompts.count)")
                        .font(.system(size: 11.5, weight: .semibold, design: .monospaced))
                        .foregroundColor(allPromptsMatched ? brandAccent : .secondary)
                        .padding(.horizontal, 9)
                        .padding(.vertical, 3)
                        .background((allPromptsMatched ? brandAccent : Color.secondary).opacity(0.14))
                        .clipShape(Capsule())
                        .fixedSize()
                }

                // Fixed minimum height banner so switching active input sources never causes vertical jitter
                HStack(alignment: .top, spacing: 6) {
                    Image(systemName: practiceBannerIcon)
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundColor(practiceBannerColor)
                        .padding(.top, 2)
                    Text(practiceBannerText)
                        .font(.system(size: 12))
                        .foregroundColor(practiceBannerColor)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .frame(maxWidth: .infinity, minHeight: 34, alignment: .topLeading)
            }

            if selectedLanguage == .vietnamese {
                HStack(spacing: 10) {
                    Picker("", selection: $prefs.inputMethod) {
                        Text("Telex").tag(InputMethodType.telex)
                        Text("VNI").tag(InputMethodType.vni)
                    }
                    .pickerStyle(.segmented)
                    .labelsHidden()
                    .frame(width: 150)

                    Spacer(minLength: 8)

                    Toggle(isOn: $prefs.smartBilingual) {
                        Text(prefs.tr("Song ngữ thông minh", "Smart Bilingual"))
                            .font(.system(size: 11.5, weight: .medium))
                            .lineLimit(1)
                    }
                    .toggleStyle(.switch)
                    .controlSize(.mini)
                }
            }

            VStack(spacing: 9) {
                ForEach(currentPrompts) { prompt in
                    practiceRow(prompt: prompt)
                }
            }
        }
    }

    private var practiceBannerIcon: String {
        if !tisStatus.isActive {
            return "exclamationmark.triangle.fill"
        }
        if allPromptsMatched {
            return "checkmark.circle.fill"
        }
        return "keyboard"
    }

    private var practiceBannerColor: Color {
        if !tisStatus.isActive {
            return .orange
        }
        if allPromptsMatched {
            return brandAccent
        }
        return .secondary
    }

    private var practiceBannerText: String {
        if !tisStatus.isActive {
            let activeName = (tisStatus.activeInputSourceName?.isEmpty == false)
                ? tisStatus.activeInputSourceName!
                : prefs.tr("bộ gõ khác", "another keyboard")
            return prefs.fmt(
                "Đang dùng %@ — hãy nhấn 🌐 / Fn hoặc ⌃Space để chuyển sang SenBoard trước khi gõ thử.",
                "Currently using %@ — press 🌐 / Fn or ⌃Space to switch to SenBoard before typing.",
                activeName
            )
        }
        if allPromptsMatched {
            return prefs.tr(
                "Tuyệt vời! Cả 3 dòng đều chính xác — bạn đã sẵn sàng sử dụng SenBoard.",
                "Awesome! All 3 lines matched — you're all set to type with SenBoard."
            )
        }
        return prefs.tr(
            "Gõ theo gợi ý phím ở bên phải mỗi dòng. Dấu tích xanh sẽ hiện ngay khi khớp.",
            "Type using the keystroke hint on each row. A green check appears as soon as it matches."
        )
    }

    private func practiceRow(prompt: OnboardingPracticePrompt) -> some View {
        let idx = prompt.id
        let textBinding = Binding<String>(
            get: { idx < typedLines.count ? typedLines[idx] : "" },
            set: { newValue in
                if idx < typedLines.count {
                    let wasMatched = OnboardingPracticeSpec.matches(typed: typedLines[idx], prompt: prompt)
                    typedLines[idx] = newValue
                    let isNowMatched = OnboardingPracticeSpec.matches(typed: newValue, prompt: prompt)
                    if !wasMatched && isNowMatched {
                        if let next = firstUnmatchedIndex(startingAfter: idx) {
                            schedulePracticeFocus(next)
                        }
                    }
                }
            }
        )
        let isMatched = idx < typedLines.count && OnboardingPracticeSpec.matches(typed: typedLines[idx], prompt: prompt)

        return VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 8) {
                Text(prompt.expected)
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundColor(.primary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.84)
                Spacer(minLength: 6)
                Text(prompt.keys)
                    .font(.system(size: 11, weight: .medium, design: .monospaced))
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.8)
                    .padding(.horizontal, 7)
                    .padding(.vertical, 2)
                    .background(isDark ? Color.white.opacity(0.06) : Color.black.opacity(0.04))
                    .clipShape(RoundedRectangle(cornerRadius: 5, style: .continuous))
                Image(systemName: isMatched ? "checkmark.circle.fill" : "circle")
                    .font(.system(size: 15))
                    .foregroundColor(isMatched ? brandAccent : Color.secondary.opacity(0.35))
            }

            TextField(prompt.expected, text: textBinding)
                .textFieldStyle(.roundedBorder)
                .font(.system(size: 13))
                .focused($focusedLine, equals: idx)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 9)
        .background(cardSurfaceColor)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(isMatched ? brandAccent.opacity(0.65) : cardBorderColor, lineWidth: isMatched ? 1.4 : 1)
        )
    }

    // MARK: - Step 4: Tailored Quick Preferences

    private var preferencesStepView: some View {
        VStack(alignment: .leading, spacing: 13) {
            VStack(alignment: .leading, spacing: 4) {
                HStack(spacing: 7) {
                    Text(selectedLanguage.flagEmoji)
                        .font(.system(size: 17.5))
                    Text(prefs.fmt("Tuỳ chỉnh nhanh cho %@", "Quick preferences for %@", selectedLanguage.nativeName))
                        .font(.system(size: 18, weight: .bold))
                        .fixedSize(horizontal: false, vertical: true)
                }
                Text(prefs.tr(
                    "Hoàn tất vài thiết lập cốt lõi. Bạn có thể thêm ngôn ngữ khác bất cứ lúc nào trong Cài đặt SenBoard.",
                    "Finish your core setup. You can add additional languages anytime in SenBoard Settings."
                ))
                .font(.system(size: 12))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            }

            VStack(spacing: 0) {
                // Row 1: Language-specific core feature toggle
                if selectedLanguage == .vietnamese {
                    preferenceToggleRow(
                        title: prefs.tr("Song ngữ thông minh (Anh – Việt)", "Smart Bilingual (EN – VI)"),
                        subtitle: prefs.tr(
                            "Tự nhận diện và giữ nguyên từ tiếng Anh khi đang bật gõ tiếng Việt.",
                            "Automatically detects and restores English words while typing Vietnamese."
                        ),
                        isOn: $prefs.smartBilingual
                    )
                } else if selectedLanguage.isAutoFixLanguage {
                    preferenceToggleRow(
                        title: prefs.tr("Tự sửa chính tả (Auto-Fix Spelling)", "Auto-Fix Spelling"),
                        subtitle: prefs.tr(
                            "Tự động sửa từ viết tắt & lỗi gõ phổ biến khi bấm Space.",
                            "Automatically fixes common contractions and typos on Space."
                        ),
                        isOn: $prefs.latinAutoAccentEnabled
                    )
                } else {
                    preferenceToggleRow(
                        title: prefs.tr("Tự thêm dấu khi bấm Space (Auto-Accent)", "Auto-Accent on Space"),
                        subtitle: prefs.tr(
                            "Gõ tự nhiên trên US-QWERTY; bấm Backspace ngay sau Space để hoàn tác.",
                            "Type naturally on US-QWERTY; press Backspace right after Space to undo."
                        ),
                        isOn: $prefs.latinAutoAccentEnabled
                    )
                }

                Divider().padding(.leading, 14)

                // Row 2: Launch at Login
                preferenceToggleRow(
                    title: prefs.tr("Khởi động cùng macOS", "Launch at Login"),
                    subtitle: prefs.tr(
                        "Giữ SenBoard sẵn sàng ngay khi bạn đăng nhập máy.",
                        "Keep SenBoard ready immediately after you log in."
                    ),
                    isOn: $prefs.launchAtLogin
                )

                Divider().padding(.leading, 14)

                // Row 3: Add additional languages guidance
                HStack(alignment: .top, spacing: 10) {
                    Image(systemName: "globe")
                        .font(.system(size: 13.5, weight: .semibold))
                        .foregroundColor(brandAccent)
                        .padding(.top, 2)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(prefs.tr("Cần gõ thêm ngôn ngữ khác?", "Need more typing languages?"))
                            .font(.system(size: 13, weight: .semibold))
                            .fixedSize(horizontal: false, vertical: true)
                        Text(prefs.tr(
                            "Sau khi hoàn tất, vào Cài đặt SenBoard → Thêm / Quản lý ngôn ngữ để bật thêm (tối đa 8 ngôn ngữ) và chọn phím tắt chuyển đổi.",
                            "After setup, open SenBoard Settings → Add / Manage Languages to enable up to 8 languages and configure a switch shortcut."
                        ))
                        .font(.system(size: 11.5))
                        .foregroundColor(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                    }
                    Spacer(minLength: 0)
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 12)
            }
            .background(cardSurfaceColor)
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder(cardBorderColor, lineWidth: 1)
            )

            HStack(spacing: 8) {
                Image(systemName: "sparkles")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(brandAccent)
                Text(prefs.tr(
                    "Bạn có thể mở lại hướng dẫn này bất cứ lúc nào từ menu thanh trạng thái hoặc Cài đặt SenBoard.",
                    "You can reopen this guide anytime from the input menu or SenBoard Settings."
                ))
                .font(.system(size: 11.5))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 9)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(brandAccent.opacity(isDark ? 0.14 : 0.08))
            .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
        }
    }

    private func preferenceToggleRow(
        title: String,
        subtitle: String,
        isOn: Binding<Bool>
    ) -> some View {
        HStack(alignment: .center, spacing: 12) {
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                    .font(.system(size: 13, weight: .semibold))
                    .fixedSize(horizontal: false, vertical: true)
                Text(subtitle)
                    .font(.system(size: 11.5))
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 8)
            Toggle("", isOn: isOn)
                .labelsHidden()
                .toggleStyle(.switch)
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 12)
    }

    // MARK: - Helpers

    private func selectPrimaryLanguage(_ lang: OnboardingTypingLanguage) {
        selectedLanguage = lang
        applyPrimaryLanguageSelection(lang)
        if !userManuallyOverrodeUILanguage,
           let matchedUI = UILanguagePreference(rawValue: lang.rawValue) {
            prefs.uiLanguage = matchedUI
        }
        resetPracticeLines()
    }

    private func applyPrimaryLanguageSelection(_ lang: OnboardingTypingLanguage) {
        guard let desktopLang = DesktopTypingLanguage(rawValue: lang.rawValue) else { return }
        if isFreshFirstRun {
            prefs.enabledDesktopLanguages = [desktopLang]
            prefs.desktopTypingLanguage = desktopLang
        } else {
            prefs.selectLanguage(desktopLang, forBundleID: nil)
        }
    }

    private func goBack() {
        withAnimation {
            switch step {
            case .welcome:
                break
            case .inputSource:
                step = .welcome
            case .practice:
                step = tisStatus.isActive ? .welcome : .inputSource
            case .preferences:
                step = .practice
            }
        }
    }

    private func refreshInputSourceStatus(allowAutoAdvance: Bool) {
        let latest = InputSourceDoctor.inspect()
        tisStatus = latest
        if allowAutoAdvance && step == .inputSource && latest.isActive && !didAutoAdvanceFromInputSource {
            didAutoAdvanceFromInputSource = true
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) {
                if step == .inputSource {
                    withAnimation {
                        step = .practice
                    }
                }
            }
        }
    }

    private func registerIfNeededAndOpenKeyboardSettings() {
        if !tisStatus.isRegistered {
            let appPath = Bundle.main.bundlePath
            let bundleID = Bundle.main.bundleIdentifier ?? InputSourceStatus.defaultBundleID
            let result = InputSourceDoctor.registerInputSource(appPath: appPath, bundleID: bundleID)
            if result.succeeded {
                registrationFeedback = prefs.tr("Đã đăng ký SenBoard với macOS.", "Registered SenBoard with macOS.")
            } else if let err = result.errorMessage {
                registrationFeedback = err
            }
            refreshInputSourceStatus(allowAutoAdvance: false)
        }
        if let url = URL(string: "x-apple.systempreferences:com.apple.Keyboard-Settings.extension") {
            NSWorkspace.shared.open(url)
        }
    }

    private func resetPracticeLines() {
        typedLines = ["", "", ""]
        if step == .practice {
            schedulePracticeFocus(0)
        }
    }

    private func firstUnmatchedIndex(startingAfter previous: Int? = nil) -> Int? {
        let prompts = currentPrompts
        let start = (previous ?? -1) + 1
        for idx in start..<prompts.count {
            if idx < typedLines.count && !OnboardingPracticeSpec.matches(typed: typedLines[idx], prompt: prompts[idx]) {
                return idx
            }
        }
        for idx in 0..<min(start, prompts.count) {
            if idx < typedLines.count && !OnboardingPracticeSpec.matches(typed: typedLines[idx], prompt: prompts[idx]) {
                return idx
            }
        }
        return nil
    }

    private func schedulePracticeFocus(_ index: Int) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.16) {
            if step == .practice {
                focusedLine = index
            }
        }
    }
}
