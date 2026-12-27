// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import VieLotusCore
import VieLotusTrace
import SwiftUI
import AppKit

enum SettingsTab: String, CaseIterable, Identifiable {
    case settings = "settings"
    case about = "about"

    var id: String { rawValue }

    var icon: String {
        switch self {
        case .settings: return "slider.horizontal.3"
        case .about: return "info.circle"
        }
    }

    func title(uiLanguage: ResolvedUILanguage) -> String {
        switch self {
        case .settings: return L10n.tr("Cài đặt", "Settings", language: uiLanguage)
        case .about: return L10n.tr("Thông tin", "About", language: uiLanguage)
        }
    }
}

struct SettingsView: View {
    @ObservedObject var prefs = Preferences.shared
    @ObservedObject private var updater = UpdateManager.shared
    @Environment(\.colorScheme) private var colorScheme
    @State private var selectedTab: SettingsTab
    @State private var showingMacroEditor = false
    @State private var showingAdaptiveSheet = false
    @State private var showingMultilingualSheet = false
    @State private var showingFeedbackSheet = false
    @State private var showingUpdateSheet = false
    @State private var showingTypingAdvancedPopover = false
    @State private var macroCount: Int = MacroEngine.shared.getMacroEntries().count
    @State private var tisStatus: InputSourceStatus = InputSourceDoctor.inspect()
    @State private var secureInputState: SecureInputState = SecureInputMonitor.shared.currentState
    @State private var quickTestText: String = ""

