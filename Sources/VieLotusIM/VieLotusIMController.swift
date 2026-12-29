// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import VieLotusCore
import Cocoa
import InputMethodKit
import NaturalLanguage
import VieLotusTrace

@objc(VieLotusIMController)
final class VieLotusIMController: IMKInputController {
    private static let labBundlePrefix = "org.vielotus.inputmethod.vielotuslab"
    private static let labTraceStart = Notification.Name("org.vielotus.inputmethod.vielotuslab.trace.start")
    private static let labTraceStop = Notification.Name("org.vielotus.inputmethod.vielotuslab.trace.stop")
    private let session = InputSessionManager()
    private let latinSession = LatinDesktopAutoAccentSession(language: .spanish)
    private static let caretDisarmed: Int = -999
    private var editCaretBack: Int = VieLotusIMController.caretDisarmed
    private var canRearmSpaceAfterEmptyBackspace: Bool = false
    private var rearmSpaceOnNextIdleBackspace: Bool = false
    private var pendingMacroUndo: PendingMacroUndo? = nil

    private func clearPostSpaceRearm() {
        canRearmSpaceAfterEmptyBackspace = false
        rearmSpaceOnNextIdleBackspace = false
        pendingMacroUndo = nil
    }

    private func finishEmptyCompositionBackspace() -> Int {
        rearmSpaceOnNextIdleBackspace = false
        if canRearmSpaceAfterEmptyBackspace && engine.lastCommittedWord != nil {
            canRearmSpaceAfterEmptyBackspace = false
            return -1
        }
        canRearmSpaceAfterEmptyBackspace = false
        return Self.caretDisarmed
    }

    private var engine: EngineBridge { session.engine }
    private var composingWord: String {
        get { session.composingWord }
        set { session.composingWord = newValue }
    }
    private var rawWord: String {
        get { session.rawWord }
        set { session.rawWord = newValue }
    }
    private var recentContext: String {
        get { session.context }
        set { session.context = newValue }
    }
    private var lastClientIdentifier: String?
    private weak var lastActiveClientObject: AnyObject?
    private static let externalAppLock = NSLock()
    private static var _lastExternalAppBundleID: String?
    static var lastExternalAppBundleID: String? {
        externalAppLock.lock()
        defer { externalAppLock.unlock() }
        return _lastExternalAppBundleID
    }
    static func recordExternalAppBundleID(_ bundleID: String?) {
        guard Preferences.isTrackableAppBundleID(bundleID),
              let normalized = bundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() else {
            return
        }
        externalAppLock.lock()
        _lastExternalAppBundleID = normalized
        externalAppLock.unlock()
    }
    private var lastSyncedAppBundleID: String?
    private var virtualCursorLocation: Int = NSNotFound
    private var compositionStartLocation: Int = NSNotFound
    private var lastCommittedWordStartLocation: Int = NSNotFound
    private var lastCommittedWordLength: Int = 0
    private var lastIdleBoundaryEndLocation: Int = NSNotFound
    private var explicitRangeBurstAnchor: Int = NSNotFound
    private var explicitRangeHighWaterHostSelection: Int = NSNotFound
    private var explicitRangeCursor: Int = NSNotFound
    private var explicitRangeLastInsertTimeNs: UInt64 = 0
    private var explicitRangeFirstUnackedTimeNs: UInt64 = 0
    private var explicitRangeDisabledForCurrentFocus: Bool = false
    private var chromiumDirectMismatchCount: Int = 0
    private var explicitRangeNeedsPostBoundaryProbe: Bool = false
    private var explicitRangeAwaitingProbeVerification: Bool = false
    private var explicitRangeExpectedPostProbeLoc: Int = NSNotFound
    private var explicitRangeProbeChar: String = ""
    static let systemLifecycleResetNotification = Notification.Name("org.vielotus.inputmethod.systemLifecycleReset")
    private static let explicitRangeStaleSelectionTimeoutNs: UInt64 = 350_000_000
    private var didEditMarkedTextInComposition: Bool = false
    private var isEditingInTerminalOverlay: Bool = false
    private var lastNativeBackspaceReportedLocation: Int = NSNotFound
    private var accumulatedSelectionDrift: Int = 0
    private var lastBackspaceDidNotMoveSelection: Bool = false
    private var lastDirectReplacementDelta: Int = 0
    private var backtickDepth: Int = 0  // 0=normal, odd=inside backticks
    private var lastBackspaceTime: UInt64 = 0
    private var labTraceID: String?
    private var labTraceTargetBundleID: String?
    private var hasActiveMarkedText: Bool = false
    private var lastAppliedTypingLanguage: DesktopTypingLanguage?
    private var precededByTechnicalDelimiter: Bool = false
    private var followsDot = false
    private var machineTypingDetector = MachineTypingDetector()
    private weak var cachedRawClientObject: AnyObject?
    private var cachedWatchdogClientAdapter: WatchdogIMKClientAdapter?
    var monotonicClockNanoseconds: () -> UInt64 = { DispatchTime.now().uptimeNanoseconds }
    var secureInputCheck: () -> Bool = { SecureInputMonitor.shared.isSecureInputActive }
    private static let omniboxLock = NSLock()
    private static var _isBrowserOmniboxSession: Bool = false
    private static var _lastOmniboxShortcutTime: UInt64 = 0
    private static var _omniboxFocusTransitionsSinceShortcut: Int = 0
    private static var _omniboxReceivedInputAfterShortcut: Bool = false

    private static var isBrowserOmniboxSession: Bool {
        get {
            omniboxLock.lock()
            defer { omniboxLock.unlock() }
            return _isBrowserOmniboxSession
        }
        set {
            omniboxLock.lock()
            _isBrowserOmniboxSession = newValue
            omniboxLock.unlock()
        }
    }

    private static var lastOmniboxShortcutTime: UInt64 {
        get {
            omniboxLock.lock()
            defer { omniboxLock.unlock() }
            return _lastOmniboxShortcutTime
        }
        set {
            omniboxLock.lock()
            _lastOmniboxShortcutTime = newValue
            omniboxLock.unlock()
        }
    }

    private static var omniboxFocusTransitionsSinceShortcut: Int {
        get {
            omniboxLock.lock()
            defer { omniboxLock.unlock() }
            return _omniboxFocusTransitionsSinceShortcut
        }
        set {
            omniboxLock.lock()
            _omniboxFocusTransitionsSinceShortcut = newValue
            omniboxLock.unlock()
        }
    }

    func resolveTextClient(_ sender: Any?) -> IMKClientProtocol? {
        guard let sender else { return nil }
        let senderObject = sender as AnyObject
        if let cached = cachedWatchdogClientAdapter, cachedRawClientObject === senderObject {
            return cached
        }
        if let watchdogClient = sender as? WatchdogIMKClientAdapter {
            cachedRawClientObject = senderObject
            cachedWatchdogClientAdapter = watchdogClient
            return watchdogClient
        }
        if let protocolClient = sender as? IMKClientProtocol {
            let adapter = WatchdogIMKClientAdapter(base: protocolClient)
            cachedRawClientObject = senderObject
            cachedWatchdogClientAdapter = adapter
            return adapter
        }
        guard let rawClient = sender as? IMKTextInput else { return nil }
        let native = NativeIMKClientAdapter(rawClient: rawClient, rawSender: senderObject)
        let adapter = WatchdogIMKClientAdapter(base: native)
        cachedRawClientObject = senderObject
        cachedWatchdogClientAdapter = adapter
        return adapter
    }

    private static let omniboxFocusTransferWindowNs: UInt64 = 2_000_000_000

    private func armBrowserOmniboxSession(awaitingFocusTransfer: Bool) {
        let now = monotonicClockNanoseconds()
        Self.omniboxLock.lock()
        Self._isBrowserOmniboxSession = true
        Self._lastOmniboxShortcutTime = now
        Self._omniboxFocusTransitionsSinceShortcut = 0
        Self._omniboxReceivedInputAfterShortcut = !awaitingFocusTransfer
        Self.omniboxLock.unlock()
    }

    private func markBrowserOmniboxInputReceived() {
        Self.omniboxLock.lock()
        if Self._isBrowserOmniboxSession {
            Self._omniboxReceivedInputAfterShortcut = true
        }
        Self.omniboxLock.unlock()
    }

    private func clearBrowserOmniboxSession() {
        Self.omniboxLock.lock()
        Self._isBrowserOmniboxSession = false
        Self._lastOmniboxShortcutTime = 0
        Self._omniboxFocusTransitionsSinceShortcut = 0
        Self._omniboxReceivedInputAfterShortcut = false
        Self.omniboxLock.unlock()
    }

    private func handleBrowserOmniboxFocusTransition(isBrowser: Bool) {
        guard Self.isBrowserOmniboxSession else { return }
        guard isBrowser else {
            clearBrowserOmniboxSession()
            return
        }
        let now = monotonicClockNanoseconds()
        Self.omniboxLock.lock()
        let receivedInput = Self._omniboxReceivedInputAfterShortcut
        let elapsed = now >= Self._lastOmniboxShortcutTime ? (now - Self._lastOmniboxShortcutTime) : UInt64.max
        Self._omniboxFocusTransitionsSinceShortcut += 1
        let transitions = Self._omniboxFocusTransitionsSinceShortcut
        Self.omniboxLock.unlock()
        if receivedInput || transitions > 1 || elapsed > Self.omniboxFocusTransferWindowNs {
            clearBrowserOmniboxSession()
        }
    }

    private func clearBrowserOmniboxSessionIfNonURLCaret(client: IMKClientProtocol, rawSelection: NSRange) {
        guard Self.isBrowserOmniboxSession,
              !engine.isComposing,
              rawSelection.location != NSNotFound,
              rawSelection.location > 0,
              rawSelection.length == 0 else {
            return
        }
        let lookbackLen = min(rawSelection.location, 32)
        let beforeRange = NSRange(location: rawSelection.location - lookbackLen, length: lookbackLen)
        guard let precedingText = client.attributedSubstring(from: beforeRange)?.string,
              !precedingText.isEmpty else {
            return
        }
        if precedingText.contains(where: { $0.isWhitespace || !$0.isASCII }) {
            clearBrowserOmniboxSession()
        }
    }

    private func isURLContinuationPunctuation(_ char: Character) -> Bool {
        char == "." || char == "/" || char == ":" || char == "-" ||
        char == "_" || char == "?" || char == "&" || char == "=" ||
        char == "#" || char == "%" || char == "@" || char == "~" || char == "+"
    }

    private func hasActiveOmniboxAutocompleteTail(client: IMKClientProtocol, bundleID: String?, rawSelection: NSRange) -> Bool {
        guard ClientAdapter.isBrowserApp(bundleIdentifier: bundleID),
              rawSelection.location != NSNotFound,
              rawSelection.length > 0 else {
            return false
        }
        let clampedLen = min(rawSelection.length, 512)
        let tail = client.attributedSubstring(from: NSRange(location: rawSelection.location, length: clampedLen))?.string ?? ""
        return ClientAdapter.isInlineURLAutocompleteTail(tail)
    }

    private func resetExplicitRangeBurst() {
        explicitRangeBurstAnchor = NSNotFound
        explicitRangeHighWaterHostSelection = NSNotFound
        explicitRangeCursor = NSNotFound
        explicitRangeLastInsertTimeNs = 0
        explicitRangeFirstUnackedTimeNs = 0
    }

    private func resetExplicitRangeProbe() {
        explicitRangeNeedsPostBoundaryProbe = false
        explicitRangeAwaitingProbeVerification = false
        explicitRangeExpectedPostProbeLoc = NSNotFound
        explicitRangeProbeChar = ""
    }

    /// Marks a risk boundary (Enter, Tab, Escape, focus/selection change, navigation,
    /// idle Backspace, shortcuts) after which experimental `Verified Explicit Range`
    /// must probe & verify host state via Path A before permitting Path B replacements.
    private func armExplicitRangeRiskBoundary() {
        resetExplicitRangeBurst()
        explicitRangeNeedsPostBoundaryProbe = true
        explicitRangeAwaitingProbeVerification = false
        explicitRangeExpectedPostProbeLoc = NSNotFound
        explicitRangeProbeChar = ""
    }

    private func recordExplicitRangeCommit(startLocation: Int, newEndLocation: Int, observedHostLocation: Int) {
        explicitRangeNeedsPostBoundaryProbe = false
        let now = monotonicClockNanoseconds()
        let priorHighWater = explicitRangeHighWaterHostSelection
        if explicitRangeBurstAnchor == NSNotFound {
            explicitRangeBurstAnchor = observedHostLocation != NSNotFound
                ? min(observedHostLocation, startLocation)
                : startLocation
        } else if newEndLocation < explicitRangeBurstAnchor {
            explicitRangeBurstAnchor = newEndLocation
        }
        var hostAdvanced = false
        if observedHostLocation != NSNotFound {
            if explicitRangeHighWaterHostSelection == NSNotFound {
                explicitRangeHighWaterHostSelection = observedHostLocation
                hostAdvanced = true
            } else if observedHostLocation > explicitRangeHighWaterHostSelection {
                explicitRangeHighWaterHostSelection = observedHostLocation
                hostAdvanced = true
            }
        }
        if explicitRangeHighWaterHostSelection != NSNotFound && newEndLocation < explicitRangeHighWaterHostSelection {
            explicitRangeHighWaterHostSelection = newEndLocation
        }
        explicitRangeCursor = newEndLocation
        explicitRangeLastInsertTimeNs = now
        if observedHostLocation == newEndLocation {
            explicitRangeFirstUnackedTimeNs = 0
        } else if explicitRangeFirstUnackedTimeNs == 0 || hostAdvanced || priorHighWater == NSNotFound {
            explicitRangeFirstUnackedTimeNs = now
        }
    }

    private func resetSelectionDrift() {
        lastNativeBackspaceReportedLocation = NSNotFound
        accumulatedSelectionDrift = 0
        lastBackspaceDidNotMoveSelection = false
        lastDirectReplacementDelta = 0
        lastIdleBoundaryEndLocation = NSNotFound
        armExplicitRangeRiskBoundary()
    }

    private func isActiveMarkedClauseSelection(
        client: IMKClientProtocol,
        presentationMode: PresentationMode,
        rawSelection: NSRange
    ) -> Bool {
        guard presentationMode == .markedText,
              engine.isComposing,
              hasActiveMarkedText,
              rawSelection.location != NSNotFound,
              rawSelection.length > 0 else {
            return false
        }
        let marked = client.markedRange()
        return marked.location != NSNotFound && marked == rawSelection
    }

    private func recordPostBoundaryCaretLocation(
        wasComposingBeforeBoundary: Bool,
        selectionBeforeBoundary: NSRange,
        boundaryChar: Character
    ) {
        let boundaryLen = String(boundaryChar).utf16.count
        if wasComposingBeforeBoundary {
            if lastCommittedWordStartLocation != NSNotFound && lastCommittedWordLength > 0 {
                lastIdleBoundaryEndLocation = lastCommittedWordStartLocation + lastCommittedWordLength + boundaryLen
            } else {
                lastIdleBoundaryEndLocation = NSNotFound
            }
        } else if selectionBeforeBoundary.location != NSNotFound && selectionBeforeBoundary.length == 0 {
            lastIdleBoundaryEndLocation = selectionBeforeBoundary.location + boundaryLen
        } else {
            lastIdleBoundaryEndLocation = NSNotFound
        }
    }

    private func effectiveSelection(for rawSelection: NSRange) -> NSRange {
        guard rawSelection.location != NSNotFound else {
            resetSelectionDrift()
            return rawSelection
        }
        if lastNativeBackspaceReportedLocation != NSNotFound {
            if rawSelection.location == lastNativeBackspaceReportedLocation {
                // Client (e.g. xterm.js terminal overlay in Orca) did not decrement selectedRange().location
                // on the previous native Backspace; compensate so DOM replacementRange stays exact.
                lastBackspaceDidNotMoveSelection = true
                accumulatedSelectionDrift = min(rawSelection.location, accumulatedSelectionDrift + 1)
            } else {
                // Client updated selectedRange().location natively.
                lastBackspaceDidNotMoveSelection = false
                accumulatedSelectionDrift = 0
            }
            lastNativeBackspaceReportedLocation = NSNotFound
        }
        if accumulatedSelectionDrift > rawSelection.location {
            accumulatedSelectionDrift = rawSelection.location
        }
        return NSRange(location: max(0, rawSelection.location - accumulatedSelectionDrift), length: rawSelection.length)
    }

    private func isSecureFieldActive() -> Bool {
        secureInputCheck()
    }

    private func isCursorMovementKey(_ keyCode: UInt16) -> Bool {
        keyCode == 123 || keyCode == 124 || keyCode == 125 || keyCode == 126 ||
        keyCode == 115 || keyCode == 119 || keyCode == 116 || keyCode == 121
    }

    private func isFunctionKey(_ keyCode: UInt16) -> Bool {
        keyCode == 122 || keyCode == 120 || keyCode == 99 || keyCode == 118 ||
        keyCode == 96  || keyCode == 97  || keyCode == 98 || keyCode == 100 ||
        keyCode == 101 || keyCode == 109 || keyCode == 103 || keyCode == 111 ||
        keyCode == 105 || keyCode == 107 || keyCode == 113 || keyCode == 106 ||
        keyCode == 64  || keyCode == 79  || keyCode == 80  || keyCode == 90
    }

    override init!(server: IMKServer!, delegate: Any!, client inputClient: Any!) {
        super.init(server: server, delegate: delegate, client: (inputClient is IMKClientProtocol) ? nil : inputClient)
        ClientAdapter.reloadPresentationRulesIfChanged()
        MacroEngine.shared.reloadFromDiskIfChanged()
        DiagnosticLogger.shared.cleanupLegacyLogFile()
        applyPreferences()
        LabTraceSpool.cleanupStaleTraces()

        NotificationCenter.default.addObserver(
            self,
            selector: #selector(preferencesDidUpdate),
            name: UserDefaults.didChangeNotification,
            object: nil
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(preferencesDidUpdate),
            name: Preferences.localPreferencesChangedNotification,
            object: nil
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(handleSystemLifecycleReset),
            name: Self.systemLifecycleResetNotification,
            object: nil
        )
        DistributedNotificationCenter.default().addObserver(
            self, selector: #selector(beginLabTrace(_:)), name: Self.labTraceStart, object: nil
        )
        DistributedNotificationCenter.default().addObserver(
            self, selector: #selector(endLabTrace(_:)), name: Self.labTraceStop, object: nil
        )
        DistributedNotificationCenter.default().addObserver(
            self, selector: #selector(externalPreferencesDidUpdate(_:)), name: Preferences.preferencesChangedNotification, object: nil
        )

        NSLog("VieLotusIMController: Initialized session")
    }

    deinit {
        NotificationCenter.default.removeObserver(self)
        DistributedNotificationCenter.default().removeObserver(self)
    }

    @objc private func handleSystemLifecycleReset() {
        // Cleanly clear all transient per-focus & composition state across sleep/hibernation/screen-lock/wake.
        clearBrowserOmniboxSession()
        pendingMacroUndo = nil
        session.reset()
        session.clearContext()
        latinSession.reset()
        hasActiveMarkedText = false
        precededByTechnicalDelimiter = false
        followsDot = false
        editCaretBack = Self.caretDisarmed
        virtualCursorLocation = NSNotFound
        compositionStartLocation = NSNotFound
        lastCommittedWordStartLocation = NSNotFound
        lastCommittedWordLength = 0
        didEditMarkedTextInComposition = false
        isEditingInTerminalOverlay = false
        explicitRangeDisabledForCurrentFocus = false
        chromiumDirectMismatchCount = 0
        lastBackspaceTime = 0
        backtickDepth = 0
        resetSelectionDrift()
        machineTypingDetector.reset()
        lastClientIdentifier = nil
        lastActiveClientObject = nil
        cachedRawClientObject = nil
        cachedWatchdogClientAdapter = nil
    }

    @objc private func beginLabTrace(_ notification: Notification) {
        LabTraceSpool.invalidateActiveSessionCache()
        labTraceID = notification.userInfo?["traceID"] as? String
        labTraceTargetBundleID = (notification.userInfo?["targetBundleID"] as? String).flatMap { $0.isEmpty ? nil : $0.lowercased() }
    }

    @objc private func endLabTrace(_ notification: Notification) {
        LabTraceSpool.invalidateActiveSessionCache()
        guard let requestedID = notification.userInfo?["traceID"] as? String, requestedID == labTraceID else { return }
        labTraceID = nil
        labTraceTargetBundleID = nil
    }

    private static let traceDateFormatter: ISO8601DateFormatter = {
        let formatter = ISO8601DateFormatter()
        formatter.formatOptions = [.withInternetDateTime, .withFractionalSeconds]
        return formatter
    }()

    private func traceLab(
        _ event: String,
        bundleID: @autoclosure () -> String?,
        key: @autoclosure () -> String = "",
        detail: @autoclosure () -> String = "",
        selection: @autoclosure () -> NSRange? = nil,
        composingOverride: @autoclosure () -> String? = nil
    ) {
        // Fast path: exit in ~5ns from in-memory cache before evaluating any @autoclosure
        // arguments (preventing synchronous client.selectedRange() / client.bundleIdentifier()
        // IPC round-trips and String interpolations during normal typing).
        let activeSession = LabTraceSpool.activeSession()
        guard let traceID = activeSession?.traceID ?? labTraceID else { return }
        let resolvedBundleID = bundleID()
        guard let clientID = resolvedBundleID?.lowercased(),
              !LabTraceSpool.isProtectedBundleID(clientID),
              !SecureInputMonitor.shared.isSecureInputActive else { return }
        let targetID = activeSession?.targetBundleID ?? labTraceTargetBundleID
        let matchesTarget: Bool = {
            if clientID.hasPrefix(Self.labBundlePrefix) { return true }
            guard let t = targetID, !t.isEmpty else { return false }
            if t == "*" { return true }
            return t.split(separator: ",").contains { $0.trimmingCharacters(in: .whitespaces) == clientID }
        }()
        guard matchesTarget else { return }
        let selectionDetail = selection().map { " selection=\($0.location),\($0.length)" } ?? ""
        let methodTag = engine.inputMethod == .vni ? "vni" : "telex"
        let record = LabTraceEvent(traceID: traceID, event: event, key: key(), raw: rawWord,
                                   composing: composingOverride() ?? engine.currentOutput(),
                                   detail: "client=\(resolvedBundleID ?? "unknown") method=\(methodTag)\(selectionDetail) \(detail())",
                                   time: Self.traceDateFormatter.string(from: Date()),
                                   monotonic: DispatchTime.now().uptimeNanoseconds)
        do {
            try LabTraceSpool.append(record)
        } catch {
            NSLog("VieLotus Lab trace spool write failed: %@", String(describing: error))
        }
    }

    @objc private func preferencesDidUpdate() {
        applyPreferences()
    }

    @objc private func externalPreferencesDidUpdate(_ notification: Notification) {
        if let sender = notification.object as? String, sender == Preferences.processNotificationObject {
            applyPreferences()
            return
        }
        Preferences.shared.reload()
        applyPreferences()
    }

    private func applyPreferences() {
        let prefs = Preferences.shared
        if let previousLang = lastAppliedTypingLanguage, previousLang != prefs.desktopTypingLanguage {
            pendingMacroUndo = nil
            if hasActiveMarkedText || engine.isComposing {
                cancelComposition()
            }
            latinSession.reset()
        }
        lastAppliedTypingLanguage = prefs.desktopTypingLanguage
        session.setInputMethod(prefs.inputMethod)
        session.setGrammarProfile(prefs.grammarProfile)
        session.setModernOrthography(prefs.modernOrthography)
        session.setRelaxedCoda(prefs.relaxedCoda)
        session.setQuickTelex(prefs.quickTelex)
        session.setExtendedTelexW(prefs.extendedTelexW)
        session.setGenZMode(prefs.genZMode)
        session.setSmartBilingualEnabled(prefs.smartBilingual)
        session.inlineBilingualEnabled = prefs.smartBilingual
        if let latinLang = prefs.desktopTypingLanguage.latinLanguage {
            latinSession.setLanguage(latinLang)
        } else {
            latinSession.reset()
        }
    }

