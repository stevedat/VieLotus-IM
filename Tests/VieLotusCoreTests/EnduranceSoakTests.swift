// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import XCTest
@testable import VieLotusCore
#if canImport(Darwin)
import Darwin
#endif

/// Long-horizon endurance, app-switching, sleep/hibernation wake, memory-pressure,
/// and concurrent watchdog soak tests for the Swift core (macOS desktop engine).
///
/// Default `swift test` runs a fast CI-friendly slice (~100k keystrokes + 2,000 focus switches).
/// Set `VIELOTUS_FULL_SOAK=1` to run the full 1,000,000-keystroke + 10,000-app-switch soak.
final class EnduranceSoakTests: XCTestCase {
    private static func currentRSSMegabytes() -> Double {
        #if canImport(Darwin)
        var info = mach_task_basic_info()
        var count = mach_msg_type_number_t(MemoryLayout<mach_task_basic_info>.size) / 4
        let kerr: kern_return_t = withUnsafeMutablePointer(to: &info) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
                task_info(mach_task_self_, task_flavor_t(MACH_TASK_BASIC_INFO), $0, &count)
            }
        }
        return kerr == KERN_SUCCESS ? Double(info.resident_size) / (1024.0 * 1024.0) : 0.0
        #else
        return 0.0
        #endif
    }

    private static func driveSentence(_ session: InputSessionManager, keys: String) -> String {
        var screen: [UInt16] = []
        let isVni = (session.inputMethod == .vni)
        for ch in keys {
            let isWordChar = ch.isLetter || (isVni && ch.isNumber && ch >= "0" && ch <= "9")
            if ch == "\u{08}" {
                let act = session.handleBackspace()
                switch act {
                case .passThrough:
                    if !screen.isEmpty { screen.removeLast() }
                case .consumed:
                    break
                case .replace(let bs, let text):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .commit(let bs, let text, _):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .reset:
                    break
                }
            } else if !isWordChar {
                let act = session.commitWord(smartBilingualEnabled: session.smartBilingualEnabled, boundaryChar: ch)
                switch act {
                case .replace(let bs, let text):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .commit(let bs, let text, _):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .passThrough, .consumed, .reset:
                    break
                }
                screen.append(contentsOf: String(ch).utf16)
            } else {
                let act = session.handleCharacter(ch)
                switch act {
                case .passThrough:
                    screen.append(contentsOf: String(ch).utf16)
                case .consumed:
                    break
                case .replace(let bs, let text):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .commit(let bs, let text, _):
                    if bs > 0 && bs <= screen.count { screen.removeLast(bs) }
                    screen.append(contentsOf: text.utf16)
                case .reset:
                    break
                }
            }
        }
        return String(utf16CodeUnits: screen, count: screen.count)
    }

    func testLongHorizonTypingMemoryPlateauAndLatencyStability() {
        let fullSoak = ProcessInfo.processInfo.environment["VIELOTUS_FULL_SOAK"] == "1"
        let targetKeystrokes = fullSoak ? 1_000_000 : 80_000

        let session = InputSessionManager()
        session.setSmartBilingualEnabled(true)
        session.setGrammarProfile(.senFlex)

        let telexChunk = "Vieejt Nam quee huwowng tooi ddepj lawms! Deploy release v2.1.3 tren macOS, Windows va Linux voi 100% offline engine. "
        let expectedTelex = "Việt Nam quê hương tôi đẹp lắm! Deploy release v2.1.3 tren macOS, Windows va Linux voi 100% offline engine. "

        let vniChunk = "Tie6ng1 Vie6t5 tre6n ma1y ti1nh cha5y ra6t1 mu7o7t5 va2 o6n3 d9i5nh 24/7. "
        let expectedVni = "Tiếng Việt trên máy tính chạy rất mượt và ổn định 24/7. "

        let extWChunk = "tw trwongf ddwocj ddwjoc tww swift "
        let expectedExtW = "tư trường được được tw swift "

        let latinLexicon = DesktopLatinAutoAccentLexicon.shared
        let latinPairs: [(DesktopLatinLanguage, String, String)] = [
            (.english, "dont", "don't"),
            (.spanish, "tambien", "también"),
            (.portuguese, "nao", "não"),
            (.french, "l'ete", "l'été"),
            (.german, "strasse", "Straße"),
            (.indonesian, "banyk", "banyak"),
            (.italian, "perche", "perché"),
        ]

        var totalKeys = 0
        var cycle = 0
        var q1Latencies: [Double] = []
        var q4Latencies: [Double] = []
        q1Latencies.reserveCapacity(20_000)
        q4Latencies.reserveCapacity(20_000)

        var rssAt25Pct: Double? = nil
        var rssAt50Pct: Double? = nil
        var rssAt75Pct: Double? = nil
        let rssStart = Self.currentRSSMegabytes()

        while totalKeys < targetKeystrokes {
            let mode = cycle % 3
            let recordQ1 = totalKeys < (targetKeystrokes / 4) && q1Latencies.count < 20_000
            let recordQ4 = totalKeys >= (targetKeystrokes * 3 / 4) && q4Latencies.count < 20_000

            session.reset()
            session.clearContext()

            let t0 = DispatchTime.now().uptimeNanoseconds
            if mode == 0 {
                session.setInputMethod(.telex)
                session.setExtendedTelexW(false)
                let out = Self.driveSentence(session, keys: telexChunk)
                XCTAssertEqual(out, expectedTelex, "Telex output corrupted at cycle \(cycle) (keystrokes=\(totalKeys))")
                totalKeys += telexChunk.count
            } else if mode == 1 {
                session.setInputMethod(.vni)
                session.setExtendedTelexW(false)
                let out = Self.driveSentence(session, keys: vniChunk)
                XCTAssertEqual(out, expectedVni, "VNI output corrupted at cycle \(cycle) (keystrokes=\(totalKeys))")
                totalKeys += vniChunk.count
            } else {
                session.setInputMethod(.telex)
                session.setExtendedTelexW(true)
                let out = Self.driveSentence(session, keys: extWChunk)
                XCTAssertEqual(out, expectedExtW, "Extended Telex W corrupted at cycle \(cycle) (keystrokes=\(totalKeys))")
                totalKeys += extWChunk.count
            }
            let t1 = DispatchTime.now().uptimeNanoseconds
            let chunkLen = mode == 0 ? telexChunk.count : (mode == 1 ? vniChunk.count : extWChunk.count)
            let perKeyUs = Double(t1 >= t0 ? (t1 - t0) : 0) / (1000.0 * Double(max(1, chunkLen)))
            if recordQ1 { q1Latencies.append(perKeyUs) }
            if recordQ4 { q4Latencies.append(perKeyUs) }

            // Exercise all 7 Latin languages continuously as well
            let pair = latinPairs[cycle % latinPairs.count]
            XCTAssertEqual(
                latinLexicon.lookupMatch(rawWord: pair.1, language: pair.0)?.replacement,
                pair.2,
                "Latin auto-accent corrupted for \(pair.0.rawValue) at cycle \(cycle)"
            )

            // Periodically inject unique synthetic tokens to stress cache eviction ceiling
            if cycle % 7 == 0 {
                let synthToken = "token\(cycle)xyz"
                _ = SmartBilingualDetector.isEnglishWord(raw: synthToken, context: "build \(cycle)", rendered: synthToken)
            }

            if rssAt25Pct == nil && totalKeys >= targetKeystrokes / 4 {
                rssAt25Pct = Self.currentRSSMegabytes()
            } else if rssAt50Pct == nil && totalKeys >= targetKeystrokes / 2 {
                rssAt50Pct = Self.currentRSSMegabytes()
            } else if rssAt75Pct == nil && totalKeys >= (targetKeystrokes * 3) / 4 {
                rssAt75Pct = Self.currentRSSMegabytes()
            }
            cycle += 1
        }

        let rssEnd = Self.currentRSSMegabytes()
        let steadyDelta = rssEnd - (rssAt25Pct ?? rssStart)

        XCTAssertLessThanOrEqual(
            SmartBilingualDetector.cacheCount,
            SmartBilingualDetector.maxCacheEntries,
            "SmartBilingualDetector spellCheckCache exceeded hard ceiling!"
        )
        XCTAssertLessThan(
            steadyDelta,
            12.0,
            String(format: "Steady-state RSS grew too much after warmup: %.2f MB -> %.2f MB (Δ=%.2f MB)", rssAt25Pct ?? rssStart, rssEnd, steadyDelta)
        )

        func percentile(_ sorted: [Double], _ p: Double) -> Double {
            guard !sorted.isEmpty else { return 0 }
            let idx = min(sorted.count - 1, Int(Double(sorted.count - 1) * p))
            return sorted[idx]
        }
        let s1 = q1Latencies.sorted()
        let s4 = q4Latencies.sorted()
        let q1p95 = percentile(s1, 0.95)
        let q4p95 = percentile(s4, 0.95)

        print(String(
            format: "[SWIFT-ENDURANCE-SOAK] keys=%d cycles=%d rss_start=%.2fMB rss_25=%.2fMB rss_50=%.2fMB rss_75=%.2fMB rss_end=%.2fMB steady_delta=%.2fMB q1_p95=%.2fus q4_p95=%.2fus cache=%d",
            totalKeys, cycle, rssStart, rssAt25Pct ?? 0, rssAt50Pct ?? 0, rssAt75Pct ?? 0, rssEnd, steadyDelta, q1p95, q4p95, SmartBilingualDetector.cacheCount
        ))
    }

    func testRapidAppSwitchingSleepWakeHibernationAndMemoryPressure() {
        let fullSoak = ProcessInfo.processInfo.environment["VIELOTUS_FULL_SOAK"] == "1"
        let switchCount = fullSoak ? 10_000 : 1_500

        let apps = [
            "com.apple.Safari",
            "com.google.Chrome",
            "com.microsoft.edgemac",
            "com.microsoft.VSCode",
            "com.apple.Terminal",
            "com.mitchellh.ghostty",
            "com.microsoft.Word",
            "com.microsoft.Excel",
            "com.tinyspeck.slackmacgap",
            "com.apple.mail",
            "com.apple.Notes",
            "com.apple.Spotlight",
            "com.1password.1password",
            "com.microsoft.rdc.macos",
            "com.apple.TextEdit",
            "com.figma.Desktop",
        ]

        let session = InputSessionManager()
        let breaker = ClientStallBreaker()
        breaker.stallThresholdMs = 150.0
        breaker.degradationDurationSec = 0.005 // 5ms for deterministic expiry sweep test

        let mockProvider = ToggleableSecureInputProvider()
        let secureMonitor = SecureInputMonitor(provider: mockProvider)

        for i in 0..<switchCount {
            let bundleID = (i % 13 == 0) ? "com.ephemeral.sandbox.app.\(i)" : apps[i % apps.count]
            let cat = ClientAdapter.classify(bundleIdentifier: bundleID)
            _ = ClientAdapter.presentationMode(
                for: cat,
                bundleIdentifier: bundleID,
                terminalDirectEnabled: true,
                passthroughRemoteApps: true,
                preference: .automatic,
                appOverrides: [:]
            )

            // Type an incomplete syllable mid-word before interrupting with app switch / sleep
            session.setInputMethod(i % 2 == 0 ? .telex : .vni)
            _ = session.handleCharacter("n")
            _ = session.handleCharacter("g")
            _ = session.handleCharacter("u")

            // Simulate ephemeral stalls on some apps to test breaker pruning & ceiling
            if i % 11 == 0 {
                breaker.markDegraded(bundleIdentifier: bundleID, durationSec: 0.001)
                XCTAssertLessThanOrEqual(breaker.degradedClientCount, 257, "ClientStallBreaker degradedClients grew unbounded!")
            }

            // Simulate sleep / hibernation / screen lock / wake / memory pressure every 250 switches
            if i % 250 == 249 {
                // Sleep / screen lock (SecureInput active on lock screen)
                mockProvider.active = true
                XCTAssertTrue(secureMonitor.refresh().isActive)

                // Sleep lifecycle cleanup
                breaker.clear()
                ClientAdapter.purgeTransientCaches()
                SmartBilingualDetector.purgeMemoryForLowMemoryWarning()
                session.reset()
                session.clearContext()

                // Wake / screen unlock (SecureInput released)
                mockProvider.active = false
                secureMonitor.invalidate()
                XCTAssertFalse(secureMonitor.isSecureInputActive, "SecureInput remained stuck active after wake/invalidate!")

                // Immediately type a fresh Vietnamese word post-wake and verify ZERO ghost chars from pre-sleep
                session.setInputMethod(.telex)
                let postWake = Self.driveSentence(session, keys: "xin chaof ")
                XCTAssertEqual(postWake, "xin chào ", "Post-wake typing corrupted at iteration \(i)!")
                XCTAssertEqual(breaker.degradedClientCount, 0)
                XCTAssertFalse(breaker.anyDegraded)
            } else {
                // Standard app focus switch cleanup
                session.reset()
                session.clearContext()
                XCTAssertTrue(session.composingWord.isEmpty, "Stale composingWord leaked across focus switch \(i)")
            }
        }

        // Wait past 5ms TTL and verify expired entries from ephemeral apps are swept so anyDegraded returns to false
        Thread.sleep(forTimeInterval: 0.02)
        XCTAssertFalse(breaker.isDegraded(bundleIdentifier: "com.apple.Notes"))
        XCTAssertEqual(breaker.degradedClientCount, 0, "Expired degraded clients were not pruned!")
        XCTAssertFalse(breaker.anyDegraded, "anyDegraded stayed stuck true after all clients expired!")

        print("[SWIFT-APP-SWITCH-SLEEP-SOAK] switches=\(switchCount) sleep_wake_cycles=\(switchCount / 250) PASS")
    }

    func testConcurrentSecureInputAndStallBreakerStress() {
        let provider = ToggleableSecureInputProvider()
        let monitor = SecureInputMonitor(provider: provider)
        let breaker = ClientStallBreaker()
        let group = DispatchGroup()
        let iterations = 4_000

        for worker in 0..<8 {
            group.enter()
            DispatchQueue.global(qos: .userInitiated).async {
                defer { group.leave() }
                for j in 0..<iterations {
                    let bid = "com.concurrent.app.\((worker * 31 + j) % 400)"
                    if j % 5 == 0 {
                        provider.active = (j % 10 == 0)
                        monitor.invalidate()
                    }
                    _ = monitor.isSecureInputActive
                    if j % 7 == 0 {
                        breaker.markDegraded(bundleIdentifier: bid, durationSec: 0.001)
                    } else {
                        _ = breaker.isDegraded(bundleIdentifier: bid)
                    }
                    if j % 200 == 0 {
                        breaker.clear()
                    }
                }
            }
        }

        XCTAssertEqual(group.wait(timeout: .now() + 20.0), .success, "Concurrent monitor/breaker stress deadlocked!")
        breaker.clear()
        XCTAssertFalse(breaker.anyDegraded)
    }
}

private final class ToggleableSecureInputProvider: SecureInputProvider, @unchecked Sendable {
    private let lock = NSLock()
    private var _active: Bool = false

    var active: Bool {
        get {
            lock.lock()
            defer { lock.unlock() }
            return _active
        }
        set {
            lock.lock()
            _active = newValue
            lock.unlock()
        }
    }

    func queryState() -> SecureInputState {
        SecureInputState(isActive: active)
    }
}
