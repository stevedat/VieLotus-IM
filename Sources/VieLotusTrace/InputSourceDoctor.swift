// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation
#if os(macOS)
import Carbon.HIToolbox
import AppKit
#endif

public enum InputSourceHealthState: String, Codable, Equatable, Sendable {
    /// VieLotusIM is registered, enabled, and currently selected as the active input source.
    case active = "active"
    /// VieLotusIM is enabled, but Apple's built-in Vietnamese IME is currently selected instead.
    case enabledAppleVietnameseActive = "enabled_apple_vietnamese_active"
    /// VieLotusIM is enabled, and another non-Vietnamese layout (e.g. ABC) is currently selected.
    case enabledNotSelected = "enabled_not_selected"
    /// VieLotusIM is installed and registered with TIS, but not enabled in Input Sources.
    case registeredNotEnabled = "registered_not_enabled"
    /// VieLotusIM is not yet registered with macOS Text Input Sources.
    case notRegistered = "not_registered"
}

public enum MacCommandShortcutKind: Equatable, Sendable {
    case browserOmnibox
    case browserOmniboxPreserving
    case documentMutating
    case other
}

public struct InputSourceStatus: Codable, Equatable, Sendable {
    public static let defaultBundleID = "org.vielotus.inputmethod.VieLotusIM"

    public let bundleID: String
    public let isInstalledOnDisk: Bool
    public let installedPath: String?
    public let isRegistered: Bool
    public let isEnabled: Bool
    public let isActive: Bool
    public let matchedInputSourceIDs: [String]
    public let activeInputSourceID: String?
    public let activeInputSourceName: String?
    public let enabledAppleVietnameseNames: [String]
    public let runningThirdPartyIMEs: [String]
    public let isConflictingAppleVietnameseActive: Bool
    public let state: InputSourceHealthState

    public var hasEnabledAppleVietnameseInputSource: Bool {
        isConflictingAppleVietnameseActive || !enabledAppleVietnameseNames.isEmpty
    }

    public var hasRunningThirdPartyIME: Bool {
        !runningThirdPartyIMEs.isEmpty
    }

    public var hasAnyInputConflict: Bool {
        isConflictingAppleVietnameseActive || hasEnabledAppleVietnameseInputSource || hasRunningThirdPartyIME
    }

    public var conflictWarningText: String? {
        if !runningThirdPartyIMEs.isEmpty {
            return "Phát hiện \(runningThirdPartyIMEs.joined(separator: ", ")) đang chạy ngầm — hãy thoát để tránh xung đột phím"
        }
        if isConflictingAppleVietnameseActive {
            return "Chuyển sang Sen Việt trên thanh menu để tránh xung đột"
        }
        if !enabledAppleVietnameseNames.isEmpty {
            if enabledAppleVietnameseNames.count == 1 {
                return "Bộ gõ Apple (\(enabledAppleVietnameseNames[0])) đang bật kèm — nên tắt bớt"
            }
            return "Đang bật kèm \(enabledAppleVietnameseNames.count) bộ gõ Tiếng Việt của Apple — nên tắt bớt"
        }
        return nil
    }

    public init(
        bundleID: String = InputSourceStatus.defaultBundleID,
        isInstalledOnDisk: Bool,
        installedPath: String?,
        isRegistered: Bool,
        isEnabled: Bool,
        isActive: Bool,
        matchedInputSourceIDs: [String],
        activeInputSourceID: String?,
        activeInputSourceName: String?,
        enabledAppleVietnameseNames: [String] = [],
        runningThirdPartyIMEs: [String] = []
    ) {
        self.bundleID = bundleID
        self.isInstalledOnDisk = isInstalledOnDisk
        self.installedPath = installedPath
        self.isRegistered = isRegistered
        self.isEnabled = isEnabled
        self.isActive = isActive
        self.matchedInputSourceIDs = matchedInputSourceIDs
        self.activeInputSourceID = activeInputSourceID
        self.activeInputSourceName = activeInputSourceName
        self.enabledAppleVietnameseNames = enabledAppleVietnameseNames
        self.runningThirdPartyIMEs = runningThirdPartyIMEs

        let conflict = Self.isAppleBuiltInVietnameseInputSource(id: activeInputSourceID)
        self.isConflictingAppleVietnameseActive = !isActive && conflict
        self.state = Self.classifyState(
            isRegistered: isRegistered,
            isEnabled: isEnabled,
            isActive: isActive,
            isConflictingAppleVietnameseActive: !isActive && conflict
        )
    }