    override func recognizedEvents(_ sender: Any!) -> Int {
        Int(NSEvent.EventTypeMask.keyDown.rawValue)
    }

    // MARK: - Apple IMKit Standard: Composition Attributes

    /// Returns the preferred visual attributes for marked (composing) text.
    /// IMKInputController calls this when it needs to render the composition region.
    /// Delegates to `MarkedTextStyleResolver` so IMKit attribute queries stay identical to
    /// `setCompositionMarkedText(_:client:replacementRange:resolvedBundleID:)`.
    override func compositionAttributes(at range: NSRange) -> NSMutableDictionary! {
        let prefs = Preferences.shared
        let activeBundleID = lastClientIdentifier?.split(separator: ":").first.map { String($0).lowercased() }
        let userExplicitlyChoseMarkedText =
            prefs.presentationModePreference == .markedText ||
            (activeBundleID != nil && !activeBundleID!.isEmpty && prefs.appModeOverrides[activeBundleID!] == .markedText)
        let attrs = MarkedTextStyleResolver.compositionAttributes(
            userExplicitlyChoseMarkedText: userExplicitlyChoseMarkedText,
            stealthStyle: prefs.stealthMarkedTextStyle
        )
        return NSMutableDictionary(dictionary: attrs)
    }

    override func handle(_ event: NSEvent!, client sender: Any!) -> Bool {
        guard let event, event.type == .keyDown else { return false }
        guard let client = resolveTextClient(sender) else { return false }

        // If Vietnamese is toggled off, pass through all events
        guard Preferences.shared.vietnameseEnabled else { return false }

        // 0. Secure Input / Password Field Protection:
        // When typing in any password field (NSSecureTextField, web password input)
        // or a system-wide secure session (Terminal sudo, Keychain, 1Password),
        // passthrough immediately with zero buffering, zero logging, and zero transformation.
        if isSecureFieldActive() {
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
            }
            return false
        }

