// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation
import VieLotusCore
import VieLotusTrace

extension Notification.Name {
    static let vieLotusUILanguageDidChange = Notification.Name("VieLotusIM.uiLanguageDidChange")
}

/// Thread-safe, zero-restart 8-language localization helper for macOS SenBoard UI.
enum L10n {
    private static let lock = NSLock()
    private static var cachedPreference: UILanguagePreference = {
        let raw = UserDefaults.standard.string(forKey: UILanguagePreference.userDefaultsKey)
        return UILanguagePreference.fromStored(raw)
    }()

    static var preference: UILanguagePreference {
        lock.lock()
        defer { lock.unlock() }
        return cachedPreference
    }

    static func setPreference(_ pref: UILanguagePreference) {
        lock.lock()
        cachedPreference = pref
        lock.unlock()
    }

    static var resolvedLanguage: ResolvedUILanguage {
        preference.resolvedLanguage()
    }

    static var isEnglish: Bool {
        preference.resolvedIsEnglish()
    }

    static func tr(_ vi: String, _ en: String, language: ResolvedUILanguage? = nil) -> String {
        SenBoardUIStrings.translate(vi: vi, en: en, language: language ?? resolvedLanguage)
    }

    static func fmt(_ vi: String, _ en: String, _ args: CVarArg..., language: ResolvedUILanguage? = nil) -> String {
        SenBoardUIStrings.format(vi: vi, en: en, language: language ?? resolvedLanguage, arguments: args)
    }
}

extension ClipboardCharsetMode {
    var localizedMenuTitle: String {
        switch self {
        case .nfdToNFC:
            return L10n.tr(
                "Unicode tổ hợp → dựng sẵn (NFD → NFC)",
                "Decomposed Unicode → Precomposed (NFD → NFC)"
            )
        case .tcvn3ToUnicode:
            return "TCVN3 (ABC) → Unicode"
        case .vniWindowsToUnicode:
            return "VNI Windows → Unicode"
        case .stripDiacritics:
            return L10n.tr("Loại bỏ dấu (Strip Diacritics)", "Strip Diacritics")
        case .uppercase:
            return L10n.tr("CHỮ HOA (UPPERCASE)", "UPPERCASE")
        case .lowercase:
            return L10n.tr("chữ thường (lowercase)", "lowercase")
        case .titleCase:
            return L10n.tr("Viết Hoa Đầu Từ (Title Case)", "Title Case")
        case .unicodeToTcvn3:
            return "Unicode → TCVN3 (ABC)"
        case .unicodeToVniWindows:
            return "Unicode → VNI Windows"
        }
    }

    var localizedCompactMenuTitle: String {
        switch self {
        case .nfdToNFC:
            return L10n.tr(
                "Chuẩn hóa Clipboard (NFD → NFC)",
                "Normalize Clipboard (NFD → NFC)"
            )
        case .tcvn3ToUnicode:
            return L10n.tr(
                "Clipboard: TCVN3 → Unicode",
                "Clipboard: TCVN3 → Unicode"
            )
        case .vniWindowsToUnicode:
            return L10n.tr(
                "Clipboard: VNI Windows → Unicode",
                "Clipboard: VNI Windows → Unicode"
            )
        case .stripDiacritics:
            return L10n.tr("Clipboard: Loại bỏ dấu", "Clipboard: Strip Diacritics")
        case .uppercase:
            return L10n.tr("Clipboard: CHỮ HOA", "Clipboard: UPPERCASE")
        case .lowercase:
            return L10n.tr("Clipboard: chữ thường", "Clipboard: lowercase")
        case .titleCase:
            return L10n.tr("Clipboard: Viết Hoa Đầu Từ", "Clipboard: Title Case")
        case .unicodeToTcvn3:
            return "Clipboard: Unicode → TCVN3"
        case .unicodeToVniWindows:
            return "Clipboard: Unicode → VNI Windows"
        }
    }
}