    init(initialTab: SettingsTab = .settings) {
        _selectedTab = State(initialValue: initialTab)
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

    private var selectedSegmentSurfaceColor: Color {
        isDark ? Color(red: 0.19, green: 0.23, blue: 0.22) : Color.white
    }

    private var headerSubtitleText: String {
        return prefs.tr(
            "Bàn phím đa ngôn ngữ • 100% Offline • Không cần quyền Trợ năng",
            "Global Multilingual Keyboard • 100% Offline • No Accessibility Needed"
        )
    }

    private var footerStatusText: String {
        let lang = prefs.desktopTypingLanguage
        let uiLang = prefs.resolvedUILanguage
        let count = prefs.activeMenuLanguages.count
        let hotkeySuffix = (count > 1 && !prefs.languageSwitchHotkey.shortBadge.isEmpty)
            ? " • \(prefs.languageSwitchHotkey.shortBadge)"
            : ""
        if count == 1 {
            return prefs.fmt(
                "%@ %@ • 1 ngôn ngữ",
                "%@ %@ • 1 language",
                lang.flagEmoji,
                lang.shortTitle(uiLanguage: uiLang)
            )
        }
        return prefs.fmt(
            "%@ %@ • %d ngôn ngữ%@",
            "%@ %@ • %d languages%@",
            lang.flagEmoji,
            lang.shortTitle(uiLanguage: uiLang),
            count,
            hotkeySuffix
        )
    }

    private var quickTestPlaceholderText: String {
        switch prefs.desktopTypingLanguage {
        case .vietnamese:
            if prefs.smartBilingual {
                return prefs.inputMethod == .vni
                    ? "(VI • VNI) tru7o7ng3 → trưởng • window user"
                    : "(VI • Telex) truowngr → trưởng • window user"
            }
            return prefs.inputMethod == .vni
                ? "(VI • VNI) tru7o7ng3 → trưởng • du9 → đu"
                : "(VI • Telex) truowngr → trưởng • dud → đu"
        case .english:
            return "(EN) im → I'm • dont → don't • cant → can't"
        case .spanish:
            return "(ES) manana → mañana • tambien → también"
        case .portuguese:
            return "(PT) tambem → também • nao → não"
        case .french:
            return "(FR) l'ecole → l'école • tres → très"
        case .german:
            return "(DE) mochte → möchte • uber → über"
        case .indonesian:
            return "(ID) " + prefs.tr("Nhập tiếng Indonesia & gõ tắt", "Type Indonesian & shortcuts")
        case .italian:
            return "(IT) perche → perché • piu → più"
        }
    }

    private var cleanDisplayVersion: String {
        let raw = AppInfo.appVersion
        if let dashIdx = raw.firstIndex(of: "-") {
            return String(raw[..<dashIdx])
        }
        return raw
    }

    var body: some View {
        VStack(spacing: 0) {
            // MARK: - Header: Minimalist Landscape Header
            HStack(spacing: 12) {
                Image(nsImage: NSApp.applicationIconImage)
                    .resizable()
                    .interpolation(.high)
                    .frame(width: 38, height: 38)
                    .shadow(color: .black.opacity(0.12), radius: 2.5, x: 0, y: 1)

                VStack(alignment: .leading, spacing: 3) {
                    HStack(spacing: 6) {
                        Text("SenBoard")
                            .font(.system(size: 16, weight: .bold))
                            .lineLimit(1)
                            .fixedSize(horizontal: true, vertical: false)
                        Text("v\(cleanDisplayVersion)")
                            .font(.system(size: 10.5, weight: .semibold, design: .rounded))
                            .lineLimit(1)
                            .fixedSize(horizontal: true, vertical: false)
                            .padding(.horizontal, 7)
                            .padding(.vertical, 2)
                            .background(brandAccent.opacity(0.15))
                            .foregroundColor(brandAccent)
                            .clipShape(Capsule())
                            .help(prefs.fmt("Phiên bản chi tiết: v%@", "Detailed version: v%@", AppInfo.appVersion))

                        headerUpdatePill
                            .fixedSize(horizontal: true, vertical: false)
                    }
                    Text(headerSubtitleText)
                        .font(.system(size: 11.5))
                        .foregroundColor(.secondary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                        .minimumScaleFactor(0.88)
                }
                .layoutPriority(0)

                Spacer(minLength: 14)

                // Custom clean segmented switcher (luôn giữ 1 dòng trên cả 8 ngôn ngữ)
                HStack(spacing: 2) {
                    ForEach(SettingsTab.allCases) { tab in
                        let isSelected = (selectedTab == tab)
                        Button {
                            selectedTab = tab
                        } label: {
                            HStack(spacing: 5) {
                                Image(systemName: tab.icon)
                                    .font(.system(size: 11.5, weight: .semibold))
                                Text(tab.title(uiLanguage: prefs.resolvedUILanguage))
                                    .font(.system(size: 12, weight: isSelected ? .semibold : .medium))
                                    .lineLimit(1)
                            }
                            .fixedSize(horizontal: true, vertical: false)
                            .padding(.horizontal, 12)
                            .padding(.vertical, 6)
                            .background(
                                RoundedRectangle(cornerRadius: 6.5, style: .continuous)
                                    .fill(isSelected ? selectedSegmentSurfaceColor : Color.clear)
                                    .shadow(color: isSelected ? .black.opacity(isDark ? 0.35 : 0.08) : .clear, radius: 1.5, x: 0, y: 0.5)
                            )
                            .foregroundColor(isSelected ? .primary : .secondary)
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(3)
                .background(
                    RoundedRectangle(cornerRadius: 8.5, style: .continuous)
                        .fill(isDark ? Color.white.opacity(0.08) : Color.secondary.opacity(0.12))
                )
                .fixedSize(horizontal: true, vertical: false)
                .layoutPriority(1)
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
            .background(barSurfaceColor)

            Divider()

            // MARK: - Tab Content (Landscape Rectangle — Zero Scroll Needed)
            Group {
                switch selectedTab {
                case .settings:
                    settingsTabView
                case .about:
                    aboutTabView
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
            .background(windowCanvasColor)

            Divider()

            // MARK: - Clean Footer
            HStack(spacing: 10) {
                HStack(spacing: 7) {
                    Circle()
                        .fill(tisStatusColor)
                        .frame(width: 7, height: 7)
                    Text(footerStatusText)
                        .font(.system(size: 11.5, weight: .medium))
                        .foregroundColor(.secondary)
                        .lineLimit(1)
                        .truncationMode(.tail)
                }

                Spacer(minLength: 10)

                Menu {
                    Button {
                        prefs.uiLanguage = .auto
                    } label: {
                        if prefs.uiLanguage == .auto {
                            Label(prefs.tr("Tự động (Theo hệ thống)", "Auto (System)"), systemImage: "checkmark")
                        } else {
                            Text(prefs.tr("Tự động (Theo hệ thống)", "Auto (System)"))
                        }
                    }

                    Divider()

                    ForEach(UILanguagePreference.allCases.filter { $0 != .auto }, id: \.rawValue) { option in
                        Button {
                            prefs.uiLanguage = option
                        } label: {
                            if prefs.uiLanguage == option {
                                Label("\(option.flagEmoji) \(option.nativeDisplayName)", systemImage: "checkmark")
                            } else {
                                Text("\(option.flagEmoji) \(option.nativeDisplayName)")
                            }
                        }
                    }
                } label: {
                    HStack(spacing: 5) {
                        Image(systemName: "globe")
                            .font(.system(size: 11, weight: .medium))
                            .foregroundColor(brandAccent)
                        Text(prefs.uiLanguage.shortBadge)
                            .font(.system(size: 11.5, weight: .medium))
                            .foregroundColor(.primary)
                            .lineLimit(1)
                        Image(systemName: "chevron.up.chevron.down")
                            .font(.system(size: 8.5, weight: .semibold))
                            .foregroundColor(.secondary)
                    }
                    .padding(.horizontal, 9)
                    .frame(height: 26)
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

                Button {
                    OnboardingWindowManager.shared.show(resetToStart: true)
                } label: {
                    HStack(spacing: 5) {
                        Image(systemName: "book")
                            .font(.system(size: 11, weight: .semibold))
                            .foregroundColor(brandAccent)
                        Text(prefs.tr("Hướng dẫn", "Setup Guide"))
                            .font(.system(size: 11.5, weight: .semibold))
                            .foregroundColor(.primary)
                            .lineLimit(1)
                    }
                    .padding(.horizontal, 10)
                    .frame(height: 26)
                    .background(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .fill(cardSurfaceColor)
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .strokeBorder(cardBorderColor, lineWidth: 1)
                    )
                }
                .buttonStyle(.plain)
                .fixedSize()
                .help(prefs.tr(
                    "Mở lại hướng dẫn thiết lập và luyện gõ tiếng Việt",
                    "Reopen the setup guide and interactive typing practice"
                ))

                Button {
                    showingFeedbackSheet = true
                } label: {
                    HStack(spacing: 5) {
                        Image(systemName: "bubble.left.and.text.bubble.right")
                            .font(.system(size: 11, weight: .semibold))
                            .foregroundColor(brandAccent)
                        Text(prefs.tr("Góp ý", "Feedback"))
                            .font(.system(size: 11.5, weight: .semibold))
                            .foregroundColor(.primary)
                            .lineLimit(1)
                    }
                    .padding(.horizontal, 10)
                    .frame(height: 26)
                    .background(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .fill(cardSurfaceColor)
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .strokeBorder(cardBorderColor, lineWidth: 1)
                    )
                }
                .buttonStyle(.plain)
                .fixedSize()
                .help(prefs.tr(
                    "Gửi góp ý, báo lỗi gõ từ hoặc đề xuất tính năng",
                    "Send feedback, report typing bugs, or suggest features"
                ))
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 10)
            .background(barSurfaceColor)
        }
        .tint(brandAccent)
        .background(windowCanvasColor)
        .environment(\.layoutDirection, prefs.resolvedUILanguage.isRTL ? .rightToLeft : .leftToRight)
        .frame(
            width: SettingsWindowManager.preferredContentSize.width,
            height: SettingsWindowManager.preferredContentSize.height
        )
        .sheet(isPresented: $showingMacroEditor) {
            MacroEditorView(prefs: prefs)
        }
        .sheet(isPresented: $showingAdaptiveSheet) {
            AdaptiveCompatibilitySheet(prefs: prefs)
        }
        .sheet(isPresented: $showingMultilingualSheet) {
            MultilingualSettingsSheet(prefs: prefs)
        }
        .sheet(isPresented: $showingFeedbackSheet) {
            FeedbackSheetView(prefs: prefs) {
                showingFeedbackSheet = false
            }
        }
        .sheet(isPresented: $showingUpdateSheet) {
            UpdateSheetView(prefs: prefs, updater: updater) {
                showingUpdateSheet = false
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: SettingsWindowManager.openFeedbackSheetNotification)) { _ in
            showingFeedbackSheet = true
        }
        .onAppear {
            if !prefs.terminalDirectMode { prefs.terminalDirectMode = true }
            if !prefs.passthroughRemoteApps { prefs.passthroughRemoteApps = true }
            macroCount = MacroEngine.shared.getMacroEntries(language: prefs.desktopTypingLanguage.macroLanguage).count
            tisStatus = InputSourceDoctor.inspect()
            SecureInputMonitor.shared.invalidate()
            secureInputState = SecureInputMonitor.shared.currentState
            if prefs.launchAtLogin {
                prefs.applyLaunchAtLoginRegistration(enabled: true)
            }
            Task {
                await updater.checkIfNeededOnSettingsOpen()
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: MacroEngine.macrosDidChangeNotification)) { _ in
            macroCount = MacroEngine.shared.getMacroEntries(language: prefs.desktopTypingLanguage.macroLanguage).count
        }
        .onChange(of: prefs.desktopTypingLanguage) { newLanguage in
            macroCount = MacroEngine.shared.getMacroEntries(language: newLanguage.macroLanguage).count
        }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            tisStatus = InputSourceDoctor.inspect()
            SecureInputMonitor.shared.invalidate()
            secureInputState = SecureInputMonitor.shared.currentState
        }
        .onReceive(
            DistributedNotificationCenter.default()
                .publisher(for: InputSourceDoctor.selectedInputSourceChangedNotification)
                .receive(on: DispatchQueue.main)
        ) { _ in
            tisStatus = InputSourceDoctor.inspect()
        }
        .onReceive(
            DistributedNotificationCenter.default()
                .publisher(for: InputSourceDoctor.enabledInputSourcesChangedNotification)
                .receive(on: DispatchQueue.main)
        ) { _ in
            tisStatus = InputSourceDoctor.inspect()
        }
    }

    // MARK: - Tab 1: Cài đặt (Bố cục ngang gọn-sạch, chuẩn Global Keyboard)
    private var settingsTabView: some View {
        VStack(alignment: .leading, spacing: 14) {
            if secureInputState.isActive {
                HStack(spacing: 10) {
                    Image(systemName: "lock.shield.fill")
                        .font(.system(size: 14, weight: .semibold))
                        .foregroundColor(.orange)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(prefs.tr(
                            "Secure Input đang chặn bộ gõ tiếng Việt",
                            "Secure Input is blocking Vietnamese typing"
                        ))
                            .font(.system(size: 11.5, weight: .semibold))
                        if let holder = secureInputState.holderName, !holder.isEmpty {
                            let pidSuffix = secureInputState.holderPID.map { " (PID \($0))" } ?? ""
                            let isRawLoginWindow = secureInputState.holderBundleID?.lowercased() == "com.apple.loginwindow"
                                || holder.lowercased() == "loginwindow"
                            if secureInputState.maskedByLoginWindow && isRawLoginWindow {
                                Text(prefs.tr(
                                    "macOS đang báo loginwindow sau khi mở khóa, nhưng ứng dụng khác (Chrome Remote Desktop, 1Password, Terminal…) vẫn có thể đang giữ khóa. Khóa màn hình lại sẽ không gỡ được — hãy đóng ứng dụng giữ khóa đó.",
                                    "macOS reports loginwindow after unlock, which often masks another app still holding Secure Input (Chrome Remote Desktop, 1Password, Terminal…). Re-locking will not clear it — close the holding app instead."
                                ))
                                    .font(.system(size: 10.5))
                                    .foregroundColor(.secondary)
                            } else if secureInputState.maskedByLoginWindow {
                                Text(prefs.fmt(
                                    "Ứng dụng giữ khóa trước khi khóa màn hình: %@%@ (macOS hiện báo loginwindow). Hãy đóng ô mật khẩu hoặc thoát %@ để gõ lại.",
                                    "Held before screen lock by: %@%@ (macOS now reports loginwindow). Close its password field or quit %@ to resume typing.",
                                    holder,
                                    pidSuffix,
                                    holder
                                ))
                                    .font(.system(size: 10.5))
                                    .foregroundColor(.secondary)
                            } else {
                                Text(prefs.fmt(
                                    "Ứng dụng đang giữ khóa: %@%@. Hãy đóng ô mật khẩu hoặc mở khóa ứng dụng đó để gõ lại.",
                                    "Held by: %@%@. Close its password field or unlock that app to resume typing.",
                                    holder,
                                    pidSuffix
                                ))
                                    .font(.system(size: 10.5))
                                    .foregroundColor(.secondary)
                            }
                        } else {
                            Text(prefs.tr(
                                "Một ứng dụng (1Password, Bitwarden, Terminal sudo...) đang bật Secure Input nên macOS tạm khóa mọi bộ gõ.",
                                "An app (1Password, Bitwarden, Terminal sudo, etc.) has enabled Secure Input, pausing all third-party IMEs."
                            ))
                                .font(.system(size: 10.5))
                                .foregroundColor(.secondary)
                        }
                    }
                    Spacer(minLength: 6)
                    Button(prefs.tr("Kiểm tra lại", "Recheck")) {
                        SecureInputMonitor.shared.invalidate()
                        secureInputState = SecureInputMonitor.shared.currentState
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.mini)
                }
                .padding(.horizontal, 12)
                .padding(.vertical, 8)
                .background(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .fill(Color.orange.opacity(colorScheme == .dark ? 0.14 : 0.09))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .strokeBorder(Color.orange.opacity(0.35), lineWidth: 1)
                )
            }

            // Nhóm 1: Kiểu gõ & ngôn ngữ (Hướng B — Grouped Native Inspector)
            VStack(alignment: .leading, spacing: 7) {
                Text(prefs.tr("Kiểu gõ & ngôn ngữ", "Typing & language"))
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(.secondary)
                    .lineLimit(1)

                VStack(spacing: 0) {
                    // Hàng trên trong Nhóm 1: chọn ngôn ngữ + Nâng cao + Quản lý ngôn ngữ
                    HStack(spacing: 8) {
                        Menu {
                            ForEach(prefs.activeMenuLanguages) { lang in
                                Button {
                                    prefs.selectLanguage(lang, forBundleID: VieLotusIMController.lastExternalAppBundleID)
                                } label: {
                                    if prefs.desktopTypingLanguage == lang {
                                        Label("\(lang.flagEmoji) \(lang.shortTitle(uiLanguage: prefs.resolvedUILanguage))", systemImage: "checkmark")
                                    } else {
                                        Text("\(lang.flagEmoji) \(lang.shortTitle(uiLanguage: prefs.resolvedUILanguage))")
                                    }
                                }
                            }

                            Divider()

                            Button {
                                showingMultilingualSheet = true
                            } label: {
                                Label(
                                    prefs.tr("Thêm / Quản lý ngôn ngữ...", "Add / Manage Languages..."),
                                    systemImage: "plus.circle"
                                )
                            }
                        } label: {
                            HStack(spacing: 5) {
                                Text("\(prefs.desktopTypingLanguage.flagEmoji) \(prefs.desktopTypingLanguage.shortTitle(uiLanguage: prefs.resolvedUILanguage))")
                                    .font(.system(size: 12, weight: .semibold))
                                    .foregroundColor(.primary)
                                    .lineLimit(1)
                                Image(systemName: "chevron.up.chevron.down")
                                    .font(.system(size: 8.5, weight: .semibold))
                                    .foregroundColor(.secondary)
                            }
                            .padding(.horizontal, 10)
                            .frame(height: 26)
                            .background(
                                RoundedRectangle(cornerRadius: 7, style: .continuous)
                                    .fill(isDark ? Color.white.opacity(0.06) : Color.black.opacity(0.03))
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 7, style: .continuous)
                                    .strokeBorder(cardBorderColor, lineWidth: 0.9)
                            )
                        }
                        .menuStyle(.button)
                        .buttonStyle(.plain)
                        .menuIndicator(.hidden)
                        .fixedSize()
                        .help(prefs.tr(
                            "Chọn ngôn ngữ đã thêm (hoặc mở Quản lý ngôn ngữ để thêm/bớt)",
                            "Switch among added languages (or open Manage Languages to add/remove)"
                        ))

                        Spacer(minLength: 6)

                        if prefs.desktopTypingLanguage == .vietnamese {
                            typingAdvancedHeaderButton
                        }

                        Button {
                            showingMultilingualSheet = true
                        } label: {
                            HStack(spacing: 5) {
                                Text(prefs.tr("Ngôn ngữ", "Languages"))
                                    .font(.system(size: 11, weight: .medium))
                                    .foregroundColor(.primary)
                                    .lineLimit(1)
                                if prefs.activeMenuLanguages.count > 1 && !prefs.languageSwitchHotkey.shortBadge.isEmpty {
                                    Text(prefs.languageSwitchHotkey.shortBadge)
                                        .font(.system(size: 9.5, weight: .semibold, design: .monospaced))
                                        .foregroundColor(brandAccent)
                                        .padding(.horizontal, 5)
                                        .padding(.vertical, 1.5)
                                        .background(brandAccent.opacity(isDark ? 0.20 : 0.10))
                                        .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
                                }
                            }
                            .padding(.horizontal, 9)
                            .frame(height: 26)
                            .background(
                                RoundedRectangle(cornerRadius: 7, style: .continuous)
                                    .fill(isDark ? Color.white.opacity(0.05) : Color.black.opacity(0.025))
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 7, style: .continuous)
                                    .strokeBorder(cardBorderColor, lineWidth: 0.9)
                            )
                        }
                        .buttonStyle(.plain)
                        .fixedSize()
                        .help(prefs.tr(
                            "Thêm/bớt ngôn ngữ hiển thị, chỉnh phím tắt đổi nhanh và nhớ theo App",
                            "Add/remove displayed languages, configure switch hotkey, and per-app memory"
                        ))
                    }
                    .padding(.horizontal, 14)
                    .padding(.vertical, 9)

                    hairlineDivider

                    if prefs.desktopTypingLanguage == .vietnamese {
                        // Hàng giữa trong Nhóm 1: Telex | VNI (segmented picker) + Dấu trước âm (toggle)
                        HStack(spacing: 0) {
                            HStack(spacing: 4) {
                                inputMethodSegment(
                                    method: .telex,
                                    title: "Telex",
                                    example: "s f r x j w · vieetj → việt",
                                    helpText: prefs.tr("Bỏ dấu tự do • Z xoá dấu", "Free-tone typing • Z removes tone")
                                )
                                inputMethodSegment(
                                    method: .vni,
                                    title: "VNI",
                                    example: "1–5, 6–9 · viet65 → việt",
                                    helpText: nil
                                )
                            }
                            .padding(3)
                            .background(
                                RoundedRectangle(cornerRadius: 8.5, style: .continuous)
                                    .fill(isDark ? Color.white.opacity(0.05) : Color.black.opacity(0.035))
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 8.5, style: .continuous)
                                    .strokeBorder(cardBorderColor.opacity(0.7), lineWidth: 0.8)
                            )
                            .frame(maxWidth: .infinity)

                            Rectangle()
                                .fill(cardBorderColor.opacity(0.85))
                                .frame(width: 1)
                                .padding(.vertical, 4)
                                .padding(.horizontal, 14)

                            HStack(spacing: 10) {
                                VStack(alignment: .leading, spacing: 2) {
                                    Text(prefs.tr("Dấu trước âm", "Tone-first"))
                                        .font(.system(size: 12.5, weight: .semibold))
                                        .foregroundColor(.primary)
                                        .lineLimit(1)
                                    Text("rrung → rủng")
                                        .font(.system(size: 10.5, weight: .medium, design: .monospaced))
                                        .foregroundColor(.secondary)
                                        .lineLimit(1)
                                }
                                Spacer(minLength: 4)
                                Toggle(
                                    "",
                                    isOn: Binding(
                                        get: { prefs.grammarProfile == .senFlex },
                                        set: { prefs.grammarProfile = $0 ? .senFlex : .classic }
                                    )
                                )
                                .labelsHidden()
                                .toggleStyle(.switch)
                                .controlSize(.small)
                                .tint(brandAccent)
                            }
                            .frame(width: 214)
                            .help(prefs.tr(
                                "Bật để cho phép bỏ dấu trước nguyên âm (vd: rrung → rủng)",
                                "Allow typing tone marks before the vowel (e.g. rrung → rủng)"
                            ))
                        }
                        .padding(.horizontal, 14)
                        .padding(.vertical, 10)

                        hairlineDivider

                        // Hàng đáy trong Nhóm 1: Song ngữ thông minh (dải nhấn Emerald dịu)
                        groupedSmartBilingualRow
                    } else {
                        groupedLatinAutoAccentRow
                    }
                }
                .background(
                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                        .fill(cardSurfaceColor)
                )
                .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                        .strokeBorder(cardBorderColor, lineWidth: 1)
                )
            }

            // Nhóm 2: Tiện ích & tương thích (2 bảng nhóm song song, mỗi bảng 3 hàng kẻ mảnh)
            VStack(alignment: .leading, spacing: 7) {
                Text(prefs.tr("Tiện ích & tương thích", "Utilities & compatibility"))
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(.secondary)
                    .lineLimit(1)

                HStack(alignment: .top, spacing: 12) {
                    // Bảng trái: Gõ tắt & Mẫu câu | Chế độ Code | Tốc gõ phụ âm
                    VStack(spacing: 0) {
                        // Hàng 1: Gõ tắt & Mẫu câu (có cả nút Quản lý + công tắc Toggle rõ ràng)
                        HStack(spacing: 8) {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(prefs.tr("Gõ tắt & Mẫu câu", "Shortcuts & Phrases"))
                                    .font(.system(size: 12.5, weight: .semibold))
                                    .foregroundColor(.primary)
                                    .lineLimit(1)
                                Text(prefs.fmt(
                                    "%d cụm từ (%@)",
                                    "%d items (%@)",
                                    macroCount,
                                    prefs.desktopTypingLanguage.shortBadge
                                ))
                                    .font(.system(size: 11))
                                    .foregroundColor(.secondary)
                                    .lineLimit(1)
                            }
                            Spacer(minLength: 6)
                            compactActionButton(title: prefs.tr("Quản lý", "Manage")) {
                                showingMacroEditor = true
                            }
                            Toggle("", isOn: $prefs.macroEnabled)
                                .labelsHidden()
                                .toggleStyle(.switch)
                                .controlSize(.small)
                                .tint(brandAccent)
                        }
                        .padding(.horizontal, 14)
                        .frame(maxWidth: .infinity, minHeight: 54, alignment: .leading)

                        hairlineDivider

                        // Hàng 2: Chế độ Code
                        HStack(spacing: 8) {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(prefs.tr("Chế độ Code", "Code Mode"))
                                    .font(.system(size: 12.5, weight: .semibold))
                                    .foregroundColor(.primary)
                                    .lineLimit(1)
                                Text(prefs.developerMode
                                    ? prefs.tr("Tự ngắt dấu trong `code` & terminal", "Auto-pause tones in `code` & terminal")
                                    : prefs.tr("Tự ngắt dấu trong `code` & terminal", "Auto-pause tones in `code` & terminal"))
                                    .font(.system(size: 11))
                                    .foregroundColor(.secondary)
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.9)
                            }
                            Spacer(minLength: 6)
                            Toggle("", isOn: $prefs.developerMode)
                                .labelsHidden()
                                .toggleStyle(.switch)
                                .controlSize(.small)
                                .tint(brandAccent)
                        }
                        .padding(.horizontal, 14)
                        .frame(maxWidth: .infinity, minHeight: 54, alignment: .leading)

                        hairlineDivider

                        // Hàng 3: Tốc gõ phụ âm (VI) — 3 pill đa chọn kiểu checkbox
                        groupedConsonantRow
                    }
                    .background(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .fill(cardSurfaceColor)
                    )
                    .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                    .overlay(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .strokeBorder(cardBorderColor, lineWidth: 1)
                    )

                    // Bảng phải: Tương thích ứng dụng | Trạng thái bộ gõ | Khởi động cùng macOS
                    VStack(spacing: 0) {
                        groupedAdaptiveRow
                        hairlineDivider
                        groupedSystemStatusRow
                        hairlineDivider
                        groupedLaunchAtLoginRow
                    }
                    .background(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .fill(cardSurfaceColor)
                    )
                    .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                    .overlay(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .strokeBorder(cardBorderColor, lineWidth: 1)
                    )
                }
            }

            // Hàng 3: Thanh Thử gõ nhanh (Đa ngôn ngữ)
            quickTestBar

            Spacer(minLength: 0)
        }
        .padding(.horizontal, 20)
        .padding(.top, 12)
        .padding(.bottom, 10)
    }

