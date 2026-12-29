// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import AppKit
import CryptoKit
import Foundation
import VieLotusCore
import VieLotusTrace

/// Cấu trúc thông tin bản phát hành mới cho SenBoard (`stevedat/VieLotus-IM`)
public struct ReleaseManifest: Codable, Sendable, Equatable {
    public let version: String
    public let pkgURL: String
    public let checksumsURL: String?
    public let sha256: String
    public let releaseNotes: String?
    public let releasePageURL: String?

    public init(
        version: String,
        pkgURL: String,
        checksumsURL: String? = nil,
        sha256: String = "",
        releaseNotes: String? = nil,
        releasePageURL: String? = nil
    ) {
        self.version = version
        self.pkgURL = pkgURL
        self.checksumsURL = checksumsURL
        self.sha256 = sha256
        self.releaseNotes = releaseNotes
        self.releasePageURL = releasePageURL
    }
}

/// Trạng thái kiểm tra & cập nhật phần mềm (On-Demand — chỉ chạy khi mở Cài đặt)
public enum UpdateStatus: Equatable, Sendable {
    case idle
    case checking
    case upToDate(version: String)
    case updateAvailable(ReleaseManifest)
    case downloading(progress: Double)
    case installing
    case error(message: String)
}

/// Quản lý kiểm tra và cập nhật tự động xác thực SHA-256 cho SenBoard (lõi VieLotusIM).
/// Tuân thủ kiến trúc "Pure Apple Native": KHÔNG chạy timer ngầm trong tiến trình gõ phím,
/// chỉ kiểm tra khi người dùng mở cửa sổ Cài đặt hoặc bấm nút "Kiểm tra cập nhật".
@MainActor
public final class UpdateManager: ObservableObject {
    public static let shared = UpdateManager()

    @Published public private(set) var status: UpdateStatus = .idle
    @Published public private(set) var lastCheckedAt: Date?
    @Published public private(set) var downloadedBytes: Int64 = 0
    @Published public private(set) var totalBytes: Int64 = 0
    @Published public private(set) var lastManifest: ReleaseManifest?
    @Published public private(set) var lastSignatureSummary: String?

    private var activeDownloadTask: Task<Void, Never>?
    private var activeURLTask: URLSessionDataTask?

    public let githubRepoSlug = "stevedat/VieLotus-IM"

    public var currentVersion: String {
        Self.normalizeVersion(AppInfo.appVersion)
    }

    public var releasesWebURL: URL {
        URL(string: "https://senboard.app/support#macos")!
    }

    private var primaryEdgeManifestURL: URL {
        URL(string: "https://senboard.app/api/updates/latest.json")!
    }

    private var githubLatestReleaseAPIURL: URL {
        URL(string: "https://api.github.com/repos/\(githubRepoSlug)/releases/latest")!
    }

    private static let maxInstallerDownloadBytes: Int64 = 128 * 1024 * 1024

    private init() {}

    // MARK: - Public Actions

    /// Tự động kiểm tra nhẹ nhàng khi mở cửa sổ Cài đặt (tối đa 1 lần mỗi 30 phút)
    public func checkIfNeededOnSettingsOpen() async {
        if case .downloading = status { return }
        if case .installing = status { return }
        if case .checking = status { return }
        if let last = lastCheckedAt, Date().timeIntervalSince(last) < 1800 {
            return
        }
        await checkForUpdates(userInitiated: false)
    }

    /// Kiểm tra bản cập nhật mới từ GitHub Releases
    public func checkForUpdates(userInitiated: Bool = true) async {
        if case .checking = status { return }
        if case .downloading = status { return }
        if case .installing = status { return }

        status = .checking

        do {
            let manifest = try await fetchLatestManifest()
            lastCheckedAt = Date()
            lastManifest = manifest

            if Self.isVersion(manifest.version, newerThan: currentVersion) {
                status = .updateAvailable(manifest)
            } else {
                status = .upToDate(version: currentVersion)
            }
        } catch {
            if userInitiated {
                status = .error(message: L10n.tr(
                    "Không thể kết nối máy chủ cập nhật SenBoard.",
                    "Unable to reach the SenBoard update server."
                ))
            } else {
                status = .idle
            }
        }
    }

