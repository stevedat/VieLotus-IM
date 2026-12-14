// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import AppKit
import SwiftUI
import UniformTypeIdentifiers
import VieLotusCore

private enum MacroEditorSection: String, CaseIterable, Identifiable {
    case shortcuts
    case quickPhrases

    var id: String { rawValue }

    func title(uiLanguage: ResolvedUILanguage) -> String {
        switch self {
        case .shortcuts: return L10n.tr("Gõ tắt", "Text Shortcuts", language: uiLanguage)
        case .quickPhrases: return L10n.tr("Mẫu câu nhanh", "Quick Phrases", language: uiLanguage)
        }
    }
}

/// Modern, native macOS Editor for 8-language shortcuts / macros, Quick Phrases, and 100% offline `.senviet.json` sync.
struct MacroEditorView: View {
    @ObservedObject var prefs: Preferences
    @Environment(\.dismiss) private var dismiss
    @Environment(\.colorScheme) private var colorScheme

    @State private var activeSection: MacroEditorSection = .shortcuts
    @State private var selectedLanguage: MacroLanguage

    init(prefs: Preferences = .shared) {
        self.prefs = prefs
        _selectedLanguage = State(initialValue: prefs.desktopTypingLanguage.macroLanguage)
    }

    private var brandAccent: Color {
        colorScheme == .dark
            ? Color(red: 0.463, green: 0.875, blue: 0.722)
            : Color(red: 0.043, green: 0.302, blue: 0.263)
    }

    // Shortcuts state
    @State private var entries: [MacroEntry] = []
    @State private var searchText = ""
    @State private var newKey = ""
    @State private var newValue = ""
    @State private var editingKey: String? = nil
    @State private var showingResetAlert = false
    @FocusState private var isKeyFieldFocused: Bool

    // Quick Phrases state
    @State private var phraseRows: [[QuickPhraseItem]] = []
    @State private var editingPhraseID: String? = nil
    @State private var editedPhraseText = ""
    @State private var editedPhraseColorTag: QuickPhraseColorTag = .none
    @FocusState private var isPhraseFieldFocused: Bool

    // Offline `.senviet.json` sync feedback
    @State private var syncStatusMessage: String? = nil
    @State private var syncStatusIsError = false

    private var activeQuickLanguage: QuickPhraseLanguage {
        QuickPhraseLanguage(rawValue: selectedLanguage.rawValue) ?? .vietnamese
    }

    private var addedLanguages: [DesktopTypingLanguage] {
        prefs.activeMenuLanguages
    }

    private var selectedPillForeground: Color {
        colorScheme == .dark ? Color.black : Color.white
    }

    private func languagePillButton(_ desktopLang: DesktopTypingLanguage, fullWidth: Bool) -> some View {
        let lang = desktopLang.macroLanguage
        let isSelected = (lang == selectedLanguage)
        return Button {
            selectedLanguage = lang
            cancelEditing()
            cancelPhraseEditing()
            loadData()
        } label: {
            HStack(spacing: 5) {
                Text(desktopLang.flagEmoji)
                    .font(.system(size: 11))
                Text(desktopLang.shortTitle(uiLanguage: prefs.resolvedUILanguage))
                    .font(.system(size: 11.5, weight: isSelected ? .semibold : .medium))
                    .lineLimit(1)
                    .minimumScaleFactor(0.85)
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 5)
            .frame(maxWidth: fullWidth ? .infinity : nil)
            .background(
                Capsule()
                    .fill(isSelected ? brandAccent : (colorScheme == .dark ? Color.white.opacity(0.08) : Color.secondary.opacity(0.11)))
            )
            .foregroundColor(isSelected ? selectedPillForeground : .primary)
        }
        .buttonStyle(.plain)
    }

    var filteredEntries: [MacroEntry] {
        let query = searchText.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        if query.isEmpty {
            return entries
        }
        return entries.filter {
            $0.key.lowercased().contains(query) || $0.value.lowercased().contains(query)
        }
    }