    private var hairlineDivider: some View {
        Rectangle()
            .fill(cardBorderColor.opacity(isDark ? 0.85 : 0.75))
            .frame(height: 1)
    }

    private func inputMethodSegment(
        method: InputMethodType,
        title: String,
        example: String,
        helpText: String? = nil
    ) -> some View {
        let isSelected = (prefs.inputMethod == method)
        return Button {
            prefs.inputMethod = method
        } label: {
            VStack(alignment: .leading, spacing: 2.5) {
                HStack(spacing: 4.5) {
                    if isSelected {
                        Image(systemName: "checkmark")
                            .font(.system(size: 10, weight: .bold))
                            .foregroundColor(brandAccent)
                    }
                    Text(title)
                        .font(.system(size: 12.5, weight: isSelected ? .bold : .semibold))
                        .foregroundColor(isSelected ? .primary : .secondary)
                        .lineLimit(1)
                    Spacer(minLength: 0)
                }
                Text(example)
                    .font(.system(size: 10, weight: .medium, design: .monospaced))
                    .foregroundColor(isSelected ? brandAccent : .secondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.85)
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 6.5)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(
                RoundedRectangle(cornerRadius: 6.5, style: .continuous)
                    .fill(isSelected ? (isDark ? brandAccent.opacity(0.22) : cardSurfaceColor) : Color.clear)
            )
            .overlay(
                RoundedRectangle(cornerRadius: 6.5, style: .continuous)
                    .strokeBorder(
                        isSelected ? brandAccent.opacity(isDark ? 0.65 : 0.45) : Color.clear,
                        lineWidth: 1
                    )
            )
            .shadow(
                color: isSelected && !isDark ? Color.black.opacity(0.05) : Color.clear,
                radius: 2,
                y: 1
            )
        }
        .buttonStyle(.plain)
        .help(helpText ?? "")
    }