    /// Khởi chạy tác vụ tải & cài đặt có thể huỷ giữa chừng từ UpdateSheetView
    public func startDownloadAndInstall() {
        guard case .updateAvailable = status else { return }
        activeDownloadTask?.cancel()
        activeDownloadTask = Task { [weak self] in
            await self?.downloadAndInstallUpdate()
        }
    }

    /// Huỷ tải xuống hiện tại và khôi phục trạng thái sẵn sàng cập nhật
    public func cancelDownload() {
        activeURLTask?.cancel()
        activeURLTask = nil
        activeDownloadTask?.cancel()
        activeDownloadTask = nil
        downloadedBytes = 0
        totalBytes = 0
        if let manifest = lastManifest, Self.isVersion(manifest.version, newerThan: currentVersion) {
            status = .updateAvailable(manifest)
        } else {
            status = .idle
        }
    }

    /// Tải về gói cập nhật `.pkg`, đối chiếu mã băm SHA-256 từ manifest / `checksums.sha256` và cài đặt 1 chạm
    public func downloadAndInstallUpdate() async {
        guard case .updateAvailable(let manifest) = status else { return }
        guard let pkgDownloadURL = URL(string: manifest.pkgURL),
              Self.isAllowedUpdateURL(pkgDownloadURL) else {
            status = .error(message: L10n.tr(
                "Đường dẫn gói cập nhật không hợp lệ.",
                "Invalid update package URL."
            ))
            return
        }

        downloadedBytes = 0
        totalBytes = 0
        lastSignatureSummary = nil
        status = .downloading(progress: 0.02)

        let fm = FileManager.default
        let tempDir = fm.temporaryDirectory.appendingPathComponent(
            "SenBoard-Update-\(UUID().uuidString)",
            isDirectory: true
        )

        do {
            try fm.createDirectory(at: tempDir, withIntermediateDirectories: true)

            // 1. Resolve expected SHA-256 from manifest or checksums.sha256
            var expectedSha = Self.extractHexSha256(from: manifest.sha256)
            if expectedSha.count != 64,
               let csURLStr = manifest.checksumsURL,
               let csURL = URL(string: csURLStr),
               Self.isAllowedUpdateURL(csURL) {
                status = .downloading(progress: 0.05)
                if let csText = try? await downloadText(from: csURL) {
                    let remoteAssetName = pkgDownloadURL.lastPathComponent
                    let resolvedForAsset = Self.parseSha256ForAsset(named: remoteAssetName, inChecksumsText: csText)
                    expectedSha = resolvedForAsset.isEmpty
                        ? Self.parseSha256ForAsset(named: "VieLotusIM.pkg", inChecksumsText: csText)
                        : resolvedForAsset
                }
            }

            guard expectedSha.count == 64 else {
                try? fm.removeItem(at: tempDir)
                status = .error(message: L10n.tr(
                    "Không tìm thấy mã kiểm tra SHA-256 chính thức.",
                    "Official SHA-256 checksum not found."
                ))
                return
            }

            // 2. Stream-download installer .pkg with live byte progress & incremental SHA-256
            let targetPkgURL = tempDir.appendingPathComponent("SenBoard-\(manifest.version).pkg")
            var request = URLRequest(url: pkgDownloadURL)
            request.cachePolicy = .reloadIgnoringLocalAndRemoteCacheData
            request.timeoutInterval = 180
            request.setValue(
                "SenBoard/\(currentVersion) (macOS; AutoUpdater)",
                forHTTPHeaderField: "User-Agent"
            )

            let actualHex = try await streamDownloadAndHash(
                request: request,
                destinationURL: targetPkgURL
            ) { [weak self] dl, tot in
                Task { @MainActor [weak self] in
                    guard let self else { return }
                    self.downloadedBytes = dl
                    self.totalBytes = tot
                    if case .downloading = self.status {
                        let frac: Double = (tot > 0)
                            ? min(0.99, max(0.05, Double(dl) / Double(tot)))
                            : 0.50
                        self.status = .downloading(progress: frac)
                    }
                }
            }

            try Task.checkCancellation()

            // 3. Verify SHA-256 integrity
            guard actualHex.lowercased() == expectedSha.lowercased() else {
                try? fm.removeItem(at: tempDir)
                status = .error(message: L10n.tr(
                    "Mã băm SHA-256 không khớp. Đã huỷ cài đặt để bảo vệ an toàn.",
                    "SHA-256 checksum mismatch. Installation cancelled for safety."
                ))
                return
            }

            // 4. Verify macOS pkg signature (mandatory Developer ID Installer + Team ID match on signed releases)
            let sigReport = await Self.inspectPkgSignatureReport(at: targetPkgURL)
            let runningTeamID = PkgSignatureVerifier.currentBundleDeveloperTeamID()
            switch PkgSignatureVerifier.evaluatePolicy(pkgReport: sigReport, runningBundleTeamID: runningTeamID) {
            case .allowed(let summary):
                lastSignatureSummary = summary
            case .rejected:
                try? fm.removeItem(at: tempDir)
                status = .error(message: L10n.tr(
                    "Chữ ký Developer ID Installer của gói cập nhật không hợp lệ. Đã huỷ cài đặt để bảo vệ an toàn.",
                    "Update package Developer ID Installer signature check failed. Installation cancelled for safety."
                ))
                return
            }

            status = .downloading(progress: 1.0)
            status = .installing

            // 5. Install VieLotusIM.pkg via macOS administrator prompt (or open standard Installer on cancel)
            let installResult = await Self.runPrivilegedPkgInstaller(pkgURL: targetPkgURL)
            switch installResult {
            case .installed:
                try? fm.removeItem(at: tempDir)
                status = .upToDate(version: manifest.version)
            case .cancelledByUser:
                // Open the verified .pkg in standard macOS Installer GUI as a friendly fallback
                NSWorkspace.shared.open(targetPkgURL)
                status = .updateAvailable(manifest)
            case .failed(let reason):
                NSWorkspace.shared.open(targetPkgURL)
                status = .error(message: reason)
            }
        } catch is CancellationError {
            try? fm.removeItem(at: tempDir)
            if Self.isVersion(manifest.version, newerThan: currentVersion) {
                status = .updateAvailable(manifest)
            } else {
                status = .idle
            }
        } catch let urlErr as URLError where urlErr.code == .cancelled {
            try? fm.removeItem(at: tempDir)
            if Self.isVersion(manifest.version, newerThan: currentVersion) {
                status = .updateAvailable(manifest)
            } else {
                status = .idle
            }
        } catch {
            try? fm.removeItem(at: tempDir)
            status = .error(message: L10n.tr(
                "Tải bản cập nhật thất bại. Vui lòng thử lại.",
                "Failed to download update. Please try again."
            ))
        }
        activeURLTask = nil
    }

