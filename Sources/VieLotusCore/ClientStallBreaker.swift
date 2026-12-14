// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation
import Dispatch
#if canImport(os.lock)
import os.lock
#endif

/// `ClientStallBreaker` detects when an external host application (e.g. Chrome, VS Code, Excel)
/// stalls or deadlocks during synchronous InputMethodKit IPC calls.
///
/// If a client application takes longer than `stallThresholdMs` (default 150ms) to respond,
/// or if an operation times out, the breaker marks that application's `bundleIdentifier`
/// as *degraded* for `degradationDurationSec` (default 5.0s).
///
/// While degraded, `VieLotusIMController` immediately passes through raw keystrokes
/// without blocking on synchronous IPC, preventing the entire macOS IME subsystem from hanging.
public final class ClientStallBreaker: @unchecked Sendable {
    public static let shared = ClientStallBreaker()

    #if canImport(os.lock)
    private var lock = os_unfair_lock()
    #else
    private let lock = NSLock()
    #endif
    private var degradedClients: [String: UInt64] = [:]
    private var inFlightOperations: [String: (token: UInt64, startNanos: UInt64)] = [:]
    private var nextOperationToken: UInt64 = 0
    private static let maxTrackedClients = 256

    /// Fast-path boolean to skip dictionary lookups when no apps are degraded or in-flight.
    public private(set) var anyDegraded: Bool = false
    private var anyInFlight: Bool = false

    /// Current number of tracked degraded client entries (for diagnostics/endurance testing).
    public var degradedClientCount: Int {
        withLock { degradedClients.count }
    }

    /// Latency threshold in milliseconds before a client is flagged as stalled.
    public var stallThresholdMs: Double = 150.0

    /// Duration in seconds to keep a stalled client in degraded (pass-through) mode.
    public var degradationDurationSec: Double = 5.0

    public init() {}

    @inline(__always)
    private func withLock<T>(_ block: () -> T) -> T {
        #if canImport(os.lock)
        os_unfair_lock_lock(&lock)
        defer { os_unfair_lock_unlock(&lock) }
        return block()
        #else
        lock.lock()
        defer { lock.unlock() }
        return block()
        #endif
    }

    @inline(__always)
    private static func saturatingDeadline(now: UInt64, durationSec: Double) -> UInt64 {
        let clampedSec = max(0.0, durationSec)
        let delta = clampedSec >= 3600.0 ? UInt64(3600) * 1_000_000_000 : UInt64(clampedSec * 1_000_000_000.0)
        let (sum, overflow) = now.addingReportingOverflow(delta)
        return overflow ? UInt64.max : sum
    }

    private func pruneExpiredLocked(now: UInt64) {
        if !degradedClients.isEmpty {
            degradedClients = degradedClients.filter { now < $0.value }
            if degradedClients.count > Self.maxTrackedClients {
                degradedClients.removeAll(keepingCapacity: true)
            }
        }
        anyDegraded = !degradedClients.isEmpty
        if inFlightOperations.count > Self.maxTrackedClients {
            inFlightOperations.removeAll(keepingCapacity: true)
            anyInFlight = false
        }
    }

    /// Checks if a client bundle is currently in a degraded pass-through state,
    /// or if an in-flight synchronous IPC call for that bundle has exceeded `stallThresholdMs`.
    public func isDegraded(bundleIdentifier: String?) -> Bool {
        guard (anyDegraded || anyInFlight), let bundleID = bundleIdentifier, !bundleID.isEmpty else {
            return false
        }

        return withLock {
            let now = DispatchTime.now().uptimeNanoseconds

            if let inFlight = inFlightOperations[bundleID], now >= inFlight.startNanos {
                let elapsedMs = Double(now - inFlight.startNanos) / 1_000_000.0
                if elapsedMs > stallThresholdMs {
                    pruneExpiredLocked(now: now)
                    let expireNanos = Self.saturatingDeadline(now: now, durationSec: degradationDurationSec)
                    degradedClients[bundleID] = expireNanos
                    anyDegraded = true
                    return true
                }
            }

            guard let expireTime = degradedClients[bundleID] else {
                // Sweep stale entries from previously exited apps so `anyDegraded` can return to false.
                if !degradedClients.isEmpty {
                    pruneExpiredLocked(now: now)
                }
                return false
            }

            if now < expireTime {
                return true
            }

            // Expired — restore client and sweep any other expired entries
            degradedClients.removeValue(forKey: bundleID)
            pruneExpiredLocked(now: now)
            return false
        }
    }

    /// Explicitly marks a client application as degraded.
    public func markDegraded(bundleIdentifier: String, durationSec: Double? = nil) {
        guard !bundleIdentifier.isEmpty else { return }

        let now = DispatchTime.now().uptimeNanoseconds
        let duration = durationSec ?? degradationDurationSec
        let expireNanos = Self.saturatingDeadline(now: now, durationSec: duration)

        withLock {
            pruneExpiredLocked(now: now)
            degradedClients[bundleIdentifier] = expireNanos
            anyDegraded = true
        }
    }

    /// Clears degradation for a specific bundle, or all bundles if nil.
    public func clear(bundleIdentifier: String? = nil) {
        withLock {
            if let bundleID = bundleIdentifier {
                degradedClients.removeValue(forKey: bundleID)
                inFlightOperations.removeValue(forKey: bundleID)
            } else {
                degradedClients.removeAll(keepingCapacity: true)
                inFlightOperations.removeAll(keepingCapacity: true)
            }
            anyDegraded = !degradedClients.isEmpty
            anyInFlight = !inFlightOperations.isEmpty
        }
    }

    /// Records the latency of a completed client IPC call and triggers degradation if it exceeded the threshold.
    public func recordLatency(bundleIdentifier: String?, operation: String, durationMs: Double) {
        guard let bundleID = bundleIdentifier, !bundleID.isEmpty else { return }
        if durationMs > stallThresholdMs {
            markDegraded(bundleIdentifier: bundleID)
        }
    }

    /// Measures an execution block with an in-flight tracker and watchdog latency check,
    /// flagging degradation if the synchronous IPC call stalls.
    public func executeWithWatchdog<T>(bundleIdentifier: String?, operation: String, block: () throws -> T) rethrows -> T {
        let start = DispatchTime.now().uptimeNanoseconds
        var token: UInt64 = 0
        if let bundleID = bundleIdentifier, !bundleID.isEmpty {
            withLock {
                nextOperationToken &+= 1
                token = nextOperationToken
                inFlightOperations[bundleID] = (token: token, startNanos: start)
                anyInFlight = true
            }
        }
        defer {
            let end = DispatchTime.now().uptimeNanoseconds
            let elapsedMs = end >= start ? Double(end - start) / 1_000_000.0 : 0.0
            if let bundleID = bundleIdentifier, !bundleID.isEmpty {
                withLock {
                    if inFlightOperations[bundleID]?.token == token {
                        inFlightOperations.removeValue(forKey: bundleID)
                        anyInFlight = !inFlightOperations.isEmpty
                    }
                    if elapsedMs > stallThresholdMs {
                        pruneExpiredLocked(now: end)
                        let expireNanos = Self.saturatingDeadline(now: end, durationSec: degradationDurationSec)
                        degradedClients[bundleID] = expireNanos
                        anyDegraded = true
                    }
                }
            }
        }
        return try block()
    }
}