    public static func isAppleBuiltInVietnameseInputSource(id: String?) -> Bool {
        guard let lowered = id?.lowercased(), !lowered.isEmpty else { return false }
        return lowered.hasPrefix("com.apple.inputmethod.vietnameseim")
            || lowered.hasPrefix("com.apple.keylayout.vietnamese")
    }

    /// Determines whether macOS IMK should override the client's base keyboard layout to
    /// `com.apple.keylayout.ABC`. Preserves non-US hardware layouts (Japanese JIS, German QWERTZ,
    /// French AZERTY, UK ISO, Dvorak, Colemak) by default, while still overriding Apple's legacy
    /// Vietnamese layouts (`com.apple.keylayout.Vietnamese*`) or when explicitly opted in.
    public static func shouldOverrideBaseKeyboardLayoutToABC(
        currentLayoutID: String?,
        enforceABCBaseLayout: Bool
    ) -> Bool {
        if enforceABCBaseLayout {
            return true
        }
        return isAppleBuiltInVietnameseInputSource(id: currentLayoutID)
    }

    /// Returns `true` for macOS JIS hardware layout switch keys: Eisu (`102`) and Kana (`104`).
    public static func isMacOSLayoutSwitchKey(keyCode: UInt16) -> Bool {
        keyCode == 102 || keyCode == 104
    }

    /// Classifies Command-only shortcuts using layout-aware `charactersIgnoringModifiers` first
    /// (preserving AZERTY, QWERTZ, Dvorak, Colemak), falling back to physical US-ANSI `keyCode`
    /// only when no ASCII letter is available.
    public static func classifyCommandShortcut(
        charactersIgnoringModifiers: String?,
        fallbackKeyCode: UInt16
    ) -> MacCommandShortcutKind {
        if let firstChar = charactersIgnoringModifiers?.lowercased().first,
           firstChar.isASCII && firstChar.isLetter {
            switch firstChar {
            case "l", "t", "n":
                return .browserOmnibox
            case "a", "c":
                return .browserOmniboxPreserving
            case "z", "x", "v":
                return .documentMutating
            default:
                return .other
            }
        }
        switch fallbackKeyCode {
        case 37, 17, 45: // US-ANSI L, T, N
            return .browserOmnibox
        case 0, 8: // US-ANSI A, C
            return .browserOmniboxPreserving
        case 6, 7, 9: // US-ANSI Z, X, V
            return .documentMutating
        default:
            return .other
        }
    }

    /// Known third-party macOS Vietnamese IME bundle identifiers and process names.
    public static let knownThirdPartyVietnameseIMEs: [(bundlePrefix: String, executableLower: String, displayName: String)] = [
        ("com.tuyenmai.openkey", "openkey", "OpenKey"),
        ("com.lamquangminh.evkey", "evkey", "EVKey"),
        ("com.trankynam.gotiengviet", "gotiengviet", "GoTiengViet"),
        ("com.vikey.", "vikey", "Vikey"),
        ("dev.vikey.", "vikey", "Vikey"),
        ("com.xkey.", "xkey", "XKey"),
        ("com.macvnkey.", "macvnkey", "MacVNKey")
    ]

    public static func matchThirdPartyVietnameseIME(bundleID: String?, processName: String?) -> String? {
        let bLower = bundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() ?? ""
        let pLower = processName?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() ?? ""
        guard !bLower.hasPrefix("org.vielotus.") else { return nil }
        for entry in knownThirdPartyVietnameseIMEs {
            if (!bLower.isEmpty && bLower.hasPrefix(entry.bundlePrefix)) ||
               (!pLower.isEmpty && pLower == entry.executableLower) {
                return entry.displayName
            }
        }
        return nil
    }

    public static func classifyState(
        isRegistered: Bool,
        isEnabled: Bool,
        isActive: Bool,
        isConflictingAppleVietnameseActive: Bool
    ) -> InputSourceHealthState {
        if isActive {
            return .active
        }
        if isEnabled {
            return isConflictingAppleVietnameseActive ? .enabledAppleVietnameseActive : .enabledNotSelected
        }
        if isRegistered {
            return .registeredNotEnabled
        }
        return .notRegistered
    }

