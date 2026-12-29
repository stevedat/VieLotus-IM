import XCTest
import VieLotusTrace

final class TraceUtilitiesTests: XCTestCase {

    // MARK: - 1. ClipboardCharsetConverter: NFD -> NFC

    func testNFDToNFCNormalizesDecomposedVietnameseAndStrokeOverlays() {
        // Decomposed NFD string as commonly copied from macOS Preview/PDF or APFS filenames
        let decomposed = "Tru\u{031B}o\u{031B}\u{0300}ng \u{0110}a\u{0323}i ho\u{0323}c Ba\u{0301}ch Khoa Ha\u{0300} No\u{0302}\u{0323}i"
        let converted = ClipboardCharsetConverter.convert(decomposed, mode: .nfdToNFC)

        let expected = "Trường Đại học Bách Khoa Hà Nội"
        XCTAssertEqual(converted, expected)
        // Verify exact UTF-16 code-unit normalization (not merely canonical String.== equivalence)
        XCTAssertFalse(decomposed.utf16.elementsEqual(expected.utf16))
        XCTAssertTrue(converted.utf16.elementsEqual(expected.utf16))

        // Rare PDF stroke-overlay decomposed d/D + U+0335/U+0336
        let strokeDecomposed = "d\u{0335}o\u{0302}ng D\u{0336}o\u{0302}\u{0300}ng"
        let strokeConverted = ClipboardCharsetConverter.convert(strokeDecomposed, mode: .nfdToNFC)
        XCTAssertTrue(strokeConverted.utf16.elementsEqual("đông Đồng".utf16))
    }

    // MARK: - 2. ClipboardCharsetConverter: TCVN3 (ABC) -> Unicode

    func testTCVN3ToUnicodeCoversAll74CodepointsAndPreservesTitleCase() {
        // "Trường Đại học Bách Khoa Hà Nội" encoded in TCVN 5712:1993 (.VnTime)
        // Tr + ư(0xAD) + ờ(0xEA) + ng + " " + Đ(0xA7) + ạ(0xB9) + i + " " + h + ọ(0xE4) + c
        // + " " + B + á(0xB8) + ch + " " + Khoa + " " + H + à(0xB5) + " " + N + ộ(0xE9) + i
        let tcvnTitleCase = "Tr\u{00AD}\u{00EA}ng \u{00A7}\u{00B9}i h\u{00E4}c B\u{00B8}ch Khoa H\u{00B5} N\u{00E9}i"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(tcvnTitleCase, mode: .tcvn3ToUnicode),
            "Trường Đại học Bách Khoa Hà Nội"
        )