    private func compactActionButton(title: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Text(title)
                .font(.system(size: 11, weight: .medium))
                .foregroundColor(.primary)
                .lineLimit(1)
                .fixedSize(horizontal: true, vertical: false)
                .padding(.horizontal, 9)
                .padding(.vertical, 3.5)
                .background(
                    RoundedRectangle(cornerRadius: 6, style: .continuous)
                        .fill(isDark ? Color.white.opacity(0.08) : Color.secondary.opacity(0.08))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 6, style: .continuous)
                        .strokeBorder(cardBorderColor, lineWidth: 0.9)
                )
        }
        .buttonStyle(.plain)
    }

    private var hasCustomTypingAdvanced: Bool {
        !prefs.modernOrthography || prefs.extendedTelexW
    }

    private var typingAdvancedHeaderButton: some View {
        Button {
            showingTypingAdvancedPopover.toggle()
        } label: {
            HStack(spacing: 4) {
                Image(systemName: "slider.horizontal.3")
                    .font(.system(size: 10, weight: .semibold))
                    .foregroundColor(hasCustomTypingAdvanced ? brandAccent : .secondary)
                Text(prefs.tr("Nâng cao", "Advanced"))
                    .font(.system(size: 11, weight: .medium))
                    .foregroundColor(hasCustomTypingAdvanced ? brandAccent : .primary)
                    .lineLimit(1)
                if hasCustomTypingAdvanced {
                    Circle()
                        .fill(brandAccent)
                        .frame(width: 5, height: 5)
                }
            }
            .padding(.horizontal, 8)
            .frame(height: 24)
            .background(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .fill(hasCustomTypingAdvanced
                        ? brandAccent.opacity(isDark ? 0.18 : 0.10)
                        : cardSurfaceColor)
            )
            .overlay(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .strokeBorder(
                        hasCustomTypingAdvanced ? brandAccent.opacity(0.45) : cardBorderColor,
                        lineWidth: 1
                    )
            )
        }
        .buttonStyle(.plain)
        .fixedSize()
        .help(prefs.tr(
            "Tuỳ chọn kiểu gõ nâng cao (Vị trí dấu thanh cho Telex & VNI, Telex mở rộng)",
            "Advanced typing options (Tone placement for Telex & VNI, Extended Telex)"
        ))
        .popover(isPresented: $showingTypingAdvancedPopover, arrowEdge: .bottom) {
            typingAdvancedPopoverView
        }
    }

    private func tonePlacementOptionRow(
        label: String,
        isDefault: Bool,
        isSelected: Bool,
        action: @escaping () -> Void
    ) -> some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Image(systemName: isSelected ? "largecircle.fill.circle" : "circle")
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundColor(isSelected ? brandAccent : .secondary.opacity(0.6))
                Text(label)
                    .font(.system(size: 12, weight: isSelected ? .semibold : .regular))
                    .foregroundColor(.primary)
                if isDefault {
                    Text(prefs.tr("Mặc định", "Default"))
                        .font(.system(size: 9.5, weight: .medium))
                        .foregroundColor(isSelected ? brandAccent : .secondary)
                        .padding(.horizontal, 5)
                        .padding(.vertical, 1.5)
                        .background(
                            RoundedRectangle(cornerRadius: 4, style: .continuous)
                                .fill(isSelected ? brandAccent.opacity(isDark ? 0.22 : 0.12) : Color.secondary.opacity(0.12))
                        )
                }
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 9)
            .padding(.vertical, 6)
            .background(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .fill(isSelected ? brandAccent.opacity(isDark ? 0.15 : 0.08) : (isDark ? Color.white.opacity(0.04) : Color.secondary.opacity(0.05)))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .strokeBorder(isSelected ? brandAccent.opacity(0.55) : cardBorderColor, lineWidth: 0.9)
            )
        }
        .buttonStyle(.plain)
    }

    private var typingAdvancedPopoverView: some View {
        VStack(alignment: .leading, spacing: 11) {
            HStack(spacing: 6) {
                Image(systemName: "slider.horizontal.3")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(brandAccent)
                Text(prefs.tr("Kiểu gõ • Nâng cao", "Typing • Advanced"))
                    .font(.system(size: 12.5, weight: .bold))
                    .foregroundColor(.primary)
            }

            Divider()

            VStack(alignment: .leading, spacing: 6) {
                HStack(spacing: 6) {
                    Text(prefs.tr("Vị trí dấu thanh", "Tone placement"))
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundColor(.primary)
                    Text("Telex & VNI")
                        .font(.system(size: 9.5, weight: .semibold))
                        .foregroundColor(brandAccent)
                        .padding(.horizontal, 5)
                        .padding(.vertical, 1.5)
                        .background(brandAccent.opacity(isDark ? 0.20 : 0.11))
                        .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
                }

                tonePlacementOptionRow(
                    label: "hoà, khoẻ, tuý",
                    isDefault: true,
                    isSelected: prefs.modernOrthography
                ) {
                    prefs.modernOrthography = true
                }

                tonePlacementOptionRow(
                    label: "hòa, khỏe, túy",
                    isDefault: false,
                    isSelected: !prefs.modernOrthography
                ) {
                    prefs.modernOrthography = false
                }

                Text(prefs.tr(
                    "Áp dụng cho cả Telex và VNI (vần mở oa, oe, uy). Các từ như huế, thuế, tuệ, quý, quà, già, toán giữ nguyên.",
                    "Applies to both Telex and VNI (open oa, oe, uy). Words like huế, thuế, tuệ, quý, quà, già, toán are unchanged."
                ))
                .font(.system(size: 10.5))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            }

            Divider()

            Toggle(isOn: $prefs.extendedTelexW) {
                VStack(alignment: .leading, spacing: 3) {
                    HStack(spacing: 6) {
                        Text(prefs.tr(
                            "Telex mở rộng (w → ư sau phụ âm)",
                            "Extended Telex (w → ư after consonant)"
                        ))
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundColor(.primary)
                    }

                    Text(prefs.tr(
                        "Chỉ áp dụng cho Telex. Biến w thành ư sau phụ âm hợp lệ gồm cả đ (tw → tư, twngf → từng, trwongf → trường, ngwoif → người, ddwocj / ddwjoc → được). Gõ ww để huỷ (ddww → đw). Tắt mặc định để giữ ddwoij → đợi, ddwats → đắt và tránh nháy dấu khi gõ swift, sweet, twitter.",
                        "Telex only. Convert w to ư after valid consonants including đ (tw → tư, twngf → từng, trwongf → trường, ngwoif → người, ddwocj / ddwjoc → được). Type ww to cancel (ddww → đw). Off by default to keep ddwoij → đợi, ddwats → đắt and avoid inline flicker on swift, sweet, twitter."
                    ))
                    .font(.system(size: 10.5))
                    .foregroundColor(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                }
            }
            .toggleStyle(.switch)
            .controlSize(.small)
            .tint(brandAccent)
        }
        .padding(14)
        .frame(width: 340, alignment: .leading)
    }

    private var groupedSmartBilingualRow: some View {
        let isOn = prefs.smartBilingual
        return HStack(spacing: 10) {
            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 6) {
                    Text(prefs.tr("Song ngữ thông minh", "Smart Bilingual"))
                        .font(.system(size: 12.5, weight: .semibold))
                        .foregroundColor(.primary)
                        .lineLimit(1)
                    Text(isOn ? prefs.tr("Đang bật", "On") : prefs.tr("Gợi ý Anh–Việt", "EN–VI Option"))
                        .font(.system(size: 10, weight: .semibold))
                        .padding(.horizontal, 6.5)
                        .padding(.vertical, 1.5)
                        .background(isOn ? brandAccent.opacity(isDark ? 0.24 : 0.13) : Color.secondary.opacity(0.12))
                        .foregroundColor(isOn ? brandAccent : .secondary)
                        .clipShape(Capsule())
                }
                Text(
                    isOn
                        ? prefs.tr(
                            "Tự giữ nguyên từ tiếng Anh và mã lệnh khi gõ Telex/VNI",
                            "Auto-keep English words and code while typing Telex/VNI"
                        )
                        : prefs.tr(
                            "Đang tắt (thuần Việt: dud → đu). Bật để tự giữ từ tiếng Anh",
                            "Off (pure Vietnamese: dud → đu). Turn on to keep English words"
                        )
                )
                .font(.system(size: 11))
                .foregroundColor(.secondary)
                .lineLimit(1)
                .minimumScaleFactor(0.9)
            }

            Spacer(minLength: 8)

            Toggle("", isOn: $prefs.smartBilingual)
                .labelsHidden()
                .toggleStyle(.switch)
                .controlSize(.small)
                .tint(brandAccent)
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 10)
        .frame(maxWidth: .infinity, minHeight: 50, alignment: .leading)
        .background(isOn ? brandAccent.opacity(isDark ? 0.14 : 0.065) : Color.clear)
    }

    private var groupedLatinAutoAccentRow: some View {
        let lang = prefs.desktopTypingLanguage
        let isPureOrId = (lang == .english || lang == .indonesian)
        let descriptionText: String = {
            switch lang {
            case .english:
                return prefs.tr(
                    "Gõ tiếng Anh chuẩn • Tự sửa im → I'm, dont → don't & gõ tắt EN",
                    "Pure English typing • Auto-fix im → I'm, dont → don't & EN shortcuts"
                )
            case .indonesian:
                return prefs.tr(
                    "Gõ tiếng Indonesia chuẩn • Hỗ trợ gõ tắt & mẫu câu riêng",
                    "Standard Indonesian typing • Dedicated shortcuts & quick phrases"
                )
            default:
                return prefs.tr(
                    "Tự thêm dấu US-QWERTY khi nhấn Space • Backspace để hoàn tác",
                    "US-QWERTY Auto-Accent on Space • Backspace to undo"
                )
            }
        }()

        return HStack(spacing: 12) {
            ZStack {
                RoundedRectangle(cornerRadius: 7.5, style: .continuous)
                    .fill(brandAccent.opacity(0.14))
                    .frame(width: 34, height: 34)
                Text(lang.shortBadge)
                    .font(.system(size: 12.5, weight: .bold, design: .rounded))
                    .foregroundColor(brandAccent)
            }

            VStack(alignment: .leading, spacing: 2.5) {
                Text("\(lang.flagEmoji) \(lang.shortTitle(uiLanguage: prefs.resolvedUILanguage))")
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundColor(.primary)
                Text(descriptionText)
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.9)
            }

            Spacer(minLength: 10)

            Toggle(
                isPureOrId ? prefs.tr("Tự sửa từ", "Auto-Fix") : "Auto-Accent",
                isOn: $prefs.latinAutoAccentEnabled
            )
            .toggleStyle(.switch)
            .controlSize(.small)
            .tint(brandAccent)
            .font(.system(size: 11.5, weight: .medium))
            .fixedSize()
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 12)
        .frame(maxWidth: .infinity, minHeight: 68, alignment: .leading)
        .background(brandAccent.opacity(isDark ? 0.12 : 0.05))
    }

    private var groupedConsonantRow: some View {
        let isVIActive = (prefs.desktopTypingLanguage == .vietnamese)
        return HStack(spacing: 6) {
            HStack(spacing: 5) {
                Text(prefs.tr("Tốc gõ phụ âm", "Quick Consonants"))
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundColor(.primary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.88)
                Text("VI")
                    .font(.system(size: 9, weight: .bold, design: .rounded))
                    .padding(.horizontal, 5)
                    .padding(.vertical, 1.5)
                    .background(Color.secondary.opacity(0.12))
                    .foregroundColor(.secondary)
                    .clipShape(RoundedRectangle(cornerRadius: 4, style: .continuous))
            }

            Spacer(minLength: 4)

            HStack(spacing: 5) {
                chipToggleButton(
                    label: prefs.tr("Đầu", "Initial"),
                    isOn: prefs.quickTelex,
                    helpText: prefs.tr("Phụ âm đầu nhanh: cc→ch, gg→gi, qq→qu", "Quick initial consonants: cc→ch, gg→gi, qq→qu")
                ) {
                    prefs.quickTelex.toggle()
                }
                chipToggleButton(
                    label: prefs.tr("Cuối", "Final"),
                    isOn: prefs.relaxedCoda,
                    helpText: prefs.tr("Phụ âm cuối nhanh: -g→-ng, -h→-nh, -k→-ch", "Quick final consonants: -g→-ng, -h→-nh, -k→-ch")
                ) {
                    prefs.relaxedCoda.toggle()
                }
                chipToggleButton(
                    label: "f/j/w/z",
                    isOn: prefs.genZMode,
                    helpText: prefs.tr("Cho phép phụ âm đầu f, j, w, z", "Allow leading f, j, w, z consonants")
                ) {
                    prefs.genZMode.toggle()
                }
            }
        }
        .padding(.horizontal, 14)
        .frame(maxWidth: .infinity, minHeight: 54, alignment: .leading)
        .opacity(isVIActive ? 1.0 : 0.58)
    }

    private var groupedAdaptiveRow: some View {
        let overrideCount = prefs.appModeOverrides.count
        let subtitleText: String = {
            if overrideCount > 0 {
                return prefs.fmt("Ẩn gạch chân & quy tắc · %d tuỳ chỉnh", "App rules · %d custom", overrideCount)
            }
            switch prefs.presentationModePreference {
            case .automatic:
                return prefs.tr("Tự động tối ưu theo từng ứng dụng", "Auto-optimized per app")
            case .directReplacement:
                return prefs.tr("Ưu tiên Direct Replacement", "Prefer Direct Replacement")
            case .markedText:
                return "Native Marked Text"
            case .passthrough:
                return prefs.tr("Đang tạm ngắt bộ gõ", "Passthrough (IME bypassed)")
            }
        }()

        return HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                Text(prefs.tr("Tương thích ứng dụng", "App Compatibility"))
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundColor(.primary)
                    .lineLimit(1)
                Text(subtitleText)
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.9)
            }
            Spacer(minLength: 6)
            compactActionButton(title: prefs.tr("Tuỳ chỉnh", "Configure")) {
                showingAdaptiveSheet = true
            }
        }
        .padding(.horizontal, 14)
        .frame(maxWidth: .infinity, minHeight: 54, alignment: .leading)
    }

    private var groupedSystemStatusRow: some View {
        let isHealthy = (tisStatus.state == .active && !tisStatus.hasAnyInputConflict)
        let statusTint: Color = tisStatusColor
        let statusBadgeText: String = isHealthy
            ? prefs.tr("● Đang hoạt động", "● Active")
            : tisStatus.localizedSummaryTitle(language: prefs.resolvedUILanguage)

        return HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2.5) {
                HStack(spacing: 6) {
                    Text(prefs.tr("Trạng thái bộ gõ", "Input Status"))
                        .font(.system(size: 12.5, weight: .semibold))
                        .foregroundColor(.primary)
                        .lineLimit(1)
                    Text(statusBadgeText)
                        .font(.system(size: 9.5, weight: .semibold))
                        .foregroundColor(isHealthy ? (isDark ? Color(red: 0.20, green: 0.83, blue: 0.60) : Color(red: 0.08, green: 0.50, blue: 0.24)) : statusTint)
                        .lineLimit(1)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 1.5)
                        .background(statusTint.opacity(isDark ? 0.18 : 0.11))
                        .clipShape(Capsule())
                }
                Text(tisStatus.localizedSummarySubtitle(language: prefs.resolvedUILanguage))
                    .font(.system(size: 11))
                    .foregroundColor(tisStatus.hasAnyInputConflict ? .orange : .secondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.88)
            }
            Spacer(minLength: 6)
            compactActionButton(title: prefs.tr("Hệ thống ↗", "System ↗")) {
                openSystemKeyboardSettings()
            }
        }
        .padding(.horizontal, 14)
        .frame(maxWidth: .infinity, minHeight: 54, alignment: .leading)
    }

    private var groupedLaunchAtLoginRow: some View {
        let isAuto = prefs.launchAtLogin
        return HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                Text(prefs.tr("Khởi động cùng macOS", "Launch at Login"))
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundColor(.primary)
                    .lineLimit(1)
                Text(isAuto
                    ? prefs.tr("Tự động sẵn sàng khi đăng nhập", "Ready automatically at login")
                    : prefs.tr("Đang tắt • Bật để khởi chạy tự động", "Off • Enable to start automatically"))
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.88)
            }
            Spacer(minLength: 6)
            Toggle("", isOn: $prefs.launchAtLogin)
                .labelsHidden()
                .toggleStyle(.switch)
                .controlSize(.small)
                .tint(brandAccent)
        }
        .padding(.horizontal, 14)
        .frame(maxWidth: .infinity, minHeight: 54, alignment: .leading)
    }

    private var tisStatusColor: Color {
        if tisStatus.hasAnyInputConflict {
            return .orange
        }
        switch tisStatus.state {
        case .active:
            return .green
        case .enabledAppleVietnameseActive:
            return .orange
        case .enabledNotSelected:
            return .blue
        case .registeredNotEnabled, .notRegistered:
            return .red
        }
    }

    private var quickTestBar: some View {
        HStack(spacing: 8) {
            Text(prefs.tr("✦ Thử gõ:", "✦ Test:"))
                .font(.system(size: 11.5, weight: .bold))
                .foregroundColor(brandAccent)
                .fixedSize(horizontal: true, vertical: false)
            TextField(quickTestPlaceholderText, text: $quickTestText)
                .textFieldStyle(.plain)
                .font(.system(size: 12))
                .frame(maxWidth: .infinity)
            if !quickTestText.isEmpty {
                Button {
                    quickTestText = ""
                } label: {
                    Image(systemName: "xmark")
                        .font(.system(size: 10.5, weight: .semibold))
                        .foregroundColor(.secondary)
                        .frame(width: 22, height: 22)
                }
                .buttonStyle(.plain)
                .help(prefs.tr("Xoá nội dung thử", "Clear test text"))
            }
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 8)
        .frame(maxWidth: .infinity, minHeight: 40, alignment: .leading)
        .background(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .fill(cardSurfaceColor)
        )
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(cardBorderColor, lineWidth: 1.0)
        )
    }

    private func chipToggleButton(
        label: String,
        isOn: Bool,
        helpText: String? = nil,
        action: @escaping () -> Void
    ) -> some View {
        Button(action: action) {
            HStack(spacing: 3.5) {
                if isOn {
                    Image(systemName: "checkmark")
                        .font(.system(size: 9, weight: .bold))
                }
                Text(label)
                    .font(.system(size: 10.5, weight: .semibold))
                    .lineLimit(1)
                    .minimumScaleFactor(0.85)
            }
            .fixedSize(horizontal: true, vertical: false)
            .padding(.horizontal, 8)
            .padding(.vertical, 4)
            .background(
                RoundedRectangle(cornerRadius: 6, style: .continuous)
                    .fill(isOn ? brandAccent.opacity(isDark ? 0.24 : 0.12) : (isDark ? Color.white.opacity(0.06) : Color.black.opacity(0.035)))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 6, style: .continuous)
                    .strokeBorder(isOn ? brandAccent.opacity(0.55) : cardBorderColor, lineWidth: 0.85)
            )
            .foregroundColor(isOn ? brandAccent : .secondary)
        }
        .buttonStyle(.plain)
        .help(helpText ?? "")
    }

    private var aboutLanguagePillText: String {
        return prefs.tr("8 ngôn ngữ • Đổi nhanh", "8 Languages • Quick Switch")
    }

    // MARK: - Tab 2: Thông tin (Chuẩn Global Keyboard SenBoard)
    private var aboutTabView: some View {
        VStack(spacing: 12) {
            // Hàng 1: Thẻ Sứ mệnh SenBoard Global Keyboard
            VStack(alignment: .leading, spacing: 8) {
                HStack(spacing: 6) {
                    Label("SENBOARD GLOBAL KEYBOARD", systemImage: "sparkles")
                        .font(.system(size: 10.5, weight: .bold))
                        .foregroundColor(brandAccent)
                    Spacer()
                    Text(prefs.tr(
                        "SenBoard • Pure Swift 6 • 100% Offline",
                        "SenBoard • Pure Swift 6 • 100% Offline"
                    ))
                        .font(.system(size: 10, weight: .semibold))
                        .foregroundColor(.secondary)
                }

                Text(prefs.tr(
                    "\"Hãy để việc gõ là gõ — dù bạn gõ ngôn ngữ nào, nhanh hay chậm, SenBoard luôn theo kịp tự nhiên.\"",
                    "\"Just type naturally — in any language, fast or slow, SenBoard keeps up effortlessly.\""
                ))
                    .font(.system(size: 12.5, weight: .medium))
                    .foregroundColor(.primary)
                    .lineSpacing(2)
                    .fixedSize(horizontal: false, vertical: true)

                HStack(spacing: 8) {
                    aboutFeaturePill(icon: "bolt.fill", text: prefs.tr("Phản hồi tức thì (< 1ms)", "Instant response (< 1ms)"), color: brandAccent)
                    aboutFeaturePill(icon: "globe", text: aboutLanguagePillText, color: brandAccent)
                    aboutFeaturePill(icon: "lock.shield.fill", text: prefs.tr("Không quyền Trợ năng", "No Accessibility needed"), color: .green)
                }
            }
            .padding(12)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(cardSurfaceColor)
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder(cardBorderColor, lineWidth: 0.9)
            )

            // Hàng 2: 2 thẻ Thông tin kỹ thuật & Nền tảng (Cân đối)
            HStack(spacing: 12) {
                // Thẻ Trái: Quyền riêng tư & An toàn
                VStack(alignment: .leading, spacing: 8) {
                    HStack(spacing: 8) {
                        ZStack {
                            RoundedRectangle(cornerRadius: 7, style: .continuous)
                                .fill(Color.green.opacity(0.14))
                                .frame(width: 28, height: 28)
                            Image(systemName: "lock.shield.fill")
                                .font(.system(size: 13.5, weight: .semibold))
                                .foregroundColor(.green)
                        }

                        VStack(alignment: .leading, spacing: 1.5) {
                            HStack(spacing: 5) {
                                Text(prefs.tr("Quyền riêng tư & An toàn", "Privacy & Security"))
                                    .font(.system(size: 12.5, weight: .bold))
                                Text("100% OFFLINE")
                                    .font(.system(size: 8.5, weight: .bold))
                                    .padding(.horizontal, 5)
                                    .padding(.vertical, 1.5)
                                    .background(Color.green.opacity(0.14))
                                    .foregroundColor(.green)
                                    .clipShape(Capsule())
                            }
                            Text(prefs.tr("Không thu thập dữ liệu gõ phím", "Zero keystroke telemetry"))
                                .font(.system(size: 10.5))
                                .foregroundColor(.secondary)
                        }

                        Spacer(minLength: 0)
                    }

                    Text(prefs.tr(
                        "Xử lý toàn bộ phím gõ cục bộ trên thiết bị, không cần quyền Trợ năng và tự động bỏ qua ô mật khẩu.",
                        "All keystrokes are processed locally on-device with zero telemetry, no Accessibility permissions, and automatic password-field bypass."
                    ))
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                        .lineLimit(3)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .padding(12)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                .background(cardSurfaceColor)
                .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .strokeBorder(Color.green.opacity(isDark ? 0.35 : 0.22), lineWidth: 0.9)
                )

                aboutRightCard
            }
            .frame(minHeight: 136, maxHeight: 152)

            // Hàng 3: Thanh Hỗ trợ & Liên kết
            HStack(spacing: 12) {
                Button {
                    showingFeedbackSheet = true
                } label: {
                    HStack(spacing: 6) {
                        Image(systemName: "bubble.left.and.text.bubble.right.fill")
                            .foregroundColor(brandAccent)
                        Text(prefs.tr("Gửi Góp ý & Báo lỗi", "Feedback & Bug Report"))
                            .fontWeight(.semibold)
                            .lineLimit(1)
                    }
                    .font(.system(size: 11.5))
                    .padding(.horizontal, 11)
                    .padding(.vertical, 6)
                    .background(brandAccent.opacity(isDark ? 0.20 : 0.10))
                    .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
                }
                .buttonStyle(.plain)
                .fixedSize()

                Spacer(minLength: 10)

                aboutExternalLinks
            }
            .padding(.horizontal, 14)
            .padding(.vertical, 10)
            .frame(maxWidth: .infinity)
            .background(cardSurfaceColor)
            .clipShape(RoundedRectangle(cornerRadius: 11, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 11, style: .continuous)
                    .strokeBorder(cardBorderColor, lineWidth: 0.9)
            )

            Spacer(minLength: 0)
        }
        .padding(.horizontal, 20)
        .padding(.top, 14)
        .padding(.bottom, 12)
    }

    @ViewBuilder
    private var aboutRightCard: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 8) {
                ZStack {
                    RoundedRectangle(cornerRadius: 7, style: .continuous)
                        .fill(brandAccent.opacity(0.14))
                        .frame(width: 28, height: 28)
                    Image(systemName: "macbook.and.iphone")
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundColor(brandAccent)
                }

                VStack(alignment: .leading, spacing: 1.5) {
                    HStack(spacing: 5) {
                        Text(prefs.tr("Đa nền tảng", "Cross-Platform"))
                            .font(.system(size: 12.5, weight: .bold))
                        Text("SENBOARD")
                            .font(.system(size: 8.5, weight: .bold))
                            .padding(.horizontal, 5)
                            .padding(.vertical, 1.5)
                            .background(brandAccent.opacity(0.14))
                            .foregroundColor(brandAccent)
                            .clipShape(Capsule())
                    }
                    Text("iOS • Android • macOS • Windows • Linux")
                        .font(.system(size: 10.5))
                        .foregroundColor(.secondary)
                }

                Spacer(minLength: 0)
            }

            Text(prefs.tr(
                "Trải nghiệm gõ đa ngôn ngữ đồng nhất trên mọi thiết bị với lõi SenBoard thuần bản địa và đồng bộ sao lưu ngoại tuyến.",
                "Consistent multilingual typing across all your devices with the native SenBoard engine and offline backup sync."
            ))
                .font(.system(size: 11))
                .foregroundColor(.secondary)
                .lineLimit(3)
                .fixedSize(horizontal: false, vertical: true)
        }
        .padding(12)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(cardSurfaceColor)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .strokeBorder(brandAccent.opacity(isDark ? 0.35 : 0.22), lineWidth: 0.9)
        )
    }

    @ViewBuilder
    private var aboutExternalLinks: some View {
        HStack(spacing: 10) {
            if let siteURL = URL(string: "https://senboard.app") {
                Link("senboard.app ↗", destination: siteURL)
                    .font(.system(size: 11.5, weight: .semibold))
                    .foregroundColor(brandAccent)
            }
            Text("•").foregroundColor(.secondary)
            if let supportURL = URL(string: "https://senboard.app/support") {
                Link(prefs.tr("Hỗ trợ ↗", "Support ↗"), destination: supportURL)
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundColor(.primary)
            }
            Text("•").foregroundColor(.secondary)
            if let privacyURL = URL(string: "https://senboard.app/privacy") {
                Link(prefs.tr("Quyền riêng tư ↗", "Privacy ↗"), destination: privacyURL)
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundColor(.secondary)
            }
        }
    }

    @ViewBuilder
    private var headerUpdatePill: some View {
        switch updater.status {
        case .idle:
            Button {
                showingUpdateSheet = true
                Task { await updater.checkForUpdates(userInitiated: true) }
            } label: {
                HStack(spacing: 3.5) {
                    Image(systemName: "arrow.triangle.2.circlepath")
                        .font(.system(size: 9, weight: .semibold))
                    Text(prefs.tr("Kiểm tra cập nhật", "Check Updates"))
                        .font(.system(size: 10, weight: .medium))
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 1.5)
                .background(isDark ? Color.white.opacity(0.08) : Color.secondary.opacity(0.10))
                .foregroundColor(.secondary)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .help(prefs.tr(
                "Kiểm tra bản cập nhật SenBoard mới nhất (xác thực SHA-256)",
                "Check for the latest SenBoard update (SHA-256 verified)"
            ))

        case .checking:
            Button {
                showingUpdateSheet = true
            } label: {
                HStack(spacing: 4) {
                    Image(systemName: "hourglass")
                        .font(.system(size: 9, weight: .semibold))
                    Text(prefs.tr("Đang kiểm tra...", "Checking..."))
                        .font(.system(size: 10, weight: .medium))
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 1.5)
                .background(isDark ? Color.white.opacity(0.08) : Color.secondary.opacity(0.10))
                .foregroundColor(.secondary)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)

        case .upToDate:
            Button {
                showingUpdateSheet = true
            } label: {
                HStack(spacing: 3.5) {
                    Image(systemName: "checkmark.circle.fill")
                        .font(.system(size: 9.5, weight: .semibold))
                    Text(prefs.tr("Bản mới nhất", "Up to date"))
                        .font(.system(size: 10, weight: .semibold))
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 1.5)
                .background(Color.green.opacity(isDark ? 0.20 : 0.12))
                .foregroundColor(.green)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .help(prefs.tr("Đang dùng bản mới nhất • Bấm để kiểm tra lại", "You're up to date • Click to recheck"))

        case .updateAvailable(let manifest):
            Button {
                showingUpdateSheet = true
            } label: {
                HStack(spacing: 4) {
                    Image(systemName: "arrow.down.circle.fill")
                        .font(.system(size: 9.5, weight: .bold))
                    Text(prefs.fmt("Cập nhật v%@", "Update v%@", manifest.version))
                        .font(.system(size: 10, weight: .bold))
                }
                .padding(.horizontal, 8)
                .padding(.vertical, 2)
                .background(Color.green)
                .foregroundColor(.white)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .help(prefs.fmt(
                "Tải bản cập nhật SenBoard v%@, xác thực SHA-256 và cài đặt",
                "Download SenBoard v%@, verify SHA-256 and install",
                manifest.version
            ))

        case .downloading(let progress):
            Button {
                showingUpdateSheet = true
            } label: {
                HStack(spacing: 4) {
                    Image(systemName: "arrow.down.circle")
                        .font(.system(size: 9.5, weight: .semibold))
                    Text(prefs.fmt("Đang tải %d%%...", "Downloading %d%%...", Int(progress * 100)))
                        .font(.system(size: 10, weight: .semibold, design: .monospaced))
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 1.5)
                .background(brandAccent.opacity(0.16))
                .foregroundColor(brandAccent)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)

        case .installing:
            Button {
                showingUpdateSheet = true
            } label: {
                HStack(spacing: 4) {
                    Image(systemName: "gearshape.2.fill")
                        .font(.system(size: 9.5, weight: .semibold))
                    Text(prefs.tr("Đang cài đặt...", "Installing..."))
                        .font(.system(size: 10, weight: .semibold))
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 1.5)
                .background(brandAccent.opacity(0.16))
                .foregroundColor(brandAccent)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)

        case .error(let message):
            Button {
                showingUpdateSheet = true
                Task { await updater.checkForUpdates(userInitiated: true) }
            } label: {
                HStack(spacing: 3.5) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 9, weight: .semibold))
                    Text(prefs.tr("Thử lại cập nhật", "Retry Update"))
                        .font(.system(size: 10, weight: .semibold))
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 1.5)
                .background(Color.orange.opacity(isDark ? 0.22 : 0.14))
                .foregroundColor(.orange)
                .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .help(message)
        }
    }

    private func aboutFeaturePill(icon: String, text: String, color: Color) -> some View {
        HStack(spacing: 4.5) {
            Image(systemName: icon)
                .font(.system(size: 9.5, weight: .bold))
                .foregroundColor(color)
            Text(text)
                .font(.system(size: 10.5, weight: .medium))
                .foregroundColor(.secondary)
                .lineLimit(1)
                .minimumScaleFactor(0.88)
        }
        .padding(.horizontal, 9)
        .padding(.vertical, 4)
        .background(isDark ? Color.white.opacity(0.08) : Color.secondary.opacity(0.08))
        .clipShape(Capsule())
    }

    // MARK: - Actions
    private func openSystemKeyboardSettings() {
        if let url = URL(string: "x-apple.systempreferences:com.apple.Keyboard-Settings.extension") {
            NSWorkspace.shared.open(url)
        }
    }
}