    public func openReleaseDownloadPage() {
        if let manifest = lastManifest,
           let pageStr = manifest.releasePageURL,
           let url = URL(string: pageStr),
           Self.isSenBoardWebURL(url) {
            NSWorkspace.shared.open(url)
            return
        }
        NSWorkspace.shared.open(releasesWebURL)
    }

    // MARK: - Unified Edge Manifest + GitHub Releases Fallback

    private struct EdgeAssetDTO: Decodable {
        let name: String
        let url: String
        let sha256: String?
    }

    private struct EdgeAssetsMapDTO: Decodable {
        let macos: EdgeAssetDTO?
    }

    private struct EdgeUpdateManifestDTO: Decodable {
        let schemaVersion: Int?
        let version: String
        let releasePageUrl: String?
        let checksumsUrl: String?
        let releaseNotes: String?
        let assets: EdgeAssetsMapDTO
    }

    private struct GitHubReleaseAssetDTO: Decodable {
        let name: String
        let browser_download_url: String
        let digest: String?
    }

    private struct GitHubReleaseDTO: Decodable {
        let tag_name: String
        let body: String?
        let html_url: String?
        let assets: [GitHubReleaseAssetDTO]
    }

    private func fetchLatestManifest() async throws -> ReleaseManifest {
        if let edgeManifest = try? await fetchEdgeManifest() {
            return edgeManifest
        }
        return try await fetchGitHubReleaseManifest()
    }

