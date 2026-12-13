// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation
import VieLotusCore

struct LatinAutoAccentReplacement: Equatable, Sendable {
    let rawToken: String
    let replacement: String
    let boundary: String
}

enum LatinKeyAction: Equatable, Sendable {
    case passthrough
    case replace(LatinAutoAccentReplacement)
}

enum LatinBackspaceAction: Equatable, Sendable {
    case passthrough
    case undo(expectedHostSuffix: String, restoreText: String)
}

/// Pure-logic session state machine for macOS Multilingual Auto-Accent (`en`, `es`, `pt`, `fr`, `de`, `id`, `it`).
/// Letters pass straight through the host during mid-word typing with zero marked-text flicker, and unambiguous
/// diacritics or language-specific shorthand macros are applied atomically at word boundaries with single-Backspace undo.
final class LatinDesktopAutoAccentSession {
    private static let boundaryCharacters: Set<Character> = [
        " ", ",", ".", "!", "?", ";", ":", "\n", "\r", "\t", ")", "]", "}", "\"", "»", "”"
    ]
    private static let technicalSuppressorCharacters: Set<Character> = [
        "/", "\\", "_", "-", "=", "@", "#", "$", "%", "^", "&", "*", "+", "<", ">", "|", "~"
    ]
    private static let maxLineBufferChars = 256
    private static let maxIgnoredTokens = 64

    private(set) var language: DesktopLatinLanguage
    private var lineBuffer: String = ""
    private var currentToken: String = ""
    private var precededByTechnicalDelimiter: Bool = false
    private var technicalSuppressed: Bool = false
    private var inBacktick: Bool = false
    private var lastUndo: (rawToken: String, replacedToken: String, boundary: String)?
    private var ignoredTokens: Set<String> = []

    init(language: DesktopLatinLanguage = .spanish) {
        self.language = language
    }

    func setLanguage(_ newLanguage: DesktopLatinLanguage) {
        guard language != newLanguage else { return }
        language = newLanguage
        ignoredTokens.removeAll()
        reset()
    }

    func reset() {
        lineBuffer = ""
        currentToken = ""
        precededByTechnicalDelimiter = false
        technicalSuppressed = false
        inBacktick = false
        lastUndo = nil
    }

    func feed(
        character: Character,
        autoAccentEnabled: Bool,
        macroEnabled: Bool,
        macroEngine: MacroEngine = .shared,
        lexicon: DesktopLatinAutoAccentLexicon = .shared
    ) -> LatinKeyAction {
        if character == "`" {
            inBacktick.toggle()
            currentToken = ""
            precededByTechnicalDelimiter = true
            technicalSuppressed = false
            lastUndo = nil
            appendToLineBuffer(character)
            return .passthrough
        }

        let isElisionApostrophe = (language == .french || language == .italian)
            && (character == "'" || character == "’")
            && !currentToken.isEmpty

        if character.isLetter || isElisionApostrophe {
            if currentToken.isEmpty {
                precededByTechnicalDelimiter = lineBuffer.last.map(MacroEngine.isTechnicalDelimiter) ?? false
            }
            if !inBacktick && !technicalSuppressed {
                currentToken.append(character)
            }
            appendToLineBuffer(character)
            lastUndo = nil
            return .passthrough
        }

        if Self.boundaryCharacters.contains(character) {
            let boundaryStr = String(character)
            if !currentToken.isEmpty {
                let raw = currentToken
                let suppressMacro = MacroEngine.shouldSuppressMacroExpansion(
                    precededByTechnicalDelimiter: precededByTechnicalDelimiter,
                    boundaryChar: character
                )

                if macroEnabled,
                   !suppressMacro,
                   let expanded = macroEngine.lookup(word: raw, language: language.macroLanguage),
                   expanded != raw {
                    lastUndo = (rawToken: raw, replacedToken: expanded, boundary: boundaryStr)
                    replaceTailTokenInLineBuffer(rawToken: raw, with: expanded, boundary: character)
                    currentToken = ""
                    precededByTechnicalDelimiter = MacroEngine.isTechnicalDelimiter(character)
                    updateBoundaryFlags(for: character)
                    return .replace(LatinAutoAccentReplacement(
                        rawToken: raw,
                        replacement: expanded,
                        boundary: boundaryStr
                    ))
                }

                let resolvedMatch: DesktopLatinAutocorrectMatch?
                if autoAccentEnabled,
                   !inBacktick,
                   !technicalSuppressed,
                   !ignoredTokens.contains(raw.lowercased()) {
                    resolvedMatch = lexicon.lookupMatch(rawWord: raw, language: language)
                } else {
                    resolvedMatch = nil
                }

                if let match = resolvedMatch,
                   match.replacement != raw,
                   match.originalWord == raw {
                    lastUndo = (rawToken: raw, replacedToken: match.replacement, boundary: boundaryStr)
                    replaceTailTokenInLineBuffer(rawToken: raw, with: match.replacement, boundary: character)
                    currentToken = ""
                    precededByTechnicalDelimiter = MacroEngine.isTechnicalDelimiter(character)
                    updateBoundaryFlags(for: character)
                    return .replace(LatinAutoAccentReplacement(
                        rawToken: raw,
                        replacement: match.replacement,
                        boundary: boundaryStr
                    ))
                }
            }

            currentToken = ""
            precededByTechnicalDelimiter = MacroEngine.isTechnicalDelimiter(character)
            updateBoundaryFlags(for: character)
            lastUndo = nil
            if character == "\n" || character == "\r" {
                lineBuffer = ""
            } else {
                appendToLineBuffer(character)
            }
            return .passthrough
        }

        lastUndo = nil
        currentToken = ""
        if character.isNumber || Self.technicalSuppressorCharacters.contains(character) {
            technicalSuppressed = true
        } else if character == "(" || character == "[" || character == "{" {
            technicalSuppressed = false
        }
        precededByTechnicalDelimiter = MacroEngine.isTechnicalDelimiter(character)
        appendToLineBuffer(character)
        return .passthrough
    }