    public var summaryTitle: String {
        switch state {
        case .active:
            if !runningThirdPartyIMEs.isEmpty {
                return "Đang dùng Sen Việt • Cảnh báo \(runningThirdPartyIMEs.joined(separator: ", "))"
            }
            if !enabledAppleVietnameseNames.isEmpty {
                return "Đang dùng Sen Việt • Bộ gõ Apple đang bật"
            }
            return "Đang dùng Sen Việt"
        case .enabledAppleVietnameseActive:
            let name = activeInputSourceName ?? "Tiếng Việt Apple"
            return "Đang chọn bộ gõ Apple (\(name))"
        case .enabledNotSelected:
            let name = activeInputSourceName ?? "Bàn phím khác"
            return "Đã bật • Đang chọn \(name)"
        case .registeredNotEnabled:
            return "Chưa bật trong Nguồn đầu vào"
        case .notRegistered:
            return "Chưa đăng ký với macOS"
        }
    }

    public var summarySubtitle: String {
        if let warning = conflictWarningText {
            return warning
        }
        switch state {
        case .active:
            return "Fn / 🌐 hoặc Ctrl + Space để chuyển nhanh"
        case .enabledAppleVietnameseActive:
            return "Chuyển sang Sen Việt trên thanh menu để tránh xung đột"
        case .enabledNotSelected:
            return "Bấm Fn / 🌐 hoặc Ctrl + Space để chuyển sang Sen Việt"
        case .registeredNotEnabled:
            return "Mở Cài đặt Bàn phím → Nguồn đầu vào để thêm Sen Việt"
        case .notRegistered:
            return "Cài qua VieLotusIM.pkg hoặc đăng xuất / đăng nhập lại"
        }
    }

    public func humanReadableReport() -> String {
        var lines: [String] = []
        lines.append("Sen Việt (VieLotusIM) — Input Source Status")
        lines.append("  Bundle ID        : \(bundleID)")
        lines.append("  Installed on disk: \(isInstalledOnDisk ? "yes" : "no")\(installedPath.map { " (\($0))" } ?? "")")
        lines.append("  TIS registered   : \(isRegistered ? "yes" : "no")")
        lines.append("  TIS enabled      : \(isEnabled ? "yes" : "no")")
        lines.append("  Currently active : \(isActive ? "yes" : "no")")
        if let activeID = activeInputSourceID {
            let label = activeInputSourceName.map { "\($0) [\(activeID)]" } ?? activeID
            lines.append("  Active keyboard  : \(label)")
        }
        if isConflictingAppleVietnameseActive {
            lines.append("  Warning          : Apple built-in Vietnamese IME is active instead of Sen Việt")
        } else if !enabledAppleVietnameseNames.isEmpty {
            lines.append("  Warning          : Apple built-in Vietnamese IME is also enabled (\(enabledAppleVietnameseNames.joined(separator: ", ")))")
        }
        if !runningThirdPartyIMEs.isEmpty {
            lines.append("  Warning          : Third-party Vietnamese IME running (\(runningThirdPartyIMEs.joined(separator: ", ")))")
        }
        lines.append("  Health state     : \(state.rawValue) — \(summaryTitle)")
        return lines.joined(separator: "\n")
    }

    public func jsonReport() -> String {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        guard let data = try? encoder.encode(self),
              let text = String(data: data, encoding: .utf8) else {
            return "{\"state\":\"\(state.rawValue)\"}"
        }
        return text
    }
}

public enum InputSourceDoctor {
    #if os(macOS)
    public static var selectedInputSourceChangedNotification: Notification.Name {
        Notification.Name(kTISNotifySelectedKeyboardInputSourceChanged as String)
    }

    public static var enabledInputSourcesChangedNotification: Notification.Name {
        Notification.Name(kTISNotifyEnabledKeyboardInputSourcesChanged as String)
    }

    /// Read-only inspection of macOS Text Input Sources (`Carbon.HIToolbox`).
    /// Never mutates system preferences or triggers TCC / TIS authorization prompts.
    /// Guarantees HIToolbox `TIS*` APIs execute on the main thread (macOS 26.5+/27 enforces `dispatch_assert_queue(main)`).
    public static func inspect(bundleID: String = InputSourceStatus.defaultBundleID) -> InputSourceStatus {
        if Thread.isMainThread {
            return inspectOnMainThread(bundleID: bundleID)
        }
        return DispatchQueue.main.sync {
            inspectOnMainThread(bundleID: bundleID)
        }
    }