    private func fetchEdgeManifest() async throws -> ReleaseManifest {
        var req = URLRequest(url: primaryEdgeManifestURL)
        req.cachePolicy = .reloadIgnoringLocalAndRemoteCacheData
        req.timeoutInterval = 10
        req.setValue("application/json", forHTTPHeaderField: "Accept")
        req.setValue("SenBoard/\(currentVersion) (macOS)", forHTTPHeaderField: "User-Agent")

        let (data, resp) = try await URLSession.shared.data(for: req)
        guard let http = resp as? HTTPURLResponse,
              (200...299).contains(http.statusCode),
              let finalURL = http.url,
              Self.isAllowedUpdateURL(finalURL) else {
            throw URLError(.badServerResponse)
        }

        let dto = try JSONDecoder().decode(EdgeUpdateManifestDTO.self, from: data)
        let cleanVer = Self.normalizeVersion(dto.version)
        guard !cleanVer.isEmpty,
              let macAsset = dto.assets.macos,
              let pkgURL = URL(string: macAsset.url),
              Self.isAllowedUpdateURL(pkgURL) else {
            throw URLError(.cannotParseResponse)
        }

        let digestHex = Self.extractHexSha256(from: macAsset.sha256 ?? "")
        let sanitizedPageURL: String = {
            if let rawPage = dto.releasePageUrl,
               let parsed = URL(string: rawPage),
               Self.isSenBoardWebURL(parsed) {
                return rawPage
            }
            return releasesWebURL.absoluteString
        }()
        return ReleaseManifest(
            version: cleanVer,
            pkgURL: macAsset.url,
            checksumsURL: dto.checksumsUrl,
            sha256: digestHex,
            releaseNotes: Self.sanitizeReleaseNotesForSenBoard(dto.releaseNotes),
            releasePageURL: sanitizedPageURL
        )
    }

    private func fetchGitHubReleaseManifest() async throws -> ReleaseManifest {
        var req = URLRequest(url: githubLatestReleaseAPIURL)
        req.cachePolicy = .reloadIgnoringLocalAndRemoteCacheData
        req.timeoutInterval = 12
        req.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        req.setValue("SenBoard/\(currentVersion) (macOS)", forHTTPHeaderField: "User-Agent")

        let (data, resp) = try await URLSession.shared.data(for: req)
        guard let http = resp as? HTTPURLResponse, (200...299).contains(http.statusCode) else {
            throw URLError(.badServerResponse)
        }

        let release = try JSONDecoder().decode(GitHubReleaseDTO.self, from: data)
        let cleanVer = Self.normalizeVersion(release.tag_name)

        guard let pkgAsset = release.assets.first(where: { $0.name == "VieLotusIM.pkg" })
                ?? release.assets.first(where: { $0.name.lowercased().hasSuffix(".pkg") }),
              let pkgURL = URL(string: pkgAsset.browser_download_url),
              Self.isAllowedUpdateURL(pkgURL) else {
            throw URLError(.fileDoesNotExist)
        }

        let checksumsAsset = release.assets.first(where: { $0.name == "checksums.sha256" })
        let digestHex = Self.extractHexSha256(from: pkgAsset.digest ?? "")

        return ReleaseManifest(
            version: cleanVer,
            pkgURL: pkgAsset.browser_download_url,
            checksumsURL: checksumsAsset?.browser_download_url,
            sha256: digestHex,
            releaseNotes: Self.sanitizeReleaseNotesForSenBoard(release.body),
            releasePageURL: releasesWebURL.absoluteString
        )
    }

    private func downloadText(from url: URL) async throws -> String {
        guard Self.isAllowedUpdateURL(url) else {
            throw URLError(.unsupportedURL)
        }
        var req = URLRequest(url: url)
        req.cachePolicy = .reloadIgnoringLocalAndRemoteCacheData
        req.timeoutInterval = 15
        req.setValue("SenBoard/\(currentVersion) (macOS)", forHTTPHeaderField: "User-Agent")
        let (data, resp) = try await URLSession.shared.data(for: req)
        guard let http = resp as? HTTPURLResponse,
              (200...299).contains(http.statusCode),
              let finalURL = http.url,
              Self.isAllowedUpdateURL(finalURL),
              let text = String(data: data, encoding: .utf8) else {
            throw URLError(.badServerResponse)
        }
        return text
    }

