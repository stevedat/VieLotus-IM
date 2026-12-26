import XCTest
@testable import VieLotusCore

private final class MockSecureInputProvider: SecureInputProvider, @unchecked Sendable {
    var stateToReturn = SecureInputState.inactive

    func queryState() -> SecureInputState {
        stateToReturn
    }
}

final class SecureInputMonitorTests: XCTestCase {
    func testMockProviderTransitions() {
        let mock = MockSecureInputProvider()
        let monitor = SecureInputMonitor(provider: mock)

        XCTAssertFalse(monitor.isSecureInputActive)
        XCTAssertEqual(monitor.currentState, .inactive)

        // Simulate password field focus
        mock.stateToReturn = SecureInputState(
            isActive: true,
            holderPID: 9999,
            holderName: "1Password",
            holderBundleID: "com.1password.1password"
        )

        monitor.refresh()
        XCTAssertTrue(monitor.isSecureInputActive)
        XCTAssertEqual(monitor.currentState.holderPID, 9999)
        XCTAssertEqual(monitor.currentState.holderName, "1Password")
        XCTAssertEqual(monitor.currentState.holderBundleID, "com.1password.1password")

        // Simulate password field blur
        mock.stateToReturn = .inactive
        monitor.refresh()
        XCTAssertFalse(monitor.isSecureInputActive)
        XCTAssertNil(monitor.currentState.holderPID)
    }

    func testSystemProviderInstantiatesCleanly() {
        let provider = SystemSecureInputProvider()
        let state = provider.queryState()
        // Running in unit test suite without active password field should be inactive
        // or validly reflect host environment without crashing.
        if state.isActive {
            XCTAssertNotNil(state.holderPID)
        } else {
            XCTAssertFalse(state.isActive)
        }
    }

    func testLoginWindowMaskingPreservesPriorHolderUntilInactive() {
        // VietTelex #220: After lock/unlock (`invalidate()`), macOS can report `loginwindow`
        // as the Secure Input PID even when another app originally leaked Secure Input.
        let mock = MockSecureInputProvider()
        let monitor = SecureInputMonitor(provider: mock)

        // 1. Original culprit holds Secure Input
        mock.stateToReturn = SecureInputState(
            isActive: true,
            holderPID: 4321,
            holderName: "1Password",
            holderBundleID: "com.1password.1password"
        )
        monitor.refresh()
        XCTAssertTrue(monitor.currentState.isActive)
        XCTAssertEqual(monitor.currentState.holderName, "1Password")
        XCTAssertFalse(monitor.currentState.maskedByLoginWindow)

        // 2. Screen locks/unlocks -> cache invalidated -> OS now reports `loginwindow`
        monitor.invalidate()
        mock.stateToReturn = SecureInputState(
            isActive: true,
            holderPID: 180,
            holderName: "loginwindow",
            holderBundleID: "com.apple.loginwindow"
        )
        monitor.refresh()
        XCTAssertTrue(monitor.currentState.isActive)
        XCTAssertEqual(monitor.currentState.holderPID, 4321)
        XCTAssertEqual(monitor.currentState.holderName, "1Password")
        XCTAssertEqual(monitor.currentState.holderBundleID, "com.1password.1password")
        XCTAssertTrue(monitor.currentState.maskedByLoginWindow)

        // 3. Secure Input finally clears -> remembered holder is dropped
        mock.stateToReturn = .inactive
        monitor.refresh()
        XCTAssertFalse(monitor.currentState.isActive)
        XCTAssertFalse(monitor.currentState.maskedByLoginWindow)

        // 4. Fresh `loginwindow`-only report with no prior holder still flags maskedByLoginWindow
        mock.stateToReturn = SecureInputState(
            isActive: true,
            holderPID: 180,
            holderName: "loginwindow",
            holderBundleID: "com.apple.loginwindow"
        )
        monitor.refresh()
        XCTAssertTrue(monitor.currentState.isActive)
        XCTAssertEqual(monitor.currentState.holderName, "loginwindow")
        XCTAssertTrue(monitor.currentState.maskedByLoginWindow)
    }
}
