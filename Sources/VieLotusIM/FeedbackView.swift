// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import AppKit
import Foundation
import SwiftUI
import VieLotusCore
import VieLotusTrace

enum VieLotusFeedbackKind: String, CaseIterable, Identifiable {
    case wordBug = "word_bug"
    case appCompat = "app_compat"
    case featureRequest = "feature_request"
    case general = "general_feedback"

    var id: String { rawValue }

    var iconName: String {
        switch self {
        case .wordBug:
            return "character.cursor.ibeam"
        case .appCompat:
            return "macwindow.badge.plus"
        case .featureRequest:
            return "sparkles"
        case .general:
            return "bubble.left.and.text.bubble.right"
        }
    }

    var title: String {
        switch self {
        case .wordBug:
            return L10n.tr("Lỗi gõ từ / Đa ngôn ngữ", "Typing / Language Bug")
        case .appCompat:
            return L10n.tr("Tương thích App / Web", "App / Web Compatibility")
        case .featureRequest:
            return L10n.tr("Đề xuất tính năng", "Feature Request")
        case .general:
            return L10n.tr("Góp ý chung", "General Feedback")
        }
    }

    func localizedTitle(_ language: ResolvedUILanguage) -> String {
        switch self {
        case .wordBug:
            return L10n.tr("Lỗi gõ từ / Đa ngôn ngữ", "Typing / Language Bug", language: language)
        case .appCompat:
            return L10n.tr("Tương thích App / Web", "App / Web Compatibility", language: language)
        case .featureRequest:
            return L10n.tr("Đề xuất tính năng", "Feature Request", language: language)
        case .general:
            return L10n.tr("Góp ý chung", "General Feedback", language: language)
        }
    }

    var reportLabelPrefix: String {
        switch self {
        case .wordBug:
            return "[Typing/Language Bug]"
        case .appCompat:
            return "[App/Web Compat]"
        case .featureRequest:
            return "[Feature Request]"
        case .general:
            return "[Feedback]"
        }
    }
}

struct FeedbackSheetView: View {
    @ObservedObject var prefs: Preferences
    @Environment(\.colorScheme) private var colorScheme
    let onClose: () -> Void

    @State private var selectedKind: VieLotusFeedbackKind = .wordBug
    @State private var typedKeys: String = ""
    @State private var actualOutput: String = ""
    @State private var expectedOutput: String = ""
    @State private var appOrTopic: String = ""
    @State private var message: String = ""
    @State private var contactEmail: String = ""
    @State private var includeDiagnostics: Bool = true
    @State private var showDiagnosticPreview: Bool = false
    @State private var statusBanner: String? = nil

    static let feedbackPortalURL = "https://senboard.app/feedback"
    static let supportPortalURL = "https://senboard.app/support"
    static let supportEmail = "support@youpersona.com"

    private var brandAccent: Color {
        colorScheme == .dark
            ? Color(red: 0.463, green: 0.875, blue: 0.722)
            : Color(red: 0.043, green: 0.302, blue: 0.263)
    }

    private var inputMethodTitle: String {
        prefs.inputMethod == .vni ? "VNI" : "Telex"
    }

    private var systemBadgeText: String {
        "SenBoard v\(AppInfo.appVersion) (\(AppInfo.buildNumber)) • macOS \(AppInfo.osVersionString) • \(AppInfo.architecture) • \(prefs.desktopTypingLanguage.shortBadge) (\(inputMethodTitle))"
    }

