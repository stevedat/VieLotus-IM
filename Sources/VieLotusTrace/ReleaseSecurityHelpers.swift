// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation
#if os(macOS)
import Security
#endif

/// Parsed result of `/usr/sbin/pkgutil --check-signature <pkg>`.
public struct PkgSignatureReport: Equatable, Sendable {
    public let isSigned: Bool
    public let isDeveloperIDInstaller: Bool
    public let isAppleTrustedDistribution: Bool
    public let teamIdentifier: String?
    public let summary: String?

    public init(
        isSigned: Bool,
        isDeveloperIDInstaller: Bool,
        isAppleTrustedDistribution: Bool,
        teamIdentifier: String?,
        summary: String?
    ) {
        self.isSigned = isSigned
        self.isDeveloperIDInstaller = isDeveloperIDInstaller
        self.isAppleTrustedDistribution = isAppleTrustedDistribution
        self.teamIdentifier = teamIdentifier
        self.summary = summary
    }
}

/// Enforcement decision for a downloaded macOS `.pkg` installer.
public enum PkgSignaturePolicyResult: Equatable, Sendable {
    case allowed(summary: String?)
    case rejected(reason: String)
}

/// Pure, testable macOS `.pkg` signature parser and Team ID enforcement policy.
///
/// When the currently running `VieLotusIM.app` is signed with a Developer ID Application
/// certificate (production release), any downloaded `.pkg` update MUST carry an Apple-trusted
/// `Developer ID Installer` signature matching the exact same 10-character Apple Team ID.
/// Local ad-hoc or unsigned development builds fall back to informational signature reporting
/// alongside mandatory HTTPS + SHA-256 verification.
public enum PkgSignatureVerifier {

    public static func isValidAppleTeamID(_ candidate: String?) -> Bool {
        guard let candidate, candidate.count == 10 else { return false }
        return candidate.unicodeScalars.allSatisfy { scalar in
            (scalar.value >= 0x30 && scalar.value <= 0x39) || // 0-9
            (scalar.value >= 0x41 && scalar.value <= 0x5A)    // A-Z
        }
    }

    public static func parsePkgutilOutput(_ output: String, exitStatus: Int32) -> PkgSignatureReport {
        guard exitStatus == 0 else {
            return PkgSignatureReport(
                isSigned: false,
                isDeveloperIDInstaller: false,
                isAppleTrustedDistribution: false,
                teamIdentifier: nil,
                summary: nil
            )
        }

        let lines = output.components(separatedBy: .newlines)
        var statusLineLower = ""
        var devIDLine: String? = nil

        for rawLine in lines {
            let trimmed = rawLine.trimmingCharacters(in: .whitespacesAndNewlines)
            let lower = trimmed.lowercased()
            if statusLineLower.isEmpty, lower.hasPrefix("status:") {
                statusLineLower = lower
            }
            if devIDLine == nil, trimmed.contains("Developer ID Installer:") {
                devIDLine = trimmed
            }
        }

        let hasNegativeStatus =
            statusLineLower.isEmpty ||
            statusLineLower.contains("unsigned") ||
            statusLineLower.contains("invalid") ||
            statusLineLower.contains("expired") ||
            statusLineLower.contains("revoked") ||
            statusLineLower.contains("untrusted") ||
            statusLineLower.contains("not trusted")

        let isSigned = !hasNegativeStatus && statusLineLower.contains("signed")
        let isAppleTrusted = isSigned &&
            statusLineLower.contains("signed by a developer certificate issued by apple")
        let isDevID = devIDLine != nil
        let teamID = devIDLine.flatMap { extractTrailingTeamID(from: $0) }

        let summary: String?
        if isAppleTrusted && isDevID {
            summary = teamID.map { "Developer ID Installer (\($0))" } ?? "Developer ID Installer"
        } else if isSigned {
            summary = "Signed Package"
        } else {
            summary = nil
        }

        return PkgSignatureReport(
            isSigned: isSigned,
            isDeveloperIDInstaller: isDevID,
            isAppleTrustedDistribution: isAppleTrusted,
            teamIdentifier: teamID,
            summary: summary
        )
    }

    public static func evaluatePolicy(
        pkgReport: PkgSignatureReport,
        runningBundleTeamID: String?
    ) -> PkgSignaturePolicyResult {
        guard let expectedTeamID = runningBundleTeamID, isValidAppleTeamID(expectedTeamID) else {
            // Ad-hoc / unsigned / Apple Development local build: informational only.
            return .allowed(summary: pkgReport.summary)
        }

        guard pkgReport.isSigned,
              pkgReport.isAppleTrustedDistribution,
              pkgReport.isDeveloperIDInstaller else {
            return .rejected(reason: "missing_developer_id_installer_signature")
        }

        guard let pkgTeamID = pkgReport.teamIdentifier, pkgTeamID == expectedTeamID else {
            return .rejected(reason: "team_identifier_mismatch")
        }

        return .allowed(summary: pkgReport.summary)
    }

