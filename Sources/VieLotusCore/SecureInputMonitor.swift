// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation
import Dispatch
#if os(macOS)
import Cocoa
#endif

/// State snapshot of macOS system-wide Secure Event Input.
public struct SecureInputState: Equatable, Sendable {
    public let isActive: Bool
    public let holderPID: Int32?
    public let holderName: String?
    public let holderBundleID: String?
    /// `true` when macOS reports `loginwindow` as the holder (typically after screen lock/unlock)
    /// while another app may still be holding Secure Input underneath.
    public let maskedByLoginWindow: Bool

    public init(
        isActive: Bool,
        holderPID: Int32? = nil,
        holderName: String? = nil,
        holderBundleID: String? = nil,
        maskedByLoginWindow: Bool = false
    ) {
        self.isActive = isActive
        self.holderPID = holderPID
        self.holderName = holderName
        self.holderBundleID = holderBundleID
        self.maskedByLoginWindow = maskedByLoginWindow
    }

    public static let inactive = SecureInputState(isActive: false)
}

/// Provider protocol for querying system Secure Event Input.
public protocol SecureInputProvider: Sendable {
    func queryState() -> SecureInputState
}

/// Default system provider for macOS.
public final class SystemSecureInputProvider: SecureInputProvider, @unchecked Sendable {
    #if os(macOS)
    private typealias IsSecureEventInputEnabledFunc = @convention(c) () -> DarwinBoolean

    /// Resolve HIToolbox `IsSecureEventInputEnabled` once per process lifetime to avoid
    /// repeated `dlopen`/`dlsym`/`dlclose` dyld lock churn over multi-day typing sessions.
    private static let isSecureEventInputEnabledFn: IsSecureEventInputEnabledFunc? = {
        guard let handle = dlopen(nil, RTLD_NOW) else { return nil }
        defer { dlclose(handle) }
        guard let sym = dlsym(handle, "IsSecureEventInputEnabled") else { return nil }
        return unsafeBitCast(sym, to: IsSecureEventInputEnabledFunc.self)
    }()
    #endif

    public init() {}

    public func queryState() -> SecureInputState {
        #if os(macOS)
        let isEnabled = Self.isSecureEventInputEnabledFn?().boolValue ?? false

        guard isEnabled else {
            return .inactive
        }

        // 2. Discover holder PID via CGSessionCopyCurrentDictionary
        var holderPID: pid_t? = nil
        var holderName: String? = nil
        var holderBundleID: String? = nil

        if let sessionDict = CGSessionCopyCurrentDictionary() as? [String: Any],
           let pidNum = sessionDict["kCGSSessionSecureInputPID"] as? NSNumber {
            let pid = pidNum.int32Value
            if pid > 0 {
                holderPID = pid
                if let app = NSRunningApplication(processIdentifier: pid) {
                    holderName = app.localizedName
                    holderBundleID = app.bundleIdentifier
                }
            }
        }

        return SecureInputState(
            isActive: true,
            holderPID: holderPID,
            holderName: holderName,
            holderBundleID: holderBundleID
        )
        #else
        return .inactive
        #endif
    }
}

/// `SecureInputMonitor` monitors system-wide password fields and secure sessions (e.g. Keychain, 1Password, sudo).
///
/// When Secure Event Input is active:
/// 1. Keyboard events are blocked from IME synthesis.
/// 2. `VieLotusIMController` immediately enters raw pass-through to avoid corrupted buffers or delays.
/// 3. When Secure Input is released, the monitor detects the transition and resumes composition cleanly.
public final class SecureInputMonitor: @unchecked Sendable {
    public static let shared = SecureInputMonitor()

    private let lock = NSLock()
    private var _provider: SecureInputProvider
    private var lastState: SecureInputState = .inactive
    private var lastNonLoginWindowHolder: (pid: Int32?, name: String?, bundleID: String?)?
    private var lastQueryNanos: UInt64 = 0
    private let queryThrottleNanos: UInt64 = 30_000_000 // 30ms throttle for rapid keystroke loops

    private static func isLoginWindowHolder(bundleID: String?, name: String?) -> Bool {
        if bundleID?.lowercased() == "com.apple.loginwindow" {
            return true
        }
        return name?.lowercased() == "loginwindow"
    }

    /// Reconciles raw OS Secure Input state with the last observed non-`loginwindow` holder.
    /// After macOS screen lock/unlock, `kCGSSessionSecureInputPID` frequently flips to `loginwindow`
    /// even though an earlier app (e.g. Chrome Remote Desktop, 1Password, Terminal) still holds the lock.
    private func resolveStateLocked(_ fresh: SecureInputState) -> SecureInputState {
        guard fresh.isActive else {
            lastNonLoginWindowHolder = nil
            return fresh
        }
        if Self.isLoginWindowHolder(bundleID: fresh.holderBundleID, name: fresh.holderName) {
            if let prior = lastNonLoginWindowHolder {
                return SecureInputState(
                    isActive: true,
                    holderPID: prior.pid,
                    holderName: prior.name,
                    holderBundleID: prior.bundleID,
                    maskedByLoginWindow: true
                )
            }
            return SecureInputState(
                isActive: true,
                holderPID: fresh.holderPID,
                holderName: fresh.holderName,
                holderBundleID: fresh.holderBundleID,
                maskedByLoginWindow: true
            )
        }
        if fresh.holderName != nil || fresh.holderBundleID != nil {
            lastNonLoginWindowHolder = (fresh.holderPID, fresh.holderName, fresh.holderBundleID)
        }
        return fresh
    }

    public var provider: SecureInputProvider {
        get {
            lock.lock()
            defer { lock.unlock() }
            return _provider
        }
        set {
            lock.lock()
            _provider = newValue
            lastQueryNanos = 0
            lastNonLoginWindowHolder = nil
            lock.unlock()
        }
    }

    public init(provider: SecureInputProvider = SystemSecureInputProvider()) {
        self._provider = provider
    }

    /// Fast-checked property indicating whether Secure Input is active.
    public var isSecureInputActive: Bool {
        currentState.isActive
    }

    /// Queries the current snapshot with a microsecond-level throttle (thread-safe & underflow-safe).
    public var currentState: SecureInputState {
        let now = DispatchTime.now().uptimeNanoseconds
        lock.lock()
        if lastQueryNanos > 0 && now >= lastQueryNanos && (now - lastQueryNanos) < queryThrottleNanos {
            let cached = lastState
            lock.unlock()
            return cached
        }
        let activeProvider = _provider
        lock.unlock()

        let fresh = activeProvider.queryState()
        lock.lock()
        let resolved = resolveStateLocked(fresh)
        lastQueryNanos = now
        lastState = resolved
        lock.unlock()
        return resolved
    }

    /// Forces an immediate unthrottled refresh.
    @discardableResult
    public func refresh() -> SecureInputState {
        let now = DispatchTime.now().uptimeNanoseconds
        lock.lock()
        let activeProvider = _provider
        lock.unlock()

        let fresh = activeProvider.queryState()
        lock.lock()
        let resolved = resolveStateLocked(fresh)
        lastQueryNanos = now
        lastState = resolved
        lock.unlock()
        return resolved
    }

    /// Clears cached Secure Input state (e.g. on system sleep/wake or screen unlock).
    /// Intentionally preserves `lastNonLoginWindowHolder` until the OS confirms `isActive == false`
    /// so an immediate post-unlock `loginwindow` PID still surfaces the real underlying holder.
    public func invalidate() {
        lock.lock()
        lastQueryNanos = 0
        lastState = .inactive
        lock.unlock()
    }
}