private struct RunningAppItem: Identifiable {
    let id: String
    let name: String
    let icon: NSImage?
    let category: AppCategory
}

private struct AdaptiveCompatibilitySheet: View {
    @ObservedObject var prefs: Preferences
    @Environment(\.dismiss) private var dismiss
    @State private var runningApps: [RunningAppItem] = []
    @State private var sandboxRepairMessage: String? = nil
    @State private var isRepairingSandboxCache: Bool = false

    var body: some View {
        VStack(spacing: 0) {
            HStack {
                VStack(alignment: .leading, spacing: 2) {
                    Text(prefs.tr("Tương thích Ứng dụng", "App Compatibility"))
                        .font(.system(size: 14, weight: .bold))
                    Text(prefs.tr(
                        "Mặc định dùng Direct cho app native và Native Marked Text (ổn định nhất đã kiểm thử) cho Chromium/Electron",
                        "Defaults to Direct for native apps and tested Native Marked Text for Chromium/Electron"
                    ))
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                }
                Spacer()
                Button(prefs.tr("Đóng", "Close")) {
                    dismiss()
                }
                .keyboardShortcut(.cancelAction)
            }
            .padding(.horizontal, 16)
            .padding(.vertical, 12)

            Divider()

            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    Text(prefs.tr("Chế độ toàn cục:", "Global Mode:"))
                        .font(.system(size: 11.5, weight: .semibold))
                    Picker("", selection: $prefs.presentationModePreference) {
                        Text(prefs.tr("Mặc định (Tự động theo ứng dụng)", "Automatic (Per-app smart default)")).tag(PresentationModePreference.automatic)
                        Text(prefs.tr("Ưu tiên Direct (Thử nghiệm trên Web)", "Prefer Direct (Experimental on Web)")).tag(PresentationModePreference.directReplacement)
                        Text("Native Marked Text").tag(PresentationModePreference.markedText)
                    }
                    .labelsHidden()
                    .frame(width: 265)

                    Spacer()

                    if !prefs.appModeOverrides.isEmpty ||
                        !ClientAdapter.forcedMarkedTextBundles().isEmpty ||
                        prefs.presentationModePreference != .automatic ||
                        prefs.experimentalVerifiedExplicitRange {
                        Button(prefs.tr("Khôi phục mặc định", "Restore Defaults")) {
                            prefs.presentationModePreference = .automatic
                            prefs.experimentalVerifiedExplicitRange = false
                            prefs.appModeOverrides.removeAll()
                            ClientAdapter.resetDynamicMarkedText()
                            reloadRunningApps()
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.mini)
                    }
                }
                .padding(.horizontal, 16)
                .padding(.top, 10)

                ScrollView {
                    LazyVStack(spacing: 6) {
                        ForEach(runningApps) { app in
                            runningAppRow(app)
                        }
                    }
                    .padding(.horizontal, 16)
                    .padding(.bottom, 10)
                }

                Divider()

                HStack(spacing: 8) {
                    Button {
                        guard !isRepairingSandboxCache else { return }
                        isRepairingSandboxCache = true
                        sandboxRepairMessage = nil
                        let isRegistered = InputSourceDoctor.inspect().isRegistered
                        DispatchQueue.global(qos: .userInitiated).async {
                            let report = InputSourceDoctor.repairStaleSandboxCaches(
                                requireRegistered: false
                            )
                            DispatchQueue.main.async {
                                isRepairingSandboxCache = false
                                if !isRegistered {
                                    sandboxRepairMessage = prefs.tr(
                                        "VieLotusIM chưa được đăng ký trong hệ thống TIS.",
                                        "VieLotusIM is not yet registered with macOS TIS."
                                    )
                                } else if report.removedFiles > 0 {
                                    let skippedNote = report.skippedRunningApps.isEmpty
                                        ? ""
                                        : prefs.fmt(
                                            " (bỏ qua đang mở: %@)",
                                            " (skipped running: %@)",
                                            report.skippedRunningApps.prefix(3).joined(separator: ", ")
                                        )
                                    sandboxRepairMessage = prefs.fmt(
                                        "Đã làm mới %d cache app Sandbox%@.",
                                        "Refreshed %d sandbox app cache(s)%@.",
                                        report.removedFiles,
                                        skippedNote
                                    )
                                } else if !report.skippedRunningApps.isEmpty {
                                    sandboxRepairMessage = prefs.fmt(
                                        "Hãy đóng %@ rồi bấm lại để làm mới cache.",
                                        "Quit %@ and retry to refresh its input cache.",
                                        report.skippedRunningApps.prefix(3).joined(separator: ", ")
                                    )
                                } else {
                                    sandboxRepairMessage = prefs.tr(
                                        "Tất cả app Sandbox (Slack, WhatsApp...) đã đồng bộ.",
                                        "All sandboxed apps (Slack, WhatsApp, etc.) are up to date."
                                    )
                                }
                            }
                        }
                    } label: {
                        Label(
                            prefs.tr("Làm mới cache app Sandbox", "Refresh Sandbox App Cache"),
                            systemImage: "arrow.clockwise.circle"
                        )
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.mini)
                    .disabled(isRepairingSandboxCache)
                    .help(prefs.tr(
                        "Xóa cache IntlDataCache cũ trong app Sandbox (Slack, WhatsApp...) khi không hiện Sen Việt hoặc bị thoát khi đổi bộ gõ",
                        "Clears stale IntlDataCache files inside sandboxed apps (Slack, WhatsApp, etc.) that fail to recognize VieLotusIM"
                    ))

                    if let msg = sandboxRepairMessage {
                        Text(msg)
                            .font(.system(size: 10.5))
                            .foregroundColor(.secondary)
                            .lineLimit(2)
                    }
                    Spacer()
                }
                .padding(.horizontal, 16)
                .padding(.vertical, 8)
            }
        }
        .frame(width: 640, height: 432)
        .tint(Color(red: 0.043, green: 0.302, blue: 0.263))
        .onAppear {
            reloadRunningApps()
        }
    }

    private func runningAppRow(_ app: RunningAppItem) -> some View {
        let resolution = ClientAdapter.resolvePresentationModeWithSource(
            for: app.category,
            bundleIdentifier: app.id,
            terminalDirectEnabled: prefs.terminalDirectMode,
            passthroughRemoteApps: prefs.passthroughRemoteApps,
            preference: prefs.presentationModePreference,
            appOverrides: prefs.appModeOverrides
        )
        let badge = badgeInfo(mode: resolution.mode, source: resolution.source, category: app.category)
        let currentOverride = prefs.appModeOverrides[app.id] ?? .automatic

        return HStack(spacing: 10) {
            if let icon = app.icon {
                Image(nsImage: icon)
                    .resizable()
                    .frame(width: 24, height: 24)
            } else {
                Image(systemName: "app.fill")
                    .frame(width: 24, height: 24)
            }

            VStack(alignment: .leading, spacing: 1) {
                HStack(spacing: 6) {
                    Text(app.name)
                        .font(.system(size: 12, weight: .semibold))
                        .lineLimit(1)
                    Text(badge.label)
                        .font(.system(size: 9.5, weight: .semibold))
                        .padding(.horizontal, 6)
                        .padding(.vertical, 1.5)
                        .background(badge.color.opacity(0.14))
                        .foregroundColor(badge.color)
                        .clipShape(Capsule())
                }
                Text(app.id)
                    .font(.system(size: 9.5, design: .monospaced))
                    .foregroundColor(.secondary)
                    .lineLimit(1)
            }

            Spacer()

            Picker("", selection: Binding(
                get: { currentOverride },
                set: { newValue in
                    if newValue == .automatic {
                        prefs.appModeOverrides.removeValue(forKey: app.id)
                    } else {
                        prefs.appModeOverrides[app.id] = newValue
                    }
                    ClientAdapter.clearForcedMarkedText(for: app.id)
                }
            )) {
                Text(prefs.tr("Mặc định", "Automatic")).tag(PresentationModePreference.automatic)
                Text(app.category == .chromium
                     ? prefs.tr("Direct (Thử nghiệm)", "Direct (Experimental)")
                     : prefs.tr("Direct (Không gạch)", "Direct (No underline)")).tag(PresentationModePreference.directReplacement)
                Text("Native Marked Text").tag(PresentationModePreference.markedText)
                Text("Passthrough").tag(PresentationModePreference.passthrough)
            }
            .labelsHidden()
            .controlSize(.small)
            .frame(width: 155)
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 6)
        .background(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .fill(Color(nsColor: .controlBackgroundColor))
        )
        .overlay(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .strokeBorder(Color.primary.opacity(0.07), lineWidth: 0.8)
        )
    }

    private func badgeInfo(mode: VieLotusCore.PresentationMode, source: PresentationModeSource, category: AppCategory) -> (label: String, color: Color) {
        switch source {
        case .dynamicFallback:
            return ("Auto-Fallback • Marked Text", .orange)
        case .appOverride:
            switch mode {
            case .directReplacement:
                if category == .chromium {
                    return (prefs.tr("Ghim • Direct (Thử nghiệm)", "Pinned • Direct (Experimental)"), .orange)
                }
                return (prefs.tr("Ghim • Không gạch chân", "Pinned • No underline"), .green)
            case .markedText: return (prefs.tr("Ghim • Native Marked Text", "Pinned • Native Marked Text"), .blue)
            case .terminalDirect: return (prefs.tr("Ghim • Terminal Direct", "Pinned • Terminal Direct"), .teal)
            case .passthrough: return (prefs.tr("Ghim • Tắt bộ gõ", "Pinned • Bypass IME"), .secondary)
            }
        default:
            switch mode {
            case .directReplacement:
                if category == .chromium {
                    return (prefs.tr("Direct • Thử nghiệm", "Direct • Experimental"), .orange)
                }
                return (prefs.tr("Direct • Không gạch chân", "Direct • No underline"), .green)
            case .markedText:
                if category == .chromium {
                    return (prefs.tr("Native Marked Text • Mặc định", "Native Marked Text • Default"), .indigo)
                }
                return (prefs.tr("Native Marked Text • Ổn định", "Native Marked Text • Stable"), .blue)
            case .terminalDirect:
                return ("Terminal Direct", .teal)
            case .passthrough:
                return ("Passthrough", .secondary)
            }
        }
    }

    private func reloadRunningApps() {
        var seen = Set<String>()
        var items: [RunningAppItem] = []
        for app in NSWorkspace.shared.runningApplications where app.activationPolicy == .regular {
            guard let rawID = app.bundleIdentifier?.trimmingCharacters(in: .whitespacesAndNewlines),
                  !rawID.isEmpty,
                  !rawID.lowercased().hasPrefix("org.vielotus.inputmethod") else { continue }
            let id = rawID.lowercased()
            guard seen.insert(id).inserted else { continue }
            let name = app.localizedName ?? rawID
            items.append(RunningAppItem(
                id: id,
                name: name,
                icon: app.icon,
                category: ClientAdapter.classify(bundleIdentifier: id)
            ))
        }
        items.sort { $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending }
        runningApps = items
    }
}