    #if os(macOS)
    /// Returns the 10-character Apple Team ID of the currently running app bundle ONLY when
    /// signed with an Apple `Developer ID Application` certificate. Returns `nil` for ad-hoc,
    /// unsigned, or local Xcode development builds.
    public static func currentBundleDeveloperTeamID() -> String? {
        var selfCode: SecCode?
        guard SecCodeCopySelf(SecCSFlags(), &selfCode) == errSecSuccess,
              let code = selfCode else {
            return nil
        }

        var staticCode: SecStaticCode?
        guard SecCodeCopyStaticCode(code, SecCSFlags(), &staticCode) == errSecSuccess,
              let sCode = staticCode else {
            return nil
        }

        var infoCF: CFDictionary?
        guard SecCodeCopySigningInformation(
            sCode,
            SecCSFlags(rawValue: kSecCSSigningInformation),
            &infoCF
        ) == errSecSuccess,
              let info = infoCF as? [String: Any] else {
            return nil
        }

        guard let teamID = info[kSecCodeInfoTeamIdentifier as String] as? String,
              isValidAppleTeamID(teamID) else {
            return nil
        }

        guard let certs = info[kSecCodeInfoCertificates as String] as? [SecCertificate],
              let leaf = certs.first,
              let subject = SecCertificateCopySubjectSummary(leaf) as String?,
              subject.hasPrefix("Developer ID Application:") else {
            return nil
        }

        return teamID
    }
    #else
    public static func currentBundleDeveloperTeamID() -> String? {
        nil
    }
    #endif

    private static func extractTrailingTeamID(from certificateLine: String) -> String? {
        guard let closeIdx = certificateLine.lastIndex(of: ")"),
              let openIdx = certificateLine[..<closeIdx].lastIndex(of: "(") else {
            return nil
        }
        let inner = String(certificateLine[certificateLine.index(after: openIdx)..<closeIdx])
            .trimmingCharacters(in: .whitespacesAndNewlines)
        return isValidAppleTeamID(inner) ? inner : nil
    }
}

/// Deterministic state machine for deferring `IMKServer` instantiation until
/// `NSRunningApplication.current.isFinishedLaunching` becomes `true` (avoiding Apple's
/// `_IMKServerModern` 10 ms one-shot check-in race during slow login/boot), with a hard
/// maximum wait ceiling so server startup can never deadlock indefinitely.
public struct IMKServerCheckinGate: Equatable, Sendable {
    public enum Action: Equatable, Sendable {
        case startNow
        case wait
        case alreadyStarted
    }

    public private(set) var hasStarted: Bool = false
    public let maxWaitSeconds: TimeInterval

    public init(maxWaitSeconds: TimeInterval = 1.0) {
        self.maxWaitSeconds = max(0.05, maxWaitSeconds)
    }

    public mutating func evaluate(
        isFinishedLaunching: Bool,
        elapsedSeconds: TimeInterval
    ) -> Action {
        if hasStarted {
            return .alreadyStarted
        }
        if isFinishedLaunching || elapsedSeconds >= maxWaitSeconds {
            hasStarted = true
            return .startNow
        }
        return .wait
    }
}

/// Pure, testable language code normalization and cycling for Vim/editor CLI control
/// (`--get-lang`, `--set-lang <code|next>`, `--im-select [code|next]`).
public enum LanguageCLIControl {
    public static let allLanguageCodes: [String] = ["vi", "en", "es", "pt", "fr", "de", "id", "it"]
    public static let defaultEnabledCodes: [String] = ["vi", "en"]

    public static func canonicalCode(for raw: String) -> String? {
        let normalized = raw
            .trimmingCharacters(in: .whitespacesAndNewlines)
            .lowercased()
            .replacingOccurrences(of: "_", with: "-")

        switch normalized {
        case "vi", "vn", "vie", "viet", "vietnamese", "tieng-viet", "telex", "vni",
             "org.vielotus.inputmethod.vielotusim",
             "org.vielotus.inputmethod.vielotusim.vietnamese":
            return "vi"
        case "en", "eng", "us", "abc", "english", "ascii", "off",
             "com.apple.keylayout.abc",
             "com.apple.keylayout.us",
             "com.apple.keylayout.usinternational-pc":
            return "en"
        case "es", "spa", "spanish", "espanol", "español":
            return "es"
        case "pt", "por", "pt-br", "pt-pt", "portuguese", "portugues", "português":
            return "pt"
        case "fr", "fra", "fre", "french", "francais", "français":
            return "fr"
        case "de", "deu", "ger", "german", "deutsch":
            return "de"
        case "id", "ind", "indonesian", "bahasa-indonesia":
            return "id"
        case "it", "ita", "italian", "italiano":
            return "it"
        default:
            return nil
        }
    }

    public static func normalizeEnabledCodes(_ raw: [String]?) -> [String] {
        guard let raw else { return defaultEnabledCodes }
        var seen = Set<String>()
        var result: [String] = []
        for entry in raw {
            guard let code = canonicalCode(for: entry), !seen.contains(code) else { continue }
            seen.insert(code)
            result.append(code)
        }
        return result.isEmpty ? defaultEnabledCodes : result
    }

    public static func nextLanguage(current: String, enabledCodes: [String]?) -> String {
        let ring = normalizeEnabledCodes(enabledCodes)
        let canonicalCurrent = canonicalCode(for: current) ?? "vi"
        guard ring.count >= 2 else {
            return ring.first ?? canonicalCurrent
        }
        guard let idx = ring.firstIndex(of: canonicalCurrent) else {
            return ring.first ?? "vi"
        }
        return ring[(idx + 1) % ring.count]
    }

    public static func ensureEnabled(code: String, enabledCodes: [String]?) -> [String] {
        var ring = normalizeEnabledCodes(enabledCodes)
        guard let canonical = canonicalCode(for: code) else { return ring }
        if !ring.contains(canonical) {
            ring.append(canonical)
        }
        return ring
    }
}