        let bundleID = ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier())
        if ClientStallBreaker.shared.isDegraded(bundleIdentifier: bundleID) {
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
            }
            return false
        }
        if Preferences.shared.settingsMenuShortcut.matches(
            keyCode: event.keyCode,
            charactersIgnoringModifiers: event.charactersIgnoringModifiers,
            modifierFlags: event.modifierFlags
        ) {
            if !event.isARepeat {
                openSettings(nil)
            }
            return true
        }
        if Preferences.shared.activeMenuLanguages.count > 1 &&
            Preferences.shared.languageSwitchHotkey.matches(
                keyCode: event.keyCode,
                charactersIgnoringModifiers: event.charactersIgnoringModifiers,
                modifierFlags: event.modifierFlags
            ) {
            if event.isARepeat {
                return true
            }
            if hasActiveMarkedText {
                let pending = composingWord.isEmpty ? session.currentOutput() : composingWord
                if !pending.isEmpty {
                    client.insertText(pending, replacementRange: NSRange(location: NSNotFound, length: 0))
                } else {
                    client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                }
                hasActiveMarkedText = false
            }
            session.reset()
            latinSession.reset()
            editCaretBack = Self.caretDisarmed
            compositionStartLocation = NSNotFound
            virtualCursorLocation = NSNotFound
            let targetBundleID = Preferences.isTrackableAppBundleID(bundleID) ? bundleID : Self.lastExternalAppBundleID
            let nextLang = Preferences.shared.cycleNextLanguage(forBundleID: targetBundleID)
            lastSyncedAppBundleID = targetBundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            applyPreferences()
            LanguageSwitchHUD.shared.show(
                language: nextLang,
                uiLanguage: Preferences.shared.resolvedUILanguage,
                hotkeyHint: Preferences.shared.languageSwitchHotkey.shortBadge
            )
            return true
        }
        traceLab("keyDown", bundleID: bundleID, key: event.charactersIgnoringModifiers ?? "",
                 detail: "keyCode=\(event.keyCode)", selection: client.selectedRange())
        let clientUID = "\(bundleID ?? ""):\(client.clientIdentityToken.debugDescription)"
        if let lastUID = lastClientIdentifier, lastUID != clientUID {
            traceLab("clientSwitch", bundleID: bundleID, detail: "from=\(lastUID) to=\(clientUID) hadMarked=\(hasActiveMarkedText)")
            if hasActiveMarkedText, let priorClient = resolveTextClient(lastActiveClientObject) {
                let pendingText = composingWord.isEmpty ? session.currentOutput() : composingWord
                if !pendingText.isEmpty {
                    priorClient.insertText(pendingText, replacementRange: NSRange(location: NSNotFound, length: 0))
                } else {
                    priorClient.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                }
            }
            session.reset()
            session.clearContext()
            latinSession.reset()
            hasActiveMarkedText = false
            isEditingInTerminalOverlay = false
            precededByTechnicalDelimiter = false
            followsDot = false
            clearPostSpaceRearm()
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            lastCommittedWordLength = 0
            didEditMarkedTextInComposition = false
            explicitRangeDisabledForCurrentFocus = false
            chromiumDirectMismatchCount = 0
            resetSelectionDrift()
            backtickDepth = 0
            machineTypingDetector.reset()
            handleBrowserOmniboxFocusTransition(isBrowser: ClientAdapter.isBrowserApp(bundleIdentifier: bundleID))
        } else if !ClientAdapter.isBrowserApp(bundleIdentifier: bundleID) && Self.isBrowserOmniboxSession {
            clearBrowserOmniboxSession()
        }
        lastClientIdentifier = clientUID
        lastActiveClientObject = sender as AnyObject
        syncPerAppLanguageIfNeeded(bundleID: bundleID)

        let appCategory = ClientAdapter.classify(bundleIdentifier: bundleID)
        let preferences = Preferences.shared
        if session.inputMethod != preferences.inputMethod {
            session.setInputMethod(preferences.inputMethod)
        }
        var presentationMode = ClientAdapter.presentationMode(
            for: appCategory,
            bundleIdentifier: bundleID,
            terminalDirectEnabled: preferences.terminalDirectMode,
            passthroughRemoteApps: preferences.passthroughRemoteApps,
            preference: preferences.presentationModePreference,
            appOverrides: preferences.appModeOverrides
        )
        if (hasActiveMarkedText || (explicitRangeDisabledForCurrentFocus && appCategory == .chromium && !Self.isBrowserOmniboxSession)) &&
            presentationMode == .directReplacement {
            presentationMode = .markedText
        }

        if presentationMode == .passthrough {
            return false
        }

        let rawSelection = client.selectedRange()
        if ClientStallBreaker.shared.isDegraded(bundleIdentifier: bundleID) {
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
            }
            return false
        }
        let selection = effectiveSelection(for: rawSelection)
        if let latinLang = preferences.desktopTypingLanguage.latinLanguage {
            latinSession.setLanguage(latinLang)
            return handleLatinKeystroke(
                event: event,
                client: client,
                selection: selection,
                presentationMode: presentationMode,
                preferences: preferences
            )
        }
        var useVerifiedExplicitRange =
            preferences.experimentalVerifiedExplicitRange &&
            !explicitRangeDisabledForCurrentFocus &&
            appCategory == .chromium &&
            presentationMode == .directReplacement &&
            !Self.isBrowserOmniboxSession
        if !explicitRangeDisabledForCurrentFocus &&
            appCategory == .chromium &&
            presentationMode == .directReplacement &&
            !Self.isBrowserOmniboxSession &&
            lastBackspaceDidNotMoveSelection {
            // Trigger A: Native Backspace did not move reported `selectedRange().location`
            // (hidden-textarea editors such as CodeMirror 5 on w3schools Tryit reset or decouple
            // their hidden `<textarea>` while Chromium's cached `_textSelectionRange` stays frozen).
            // Latch Native Marked Text for the current focus session so Blink's `SetSelectionOffsets`
            // never rejects out-of-bounds explicit ranges and locks out typing.
            traceLab("explicitRangeCircuitBreaker", bundleID: bundleID,
                     detail: "reason=frozenBackspace rawLoc=\(rawSelection.location) drift=\(accumulatedSelectionDrift)",
                     selection: rawSelection)
            explicitRangeDisabledForCurrentFocus = true
            useVerifiedExplicitRange = false
            presentationMode = .markedText
            resetSelectionDrift()
            resetExplicitRangeProbe()
            if engine.isComposing {
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                lastDirectReplacementDelta = 0
            }
        }
        if useVerifiedExplicitRange && explicitRangeAwaitingProbeVerification {
            // Predictive Safety Gate Step 2 (Preventive Pre-Edit Verification):
            // Verify BOTH host caret progression AND returned context (`attributedSubstring`)
            // for the character probed via Path A after a risk boundary BEFORE permitting any
            // Path B explicit-range text replacement.
            let probeStr = explicitRangeProbeChar
            let probeLen = (probeStr as NSString).length
            let expectedLoc = explicitRangeExpectedPostProbeLoc
            resetExplicitRangeProbe()

            let selectionMatches = selection.location != NSNotFound &&
                selection.length == 0 &&
                expectedLoc != NSNotFound &&
                selection.location == expectedLoc &&
                expectedLoc >= probeLen

            let observedAtExpected: String? = (expectedLoc != NSNotFound && expectedLoc >= probeLen)
                ? client.attributedSubstring(from: NSRange(location: expectedLoc - probeLen, length: probeLen))?.string
                : nil
            let expectedProbeConfirmedOnHost = observedAtExpected != nil &&
                !observedAtExpected!.isEmpty &&
                !observedAtExpected!.contains("\u{FFFC}") &&
                observedAtExpected!.precomposedStringWithCanonicalMapping == probeStr.precomposedStringWithCanonicalMapping

            if selectionMatches && expectedProbeConfirmedOnHost {
                let verifiedStart = compositionStartLocation != NSNotFound
                    ? min(compositionStartLocation, expectedLoc - probeLen)
                    : (expectedLoc - probeLen)
                explicitRangeBurstAnchor = verifiedStart
                explicitRangeHighWaterHostSelection = expectedLoc
                explicitRangeCursor = expectedLoc
                explicitRangeLastInsertTimeNs = monotonicClockNanoseconds()
                explicitRangeFirstUnackedTimeNs = 0
                traceLab("explicitRangePredictiveGateOpen", bundleID: bundleID,
                         detail: "anchor=\(verifiedStart) loc=\(expectedLoc) probe='\(probeStr)'",
                         selection: selection)
            } else if !selectionMatches && expectedProbeConfirmedOnHost {
                // Host committed the probed character at `expectedLoc - probeLen`, meaning the user
                // moved focus/caret externally (e.g. mouse click) before key #2 on a healthy host.
                // Reset composition and re-arm the probe at the new caret without latching fallback.
                traceLab("explicitRangeExternalJump", bundleID: bundleID,
                         detail: "reason=postProbeCaretJump expected=\(expectedLoc) actual=\(selection.location) probe='\(probeStr)'",
                         selection: selection)
                armExplicitRangeRiskBoundary()
                if engine.isComposing {
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = NSNotFound
                    compositionStartLocation = NSNotFound
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    lastDirectReplacementDelta = 0
                }
            } else {
                // Host selection diverged/froze (e.g. CodeMirror 5 drained hidden `<textarea>`
                // after Enter) or host context failed to confirm the probed character (e.g.
                // auto-formatting mutation or unverifiable context). Latch Native Marked Text
                // preventively BEFORE issuing any out-of-bounds explicit-range replacement.
                let reason: String
                if !selectionMatches {
                    reason = "selectionDiverged"
                } else if observedAtExpected == nil || observedAtExpected!.isEmpty {
                    reason = "unverifiedContext"
                } else {
                    reason = "contextMismatch"
                }
                traceLab("explicitRangePredictiveGateClosed", bundleID: bundleID,
                         detail: "reason=\(reason) expectedLoc=\(expectedLoc) actualLoc=\(selection.location) expectedChar='\(probeStr)' actualChar='\(observedAtExpected ?? "nil")'",
                         selection: selection)
                explicitRangeDisabledForCurrentFocus = true
                useVerifiedExplicitRange = false
                presentationMode = .markedText
                resetExplicitRangeBurst()

                // Zero-word-loss rescue for drained hidden-textarea editors (CodeMirror 5):
                // If Path A inserted `probeStr` at the drained textarea's true offset (e.g. stale
                // `27` snapped to real `1` with `attributedSubstring(0, 1) == probeStr`), re-anchor
                // composition to that verified offset so key #2 completes the word cleanly.
                let observedAtActual: String? = (selection.location != NSNotFound && selection.length == 0 && selection.location >= probeLen)
                    ? client.attributedSubstring(from: NSRange(location: selection.location - probeLen, length: probeLen))?.string
                    : nil
                let probeFoundAtActualOffset = !selectionMatches &&
                    observedAtActual != nil &&
                    !observedAtActual!.isEmpty &&
                    !observedAtActual!.contains("\u{FFFC}") &&
                    observedAtActual!.precomposedStringWithCanonicalMapping == probeStr.precomposedStringWithCanonicalMapping

                if probeFoundAtActualOffset && engine.isComposing && composingWord == probeStr {
                    compositionStartLocation = selection.location - probeLen
                    virtualCursorLocation = selection.location
                    lastDirectReplacementDelta = 0
                } else if engine.isComposing {
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = NSNotFound
                    compositionStartLocation = NSNotFound
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    lastDirectReplacementDelta = 0
                }
            }
        }
        if useVerifiedExplicitRange && explicitRangeCursor != NSNotFound {
            // Chromium skips synchronous `_textSelectionRange` updates when `insertText` uses
            // an explicit `replacementRange` (`render_widget_host_view_cocoa.mm:3078`). During
            // a continuous forward typing burst, host `selectedRange().location` advances
            // monotonically inside `[explicitRangeBurstAnchor, explicitRangeCursor]` as Blink's
            // async `SelectionChanged` IPCs arrive. Any selection outside that window, backward
            // move below the previously observed high-water mark, non-empty selection, or lag
            // persisting past `explicitRangeStaleSelectionTimeoutNs` disarms the burst cleanly.
            let now = monotonicClockNanoseconds()
            let isBoundaryCommitKey = event.keyCode == 49 || event.keyCode == 36 || event.keyCode == 76 || event.keyCode == 48
            let unackedOrigin = explicitRangeFirstUnackedTimeNs > 0 ? explicitRangeFirstUnackedTimeNs : explicitRangeLastInsertTimeNs
            let isStaleTimeout = !(engine.isComposing && isBoundaryCommitKey) &&
                unackedOrigin > 0 &&
                now > unackedOrigin &&
                (now - unackedOrigin) > Self.explicitRangeStaleSelectionTimeoutNs
            if selection.location == NSNotFound || selection.length > 0 {
                armExplicitRangeRiskBoundary()
                if engine.isComposing {
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = NSNotFound
                    compositionStartLocation = NSNotFound
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    lastDirectReplacementDelta = 0
                }
            } else if selection.location == explicitRangeCursor {
                explicitRangeBurstAnchor = selection.location
                explicitRangeHighWaterHostSelection = selection.location
                explicitRangeFirstUnackedTimeNs = 0
            } else {
                let minAnchor = explicitRangeBurstAnchor != NSNotFound ? explicitRangeBurstAnchor : 0
                let movedBackwardBelowHighWater = explicitRangeHighWaterHostSelection != NSNotFound &&
                    selection.location < explicitRangeHighWaterHostSelection
                let jumpedOutsideWindow = selection.location < minAnchor || selection.location > explicitRangeCursor
                if jumpedOutsideWindow || movedBackwardBelowHighWater || isStaleTimeout {
                    let reason = jumpedOutsideWindow
                        ? "outsideWindow"
                        : (movedBackwardBelowHighWater ? "backwardJump" : "staleTimeout")
                    if !jumpedOutsideWindow && !movedBackwardBelowHighWater && isStaleTimeout {
                        // Trigger B: Host `selectedRange()` remained frozen past 350ms despite explicit
                        // `insertText` calls (e.g. Blink `SetSelectionOffsets` rejected out-of-bounds
                        // ranges after CodeMirror 5 drained its hidden `<textarea>`). Switch this focus
                        // session to Native Marked Text (`NSNotFound`) to restore typing immediately.
                        traceLab("explicitRangeCircuitBreaker", bundleID: bundleID,
                                 detail: "reason=staleTimeout anchor=\(minAnchor) highWater=\(explicitRangeHighWaterHostSelection) cursor=\(explicitRangeCursor) actual=\(selection.location) output=\(composingWord)",
                                 selection: selection)
                        explicitRangeDisabledForCurrentFocus = true
                        useVerifiedExplicitRange = false
                        presentationMode = .markedText
                        resetExplicitRangeBurst()
                        resetExplicitRangeProbe()
                    } else {
                        traceLab("explicitRangeExternalJump", bundleID: bundleID,
                                 detail: "reason=\(reason) anchor=\(minAnchor) highWater=\(explicitRangeHighWaterHostSelection) cursor=\(explicitRangeCursor) actual=\(selection.location) output=\(composingWord)",
                                 selection: selection)
                        armExplicitRangeRiskBoundary()
                    }
                    if engine.isComposing {
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        editCaretBack = Self.caretDisarmed
                        virtualCursorLocation = NSNotFound
                        compositionStartLocation = NSNotFound
                        lastCommittedWordStartLocation = NSNotFound
                        lastCommittedWordLength = 0
                        lastDirectReplacementDelta = 0
                    }
                } else {
                    if explicitRangeHighWaterHostSelection == NSNotFound || selection.location > explicitRangeHighWaterHostSelection {
                        explicitRangeHighWaterHostSelection = selection.location
                        explicitRangeFirstUnackedTimeNs = now
                    }
                }
            }
        }
        var detectedDirectReplacementDesync = false
        let hadMidCompositionValidCursor = engine.isComposing && virtualCursorLocation != NSNotFound
        if !Self.isBrowserOmniboxSession,
           !useVerifiedExplicitRange,
           (presentationMode == .terminalDirect || presentationMode == .directReplacement),
           engine.isComposing,
           virtualCursorLocation != NSNotFound,
           selection.location != NSNotFound,
           selection.location != virtualCursorLocation {
            let composingLen = (composingWord as NSString).length
            let cursorEval = DirectReplacementGuard.evaluateCursorState(
                selection: selection,
                virtualCursorLocation: virtualCursorLocation,
                compositionStartLocation: compositionStartLocation,
                composingWordUTF16Length: composingLen,
                lastReplacementLength: presentationMode == .directReplacement ? lastDirectReplacementDelta : 0
            )
            
            func latchFrozenChromiumIfNeeded(_ sourceCase: String) -> Bool {
                guard appCategory == .chromium &&
                      presentationMode == .directReplacement &&
                      !Self.isBrowserOmniboxSession else {
                    return false
                }
                var sawSentinelOrEmptyHost = false
                if selection.location > 0 {
                    let probeLen = min(2, selection.location)
                    let probeRange = NSRange(location: selection.location - probeLen, length: probeLen)
                    let probeStr = client.attributedSubstring(from: probeRange)?.string
                    sawSentinelOrEmptyHost = (probeStr == nil || probeStr!.isEmpty || probeStr!.contains("\u{200B}"))
                }
                if sawSentinelOrEmptyHost || (chromiumDirectMismatchCount + 1 >= 2) {
                    traceLab("explicitRangeCircuitBreaker", bundleID: bundleID,
                             detail: "reason=frozenCursor_\(sourceCase) sentinel=\(sawSentinelOrEmptyHost) expected=\(virtualCursorLocation) actual=\(selection.location) output=\(composingWord)",
                             selection: selection)
                    explicitRangeDisabledForCurrentFocus = true
                    chromiumDirectMismatchCount = 0
                    presentationMode = .markedText
                    resetSelectionDrift()
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = NSNotFound
                    compositionStartLocation = NSNotFound
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    lastDirectReplacementDelta = 0
                    return true
                }
                chromiumDirectMismatchCount += 1
                return false
            }

            switch cursorEval {
            case .prefixRetained(let charsDeleted):
                let remainingCount = composingLen - charsDeleted
                let remainingText = (composingWord as NSString).substring(to: remainingCount)
                let expectedDeletedSuffix = (composingWord as NSString).substring(from: remainingCount)
                let didMoveCaretIntoMiddle: Bool = {
                    guard presentationMode == .directReplacement,
                          selection.location != NSNotFound,
                          charsDeleted > 0 else {
                        return false
                    }
                    let afterCursorRange = NSRange(location: selection.location, length: charsDeleted)
                    guard let afterText = client.attributedSubstring(from: afterCursorRange)?.string,
                          !afterText.isEmpty else {
                        return false
                    }
                    return afterText.precomposedStringWithCanonicalMapping == expectedDeletedSuffix.precomposedStringWithCanonicalMapping
                }()
                if didMoveCaretIntoMiddle {
                    traceLab("midWordCaretMove", bundleID: bundleID,
                             detail: "prefix='\(remainingText)' suffix='\(expectedDeletedSuffix)'",
                             selection: selection)
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = NSNotFound
                    compositionStartLocation = NSNotFound
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    lastDirectReplacementDelta = 0
                    break
                }
                if latchFrozenChromiumIfNeeded("prefixRetained") {
                    break
                }
                
                // Rewind the engine to match the remaining prefix on screen
                var rewound = false
                while engine.isComposing && (engine.currentOutput() as NSString).length > remainingCount {
                    _ = engine.backspace()
                    if !rawWord.isEmpty {
                        rawWord.removeLast()
                    }
                }
                
                let currentOut = engine.currentOutput()
                if (currentOut as NSString).length == remainingCount &&
                   currentOut.unicodeScalars.elementsEqual(remainingText.unicodeScalars) {
                    rewound = true
                    composingWord = remainingText
                    rawWord = engine.rawString()
                    virtualCursorLocation = selection.location
                    if compositionStartLocation != NSNotFound {
                        compositionStartLocation = selection.location - remainingCount
                    }
                }
                
                if !rewound {
                    session.setCompositionPrefix(remainingText)
                    virtualCursorLocation = selection.location
                    if compositionStartLocation != NSNotFound {
                        compositionStartLocation = selection.location - remainingCount
                    }
                }
                lastDirectReplacementDelta = 0
                
                traceLab("prefixRetained", bundleID: bundleID,
                         detail: "remaining='\(remainingText)' raw='\(rawWord)' deleted=\(charsDeleted)",
                         selection: selection)
            case .compositionCleared:
                if latchFrozenChromiumIfNeeded("prefixCleared") {
                    break
                }
                traceLab("prefixCleared", bundleID: bundleID,
                         detail: "deleted=\(composingLen) output=\(composingWord)",
                         selection: selection)
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                lastDirectReplacementDelta = 0
            case .ignoredReplacementFallbackToMarkedText:
                detectedDirectReplacementDesync = true
                traceLab("ignoredReplacementFallback", bundleID: bundleID,
                         detail: "expected=\(virtualCursorLocation) actual=\(selection.location) delta=\(lastDirectReplacementDelta) output=\(composingWord)",
                         selection: selection)
                if appCategory == .chromium && presentationMode == .directReplacement && !Self.isBrowserOmniboxSession {
                    explicitRangeDisabledForCurrentFocus = true
                    chromiumDirectMismatchCount = 0
                    presentationMode = .markedText
                    resetSelectionDrift()
                }
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastDirectReplacementDelta = 0
            case .invalidSelectionFallbackToMarkedText:
                traceLab("terminalCaretMismatch", bundleID: bundleID,
                         detail: "expected=\(virtualCursorLocation) actual=\(selection.location) output=\(composingWord)",
                         selection: selection)
                if appCategory == .chromium && presentationMode == .directReplacement && !Self.isBrowserOmniboxSession {
                    explicitRangeDisabledForCurrentFocus = true
                    chromiumDirectMismatchCount = 0
                    presentationMode = .markedText
                    resetSelectionDrift()
                }
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastDirectReplacementDelta = 0
            case .externalCursorJumpResetSession, .inSync:
                traceLab("terminalCaretMismatch", bundleID: bundleID,
                         detail: "expected=\(virtualCursorLocation) actual=\(selection.location) output=\(composingWord)",
                         selection: selection)
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastDirectReplacementDelta = 0
            }
        } else if !Self.isBrowserOmniboxSession,
                  !useVerifiedExplicitRange,
                  appCategory == .chromium,
                  presentationMode == .directReplacement,
                  engine.isComposing,
                  virtualCursorLocation != NSNotFound,
                  selection.location == virtualCursorLocation {
            chromiumDirectMismatchCount = 0
        }

        if !Self.isBrowserOmniboxSession &&
            presentationMode == .directReplacement &&
            ClientAdapter.allowsDynamicMarkedTextFallback(
                bundleIdentifier: bundleID,
                preference: preferences.presentationModePreference,
                appOverrides: preferences.appModeOverrides
            ) {
            var shouldFallback = false
            var shouldPinBundleToMarkedText = false
            if selection.location == NSNotFound {
                shouldFallback = true
                // Only pin the entire app bundle to .markedText if the host dropped its cursor
                // mid-composition after previously reporting a valid cursor. If selection is
                // NSNotFound before composition starts (e.g. a web canvas in Safari while native
                // Safari fields support directReplacement), fall back for the current word only.
                shouldPinBundleToMarkedText = hadMidCompositionValidCursor
                if hadMidCompositionValidCursor {
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = NSNotFound
                    compositionStartLocation = NSNotFound
                    lastDirectReplacementDelta = 0
                }
                DiagnosticLogger.shared.logEvent("FALLBACK_TO_MARKED_TEXT", app: bundleID, detail: "selection=NSNotFound pinApp=\(shouldPinBundleToMarkedText)")
            } else if detectedDirectReplacementDesync {
                shouldFallback = true
                shouldPinBundleToMarkedText = true
                DiagnosticLogger.shared.logEvent("FALLBACK_TO_MARKED_TEXT_RANGE_DESYNC", app: bundleID, detail: "actual=\(selection.location)")
            }

            if shouldFallback {
                if shouldPinBundleToMarkedText, let id = bundleID {
                    ClientAdapter.forceMarkedText(for: id)
                }
                presentationMode = .markedText
            }
        } else if !Self.isBrowserOmniboxSession,
                  presentationMode == .markedText,
                  engine.isComposing,
                  !isEditingInTerminalOverlay,
                  rawSelection.location != NSNotFound,
                  rawSelection.length == 0,
                  virtualCursorLocation != NSNotFound,
                  selection.location != virtualCursorLocation {
            let markedClearedExternally = !hasActiveMarkedText || client.markedRange().location == NSNotFound
            if markedClearedExternally {
                traceLab("markedTextCaretDesyncReset", bundleID: bundleID,
                         detail: "expected=\(virtualCursorLocation) actual=\(selection.location)",
                         selection: selection)
                engine.reset()
                engine.clearHistory()
                composingWord = ""
                rawWord = ""
                hasActiveMarkedText = false
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                resetSelectionDrift()
            }
        }

        let keyCode = event.keyCode
        let rawModifiers = event.modifierFlags
        let chordModifiers = rawModifiers.intersection([.command, .control, .option, .shift])
        let nonShiftModifiers = rawModifiers.intersection([.command, .control, .option])

        // Any key other than plain Backspace immediately disarms 1-key Vietnamese macro undo.
        if keyCode != 51 || !nonShiftModifiers.isEmpty {
            pendingMacroUndo = nil
        }

        // Handle Escape: cancel composition
        if keyCode == 53 { // ESC
            clearPostSpaceRearm()
            precededByTechnicalDelimiter = false
            followsDot = false
            session.precededByLeadingSlash = false
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            if Self.isBrowserOmniboxSession {
                clearBrowserOmniboxSession()
                cancelComposition()
                rawWord = ""
                return false
            }
            if engine.isComposing {
                let hadActiveMarkedText = hasActiveMarkedText
                cancelComposition()
                rawWord = ""
                if presentationMode == .markedText {
                    client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                }
                if presentationMode == .markedText && hadActiveMarkedText && appCategory != .overlay {
                    return true
                }
                return false
            }
            return false
        }

        // Handle Backspace with modifiers (Cmd+Backspace, Option+Backspace, Ctrl+Backspace)
        if keyCode == 51 && !nonShiftModifiers.isEmpty {
            clearPostSpaceRearm()
            engine.reset()
            composingWord = ""
            rawWord = ""
            precededByTechnicalDelimiter = false
            followsDot = false
            session.precededByLeadingSlash = false
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            if presentationMode == .markedText && hasActiveMarkedText {
                client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                hasActiveMarkedText = false
            }
            return false // Let macOS / shell perform line or word deletion natively
        }

        // Handle Forward Delete (keyCode 117)
        if keyCode == 117 {
            clearPostSpaceRearm()
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            if engine.isComposing {
                if presentationMode == .terminalDirect || Self.isBrowserOmniboxSession {
                    cancelComposition()
                } else {
                    commitComposition(client)
                }
            }
            return false
        }

        // Non-shift modifier shortcuts (Cmd, Ctrl, Option)
        if !nonShiftModifiers.isEmpty {
            let isCommandOnly = rawModifiers.contains(.command) &&
                !rawModifiers.contains(.control) &&
                !rawModifiers.contains(.option)
            let shortcutKind: MacCommandShortcutKind = isCommandOnly
                ? InputSourceStatus.classifyCommandShortcut(
                    charactersIgnoringModifiers: event.charactersIgnoringModifiers,
                    fallbackKeyCode: keyCode
                )
                : .other
            let isBrowserOmniboxShortcut = ClientAdapter.isBrowserApp(bundleIdentifier: bundleID) &&
                shortcutKind == .browserOmnibox
            let isBrowserOmniboxPreservingShortcut = ClientAdapter.isBrowserApp(bundleIdentifier: bundleID) &&
                shortcutKind == .browserOmniboxPreserving

            if presentationMode == .terminalDirect {
                // In terminal direct mode, control keys (Ctrl+C, Ctrl+D, Ctrl+Z, Ctrl+L,
                // Ctrl+U, Ctrl+W, Ctrl+K, Ctrl+A, Ctrl+E, etc.) and shortcuts (Cmd+C, Option+...)
                // are signals, process controls, or navigation shortcuts.
                // Cancel composition immediately without emitting characters or polluting the history ring.
                cancelComposition()
                clearBrowserOmniboxSession()
                return false
            } else {
                let isDocumentMutatingShortcut = shortcutKind == .documentMutating
                if engine.isComposing {
                    if (Self.isBrowserOmniboxSession || isDocumentMutatingShortcut) && !hasActiveMarkedText {
                        cancelComposition()
                    } else {
                        commitComposition(client)
                    }
                }
                if isDocumentMutatingShortcut {
                    engine.clearHistory()
                    session.clearContext()
                }
                if isBrowserOmniboxShortcut {
                    armBrowserOmniboxSession(awaitingFocusTransfer: true)
                    traceLab("omniboxShortcut", bundleID: bundleID, key: event.charactersIgnoringModifiers ?? "",
                             detail: "keyCode=\(keyCode)", selection: rawSelection)
                } else if !isBrowserOmniboxPreservingShortcut {
                    clearBrowserOmniboxSession()
                }
                clearPostSpaceRearm()
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                resetSelectionDrift()
                return false
            }
        }

        // Handle Shift + Cursor Movement (Selection shortcuts)
        if chordModifiers.contains(.shift) && isCursorMovementKey(keyCode) {
            clearPostSpaceRearm()
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            if engine.isComposing {
                if presentationMode == .terminalDirect || (Self.isBrowserOmniboxSession && !hasActiveMarkedText) {
                    cancelComposition()
                } else {
                    commitComposition(client)
                }
            }
            return false
        }

        // Handle Backspace: keyCode 51 (plain Backspace)
        if keyCode == 51 {
            return handleBackspace(client: client, selection: selection, rawSelection: rawSelection, bundleID: bundleID, presentationMode: presentationMode, isRepeat: event.isARepeat)
        }

        // Handle Return / Enter (keyCode 36, 76)
        if keyCode == 36 || keyCode == 76 {
            clearPostSpaceRearm()
            defer {
                precededByTechnicalDelimiter = false
                followsDot = false
                session.precededByLeadingSlash = false
            }
            if Self.isBrowserOmniboxSession || hasActiveOmniboxAutocompleteTail(client: client, bundleID: bundleID, rawSelection: rawSelection) {
                clearBrowserOmniboxSession()
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                resetSelectionDrift()
                backtickDepth = 0
                hasActiveMarkedText = false
                traceLab("omniboxEnterPassthrough", bundleID: bundleID, key: "Enter",
                         detail: "preserved omnibox URL/autocomplete", selection: rawSelection)
                return false
            }
            if engine.isComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
            }
            session.clearContext()
            engine.reset()
            composingWord = ""
            rawWord = ""
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            backtickDepth = 0
            return false
        }

        // Handle Tab (keyCode 48)
        if keyCode == 48 {
            clearPostSpaceRearm()
            defer {
                precededByTechnicalDelimiter = false
                followsDot = false
                session.precededByLeadingSlash = false
            }
            if Self.isBrowserOmniboxSession || hasActiveOmniboxAutocompleteTail(client: client, bundleID: bundleID, rawSelection: rawSelection) {
                clearBrowserOmniboxSession()
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                resetSelectionDrift()
                hasActiveMarkedText = false
                return false
            }
            if engine.isComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
            }
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            return false
        }

        // Handle Plain Arrow & Navigation keys (no modifiers)
        if isCursorMovementKey(keyCode) {
            clearPostSpaceRearm()
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            if Self.isBrowserOmniboxSession {
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                hasActiveMarkedText = false
                return false
            }
        }
        if keyCode == 123 { // Plain Left arrow
            if engine.isComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
            }
            if editCaretBack >= -1 {
                editCaretBack += 1
            }
            return false
        }
        if keyCode == 124 { // Plain Right arrow
            if engine.isComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
            }
            if editCaretBack >= 0 {
                editCaretBack -= 1
            } else {
                editCaretBack = Self.caretDisarmed
            }
            return false
        }
        if keyCode == 125 || keyCode == 126 { // Down / Up arrow
            editCaretBack = Self.caretDisarmed
            if engine.isComposing {
                if presentationMode == .terminalDirect {
                    cancelComposition()
                } else {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
            }
            return false
        }
        if keyCode == 115 || keyCode == 119 || keyCode == 116 || keyCode == 121 { // Home, End, PgUp, PgDn
            editCaretBack = Self.caretDisarmed
            if engine.isComposing {
                if presentationMode == .terminalDirect {
                    cancelComposition()
                } else {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
            }
            return false
        }

        // Handle Function keys (F1-F20), JIS Eisu/Kana layout switch keys (102/104),
        // Unicode Private Use Area (0xF700...0xF8FF), and ASCII control characters (< 0x20)
        let firstCharCandidate = event.characters?.first
        let isPUAOrFunctionKey: Bool = {
            if isFunctionKey(keyCode) || InputSourceStatus.isMacOSLayoutSwitchKey(keyCode: keyCode) { return true }
            if let firstCharCandidate, let scalar = firstCharCandidate.unicodeScalars.first {
                if (0xF700...0xF8FF).contains(scalar.value) { return true }
                if let ascii = firstCharCandidate.asciiValue, ascii < 0x20 { return true }
            }
            return false
        }()

        if isPUAOrFunctionKey {
            editCaretBack = Self.caretDisarmed
            armExplicitRangeRiskBoundary()
            if engine.isComposing {
                if presentationMode == .terminalDirect || (Self.isBrowserOmniboxSession && !hasActiveMarkedText) {
                    cancelComposition()
                } else {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
            }
            return false
        }

        // Printable characters (empty string occurs on dead-key press on EU / US-Intl layouts)
        guard let characters = event.characters, let firstChar = characters.first else {
            if engine.isComposing {
                editCaretBack = Self.caretDisarmed
                armExplicitRangeRiskBoundary()
                if presentationMode == .terminalDirect || (Self.isBrowserOmniboxSession && !hasActiveMarkedText) {
                    cancelComposition()
                } else {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
            }
            return false
        }

        // Multi-character dead-key fallback sequences (e.g., dead acute + non-combining consonant):
        // commit any active composition cleanly and let macOS emit the full sequence natively.
        if characters.count > 1 {
            clearBrowserOmniboxSession()
            editCaretBack = Self.caretDisarmed
            armExplicitRangeRiskBoundary()
            if engine.isComposing {
                if presentationMode == .terminalDirect || (Self.isBrowserOmniboxSession && !hasActiveMarkedText) {
                    cancelComposition()
                } else {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
            }
            precededByTechnicalDelimiter = false
            followsDot = false
            return false
        }

        // Developer Context-Aware Mode (Markdown inline code & blocks)
        if Preferences.shared.developerMode {
            if firstChar == "`" {
                if engine.isComposing {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
                armExplicitRangeRiskBoundary()
                backtickDepth += 1
                return false
            }
            // Any non-backtick character after backtick(s) — check if we're inside
            if backtickDepth % 2 != 0 {
                return false // Bypass Vietnamese composition inside backticks
            }
            // Even backtickDepth means we closed a backtick pair — reset depth
            if backtickDepth > 0 {
                backtickDepth = 0
            }
        }

        // Space key: commit current word and pass through
        if firstChar == " " {
            clearPostSpaceRearm()
            clearBrowserOmniboxSession()
            let isSpaceOverUserSelection = selection.location != NSNotFound &&
                selection.length > 0 &&
                !hasActiveOmniboxAutocompleteTail(client: client, bundleID: bundleID, rawSelection: rawSelection) &&
                !isActiveMarkedClauseSelection(client: client, presentationMode: presentationMode, rawSelection: rawSelection)
            if isSpaceOverUserSelection {
                engine.reset()
                engine.clearHistory()
                composingWord = ""
                rawWord = ""
                hasActiveMarkedText = false
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                precededByTechnicalDelimiter = false
                followsDot = false
                session.precededByLeadingSlash = false
                resetSelectionDrift()
                lastIdleBoundaryEndLocation = selection.location + 1
                return false
            }
            let wasComposingBeforeSpace = engine.isComposing
            let explicitSpaceLoc: Int = {
                if wasComposingBeforeSpace && virtualCursorLocation != NSNotFound {
                    return virtualCursorLocation
                }
                if explicitRangeCursor != NSNotFound {
                    return explicitRangeCursor
                }
                return selection.location
            }()
            DiagnosticLogger.shared.logEvent("SPACE", app: bundleID, detail: "wasComposing=\(wasComposingBeforeSpace) outUTF16=\(engine.currentOutput().utf16.count)")
            var restored = false
            if wasComposingBeforeSpace {
                restored = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection, suffixChar: " ")
            }
            precededByTechnicalDelimiter = false
            followsDot = false
            session.precededByLeadingSlash = false
            if useVerifiedExplicitRange && !explicitRangeNeedsPostBoundaryProbe && !restored && explicitSpaceLoc != NSNotFound {
                let spaceRange = NSRange(location: explicitSpaceLoc, length: 0)
                client.insertText(" ", replacementRange: spaceRange)
                recordExplicitRangeCommit(startLocation: explicitSpaceLoc, newEndLocation: explicitSpaceLoc + 1, observedHostLocation: selection.location)
                lastIdleBoundaryEndLocation = explicitSpaceLoc + 1
                editCaretBack = wasComposingBeforeSpace ? -1 : Self.caretDisarmed
                traceLab("verifiedExplicitSpace", bundleID: bundleID, key: "Space",
                         detail: "range=\(spaceRange.location),0 restored=false cursor=\(explicitRangeCursor)",
                         selection: client.selectedRange())
                return true
            }
            traceLab("space", bundleID: bundleID, key: "Space", detail: "restored=\(restored)",
                     selection: client.selectedRange())
            editCaretBack = wasComposingBeforeSpace ? -1 : Self.caretDisarmed
            recordPostBoundaryCaretLocation(
                wasComposingBeforeBoundary: wasComposingBeforeSpace,
                selectionBeforeBoundary: selection,
                boundaryChar: " "
            )
            if restored {
                return true
            }
            return false
        }

        // Punctuation and symbols: commit current word and pass through
        if firstChar.isPunctuation || firstChar.isSymbol {
            clearPostSpaceRearm()
            DiagnosticLogger.shared.logEvent("PUNCT", app: bundleID, detail: "wasComposing=\(engine.isComposing)")
            if Self.isBrowserOmniboxSession && isURLContinuationPunctuation(firstChar) {
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                hasActiveMarkedText = false
                precededByTechnicalDelimiter = MacroEngine.isTechnicalDelimiter(firstChar)
                followsDot = firstChar == "."
                session.precededByLeadingSlash = (firstChar == "/")
                traceLab("omniboxURLPunct", bundleID: bundleID, key: String(firstChar),
                         detail: "continue omnibox URL session", selection: rawSelection)
                return false
            }
            clearBrowserOmniboxSession()
            editCaretBack = Self.caretDisarmed
            let wasComposingBeforePunct = engine.isComposing
            let explicitPunctLoc: Int = {
                if wasComposingBeforePunct && virtualCursorLocation != NSNotFound {
                    return virtualCursorLocation
                }
                if explicitRangeCursor != NSNotFound {
                    return explicitRangeCursor
                }
                return selection.location
            }()
            let wasInLeadingSlash = session.precededByLeadingSlash
            var restored = false
            if wasComposingBeforePunct {
                restored = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection, suffixChar: firstChar)
            }
            precededByTechnicalDelimiter = MacroEngine.isTechnicalDelimiter(firstChar)
            followsDot = firstChar == "."
            session.precededByLeadingSlash = wasComposingBeforePunct ? (firstChar == "/" && wasInLeadingSlash) : (firstChar == "/")
            if useVerifiedExplicitRange && !explicitRangeNeedsPostBoundaryProbe && !restored && explicitPunctLoc != NSNotFound {
                let punctStr = String(firstChar)
                let punctLen = punctStr.utf16.count
                client.insertText(punctStr, replacementRange: NSRange(location: explicitPunctLoc, length: 0))
                recordExplicitRangeCommit(startLocation: explicitPunctLoc, newEndLocation: explicitPunctLoc + punctLen, observedHostLocation: selection.location)
                lastIdleBoundaryEndLocation = explicitPunctLoc + punctLen
                traceLab("verifiedExplicitPunct", bundleID: bundleID, key: punctStr,
                         detail: "range=\(explicitPunctLoc),0 cursor=\(explicitRangeCursor)",
                         selection: client.selectedRange())
                return true
            }
            recordPostBoundaryCaretLocation(
                wasComposingBeforeBoundary: wasComposingBeforePunct,
                selectionBeforeBoundary: selection,
                boundaryChar: firstChar
            )
            if restored {
                return true
            }
            return false
        }

        // Numbers (0-9):
        // - In Telex mode, digits are never diacritic keys.
        // - In VNI mode:
        //   (a) Leading digits when not composing (`123ĐatTP`, `123đồng`, `100đ`) must be word boundaries so they never start a literal-locked composition.
        //   (b) Numpad digits (`event.modifierFlags.contains(.numericPad)`) always commit and insert literal digits (`Đạt` + Numpad `1` -> `Đạt1`).
        let isVniMode = Preferences.shared.inputMethod == .vni
        let isNumpadDigit = firstChar.isNumber && event.modifierFlags.contains(.numericPad)
        let isIdleVniLeadingDigit = firstChar.isNumber && isVniMode && !engine.isComposing && (editCaretBack < 0 || engine.lastCommittedWord == nil)
        let isDigitBoundary = firstChar.isNumber && (!isVniMode || isNumpadDigit || isIdleVniLeadingDigit)
        if isDigitBoundary {
            DiagnosticLogger.shared.logEvent("DIGIT", app: bundleID, detail: "wasComposing=\(engine.isComposing)")
            let armVniStrayDigitAfterSpace =
                isVniMode &&
                isIdleVniLeadingDigit &&
                !isNumpadDigit &&
                editCaretBack == -1 &&
                !Self.isBrowserOmniboxSession &&
                engine.lastCommittedWord != nil
            clearPostSpaceRearm()
            if Self.isBrowserOmniboxSession {
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                hasActiveMarkedText = false
                precededByTechnicalDelimiter = !isVniMode
                followsDot = false
                return false
            }
            editCaretBack = Self.caretDisarmed
            if armVniStrayDigitAfterSpace {
                rearmSpaceOnNextIdleBackspace = true
            }
            let wasComposingBeforeDigit = engine.isComposing
            var restored = false
            if wasComposingBeforeDigit {
                restored = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection, suffixChar: firstChar)
            }
            precededByTechnicalDelimiter = !isVniMode
            followsDot = false
            armExplicitRangeRiskBoundary()
            recordPostBoundaryCaretLocation(
                wasComposingBeforeBoundary: wasComposingBeforeDigit,
                selectionBeforeBoundary: selection,
                boundaryChar: firstChar
            )
            if restored {
                return true
            }
            return false
        }

        // Non-ASCII printable letters/characters (e.g., European layout keys ä/ö/ü/ß/é/è/à/ù/ç/ñ,
        // CJK characters, or dead-key composed output): commit active Vietnamese word cleanly and
        // pass through natively instead of routing through ASCII Telex/VNI composition.
        if !firstChar.isASCII {
            clearPostSpaceRearm()
            clearBrowserOmniboxSession()
            editCaretBack = Self.caretDisarmed
            let wasComposingBeforeNonASCII = engine.isComposing
            var restored = false
            if wasComposingBeforeNonASCII {
                restored = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection, suffixChar: firstChar)
            }
            precededByTechnicalDelimiter = false
            followsDot = false
            armExplicitRangeRiskBoundary()
            recordPostBoundaryCaretLocation(
                wasComposingBeforeBoundary: wasComposingBeforeNonASCII,
                selectionBeforeBoundary: selection,
                boundaryChar: firstChar
            )
            if restored {
                return true
            }
            return false
        }

        DiagnosticLogger.shared.logEvent("KEY_EVENT", app: bundleID, detail: "mode=\(presentationMode) wasComposing=\(engine.isComposing) sel=\(selection.location),\(selection.length)")

        // Synthetic Machine-Typing Guard (AI Computer-Use Agents, Barcode Scanners, Text Expanders):
        // Bypass composition when 6+ consecutive non-repeat keystrokes arrive at < 12ms on both
        // hardware and monotonic clocks. Exempt VieLotusLab diagnostic trace sessions.
        let isLabSession = labTraceID != nil || (bundleID?.lowercased().hasPrefix(Self.labBundlePrefix) ?? false)
        if !isLabSession && machineTypingDetector.observe(
            eventTimestampSeconds: event.timestamp,
            arrivalNanoseconds: monotonicClockNanoseconds(),
            isRepeat: event.isARepeat
        ) {
            if engine.isComposing {
                let restoredRaw = rawWord
                let priorComposing = composingWord
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                let startLoc = compositionStartLocation
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                if !restoredRaw.isEmpty && priorComposing != restoredRaw {
                    if hasActiveMarkedText {
                        client.insertText(restoredRaw + String(firstChar), replacementRange: NSRange(location: NSNotFound, length: 0))
                        hasActiveMarkedText = false
                        return true
                    } else if startLoc != NSNotFound {
                        let priorLen = (priorComposing as NSString).length
                        client.insertText(restoredRaw + String(firstChar), replacementRange: NSRange(location: startLoc, length: priorLen))
                        return true
                    }
                } else if hasActiveMarkedText {
                    client.insertText(priorComposing, replacementRange: NSRange(location: NSNotFound, length: 0))
                    hasActiveMarkedText = false
                }
            }
            return false
        }

        // Guard #1 & Guard #2: Browser Address Bar (Omnibox) URL & Inline Autocomplete Detection.
        // Only queries `client.attributedSubstring` when `rawSelection.length > 0` in a browser app,
        // ensuring zero IPC overhead during normal typing on web pages (`rawSelection.length == 0`).
        var isOmniboxAutocompleteSelection = false
        var isBrowserInlineTailSelection = false
        let isExcelApp = ClientAdapter.isExcelApp(bundleIdentifier: bundleID)
        if ClientAdapter.isBrowserApp(bundleIdentifier: bundleID),
           rawSelection.location != NSNotFound,
           rawSelection.length > 0 {
            let clampedLen = min(rawSelection.length, 512)
            let selectedText = client.attributedSubstring(from: NSRange(location: rawSelection.location, length: clampedLen))?.string ?? ""
            let expectedCaretEnd = (compositionStartLocation != NSNotFound ? compositionStartLocation : 0) + (composingWord as NSString).length
            if rawSelection.location == 0 && !engine.isComposing && ClientAdapter.isHighlightedURLOrDomain(selectedText) {
                armBrowserOmniboxSession(awaitingFocusTransfer: false)
                traceLab("omniboxHighlightedURL", bundleID: bundleID, key: String(firstChar),
                         detail: "selectedURL=\(selectedText)", selection: rawSelection)
            } else if rawSelection.location > 0 &&
                      (Self.isBrowserOmniboxSession || compositionStartLocation == 0 || rawSelection.location == (composingWord as NSString).length || (engine.isComposing && rawSelection.location == expectedCaretEnd)) {
                if ClientAdapter.isInlineURLAutocompleteTail(selectedText) {
                    armBrowserOmniboxSession(awaitingFocusTransfer: false)
                    isOmniboxAutocompleteSelection = true
                    isBrowserInlineTailSelection = true
                    traceLab("omniboxInlineTail", bundleID: bundleID, key: String(firstChar),
                             detail: "tail=\(selectedText)", selection: rawSelection)
                } else if engine.isComposing && rawSelection.location == expectedCaretEnd {
                    isBrowserInlineTailSelection = true
                }
            }
        } else if isExcelApp,
                  rawSelection.location != NSNotFound,
                  rawSelection.length > 0 {
            let expectedCaretEnd = (compositionStartLocation != NSNotFound ? compositionStartLocation : 0) + (composingWord as NSString).length
            let firstCharLen = String(firstChar).utf16.count
            if (engine.isComposing && rawSelection.location == expectedCaretEnd) ||
               (!engine.isComposing && rawSelection.location == firstCharLen) {
                isBrowserInlineTailSelection = true
            }
        }

        clearBrowserOmniboxSessionIfNonURLCaret(client: client, rawSelection: rawSelection)

        // Typing over an active selection replaces the selection (except when the selection is a browser inline autocomplete tail)
        let isUserSelection = !isOmniboxAutocompleteSelection &&
            !isBrowserInlineTailSelection &&
            selection.location != NSNotFound && selection.length > 0 &&
            !isActiveMarkedClauseSelection(client: client, presentationMode: presentationMode, rawSelection: rawSelection)
        if isUserSelection {
            clearPostSpaceRearm()
            engine.reset()
            engine.clearHistory()
            composingWord = ""
            rawWord = ""
            hasActiveMarkedText = false
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            lastCommittedWordLength = 0
            resetSelectionDrift()
        }

        // In Terminal Direct mode (e.g. macOS Terminal.app), plain Backspace while !engine.isComposing
        // is handled directly by the terminal PTY without routing keyCode=51 through IMKInputController.
        // Detect if the user deleted the trailing Space (or part of the committed word) via rawSelection.location.
        if presentationMode == .terminalDirect && !engine.isComposing && editCaretBack == -1 &&
           lastCommittedWordStartLocation != NSNotFound && lastCommittedWordLength > 0 &&
           rawSelection.location != NSNotFound {
            let wordEnd = lastCommittedWordStartLocation + lastCommittedWordLength
            if rawSelection.location == wordEnd {
                editCaretBack = 0
            } else if rawSelection.location > lastCommittedWordStartLocation && rawSelection.location < wordEnd {
                let charsDeletedFromWord = wordEnd - rawSelection.location
                var resurrected = false
                for _ in 0..<charsDeletedFromWord {
                    if engine.editBackspaceAt(caretBack: 0) != nil {
                        resurrected = true
                    } else {
                        resurrected = false
                        break
                    }
                }
                let rawAfterResurrect = engine.rawString()
                let resurrectedOutput = session.resolveMixedCaseCompound(
                    rawWord: rawAfterResurrect,
                    wholeRendered: engine.currentOutput(),
                    smartBilingualEnabled: Preferences.shared.smartBilingual
                ) ?? engine.currentOutput()
                if resurrected && engine.isComposing &&
                   (resurrectedOutput as NSString).length == rawSelection.location - lastCommittedWordStartLocation {
                    composingWord = resurrectedOutput
                    rawWord = rawAfterResurrect
                    compositionStartLocation = lastCommittedWordStartLocation
                    virtualCursorLocation = rawSelection.location
                    editCaretBack = Self.caretDisarmed
                    traceLab("prefixRetained", bundleID: bundleID,
                             detail: "remaining='\(resurrectedOutput)' raw='\(rawWord)' deleted=\(charsDeletedFromWord)",
                             selection: rawSelection)
                } else {
                    engine.reset()
                    composingWord = ""
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                }
            }
        }

        // Partial-word selection / external caret replacement (e.g. "cùng" -> select "ùng" -> type "uoois" -> "cuối",
        // or "chúng" -> select "úng" -> type "ojn" -> "chọn"):
        // Adopt an immediately preceding pure-ASCII Vietnamese consonant onset when starting a new composition
        // over a user selection or at a non-boundary caret position, with zero IPC during normal sequential typing.
        if !engine.isComposing && editCaretBack < 0 {
            let expectedPostBoundaryLoc: Int = (editCaretBack == -1 && lastCommittedWordStartLocation != NSNotFound && lastCommittedWordLength > 0)
                ? (lastCommittedWordStartLocation + lastCommittedWordLength + 1)
                : lastIdleBoundaryEndLocation
            let isExplicitRangePostBoundaryLag = useVerifiedExplicitRange &&
                explicitRangeCursor != NSNotFound &&
                selection.location != NSNotFound &&
                selection.location <= explicitRangeCursor
            if !Self.isBrowserOmniboxSession,
               !isExplicitRangePostBoundaryLag,
               presentationMode != .terminalDirect,
               !isExcelApp,
               !precededByTechnicalDelimiter,
               selection.location != NSNotFound,
               selection.location > 0,
               (isUserSelection || expectedPostBoundaryLoc == NSNotFound || selection.location != expectedPostBoundaryLoc) {
                let lookbackLen = min(selection.location, 64)
                let beforeRange = NSRange(location: selection.location - lookbackLen, length: lookbackLen)
                if let precedingText = client.attributedSubstring(from: beforeRange)?.string,
                   !precedingText.isEmpty {
                    if session.context.isEmpty {
                        let contextSlice: Substring
                        if precedingText.last?.isLetter == true {
                            let trailingLetters = precedingText.reversed().prefix(while: { $0.isLetter }).count
                            contextSlice = precedingText.dropLast(trailingLetters)
                        } else {
                            contextSlice = precedingText[...]
                        }
                        let words = contextSlice
                            .components(separatedBy: .whitespacesAndNewlines)
                            .map { $0.trimmingCharacters(in: .punctuationCharacters) }
                            .filter { !$0.isEmpty && $0.contains(where: { $0.isLetter }) }
                        if !words.isEmpty {
                            for word in words.suffix(12) {
                                session.appendContext(word)
                            }
                        }
                    }
                    if precedingText.last?.isASCII == true,
                       precedingText.last?.isLetter == true {
                        let onsetWindow = String(precedingText.suffix(8))
                        let charAfterCaret: Character? = isUserSelection
                            ? nil
                            : client.attributedSubstring(from: NSRange(location: selection.location, length: 1))?.string.first
                        if let onset = DirectReplacementGuard.extractAdoptableOnsetPrefix(
                            beforeCaret: onsetWindow,
                            nextChar: firstChar,
                            hasActiveSelection: isUserSelection,
                            charAfterCaret: charAfterCaret,
                            isVNI: engine.inputMethod == .vni
                        ) {
                            let onsetUTF16 = (onset as NSString).length
                            if selection.location >= onsetUTF16 {
                                session.setCompositionPrefix(onset)
                                editCaretBack = Self.caretDisarmed
                                compositionStartLocation = selection.location - onsetUTF16
                                virtualCursorLocation = selection.location
                                traceLab("adoptOnsetPrefix", bundleID: bundleID, key: String(firstChar),
                                         detail: "onset='\(onset)' start=\(compositionStartLocation)",
                                         selection: selection)
                            }
                        }
                    }
                }
            }
            lastIdleBoundaryEndLocation = NSNotFound
        }

        let wasComposing = engine.isComposing
        let startedAfterArmedSpace =
            !wasComposing &&
            editCaretBack == -1 &&
            !Self.isBrowserOmniboxSession &&
            !isUserSelection &&
            engine.lastCommittedWord != nil &&
            firstChar.isASCII &&
            (firstChar.isLetter || (engine.inputMethod == .vni && firstChar.isNumber))
        rearmSpaceOnNextIdleBackspace = false
        let priorOnScreenWord: String? = (!wasComposing && editCaretBack == 0)
            ? engine.lastCommittedWord
            : (wasComposing && !composingWord.isEmpty ? composingWord : nil)
        let priorRawWordSnapshot: String = wasComposing ? rawWord : ""
        let priorProvenanceSnapshot: CompositionCandidateProvenance = wasComposing ? session.candidateProvenance : .empty

        // Post-commit editing (LabanKey-style)
        // ONLY armed if caret was stepped back to committed text (editCaretBack >= 0)
        var isEditing = false
        let priorCommittedWasRestoredValidVN = Preferences.shared.smartBilingual && engine.lastCommittedWasRestoredFromValidVietnamese
        var feedResult: (backspaces: Int, suffix: String)? = nil

        if useVerifiedExplicitRange && explicitRangeNeedsPostBoundaryProbe && !engine.isComposing && editCaretBack >= 0 {
            // Preventive Safety Rule: after a risk boundary (Left arrow, idle Backspace, focus/selection
            // change), experimental Chromium Direct must not automatically reopen and rewrite old text.
            editCaretBack = Self.caretDisarmed
        }
        if !engine.isComposing && editCaretBack >= 0 {
            if let lastWord = engine.lastCommittedWord,
               !verifyHostCommittedWordMatches(expectedWord: lastWord, cursorLocation: selection.location, presentationMode: presentationMode, client: client) {
                traceLab("hostCommitMismatch", bundleID: bundleID, key: String(firstChar),
                         detail: "expected=\(lastWord) loc=\(selection.location)",
                         selection: selection)
                engine.reset()
                engine.clearHistory()
                editCaretBack = Self.caretDisarmed
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                feedResult = engine.feed(firstChar)
            } else if let diff = engine.editAt(caretBack: editCaretBack, char: firstChar) {
                isEditing = true
                feedResult = diff
                editCaretBack = Self.caretDisarmed
                session.popLastContextWord()
                if let tx = engine.lastPostCommitEditTransaction {
                    traceLab("postCommitEdit", bundleID: bundleID, key: String(firstChar),
                             detail: "decision=\(tx.decisionKind.rawValue) prior='\(tx.priorRenderedWord)'(\(tx.priorCanonicalRaw))->'\(tx.resultingRenderedWord)'(\(tx.resultingCanonicalRaw)) bs=\(tx.utf16Backspaces) lock=\(tx.isLiteralLockedAfterEdit)",
                             selection: selection, composingOverride: tx.resultingRenderedWord)
                }
            } else {
                engine.reset()
                editCaretBack = Self.caretDisarmed
                feedResult = engine.feed(firstChar)
            }
        } else {
            editCaretBack = Self.caretDisarmed
            feedResult = engine.feed(firstChar)
        }

        // Feed to Vietnamese engine
        if var diff = feedResult {
            if isEditing {
                rawWord = engine.rawString()
                if priorCommittedWasRestoredValidVN && !rawWord.isEmpty {
                    engine.forceLiteralOutput(rawWord)
                    diff = (backspaces: diff.backspaces, suffix: rawWord)
                }
                let backspaces = diff.backspaces
                if presentationMode == .markedText &&
                   (lastBackspaceDidNotMoveSelection ||
                    (rawSelection.location != NSNotFound && rawSelection.location < backspaces)) {
                    isEditingInTerminalOverlay = true
                }
                let currentLoc = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                let canTrustLastCommittedStart = lastCommittedWordStartLocation != NSNotFound &&
                    (currentLoc == NSNotFound ||
                     currentLoc < backspaces ||
                     abs((lastCommittedWordStartLocation + backspaces) - currentLoc) <= 2)
                if canTrustLastCommittedStart {
                    compositionStartLocation = lastCommittedWordStartLocation
                    virtualCursorLocation = lastCommittedWordStartLocation + backspaces
                } else if currentLoc != NSNotFound && currentLoc >= backspaces {
                    compositionStartLocation = currentLoc - backspaces
                    virtualCursorLocation = currentLoc
                } else {
                    compositionStartLocation = NSNotFound
                }
            } else if !wasComposing {
                rawWord = engine.rawString()
                didEditMarkedTextInComposition = false
                isEditingInTerminalOverlay = false
                if startedAfterArmedSpace {
                    canRearmSpaceAfterEmptyBackspace = true
                } else {
                    canRearmSpaceAfterEmptyBackspace = false
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                }
                if useVerifiedExplicitRange && !isUserSelection && explicitRangeCursor != NSNotFound {
                    compositionStartLocation = explicitRangeCursor
                    virtualCursorLocation = explicitRangeCursor
                } else {
                    compositionStartLocation = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                    if virtualCursorLocation == NSNotFound && selection.location != NSNotFound {
                        virtualCursorLocation = selection.location
                    }
                }
            } else {
                rawWord = engine.rawString()
                if canRearmSpaceAfterEmptyBackspace && rawWord.count > 2 {
                    canRearmSpaceAfterEmptyBackspace = false
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                }
            }
            traceLab("feed", bundleID: bundleID, key: String(firstChar),
                     detail: "diff=\(diff.backspaces),\(diff.suffix) raw=\(rawWord)",
                     selection: client.selectedRange())
            var output = engine.currentOutput()
            let prefs = Preferences.shared
            var isInlineEnglish = false

            // Guard #3: Browser Omnibox First-Token Passthrough.
            // Keep the first token in the browser address bar as raw ASCII (no Marked Text and no
            // premature Telex mutation like "goo" -> "gô" or "shopee" -> "shopê") so inline URL
            // autocomplete suggestions stay intact. If the user later presses Space to write a
            // multi-word Vietnamese search query (e.g. "thowif tieets" -> "thời tiết"), Space
            // converts the first token to Vietnamese `output` and resumes normal composition.
            if Self.isBrowserOmniboxSession {
                markBrowserOmniboxInputReceived()
                let lowerRawWord = rawWord.lowercased()
                let omniboxWord: String
                if lowerRawWord.hasPrefix("ww") && !lowerRawWord.hasPrefix("www") &&
                   priorOnScreenWord != nil && !priorOnScreenWord!.unicodeScalars.allSatisfy({ $0.isASCII }) {
                    omniboxWord = output
                } else {
                    omniboxWord = rawWord
                }
                if hasActiveMarkedText || (priorOnScreenWord != nil && !priorOnScreenWord!.isEmpty && priorOnScreenWord != String(omniboxWord.dropLast())) {
                    let priorLen = ((priorOnScreenWord ?? "") as NSString).length
                    let startLoc = compositionStartLocation != NSNotFound ? compositionStartLocation : 0
                    let tailLen = isOmniboxAutocompleteSelection ? rawSelection.length : 0
                    let replaceRange = hasActiveMarkedText
                        ? NSRange(location: NSNotFound, length: 0)
                        : NSRange(location: startLoc, length: priorLen + tailLen)
                    client.insertText(omniboxWord, replacementRange: replaceRange)
                    hasActiveMarkedText = false
                    output = omniboxWord
                    composingWord = omniboxWord
                    compositionStartLocation = startLoc
                    virtualCursorLocation = startLoc + (omniboxWord as NSString).length
                    traceLab("omniboxReplaceTransition", bundleID: bundleID, key: String(firstChar),
                             detail: "omniboxWord=\(omniboxWord) raw=\(rawWord)",
                             selection: client.selectedRange(), composingOverride: omniboxWord)
                    return true
                }
                output = omniboxWord
                composingWord = omniboxWord
                hasActiveMarkedText = false
                if compositionStartLocation == NSNotFound {
                    compositionStartLocation = selection.location != NSNotFound ? selection.location : 0
                }
                if compositionStartLocation != NSNotFound {
                    virtualCursorLocation = compositionStartLocation + (omniboxWord as NSString).length
                }
                traceLab("omniboxPassthrough", bundleID: bundleID, key: String(firstChar),
                         detail: "raw=\(rawWord) engineOutput=\(engine.currentOutput())",
                         selection: rawSelection, composingOverride: omniboxWord)
                return false
            }

            let resolved = session.resolvePostFeedCandidate(
                priorRawWord: isEditing ? "" : priorRawWordSnapshot,
                priorOnScreenWord: isEditing ? "" : (priorOnScreenWord ?? ""),
                priorProvenance: isEditing ? .empty : priorProvenanceSnapshot,
                rawWord: rawWord,
                engineOutput: output,
                smartBilingualEnabled: prefs.smartBilingual,
                forceInlineEvaluation: true,
                genZMode: prefs.genZMode,
                followsDot: followsDot
            )
            let wasLiteralLockedStep = resolved.wasLiteralLockedStep
            if resolved.selectedCandidate != output {
                output = resolved.selectedCandidate
            }
            if output == rawWord && rawWord.lowercased() != engine.currentOutput().lowercased() {
                // Inline Latin Passthrough:
                // An English word (or English phonotactic pattern) was recognized inline!
                // Bypass/restore diacritics immediately so the user never sees flickering ("pót" -> "post").
                isInlineEnglish = true
                traceLab("inlineEnglish", bundleID: bundleID, detail: "raw=\(rawWord)", selection: client.selectedRange(), composingOverride: rawWord)
            } else if isEditing {
                diff = (backspaces: diff.backspaces, suffix: output)
            } else if wasComposing, let priorWord = priorOnScreenWord, !priorWord.isEmpty {
                var oldIdx = priorWord.startIndex
                var newIdx = output.startIndex
                while oldIdx < priorWord.endIndex && newIdx < output.endIndex &&
                      priorWord[oldIdx] == output[newIdx] &&
                      priorWord[oldIdx].unicodeScalars.elementsEqual(output[newIdx].unicodeScalars) {
                    oldIdx = priorWord.index(after: oldIdx)
                    newIdx = output.index(after: newIdx)
                }
                diff = (backspaces: priorWord[oldIdx...].utf16.count, suffix: String(output[newIdx...]))
            }
            session.recordExternalCompositionProvenance(
                rawWord: rawWord,
                engineOutput: engine.currentOutput(),
                selectedCandidate: output,
                wasLiteralLockedStep: wasLiteralLockedStep
            )

            let isPureAppendToOnScreenWord = priorOnScreenWord != nil &&
                !priorOnScreenWord!.isEmpty &&
                output == priorOnScreenWord! + String(firstChar)

            if presentationMode == .markedText {
                if isEditing || (wasComposing && !hasActiveMarkedText && !composingWord.isEmpty) {
                    let currentLoc = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                    let safeBackspaces = isEditing ? diff.backspaces : (composingWord as NSString).length
                    let extraSelectedLen = isUserSelection ? selection.length : 0
                    let range: NSRange
                    if compositionStartLocation != NSNotFound {
                        range = NSRange(location: compositionStartLocation, length: safeBackspaces + extraSelectedLen)
                    } else if currentLoc != NSNotFound && currentLoc >= safeBackspaces {
                        range = NSRange(location: currentLoc - safeBackspaces, length: safeBackspaces + extraSelectedLen)
                    } else {
                        range = NSRange(location: NSNotFound, length: 0)
                    }
                    didEditMarkedTextInComposition = true
                    DiagnosticLogger.shared.logEvent("EDITING_MARKED_TEXT", app: bundleID, detail: "lenUTF16=\(output.utf16.count) range=\(range.location),\(range.length) consumed=true")
                    let editStrategy: String
                    if !hasActiveMarkedText && isPureAppendToOnScreenWord {
                        // The existing word on screen is already identical to the prefix of `output`,
                        // and only `firstChar` is being appended at the caret. Insert just `firstChar`
                        // at the caret instead of replacing the entire word via `replacementRange`
                        // (which duplicates the word in editors like Orca when !hasActiveMarkedText).
                        resetSelectionDrift()
                        client.insertText(String(firstChar), replacementRange: NSRange(location: NSNotFound, length: 0))
                        hasActiveMarkedText = false
                        editStrategy = "appendChar"
                    } else if !hasActiveMarkedText && isEditingInTerminalOverlay, let priorWord = priorOnScreenWord, !priorWord.isEmpty {
                        // Terminal overlay in Marked Text mode (e.g. xterm.js in Orca):
                        // The committed word is already in the Unix PTY buffer, and Backspace sent "\x7f"
                        // directly to the PTY without mutating the hidden .xterm-helper-textarea value.
                        // Replacing a DOM range in the hidden textarea cannot delete characters from the PTY;
                        // send the exact ASCII DEL ("\u{7F}") + suffix delta so _claimImeKeydownCommit updates
                        // the PTY word in place.
                        let commonPrefixCount = zip(priorWord, output).prefix(while: { $0 == $1 }).count
                        let deleteCount = priorWord.count - commonPrefixCount
                        let suffixToInsert = String(output.dropFirst(commonPrefixCount))
                        let payload = String(repeating: "\u{7F}", count: deleteCount) + suffixToInsert
                        resetSelectionDrift()
                        if !payload.isEmpty {
                            client.insertText(payload, replacementRange: NSRange(location: NSNotFound, length: 0))
                        }
                        hasActiveMarkedText = false
                        editStrategy = "terminalDelta"
                    } else if !hasActiveMarkedText && range.location != NSNotFound && range.length > 0 {
                        // In Chromium/Electron (ProseMirror/Tiptap contenteditable and Views AXTextField),
                        // calling setMarkedText with a replacementRange while !HasComposition() dispatches
                        // compositionstart before replacing the range (duplicating the word), and calling
                        // insertText("", replacementRange:) is ignored by Blink because the string is empty.
                        // Calling insertText(output, replacementRange: range) with a non-empty string invokes
                        // ImeCommitText(output, range) synchronously without compositionstart, replacing the
                        // committed word cleanly in place and positioning the caret at the end of the word.
                        resetSelectionDrift()
                        client.insertText(output, replacementRange: range)
                        hasActiveMarkedText = false
                        editStrategy = "directInsert"
                    } else {
                        _ = setCompositionMarkedText(output, client: client, replacementRange: range, resolvedBundleID: bundleID)
                        editStrategy = "replaceMarked"
                    }
                    composingWord = output
                    traceLab("editMarkedText", bundleID: bundleID,
                             detail: "range=\(range.location),\(range.length) strategy=\(editStrategy) output=\(output)",
                             selection: client.selectedRange(), composingOverride: output)
                    if range.location != NSNotFound {
                        virtualCursorLocation = range.location + (output as NSString).length
                        compositionStartLocation = range.location
                    }
                    return true
                } else {
                    // Apple-standard W3C Marked Text composition session
                    DiagnosticLogger.shared.logEvent("MARKED_TEXT_COMPOSITION", app: bundleID, detail: "lenUTF16=\(output.utf16.count) consumed=true")
                    let postMarkedSelection = setCompositionMarkedText(output, client: client, resolvedBundleID: bundleID)
                    composingWord = output
                    traceLab("setMarkedText", bundleID: bundleID, detail: "output=\(output)",
                             selection: postMarkedSelection, composingOverride: output)
                    return true
                }
            } else if presentationMode == .terminalDirect {
                if isInlineEnglish {
                    if isPureAppendToOnScreenWord {
                        composingWord = rawWord
                        traceLab("terminalInlineEnglish", bundleID: bundleID, detail: "raw=\(rawWord) appendChar=true", selection: client.selectedRange(), composingOverride: rawWord)
                        if virtualCursorLocation != NSNotFound {
                            virtualCursorLocation += String(firstChar).utf16.count
                        }
                        return false
                    }
                    let deleteCount = isEditing ? diff.backspaces : composingWord.count
                    let deleteChars = String(repeating: "\u{7F}", count: deleteCount)
                    client.insertText(deleteCount > 0 ? (deleteChars + rawWord) : rawWord, replacementRange: NSRange(location: NSNotFound, length: 0))
                    composingWord = rawWord
                    traceLab("terminalInlineEnglish", bundleID: bundleID, detail: "raw=\(rawWord)", selection: client.selectedRange(), composingOverride: rawWord)
                    if virtualCursorLocation != NSNotFound {
                        virtualCursorLocation = max(0, virtualCursorLocation - deleteCount) + (rawWord as NSString).length
                    }
                    return true
                }
                // Terminal Direct Mode: Deliver characters immediately to shell pty for
                // real-time auto-suggestions (e.g. zsh-autosuggestions, fish).
                // Use \u{7F} (ASCII DEL) to erase characters when diacritics are modified.
                if diff.backspaces > 0 || diff.suffix != String(firstChar) {
                    let maxBackspaces = isEditing ? Int.max : composingWord.count
                    let safeBackspaces = isEditing ? diff.backspaces : min(diff.backspaces, maxBackspaces)
                    let deleteChars = String(repeating: "\u{7F}", count: safeBackspaces)
                    DiagnosticLogger.shared.logEvent("TERMINAL_REPLACE", app: bundleID, detail: "del=\(safeBackspaces) insUTF16=\(diff.suffix.utf16.count) consumed=true")
                    client.insertText(deleteChars + diff.suffix, replacementRange: NSRange(location: NSNotFound, length: 0))
                    traceLab("terminalReplace", bundleID: bundleID,
                             detail: "delete=\(safeBackspaces) suffix=\(diff.suffix)",
                             selection: client.selectedRange())
                    if virtualCursorLocation != NSNotFound {
                        virtualCursorLocation = max(0, virtualCursorLocation - safeBackspaces) + diff.suffix.utf16.count
                    }
                    composingWord = output
                    return true
                } else {
                    composingWord = output
                    DiagnosticLogger.shared.logEvent("TERMINAL_PASSTHROUGH", app: bundleID)
                    if virtualCursorLocation != NSNotFound {
                        virtualCursorLocation += String(firstChar).utf16.count
                    }
                    return false
                }
            } else {
                // Direct Replacement Mode: For Apple Notes, Safari, Pages, Xcode, etc.
                if isInlineEnglish {
                    let previousCount = isEditing ? diff.backspaces : (composingWord as NSString).length
                    let startLoc: Int
                    if compositionStartLocation != NSNotFound {
                        startLoc = compositionStartLocation
                    } else {
                        let currentLoc: Int
                    if useVerifiedExplicitRange && wasComposing && virtualCursorLocation != NSNotFound {
                        // In Chromium Verified Explicit Range mode, prefer monotonic virtualCursorLocation
                        // during an active composition burst because `render_widget_host_view_cocoa.mm:3078`
                        // does not synchronously advance `_textSelectionRange` for explicit replacementRanges.
                        currentLoc = virtualCursorLocation
                    } else {
                        currentLoc = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                    }
                        startLoc = currentLoc != NSNotFound && currentLoc >= previousCount ? currentLoc - previousCount : NSNotFound
                    }
                    let range = startLoc != NSNotFound && previousCount > 0
                        ? NSRange(location: startLoc, length: previousCount + ((isBrowserInlineTailSelection || isUserSelection) ? selection.length : 0))
                        : NSRange(location: NSNotFound, length: 0)
                    if !useVerifiedExplicitRange && !isEditing && !isBrowserInlineTailSelection && !isUserSelection && range.location != NSNotFound && range.length > 0,
                       let hostSub = client.attributedSubstring(from: range)?.string,
                       !hostSub.isEmpty,
                       !hostSub.contains("\u{FFFC}"),
                       hostSub.precomposedStringWithCanonicalMapping != composingWord.precomposedStringWithCanonicalMapping {
                        traceLab("hostComposingMismatch", bundleID: bundleID, key: String(firstChar),
                                 detail: "expected=\(composingWord) actual=\(hostSub)",
                                 selection: selection)
                        if appCategory == .chromium && !Self.isBrowserOmniboxSession {
                            explicitRangeDisabledForCurrentFocus = true
                            resetSelectionDrift()
                        }
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        compositionStartLocation = NSNotFound
                        virtualCursorLocation = NSNotFound
                        return false
                    }
                    if isPureAppendToOnScreenWord {
                        let inlineAppendRange: NSRange = (useVerifiedExplicitRange && virtualCursorLocation != NSNotFound)
                            ? NSRange(location: virtualCursorLocation, length: 0)
                            : NSRange(location: NSNotFound, length: 0)
                        client.insertText(String(firstChar), replacementRange: inlineAppendRange)
                    } else {
                        client.insertText(rawWord, replacementRange: range)
                    }
                    composingWord = rawWord
                    traceLab("directInlineEnglish", bundleID: bundleID, detail: "raw=\(rawWord) range=\(range.location),\(range.length)", selection: client.selectedRange(), composingOverride: rawWord)
                    if startLoc != NSNotFound {
                        compositionStartLocation = startLoc
                        virtualCursorLocation = startLoc + (rawWord as NSString).length
                        if useVerifiedExplicitRange {
                            recordExplicitRangeCommit(startLocation: startLoc, newEndLocation: virtualCursorLocation, observedHostLocation: selection.location)
                        }
                    }
                    return true
                }
                if diff.backspaces > 0 || diff.suffix != String(firstChar) {
                    if isExcelApp && !wasComposing && !isEditing {
                        // In Microsoft Excel Ready mode, XLTextView runs handleOneKey: (inserting firstChar)
                        // and sets firstActivated = YES before calling handleEvent:. Disarm firstActivated
                        // (or insert firstChar if already in edit mode) before replacing it with diff.suffix.
                        client.insertText(String(firstChar), replacementRange: NSRange(location: NSNotFound, length: 0))
                        let postFirstSel = client.selectedRange()
                        let charLen = String(firstChar).utf16.count
                        let startLoc = postFirstSel.location != NSNotFound ? max(0, postFirstSel.location - charLen) : 0
                        let tailLen = postFirstSel.location != NSNotFound ? max(0, postFirstSel.length) : 0
                        let excelFirstRange = NSRange(location: startLoc, length: charLen + tailLen)
                        lastDirectReplacementDelta = excelFirstRange.length
                        client.insertText(diff.suffix, replacementRange: excelFirstRange)
                        traceLab("directReplace", bundleID: bundleID,
                                 detail: "excelFirstKey range=\(excelFirstRange.location),\(excelFirstRange.length) suffix=\(diff.suffix)",
                                 selection: client.selectedRange())
                        composingWord = output
                        compositionStartLocation = startLoc
                        virtualCursorLocation = startLoc + diff.suffix.utf16.count
                        return true
                    }
                    if useVerifiedExplicitRange && !isEditing && diff.backspaces == 0 && (explicitRangeNeedsPostBoundaryProbe || isUserSelection) {
                        // Predictive Safety Gate Step 1 (transformed 1st key, e.g. Telex 'w' -> 'ư'):
                        // Route through Path A (`NSNotFound`, Blink `InsertTextAndMoveCaret`) instead of
                        // an explicit offset that could be silently rejected after a risk boundary.
                        if selection.location == NSNotFound {
                            explicitRangeDisabledForCurrentFocus = true
                            resetExplicitRangeProbe()
                            resetExplicitRangeBurst()
                        } else {
                            let suffixLen = diff.suffix.utf16.count
                            explicitRangeNeedsPostBoundaryProbe = false
                            explicitRangeAwaitingProbeVerification = true
                            explicitRangeExpectedPostProbeLoc = selection.location + suffixLen
                            explicitRangeProbeChar = diff.suffix
                            if !wasComposing {
                                compositionStartLocation = selection.location
                            }
                            virtualCursorLocation = selection.location + suffixLen
                            traceLab("explicitRangePredictiveProbe", bundleID: bundleID, key: String(firstChar),
                                     detail: "transformed='\(diff.suffix)' expectedLoc=\(explicitRangeExpectedPostProbeLoc)",
                                     selection: selection)
                        }
                        lastDirectReplacementDelta = 0
                        client.insertText(diff.suffix, replacementRange: NSRange(location: NSNotFound, length: 0))
                        composingWord = output
                        return true
                    }
                    let hasSelection = selection.location != NSNotFound && selection.length > 0
                    let maxBackspaces = isEditing ? Int.max : composingWord.utf16.count
                    let safeBackspaces = isEditing ? diff.backspaces : min(diff.backspaces, maxBackspaces)

                    let currentLoc: Int
                    if useVerifiedExplicitRange && wasComposing && virtualCursorLocation != NSNotFound {
                        // In Chromium Verified Explicit Range mode, prefer monotonic virtualCursorLocation
                        // during an active composition burst because `render_widget_host_view_cocoa.mm:3078`
                        // does not synchronously advance `_textSelectionRange` for explicit replacementRanges.
                        currentLoc = virtualCursorLocation
                    } else {
                        currentLoc = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                    }
                    let range: NSRange
                    
                    if isEditing && compositionStartLocation != NSNotFound {
                        range = NSRange(location: compositionStartLocation, length: safeBackspaces)
                    } else if currentLoc != NSNotFound {
                        if hasSelection && (virtualCursorLocation == NSNotFound || isBrowserInlineTailSelection || isUserSelection) {
                            // Only use selection length if we just started tracking, replacing a user selection, or browser inline autocomplete tail is selected
                            let startLoc = max(0, currentLoc - safeBackspaces)
                            let totalLen = (currentLoc - startLoc) + selection.length
                            range = NSRange(location: startLoc, length: totalLen)
                        } else {
                            // Normal case
                            if currentLoc >= safeBackspaces {
                                range = NSRange(location: currentLoc - safeBackspaces, length: safeBackspaces)
                            } else {
                                range = NSRange(location: 0, length: currentLoc)
                            }
                        }
                    } else {
                        range = NSRange(location: NSNotFound, length: 0)
                    }

                    DiagnosticLogger.shared.logEvent("DIRECT_REPLACE", app: bundleID, detail: "del=\(safeBackspaces) insUTF16=\(diff.suffix.utf16.count) range=\(range.location),\(range.length) consumed=true")
                    let previousComposingUTF16 = composingWord.utf16.count
                    let isUnverifiedChromiumDirect = !useVerifiedExplicitRange &&
                        appCategory == .chromium &&
                        presentationMode == .directReplacement &&
                        !Self.isBrowserOmniboxSession &&
                        !isExcelApp &&
                        !isEditing &&
                        !hasSelection
                    let chromiumMovedPastVirtual = virtualCursorLocation != NSNotFound &&
                        selection.location != NSNotFound &&
                        selection.location > virtualCursorLocation
                    let checkChromiumSubstring = isUnverifiedChromiumDirect &&
                        safeBackspaces > 0 &&
                        range.location != NSNotFound &&
                        range.length >= safeBackspaces &&
                        (lastDirectReplacementDelta == 0 || chromiumMovedPastVirtual)
                    let shouldCheckHostSubstring = (!Self.isBrowserOmniboxSession && !isExcelApp && !isEditing && range.location != NSNotFound && range.length > 0) &&
                        (appCategory == .standardAppKit || (useVerifiedExplicitRange && explicitRangeNeedsPostBoundaryProbe) || checkChromiumSubstring)
                    let hostSubstringForCheck: String? = shouldCheckHostSubstring
                        ? client.attributedSubstring(from: range).flatMap { (!$0.string.isEmpty && !$0.string.contains("\u{FFFC}")) ? $0.string : nil }
                        : nil
                    if useVerifiedExplicitRange && explicitRangeNeedsPostBoundaryProbe && range.location != NSNotFound && range.length > 0 && hostSubstringForCheck == nil {
                        // Preventive Safety Gate: refuse to rewrite an old range after a risk boundary
                        // when the host returns no verifiable context for that range.
                        traceLab("explicitRangePredictiveGateClosed", bundleID: bundleID, key: String(firstChar),
                                 detail: "reason=unverifiedPostBoundaryReplace range=\(range.location),\(range.length)",
                                 selection: selection)
                        explicitRangeDisabledForCurrentFocus = true
                        resetExplicitRangeProbe()
                        resetExplicitRangeBurst()
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        compositionStartLocation = NSNotFound
                        virtualCursorLocation = NSNotFound
                        lastDirectReplacementDelta = 0
                        return false
                    }
                    let chromiumFullWordDiverged: Bool
                    if checkChromiumSubstring && chromiumMovedPastVirtual && currentLoc != NSNotFound && currentLoc >= previousComposingUTF16 && previousComposingUTF16 > safeBackspaces {
                        let fullWordRange = NSRange(location: currentLoc - previousComposingUTF16, length: previousComposingUTF16)
                        let fullWordHost = client.attributedSubstring(from: fullWordRange)?.string
                        chromiumFullWordDiverged = (fullWordHost == nil || fullWordHost!.isEmpty ||
                            fullWordHost!.precomposedStringWithCanonicalMapping != composingWord.precomposedStringWithCanonicalMapping)
                    } else {
                        chromiumFullWordDiverged = false
                    }
                    if checkChromiumSubstring && (hostSubstringForCheck == nil || chromiumFullWordDiverged) {
                        let reason = hostSubstringForCheck == nil ? "emptyOrNilHostSubstring" : "fullWordLengthDiverged"
                        traceLab("explicitRangeCircuitBreaker", bundleID: bundleID, key: String(firstChar),
                                 detail: "reason=\(reason) range=\(range.location),\(range.length) vcur=\(virtualCursorLocation) output=\(composingWord)",
                                 selection: selection)
                        explicitRangeDisabledForCurrentFocus = true
                        chromiumDirectMismatchCount = 0
                        resetSelectionDrift()
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        compositionStartLocation = NSNotFound
                        virtualCursorLocation = NSNotFound
                        lastDirectReplacementDelta = 0
                        return false
                    }
                    let ownership = DirectReplacementGuard.verifyRangeOwnership(
                        replacementRange: range,
                        composingWord: composingWord,
                        compositionStartLocation: compositionStartLocation,
                        virtualCursorLocation: virtualCursorLocation,
                        hostSubstring: hostSubstringForCheck,
                        isEditingCommittedWord: isEditing,
                        extraAutocompleteLength: (isBrowserInlineTailSelection || isUserSelection) ? selection.length : 0
                    )
                    if ownership == .hostTextDiverged {
                        traceLab("hostComposingMismatch", bundleID: bundleID, key: String(firstChar),
                                 detail: "expected=\(composingWord) actual=\(hostSubstringForCheck ?? "")",
                                 selection: selection)
                        if appCategory == .chromium && !Self.isBrowserOmniboxSession {
                            let isPlaceholderHost = hostSubstringForCheck?.contains("\u{200B}") == true
                            let hostNotBehindVirtual = virtualCursorLocation == NSNotFound || selection.location == NSNotFound || selection.location >= virtualCursorLocation
                            if !isUnverifiedChromiumDirect || isPlaceholderHost || hostNotBehindVirtual || (chromiumDirectMismatchCount + 1 >= 2) {
                                explicitRangeDisabledForCurrentFocus = true
                                chromiumDirectMismatchCount = 0
                                resetSelectionDrift()
                            } else {
                                chromiumDirectMismatchCount += 1
                            }
                        }
                        if useVerifiedExplicitRange {
                            resetExplicitRangeProbe()
                            resetExplicitRangeBurst()
                        }
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        compositionStartLocation = NSNotFound
                        virtualCursorLocation = NSNotFound
                        lastDirectReplacementDelta = 0
                        return false
                    }
                    let validatedRange: NSRange
                    if ownership == .owned || (hasSelection && (virtualCursorLocation == NSNotFound || isBrowserInlineTailSelection || isUserSelection)) {
                        validatedRange = range
                    } else if currentLoc != NSNotFound && previousComposingUTF16 > 0 && currentLoc >= previousComposingUTF16 {
                        validatedRange = NSRange(location: currentLoc - min(safeBackspaces, previousComposingUTF16), length: min(safeBackspaces, previousComposingUTF16))
                    } else {
                        validatedRange = NSRange(location: NSNotFound, length: 0)
                    }
                    if isUnverifiedChromiumDirect && safeBackspaces > 0 &&
                       (validatedRange.location == NSNotFound || validatedRange.length < safeBackspaces) {
                        traceLab("explicitRangeCircuitBreaker", bundleID: bundleID, key: String(firstChar),
                                 detail: "reason=unreplaceableDirectRange need=\(safeBackspaces) range=\(validatedRange.location),\(validatedRange.length) vcur=\(virtualCursorLocation)",
                                 selection: selection)
                        explicitRangeDisabledForCurrentFocus = true
                        chromiumDirectMismatchCount = 0
                        resetSelectionDrift()
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        compositionStartLocation = NSNotFound
                        virtualCursorLocation = NSNotFound
                        lastDirectReplacementDelta = 0
                        return false
                    }
                    if checkChromiumSubstring {
                        chromiumDirectMismatchCount = 0
                    }
                    lastDirectReplacementDelta = validatedRange.location != NSNotFound ? validatedRange.length : 0
                    client.insertText(diff.suffix, replacementRange: validatedRange)
                    composingWord = output
                    
                    if validatedRange.location != NSNotFound {
                        if safeBackspaces >= previousComposingUTF16 {
                            compositionStartLocation = validatedRange.location
                        }
                        virtualCursorLocation = validatedRange.location + diff.suffix.utf16.count
                        if useVerifiedExplicitRange {
                            recordExplicitRangeCommit(startLocation: validatedRange.location, newEndLocation: virtualCursorLocation, observedHostLocation: selection.location)
                        }
                    } else if currentLoc != NSNotFound {
                        virtualCursorLocation = currentLoc - safeBackspaces + diff.suffix.utf16.count
                    }
                    traceLab(useVerifiedExplicitRange ? "verifiedExplicitReplace" : "directReplace", bundleID: bundleID,
                             detail: "range=\(validatedRange.location),\(validatedRange.length) suffix=\(diff.suffix) vcur=\(virtualCursorLocation)",
                             selection: client.selectedRange())
                    return true
                } else {
                    lastDirectReplacementDelta = 0
                    composingWord = output
                    if isExcelApp {
                        // Microsoft Excel's XLTextView arms `firstActivated = YES` when starting cell editing
                        // from Ready mode (after `handleOneKey:` has already inserted the 1st character) and
                        // ignores the first subsequent `insertText:replacementRange:` call. Calling `insertText`
                        // on the 1st character disarms `firstActivated` immediately (and in already-open cell /
                        // formula bar editors, sets `_handledByInputMethod = YES` and inserts the character),
                        // ensuring the 2nd keystroke (e.g. tone mark 's' in "a" + "s" -> "á") is never swallowed.
                        client.insertText(String(firstChar), replacementRange: NSRange(location: NSNotFound, length: 0))
                        let postSel = client.selectedRange()
                        let charLen = String(firstChar).utf16.count
                        if !wasComposing {
                            if postSel.location != NSNotFound {
                                compositionStartLocation = max(0, postSel.location - charLen)
                                virtualCursorLocation = postSel.location
                            }
                        } else if postSel.location != NSNotFound {
                            virtualCursorLocation = postSel.location
                        } else {
                            let currentLoc = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                            if currentLoc != NSNotFound {
                                virtualCursorLocation = currentLoc + charLen
                            }
                        }
                        traceLab("excelDirectInsert", bundleID: bundleID, key: String(firstChar),
                                 detail: "start=\(compositionStartLocation) cursor=\(virtualCursorLocation)",
                                 selection: postSel)
                        return true
                    }
                    if useVerifiedExplicitRange && !isUserSelection && !explicitRangeNeedsPostBoundaryProbe {
                        // Experimental Verified Explicit Range (Chromium Path B only):
                        // Route pure appends through `insertText(_:replacementRange:)` with an explicit
                        // non-NSNotFound range so every keystroke in the word shares `_host->ImeCommitText`
                        // instead of mixing `_textToBeInserted`/`kChar` (Path A) with explicit edits (Path B).
                        //
                        // IMPORTANT: When `isUserSelection == true` (`selection.length > 0`) OR after any
                        // risk boundary (`explicitRangeNeedsPostBoundaryProbe == true`), we MUST fall through
                        // to Path A (`return false` -> Blink `InsertTextAndMoveCaret`) on key #1 so:
                        //   1. Blink atomically deletes highlighted text without `ReplaceTextAndKeepSelection`
                        //      re-selecting `(loc, 1)` (`input_method_controller.cc:676-681`).
                        //   2. Predictive Safety Gate can verify host caret progression and context on key #2
                        //      before issuing any explicit-range replacement.
                        let charStr = String(firstChar)
                        let charLen = charStr.utf16.count
                        let appendLoc: Int
                        if wasComposing && virtualCursorLocation != NSNotFound {
                            appendLoc = virtualCursorLocation
                        } else if explicitRangeCursor != NSNotFound {
                            appendLoc = explicitRangeCursor
                        } else if selection.location != NSNotFound {
                            appendLoc = selection.location
                        } else if virtualCursorLocation != NSNotFound {
                            appendLoc = virtualCursorLocation
                        } else {
                            appendLoc = NSNotFound
                        }
                        if appendLoc != NSNotFound {
                            let appendRange = NSRange(location: appendLoc, length: 0)
                            client.insertText(charStr, replacementRange: appendRange)
                            if !wasComposing {
                                compositionStartLocation = appendLoc
                            }
                            virtualCursorLocation = appendLoc + charLen
                            recordExplicitRangeCommit(startLocation: appendLoc, newEndLocation: virtualCursorLocation, observedHostLocation: selection.location)
                            traceLab("verifiedExplicitAppend", bundleID: bundleID, key: charStr,
                                     detail: "range=\(appendRange.location),0 start=\(compositionStartLocation) vcur=\(virtualCursorLocation)",
                                     selection: client.selectedRange())
                            return true
                        }
                    }
                    if useVerifiedExplicitRange {
                        let charStr = String(firstChar)
                        let charLen = charStr.utf16.count
                        if selection.location == NSNotFound {
                            traceLab("explicitRangePredictiveGateClosed", bundleID: bundleID, key: charStr,
                                     detail: "reason=invalidSelectionBeforeProbe",
                                     selection: selection)
                            explicitRangeDisabledForCurrentFocus = true
                            resetExplicitRangeProbe()
                            resetExplicitRangeBurst()
                        } else {
                            explicitRangeNeedsPostBoundaryProbe = false
                            explicitRangeAwaitingProbeVerification = true
                            explicitRangeExpectedPostProbeLoc = selection.location + charLen
                            explicitRangeProbeChar = charStr
                            if !wasComposing {
                                compositionStartLocation = selection.location
                            }
                            virtualCursorLocation = selection.location + charLen
                            traceLab("explicitRangePredictiveProbe", bundleID: bundleID, key: charStr,
                                     detail: "expectedLoc=\(explicitRangeExpectedPostProbeLoc) wasUserSel=\(isUserSelection)",
                                     selection: selection)
                        }
                        return false
                    }
                    DiagnosticLogger.shared.logEvent("DIRECT_PASSTHROUGH", app: bundleID)
                    
                    let currentLoc = selection.location != NSNotFound ? selection.location : virtualCursorLocation
                    if currentLoc != NSNotFound {
                        virtualCursorLocation = currentLoc + String(firstChar).utf16.count
                    }
                    return false
                }
            }
        } else {
            if wasComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
            }
            return false
        }
    }

    // MARK: - Keybinding & Command Handling (Apple InputMethodKit)

    override func didCommand(by aSelector: Selector!, client sender: Any!) -> Bool {
        guard let aSelector, let client = resolveTextClient(sender) else { return false }
        let selectorName = NSStringFromSelector(aSelector)
        guard Preferences.shared.vietnameseEnabled else { return false }
        if isSecureFieldActive() {
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
            }
            return false
        }
        let bundleID = ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier())
        if ClientStallBreaker.shared.isDegraded(bundleIdentifier: bundleID) {
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
            }
            return false
        }
        let rawSelection = client.selectedRange()
        if ClientStallBreaker.shared.isDegraded(bundleIdentifier: bundleID) {
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
            }
            return false
        }
        let selection = effectiveSelection(for: rawSelection)

        let appCategory = ClientAdapter.classify(bundleIdentifier: bundleID)
        let preferences = Preferences.shared
        if session.inputMethod != preferences.inputMethod {
            session.setInputMethod(preferences.inputMethod)
        }
        var presentationMode = ClientAdapter.presentationMode(
            for: appCategory,
            bundleIdentifier: bundleID,
            terminalDirectEnabled: preferences.terminalDirectMode,
            passthroughRemoteApps: preferences.passthroughRemoteApps,
            preference: preferences.presentationModePreference,
            appOverrides: preferences.appModeOverrides
        )
        if (hasActiveMarkedText || (explicitRangeDisabledForCurrentFocus && appCategory == .chromium && !Self.isBrowserOmniboxSession)) &&
            presentationMode == .directReplacement {
            presentationMode = .markedText
        }

        traceLab("didCommand", bundleID: bundleID, key: selectorName,
                 detail: "selector=\(selectorName) isComposing=\(engine.isComposing)",
                 selection: rawSelection)

        if selectorName != "deleteBackward:" {
            pendingMacroUndo = nil
        }

        switch selectorName {
        case "deleteBackward:":
            return handleBackspace(client: client, selection: selection, rawSelection: rawSelection, bundleID: bundleID, presentationMode: presentationMode)

        case "deleteForward:":
            armExplicitRangeRiskBoundary()
            if engine.isComposing {
                if presentationMode == .terminalDirect || Self.isBrowserOmniboxSession {
                    cancelComposition()
                } else {
                    commitComposition(client)
                }
            }
            return false

        case "deleteWordBackward:", "deleteToBeginningOfLine:", "deleteToEndOfLine:":
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            if engine.isComposing {
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                if presentationMode == .markedText && hasActiveMarkedText {
                    client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                    hasActiveMarkedText = false
                }
            }
            return false

        case "insertNewline:", "insertLineBreak:", "insertNewlineIgnoringFieldEditor:":
            if Self.isBrowserOmniboxSession || hasActiveOmniboxAutocompleteTail(client: client, bundleID: bundleID, rawSelection: rawSelection) {
                clearBrowserOmniboxSession()
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                resetSelectionDrift()
                backtickDepth = 0
                hasActiveMarkedText = false
                return false
            }
            if engine.isComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                backtickDepth = 0
            }
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            return false

        case "insertTab:":
            if Self.isBrowserOmniboxSession || hasActiveOmniboxAutocompleteTail(client: client, bundleID: bundleID, rawSelection: rawSelection) {
                clearBrowserOmniboxSession()
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                resetSelectionDrift()
                hasActiveMarkedText = false
                return false
            }
            if engine.isComposing {
                _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
            }
            armExplicitRangeRiskBoundary()
            return false

        case "cancelOperation:": // Escape
            armExplicitRangeRiskBoundary()
            if Self.isBrowserOmniboxSession {
                clearBrowserOmniboxSession()
                cancelComposition()
                rawWord = ""
                return false
            }
            if engine.isComposing {
                cancelComposition()
                rawWord = ""
                if presentationMode == .markedText {
                    client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                    hasActiveMarkedText = false
                }
                if presentationMode == .terminalDirect {
                    return false
                }
                return true
            }
            return false

        case "moveLeft:", "moveRight:", "moveUp:", "moveDown:",
             "moveToBeginningOfLine:", "moveToEndOfLine:",
             "moveToBeginningOfParagraph:", "moveToEndOfParagraph:",
             "pageUp:", "pageDown:":
            if Self.isBrowserOmniboxSession {
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                resetSelectionDrift()
                hasActiveMarkedText = false
                return false
            }
            if engine.isComposing {
                if presentationMode == .terminalDirect {
                    cancelComposition()
                } else {
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: presentationMode, selection: selection)
                }
                virtualCursorLocation = NSNotFound
                compositionStartLocation = NSNotFound
            }
            lastCommittedWordStartLocation = NSNotFound
            resetSelectionDrift()
            return false

        default:
            return false
        }
    }

    @discardableResult
    private func handleBackspace(client: IMKClientProtocol, selection: NSRange, rawSelection: NSRange, bundleID: String?, presentationMode: PresentationMode, isRepeat: Bool = false) -> Bool {
        if !engine.isComposing { followsDot = false }
        if ClientAdapter.isBrowserApp(bundleIdentifier: bundleID),
           rawSelection.location == 0,
           rawSelection.length > 0,
           !engine.isComposing {
            let clampedLen = min(rawSelection.length, 512)
            let selectedText = client.attributedSubstring(from: NSRange(location: 0, length: clampedLen))?.string ?? ""
            if ClientAdapter.isHighlightedURLOrDomain(selectedText) {
                armBrowserOmniboxSession(awaitingFocusTransfer: false)
            }
        }
        clearBrowserOmniboxSessionIfNonURLCaret(client: client, rawSelection: rawSelection)
        if Self.isBrowserOmniboxSession {
            markBrowserOmniboxInputReceived()
            resetSelectionDrift()
            if rawSelection.location > 0 && rawSelection.length > 0 {
                // Pressing Backspace while an inline URL autocomplete tail (e.g. "go[ogle.com]") is highlighted
                // deletes only the highlighted autocomplete tail in the browser, leaving the typed prefix intact.
                return false
            }
            if rawSelection.location == 0 && rawSelection.length > 0 {
                // Deleting the entire highlighted URL in the address bar leaves the user in an empty Omnibox.
                engine.reset()
                composingWord = ""
                rawWord = ""
                editCaretBack = Self.caretDisarmed
                virtualCursorLocation = 0
                compositionStartLocation = 0
                lastCommittedWordStartLocation = NSNotFound
                hasActiveMarkedText = false
                return false
            }
            if engine.isComposing {
                _ = engine.backspace(displayedAsRaw: true)
                rawWord = engine.rawString()
                composingWord = rawWord
                if virtualCursorLocation != NSNotFound {
                    virtualCursorLocation = max(0, virtualCursorLocation - 1)
                }
                if composingWord.isEmpty {
                    engine.reset()
                    rawWord = ""
                    editCaretBack = Self.caretDisarmed
                    virtualCursorLocation = 0
                    compositionStartLocation = 0
                }
            }
            return false
        }
        if ClientAdapter.isExcelApp(bundleIdentifier: bundleID),
           engine.isComposing,
           rawSelection.location > 0,
           rawSelection.length > 0 {
            let expectedCaretEnd = (compositionStartLocation != NSNotFound ? compositionStartLocation : 0) + (composingWord as NSString).length
            if rawSelection.location == expectedCaretEnd {
                // Pressing Backspace while an Excel in-cell autocomplete suggestion tail is highlighted
                // deletes only the highlighted suggestion tail, leaving the typed prefix intact.
                resetSelectionDrift()
                return false
            }
        }
        let isUserSelection = selection.location != NSNotFound && selection.length > 0 &&
            !isActiveMarkedClauseSelection(client: client, presentationMode: presentationMode, rawSelection: rawSelection)
        if isUserSelection {
            resetSelectionDrift()
        }
        let consumed = handleBackspaceCore(client: client, selection: selection, isUserSelection: isUserSelection, bundleID: bundleID, presentationMode: presentationMode, isRepeat: isRepeat)
        if !consumed && !isUserSelection && rawSelection.location != NSNotFound {
            lastNativeBackspaceReportedLocation = rawSelection.location
        }
        return consumed
    }

    private func handleBackspaceCore(client: IMKClientProtocol, selection: NSRange, isUserSelection: Bool, bundleID: String?, presentationMode: PresentationMode, isRepeat: Bool = false) -> Bool {
        let now = monotonicClockNanoseconds()
        // Debounce duplicate IMK delivery (handle(keyCode=51) followed <25ms later by didCommand(deleteBackward:))
        // while allowing genuine OS key-repeat events (event.isARepeat == true) through without delay.
        if !isRepeat && now >= lastBackspaceTime && (now - lastBackspaceTime) < 25_000_000 {
            return true
        }
        lastBackspaceTime = now

        if isUserSelection {
            clearPostSpaceRearm()
            engine.reset()
            composingWord = ""
            rawWord = ""
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            if presentationMode == .markedText {
                if hasActiveMarkedText && client.markedRange().location != NSNotFound {
                    client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                }
                hasActiveMarkedText = false
            }
            return false // Let macOS delete the highlighted text natively
        }

        if engine.isComposing {
            editCaretBack = Self.caretDisarmed
            let wasDisplayingRaw = !composingWord.isEmpty && composingWord == rawWord && composingWord != engine.currentOutput()
            if let diff = session.backspaceEngine(
                rawWord: rawWord,
                displayedAsRaw: wasDisplayingRaw,
                smartBilingualEnabled: Preferences.shared.smartBilingual
            ) {
                let rawBefore = rawWord
                rawWord = engine.rawString()
                var effectiveOutput = session.resolveMixedCaseCompound(
                    rawWord: rawWord,
                    wholeRendered: engine.currentOutput(),
                    smartBilingualEnabled: Preferences.shared.smartBilingual
                ) ?? engine.currentOutput()
                if wasDisplayingRaw || session.shouldSelectRawEnglishInline(
                    rawWord: rawWord,
                    rendered: effectiveOutput,
                    smartBilingualEnabled: Preferences.shared.smartBilingual,
                    forceInlineEvaluation: true,
                    genZMode: Preferences.shared.genZMode
                ) {
                    effectiveOutput = rawWord
                }
                session.recordExternalCompositionProvenance(
                    rawWord: rawWord,
                    engineOutput: engine.currentOutput(),
                    selectedCandidate: effectiveOutput,
                    wasLiteralLockedStep: engine.literalOverrideEnabled
                )
                traceLab("backspace", bundleID: bundleID, key: "Backspace",
                         detail: "rawBefore=\(rawBefore) rawAfter=\(rawWord) diff=\(diff.backspaces),\(diff.suffix)",
                         selection: client.selectedRange(), composingOverride: effectiveOutput)
                let useVerifiedExplicitRangeBackspace =
                    Preferences.shared.experimentalVerifiedExplicitRange &&
                    !explicitRangeDisabledForCurrentFocus &&
                    ClientAdapter.classify(bundleIdentifier: bundleID) == .chromium &&
                    presentationMode == .directReplacement &&
                    !Self.isBrowserOmniboxSession
                if !useVerifiedExplicitRangeBackspace,
                   (presentationMode == .directReplacement || (presentationMode == .markedText && !hasActiveMarkedText)),
                   diff.backspaces == 1, diff.suffix.isEmpty,
                   effectiveOutput == String(composingWord.dropLast()) {
                    composingWord = effectiveOutput
                    if virtualCursorLocation != NSNotFound {
                        virtualCursorLocation = max(0, virtualCursorLocation - 1)
                    }
                    if composingWord.isEmpty {
                        engine.reset()
                        rawWord = ""
                        session.recordExternalCompositionProvenance(rawWord: "", engineOutput: "", selectedCandidate: "")
                        editCaretBack = finishEmptyCompositionBackspace()
                        virtualCursorLocation = NSNotFound
                        compositionStartLocation = NSNotFound
                        isEditingInTerminalOverlay = false
                    }
                    traceLab("backspaceNative", bundleID: bundleID,
                             detail: "character backspace; composition retained", selection: selection, composingOverride: effectiveOutput)
                    return false
                }
                if presentationMode == .markedText {
                    let output = effectiveOutput
                    if !hasActiveMarkedText && isEditingInTerminalOverlay {
                        let commonPrefixCount = zip(composingWord, output).prefix(while: { $0 == $1 }).count
                        let deleteCount = composingWord.count - commonPrefixCount
                        let suffixToInsert = String(output.dropFirst(commonPrefixCount))
                        if output.isEmpty {
                            engine.reset()
                            composingWord = ""
                            rawWord = ""
                            editCaretBack = finishEmptyCompositionBackspace()
                            virtualCursorLocation = NSNotFound
                            compositionStartLocation = NSNotFound
                            isEditingInTerminalOverlay = false
                            if deleteCount <= 1 && suffixToInsert.isEmpty {
                                return false
                            }
                            resetSelectionDrift()
                            client.insertText(String(repeating: "\u{7F}", count: deleteCount), replacementRange: NSRange(location: NSNotFound, length: 0))
                            return true
                        }
                        if deleteCount == 1 && suffixToInsert.isEmpty {
                            composingWord = output
                            return false
                        }
                        let payload = String(repeating: "\u{7F}", count: deleteCount) + suffixToInsert
                        resetSelectionDrift()
                        if !payload.isEmpty {
                            client.insertText(payload, replacementRange: NSRange(location: NSNotFound, length: 0))
                        }
                        hasActiveMarkedText = false
                        composingWord = output
                        return true
                    }
                    let replacementRange: NSRange
                    if hasActiveMarkedText {
                        replacementRange = NSRange(location: NSNotFound, length: 0)
                    } else {
                        let previousOutputLength = (composingWord as NSString).length
                        let startLoc: Int
                        if compositionStartLocation != NSNotFound {
                            startLoc = compositionStartLocation
                        } else if selection.location != NSNotFound, selection.location >= previousOutputLength {
                            startLoc = selection.location - previousOutputLength
                        } else if virtualCursorLocation != NSNotFound, virtualCursorLocation >= previousOutputLength {
                            startLoc = virtualCursorLocation - previousOutputLength
                        } else {
                            startLoc = NSNotFound
                        }
                        replacementRange = startLoc != NSNotFound && previousOutputLength > 0
                            ? NSRange(location: startLoc, length: previousOutputLength)
                            : NSRange(location: NSNotFound, length: 0)
                    }
                    if output.isEmpty {
                        let hadActiveMarkedText = hasActiveMarkedText
                        if hadActiveMarkedText {
                            setCompositionMarkedText("", client: client)
                        } else if replacementRange.location != NSNotFound {
                            resetSelectionDrift()
                            client.insertText("", replacementRange: replacementRange)
                        }
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        editCaretBack = finishEmptyCompositionBackspace()
                        virtualCursorLocation = replacementRange.location
                        compositionStartLocation = NSNotFound
                        return hadActiveMarkedText || replacementRange.location != NSNotFound
                    } else {
                        if hasActiveMarkedText || replacementRange.location == NSNotFound {
                            setCompositionMarkedText(output, client: client, replacementRange: replacementRange)
                        } else {
                            resetSelectionDrift()
                            client.insertText(output, replacementRange: replacementRange)
                            hasActiveMarkedText = false
                        }
                        composingWord = output
                        if replacementRange.location != NSNotFound {
                            virtualCursorLocation = replacementRange.location + (output as NSString).length
                            compositionStartLocation = replacementRange.location
                        }
                    }
                    return true
                }
                if diff.backspaces == 0 && diff.suffix.isEmpty && effectiveOutput == composingWord {
                    composingWord = effectiveOutput
                    return true
                } else if presentationMode == .terminalDirect {
                    let commonPrefixCount = zip(composingWord, effectiveOutput)
                        .prefix(while: { $0 == $1 && $0.unicodeScalars.elementsEqual($1.unicodeScalars) })
                        .count
                    let termBackspaces = composingWord.isEmpty ? diff.backspaces : (composingWord.count - commonPrefixCount)
                    let termSuffix = composingWord.isEmpty ? diff.suffix : String(effectiveOutput.dropFirst(commonPrefixCount))
                    if termBackspaces > 0 || !termSuffix.isEmpty {
                        let maxBackspaces = (composingWord as NSString).length
                        let safeBackspaces = min(termBackspaces, maxBackspaces)
                        let backspaces = String(repeating: "\u{7F}", count: safeBackspaces)
                        client.insertText(backspaces + termSuffix, replacementRange: NSRange(location: NSNotFound, length: 0))
                        traceLab("insertText", bundleID: bundleID,
                                 detail: "backspace del=\(safeBackspaces) suffix=\(termSuffix)",
                                 selection: client.selectedRange(), composingOverride: effectiveOutput)
                        if virtualCursorLocation != NSNotFound {
                            virtualCursorLocation = max(0, virtualCursorLocation - safeBackspaces) + termSuffix.utf16.count
                        }
                        composingWord = effectiveOutput

                        if composingWord.isEmpty || !engine.isComposing {
                            engine.reset()
                            composingWord = ""
                            rawWord = ""
                            editCaretBack = finishEmptyCompositionBackspace()
                            virtualCursorLocation = NSNotFound
                            compositionStartLocation = NSNotFound
                        }
                        return true
                    }
                } else {
                    let output = effectiveOutput
                    let previousOutputLength = (composingWord as NSString).length
                    
                    let startLoc: Int
                    if compositionStartLocation != NSNotFound {
                        startLoc = compositionStartLocation
                    } else if selection.location != NSNotFound, selection.location >= previousOutputLength {
                        startLoc = selection.location - previousOutputLength
                    } else if virtualCursorLocation != NSNotFound, virtualCursorLocation >= previousOutputLength {
                        startLoc = virtualCursorLocation - previousOutputLength
                    } else {
                        startLoc = NSNotFound
                    }

                    let wordRange = startLoc != NSNotFound && previousOutputLength > 0
                        ? NSRange(location: startLoc, length: previousOutputLength)
                        : NSRange(location: NSNotFound, length: 0)

                    let clientID = bundleID?.lowercased() ?? ""
                    let isNotesOrPrefs = ["com.apple.notes", "com.apple.systempreferences"].contains(clientID)

                    if output.isEmpty {
                        if isNotesOrPrefs {
                            engine.reset()
                            composingWord = ""
                            rawWord = ""
                            editCaretBack = finishEmptyCompositionBackspace()
                            virtualCursorLocation = NSNotFound
                            compositionStartLocation = NSNotFound
                            traceLab("backspaceNative", bundleID: bundleID,
                                     detail: "finish-composition output=empty", selection: selection)
                            return false
                        }

                        if wordRange.location != NSNotFound {
                            client.insertText("", replacementRange: wordRange)
                            traceLab("insertText", bundleID: bundleID,
                                     detail: "backspace finish-composition range=\(wordRange.location),\(wordRange.length)",
                                     selection: client.selectedRange())
                            virtualCursorLocation = wordRange.location
                            if useVerifiedExplicitRangeBackspace {
                                recordExplicitRangeCommit(startLocation: wordRange.location, newEndLocation: wordRange.location, observedHostLocation: selection.location)
                            }
                        } else {
                            traceLab("backspaceNativeFallback", bundleID: bundleID,
                                     detail: "finish-composition range unavailable startLoc=\(startLoc) length=\(previousOutputLength)",
                                     selection: client.selectedRange())
                            virtualCursorLocation = NSNotFound
                        }
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        editCaretBack = finishEmptyCompositionBackspace()
                        compositionStartLocation = NSNotFound
                        return wordRange.location != NSNotFound
                    }

                    if output != composingWord {
                        if wordRange.location != NSNotFound {
                            if useVerifiedExplicitRangeBackspace {
                                lastNativeBackspaceReportedLocation = NSNotFound
                                accumulatedSelectionDrift = 0
                                lastBackspaceDidNotMoveSelection = false
                            } else {
                                resetSelectionDrift()
                            }
                            lastDirectReplacementDelta = wordRange.length
                            client.insertText(output, replacementRange: wordRange)
                            traceLab("insertText", bundleID: bundleID,
                                     detail: "backspace whole-word range=\(wordRange.location),\(wordRange.length) replacement=\(output)",
                                     selection: client.selectedRange())
                            composingWord = output
                            virtualCursorLocation = wordRange.location + (output as NSString).length
                            if useVerifiedExplicitRangeBackspace {
                                recordExplicitRangeCommit(startLocation: wordRange.location, newEndLocation: virtualCursorLocation, observedHostLocation: selection.location)
                            }
                            return true
                        } else {
                            engine.reset()
                            composingWord = ""
                            rawWord = ""
                            virtualCursorLocation = NSNotFound
                            compositionStartLocation = NSNotFound
                            traceLab("backspaceNativeFallback", bundleID: bundleID,
                                     detail: "whole-word range unavailable startLoc=\(startLoc) length=\(previousOutputLength)",
                                     selection: selection)
                            return false
                        }
                    }
                    composingWord = output
                    return true
                }
            }
            if presentationMode == .markedText && hasActiveMarkedText {
                client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
                hasActiveMarkedText = false
            }
            engine.reset()
            composingWord = ""
            rawWord = ""
            editCaretBack = finishEmptyCompositionBackspace()
            compositionStartLocation = NSNotFound
            if editCaretBack != -1 {
                lastCommittedWordStartLocation = NSNotFound
            }
            isEditingInTerminalOverlay = false
            return false
        } else {
            armExplicitRangeRiskBoundary()
            precededByTechnicalDelimiter = false
            followsDot = false
            session.precededByLeadingSlash = false
            canRearmSpaceAfterEmptyBackspace = false
            // Single-press Backspace immediately after a Vietnamese macro expansion restores the raw shorthand key.
            if let undo = pendingMacroUndo {
                pendingMacroUndo = nil
                rearmSpaceOnNextIdleBackspace = false
                let expectedSuffix = undo.expectedHostSuffix
                let popExpandedContext = {
                    let expandedTokens = undo.expandedText.split(whereSeparator: \.isWhitespace).count
                    for _ in 0..<max(1, expandedTokens) {
                        self.session.popLastContextWord()
                    }
                }
                if presentationMode == .terminalDirect || isEditingInTerminalOverlay {
                    let bs = String(repeating: "\u{7F}", count: expectedSuffix.count)
                    client.insertText(bs + undo.rawKey, replacementRange: NSRange(location: NSNotFound, length: 0))
                    popExpandedContext()
                    editCaretBack = Self.caretDisarmed
                    traceLab("undoMacro", bundleID: bundleID, key: "Backspace",
                             detail: "terminal=true restore=\(undo.rawKey) del=\(expectedSuffix.count)",
                             selection: client.selectedRange())
                    return true
                }
                let expectedLen = (expectedSuffix as NSString).length
                if selection.location != NSNotFound, selection.location >= expectedLen {
                    let range = NSRange(location: selection.location - expectedLen, length: expectedLen)
                    if let actual = client.attributedSubstring(from: range)?.string,
                       !actual.isEmpty,
                       !actual.contains("\u{FFFC}"),
                       actual.precomposedStringWithCanonicalMapping == expectedSuffix.precomposedStringWithCanonicalMapping {
                        resetSelectionDrift()
                        client.insertText(undo.rawKey, replacementRange: range)
                        popExpandedContext()
                        virtualCursorLocation = range.location + (undo.rawKey as NSString).length
                        editCaretBack = Self.caretDisarmed
                        traceLab("undoMacro", bundleID: bundleID, key: "Backspace",
                                 detail: "range=\(range.location),\(range.length) restore=\(undo.rawKey)",
                                 selection: client.selectedRange())
                        return true
                    }
                }
            }
            // Backspace while idle: deleting an accidental VNI digit after Space re-arms Space deletion;
            // deleting the Space after committed word arms post-commit editing.
            if rearmSpaceOnNextIdleBackspace && engine.lastCommittedWord != nil {
                rearmSpaceOnNextIdleBackspace = false
                editCaretBack = -1
            } else if editCaretBack == -1 {
                rearmSpaceOnNextIdleBackspace = false
                editCaretBack = 0
            } else if editCaretBack == 0 {
                if let lastWord = engine.lastCommittedWord,
                   !verifyHostCommittedWordMatches(expectedWord: lastWord, cursorLocation: selection.location, presentationMode: presentationMode, client: client) {
                    traceLab("hostCommitMismatch", bundleID: bundleID, key: "Backspace",
                             detail: "expected=\(lastWord) loc=\(selection.location)",
                             selection: selection)
                    engine.reset()
                    engine.clearHistory()
                    editCaretBack = Self.caretDisarmed
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    return false
                }
                if let _ = engine.editBackspaceAt(caretBack: editCaretBack) {
                    session.popLastContextWord()
                    let rawAfter = engine.rawString()
                    let output = session.resolveMixedCaseCompound(
                        rawWord: rawAfter,
                        wholeRendered: engine.currentOutput(),
                        smartBilingualEnabled: Preferences.shared.smartBilingual
                    ) ?? engine.currentOutput()
                    let outLen = (output as NSString).length
                    composingWord = output
                    rawWord = rawAfter
                    editCaretBack = Self.caretDisarmed
                    traceLab("backspace", bundleID: bundleID, key: "Backspace",
                             detail: "editBackspace output=\(output)",
                             selection: client.selectedRange())
                    if outLen == 0 {
                        // A 1-character word (e.g. "á", "í") was completely deleted by this Backspace.
                        // Clear all composition & cursor anchors so the next word starts fresh.
                        engine.reset()
                        composingWord = ""
                        rawWord = ""
                        compositionStartLocation = NSNotFound
                        virtualCursorLocation = NSNotFound
                        lastCommittedWordStartLocation = NSNotFound
                        lastCommittedWordLength = 0
                        isEditingInTerminalOverlay = false
                    } else {
                        if presentationMode == .markedText &&
                           (lastBackspaceDidNotMoveSelection ||
                            (selection.location != NSNotFound && selection.location < outLen)) {
                            isEditingInTerminalOverlay = true
                        }
                        if lastCommittedWordStartLocation != NSNotFound {
                            compositionStartLocation = lastCommittedWordStartLocation
                            virtualCursorLocation = lastCommittedWordStartLocation + outLen
                        } else if virtualCursorLocation != NSNotFound {
                            virtualCursorLocation = max(0, virtualCursorLocation - 1)
                            if virtualCursorLocation >= outLen {
                                compositionStartLocation = virtualCursorLocation - outLen
                            }
                        } else if selection.location != NSNotFound, selection.location >= outLen + 1 {
                            virtualCursorLocation = selection.location - 1
                            compositionStartLocation = selection.location - 1 - outLen
                        }
                    }
                } else {
                    engine.reset()
                    editCaretBack = Self.caretDisarmed
                    compositionStartLocation = NSNotFound
                    virtualCursorLocation = NSNotFound
                    lastCommittedWordStartLocation = NSNotFound
                    lastCommittedWordLength = 0
                    isEditingInTerminalOverlay = false
                }
            } else {
                engine.reset()
                engine.clearHistory()
                editCaretBack = Self.caretDisarmed
                compositionStartLocation = NSNotFound
                virtualCursorLocation = NSNotFound
                lastCommittedWordStartLocation = NSNotFound
                lastCommittedWordLength = 0
                isEditingInTerminalOverlay = false
            }
            // Likely deleted a backtick — decrement depth to stay in sync
            if backtickDepth > 0 {
                backtickDepth -= 1
            }
            return false
        }
    }

    private func commitWordWithBilingualCheck(client: IMKClientProtocol, presentationMode: PresentationMode, selection: NSRange, suffixChar: Character? = nil) -> Bool {
        guard engine.isComposing else { return false }
        let prefs = Preferences.shared
        let output = session.resolveMixedCaseCompound(
            rawWord: rawWord,
            wholeRendered: engine.currentOutput(),
            smartBilingualEnabled: prefs.smartBilingual,
            followsDot: followsDot
        ) ?? engine.currentOutput()
        let displayedLen = ((composingWord.isEmpty ? output : composingWord) as NSString).length
        let committedStartLoc: Int
        if presentationMode == .markedText && hasActiveMarkedText {
            let liveSel = client.selectedRange()
            if liveSel.location != NSNotFound && liveSel.location >= displayedLen {
                committedStartLoc = liveSel.location - displayedLen
            } else if compositionStartLocation != NSNotFound {
                committedStartLoc = compositionStartLocation
            } else if selection.location != NSNotFound && selection.location >= displayedLen {
                committedStartLoc = selection.location - displayedLen
            } else {
                committedStartLoc = NSNotFound
            }
        } else if compositionStartLocation != NSNotFound {
            committedStartLoc = compositionStartLocation
        } else if selection.location != NSNotFound && selection.location >= displayedLen {
            committedStartLoc = selection.location - displayedLen
        } else {
            committedStartLoc = NSNotFound
        }

        let hostPrecededByTechnicalDelimiter: Bool = {
            if precededByTechnicalDelimiter { return true }
            guard presentationMode != .terminalDirect,
                  committedStartLoc != NSNotFound,
                  committedStartLoc > 0 else {
                return false
            }
            let prevRange = NSRange(location: committedStartLoc - 1, length: 1)
            guard let prevChar = client.attributedSubstring(from: prevRange)?.string.first else {
                return false
            }
            return MacroEngine.isTechnicalDelimiter(prevChar)
        }()
        let suppressMacro = MacroEngine.shouldSuppressMacroExpansion(
            precededByTechnicalDelimiter: hostPrecededByTechnicalDelimiter,
            boundaryChar: suffixChar
        )
        let isVerifiedExplicitRangeCommit =
            prefs.experimentalVerifiedExplicitRange &&
            presentationMode == .directReplacement &&
            !Self.isBrowserOmniboxSession &&
            ClientAdapter.classify(bundleIdentifier: ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier())) == .chromium
        let candidateMacroKey = rawWord.isEmpty ? output : rawWord
        let resolvedMacroPair: (key: String, value: String)? = {
            guard prefs.macroEnabled && !suppressMacro else { return nil }
            if let exp = MacroEngine.shared.lookup(word: candidateMacroKey) {
                return (candidateMacroKey, exp)
            }
            if output != candidateMacroKey, let exp = MacroEngine.shared.lookup(word: output) {
                return (output, exp)
            }
            return nil
        }()
        if let (matchedMacroKey, macroExpansion) = resolvedMacroPair {
            let appendStr = suffixChar != nil ? String(suffixChar!) : ""
            if presentationMode == .directReplacement {
                let wordLen = composingWord.isEmpty ? output.utf16.count : (composingWord as NSString).length
                let startLoc: Int
                if compositionStartLocation != NSNotFound {
                    startLoc = compositionStartLocation
                } else {
                    let currentLoc = selection.location != NSNotFound ? selection.location : (virtualCursorLocation != NSNotFound ? virtualCursorLocation : client.selectedRange().location)
                    startLoc = currentLoc != NSNotFound && currentLoc >= wordLen ? currentLoc - wordLen : NSNotFound
                }
                let range: NSRange
                if startLoc != NSNotFound {
                    let extraAutocompleteLen = (selection.location == startLoc + wordLen && selection.length > 0) ? selection.length : 0
                    range = NSRange(location: startLoc, length: wordLen + extraAutocompleteLen)
                } else {
                    range = NSRange(location: NSNotFound, length: 0)
                }
                client.insertText(macroExpansion + appendStr, replacementRange: range)
                traceLab("commitMacro", bundleID: client.bundleIdentifier(),
                         detail: "key=\(matchedMacroKey) val=\(macroExpansion) suffix=\(appendStr)",
                         selection: client.selectedRange())
                if range.location != NSNotFound {
                    virtualCursorLocation = range.location + (macroExpansion + appendStr).utf16.count
                    if isVerifiedExplicitRangeCommit {
                        recordExplicitRangeCommit(startLocation: range.location, newEndLocation: virtualCursorLocation, observedHostLocation: selection.location)
                    }
                } else if virtualCursorLocation != NSNotFound {
                    virtualCursorLocation += (macroExpansion + appendStr).utf16.count
                }
            } else if presentationMode == .terminalDirect {
                let deleteCount = composingWord.isEmpty ? output.count : composingWord.count
                let deleteChars = String(repeating: "\u{7F}", count: deleteCount)
                client.insertText(deleteChars + macroExpansion + appendStr, replacementRange: NSRange(location: NSNotFound, length: 0))
                traceLab("commitMacro", bundleID: client.bundleIdentifier(),
                         detail: "key=\(matchedMacroKey) val=\(macroExpansion) terminal=true",
                         selection: client.selectedRange())
            } else {
                if hasActiveMarkedText {
                    client.insertText(macroExpansion + appendStr, replacementRange: NSRange(location: NSNotFound, length: 0))
                } else if isEditingInTerminalOverlay {
                    let priorWord = composingWord.isEmpty ? output : composingWord
                    let deleteChars = String(repeating: "\u{7F}", count: priorWord.count)
                    client.insertText(deleteChars + macroExpansion + appendStr, replacementRange: NSRange(location: NSNotFound, length: 0))
                } else {
                    let wordLen = (composingWord as NSString).length
                    let range = committedStartLoc != NSNotFound ? NSRange(location: committedStartLoc, length: wordLen) : NSRange(location: NSNotFound, length: 0)
                    client.insertText(macroExpansion + appendStr, replacementRange: range)
                }
                hasActiveMarkedText = false
                traceLab("commitMacro", bundleID: client.bundleIdentifier(),
                         detail: "key=\(matchedMacroKey) val=\(macroExpansion) marked=true",
                         selection: client.selectedRange())
            }
            appendContext(macroExpansion)
            engine.clearHistory()
            session.reset()
            if let suffix = suffixChar, !suffix.isNewline && suffix != "\t",
               !matchedMacroKey.isEmpty, macroExpansion != matchedMacroKey {
                pendingMacroUndo = PendingMacroUndo(rawKey: matchedMacroKey, expandedText: macroExpansion, boundary: String(suffix))
            } else {
                pendingMacroUndo = nil
            }
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = NSNotFound
            lastCommittedWordLength = 0
            didEditMarkedTextInComposition = false
            isEditingInTerminalOverlay = false
            return true
        }

        let isCodeBoundary = prefs.smartBilingual && suffixChar != nil && "([{".contains(suffixChar!) &&
            !SmartBilingualDetector.isExplicitTelexEscape(raw: rawWord, rendered: output) &&
            !session.hasConfirmedNonEnglishSemanticEscape(rawWord: rawWord, rendered: output)
        let shouldSelectEnglish = session.shouldSelectRawEnglishOnCommit(
            rawWord: rawWord,
            rendered: output,
            smartBilingualEnabled: prefs.smartBilingual,
            genZMode: prefs.genZMode,
            wasPrecededByTechnicalDelimiter: hostPrecededByTechnicalDelimiter,
            boundaryChar: suffixChar,
            followsDot: followsDot
        )
        if !rawWord.isEmpty && rawWord.lowercased() != output.lowercased() &&
           (isCodeBoundary || shouldSelectEnglish) {
            // Restore English rawWord or code identifier
            let restoredWord = rawWord
            session.recordExternalCommitProvenance(
                rawWord: rawWord,
                engineOutput: output,
                committedCandidate: restoredWord
            )
            let appendStr = suffixChar != nil ? String(suffixChar!) : ""
            var didConsumeSuffix = true
            if presentationMode == .directReplacement {
                if composingWord == rawWord {
                    // The exact English word is already in the client buffer via inline English;
                    // let the boundary key (Space/punctuation) pass through natively without re-inserting the word.
                    didConsumeSuffix = false
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) inline=true",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                } else {
                    let wordLen = composingWord.isEmpty ? output.utf16.count : (composingWord as NSString).length
                    let startLoc: Int
                    if compositionStartLocation != NSNotFound {
                        startLoc = compositionStartLocation
                    } else {
                        let currentLoc = selection.location != NSNotFound ? selection.location : (virtualCursorLocation != NSNotFound ? virtualCursorLocation : client.selectedRange().location)
                        startLoc = currentLoc != NSNotFound && currentLoc >= wordLen ? currentLoc - wordLen : NSNotFound
                    }
                    let range: NSRange
                    if startLoc != NSNotFound {
                        let extraAutocompleteLen = (selection.location == startLoc + wordLen && selection.length > 0) ? selection.length : 0
                        range = NSRange(location: startLoc, length: wordLen + extraAutocompleteLen)
                    } else {
                        range = NSRange(location: NSNotFound, length: 0)
                    }
                    client.insertText(rawWord + appendStr, replacementRange: range)
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) range=\(range.location),\(range.length)",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                    if range.location != NSNotFound {
                        virtualCursorLocation = range.location + (rawWord + appendStr).utf16.count
                        if isVerifiedExplicitRangeCommit {
                            recordExplicitRangeCommit(startLocation: range.location, newEndLocation: virtualCursorLocation, observedHostLocation: selection.location)
                        }
                    } else if virtualCursorLocation != NSNotFound {
                        virtualCursorLocation += (rawWord + appendStr).utf16.count
                    }
                }
            } else if presentationMode == .terminalDirect {
                if composingWord == rawWord {
                    didConsumeSuffix = false
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) terminal=true inline=true",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                } else {
                    let deleteCount = composingWord.count > 0 ? composingWord.count : output.count
                    let deleteChars = String(repeating: "\u{7F}", count: deleteCount)
                    client.insertText(deleteChars + rawWord + appendStr, replacementRange: NSRange(location: NSNotFound, length: 0))
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) terminal=true",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                    if virtualCursorLocation != NSNotFound {
                        virtualCursorLocation = max(0, virtualCursorLocation - deleteCount) + (rawWord + appendStr).utf16.count
                    }
                }
            } else {
                if hasActiveMarkedText {
                    // Commit the active marked text without bundling the trailing Space/punctuation,
                    // and return false so the boundary key is processed natively (matching commitVietnamese).
                    client.insertText(rawWord, replacementRange: NSRange(location: NSNotFound, length: 0))
                    didConsumeSuffix = false
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) marked=true",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                } else if composingWord == rawWord {
                    // No active marked text and `rawWord` is already in the editor buffer (e.g. after
                    // directInsert / appendChar). Do not re-insert `rawWord` (which would duplicate it
                    // in Orca); simply let the boundary key pass through natively.
                    didConsumeSuffix = false
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) markedInline=true",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                } else if isEditingInTerminalOverlay {
                    let priorWord = composingWord.isEmpty ? output : composingWord
                    let commonPrefixCount = zip(priorWord, rawWord).prefix(while: { $0 == $1 }).count
                    let deleteCount = priorWord.count - commonPrefixCount
                    let suffixToInsert = String(rawWord.dropFirst(commonPrefixCount))
                    let deleteChars = String(repeating: "\u{7F}", count: deleteCount)
                    client.insertText(deleteChars + suffixToInsert + appendStr, replacementRange: NSRange(location: NSNotFound, length: 0))
                    didConsumeSuffix = true
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) terminalOverlay=true",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                } else {
                    let wordLen = (composingWord as NSString).length
                    let startLoc: Int
                    if compositionStartLocation != NSNotFound {
                        startLoc = compositionStartLocation
                    } else {
                        let currentLoc = selection.location != NSNotFound ? selection.location : (virtualCursorLocation != NSNotFound ? virtualCursorLocation : client.selectedRange().location)
                        startLoc = currentLoc != NSNotFound && currentLoc >= wordLen ? currentLoc - wordLen : NSNotFound
                    }
                    let range = startLoc != NSNotFound ? NSRange(location: startLoc, length: wordLen) : NSRange(location: NSNotFound, length: 0)
                    client.insertText(rawWord, replacementRange: range)
                    didConsumeSuffix = false
                    traceLab("commitEnglish", bundleID: client.bundleIdentifier(),
                             detail: "word=\(rawWord) start=\(committedStartLoc) suffix=\(appendStr) markedFallback=true range=\(range.location),\(range.length)",
                             selection: client.selectedRange(), composingOverride: restoredWord)
                }
                hasActiveMarkedText = false
            }
            appendContext(restoredWord)
            engine.commitWord(raw: restoredWord, rendered: restoredWord)
            composingWord = ""
            rawWord = ""
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = committedStartLoc
            lastCommittedWordLength = (restoredWord as NSString).length
            didEditMarkedTextInComposition = false
            isEditingInTerminalOverlay = false
            return didConsumeSuffix
        } else {
            // Commit Vietnamese word
            var didConsumeVietnameseSuffix = false
            if presentationMode == .markedText && hasActiveMarkedText {
                client.insertText(output, replacementRange: NSRange(location: NSNotFound, length: 0))
            } else if !composingWord.isEmpty && composingWord != output && suffixChar == " " {
                // When the first token in a browser Omnibox was kept as raw ASCII ("thowif") so URL
                // autocomplete suggestions would not break, and the user then presses Space to type a
                // multi-word Vietnamese search query ("thời tiết"), replace the raw ASCII token (and any
                // trailing inline autocomplete selection) with the Vietnamese word + Space.
                let wordLen = (composingWord as NSString).length
                let startLoc = committedStartLoc != NSNotFound ? committedStartLoc : 0
                let liveSel = client.selectedRange()
                let extraAutocompleteLen = (liveSel.location == startLoc + wordLen && liveSel.length > 0) ? liveSel.length : 0
                let replaceRange = NSRange(location: startLoc, length: wordLen + extraAutocompleteLen)
                client.insertText(output + " ", replacementRange: replaceRange)
                didConsumeVietnameseSuffix = true
            }
            traceLab("commitVietnamese", bundleID: client.bundleIdentifier(),
                     detail: "raw=\(rawWord) output=\(output) start=\(committedStartLoc) suffix=\(suffixChar.map(String.init) ?? "")",
                     selection: client.selectedRange())
            hasActiveMarkedText = false
            session.recordExternalCommitProvenance(
                rawWord: rawWord.isEmpty ? output : rawWord,
                engineOutput: output,
                committedCandidate: output
            )
            engine.commitWord(raw: rawWord, rendered: output)
            appendContext(output)
            composingWord = ""
            rawWord = ""
            editCaretBack = Self.caretDisarmed
            virtualCursorLocation = NSNotFound
            compositionStartLocation = NSNotFound
            lastCommittedWordStartLocation = committedStartLoc
            lastCommittedWordLength = (output as NSString).length
            didEditMarkedTextInComposition = false
            isEditingInTerminalOverlay = false
            return didConsumeVietnameseSuffix
        }
    }

    private func appendContext(_ word: String) {
        session.appendContext(word)
    }

    @discardableResult
    private func setCompositionMarkedText(
        _ text: String,
        client: IMKClientProtocol,
        replacementRange: NSRange = NSRange(location: NSNotFound, length: 0),
        resolvedBundleID: String? = nil
    ) -> NSRange {
        // Calling setMarkedText synchronously updates Chromium/Electron/WebKit's
        // RenderWidgetHostViewCocoa selection and markedRange to the true DOM offset,
        // eliminating any prior native-backspace selection drift.
        resetSelectionDrift()
        if text.isEmpty {
            client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: replacementRange)
            hasActiveMarkedText = false
            return replacementRange
        }
        // Apple-Standard Composition Attributes:
        // Use single underline + markedClauseSegment:0 — exactly what Apple's own IMEs
        // (Japanese, Pinyin, Korean) do. This ensures:
        //   1. NSTextView-based apps (Notes, Pages, TextEdit) render composition consistently
        //      using their own markedTextAttributes (single underline by default).
        //   2. WebKit/Chromium/Electron activate the W3C IME composition lifecycle
        //      (compositionstart/update/end), preventing duplicate characters, and display
        //      the standard composition underline that users expect.
        //   3. Terminal apps and third-party apps receive a well-formed composition NSAttributedString
        //      with a valid clause segment boundary, eliminating segment tracking bugs.
        // The prior zero-underline (.underlineStyle: 0) was inconsistent: NSTextView ignored it
        // and applied its own markedTextAttributes anyway; Electron respected it but the absence
        // of markedClauseSegment caused IME segment boundary issues in some editors.
        let bundleID = (resolvedBundleID ?? ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier()))?.lowercased()
        let prefs = Preferences.shared
        let userExplicitlyChoseMarkedText =
            prefs.presentationModePreference == .markedText ||
            (bundleID != nil && prefs.appModeOverrides[bundleID!] == .markedText)

        let attrString = MarkedTextStyleResolver.attributedMarkedText(
            text,
            userExplicitlyChoseMarkedText: userExplicitlyChoseMarkedText,
            stealthStyle: prefs.stealthMarkedTextStyle
        )
        let textLen = text.utf16.count
        client.setMarkedText(attrString,
                             selectionRange: NSRange(location: textLen, length: 0),
                             replacementRange: replacementRange)
        hasActiveMarkedText = true
        if replacementRange.location != NSNotFound {
            compositionStartLocation = replacementRange.location
            virtualCursorLocation = replacementRange.location + textLen
            return NSRange(location: virtualCursorLocation, length: 0)
        } else {
            let postSel = client.selectedRange()
            if postSel.location != NSNotFound && postSel.location >= textLen {
                compositionStartLocation = postSel.location - textLen
                virtualCursorLocation = postSel.location
            }
            return postSel
        }
    }

    override func commitComposition(_ sender: Any!) {
        guard let client = resolveTextClient(sender) else { return }
        if engine.isComposing {
            if Self.isBrowserOmniboxSession && !hasActiveMarkedText {
                cancelComposition()
                return
            }
            let bundleID = ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier())
            let appCategory = ClientAdapter.classify(bundleIdentifier: bundleID)
            let prefs = Preferences.shared
            var mode = ClientAdapter.presentationMode(
                for: appCategory,
                bundleIdentifier: bundleID,
                terminalDirectEnabled: prefs.terminalDirectMode,
                passthroughRemoteApps: prefs.passthroughRemoteApps,
                preference: prefs.presentationModePreference,
                appOverrides: prefs.appModeOverrides
            )
            if (hasActiveMarkedText || (explicitRangeDisabledForCurrentFocus && appCategory == .chromium && !Self.isBrowserOmniboxSession)) &&
                mode == .directReplacement {
                mode = .markedText
            }
            let selection = effectiveSelection(for: client.selectedRange())
            _ = commitWordWithBilingualCheck(client: client, presentationMode: mode, selection: selection)
        }
        pendingMacroUndo = nil
        editCaretBack = Self.caretDisarmed
        isEditingInTerminalOverlay = false
        hasActiveMarkedText = false
    }

    override func cancelComposition() {
        pendingMacroUndo = nil
        session.reset()
        editCaretBack = Self.caretDisarmed
        virtualCursorLocation = NSNotFound
        compositionStartLocation = NSNotFound
        lastCommittedWordStartLocation = NSNotFound
        didEditMarkedTextInComposition = false
        isEditingInTerminalOverlay = false
        resetSelectionDrift()
        hasActiveMarkedText = false
    }

    override func activateServer(_ sender: Any!) {
        if !(sender is IMKClientProtocol) {
            super.activateServer(sender)
        }
        // A focus change is the right moment to pick up an edited typing-modes.yml:
        // one stat, off the keystroke path, so a new per-app rule applies without a
        // rebuild or a relaunch.
        ClientAdapter.reloadPresentationRulesIfChanged()
        MacroEngine.shared.reloadAllFromDiskIfChanged()
        LabTraceSpool.refreshActiveSessionFromDisk()
        applyPreferences()
        session.reset()
        session.clearContext()
        latinSession.reset()
        hasActiveMarkedText = false
        precededByTechnicalDelimiter = false
        followsDot = false
        clearPostSpaceRearm()
        editCaretBack = Self.caretDisarmed
        virtualCursorLocation = NSNotFound
        compositionStartLocation = NSNotFound
        lastCommittedWordStartLocation = NSNotFound
        didEditMarkedTextInComposition = false
        isEditingInTerminalOverlay = false
        explicitRangeDisabledForCurrentFocus = false
        chromiumDirectMismatchCount = 0
        lastBackspaceTime = 0
        resetSelectionDrift()
        lastClientIdentifier = nil
        lastActiveClientObject = sender as AnyObject

        let currentBaseLayoutID = InputSourceDoctor.currentKeyboardLayoutInputSourceID()
        if InputSourceStatus.shouldOverrideBaseKeyboardLayoutToABC(
            currentLayoutID: currentBaseLayoutID,
            enforceABCBaseLayout: Preferences.shared.enforceABCBaseLayout
        ), let client = resolveTextClient(sender) {
            client.overrideKeyboard(withKeyboardNamed: "com.apple.keylayout.ABC")
        }
        if let client = resolveTextClient(sender) {
            let bundleID = ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier())
            ClientAdapter.prewarmBundleClassification(bundleIdentifier: bundleID)
            syncPerAppLanguageIfNeeded(bundleID: bundleID)
            traceLab("activateServer", bundleID: bundleID, detail: "activated")
        }

        #if DEBUG
        NSLog("VieLotusIMController: Activated")
        #endif
    }

    override func deactivateServer(_ sender: Any!) {
        if let client = resolveTextClient(sender ?? lastActiveClientObject) {
            traceLab(
                "deactivateServer",
                bundleID: ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier()),
                detail: "hadMarked=\(hasActiveMarkedText)"
            )
        }
        if hasActiveMarkedText, let client = resolveTextClient(sender ?? lastActiveClientObject) {
            let pendingText = composingWord.isEmpty ? session.currentOutput() : composingWord
            if !pendingText.isEmpty {
                client.insertText(pendingText, replacementRange: NSRange(location: NSNotFound, length: 0))
            } else {
                client.setMarkedText("", selectionRange: NSRange(location: 0, length: 0), replacementRange: NSRange(location: NSNotFound, length: 0))
            }
        }
        let deactivateBundleID = resolveTextClient(sender ?? lastActiveClientObject)
            .flatMap { ClientAdapter.resolveBundleIdentifier($0.bundleIdentifier()) }
        handleBrowserOmniboxFocusTransition(isBrowser: ClientAdapter.isBrowserApp(bundleIdentifier: deactivateBundleID))
        pendingMacroUndo = nil
        session.reset()
        session.clearContext()
        latinSession.reset()
        hasActiveMarkedText = false
        precededByTechnicalDelimiter = false
        followsDot = false
        clearPostSpaceRearm()
        editCaretBack = Self.caretDisarmed
        virtualCursorLocation = NSNotFound
        compositionStartLocation = NSNotFound
        lastCommittedWordStartLocation = NSNotFound
        didEditMarkedTextInComposition = false
        isEditingInTerminalOverlay = false
        explicitRangeDisabledForCurrentFocus = false
        chromiumDirectMismatchCount = 0
        lastBackspaceTime = 0
        resetSelectionDrift()
        lastClientIdentifier = nil
        lastActiveClientObject = nil
        lastSyncedAppBundleID = nil
        cachedRawClientObject = nil
        cachedWatchdogClientAdapter = nil
        if !(sender is IMKClientProtocol) {
            super.deactivateServer(sender)
        }
        #if DEBUG
        NSLog("VieLotusIMController: Deactivated")
        #endif
    }

    // MARK: - IMKMouseHandling

    override func mouseDown(onCharacterIndex index: Int, coordinate point: NSPoint, withModifier flags: Int, continueTracking keepTracking: UnsafeMutablePointer<ObjCBool>!, client sender: Any!) -> Bool {
        pendingMacroUndo = nil
        clearPostSpaceRearm()
        clearBrowserOmniboxSession()
        editCaretBack = Self.caretDisarmed
        lastCommittedWordStartLocation = NSNotFound
        isEditingInTerminalOverlay = false
        resetSelectionDrift()
        if engine.isComposing {
            if let client = resolveTextClient(sender) {
                let bundleID = ClientAdapter.resolveBundleIdentifier(client.bundleIdentifier())
                let appCategory = ClientAdapter.classify(bundleIdentifier: bundleID)
                let prefs = Preferences.shared
                var mode = ClientAdapter.presentationMode(
                    for: appCategory,
                    bundleIdentifier: bundleID,
                    terminalDirectEnabled: prefs.terminalDirectMode,
                    passthroughRemoteApps: prefs.passthroughRemoteApps,
                    preference: prefs.presentationModePreference,
                    appOverrides: prefs.appModeOverrides
                )
                if hasActiveMarkedText && mode == .directReplacement {
                    mode = .markedText
                }
                if mode == .terminalDirect {
                    cancelComposition()
                } else {
                    let selection = effectiveSelection(for: client.selectedRange())
                    _ = commitWordWithBilingualCheck(client: client, presentationMode: mode, selection: selection)
                }
            } else {
                cancelComposition()
            }
        }
        session.clearContext()
        latinSession.reset()
        return false // Do not consume mouse clicks; allow client to position caret/selection
    }

    // MARK: - Native Menu Bar Context Menu

    static func extractMenuCommand(from sender: Any?) -> (item: NSMenuItem?, clientObject: AnyObject?) {
        if let directItem = sender as? NSMenuItem {
            return (directItem, nil)
        }
        if let dict = sender as? [AnyHashable: Any] {
            let item = (dict[kIMKCommandMenuItemName] as? NSMenuItem)
                ?? (dict["IMKCommandMenuItem"] as? NSMenuItem)
            let rawClient = dict[kIMKCommandClientName] ?? dict["IMKCommandClient"]
            let clientObj = rawClient as AnyObject?
            return (item, clientObj)
        }
        return (nil, nil)
    }

    private static func menuSelector(for language: DesktopTypingLanguage) -> Selector {
        switch language {
        case .vietnamese: return #selector(selectMenuLanguageVI(_:))
        case .english: return #selector(selectMenuLanguageEN(_:))
        case .spanish: return #selector(selectMenuLanguageES(_:))
        case .portuguese: return #selector(selectMenuLanguagePT(_:))
        case .french: return #selector(selectMenuLanguageFR(_:))
        case .german: return #selector(selectMenuLanguageDE(_:))
        case .indonesian: return #selector(selectMenuLanguageID(_:))
        case .italian: return #selector(selectMenuLanguageIT(_:))
        }
    }

    private static func clipboardMenuSelector(for mode: ClipboardCharsetMode) -> Selector {
        switch mode {
        case .nfdToNFC: return #selector(convertClipboardNFDToNFC(_:))
        case .tcvn3ToUnicode: return #selector(convertClipboardTCVN3(_:))
        case .vniWindowsToUnicode: return #selector(convertClipboardVNIWindows(_:))
        case .stripDiacritics: return #selector(convertClipboardStripDiacritics(_:))
        case .uppercase: return #selector(convertClipboardUppercase(_:))
        case .lowercase: return #selector(convertClipboardLowercase(_:))
        case .titleCase: return #selector(convertClipboardTitleCase(_:))
        case .unicodeToTcvn3: return #selector(convertClipboardUnicodeToTCVN3(_:))
        case .unicodeToVniWindows: return #selector(convertClipboardUnicodeToVNIWindows(_:))
        }
    }

    override func menu() -> NSMenu! {
        let menu = NSMenu(title: "SenBoard")

        let currentMethod = Preferences.shared.inputMethod
        let uiLang = Preferences.shared.resolvedUILanguage

        let currentLang = Preferences.shared.desktopTypingLanguage
        let addedLangs = Preferences.shared.activeMenuLanguages
        // Show only added languages as top-level 1-click items so the menu stays clean
        // and TextInputMenuAgent dispatches clicks reliably.
        for lang in addedLangs {
            let idx = DesktopTypingLanguage.allCases.firstIndex(of: lang) ?? 0
            let item = NSMenuItem(
                title: "\(lang.flagEmoji) \(lang.shortTitle(uiLanguage: uiLang))",
                action: Self.menuSelector(for: lang),
                keyEquivalent: ""
            )
            item.target = self
            item.tag = 1000 + idx
            item.representedObject = lang.rawValue
            item.state = (lang == currentLang) ? .on : .off
            menu.addItem(item)
        }

        menu.addItem(.separator())

        if addedLangs.count > 1 {
            let hotkeyBadge = Preferences.shared.languageSwitchHotkey.shortBadge
            let cycleTitle = hotkeyBadge.isEmpty
                ? L10n.tr("Đổi ngôn ngữ tiếp theo", "Next Language")
                : L10n.fmt("Đổi ngôn ngữ tiếp theo (%@)", "Next Language (%@)", hotkeyBadge)
            let cycleItem = NSMenuItem(
                title: cycleTitle,
                action: #selector(cycleDesktopTypingLanguageFromMenu(_:)),
                keyEquivalent: ""
            )
            cycleItem.target = self
            menu.addItem(cycleItem)
        }

        if currentLang == .vietnamese {
            let bilingualItem = NSMenuItem(
                title: L10n.tr("Song ngữ thông minh", "Smart Bilingual"),
                action: #selector(toggleSmartBilingual(_:)),
                keyEquivalent: ""
            )
            bilingualItem.target = self
            bilingualItem.state = Preferences.shared.smartBilingual ? .on : .off
            menu.addItem(bilingualItem)

            let telexItem = NSMenuItem(
                title: L10n.tr("Kiểu gõ Telex", "Telex"),
                action: #selector(selectTelexInputMethod(_:)),
                keyEquivalent: ""
            )
            telexItem.target = self
            telexItem.state = currentMethod == .telex ? .on : .off
            menu.addItem(telexItem)

            let vniItem = NSMenuItem(
                title: L10n.tr("Kiểu gõ VNI (1–9)", "VNI (1–9)"),
                action: #selector(selectVNIInputMethod(_:)),
                keyEquivalent: ""
            )
            vniItem.target = self
            vniItem.state = currentMethod == .vni ? .on : .off
            menu.addItem(vniItem)
        } else {
            let autoAccentTitle = (currentLang == .english || currentLang == .indonesian)
                ? L10n.tr("Tự sửa chính tả (Auto-Fix)", "Auto-Fix Spelling")
                : L10n.tr("Tự thêm dấu (Auto-Accent)", "Auto-Accent")
            let autoAccentItem = NSMenuItem(
                title: autoAccentTitle,
                action: #selector(toggleLatinAutoAccent(_:)),
                keyEquivalent: ""
            )
            autoAccentItem.target = self
            autoAccentItem.state = Preferences.shared.latinAutoAccentEnabled ? .on : .off
            menu.addItem(autoAccentItem)
        }

        let perAppItem = NSMenuItem(
            title: L10n.tr("Nhớ ngôn ngữ theo từng App", "Remember Language Per App"),
            action: #selector(toggleRememberLanguagePerApp(_:)),
            keyEquivalent: ""
        )
        perAppItem.target = self
        perAppItem.state = Preferences.shared.rememberLanguagePerApp ? .on : .off
        menu.addItem(perAppItem)

        menu.addItem(.separator())

        let guideItem = NSMenuItem(
            title: L10n.tr("Hướng dẫn thiết lập...", "Setup Guide..."),
            action: #selector(openOnboarding(_:)),
            keyEquivalent: ""
        )
        guideItem.target = self
        menu.addItem(guideItem)

        let settingsShortcut = Preferences.shared.settingsMenuShortcut
        let settingsItem = NSMenuItem(
            title: L10n.tr("Cài đặt SenBoard...", "SenBoard Settings..."),
            action: #selector(openSettings(_:)),
            keyEquivalent: settingsShortcut.keyEquivalent
        )
        if !settingsShortcut.keyEquivalent.isEmpty {
            settingsItem.keyEquivalentModifierMask = settingsShortcut.modifierMask
        }
        settingsItem.target = self
        menu.addItem(settingsItem)

        return menu
    }

    @objc func validateMenuItem(_ menuItem: NSMenuItem) -> Bool {
        true
    }

    // MARK: - Menu Actions

    private func applyClipboardConversion(mode: ClipboardCharsetMode) {
        let pasteboard = NSPasteboard.general
        guard let currentText = pasteboard.string(forType: .string),
              !currentText.isEmpty else {
            return
        }
        let converted = ClipboardCharsetConverter.convert(currentText, mode: mode)
        guard !converted.utf16.elementsEqual(currentText.utf16) else {
            return
        }
        pasteboard.clearContents()
        pasteboard.setString(converted, forType: .string)
    }

    @objc private func convertClipboardNFDToNFC(_ sender: Any?) {
        applyClipboardConversion(mode: .nfdToNFC)
    }

    @objc private func convertClipboardTCVN3(_ sender: Any?) {
        applyClipboardConversion(mode: .tcvn3ToUnicode)
    }

    @objc private func convertClipboardVNIWindows(_ sender: Any?) {
        applyClipboardConversion(mode: .vniWindowsToUnicode)
    }

    @objc private func convertClipboardStripDiacritics(_ sender: Any?) {
        applyClipboardConversion(mode: .stripDiacritics)
    }

    @objc private func convertClipboardUppercase(_ sender: Any?) {
        applyClipboardConversion(mode: .uppercase)
    }

    @objc private func convertClipboardLowercase(_ sender: Any?) {
        applyClipboardConversion(mode: .lowercase)
    }

    @objc private func convertClipboardTitleCase(_ sender: Any?) {
        applyClipboardConversion(mode: .titleCase)
    }

    @objc private func convertClipboardUnicodeToTCVN3(_ sender: Any?) {
        applyClipboardConversion(mode: .unicodeToTcvn3)
    }

    @objc private func convertClipboardUnicodeToVNIWindows(_ sender: Any?) {
        applyClipboardConversion(mode: .unicodeToVniWindows)
    }

    @objc private func convertClipboardCharset(_ sender: Any?) {
        let (menuItem, _) = Self.extractMenuCommand(from: sender)
        let mode: ClipboardCharsetMode? = {
            if let raw = menuItem?.representedObject as? String,
               let parsed = ClipboardCharsetMode(rawValue: raw) {
                return parsed
            }
            if let tag = menuItem?.tag {
                let idx = tag - 2000
                let all = ClipboardCharsetMode.allCases
                if idx >= 0 && idx < all.count {
                    return all[idx]
                }
            }
            if let title = menuItem?.title {
                return ClipboardCharsetMode.allCases.first {
                    $0.localizedMenuTitle == title || $0.localizedCompactMenuTitle == title
                }
            }
            return nil
        }()
        guard let mode else { return }
        applyClipboardConversion(mode: mode)
    }

    private var activeQuickPhraseLanguageForMenu: QuickPhraseLanguage {
        Preferences.shared.desktopTypingLanguage.quickPhraseLanguage
    }

    private func resolveTargetExternalBundleID(preferredClientObject: AnyObject? = nil) -> String? {
        let activeClient = resolveTextClient(preferredClientObject)
            ?? resolveTextClient(self.client())
            ?? resolveTextClient(lastActiveClientObject)
        let candidate = ClientAdapter.resolveBundleIdentifier(activeClient?.bundleIdentifier())
        if Preferences.isTrackableAppBundleID(candidate) {
            Self.recordExternalAppBundleID(candidate)
            return candidate?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        }
        return Self.lastExternalAppBundleID
    }

    private func syncPerAppLanguageIfNeeded(bundleID: String?) {
        guard Preferences.isTrackableAppBundleID(bundleID),
              let normalized = bundleID?.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() else {
            return
        }
        Self.recordExternalAppBundleID(normalized)
        guard normalized != lastSyncedAppBundleID else { return }
        lastSyncedAppBundleID = normalized
        guard Preferences.shared.rememberLanguagePerApp else { return }
        let target = Preferences.shared.resolvedLanguage(forBundleID: normalized)
        if target != Preferences.shared.desktopTypingLanguage {
            Preferences.shared.applyRuntimeLanguageFromAppSwitch(target)
            applyPreferences()
        }
    }

    private func applyMenuLanguageSelection(_ lang: DesktopTypingLanguage, sender: Any?) {
        if hasActiveMarkedText || engine.isComposing {
            cancelComposition()
        }
        latinSession.reset()
        let (_, clientObj) = Self.extractMenuCommand(from: sender)
        let bundleID = resolveTargetExternalBundleID(preferredClientObject: clientObj)
        Preferences.shared.selectLanguage(lang, forBundleID: bundleID)
        lastSyncedAppBundleID = bundleID
        applyPreferences()
        LanguageSwitchHUD.shared.show(language: lang, uiLanguage: Preferences.shared.resolvedUILanguage)
    }

    @objc private func selectMenuLanguageVI(_ sender: Any?) { applyMenuLanguageSelection(.vietnamese, sender: sender) }
    @objc private func selectMenuLanguageEN(_ sender: Any?) { applyMenuLanguageSelection(.english, sender: sender) }
    @objc private func selectMenuLanguageES(_ sender: Any?) { applyMenuLanguageSelection(.spanish, sender: sender) }
    @objc private func selectMenuLanguagePT(_ sender: Any?) { applyMenuLanguageSelection(.portuguese, sender: sender) }
    @objc private func selectMenuLanguageFR(_ sender: Any?) { applyMenuLanguageSelection(.french, sender: sender) }
    @objc private func selectMenuLanguageDE(_ sender: Any?) { applyMenuLanguageSelection(.german, sender: sender) }
    @objc private func selectMenuLanguageID(_ sender: Any?) { applyMenuLanguageSelection(.indonesian, sender: sender) }
    @objc private func selectMenuLanguageIT(_ sender: Any?) { applyMenuLanguageSelection(.italian, sender: sender) }

    @objc private func selectDesktopTypingLanguage(_ sender: Any?) {
        let (menuItem, _) = Self.extractMenuCommand(from: sender)
        let lang: DesktopTypingLanguage? = {
            if let raw = menuItem?.representedObject as? String,
               let parsed = DesktopTypingLanguage(rawValue: raw) {
                return parsed
            }
            if let tag = menuItem?.tag {
                let idx = tag - 1000
                let available = DesktopTypingLanguage.availableCases
                if idx >= 0 && idx < available.count {
                    return available[idx]
                }
            }
            return nil
        }()
        guard let lang else { return }
        applyMenuLanguageSelection(lang, sender: sender)
    }

    @objc private func cycleDesktopTypingLanguageFromMenu(_ sender: Any?) {
        if hasActiveMarkedText || engine.isComposing {
            cancelComposition()
        }
        latinSession.reset()
        let (_, clientObj) = Self.extractMenuCommand(from: sender)
        let bundleID = resolveTargetExternalBundleID(preferredClientObject: clientObj)
        let nextLang = Preferences.shared.cycleNextLanguage(forBundleID: bundleID)
        lastSyncedAppBundleID = bundleID
        applyPreferences()
        LanguageSwitchHUD.shared.show(
            language: nextLang,
            uiLanguage: Preferences.shared.resolvedUILanguage,
            hotkeyHint: Preferences.shared.languageSwitchHotkey.shortBadge
        )
    }

    @objc private func toggleRememberLanguagePerApp(_ sender: Any?) {
        Preferences.shared.rememberLanguagePerApp.toggle()
    }

    @objc private func toggleSmartBilingual(_ sender: Any?) {
        if hasActiveMarkedText || engine.isComposing {
            cancelComposition()
        }
        Preferences.shared.smartBilingual.toggle()
        applyPreferences()
    }

    @objc private func toggleLatinAutoAccent(_ sender: Any?) {
        Preferences.shared.latinAutoAccentEnabled.toggle()
        latinSession.reset()
        applyPreferences()
    }

    private func handleLatinKeystroke(
        event: NSEvent,
        client: IMKClientProtocol,
        selection: NSRange,
        presentationMode: PresentationMode,
        preferences: Preferences
    ) -> Bool {
        let disallowedMods = event.modifierFlags.intersection([.command, .control, .option])
        if !disallowedMods.isEmpty {
            latinSession.reset()
            return false
        }

        // Backspace (keyCode 51): single-press undo of the most recent auto-accent / macro expansion
        if event.keyCode == 51 {
            if selection.length > 0 {
                latinSession.reset()
                return false
            }
            switch latinSession.handleBackspace() {
            case .passthrough:
                return false
            case .undo(let expectedHostSuffix, let restoreText):
                if presentationMode == .terminalDirect {
                    let bs = String(repeating: "\u{7F}", count: expectedHostSuffix.count)
                    client.insertText(bs + restoreText, replacementRange: NSRange(location: NSNotFound, length: 0))
                    return true
                }
                let expectedLen = (expectedHostSuffix as NSString).length
                guard selection.location != NSNotFound,
                      selection.location >= expectedLen else {
                    return false
                }
                let range = NSRange(location: selection.location - expectedLen, length: expectedLen)
                guard let actual = client.attributedSubstring(from: range)?.string,
                      !actual.isEmpty,
                      !actual.contains("\u{FFFC}"),
                      actual.precomposedStringWithCanonicalMapping == expectedHostSuffix.precomposedStringWithCanonicalMapping else {
                    return false
                }
                client.insertText(restoreText, replacementRange: range)
                return true
            }
        }

        // Escape, Home, End, PageUp, PageDown, ForwardDelete, Arrow keys reset Latin token buffer
        let nonTypingKeyCodes: Set<UInt16> = [53, 115, 116, 117, 119, 121, 123, 124, 125, 126]
        if nonTypingKeyCodes.contains(event.keyCode) {
            latinSession.reset()
            return false
        }

        let inputChar: Character
        if event.keyCode == 36 || event.keyCode == 76 {
            inputChar = "\n"
        } else if event.keyCode == 48 {
            inputChar = "\t"
        } else {
            guard let chars = event.characters, chars.count == 1, let first = chars.first else {
                latinSession.reset()
                return false
            }
            inputChar = first
        }

        let action = latinSession.feed(
            character: inputChar,
            autoAccentEnabled: preferences.latinAutoAccentEnabled,
            macroEnabled: preferences.macroEnabled
        )

        switch action {
        case .passthrough:
            return false
        case .replace(let rep):
            if presentationMode == .terminalDirect {
                let bs = String(repeating: "\u{7F}", count: rep.rawToken.count)
                client.insertText(bs + rep.replacement + rep.boundary, replacementRange: NSRange(location: NSNotFound, length: 0))
                return true
            }
            let rawLen = (rep.rawToken as NSString).length
            guard selection.location != NSNotFound,
                  selection.location >= rawLen else {
                return false
            }
            let range = NSRange(location: selection.location - rawLen, length: rawLen)
            guard let actual = client.attributedSubstring(from: range)?.string,
                  !actual.isEmpty,
                  !actual.contains("\u{FFFC}"),
                  actual.precomposedStringWithCanonicalMapping == rep.rawToken.precomposedStringWithCanonicalMapping else {
                return false
            }
            client.insertText(rep.replacement + rep.boundary, replacementRange: range)
            return true
        }
    }

    @objc private func insertQuickPhrase(_ sender: Any?) {
        let (menuItem, clientObj) = Self.extractMenuCommand(from: sender)
        let candidatePhrase = (menuItem?.representedObject as? String) ?? menuItem?.title
        guard let phrase = candidatePhrase, !phrase.isEmpty else {
            return
        }
        let targetClient = resolveTextClient(clientObj)
            ?? resolveTextClient(self.client())
            ?? resolveTextClient(lastActiveClientObject)
        if let client = targetClient {
            if hasActiveMarkedText || engine.isComposing {
                cancelComposition()
            }
            client.insertText(phrase, replacementRange: NSRange(location: NSNotFound, length: 0))
            return
        }
        let pasteboard = NSPasteboard.general
        pasteboard.clearContents()
        pasteboard.setString(phrase, forType: .string)
    }

    @objc private func selectTelexInputMethod(_ sender: Any?) {
        Preferences.shared.inputMethod = .telex
        applyPreferences()
    }

    @objc private func selectVNIInputMethod(_ sender: Any?) {
        Preferences.shared.inputMethod = .vni
        applyPreferences()
    }

    @objc private func openOnboarding(_ sender: Any?) {
        OnboardingWindowManager.shared.show(resetToStart: true)
    }

    @objc private func openSettings(_ sender: Any?) {
        SettingsWindowManager.shared.showSettingsWindow()
    }

    /// Verifies that the host's on-screen text immediately before `cursorLocation` still matches
    /// `expectedWord` before reopening a committed word via `editAt` / `editBackspaceAt`.
    /// Returns `false` if the host (e.g. macOS Autocorrect / Text Replacement) mutated the word on screen.
    private func verifyHostCommittedWordMatches(
        expectedWord: String,
        cursorLocation: Int,
        presentationMode: PresentationMode,
        client: IMKClientProtocol
    ) -> Bool {
        guard !expectedWord.isEmpty,
              presentationMode != .terminalDirect,
              cursorLocation != NSNotFound else {
            return true
        }
        let expectedLen = (expectedWord as NSString).length
        guard cursorLocation >= expectedLen else {
            return false
        }
        if !lastBackspaceDidNotMoveSelection,
           lastCommittedWordStartLocation != NSNotFound,
           cursorLocation > lastCommittedWordStartLocation,
           cursorLocation - lastCommittedWordStartLocation != expectedLen {
            return false
        }
        let range = NSRange(location: cursorLocation - expectedLen, length: expectedLen)
        guard let actual = client.attributedSubstring(from: range)?.string,
              !actual.isEmpty,
              !actual.contains("\u{FFFC}") else {
            return true
        }
        return actual.precomposedStringWithCanonicalMapping == expectedWord.precomposedStringWithCanonicalMapping
    }
}