private struct MultilingualSettingsSheet: View {
    @ObservedObject var prefs: Preferences
    @Environment(\.dismiss) private var dismiss
    @Environment(\.colorScheme) private var colorScheme

    private var brandAccent: Color {
        colorScheme == .dark
            ? Color(red: 0.463, green: 0.875, blue: 0.722)
            : Color(red: 0.043, green: 0.302, blue: 0.263)
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                ZStack {
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .fill(brandAccent.opacity(0.16))
                        .frame(width: 34, height: 34)
                    Image(systemName: "globe")
                        .font(.system(size: 16, weight: .semibold))
                        .foregroundColor(brandAccent)
                }
                VStack(alignment: .leading, spacing: 2) {
                    Text(prefs.tr("Ngôn ngữ & Phím tắt", "Languages & Switching"))
                        .font(.system(size: 14, weight: .bold))
                    Text(prefs.tr(
                        "Chọn ngôn ngữ xoay vòng và chế độ nhớ riêng theo ứng dụng",
                        "Choose cycling languages and per-app language memory"
                    ))
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                }
                Spacer()
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 14)

            Divider()

            ScrollView {
                VStack(alignment: .leading, spacing: 14) {
                    VStack(alignment: .leading, spacing: 6) {
                        Text(prefs.tr("NGÔN NGỮ ĐÃ THÊM", "ADDED LANGUAGES"))
                            .font(.system(size: 10, weight: .bold))
                            .foregroundColor(.secondary)

                        Text(prefs.tr(
                            "Chỉ các ngôn ngữ được chọn mới hiển thị trên Menu Bar, Cài đặt và Gõ tắt.",
                            "Only added languages appear in the Menu Bar, Settings, and Shortcuts."
                        ))
                            .font(.system(size: 11))
                            .foregroundColor(.secondary)

                        LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 6) {
                            ForEach(DesktopTypingLanguage.availableCases) { lang in
                                let isOn = prefs.enabledDesktopLanguages.contains(lang)
                                let isLastRemaining = isOn && prefs.enabledDesktopLanguages.count <= 1
                                Toggle(isOn: Binding(
                                    get: { isOn },
                                    set: { newValue in
                                        prefs.setLanguageEnabled(lang, enabled: newValue)
                                    }
                                )) {
                                    HStack(spacing: 5) {
                                        Text(lang.flagEmoji)
                                        Text(lang.shortTitle(uiLanguage: prefs.resolvedUILanguage))
                                            .font(.system(size: 12, weight: .medium))
                                            .lineLimit(1)
                                    }
                                }
                                .toggleStyle(.checkbox)
                                .disabled(isLastRemaining)
                            }
                        }
                        .padding(10)
                        .background(RoundedRectangle(cornerRadius: 8).fill(Color(nsColor: .controlBackgroundColor)))
                    }

                    VStack(alignment: .leading, spacing: 6) {
                        Text(prefs.tr("PHÍM TẮT ĐỔI NGÔN NGỮ NHANH", "QUICK SWITCH HOTKEY"))
                            .font(.system(size: 10, weight: .bold))
                            .foregroundColor(.secondary)

                        Text(prefs.tr(
                            "Xoay vòng ngôn ngữ bên trong SenBoard (khác với Fn / 🌐 hoặc ⌃Space để đổi giữa U.S. và SenBoard).",
                            "Cycles languages inside SenBoard (separate from Fn / 🌐 or ⌃Space which switches macOS input sources)."
                        ))
                            .font(.system(size: 11))
                            .foregroundColor(.secondary)

                        Picker("", selection: $prefs.languageSwitchHotkey) {
                            ForEach(LanguageSwitchHotkey.allCases) { key in
                                Text(key.displayTitle(uiLanguage: prefs.resolvedUILanguage)).tag(key)
                            }
                        }
                        .labelsHidden()
                        .pickerStyle(.radioGroup)
                        .padding(10)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .background(RoundedRectangle(cornerRadius: 8).fill(Color(nsColor: .controlBackgroundColor)))

                        if prefs.activeMenuLanguages.count <= 1 && prefs.languageSwitchHotkey != .disabled {
                            Text(prefs.tr(
                                "Đang chọn 1 ngôn ngữ: phím tắt tạm nghỉ để không chặn phím của ứng dụng khác.",
                                "Only 1 language is enabled: the switch hotkey stays inactive so app shortcuts are never blocked."
                            ))
                                .font(.system(size: 11))
                                .foregroundColor(.secondary)
                        }

                        if let conflictName = prefs.languageSwitchHotkey.systemSymbolicHotkeyConflict(
                            uiLanguage: prefs.resolvedUILanguage
                        ) {
                            VStack(alignment: .leading, spacing: 6) {
                                HStack(alignment: .top, spacing: 6) {
                                    Image(systemName: "exclamationmark.triangle.fill")
                                        .font(.system(size: 12))
                                        .foregroundColor(.orange)
                                    Text(prefs.fmt(
                                        "Phím %@ đang bị macOS giữ cho \"%@\", nên bấm sẽ không tới SenBoard.",
                                        "%@ is currently captured by macOS for \"%@\", so SenBoard will not receive it.",
                                        prefs.languageSwitchHotkey.shortBadge,
                                        conflictName
                                    ))
                                    .font(.system(size: 11))
                                    .foregroundColor(.primary)
                                    .fixedSize(horizontal: false, vertical: true)
                                }
                                HStack(spacing: 8) {
                                    Button(prefs.tr("Đổi sang ⌥⇧Space", "Use ⌥⇧Space")) {
                                        prefs.languageSwitchHotkey = .optionShiftSpace
                                    }
                                    .buttonStyle(.borderedProminent)
                                    .tint(brandAccent)
                                    .controlSize(.mini)

                                    Button(prefs.tr("Phím tắt macOS ↗", "macOS Shortcuts ↗")) {
                                        if let url = URL(string: "x-apple.systempreferences:com.apple.Keyboard-Settings.extension") {
                                            NSWorkspace.shared.open(url)
                                        }
                                    }
                                    .buttonStyle(.bordered)
                                    .controlSize(.mini)
                                }
                            }
                            .padding(10)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .background(
                                RoundedRectangle(cornerRadius: 8)
                                    .fill(Color.orange.opacity(colorScheme == .dark ? 0.16 : 0.10))
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 8)
                                    .strokeBorder(Color.orange.opacity(0.35), lineWidth: 0.8)
                            )
                        }
                    }