extension InputSourceStatus {
    func localizedConflictWarningText(language: ResolvedUILanguage = L10n.resolvedLanguage) -> String? {
        if !runningThirdPartyIMEs.isEmpty {
            let joined = runningThirdPartyIMEs.joined(separator: ", ")
            return L10n.fmt(
                "Phát hiện %@ đang chạy ngầm — hãy thoát để tránh xung đột phím",
                "%@ running in background — quit it to avoid keystroke conflicts",
                joined,
                language: language
            )
        }
        if isConflictingAppleVietnameseActive {
            return L10n.tr(
                "Chuyển sang SenBoard trên thanh menu để tránh xung đột",
                "Switch to SenBoard from the menu bar to avoid conflicts",
                language: language
            )
        }
        if !enabledAppleVietnameseNames.isEmpty {
            if enabledAppleVietnameseNames.count == 1 {
                let name = enabledAppleVietnameseNames[0]
                return L10n.fmt(
                    "Bộ gõ Apple (%@) đang bật kèm — nên tắt bớt",
                    "Apple IME (%@) is also enabled — consider disabling it",
                    name,
                    language: language
                )
            }
            return L10n.fmt(
                "Đang bật kèm %d bộ gõ Tiếng Việt của Apple — nên tắt bớt",
                "%d Apple Vietnamese IMEs also enabled — consider disabling them",
                enabledAppleVietnameseNames.count,
                language: language
            )
        }
        return nil
    }

    func localizedSummaryTitle(language: ResolvedUILanguage = L10n.resolvedLanguage) -> String {
        switch state {
        case .active:
            if !runningThirdPartyIMEs.isEmpty {
                let joined = runningThirdPartyIMEs.joined(separator: ", ")
                return L10n.fmt(
                    "Đang dùng SenBoard • Cảnh báo %@",
                    "SenBoard Active • Conflict: %@",
                    joined,
                    language: language
                )
            }
            if !enabledAppleVietnameseNames.isEmpty {
                return L10n.tr(
                    "Đang dùng SenBoard • Bộ gõ Apple đang bật",
                    "SenBoard Active • Apple IME also enabled",
                    language: language
                )
            }
            return L10n.tr("Đang dùng SenBoard", "SenBoard Active", language: language)
        case .enabledAppleVietnameseActive:
            let name = activeInputSourceName ?? L10n.tr("Tiếng Việt Apple", "Apple Vietnamese", language: language)
            return L10n.fmt("Đang chọn bộ gõ Apple (%@)", "Apple IME active (%@)", name, language: language)
        case .enabledNotSelected:
            let name = activeInputSourceName ?? L10n.tr("Bàn phím khác", "Another keyboard", language: language)
            return L10n.fmt("Đã bật • Đang chọn %@", "Enabled • Active: %@", name, language: language)
        case .registeredNotEnabled:
            return L10n.tr("Chưa bật trong Nguồn đầu vào", "Not enabled in Input Sources", language: language)
        case .notRegistered:
            return L10n.tr("Chưa đăng ký với macOS", "Not registered with macOS", language: language)
        }
    }

    func localizedSummarySubtitle(language: ResolvedUILanguage = L10n.resolvedLanguage) -> String {
        if let warning = localizedConflictWarningText(language: language) {
            return warning
        }
        switch state {
        case .active:
            return L10n.tr(
                "Fn / 🌐 hoặc Ctrl + Space để chuyển nhanh",
                "Press Fn / 🌐 or Ctrl + Space to switch input sources",
                language: language
            )
        case .enabledAppleVietnameseActive:
            return L10n.tr(
                "Chuyển sang SenBoard trên thanh menu để tránh xung đột",
                "Switch to SenBoard from the menu bar to avoid conflicts",
                language: language
            )
        case .enabledNotSelected:
            return L10n.tr(
                "Bấm Fn / 🌐 hoặc Ctrl + Space để chuyển sang SenBoard",
                "Press Fn / 🌐 or Ctrl + Space to switch to SenBoard",
                language: language
            )
        case .registeredNotEnabled:
            return L10n.tr(
                "Mở Cài đặt Bàn phím → Nguồn đầu vào để thêm SenBoard",
                "Open Keyboard Settings → Input Sources to add SenBoard",
                language: language
            )
        case .notRegistered:
            return L10n.tr(
                "Cài qua bộ cài SenBoard (.pkg) hoặc đăng xuất / đăng nhập lại",
                "Install via the SenBoard (.pkg) installer or log out and back in",
                language: language
            )
        }
    }
}