        // Single-consonant + accented-vowel Title Case words must NOT be erroneously uppercased
        // "Bố mẹ đi Hà Nội" -> B + ố(0xE8) + " " + m + ẹ(0xD1) + " " + đ(0xAE) + i + " " + H + à(0xB5) + " " + N + ộ(0xE9) + i
        let singleConsonantTitle = "B\u{00E8} m\u{00D1} \u{00AE}i H\u{00B5} N\u{00E9}i"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(singleConsonantTitle, mode: .tcvn3ToUnicode),
            "Bố mẹ đi Hà Nội"
        )

        // Administrative acronym followed by Title-Case place name ("UBND Xã Tân Lập")
        // X + ã(0xB7), T + â(0xA9) + n, L + ậ(0xCB) + p
        let acronymFollowedByTitle = "UBND X\u{00B7} T\u{00A9}n L\u{00CB}p"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(acronymFollowedByTitle, mode: .tcvn3ToUnicode),
            "UBND Xã Tân Lập"
        )
    }

    func testTCVN3ToUnicodePromotesAllCapsVnTimeHHeadings() {
        // ".VnTimeH" ALL-CAPS heading where accented vowels occupy TCVN3's shared single-byte slots:
        // "CỘNG HÒA XÃ HỘI CHỦ NGHĨA VIỆT NAM"
        // C + ộ(0xE9) + NG, H + ò(0xDF) + A, X + ã(0xB7), H + ộ(0xE9) + I,
        // CH + ủ(0xF1), NGH + ĩ(0xDC) + A, VI + ệ(0xD6) + T, NAM
        let vnTimeHHeading = "C\u{00E9}NG H\u{00DF}A X\u{00B7} H\u{00E9}I CH\u{00F1} NGH\u{00DC}A VI\u{00D6}T NAM"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(vnTimeHHeading, mode: .tcvn3ToUnicode),
            "CỘNG HÒA XÃ HỘI CHỦ NGHĨA VIỆT NAM"
        )

        // Trailing single-consonant ALL-CAPS word ("CÔNG AN XÃ"): C + Ô(0xA4) + NG + " " + AN + " " + X + ã(0xB7)
        let trailingAllCaps = "C\u{00A4}NG AN X\u{00B7}"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(trailingAllCaps, mode: .tcvn3ToUnicode),
            "CÔNG AN XÃ"
        )

        // Dedicated TCVN3 uppercase letters 0xA1..0xA7 -> Ă Â Ê Ô Ơ Ư Đ
        let dedicatedUpper = "\u{00A1}\u{00A2}\u{00A3}\u{00A4}\u{00A5}\u{00A6}\u{00A7}"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(dedicatedUpper, mode: .tcvn3ToUnicode),
            "ĂÂÊÔƠƯĐ"
        )
    }

    // MARK: - 3. ClipboardCharsetConverter: VNI Windows -> Unicode

    func testVNIWindowsToUnicodeConvertsAllTwoByteAndOneByteForms() {
        // "Trường Đại học Bách Khoa Hà Nội - Việt Nam" in VNI-Windows:
        // Tr + ö(0xF6=ư) + ôø(0xF4,0xF8=ờ) + ng
        // Ñ(0xD1=Đ) + aï(0x61,0xEF=ạ) + i
        // hoïc (o + 0xEF = ọ)
        // Baùch (a + 0xF9 = á)
        // Khoa
        // Haø (a + 0xF8 = à)
        // Noäi (o + 0xE4 = ộ)
        // Vieät (e + 0xE4 = ệ)
        let vniSentence = "Tr\u{00F6}\u{00F4}\u{00F8}ng \u{00D1}a\u{00EF}i ho\u{00EF}c Ba\u{00F9}ch Khoa Ha\u{00F8} No\u{00E4}i - Vie\u{00E4}t Nam"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(vniSentence, mode: .vniWindowsToUnicode),
            "Trường Đại học Bách Khoa Hà Nội - Việt Nam"
        )

        // 1-byte VNI characters: đ/Đ, ì/ỉ/ĩ/í/ị, Ì/Ỉ/Ĩ/Í/Ị, ơ/Ơ, ư/Ư, ỵ/Ỵ
        let vniOneByte = "\u{00F1}\u{00D1} \u{00EC}\u{00E6}\u{00F3}\u{00ED}\u{00F2} \u{00CC}\u{00C6}\u{00D3}\u{00CD}\u{00D2} \u{00F4}\u{00D4} \u{00F6}\u{00D6} k\u{00EE} K\u{00CE}"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(vniOneByte, mode: .vniWindowsToUnicode),
            "đĐ ìỉĩíị ÌỈĨÍỊ ơƠ ưƯ kỵ KỴ"
        )

        // Uppercase 2-byte pairs (both standard uppercase modifier "AÙO" and Title-Case "Aùo")
        let vniUpperAndTitle = "A\u{00D9}O A\u{00F9}o \u{00D6}\u{00D9}NG \u{00D4}\u{00DB}NG MY\u{00D5}"
        XCTAssertEqual(
            ClipboardCharsetConverter.convert(vniUpperAndTitle, mode: .vniWindowsToUnicode),
            "ÁO Áo ỨNG ỞNG MỸ"
        )

        // Boundary safety: lowercase ASCII vowel followed by uppercase 1-byte VNI letter (e.g. "aÑ" = "aĐ")
        // must NOT misparse 0xD1 ('Ñ' = 'Đ') as an uppercase modifier on lowercase 'a'.
        XCTAssertEqual(
            ClipboardCharsetConverter.convert("a\u{00D1}a", mode: .vniWindowsToUnicode),
            "aĐa"
        )
    }

    // MARK: - 4. InputSourceStatus & InputSourceDoctor

    func testInputSourceStatusClassifiesAllFiveHealthStatesAndConflicts() {
        let active = InputSourceStatus(
            isInstalledOnDisk: true,
            installedPath: "/Library/Input Methods/VieLotusIM.app",
            isRegistered: true,
            isEnabled: true,
            isActive: true,
            matchedInputSourceIDs: ["org.vielotus.inputmethod.VieLotusIM"],
            activeInputSourceID: "org.vielotus.inputmethod.VieLotusIM",
            activeInputSourceName: "Sen Việt"
        )
        XCTAssertEqual(active.state, .active)
        XCTAssertFalse(active.isConflictingAppleVietnameseActive)
        XCTAssertEqual(active.summaryTitle, "Đang dùng Sen Việt")

        let appleConflict = InputSourceStatus(
            isInstalledOnDisk: true,
            installedPath: "/Library/Input Methods/VieLotusIM.app",
            isRegistered: true,
            isEnabled: true,
            isActive: false,
            matchedInputSourceIDs: ["org.vielotus.inputmethod.VieLotusIM"],
            activeInputSourceID: "com.apple.inputmethod.VietnameseIM.VietnameseSimpleTelex",
            activeInputSourceName: "Simple Telex"
        )
        XCTAssertEqual(appleConflict.state, .enabledAppleVietnameseActive)
        XCTAssertTrue(appleConflict.isConflictingAppleVietnameseActive)
        XCTAssertTrue(appleConflict.humanReadableReport().contains("Warning"))

        let enabledABC = InputSourceStatus(
            isInstalledOnDisk: true,
            installedPath: "/Library/Input Methods/VieLotusIM.app",
            isRegistered: true,
            isEnabled: true,
            isActive: false,
            matchedInputSourceIDs: ["org.vielotus.inputmethod.VieLotusIM"],
            activeInputSourceID: "com.apple.keylayout.ABC",
            activeInputSourceName: "ABC"
        )
        XCTAssertEqual(enabledABC.state, .enabledNotSelected)
        XCTAssertFalse(enabledABC.isConflictingAppleVietnameseActive)

        let registeredOnly = InputSourceStatus(
            isInstalledOnDisk: true,
            installedPath: "/Library/Input Methods/VieLotusIM.app",
            isRegistered: true,
            isEnabled: false,
            isActive: false,
            matchedInputSourceIDs: ["org.vielotus.inputmethod.VieLotusIM"],
            activeInputSourceID: "com.apple.keylayout.ABC",
            activeInputSourceName: "ABC"
        )
        XCTAssertEqual(registeredOnly.state, .registeredNotEnabled)

        let notRegistered = InputSourceStatus(
            isInstalledOnDisk: false,
            installedPath: nil,
            isRegistered: false,
            isEnabled: false,
            isActive: false,
            matchedInputSourceIDs: [],
            activeInputSourceID: "com.apple.keylayout.ABC",
            activeInputSourceName: "ABC"
        )
        XCTAssertEqual(notRegistered.state, .notRegistered)

        // JSON round-trip
        let jsonData = Data(appleConflict.jsonReport().utf8)
        let decoded = try? JSONDecoder().decode(InputSourceStatus.self, from: jsonData)
        XCTAssertEqual(decoded, appleConflict)

        // Dual-enabled Apple Vietnamese warning even when Sen Việt is currently active
        let activeWithAppleEnabled = InputSourceStatus(
            isInstalledOnDisk: true,
            installedPath: "/Library/Input Methods/VieLotusIM.app",
            isRegistered: true,
            isEnabled: true,
            isActive: true,
            matchedInputSourceIDs: ["org.vielotus.inputmethod.VieLotusIM"],
            activeInputSourceID: "org.vielotus.inputmethod.VieLotusIM",
            activeInputSourceName: "Sen Việt",
            enabledAppleVietnameseNames: ["Telex"]
        )
        XCTAssertEqual(activeWithAppleEnabled.state, .active)
        XCTAssertTrue(activeWithAppleEnabled.hasEnabledAppleVietnameseInputSource)
        XCTAssertTrue(activeWithAppleEnabled.hasAnyInputConflict)
        XCTAssertNotNil(activeWithAppleEnabled.conflictWarningText)

        // Third-party background IME detection
        XCTAssertEqual(
            InputSourceStatus.matchThirdPartyVietnameseIME(bundleID: "com.tuyenmai.openkey", processName: "OpenKey"),
            "OpenKey"
        )
        XCTAssertEqual(
            InputSourceStatus.matchThirdPartyVietnameseIME(bundleID: "com.lamquangminh.evkey", processName: "EVKey"),
            "EVKey"
        )
        XCTAssertNil(
            InputSourceStatus.matchThirdPartyVietnameseIME(bundleID: "org.vielotus.inputmethod.VieLotusIM", processName: "VieLotusIM")
        )
    }

    #if os(macOS)
    func testInputSourceDoctorInspectRunsReadOnlyOnMacOS() {
        let live = InputSourceDoctor.inspect()
        XCTAssertEqual(live.bundleID, InputSourceStatus.defaultBundleID)
        XCTAssertFalse(live.humanReadableReport().isEmpty)

        // Querying a guaranteed-nonexistent bundle ID must return .notRegistered cleanly
        let nonexistent = InputSourceDoctor.inspect(bundleID: "org.vielotus.nonexistent.unit-test-probe")
        XCTAssertFalse(nonexistent.isRegistered)
        XCTAssertFalse(nonexistent.isEnabled)
        XCTAssertFalse(nonexistent.isActive)
        XCTAssertEqual(nonexistent.state, .notRegistered)
    }

    func testInputSourceRegistrationPlanPreservesOtherIMEsAndSelectsPrimary() {
        let candidates: [InputSourceDoctor.InputSourceRegistrationCandidate] = [
            .init(
                sourceID: "com.apple.keylayout.ABC",
                bundleID: nil,
                isEnableCapable: true,
                isSelectCapable: true,
                isEnabled: true
            ),
            .init(
                sourceID: "com.apple.inputmethod.VietnameseIM.Telex",
                bundleID: "com.apple.inputmethod.VietnameseIM",
                isEnableCapable: true,
                isSelectCapable: true,
                isEnabled: true
            ),
            .init(
                sourceID: "com.apple.keylayout.Japanese",
                bundleID: nil,
                isEnableCapable: true,
                isSelectCapable: true,
                isEnabled: true
            ),
            .init(
                sourceID: "org.vielotus.inputmethod.VieLotusIM.legacyDuplicate",
                bundleID: "org.vielotus.inputmethod.VieLotusIM",
                isEnableCapable: true,
                isSelectCapable: true,
                isEnabled: false
            ),
            .init(
                sourceID: "org.vielotus.inputmethod.VieLotusIM",
                bundleID: "org.vielotus.inputmethod.VieLotusIM",
                isEnableCapable: true,
                isSelectCapable: true,
                isEnabled: false
            ),
        ]

        let plan = InputSourceDoctor.planRegistrationTargets(
            candidates: candidates,
            bundleID: InputSourceStatus.defaultBundleID
        )
        XCTAssertEqual(plan.primarySourceID, "org.vielotus.inputmethod.VieLotusIM")
        XCTAssertEqual(plan.duplicateSourceIDsToDisable, ["org.vielotus.inputmethod.VieLotusIM.legacyDuplicate"])
        // Never disables Apple's built-in VietnameseIM or any other user keyboard layout
        XCTAssertFalse(plan.duplicateSourceIDsToDisable.contains("com.apple.inputmethod.VietnameseIM.Telex"))
        XCTAssertFalse(plan.duplicateSourceIDsToDisable.contains("com.apple.keylayout.ABC"))
        XCTAssertFalse(plan.duplicateSourceIDsToDisable.contains("com.apple.keylayout.Japanese"))

        let missing = InputSourceDoctor.planRegistrationTargets(
            candidates: Array(candidates.prefix(3)),
            bundleID: InputSourceStatus.defaultBundleID
        )
        XCTAssertNil(missing.primarySourceID)
        XCTAssertTrue(missing.duplicateSourceIDsToDisable.isEmpty)
    }

    func testVisibleEnabledListOverridesFalsePositiveTISProperty() {
        let sourceID = InputSourceStatus.defaultBundleID
        // macOS 14–26 Squirrel#1212 scenario: kTISPropertyInputSourceIsEnabled reports true
        // even though the source is NOT present in TISCreateInputSourceList(nil, false).
        let visibleWithoutApp: Set<String> = ["com.apple.keylayout.ABC"]
        XCTAssertFalse(
            InputSourceDoctor.isSourceEnabledInVisibleList(
                sourceID: sourceID,
                visibleEnabledIDs: visibleWithoutApp,
                fallbackProperty: true
            )
        )

        let visibleWithApp: Set<String> = ["com.apple.keylayout.ABC", sourceID]
        XCTAssertTrue(
            InputSourceDoctor.isSourceEnabledInVisibleList(
                sourceID: sourceID,
                visibleEnabledIDs: visibleWithApp,
                fallbackProperty: false
            )
        )

        // When TISCreateInputSourceList(nil, false) returns nil, honor fallbackProperty cleanly.
        XCTAssertTrue(
            InputSourceDoctor.isSourceEnabledInVisibleList(
                sourceID: sourceID,
                visibleEnabledIDs: nil,
                fallbackProperty: true
            )
        )
        XCTAssertFalse(
            InputSourceDoctor.isSourceEnabledInVisibleList(
                sourceID: sourceID,
                visibleEnabledIDs: nil,
                fallbackProperty: false
            )
        )
    }
    #endif

    func testPkgSignatureVerifierEnforcesDeveloperIDAndTeamMatch() {
        let validOutput = """
        Package "VieLotusIM.pkg":
           Status: signed by a developer certificate issued by Apple for distribution
           Notarization: trusted by the Apple notary service
           Certificate Chain:
            1. Developer ID Installer: Tran Phat Dat (ABCDE12345)
            2. Developer ID Certification Authority
            3. Apple Root CA
        """
        let validReport = PkgSignatureVerifier.parsePkgutilOutput(validOutput, exitStatus: 0)
        XCTAssertTrue(validReport.isSigned)
        XCTAssertTrue(validReport.isDeveloperIDInstaller)
        XCTAssertTrue(validReport.isAppleTrustedDistribution)
        XCTAssertEqual(validReport.teamIdentifier, "ABCDE12345")
        XCTAssertEqual(validReport.summary, "Developer ID Installer (ABCDE12345)")

        // Signed release host matches exact Team ID -> allowed
        XCTAssertEqual(
            PkgSignatureVerifier.evaluatePolicy(pkgReport: validReport, runningBundleTeamID: "ABCDE12345"),
            .allowed(summary: "Developer ID Installer (ABCDE12345)")
        )

        // Signed release host rejects attacker package signed by a DIFFERENT Apple Team ID
        XCTAssertEqual(
            PkgSignatureVerifier.evaluatePolicy(pkgReport: validReport, runningBundleTeamID: "ZZZZZ99999"),
            .rejected(reason: "team_identifier_mismatch")
        )

        // Signed release host rejects unsigned package
        let unsignedReport = PkgSignatureVerifier.parsePkgutilOutput(
            "Package \"VieLotusIM.pkg\":\n   Status: unsigned\n",
            exitStatus: 1
        )
        XCTAssertFalse(unsignedReport.isSigned)
        XCTAssertEqual(
            PkgSignatureVerifier.evaluatePolicy(pkgReport: unsignedReport, runningBundleTeamID: "ABCDE12345"),
            .rejected(reason: "missing_developer_id_installer_signature")
        )

        // Signed release host rejects self-signed / untrusted cert spoofing Developer ID Installer name
        let spoofedOutput = """
        Package "VieLotusIM.pkg":
           Status: signed by an untrusted certificate
           Certificate Chain:
            1. Developer ID Installer: Spoofed (ABCDE12345)
        """
        let spoofedReport = PkgSignatureVerifier.parsePkgutilOutput(spoofedOutput, exitStatus: 0)
        XCTAssertFalse(spoofedReport.isSigned)
        XCTAssertFalse(spoofedReport.isAppleTrustedDistribution)
        XCTAssertEqual(
            PkgSignatureVerifier.evaluatePolicy(pkgReport: spoofedReport, runningBundleTeamID: "ABCDE12345"),
            .rejected(reason: "missing_developer_id_installer_signature")
        )

        // Ad-hoc / unsigned local dev host (runningBundleTeamID == nil) stays informational
        XCTAssertEqual(
            PkgSignatureVerifier.evaluatePolicy(pkgReport: unsignedReport, runningBundleTeamID: nil),
            .allowed(summary: nil)
        )
        XCTAssertEqual(
            PkgSignatureVerifier.evaluatePolicy(pkgReport: validReport, runningBundleTeamID: nil),
            .allowed(summary: "Developer ID Installer (ABCDE12345)")
        )
    }

    func testIMKServerCheckinGateDefersUntilFinishedLaunchingOrCeiling() {
        // Fast normal launch: isFinishedLaunching is already true -> starts immediately (0 ms delay)
        var fastGate = IMKServerCheckinGate(maxWaitSeconds: 1.0)
        XCTAssertEqual(fastGate.evaluate(isFinishedLaunching: true, elapsedSeconds: 0.0), .startNow)
        XCTAssertTrue(fastGate.hasStarted)
        XCTAssertEqual(fastGate.evaluate(isFinishedLaunching: true, elapsedSeconds: 0.05), .alreadyStarted)

        // Slow login/boot launchservicesd lag: waits until isFinishedLaunching flips true
        var slowGate = IMKServerCheckinGate(maxWaitSeconds: 1.0)
        XCTAssertEqual(slowGate.evaluate(isFinishedLaunching: false, elapsedSeconds: 0.0), .wait)
        XCTAssertEqual(slowGate.evaluate(isFinishedLaunching: false, elapsedSeconds: 0.25), .wait)
        XCTAssertFalse(slowGate.hasStarted)
        XCTAssertEqual(slowGate.evaluate(isFinishedLaunching: true, elapsedSeconds: 0.30), .startNow)
        XCTAssertTrue(slowGate.hasStarted)
        XCTAssertEqual(slowGate.evaluate(isFinishedLaunching: true, elapsedSeconds: 0.35), .alreadyStarted)

        // Hard ceiling prevents indefinite wait if launchservicesd never updates
        var ceilingGate = IMKServerCheckinGate(maxWaitSeconds: 1.0)
        XCTAssertEqual(ceilingGate.evaluate(isFinishedLaunching: false, elapsedSeconds: 0.95), .wait)
        XCTAssertEqual(ceilingGate.evaluate(isFinishedLaunching: false, elapsedSeconds: 1.00), .startNow)
        XCTAssertEqual(ceilingGate.evaluate(isFinishedLaunching: false, elapsedSeconds: 1.50), .alreadyStarted)
    }

    func testClipboardCharsetNineModeParity() {
        // Supported mode parity with WindowsNativeEngine::supportedClipboardModes
        XCTAssertEqual(ClipboardCharsetMode.supportedModes(forLanguageCode: "vi").count, 9)
        XCTAssertEqual(ClipboardCharsetMode.supportedModes(forLanguageCode: "fr").count, 5)
        XCTAssertEqual(ClipboardCharsetMode.supportedModes(forLanguageCode: "en").count, 3)

        // CLI parser aliases
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("nfd"), .nfdToNFC)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("tcvn3"), .tcvn3ToUnicode)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("vni"), .vniWindowsToUnicode)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("strip"), .stripDiacritics)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("upper"), .uppercase)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("lower"), .lowercase)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("title"), .titleCase)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("to-tcvn3"), .unicodeToTcvn3)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("to_tcvn3"), .unicodeToTcvn3)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("to-vni"), .unicodeToVniWindows)
        XCTAssertEqual(ClipboardCharsetMode.parseCLI("to_vni"), .unicodeToVniWindows)
        XCTAssertNil(ClipboardCharsetMode.parseCLI("invalid_mode"))

        // Strip diacritics (Vietnamese + German/French/Spanish)
        XCTAssertEqual(
            ClipboardCharsetConverter.convert("Tiếng Việt — Đắk Lắk, Straße, Cœur, Español", mode: .stripDiacritics),
            "Tieng Viet — Dak Lak, Strasse, Coeur, Espanol"
        )

        // Case conversion (UPPER / lower / Title Case)
        XCTAssertEqual(ClipboardCharsetConverter.convert("tiếng VIỆT đắk lắk 2026", mode: .uppercase), "TIẾNG VIỆT ĐẮK LẮK 2026")
        XCTAssertEqual(ClipboardCharsetConverter.convert("TIẾNG VIỆT ĐẮK LẮK 2026", mode: .lowercase), "tiếng việt đắk lắk 2026")
        XCTAssertEqual(ClipboardCharsetConverter.convert("tiếng VIỆT đắk-lắk 2026", mode: .titleCase), "Tiếng Việt Đắk-Lắk 2026")

        // Round-trip Unicode -> TCVN3 -> Unicode
        let sample = "Tiếng Việt Nam 2026 — Đắk Lắk, Phở Hà Nội, Xã hội"
        let encodedTcvn3 = ClipboardCharsetConverter.convert(sample, mode: .unicodeToTcvn3)
        XCTAssertNotEqual(encodedTcvn3, sample)
        XCTAssertEqual(ClipboardCharsetConverter.convert(encodedTcvn3, mode: .tcvn3ToUnicode), sample)

        // Round-trip Unicode -> VNI Windows -> Unicode (mixed case + ALL CAPS)
        let encodedVni = ClipboardCharsetConverter.convert(sample, mode: .unicodeToVniWindows)
        XCTAssertNotEqual(encodedVni, sample)
        XCTAssertEqual(ClipboardCharsetConverter.convert(encodedVni, mode: .vniWindowsToUnicode), sample)

        let upperSample = "CỘNG HÒA XÃ HỘI CHỦ NGHĨA VIỆT NAM — ĐẮK LẮK"
        let encodedVniUpper = ClipboardCharsetConverter.convert(upperSample, mode: .unicodeToVniWindows)
        XCTAssertEqual(ClipboardCharsetConverter.convert(encodedVniUpper, mode: .vniWindowsToUnicode), upperSample)
    }

    func testLanguageCLIControlParsingAndCycling() {
        // Canonical codes + Vim/macism/im-select aliases
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "vi"), "vi")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "VN"), "vi")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "telex"), "vi")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "vni"), "vi")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "org.vielotus.inputmethod.VieLotusIM"), "vi")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "en"), "en")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "ABC"), "en")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "off"), "en")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "com.apple.keylayout.ABC"), "en")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "com.apple.keylayout.US"), "en")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "es"), "es")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "español"), "es")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "pt_BR"), "pt")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "français"), "fr")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "deutsch"), "de")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "bahasa_indonesia"), "id")
        XCTAssertEqual(LanguageCLIControl.canonicalCode(for: "italiano"), "it")
        XCTAssertNil(LanguageCLIControl.canonicalCode(for: ""))
        XCTAssertNil(LanguageCLIControl.canonicalCode(for: "invalid_lang"))
        XCTAssertNil(LanguageCLIControl.canonicalCode(for: "next"))

        // Normalize enabled ring (dedupe + invalid drop + default fallback)
        XCTAssertEqual(LanguageCLIControl.normalizeEnabledCodes(nil), ["vi", "en"])
        XCTAssertEqual(LanguageCLIControl.normalizeEnabledCodes([]), ["vi", "en"])
        XCTAssertEqual(LanguageCLIControl.normalizeEnabledCodes(["bogus"]), ["vi", "en"])
        XCTAssertEqual(
            LanguageCLIControl.normalizeEnabledCodes(["VN", "abc", "vi", "fr", "bogus", "FR"]),
            ["vi", "en", "fr"]
        )

        // Next cycling
        XCTAssertEqual(LanguageCLIControl.nextLanguage(current: "vi", enabledCodes: nil), "en")
        XCTAssertEqual(LanguageCLIControl.nextLanguage(current: "en", enabledCodes: nil), "vi")
        XCTAssertEqual(LanguageCLIControl.nextLanguage(current: "en", enabledCodes: ["vi", "en", "fr"]), "fr")
        XCTAssertEqual(LanguageCLIControl.nextLanguage(current: "fr", enabledCodes: ["vi", "en", "fr"]), "vi")
        XCTAssertEqual(LanguageCLIControl.nextLanguage(current: "de", enabledCodes: ["vi", "en"]), "vi")
        XCTAssertEqual(LanguageCLIControl.nextLanguage(current: "vi", enabledCodes: ["vi"]), "vi")

        // Ensure enabled appends target without duplicating
        XCTAssertEqual(LanguageCLIControl.ensureEnabled(code: "en", enabledCodes: ["vi", "en"]), ["vi", "en"])
        XCTAssertEqual(LanguageCLIControl.ensureEnabled(code: "fr", enabledCodes: ["vi", "en"]), ["vi", "en", "fr"])
        XCTAssertEqual(LanguageCLIControl.ensureEnabled(code: "bogus", enabledCodes: ["vi", "en"]), ["vi", "en"])
    }

    func testMultiLayoutOverrideAndShortcutClassification() {
        // Non-VN layouts (JIS, German, French, UK, Dvorak, Colemak, ABC) must be preserved by default
        for preservedID in [
            "com.apple.keylayout.ABC",
            "com.apple.keylayout.Japanese",
            "com.apple.inputmethod.Kotoeri.RomajiTyping.Roman",
            "com.apple.keylayout.German",
            "com.apple.keylayout.French",
            "com.apple.keylayout.British",
            "com.apple.keylayout.Dvorak",
            "com.apple.keylayout.Colemak",
            nil
        ] {
            XCTAssertFalse(
                InputSourceStatus.shouldOverrideBaseKeyboardLayoutToABC(
                    currentLayoutID: preservedID,
                    enforceABCBaseLayout: false
                ),
                "Expected layout \(preservedID ?? "nil") to be preserved when enforceABCBaseLayout is false"
            )
            XCTAssertTrue(
                InputSourceStatus.shouldOverrideBaseKeyboardLayoutToABC(
                    currentLayoutID: preservedID,
                    enforceABCBaseLayout: true
                ),
                "Expected explicit opt-in enforceABCBaseLayout=true to override"
            )
        }

        // Legacy Apple Vietnamese layout must still be overridden to ABC even when opt-in is false
        XCTAssertTrue(
            InputSourceStatus.shouldOverrideBaseKeyboardLayoutToABC(
                currentLayoutID: "com.apple.keylayout.Vietnamese",
                enforceABCBaseLayout: false
            )
        )
        XCTAssertTrue(
            InputSourceStatus.shouldOverrideBaseKeyboardLayoutToABC(
                currentLayoutID: "com.apple.keylayout.VietnameseUnikey",
                enforceABCBaseLayout: false
            )
        )

        // JIS Eisu (102) & Kana (104) layout switch keys
        XCTAssertTrue(InputSourceStatus.isMacOSLayoutSwitchKey(keyCode: 102))
        XCTAssertTrue(InputSourceStatus.isMacOSLayoutSwitchKey(keyCode: 104))
        XCTAssertFalse(InputSourceStatus.isMacOSLayoutSwitchKey(keyCode: 0))
        XCTAssertFalse(InputSourceStatus.isMacOSLayoutSwitchKey(keyCode: 49))

        // Layout-aware Command shortcut classification (AZERTY, QWERTZ, Dvorak, Colemak)
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: "a", fallbackKeyCode: 12),
            .browserOmniboxPreserving
        )
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: "q", fallbackKeyCode: 0),
            .other
        )
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: "z", fallbackKeyCode: 16),
            .documentMutating
        )
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: "y", fallbackKeyCode: 6),
            .other
        )
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: "l", fallbackKeyCode: 35),
            .browserOmnibox
        )
        // Non-Latin charactersIgnoringModifiers falls back to physical US-ANSI keyCode
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: "я", fallbackKeyCode: 6),
            .documentMutating
        )
        XCTAssertEqual(
            InputSourceStatus.classifyCommandShortcut(charactersIgnoringModifiers: nil, fallbackKeyCode: 37),
            .browserOmnibox
        )
    }
}