                    VStack(alignment: .leading, spacing: 6) {
                        Text(prefs.tr("PHÍM TẮT MỞ CÀI ĐẶT", "SETTINGS MENU SHORTCUT"))
                            .font(.system(size: 10, weight: .bold))
                            .foregroundColor(.secondary)

                        Text(prefs.tr(
                            "Mặc định tắt để giữ ⌘, cho cửa sổ Cài đặt của ứng dụng đang dùng.",
                            "Disabled by default so ⌘, stays with the frontmost app's Settings."
                        ))
                            .font(.system(size: 11))
                            .foregroundColor(.secondary)

                        Picker("", selection: $prefs.settingsMenuShortcut) {
                            ForEach(SettingsMenuShortcut.allCases) { shortcut in
                                Text(shortcut.displayTitle(uiLanguage: prefs.resolvedUILanguage)).tag(shortcut)
                            }
                        }
                        .labelsHidden()
                        .pickerStyle(.radioGroup)
                        .padding(10)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .background(RoundedRectangle(cornerRadius: 8).fill(Color(nsColor: .controlBackgroundColor)))
                    }

                    VStack(alignment: .leading, spacing: 6) {
                        Text(prefs.tr("NHỚ NGÔN NGỮ THEO TỪNG ỨNG DỤNG", "PER-APP LANGUAGE MEMORY"))
                            .font(.system(size: 10, weight: .bold))
                            .foregroundColor(.secondary)

                        HStack {
                            Toggle(prefs.tr(
                                "Tự khôi phục ngôn ngữ riêng cho từng App",
                                "Automatically remember last language per app"
                            ), isOn: $prefs.rememberLanguagePerApp)
                            .toggleStyle(.switch)
                            .controlSize(.small)

                            Spacer()

                            Text("\(prefs.appLanguageMap.count) app")
                                .font(.system(size: 11))
                                .foregroundColor(.secondary)

                            Button(prefs.tr("Xoá lịch sử", "Clear")) {
                                prefs.clearAppLanguageHistory()
                            }
                            .buttonStyle(.bordered)
                            .controlSize(.mini)
                            .disabled(prefs.appLanguageMap.isEmpty)
                        }
                        .padding(10)
                        .background(RoundedRectangle(cornerRadius: 8).fill(Color(nsColor: .controlBackgroundColor)))
                    }
                }
                .padding(18)
            }

            Divider()

            HStack {
                Spacer()
                Button(prefs.tr("Đóng", "Done")) {
                    dismiss()
                }
                .buttonStyle(.borderedProminent)
                .tint(brandAccent)
                .controlSize(.small)
                .keyboardShortcut(.defaultAction)
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 12)
        }
        .frame(width: 520, height: 556)
        .tint(brandAccent)
    }
}