    var body: some View {
        VStack(spacing: 0) {
            // MARK: - Header
            HStack(spacing: 12) {
                ZStack {
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .fill(brandAccent.opacity(0.16))
                        .frame(width: 38, height: 38)
                    Image(systemName: activeSection == .shortcuts ? "text.badge.plus" : "text.bubble.fill")
                        .font(.system(size: 17, weight: .semibold))
                        .foregroundColor(brandAccent)
                }

                VStack(alignment: .leading, spacing: 2) {
                    Text(prefs.tr("Gõ tắt & Mẫu câu nhanh", "Shortcuts & Quick Phrases"))
                        .font(.system(size: 15, weight: .bold))
                    Text(prefs.tr(
                        "Đồng bộ ngoại tuyến giữa iOS, Android, macOS, Windows và Linux.",
                        "100% offline sync across iOS, Android, macOS, Windows, and Linux."
                    ))
                        .font(.system(size: 11))
                        .foregroundColor(.secondary)
                        .lineLimit(1)
                }

                Spacer(minLength: 8)

                Picker("", selection: $activeSection) {
                    ForEach(MacroEditorSection.allCases) { sec in
                        Text(sec.title(uiLanguage: prefs.resolvedUILanguage)).tag(sec)
                    }
                }
                .pickerStyle(.segmented)
                .frame(width: 210)
            }
            .padding(.horizontal, 18)
            .padding(.top, 14)
            .padding(.bottom, 10)

            // MARK: - Added Languages Selector Strip (Zero Clipping)
            Group {
                if addedLanguages.count <= 4 {
                    HStack(spacing: 6) {
                        ForEach(addedLanguages) { desktopLang in
                            languagePillButton(desktopLang, fullWidth: false)
                        }
                        Spacer(minLength: 0)
                    }
                } else {
                    LazyVGrid(
                        columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 4),
                        spacing: 6
                    ) {
                        ForEach(addedLanguages) { desktopLang in
                            languagePillButton(desktopLang, fullWidth: true)
                        }
                    }
                }
            }
            .padding(.horizontal, 18)
            .padding(.bottom, 10)

            Divider()

            if activeSection == .shortcuts {
                shortcutsBody
            } else {
                quickPhrasesBody
            }

            if let status = syncStatusMessage {
                HStack(spacing: 6) {
                    Image(systemName: syncStatusIsError ? "exclamationmark.triangle.fill" : "checkmark.circle.fill")
                        .font(.system(size: 11))
                        .foregroundColor(syncStatusIsError ? .orange : .green)
                    Text(status)
                        .font(.system(size: 11))
                        .foregroundColor(syncStatusIsError ? .orange : .secondary)
                        .lineLimit(2)
                    Spacer()
                    Button {
                        syncStatusMessage = nil
                    } label: {
                        Image(systemName: "xmark")
                            .font(.system(size: 10))
                            .foregroundColor(.secondary)
                    }
                    .buttonStyle(.plain)
                }
                .padding(.horizontal, 18)
                .padding(.vertical, 6)
                .background(syncStatusIsError ? Color.orange.opacity(0.08) : Color.green.opacity(0.08))
            }

            Divider()

            // MARK: - Footer Actions
            HStack(spacing: 8) {
                Button {
                    showingResetAlert = true
                } label: {
                    Label(prefs.tr("Mặc định", "Defaults"), systemImage: "arrow.counterclockwise")
                }
                .buttonStyle(.bordered)
                .controlSize(.small)
                .help(prefs.fmt(
                    "Khôi phục danh sách mặc định cho %@",
                    "Restore built-in defaults for %@",
                    selectedLanguage.displayName
                ))

                if activeSection == .shortcuts {
                    Button {
                        openMacroFile()
                    } label: {
                        Label(MacroEngine.storageFileName(for: selectedLanguage), systemImage: "folder")
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                }

                Menu {
                    Button(prefs.tr("Gộp thêm (Merge — giữ mục cũ)", "Merge (Keep existing non-conflicting)")) {
                        importSyncPackage(mode: .merge)
                    }
                    Button(prefs.tr("Thay thế toàn bộ (Replace)", "Replace All (Overwrite by file)")) {
                        importSyncPackage(mode: .replace)
                    }
                } label: {
                    Label(prefs.tr("Nhập sao lưu", "Import Backup"), systemImage: "square.and.arrow.down")
                }
                .menuStyle(.borderedButton)
                .controlSize(.small)
                .fixedSize()

                Menu {
                    Button(prefs.tr("Sao lưu SenBoard (.json)", "SenBoard Backup (.json)")) {
                        exportSyncPackage()
                    }
                    Button(prefs.tr("Bảng gõ tắt UniKey / EVKey (.txt)", "UniKey / EVKey Table (.txt)")) {
                        exportUniKeyTextFile()
                    }
                } label: {
                    Label(prefs.tr("Xuất sao lưu", "Export Backup"), systemImage: "square.and.arrow.up")
                }
                .menuStyle(.borderedButton)
                .controlSize(.small)
                .fixedSize()

                Spacer()

                Button(prefs.tr("Đóng", "Close")) {
                    dismiss()
                }
                .buttonStyle(.borderedProminent)
                .tint(brandAccent)
                .controlSize(.small)
                .keyboardShortcut(.defaultAction)
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 11)
            .background(Color(NSColor.windowBackgroundColor))
        }
        .frame(width: 610, height: 550)
        .environment(\.layoutDirection, prefs.resolvedUILanguage.isRTL ? .rightToLeft : .leftToRight)
        .alert(
            activeSection == .shortcuts
                ? prefs.fmt("Khôi phục gõ tắt mặc định (%@)?", "Restore default shortcuts (%@)?", selectedLanguage.shortBadge)
                : prefs.fmt("Khôi phục mẫu câu mặc định (%@)?", "Restore default quick phrases (%@)?", selectedLanguage.shortBadge),
            isPresented: $showingResetAlert
        ) {
            Button(prefs.tr("Khôi phục", "Restore"), role: .destructive) {
                resetDefaults()
            }
            Button(prefs.tr("Huỷ", "Cancel"), role: .cancel) {}
        } message: {
            Text(prefs.fmt(
                "Toàn bộ tuỳ chỉnh trong mục %@ hiện tại sẽ được đặt lại về mặc định.",
                "All customizations for %@ in this section will be reset to built-in defaults.",
                selectedLanguage.displayName
            ))
        }
        .onAppear {
            let preferred = prefs.desktopTypingLanguage.macroLanguage
            let allowed = addedLanguages.map(\.macroLanguage)
            selectedLanguage = allowed.contains(preferred) ? preferred : (allowed.first ?? .vietnamese)
            loadData()
        }
        .onChange(of: prefs.enabledDesktopLanguages) { _ in
            let allowed = addedLanguages.map(\.macroLanguage)
            if !allowed.contains(selectedLanguage) {
                selectedLanguage = allowed.first ?? .vietnamese
                cancelEditing()
                cancelPhraseEditing()
                loadData()
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: MacroEngine.macrosDidChangeNotification)) { _ in
            loadEntries()
        }
        .onReceive(NotificationCenter.default.publisher(for: QuickPhraseStore.quickPhrasesDidChangeNotification)) { _ in
            loadQuickPhrases()
        }
    }

