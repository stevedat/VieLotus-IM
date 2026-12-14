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

        if let rawList = TISCreateInputSourceList(nil, true)?.takeRetainedValue() as? [TISInputSource] {
            for source in rawList {
                let srcBundleID = stringProperty(source, key: kTISPropertyBundleID)
                let srcID = stringProperty(source, key: kTISPropertyInputSourceID)
                let sourceEnabled = boolProperty(source, key: kTISPropertyInputSourceIsEnabled)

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