// MARK: - Software Update Sheet (Changelog + Progress + SHA-256 Verified 1-Click Install)

private struct UpdateSheetView: View {
    @ObservedObject var prefs: Preferences
    @ObservedObject var updater: UpdateManager
    @Environment(\.colorScheme) private var colorScheme
    let onClose: () -> Void

    private var isDark: Bool { colorScheme == .dark }

    private var brandAccent: Color {
        isDark
            ? Color(red: 0.463, green: 0.875, blue: 0.722)
            : Color(red: 0.043, green: 0.302, blue: 0.263)
    }

    private var isDownloading: Bool {
        if case .downloading = updater.status { return true }
        return false
    }

    private var isInstalling: Bool {
        if case .installing = updater.status { return true }
        return false
    }

    private var activeManifest: ReleaseManifest? {
        if case .updateAvailable(let m) = updater.status { return m }
        return updater.lastManifest
    }

    private var releaseNotesText: String {
        if let raw = activeManifest?.releaseNotes?.trimmingCharacters(in: .whitespacesAndNewlines),
           !raw.isEmpty {
            return raw
        }
        switch updater.status {
        case .checking:
            return prefs.tr(
                "Đang tải thông tin bản phát hành mới nhất từ senboard.app...",
                "Fetching latest release information from senboard.app..."
            )
        case .upToDate:
            return prefs.fmt(
                "Bạn đang sử dụng phiên bản mới nhất của SenBoard (v%@).\n\nBấm \"Kiểm tra lại\" bất cứ lúc nào để kiểm tra bản phát hành mới.",
                "You are running the latest version of SenBoard (v%@).\n\nClick \"Check Again\" anytime to check for new releases.",
                updater.currentVersion
            )
        case .error(let msg):
            return msg
        default:
            return prefs.tr(
                "Cải thiện hiệu năng, độ ổn định và tương thích của SenBoard trên macOS.",
                "Performance, stability, and compatibility improvements for SenBoard on macOS."
            )
        }
    }

    private var byteProgressLine: String {
        let dlMB = Double(updater.downloadedBytes) / (1024.0 * 1024.0)
        if updater.totalBytes > 0 {
            let totMB = Double(updater.totalBytes) / (1024.0 * 1024.0)
            let pct = Int((Double(updater.downloadedBytes) / Double(updater.totalBytes)) * 100.0)
            return String(format: "%.1f / %.1f MB (%d%%)", dlMB, totMB, min(100, max(0, pct)))
        }
        return String(format: "%.1f MB", dlMB)
    }

    var body: some View {
        VStack(spacing: 0) {
            // Header
            HStack(spacing: 12) {
                Image(nsImage: NSApp.applicationIconImage)
                    .resizable()
                    .interpolation(.high)
                    .frame(width: 40, height: 40)

                VStack(alignment: .leading, spacing: 3) {
                    HStack(spacing: 8) {
                        Text(prefs.tr("Cập nhật SenBoard", "SenBoard Update"))
                            .font(.system(size: 15, weight: .bold))
                        HStack(spacing: 3.5) {
                            Image(systemName: "checkmark.shield.fill")
                                .font(.system(size: 9.5, weight: .semibold))
                            Text("SHA-256 Verified")
                                .font(.system(size: 10, weight: .semibold))
                        }
                        .padding(.horizontal, 7)
                        .padding(.vertical, 2)
                        .background(Color.green.opacity(isDark ? 0.22 : 0.12))
                        .foregroundColor(.green)
                        .clipShape(Capsule())
                    }

                    statusSubtitleView
                }

                Spacer(minLength: 0)
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 16)

            Divider()

            // Release Notes + Progress
            VStack(alignment: .leading, spacing: 10) {
                Text(prefs.tr("GHI CHÚ PHÁT HÀNH", "RELEASE NOTES"))
                    .font(.system(size: 10, weight: .bold))
                    .tracking(0.5)
                    .foregroundColor(.secondary)

                ScrollView {
                    Text(releaseNotesText)
                        .font(.system(size: 12))
                        .foregroundColor(.primary)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .textSelection(.enabled)
                        .padding(12)
                }
                .frame(height: 186)
                .background(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .fill(Color(nsColor: .controlBackgroundColor))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .strokeBorder(Color.primary.opacity(isDark ? 0.12 : 0.08), lineWidth: 1)
                )

                progressStripView
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 14)

            Divider()

            // Footer actions
            HStack(spacing: 10) {
                Button {
                    updater.openReleaseDownloadPage()
                } label: {
                    Text(prefs.tr("Trang phát hành ↗", "Release Page ↗"))
                        .font(.system(size: 12, weight: .medium))
                }
                .buttonStyle(.link)

                Spacer()

                if isDownloading {
                    Button(prefs.tr("Huỷ", "Cancel")) {
                        updater.cancelDownload()
                    }
                    .controlSize(.regular)
                } else {
                    Button(prefs.tr("Để sau", "Later")) {
                        onClose()
                    }
                    .controlSize(.regular)
                    .keyboardShortcut(.cancelAction)
                }

                primaryActionButton
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
        }
        .frame(width: 520, height: 416)
        .tint(brandAccent)
    }

    @ViewBuilder
    private var statusSubtitleView: some View {
        switch updater.status {
        case .updateAvailable(let manifest):
            Text("v\(updater.currentVersion) → v\(manifest.version) • Universal .pkg")
                .font(.system(size: 11.5, weight: .semibold))
                .foregroundColor(.green)
        case .downloading:
            Text("v\(updater.currentVersion) → v\(activeManifest?.version ?? "") • \(byteProgressLine)")
                .font(.system(size: 11.5, weight: .medium, design: .monospaced))
                .foregroundColor(brandAccent)
        case .installing:
            Text(prefs.tr("Đang chạy trình cài đặt đã xác thực...", "Running verified macOS installer..."))
                .font(.system(size: 11.5, weight: .semibold))
                .foregroundColor(.green)
        case .upToDate(let ver):
            Text(prefs.fmt("Bạn đang dùng bản mới nhất (v%@)", "You are up to date (v%@)", ver))
                .font(.system(size: 11.5, weight: .medium))
                .foregroundColor(.green)
        case .checking:
            Text(prefs.tr("Đang kiểm tra bản cập nhật...", "Checking for updates..."))
                .font(.system(size: 11.5))
                .foregroundColor(.secondary)
        case .error(let msg):
            Text(msg)
                .font(.system(size: 11.5, weight: .medium))
                .foregroundColor(.orange)
                .lineLimit(1)
        case .idle:
            Text("SenBoard v\(updater.currentVersion)")
                .font(.system(size: 11.5))
                .foregroundColor(.secondary)
        }
    }

    @ViewBuilder
    private var progressStripView: some View {
        switch updater.status {
        case .downloading(let progress):
            VStack(alignment: .leading, spacing: 5) {
                ProgressView(value: progress, total: 1.0)
                    .progressViewStyle(.linear)
                HStack {
                    Text(prefs.tr("Đang tải bản cài đặt qua HTTPS...", "Downloading installer over HTTPS..."))
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                    Spacer()
                    Text(byteProgressLine)
                        .font(.system(size: 11, weight: .medium, design: .monospaced))
                        .foregroundColor(.secondary)
                }
            }
        case .installing:
            HStack(spacing: 8) {
                ProgressView()
                    .controlSize(.small)
                Text(prefs.tr(
                    "Đã xác thực SHA-256. Vui lòng xác nhận mật khẩu quản trị nếu hệ thống yêu cầu.",
                    "SHA-256 verified. Please authorize administrator prompt if asked."
                ))
                .font(.system(size: 11))
                .foregroundColor(.secondary)
            }
        case .checking:
            HStack(spacing: 8) {
                ProgressView()
                    .controlSize(.small)
                Text(prefs.tr("Đang kiểm tra phiên bản mới từ senboard.app...", "Checking senboard.app for updates..."))
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
            }
        default:
            Text(prefs.tr(
                "Gói .pkg được tải qua HTTPS từ máy chủ chính thức và đối chiếu SHA-256 trước khi cài đặt.",
                "The .pkg installer is downloaded over HTTPS and SHA-256 verified before installation."
            ))
            .font(.system(size: 11))
            .foregroundColor(.secondary)
        }
    }

    @ViewBuilder
    private var primaryActionButton: some View {
        switch updater.status {
        case .updateAvailable:
            Button(prefs.tr("Cập nhật ngay", "Update Now")) {
                updater.startDownloadAndInstall()
            }
            .buttonStyle(.borderedProminent)
            .tint(brandAccent)
            .controlSize(.regular)
            .keyboardShortcut(.defaultAction)

        case .checking, .downloading, .installing:
            Button(isInstalling
                   ? prefs.tr("Đang cài đặt...", "Installing...")
                   : (isDownloading
                      ? prefs.tr("Đang tải...", "Downloading...")
                      : prefs.tr("Đang kiểm tra...", "Checking..."))) {}
                .buttonStyle(.borderedProminent)
                .disabled(true)
                .controlSize(.regular)

        case .idle, .upToDate, .error:
            Button(prefs.tr("Kiểm tra lại", "Check Again")) {
                Task { await updater.checkForUpdates(userInitiated: true) }
            }
            .buttonStyle(.borderedProminent)
            .tint(brandAccent)
            .controlSize(.regular)
            .keyboardShortcut(.defaultAction)
        }
    }
}