    func handleBackspace() -> LatinBackspaceAction {
        if let undo = lastUndo {
            lastUndo = nil
            if ignoredTokens.count >= Self.maxIgnoredTokens {
                ignoredTokens.removeAll()
            }
            ignoredTokens.insert(undo.rawToken.lowercased())

            let suffix = undo.replacedToken + undo.boundary
            if lineBuffer.hasSuffix(suffix) {
                lineBuffer.removeLast(suffix.count)
                lineBuffer.append(undo.rawToken)
            } else {
                lineBuffer = undo.rawToken
            }
            if lineBuffer.count > Self.maxLineBufferChars {
                lineBuffer = String(lineBuffer.suffix(Self.maxLineBufferChars))
            }
            currentToken = undo.rawToken
            precededByTechnicalDelimiter = false
            technicalSuppressed = false
            return .undo(expectedHostSuffix: suffix, restoreText: undo.rawToken)
        }

        if !currentToken.isEmpty {
            currentToken.removeLast()
        }
        if !lineBuffer.isEmpty {
            lineBuffer.removeLast()
        }
        return .passthrough
    }

    private func updateBoundaryFlags(for boundary: Character) {
        if boundary == "." {
            technicalSuppressed = true
        } else if boundary == " " || boundary == "\t" || boundary == "\r" || boundary == "\n" {
            technicalSuppressed = false
        }
        if boundary == "\r" || boundary == "\n" {
            inBacktick = false
        }
    }

    private func appendToLineBuffer(_ ch: Character) {
        lineBuffer.append(ch)
        if lineBuffer.count > Self.maxLineBufferChars {
            lineBuffer.removeFirst(lineBuffer.count - Self.maxLineBufferChars)
        }
    }

    private func replaceTailTokenInLineBuffer(rawToken: String, with replacement: String, boundary: Character) {
        if boundary == "\n" || boundary == "\r" {
            lineBuffer = ""
            return
        }
        if lineBuffer.hasSuffix(rawToken) {
            lineBuffer.removeLast(rawToken.count)
        }
        lineBuffer.append(replacement)
        lineBuffer.append(boundary)
        if lineBuffer.count > Self.maxLineBufferChars {
            lineBuffer = String(lineBuffer.suffix(Self.maxLineBufferChars))
        }
    }
}