    private final class StreamingPkgDownloadDelegate: NSObject, URLSessionDataDelegate, @unchecked Sendable {
        private let destinationURL: URL
        private let maxBytes: Int64
        private let onProgress: @Sendable (Int64, Int64) -> Void
        private var continuation: CheckedContinuation<String, Error>?
        private var fileHandle: FileHandle?
        private var hasher = SHA256()
        private var downloaded: Int64 = 0
        private var expectedTotal: Int64 = 0
        private var lastProgressEmit = Date.distantPast
        private var failedError: Error?

        init(
            destinationURL: URL,
            maxBytes: Int64,
            onProgress: @escaping @Sendable (Int64, Int64) -> Void,
            continuation: CheckedContinuation<String, Error>
        ) {
            self.destinationURL = destinationURL
            self.maxBytes = maxBytes
            self.onProgress = onProgress
            self.continuation = continuation
        }

        private func finish(with result: Result<String, Error>) {
            try? fileHandle?.close()
            fileHandle = nil
            guard let cont = continuation else { return }
            continuation = nil
            cont.resume(with: result)
        }

        func urlSession(
            _ session: URLSession,
            task: URLSessionTask,
            willPerformHTTPRedirection response: HTTPURLResponse,
            newRequest request: URLRequest,
            completionHandler: @escaping (URLRequest?) -> Void
        ) {
            guard let nextURL = request.url, UpdateManager.isAllowedUpdateURL(nextURL) else {
                failedError = URLError(.unsupportedURL)
                completionHandler(nil)
                return
            }
            completionHandler(request)
        }

        func urlSession(
            _ session: URLSession,
            dataTask: URLSessionDataTask,
            didReceive response: URLResponse,
            completionHandler: @escaping (URLSession.ResponseDisposition) -> Void
        ) {
            guard let http = response as? HTTPURLResponse,
                  (200...299).contains(http.statusCode),
                  let finalURL = http.url,
                  UpdateManager.isAllowedUpdateURL(finalURL) else {
                failedError = URLError(.badServerResponse)
                completionHandler(.cancel)
                return
            }
            if response.expectedContentLength > maxBytes {
                failedError = URLError(.dataLengthExceedsMaximum)
                completionHandler(.cancel)
                return
            }
            expectedTotal = max(0, response.expectedContentLength)
            FileManager.default.createFile(atPath: destinationURL.path, contents: nil)
            do {
                fileHandle = try FileHandle(forWritingTo: destinationURL)
                onProgress(0, expectedTotal)
                completionHandler(.allow)
            } catch {
                failedError = error
                completionHandler(.cancel)
            }
        }

        func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive data: Data) {
            guard failedError == nil, let fh = fileHandle else { return }
            downloaded += Int64(data.count)
            if downloaded > maxBytes {
                failedError = URLError(.dataLengthExceedsMaximum)
                dataTask.cancel()
                return
            }
            do {
                try fh.write(contentsOf: data)
                hasher.update(data: data)
                let now = Date()
                if now.timeIntervalSince(lastProgressEmit) >= 0.06 || (expectedTotal > 0 && downloaded >= expectedTotal) {
                    lastProgressEmit = now
                    onProgress(downloaded, expectedTotal)
                }
            } catch {
                failedError = error
                dataTask.cancel()
            }
        }