    // MARK: - Shortcuts Tab
    private var shortcutsBody: some View {
        VStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 8) {
                Text(editingKey != nil
                     ? prefs.fmt("CHỈNH SỬA (%@): %@", "EDIT (%@): %@", selectedLanguage.shortBadge, editingKey!)
                     : prefs.fmt("THÊM GÕ TẮT MỚI (%@)", "ADD SHORTCUT (%@)", selectedLanguage.shortBadge))
                    .font(.system(size: 10, weight: .bold))
                    .foregroundColor(.secondary)

                HStack(spacing: 8) {
                    TextField(prefs.tr("Viết tắt (vd: hn)", "Shortcut (e.g. omw)"), text: $newKey)
                        .textFieldStyle(.roundedBorder)
                        .frame(width: 130)
                        .focused($isKeyFieldFocused)

                    Image(systemName: "arrow.right")
                        .font(.system(size: 11, weight: .medium))
                        .foregroundColor(.secondary)

                    TextField(prefs.tr("Cụm từ thay thế", "Replacement phrase"), text: $newValue)
                        .textFieldStyle(.roundedBorder)

                    Button(editingKey != nil ? prefs.tr("Lưu", "Save") : prefs.tr("Thêm", "Add")) {
                        saveEntry()
                    }
                    .buttonStyle(.borderedProminent)
                    .tint(brandAccent)
                    .disabled(newKey.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty ||
                              newValue.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)

                    if editingKey != nil {
                        Button(prefs.tr("Huỷ", "Cancel")) {
                            cancelEditing()
                        }
                        .buttonStyle(.bordered)
                    }
                }
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 10)
            .background(Color(NSColor.controlBackgroundColor).opacity(0.6))