    private var imeDiagnosticBlock: String {
        let tis = InputSourceDoctor.inspect()
        let overrides = prefs.appModeOverrides
        var lines: [String] = []
        lines.append("- **Ngôn ngữ gõ (Typing Language):** `\(prefs.desktopTypingLanguage.rawValue)` (autoAccent=`\(prefs.latinAutoAccentEnabled)`, ring=`\(prefs.enabledDesktopLanguages.map(\.rawValue).joined(separator: ","))`)")
        lines.append("- **Kiểu gõ (Input Method):** `\(inputMethodTitle)` (`\(prefs.grammarProfile.rawValue)`)")
        lines.append("- **Song ngữ thông minh (Smart Bilingual):** `\(prefs.smartBilingual ? "On / Bật" : "Off / Tắt")`")
        lines.append("- **Chính tả chuẩn mới (oà, uý):** `\(prefs.modernOrthography ? "On / Bật" : "Off / Tắt")`")
        lines.append("- **Tối ưu Terminal Direct:** `\(prefs.terminalDirectMode ? "On / Bật" : "Off / Tắt")`")
        lines.append("- **Chế độ hiển thị (Presentation Mode):** `\(prefs.presentationModePreference.rawValue)`")
        lines.append("- **Trạng thái TIS Input Source:** `\(tis.localizedSummaryTitle(language: prefs.resolvedUILanguage)) (conflict=\(tis.hasAnyInputConflict))`")
        lines.append("- **Số lượng cụm gõ tắt (Macros):** `\(MacroEngine.shared.getMacroEntries().count)`")
        if overrides.isEmpty {
            lines.append("- **Tuỳ chỉnh theo ứng dụng (App Overrides):** `\(prefs.tr("Mặc định tự động", "Automatic")) (0 overrides)`")
        } else {
            lines.append("- **Tuỳ chỉnh theo ứng dụng (\(overrides.count)):**")
            for (bundleID, mode) in overrides.sorted(by: { $0.key < $1.key }).prefix(15) {
                lines.append("  • `\(bundleID)` → `\(mode.rawValue)`")
            }
        }
        return lines.joined(separator: "\n")
    }

    private var compiledMarkdownReport: String {
        let trimmedKeys = typedKeys.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedActual = actualOutput.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedExpected = expectedOutput.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedTopic = appOrTopic.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedMsg = message.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedEmail = contactEmail.trimmingCharacters(in: .whitespacesAndNewlines)

        let headerTopic: String
        if !trimmedKeys.isEmpty {
            headerTopic = prefs.fmt(
                "Gõ `%@` ra `%@` (mong muốn `%@`)",
                "Typed `%@` -> `%@` (expected `%@`)",
                trimmedKeys,
                trimmedActual.isEmpty ? "?" : trimmedActual,
                trimmedExpected.isEmpty ? "?" : trimmedExpected
            )
        } else if !trimmedTopic.isEmpty {
            headerTopic = trimmedTopic
        } else {
            headerTopic = selectedKind.localizedTitle(prefs.resolvedUILanguage)
        }

        var lines: [String] = []
        lines.append("### \(selectedKind.reportLabelPrefix) \(headerTopic)")
        lines.append("")

        if !trimmedKeys.isEmpty || !trimmedActual.isEmpty || !trimmedExpected.isEmpty {
            lines.append("- **Chuỗi phím đã gõ (Typed Keys):** `\(trimmedKeys.isEmpty ? "—" : trimmedKeys)`")
            lines.append("- **SenBoard hiện ra (Actual Output):** `\(trimmedActual.isEmpty ? "—" : trimmedActual)`")
            lines.append("- **Kết quả mong muốn (Expected Output):** `\(trimmedExpected.isEmpty ? "—" : trimmedExpected)`")
        }
        if !trimmedTopic.isEmpty {
            lines.append("- **Ứng dụng / Chủ đề (App / Topic):** `\(trimmedTopic)`")
        }
        if !trimmedEmail.isEmpty {
            lines.append("- **Email liên hệ (Contact):** `\(trimmedEmail)`")
        }
        if !trimmedMsg.isEmpty {
            lines.append("")
            lines.append("**Mô tả chi tiết / Description:**")
            lines.append(trimmedMsg)
            lines.append("")
        }

        if includeDiagnostics {
            lines.append("- **Phiên bản & Hệ điều hành (System):** `\(systemBadgeText)`")
            lines.append("")
            lines.append("<details>")
            lines.append("<summary><strong>Thông số Cấu hình & Chẩn đoán Bộ gõ (IME Diagnostics)</strong></summary>")
            lines.append("")
            lines.append(imeDiagnosticBlock)
            lines.append("")
            lines.append("</details>")
        }

        return lines.joined(separator: "\n")
    }