    private static func inspectOnMainThread(bundleID: String) -> InputSourceStatus {
        let targetLower = bundleID.lowercased()

        let candidatePaths = [
            "/Library/Input Methods/VieLotusIM.app",
            FileManager.default.homeDirectoryForCurrentUser
                .appendingPathComponent("Library/Input Methods/VieLotusIM.app").path
        ]
        let foundPath = candidatePaths.first { FileManager.default.fileExists(atPath: $0) }

        var isRegistered = false
        var isEnabled = false
        var matchedIDs: [String] = []
        var enabledAppleNames: [String] = []

        let visibleEnabledIDs = visibleEnabledInputSourceIDs()

        if let rawList = TISCreateInputSourceList(nil, true)?.takeRetainedValue() as? [TISInputSource] {
            for source in rawList {
                let srcBundleID = stringProperty(source, key: kTISPropertyBundleID)
                let srcID = stringProperty(source, key: kTISPropertyInputSourceID)
                let propEnabled = boolProperty(source, key: kTISPropertyInputSourceIsEnabled)
                let sourceEnabled = srcID.map {
                    isSourceEnabledInVisibleList(
                        sourceID: $0,
                        visibleEnabledIDs: visibleEnabledIDs,
                        fallbackProperty: propEnabled
                    )
                } ?? propEnabled

                if sourceEnabled && InputSourceStatus.isAppleBuiltInVietnameseInputSource(id: srcID) {
                    let appleName = stringProperty(source, key: kTISPropertyLocalizedName) ?? srcID ?? "Tiếng Việt Apple"
                    if !enabledAppleNames.contains(appleName) {
                        enabledAppleNames.append(appleName)
                    }
                }

                let matchesBundle = srcBundleID?.lowercased() == targetLower
                let matchesID = srcID?.lowercased().hasPrefix(targetLower) == true
                guard matchesBundle || matchesID else { continue }

                isRegistered = true
                if let srcID, !matchedIDs.contains(srcID) {
                    matchedIDs.append(srcID)
                }
                if sourceEnabled {
                    isEnabled = true
                }
            }
        }

        var activeID: String?
        var activeName: String?
        var isActive = false

        if let current = TISCopyCurrentKeyboardInputSource()?.takeRetainedValue() {
            activeID = stringProperty(current, key: kTISPropertyInputSourceID)
            activeName = stringProperty(current, key: kTISPropertyLocalizedName)
            let activeBundle = stringProperty(current, key: kTISPropertyBundleID)
            if activeBundle?.lowercased() == targetLower ||
               activeID?.lowercased().hasPrefix(targetLower) == true {
                isActive = true
                isRegistered = true
                isEnabled = true
            }
        }

        matchedIDs.sort()
        let runningThirdParty = detectRunningThirdPartyIMEs()
        return InputSourceStatus(
            bundleID: bundleID,
            isInstalledOnDisk: foundPath != nil,
            installedPath: foundPath,
            isRegistered: isRegistered,
            isEnabled: isEnabled,
            isActive: isActive,
            matchedInputSourceIDs: matchedIDs,
            activeInputSourceID: activeID,
            activeInputSourceName: activeName,
            enabledAppleVietnameseNames: enabledAppleNames,
            runningThirdPartyIMEs: runningThirdParty
        )
    }

    /// Returns the input source ID of the current underlying physical/ASCII keyboard layout
    /// (e.g. `com.apple.keylayout.ABC`, `com.apple.keylayout.Japanese`, `com.apple.keylayout.German`).
    /// Guarantees HIToolbox `TIS*` calls execute on the main thread.
    public static func currentKeyboardLayoutInputSourceID() -> String? {
        let query: () -> String? = {
            guard let layout = TISCopyCurrentKeyboardLayoutInputSource()?.takeRetainedValue() else {
                return nil
            }
            return stringProperty(layout, key: kTISPropertyInputSourceID)
        }
        if Thread.isMainThread {
            return query()
        }
        return DispatchQueue.main.sync(execute: query)
    }

    /// Detects running third-party macOS Vietnamese IME background applications (`OpenKey`, `EVKey`, `GoTiengViet`, `Vikey`, `XKey`, `MacVNKey`).
    public static func detectRunningThirdPartyIMEs() -> [String] {
        var found: [String] = []
        for app in NSWorkspace.shared.runningApplications where !app.isTerminated {
            if let match = InputSourceStatus.matchThirdPartyVietnameseIME(
                bundleID: app.bundleIdentifier,
                processName: app.localizedName ?? app.executableURL?.lastPathComponent
            ), !found.contains(match) {
                found.append(match)
            }
        }
        return found.sorted()
    }