            Divider()

            HStack(spacing: 8) {
                Image(systemName: "magnifyingglass")
                    .font(.system(size: 12))
                    .foregroundColor(.secondary)

                TextField(prefs.tr("Tìm kiếm phím tắt hoặc từ thay thế...", "Search shortcuts or phrases..."), text: $searchText)
                    .textFieldStyle(.plain)
                    .font(.system(size: 12))

                if !searchText.isEmpty {
                    Button {
                        searchText = ""
                    } label: {
                        Image(systemName: "xmark.circle.fill")
                            .font(.system(size: 12))
                            .foregroundColor(.secondary)
                    }
                    .buttonStyle(.plain)
                }

                Spacer()

                Text(prefs.fmt("%d / %d từ", "%d / %d items", filteredEntries.count, entries.count))
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 7)

            Divider()

            ScrollView {
                if filteredEntries.isEmpty {
                    VStack(spacing: 10) {
                        Image(systemName: "character.book.closed")
                            .font(.system(size: 30))
                            .foregroundColor(.secondary.opacity(0.6))
                            .padding(.top, 36)
                        Text(searchText.isEmpty
                             ? prefs.tr("Chưa có từ viết tắt nào.", "No shortcuts yet.")
                             : prefs.tr("Không tìm thấy từ viết tắt phù hợp.", "No matching shortcuts found."))
                            .font(.system(size: 13))
                            .foregroundColor(.secondary)
                    }
                    .frame(maxWidth: .infinity)
                } else {
                    LazyVStack(spacing: 4) {
                        ForEach(filteredEntries) { entry in
                            macroRow(entry)
                        }
                    }
                    .padding(.horizontal, 18)
                    .padding(.vertical, 8)
                }
            }
            .frame(maxHeight: .infinity)
        }
    }

    // MARK: - Quick Phrases Tab
    private var quickPhrasesBody: some View {
        VStack(spacing: 0) {
            if let editingID = editingPhraseID {
                VStack(alignment: .leading, spacing: 8) {
                    Text(prefs.fmt("CHỈNH SỬA MẪU CÂU (%@ • %@)", "EDIT PHRASE (%@ • %@)", selectedLanguage.shortBadge, editingID))
                        .font(.system(size: 10, weight: .bold))
                        .foregroundColor(.secondary)

                    HStack(spacing: 8) {
                        TextField(prefs.tr("Nội dung mẫu câu", "Quick phrase text"), text: $editedPhraseText)
                            .textFieldStyle(.roundedBorder)
                            .focused($isPhraseFieldFocused)

                        Picker("", selection: $editedPhraseColorTag) {
                            ForEach(QuickPhraseColorTag.allCases) { tag in
                                Text(localizedColorTagName(tag)).tag(tag)
                            }
                        }
                        .frame(width: 145)

                        Button(prefs.tr("Lưu", "Save")) {
                            savePhraseEdit()
                        }
                        .buttonStyle(.borderedProminent)
                        .tint(brandAccent)
                        .disabled(editedPhraseText.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)

                        Button(prefs.tr("Huỷ", "Cancel")) {
                            cancelPhraseEditing()
                        }
                        .buttonStyle(.bordered)
                    }
                }
                .padding(.horizontal, 18)
                .padding(.vertical, 10)
                .background(Color(NSColor.controlBackgroundColor).opacity(0.6))

                Divider()
            }

            ScrollView {
                VStack(alignment: .leading, spacing: 10) {
                    ForEach(Array(phraseRows.enumerated()), id: \.offset) { rowIndex, row in
                        VStack(alignment: .leading, spacing: 4) {
                            Text(prefs.fmt("Nhóm %d", "Row %d", rowIndex + 1))
                                .font(.system(size: 10, weight: .bold))
                                .foregroundColor(.secondary)
                                .padding(.leading, 4)

                            ForEach(row) { item in
                                quickPhraseRow(item)
                            }
                        }
                    }
                }
                .padding(.horizontal, 18)
                .padding(.vertical, 10)
            }
            .frame(maxHeight: .infinity)
        }
    }

    // MARK: - Row Views
    private func macroRow(_ entry: MacroEntry) -> some View {
        HStack(spacing: 12) {
            Text(entry.key)
                .font(.system(size: 12, weight: .bold, design: .monospaced))
                .foregroundColor(.primary)
                .padding(.horizontal, 8)
                .padding(.vertical, 3)
                .background(Color.secondary.opacity(0.12))
                .clipShape(RoundedRectangle(cornerRadius: 5, style: .continuous))
                .frame(width: 78, alignment: .leading)

            Image(systemName: "arrow.right")
                .font(.system(size: 10))
                .foregroundColor(.secondary)

            Text(entry.value)
                .font(.system(size: 13))
                .foregroundColor(.primary)
                .lineLimit(1)

            Spacer()

            Button {
                startEditing(entry)
            } label: {
                Image(systemName: "pencil")
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
            }
            .buttonStyle(.plain)
            .help(prefs.tr("Chỉnh sửa từ này", "Edit this shortcut"))

            Button {
                deleteEntry(entry.key)
            } label: {
                Image(systemName: "trash")
                    .font(.system(size: 11))
                    .foregroundColor(.red.opacity(0.8))
            }
            .buttonStyle(.plain)
            .help(prefs.tr("Xoá từ này", "Delete this shortcut"))
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 6)
        .background(
            RoundedRectangle(cornerRadius: 6, style: .continuous)
                .fill(editingKey == entry.key ? brandAccent.opacity(0.12) : Color(NSColor.controlBackgroundColor).opacity(0.5))
        )
    }

    private func quickPhraseRow(_ item: QuickPhraseItem) -> some View {
        let dotRGB = item.colorTag.dotRGB(isDark: false)
        return HStack(spacing: 10) {
            Circle()
                .fill(dotRGB.map { Color(red: $0.r, green: $0.g, blue: $0.b) } ?? Color.secondary.opacity(0.3))
                .frame(width: 9, height: 9)

            Text(item.phrase)
                .font(.system(size: 12.5))
                .foregroundColor(.primary)
                .lineLimit(1)

            Spacer()

            Button {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(item.phrase, forType: .string)
                syncStatusIsError = false
                syncStatusMessage = prefs.tr("Đã chép mẫu câu vào clipboard.", "Copied quick phrase to clipboard.")
            } label: {
                Image(systemName: "doc.on.doc")
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
            }
            .buttonStyle(.plain)
            .help(prefs.tr("Sao chép mẫu câu", "Copy phrase"))

            Button {
                editingPhraseID = item.id
                editedPhraseText = item.phrase
                editedPhraseColorTag = item.colorTag
                isPhraseFieldFocused = true
            } label: {
                Image(systemName: "pencil")
                    .font(.system(size: 11))
                    .foregroundColor(.secondary)
            }
            .buttonStyle(.plain)
            .help(prefs.tr("Chỉnh sửa mẫu câu", "Edit phrase"))
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 6)
        .background(
            RoundedRectangle(cornerRadius: 6, style: .continuous)
                .fill(editingPhraseID == item.id ? brandAccent.opacity(0.12) : Color(NSColor.controlBackgroundColor).opacity(0.5))
        )
    }

    // MARK: - Actions
    private func loadData() {
        loadEntries()
        loadQuickPhrases()
    }

    private func loadEntries() {
        entries = MacroEngine.shared.getMacroEntries(language: selectedLanguage)
    }

    private func loadQuickPhrases() {
        phraseRows = QuickPhraseStore.shared.loadRows(language: activeQuickLanguage)
    }

    private func saveEntry() {
        let key = newKey.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        let val = newValue.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !key.isEmpty, !val.isEmpty else { return }

        if let oldKey = editingKey, oldKey != key {
            MacroEngine.shared.removeMacro(key: oldKey, language: selectedLanguage)
        }

        MacroEngine.shared.setMacro(key: key, value: val, language: selectedLanguage)
        cancelEditing()
        loadEntries()
    }

    private func startEditing(_ entry: MacroEntry) {
        editingKey = entry.key
        newKey = entry.key
        newValue = entry.value
        isKeyFieldFocused = true
    }

    private func cancelEditing() {
        editingKey = nil
        newKey = ""
        newValue = ""
    }

    private func deleteEntry(_ key: String) {
        if editingKey == key {
            cancelEditing()
        }
        MacroEngine.shared.removeMacro(key: key, language: selectedLanguage)
        loadEntries()
    }

    private func savePhraseEdit() {
        guard let id = editingPhraseID else { return }
        let trimmed = editedPhraseText.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return }
        QuickPhraseStore.shared.updatePhrase(
            forID: id,
            newPhrase: trimmed,
            colorTag: editedPhraseColorTag,
            language: activeQuickLanguage
        )
        cancelPhraseEditing()
        loadQuickPhrases()
    }

    private func cancelPhraseEditing() {
        editingPhraseID = nil
        editedPhraseText = ""
        editedPhraseColorTag = .none
    }

    private func resetDefaults() {
        if activeSection == .shortcuts {
            cancelEditing()
            MacroEngine.shared.resetToDefaults(language: selectedLanguage)
            loadEntries()
        } else {
            cancelPhraseEditing()
            QuickPhraseStore.shared.resetToDefaults(language: activeQuickLanguage)
            loadQuickPhrases()
        }
    }

    private func openMacroFile() {
        if let url = MacroEngine.defaultStorageURL(for: selectedLanguage) {
            if !FileManager.default.fileExists(atPath: url.path) {
                try? MacroEngine.shared.saveToDisk(url: url, language: selectedLanguage)
            }
            NSWorkspace.shared.activateFileViewerSelecting([url])
        }
    }

    private func importSyncPackage(mode: PortableSyncMergeMode) {
        let panel = NSOpenPanel()
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowsMultipleSelection = false
        panel.allowedContentTypes = [UTType.json, UTType.plainText]
        panel.message = prefs.tr(
            "Chọn tệp sao lưu SenBoard (.json) hoặc bảng gõ tắt UniKey / EVKey (.txt).",
            "Choose a SenBoard backup (.json) or UniKey / EVKey shortcut table (.txt)."
        )
        guard panel.runModal() == .OK, let url = panel.url else { return }

        do {
            let data = try Data(contentsOf: url)
            if url.pathExtension.lowercased() == "txt" {
                guard let text = MacroEngine.decodeUniKeyTextData(data) else {
                    syncStatusIsError = true
                    syncStatusMessage = prefs.tr(
                        "Không thể đọc bảng mã tệp .txt đã chọn.",
                        "Unable to decode the selected .txt file."
                    )
                    return
                }
                let importedCount = MacroEngine.shared.importUniKeyText(
                    text,
                    language: selectedLanguage,
                    replaceExisting: mode == .replace
                )
                guard importedCount > 0 else {
                    syncStatusIsError = true
                    syncStatusMessage = prefs.tr(
                        "Không tìm thấy mục gõ tắt hợp lệ nào (định dạng key:value) trong tệp .txt.",
                        "No valid shortcut entries (key:value) were found in the .txt file."
                    )
                    return
                }
                loadData()
                syncStatusIsError = false
                syncStatusMessage = prefs.fmt(
                    "Đã nhập %d gõ tắt UniKey/EVKey từ %@.",
                    "Imported %d UniKey/EVKey shortcuts from %@.",
                    importedCount,
                    url.lastPathComponent
                )
                return
            }

            let pkg = try SenBoardPortableSyncPackage.decodeJSONData(data)
            let summary = pkg.apply(to: MacroEngine.shared, quickPhraseStore: QuickPhraseStore.shared, mode: mode)
            prefs.smartBilingual = pkg.preferences.smartBilingual
            if let extW = pkg.preferences.extendedTelexW {
                prefs.extendedTelexW = extW
            }
            if let modernOrtho = pkg.preferences.modernOrthography {
                prefs.modernOrthography = modernOrtho
            }
            loadData()
            syncStatusIsError = false
            syncStatusMessage = prefs.fmt(
                "Đã đồng bộ %d gõ tắt & %d mẫu câu (nguồn: %@).",
                "Synced %d shortcuts & %d quick phrases (source: %@).",
                summary.totalMacrosApplied,
                summary.quickPhrasesUpdated,
                summary.sourcePlatform
            )
        } catch {
            syncStatusIsError = true
            syncStatusMessage = error.localizedDescription
        }
    }

    private func exportUniKeyTextFile() {
        let panel = NSSavePanel()
        panel.canCreateDirectories = true
        panel.allowedContentTypes = [UTType.plainText]
        panel.nameFieldStringValue = "VieLotus-Macros-\(selectedLanguage.rawValue).txt"
        guard panel.runModal() == .OK, let url = panel.url else { return }

        do {
            let text = MacroEngine.shared.exportUniKeyText(language: selectedLanguage)
            try Data(text.utf8).write(to: url, options: .atomic)
            syncStatusIsError = false
            syncStatusMessage = prefs.fmt(
                "Đã xuất bảng gõ tắt UniKey/EVKey tới %@.",
                "Exported UniKey/EVKey macro table to %@.",
                url.lastPathComponent
            )
        } catch {
            syncStatusIsError = true
            syncStatusMessage = error.localizedDescription
        }
    }

    private func exportSyncPackage() {
        let panel = NSSavePanel()
        panel.canCreateDirectories = true
        panel.allowedContentTypes = [UTType.json]
        panel.nameFieldStringValue = "SenBoard-Sync.json"
        guard panel.runModal() == .OK, let url = panel.url else { return }

        do {
            let syncPrefs = SenBoardPortableSyncPackage.PreferencesPayload(
                defaultTypingLanguage: prefs.desktopTypingLanguage.rawValue,
                inputMethod: prefs.inputMethod == .vni ? "vni" : "telex",
                smartBilingual: prefs.smartBilingual,
                extendedTelexW: prefs.extendedTelexW,
                modernOrthography: prefs.modernOrthography,
                macroEnabled: prefs.macroEnabled,
                genZMode: prefs.genZMode,
                uiLanguage: prefs.uiLanguage.rawValue
            )
            let pkg = SenBoardPortableSyncPackage.exportCurrent(
                sourcePlatform: "macos",
                macroEngine: MacroEngine.shared,
                quickPhraseStore: QuickPhraseStore.shared,
                preferences: syncPrefs
            )
            let data = try pkg.encodeJSONData()
            try data.write(to: url, options: .atomic)
            syncStatusIsError = false
            syncStatusMessage = prefs.fmt(
                "Đã xuất tệp đồng bộ tới %@.",
                "Exported sync package to %@.",
                url.lastPathComponent
            )
        } catch {
            syncStatusIsError = true
            syncStatusMessage = error.localizedDescription
        }
    }

    private func localizedColorTagName(_ tag: QuickPhraseColorTag) -> String {
        switch tag {
        case .peach: return prefs.tr("Cam đào Pastel", "Peach Pastel")
        case .sage: return prefs.tr("Xanh bạc hà Pastel", "Sage Mint Pastel")
        case .sky: return prefs.tr("Xanh mây Pastel", "Sky Blue Pastel")
        case .lavender: return prefs.tr("Tím oải hương Pastel", "Lavender Pastel")
        case .sand: return prefs.tr("Vàng kem Pastel", "Warm Sand Pastel")
        case .rose: return prefs.tr("Hồng phấn Pastel", "Lotus Rose Pastel")
        case .none: return prefs.tr("Mặc định (Không màu)", "Default (No color)")
        }
    }
}