    private var compiledIssueTitle: String {
        let trimmedKeys = typedKeys.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedActual = actualOutput.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedExpected = expectedOutput.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedTopic = appOrTopic.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedMsg = message.trimmingCharacters(in: .whitespacesAndNewlines)

        let summary: String
        if !trimmedKeys.isEmpty {
            summary = prefs.fmt(
                "Gõ \"%@\" ra \"%@\" (mong muốn \"%@\")",
                "Typed \"%@\" -> \"%@\" (expected \"%@\")",
                trimmedKeys,
                trimmedActual.isEmpty ? "?" : trimmedActual,
                trimmedExpected.isEmpty ? "?" : trimmedExpected
            )
        } else if !trimmedTopic.isEmpty {
            summary = trimmedTopic
        } else if !trimmedMsg.isEmpty {
            let firstLine = trimmedMsg.components(separatedBy: .newlines).first ?? trimmedMsg
            summary = String(firstLine.prefix(64))
        } else {
            summary = selectedKind.localizedTitle(prefs.resolvedUILanguage)
        }
        return "\(selectedKind.reportLabelPrefix) \(summary) (v\(AppInfo.appVersion))"
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 13) {
            // Header
            HStack(spacing: 10) {
                Image(systemName: "bubble.left.and.text.bubble.right.fill")
                    .font(.system(size: 20, weight: .semibold))
                    .foregroundStyle(brandAccent)

                VStack(alignment: .leading, spacing: 2) {
                    Text(prefs.tr("Góp ý & Báo lỗi nhanh", "Quick Feedback & Bug Report"))
                        .font(.system(size: 16, weight: .semibold))
                    Text(prefs.tr(
                        "Báo lỗi gõ đa ngôn ngữ, tương thích ứng dụng hoặc đề xuất tính năng mới.",
                        "Report multilingual typing issues, app compatibility bugs, or suggest features."
                    ))
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                }

                Spacer()

                Button {
                    onClose()
                } label: {
                    Image(systemName: "xmark.circle.fill")
                        .font(.system(size: 18))
                        .foregroundStyle(.secondary)
                }
                .buttonStyle(.plain)
            }

            // System Metadata Pill
            HStack(spacing: 6) {
                Circle()
                    .fill(Color.green)
                    .frame(width: 7, height: 7)
                Text(systemBadgeText)
                    .font(.system(size: 11, weight: .medium, design: .monospaced))
                    .foregroundStyle(.secondary)
                Spacer()
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(
                RoundedRectangle(cornerRadius: 6)
                    .fill(Color.primary.opacity(0.05))
            )

            // Category Selector
            VStack(alignment: .leading, spacing: 6) {
                Text(prefs.tr("Loại phản hồi", "Feedback Category"))
                    .font(.system(size: 12, weight: .semibold))

                HStack(spacing: 6) {
                    ForEach(VieLotusFeedbackKind.allCases) { kind in
                        let isSelected = selectedKind == kind
                        Button {
                            selectedKind = kind
                        } label: {
                            HStack(spacing: 5) {
                                Image(systemName: kind.iconName)
                                    .font(.system(size: 11))
                                Text(kind.localizedTitle(prefs.resolvedUILanguage))
                                    .font(.system(size: 11.5, weight: isSelected ? .semibold : .medium))
                                    .lineLimit(1)
                            }
                            .padding(.horizontal, 10)
                            .padding(.vertical, 6)
                            .background(
                                RoundedRectangle(cornerRadius: 7)
                                    .fill(isSelected ? brandAccent.opacity(0.16) : Color(NSColor.controlBackgroundColor))
                            )
                            .overlay(
                                RoundedRectangle(cornerRadius: 7)
                                    .stroke(isSelected ? brandAccent.opacity(0.55) : Color.primary.opacity(0.08), lineWidth: 1)
                            )
                            .foregroundStyle(isSelected ? brandAccent : Color.primary)
                        }
                        .buttonStyle(.plain)
                    }
                }
            }

            // Structured Word Report Row
            if selectedKind == .wordBug || selectedKind == .appCompat {
                HStack(spacing: 8) {
                    VStack(alignment: .leading, spacing: 4) {
                        Text(prefs.tr("Phím đã gõ (Tuỳ chọn)", "Typed Keys (Optional)"))
                            .font(.system(size: 11, weight: .medium))
                        TextField(prefs.tr("VD: just, manana, truong...", "e.g. just, manana, truong..."), text: $typedKeys)
                            .textFieldStyle(.roundedBorder)
                            .font(.system(size: 12, design: .monospaced))
                    }

                    VStack(alignment: .leading, spacing: 4) {
                        Text(prefs.tr("SenBoard hiện ra", "Actual Output"))
                            .font(.system(size: 11, weight: .medium))
                        TextField(prefs.tr("VD: jút...", "e.g. jút..."), text: $actualOutput)
                            .textFieldStyle(.roundedBorder)
                            .font(.system(size: 12, design: .monospaced))
                    }

                    VStack(alignment: .leading, spacing: 4) {
                        Text(prefs.tr("Mong muốn đúng", "Expected Output"))
                            .font(.system(size: 11, weight: .medium))
                        TextField(prefs.tr("VD: just, mañana...", "e.g. just, mañana..."), text: $expectedOutput)
                            .textFieldStyle(.roundedBorder)
                            .font(.system(size: 12, design: .monospaced))
                    }
                }
            }

            // App / Subject + Optional Email
            HStack(spacing: 10) {
                VStack(alignment: .leading, spacing: 4) {
                    Text(prefs.tr("Ứng dụng / Trang web hoặc Chủ đề (Tuỳ chọn)", "App / Website or Topic (Optional)"))
                        .font(.system(size: 11.5, weight: .medium))
                    TextField(prefs.tr("VD: Safari, Chrome, Ghostty, VS Code, Slack...", "e.g. Safari, Chrome, Ghostty, VS Code, Slack..."), text: $appOrTopic)
                        .textFieldStyle(.roundedBorder)
                        .font(.system(size: 12))
                }

                VStack(alignment: .leading, spacing: 4) {
                    Text(prefs.tr("Email liên hệ (Tuỳ chọn)", "Contact Email (Optional)"))
                        .font(.system(size: 11.5, weight: .medium))
                    TextField("you@example.com", text: $contactEmail)
                        .textFieldStyle(.roundedBorder)
                        .font(.system(size: 12))
                        .frame(width: 205)
                }
            }

            // Description TextEditor
            VStack(alignment: .leading, spacing: 4) {
                Text(prefs.tr("Nội dung chi tiết", "Details"))
                    .font(.system(size: 11.5, weight: .medium))

                TextEditor(text: $message)
                    .font(.system(size: 12.5))
                    .frame(minHeight: 84, maxHeight: 115)
                    .padding(6)
                    .background(
                        RoundedRectangle(cornerRadius: 7)
                            .fill(Color(NSColor.textBackgroundColor))
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 7)
                            .stroke(Color.primary.opacity(0.14), lineWidth: 1)
                    )
            }

            // Auto-Diagnostics Toggle & Preview
            VStack(alignment: .leading, spacing: 6) {
                HStack {
                    Toggle(
                        prefs.tr(
                            "Đính kèm cấu hình bộ gõ & trạng thái hệ thống (ẩn danh, không chứa văn bản gõ)",
                            "Attach IME config & system status (anonymous, no typed text)"
                        ),
                        isOn: $includeDiagnostics
                    )
                    .toggleStyle(.checkbox)
                    .font(.system(size: 11.5))

                    Spacer()

                    Button(showDiagnosticPreview
                           ? prefs.tr("Ẩn bản xem trước", "Hide Preview")
                           : prefs.tr("Xem dữ liệu đính kèm", "Preview Attached Data")) {
                        withAnimation(.easeInOut(duration: 0.15)) {
                            showDiagnosticPreview.toggle()
                        }
                    }
                    .buttonStyle(.plain)
                    .font(.system(size: 11, weight: .medium))
                    .foregroundStyle(brandAccent)
                }

                if showDiagnosticPreview {
                    ScrollView {
                        Text(compiledMarkdownReport)
                            .font(.system(size: 10.5, design: .monospaced))
                            .foregroundStyle(.secondary)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .textSelection(.enabled)
                            .padding(8)
                    }
                    .frame(height: 90)
                    .background(
                        RoundedRectangle(cornerRadius: 6)
                            .fill(Color.black.opacity(0.05))
                    )
                }
            }

            if let banner = statusBanner {
                HStack(spacing: 6) {
                    Image(systemName: "checkmark.circle.fill")
                        .foregroundStyle(.green)
                    Text(banner)
                        .font(.system(size: 11.5, weight: .medium))
                        .foregroundStyle(.primary)
                    Spacer()
                }
                .padding(.horizontal, 10)
                .padding(.vertical, 6)
                .background(
                    RoundedRectangle(cornerRadius: 6)
                        .fill(Color.green.opacity(0.12))
                )
            }

            Divider()

            // Action Buttons
            HStack(spacing: 8) {
                Button {
                    copyReportToClipboard()
                    statusBanner = prefs.tr(
                        "Đã sao chép báo cáo kèm thông số chẩn đoán vào Clipboard!",
                        "Copied report and diagnostics to Clipboard!"
                    )
                } label: {
                    Label(prefs.tr("Sao chép", "Copy"), systemImage: "doc.on.doc")
                }
                .buttonStyle(.bordered)
                .controlSize(.regular)

                Button {
                    copyReportToClipboard()
                    var comps = URLComponents()
                    comps.scheme = "mailto"
                    comps.path = Self.supportEmail
                    comps.queryItems = [
                        URLQueryItem(name: "subject", value: compiledIssueTitle),
                        URLQueryItem(name: "body", value: compiledMarkdownReport)
                    ]
                    if let url = comps.url {
                        NSWorkspace.shared.open(url)
                    }
                } label: {
                    Label(prefs.tr("Gửi Email", "Send Email"), systemImage: "envelope.fill")
                }
                .buttonStyle(.bordered)
                .controlSize(.regular)

                Button {
                    if let url = URL(string: Self.supportPortalURL) {
                        NSWorkspace.shared.open(url)
                    }
                } label: {
                    Label(prefs.tr("Hỗ trợ", "Support"), systemImage: "questionmark.circle")
                }
                .buttonStyle(.bordered)
                .controlSize(.regular)

                Spacer()

                Button {
                    copyReportToClipboard()
                    let url = AppInfo.feedbackURL(
                        platform: "macos",
                        inputMethod: inputMethodTitle,
                        smartBilingual: prefs.smartBilingual,
                        typedKeys: typedKeys,
                        actualOutput: actualOutput,
                        expectedOutput: expectedOutput,
                        targetApp: appOrTopic,
                        kind: selectedKind.rawValue,
                        message: message,
                        email: contactEmail
                    )
                    NSWorkspace.shared.open(url)
                    statusBanner = prefs.tr(
                        "Đã mở senboard.app/feedback và sao chép báo cáo vào Clipboard (⌘V để dán)!",
                        "Opened senboard.app/feedback and copied report to Clipboard (⌘V to paste)!"
                    )
                } label: {
                    Label(prefs.tr("Gửi qua senboard.app", "Submit on senboard.app"), systemImage: "paperplane.fill")
                        .font(.system(size: 12, weight: .semibold))
                }
                .buttonStyle(.borderedProminent)
                .tint(brandAccent)
                .controlSize(.regular)
            }
        }
        .padding(18)
        .frame(width: 660)
        .environment(\.layoutDirection, prefs.resolvedUILanguage.isRTL ? .rightToLeft : .leftToRight)
    }

    private func copyReportToClipboard() {
        let pb = NSPasteboard.general
        pb.clearContents()
        pb.setString(compiledMarkdownReport, forType: .string)
    }
}