    /// Summary returned after inspecting or cleaning stale per-app sandbox `com.apple.IntlDataCache.le*` files.
    /// Sandboxed macOS apps (e.g. Slack, WhatsApp) keep private copies of the system input-source cache inside
    /// `~/Library/Containers/<bundle>/Data/Library/Caches/`. When stale, those apps may fail to list VieLotusIM
    /// or crash when switching input sources until the cache file is regenerated on next launch.
    public struct SandboxIntlCacheRepairReport: Equatable, Sendable {
        public let inspectedFiles: Int
        public let staleFilesFound: Int
        public let removedFiles: Int
        public let skippedRunningApps: [String]
        public let failedRemovals: Int

        public init(
            inspectedFiles: Int,
            staleFilesFound: Int,
            removedFiles: Int,
            skippedRunningApps: [String],
            failedRemovals: Int
        ) {
            self.inspectedFiles = inspectedFiles
            self.staleFilesFound = staleFilesFound
            self.removedFiles = removedFiles
            self.skippedRunningApps = skippedRunningApps
            self.failedRemovals = failedRemovals
        }
    }

    /// Locates stale `com.apple.IntlDataCache.le*` files inside sandboxed app containers that do not
    /// reference `targetBundleID`. Strictly skips symlinks and never calls HIToolbox APIs.
    public static func inspectStaleSandboxCaches(
        containersDirectory: URL? = nil,
        targetBundleID: String = InputSourceStatus.defaultBundleID
    ) -> [URL] {
        let fm = FileManager.default
        let root = containersDirectory ?? fm.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Containers", isDirectory: true)
        guard let containers = try? fm.contentsOfDirectory(
            at: root,
            includingPropertiesForKeys: [.isDirectoryKey, .isSymbolicLinkKey],
            options: [.skipsHiddenFiles]
        ) else {
            return []
        }

        let needle = Data(targetBundleID.utf8)
        let needleLower = Data(targetBundleID.lowercased().utf8)
        var stale: [URL] = []

        for containerURL in containers {
            guard let vals = try? containerURL.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey]),
                  vals.isDirectory == true,
                  vals.isSymbolicLink != true else {
                continue
            }
            let cachesDir = containerURL
                .appendingPathComponent("Data/Library/Caches", isDirectory: true)
            guard let entries = try? fm.contentsOfDirectory(
                at: cachesDir,
                includingPropertiesForKeys: [.isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey],
                options: []
            ) else {
                continue
            }
            for fileURL in entries {
                guard fileURL.lastPathComponent.hasPrefix("com.apple.IntlDataCache.le") else { continue }
                guard let fvals = try? fileURL.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey]),
                      fvals.isRegularFile == true,
                      fvals.isSymbolicLink != true else {
                    continue
                }
                if let size = fvals.fileSize, size > 16 * 1024 * 1024 {
                    continue
                }
                guard let data = try? Data(contentsOf: fileURL, options: [.mappedIfSafe]) else {
                    continue
                }
                let containsTarget = data.range(of: needle) != nil || data.range(of: needleLower) != nil
                if !containsTarget {
                    stale.append(fileURL)
                }
            }
        }
        return stale.sorted { $0.path < $1.path }
    }

    /// Removes stale sandboxed `com.apple.IntlDataCache.le*` files for non-running apps so macOS
    /// regenerates them with VieLotusIM registered on next app launch.
    /// Safe to call from any thread: verifies TIS registration on the main thread first.
    @discardableResult
    public static func repairStaleSandboxCaches(
        containersDirectory: URL? = nil,
        targetBundleID: String = InputSourceStatus.defaultBundleID,
        skipRunningApps: Bool = true,
        requireRegistered: Bool = true
    ) -> SandboxIntlCacheRepairReport {
        if requireRegistered {
            let status = inspect(bundleID: targetBundleID)
            guard status.isRegistered else {
                return SandboxIntlCacheRepairReport(
                    inspectedFiles: 0,
                    staleFilesFound: 0,
                    removedFiles: 0,
                    skippedRunningApps: [],
                    failedRemovals: 0
                )
            }
        }

        let runningByBundle: [String: String] = {
            guard skipRunningApps else { return [:] }
            var map: [String: String] = [:]
            for app in NSWorkspace.shared.runningApplications where !app.isTerminated {
                if let bid = app.bundleIdentifier?.lowercased(), !bid.isEmpty {
                    map[bid] = app.localizedName ?? bid
                }
            }
            return map
        }()

        let staleFiles = inspectStaleSandboxCaches(
            containersDirectory: containersDirectory,
            targetBundleID: targetBundleID
        )
        let fm = FileManager.default
        var removed = 0
        var failed = 0
        var skippedNames: [String] = []

        for fileURL in staleFiles {
            let containerID = fileURL
                .deletingLastPathComponent()
                .deletingLastPathComponent()
                .deletingLastPathComponent()
                .deletingLastPathComponent()
                .lastPathComponent
                .lowercased()

            if skipRunningApps, let runningName = runningByBundle[containerID] {
                if !skippedNames.contains(runningName) {
                    skippedNames.append(runningName)
                }
                continue
            }

            do {
                try fm.removeItem(at: fileURL)
                removed += 1
            } catch {
                failed += 1
            }
        }

        return SandboxIntlCacheRepairReport(
            inspectedFiles: staleFiles.count,
            staleFilesFound: staleFiles.count,
            removedFiles: removed,
            skippedRunningApps: skippedNames.sorted(),
            failedRemovals: failed
        )
    }

    public struct InputSourceRegistrationCandidate: Equatable, Sendable {
        public let sourceID: String
        public let bundleID: String?
        public let isEnableCapable: Bool
        public let isSelectCapable: Bool
        public let isEnabled: Bool

        public init(
            sourceID: String,
            bundleID: String?,
            isEnableCapable: Bool,
            isSelectCapable: Bool,
            isEnabled: Bool
        ) {
            self.sourceID = sourceID
            self.bundleID = bundleID
            self.isEnableCapable = isEnableCapable
            self.isSelectCapable = isSelectCapable
            self.isEnabled = isEnabled
        }
    }

    public struct InputSourceRegistrationPlan: Equatable, Sendable {
        public let primarySourceID: String?
        public let duplicateSourceIDsToDisable: [String]

        public init(primarySourceID: String?, duplicateSourceIDsToDisable: [String]) {
            self.primarySourceID = primarySourceID
            self.duplicateSourceIDsToDisable = duplicateSourceIDsToDisable
        }
    }

    public struct InputSourceRegistrationResult: Equatable, Sendable {
        public let succeeded: Bool
        public let registerStatus: Int32
        public let primarySourceID: String?
        public let enabled: Bool
        public let selected: Bool
        public let disabledDuplicateIDs: [String]
        public let errorMessage: String?

        public init(
            succeeded: Bool,
            registerStatus: Int32,
            primarySourceID: String?,
            enabled: Bool,
            selected: Bool,
            disabledDuplicateIDs: [String] = [],
            errorMessage: String? = nil
        ) {
            self.succeeded = succeeded
            self.registerStatus = registerStatus
            self.primarySourceID = primarySourceID
            self.enabled = enabled
            self.selected = selected
            self.disabledDuplicateIDs = disabledDuplicateIDs
            self.errorMessage = errorMessage
        }
    }

    /// Pure target planner for `--register-source`: selects one canonical input source belonging to
    /// `bundleID` and marks only extra duplicate registrations of the same `bundleID` for disable.
    /// Never disables or alters Apple built-in Vietnamese layouts or any third-party keyboard source.
    public static func planRegistrationTargets(
        candidates: [InputSourceRegistrationCandidate],
        bundleID: String = InputSourceStatus.defaultBundleID
    ) -> InputSourceRegistrationPlan {
        let targetLower = bundleID.lowercased()
        let matched = candidates.filter { candidate in
            let srcLower = candidate.sourceID.lowercased()
            let bidLower = candidate.bundleID?.lowercased()
            return bidLower == targetLower || srcLower == targetLower || srcLower.hasPrefix(targetLower + ".")
        }
        guard !matched.isEmpty else {
            return InputSourceRegistrationPlan(primarySourceID: nil, duplicateSourceIDsToDisable: [])
        }
        let sorted = matched.sorted { lhs, rhs in
            let lhsExact = lhs.sourceID.lowercased() == targetLower
            let rhsExact = rhs.sourceID.lowercased() == targetLower
            if lhsExact != rhsExact { return lhsExact }
            if lhs.isEnableCapable != rhs.isEnableCapable { return lhs.isEnableCapable }
            if lhs.isSelectCapable != rhs.isSelectCapable { return lhs.isSelectCapable }
            if lhs.isEnabled != rhs.isEnabled { return lhs.isEnabled }
            return lhs.sourceID < rhs.sourceID
        }
        let primaryID = sorted[0].sourceID
        var duplicates: [String] = []
        for item in sorted.dropFirst() where item.sourceID != primaryID && !duplicates.contains(item.sourceID) {
            duplicates.append(item.sourceID)
        }
        return InputSourceRegistrationPlan(primarySourceID: primaryID, duplicateSourceIDsToDisable: duplicates)
    }

    /// Determines whether an input source is truly enabled in the user's visible input-source
    /// list (`TISCreateInputSourceList(nil, false)`). On macOS 14–26, `kTISPropertyInputSourceIsEnabled`
    /// can misreport `true` for newly registered bundles before they enter the user's enabled list,
    /// so membership in the non-`includeAllInstalled` TIS list takes precedence whenever available.
    public static func isSourceEnabledInVisibleList(
        sourceID: String,
        visibleEnabledIDs: Set<String>?,
        fallbackProperty: Bool
    ) -> Bool {
        if let visibleEnabledIDs {
            return visibleEnabledIDs.contains(sourceID)
        }
        return fallbackProperty
    }

    private static func visibleEnabledInputSourceIDs() -> Set<String>? {
        guard let visible = TISCreateInputSourceList(nil, false)?.takeRetainedValue() as? [TISInputSource] else {
            return nil
        }
        var ids = Set<String>()
        ids.reserveCapacity(visible.count)
        for src in visible {
            if let srcID = stringProperty(src, key: kTISPropertyInputSourceID) {
                ids.insert(srcID)
            }
        }
        return ids
    }

    /// Registers, enables, and selects the signed `VieLotusIM.app` bundle using strictly public
    /// Apple `Carbon.HIToolbox` (`TIS*`) APIs on the main thread.
    /// Never writes directly to `com.apple.HIToolbox` preferences (`CFPreferencesSetValue`) and
    /// never disables Apple's or other vendors' input sources.
    public static func registerInputSource(
        appPath: String,
        bundleID: String = InputSourceStatus.defaultBundleID,
        maxAttempts: Int = 10,
        retryDelayMicroseconds: useconds_t = 200_000,
        enableVisibilityPollAttempts: Int = 15
    ) -> InputSourceRegistrationResult {
        if Thread.isMainThread {
            return registerInputSourceOnMainThread(
                appPath: appPath,
                bundleID: bundleID,
                maxAttempts: maxAttempts,
                retryDelayMicroseconds: retryDelayMicroseconds,
                enableVisibilityPollAttempts: enableVisibilityPollAttempts
            )
        }
        return DispatchQueue.main.sync {
            registerInputSourceOnMainThread(
                appPath: appPath,
                bundleID: bundleID,
                maxAttempts: maxAttempts,
                retryDelayMicroseconds: retryDelayMicroseconds,
                enableVisibilityPollAttempts: enableVisibilityPollAttempts
            )
        }
    }

    private static func registerInputSourceOnMainThread(
        appPath: String,
        bundleID: String,
        maxAttempts: Int,
        retryDelayMicroseconds: useconds_t,
        enableVisibilityPollAttempts: Int
    ) -> InputSourceRegistrationResult {
        guard FileManager.default.fileExists(atPath: appPath) else {
            return InputSourceRegistrationResult(
                succeeded: false,
                registerStatus: -43, // fnfErr
                primarySourceID: nil,
                enabled: false,
                selected: false,
                errorMessage: "App bundle not found at \(appPath)"
            )
        }

        let appURL = URL(fileURLWithPath: appPath) as CFURL
        let regStatus = TISRegisterInputSource(appURL)
        FileHandle.standardError.write(Data("TISRegisterInputSource -> \(regStatus)\n".utf8))
        guard regStatus == noErr else {
            return InputSourceRegistrationResult(
                succeeded: false,
                registerStatus: regStatus,
                primarySourceID: nil,
                enabled: false,
                selected: false,
                errorMessage: "TISRegisterInputSource failed with status \(regStatus)"
            )
        }

        let attempts = max(1, maxAttempts)
        var discoveredSources: [String: TISInputSource] = [:]
        var plan = InputSourceRegistrationPlan(primarySourceID: nil, duplicateSourceIDsToDisable: [])

        for attempt in 0..<attempts {
            if let rawList = TISCreateInputSourceList(nil, true)?.takeRetainedValue() as? [TISInputSource] {
                var candidates: [InputSourceRegistrationCandidate] = []
                var sourceByID: [String: TISInputSource] = [:]
                for src in rawList {
                    guard let srcID = stringProperty(src, key: kTISPropertyInputSourceID) else { continue }
                    let candidate = InputSourceRegistrationCandidate(
                        sourceID: srcID,
                        bundleID: stringProperty(src, key: kTISPropertyBundleID),
                        isEnableCapable: boolProperty(src, key: kTISPropertyInputSourceIsEnableCapable),
                        isSelectCapable: boolProperty(src, key: kTISPropertyInputSourceIsSelectCapable),
                        isEnabled: boolProperty(src, key: kTISPropertyInputSourceIsEnabled)
                    )
                    candidates.append(candidate)
                    if sourceByID[srcID] == nil {
                        sourceByID[srcID] = src
                    }
                }
                let candidatePlan = planRegistrationTargets(candidates: candidates, bundleID: bundleID)
                if candidatePlan.primarySourceID != nil {
                    plan = candidatePlan
                    discoveredSources = sourceByID
                    break
                }
            }
            if attempt + 1 < attempts {
                usleep(retryDelayMicroseconds)
            }
        }

        guard let primaryID = plan.primarySourceID, let primarySource = discoveredSources[primaryID] else {
            return InputSourceRegistrationResult(
                succeeded: false,
                registerStatus: regStatus,
                primarySourceID: nil,
                enabled: false,
                selected: false,
                errorMessage: "Input source \(bundleID) did not appear in TIS after \(attempts) attempts"
            )
        }

        // Check actual membership in the user's visible enabled list rather than trusting
        // `kTISPropertyInputSourceIsEnabled` alone (avoids macOS 14–26 silent enable skip).
        let alreadyVisible = isSourceEnabledInVisibleList(
            sourceID: primaryID,
            visibleEnabledIDs: visibleEnabledInputSourceIDs(),
            fallbackProperty: false
        )
        let enableStatus: OSStatus = alreadyVisible ? noErr : TISEnableInputSource(primarySource)
        FileHandle.standardError.write(Data("enable \(primaryID) (alreadyVisible=\(alreadyVisible)) -> \(enableStatus)\n".utf8))
        let isEnabled = (enableStatus == noErr)

        // Allow bounded cfprefsd persistence time (default <= 3.0s) for the newly enabled source
        // to appear in the visible TIS list before calling TISSelectInputSource.
        if isEnabled && !alreadyVisible && enableVisibilityPollAttempts > 0 {
            for pollAttempt in 0..<enableVisibilityPollAttempts {
                if visibleEnabledInputSourceIDs()?.contains(primaryID) == true {
                    break
                }
                if pollAttempt + 1 < enableVisibilityPollAttempts {
                    usleep(retryDelayMicroseconds)
                }
            }
        }

        var isSelected = false
        if isEnabled {
            var selectStatus = TISSelectInputSource(primarySource)
            if selectStatus != noErr && !alreadyVisible {
                usleep(retryDelayMicroseconds)
                selectStatus = TISSelectInputSource(primarySource)
            }
            FileHandle.standardError.write(Data("select \(primaryID) -> \(selectStatus)\n".utf8))
            isSelected = (selectStatus == noErr)
        }

        var disabledDuplicates: [String] = []
        for dupID in plan.duplicateSourceIDsToDisable {
            if let dupSource = discoveredSources[dupID] {
                let dStatus = TISDisableInputSource(dupSource)
                FileHandle.standardError.write(Data("disable duplicate \(dupID) -> \(dStatus)\n".utf8))
                if dStatus == noErr {
                    disabledDuplicates.append(dupID)
                }
            }
        }

        DistributedNotificationCenter.default().postNotificationName(
            enabledInputSourcesChangedNotification,
            object: nil,
            userInfo: nil,
            deliverImmediately: true
        )
        DistributedNotificationCenter.default().postNotificationName(
            selectedInputSourceChangedNotification,
            object: nil,
            userInfo: nil,
            deliverImmediately: true
        )

        return InputSourceRegistrationResult(
            succeeded: isEnabled,
            registerStatus: regStatus,
            primarySourceID: primaryID,
            enabled: isEnabled,
            selected: isSelected,
            disabledDuplicateIDs: disabledDuplicates,
            errorMessage: isEnabled ? nil : "TISEnableInputSource failed with status \(enableStatus)"
        )
    }

    private static func stringProperty(_ source: TISInputSource, key: CFString) -> String? {
        guard let ptr = TISGetInputSourceProperty(source, key) else { return nil }
        let cfValue = Unmanaged<CFTypeRef>.fromOpaque(ptr).takeUnretainedValue()
        return cfValue as? String
    }

    private static func boolProperty(_ source: TISInputSource, key: CFString) -> Bool {
        guard let ptr = TISGetInputSourceProperty(source, key) else { return false }
        let cfValue = Unmanaged<CFTypeRef>.fromOpaque(ptr).takeUnretainedValue()
        if let num = cfValue as? NSNumber {
            return num.boolValue
        }
        return false
    }
    #endif
}