        func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
            defer { session.finishTasksAndInvalidate() }
            if let explicit = failedError {
                finish(with: .failure(explicit))
                return
            }
            if let error {
                finish(with: .failure(error))
                return
            }
            guard downloaded > 0 else {
                finish(with: .failure(URLError(.zeroByteResource)))
                return
            }
            onProgress(downloaded, expectedTotal)
            let digest = hasher.finalize()
            let hex = digest.compactMap { String(format: "%02x", $0) }.joined()
            finish(with: .success(hex))
        }
    }

    private func streamDownloadAndHash(
        request: URLRequest,
        destinationURL: URL,
        onProgress: @escaping @Sendable (Int64, Int64) -> Void
    ) async throws -> String {
        try await withCheckedThrowingContinuation { continuation in
            let delegate = StreamingPkgDownloadDelegate(
                destinationURL: destinationURL,
                maxBytes: Self.maxInstallerDownloadBytes,
                onProgress: onProgress,
                continuation: continuation
            )
            let cfg = URLSessionConfiguration.ephemeral
            cfg.timeoutIntervalForRequest = 30
            cfg.timeoutIntervalForResource = 240
            let session = URLSession(configuration: cfg, delegate: delegate, delegateQueue: nil)
            let task = session.dataTask(with: request)
            self.activeURLTask = task
            task.resume()
        }
    }

    // MARK: - Helpers (Pure & Testable)

    nonisolated public static func isSenBoardWebURL(_ url: URL) -> Bool {
        guard url.scheme?.lowercased() == "https",
              url.user == nil,
              url.password == nil,
              url.port == nil,
              let host = url.host?.lowercased() else {
            return false
        }
        return host == "senboard.app"
    }

    nonisolated public static func sanitizeReleaseNotesForSenBoard(
        _ raw: String?,
        replacementURL: String = "https://senboard.app/support#macos"
    ) -> String? {
        guard let raw, !raw.isEmpty else { return raw }
        let pattern = #"(?i)(?:https?://(?:[a-z0-9-]+\.)?github(?:usercontent)?\.(?:com|io)(?:/[^\s<>"'`)\]]*)?|(?<![a-z0-9._/-])(?:stevedat\.github\.io|github\.com/stevedat)(?:/[^\s<>"'`)\]]*)?)"#
        guard let regex = try? NSRegularExpression(pattern: pattern, options: []) else {
            return raw
        }
        let nsRaw = raw as NSString
        let matches = regex.matches(in: raw, options: [], range: NSRange(location: 0, length: nsRaw.length))
        guard !matches.isEmpty else { return raw }

        let trailingPunct = CharacterSet(charactersIn: ".,;:!?")
        var result = raw
        for match in matches.reversed() {
            guard var range = Range(match.range, in: result) else { continue }
            var matchedStr = String(result[range])
            var trimmedLen = matchedStr.count
            while let last = matchedStr.unicodeScalars.last, trailingPunct.contains(last) {
                matchedStr.removeLast()
                trimmedLen -= 1
            }
            if trimmedLen < result[range].count {
                let newEnd = result.index(range.lowerBound, offsetBy: trimmedLen)
                range = range.lowerBound..<newEnd
            }
            result.replaceSubrange(range, with: replacementURL)
        }
        return result
    }

    nonisolated public static func isAllowedUpdateURL(_ url: URL) -> Bool {
        guard url.scheme?.lowercased() == "https",
              url.user == nil,
              url.password == nil,
              let host = url.host?.lowercased() else {
            return false
        }
        return host == "senboard.app"
            || host == "github.com"
            || host == "api.github.com"
            || host == "objects.githubusercontent.com"
            || host == "release-assets.githubusercontent.com"
    }

    nonisolated public static func normalizeVersion(_ raw: String) -> String {
        var s = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        if s.hasPrefix("v") || s.hasPrefix("V") {
            s.removeFirst()
        }
        if let dashIdx = s.firstIndex(of: "-") {
            s = String(s[..<dashIdx])
        }
        return s
    }

    public static func isVersion(_ remote: String, newerThan local: String) -> Bool {
        let rParts = normalizeVersion(remote).split(separator: ".").compactMap { Int($0) }
        let lParts = normalizeVersion(local).split(separator: ".").compactMap { Int($0) }
        let maxCount = max(rParts.count, lParts.count)
        for i in 0..<maxCount {
            let r = i < rParts.count ? rParts[i] : 0
            let l = i < lParts.count ? lParts[i] : 0
            if r != l {
                return r > l
            }
        }
        return false
    }

    public static func extractHexSha256(from raw: String) -> String {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        let hexCandidate: String
        if trimmed.hasPrefix("sha256:") {
            hexCandidate = String(trimmed.dropFirst("sha256:".count))
        } else {
            hexCandidate = trimmed
        }
        guard hexCandidate.count == 64,
              hexCandidate.allSatisfy({ $0.isHexDigit }) else {
            return ""
        }
        return hexCandidate
    }

    public static func parseSha256ForAsset(named assetName: String, inChecksumsText text: String) -> String {
        for rawLine in text.split(whereSeparator: \.isNewline) {
            let line = rawLine.trimmingCharacters(in: .whitespacesAndNewlines)
            if line.isEmpty || line.hasPrefix("#") { continue }
            let parts = line.split(whereSeparator: { $0 == " " || $0 == "\t" })
            guard parts.count >= 2 else { continue }
            let hashCandidate = String(parts[0]).lowercased()
            var fileCandidate = String(parts.last!)
            if fileCandidate.hasPrefix("*") || fileCandidate.hasPrefix("./") {
                fileCandidate = fileCandidate.trimmingCharacters(in: CharacterSet(charactersIn: "*./"))
            }
            let baseName = (fileCandidate as NSString).lastPathComponent
            if baseName == assetName, hashCandidate.count == 64, hashCandidate.allSatisfy({ $0.isHexDigit }) {
                return hashCandidate
            }
        }
        return ""
    }

    private static func inspectPkgSignatureReport(at pkgURL: URL) async -> PkgSignatureReport {
        await Task.detached(priority: .utility) {
            let proc = Process()
            proc.executableURL = URL(fileURLWithPath: "/usr/sbin/pkgutil")
            proc.arguments = ["--check-signature", pkgURL.path]
            let outPipe = Pipe()
            proc.standardOutput = outPipe
            proc.standardError = Pipe()
            do {
                try proc.run()
                proc.waitUntilExit()
                let outData = outPipe.fileHandleForReading.readDataToEndOfFile()
                let text = String(data: outData, encoding: .utf8) ?? ""
                return PkgSignatureVerifier.parsePkgutilOutput(text, exitStatus: proc.terminationStatus)
            } catch {
                return PkgSignatureReport(
                    isSigned: false,
                    isDeveloperIDInstaller: false,
                    isAppleTrustedDistribution: false,
                    teamIdentifier: nil,
                    summary: nil
                )
            }
        }.value
    }

    private enum PkgInstallOutcome: Sendable {
        case installed
        case cancelledByUser
        case failed(String)
    }

    private static func runPrivilegedPkgInstaller(pkgURL: URL) async -> PkgInstallOutcome {
        await Task.detached(priority: .userInitiated) {
            let pkgPath = pkgURL.path
            let escapedForShell = pkgPath.replacingOccurrences(of: "\\", with: "\\\\")
                .replacingOccurrences(of: "\"", with: "\\\"")
            let appleScript = "do shell script \"/usr/sbin/installer -pkg \\\"\(escapedForShell)\\\" -target /\" with administrator privileges"

            let proc = Process()
            proc.executableURL = URL(fileURLWithPath: "/usr/bin/osascript")
            proc.arguments = ["-e", appleScript]

            let errPipe = Pipe()
            proc.standardOutput = Pipe()
            proc.standardError = errPipe

            do {
                try proc.run()
                proc.waitUntilExit()
                if proc.terminationStatus == 0 {
                    return .installed
                }
                let errData = errPipe.fileHandleForReading.readDataToEndOfFile()
                let errStr = String(data: errData, encoding: .utf8) ?? ""
                if errStr.contains("-128") || errStr.localizedCaseInsensitiveContains("canceled") || errStr.localizedCaseInsensitiveContains("cancelled") {
                    return .cancelledByUser
                }
                return .failed(L10n.tr(
                    "Đã mở bộ cài SenBoard để hoàn tất cập nhật.",
                    "Opened the SenBoard installer to complete the update."
                ))
            } catch {
                return .failed(L10n.tr(
                    "Đã mở bộ cài SenBoard để hoàn tất cập nhật.",
                    "Opened the SenBoard installer to complete the update."
                ))
            }
        }.value
    }
}
