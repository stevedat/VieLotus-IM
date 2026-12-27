// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import XCTest
@testable import VieLotusCore
@testable import VieLotusTrace

final class OnboardingPracticeSpecTests: XCTestCase {
    private func popUTF16Units(_ buffer: inout String, count: Int) {
        let units = Array(buffer.utf16)
        guard count >= 0, count <= units.count else { return }
        buffer = String(decoding: units.prefix(units.count - count), as: UTF16.self)
    }

    private func driveVietnamesePrompt(
        keys: String,
        inputMethod: InputMethodType,
        smartBilingual: Bool,
        modernOrthography: Bool
    ) -> String {
        #if os(macOS)
        SmartBilingualDetector.spellCheckerProvider = MacSpellChecker()
        #endif
        let session = InputSessionManager()
        session.setInputMethod(inputMethod)
        session.setGrammarProfile(.senFlex)
        session.setSmartBilingualEnabled(smartBilingual)
        session.setModernOrthography(modernOrthography)

        var output = ""
        for ch in keys {
            if session.isWordBoundary(ch) {
                if session.isComposing {
                    let action = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: ch)
                    switch action {
                    case .commit(let bs, let txt, _), .replace(let bs, let txt):
                        popUTF16Units(&output, count: bs)
                        output.append(txt)
                        output.append(ch)
                    case .passThrough, .consumed, .reset:
                        output.append(ch)
                    }
                } else {
                    output.append(ch)
                }
            } else {
                let action = session.handleCharacter(ch)
                switch action {
                case .replace(let bs, let txt):
                    popUTF16Units(&output, count: bs)
                    output.append(txt)
                case .passThrough:
                    output.append(ch)
                case .consumed, .commit, .reset:
                    break
                }
            }
        }
        if session.isComposing {
            let action = session.commitWord(smartBilingualEnabled: smartBilingual, boundaryChar: nil)
            switch action {
            case .commit(let bs, let txt, _), .replace(let bs, let txt):
                popUTF16Units(&output, count: bs)
                output.append(txt)
            default:
                break
            }
        }
        return output
    }

    private func driveLatinPrompt(keys: String, language: DesktopLatinLanguage) -> String {
        let lexicon = DesktopLatinAutoAccentLexicon.shared
        let tokens = keys.split(separator: " ", omittingEmptySubsequences: false).map(String.init)
        let transformed = tokens.map { token -> String in
            lexicon.lookupMatch(rawWord: token, language: language)?.replacement ?? token
        }
        return transformed.joined(separator: " ")
    }

    func testAllVietnamesePracticePromptsMatchEngineOutput() {
        let combos: [(isVNI: Bool, smartBilingual: Bool, modernOrthography: Bool)] = [
            (false, false, true),
            (false, false, false),
            (false, true, true),
            (true, false, true),
            (true, false, false),
            (true, true, true),
        ]

        for combo in combos {
            let prompts = OnboardingPracticeSpec.prompts(
                language: .vietnamese,
                isVNI: combo.isVNI,
                smartBilingual: combo.smartBilingual,
                modernOrthography: combo.modernOrthography
            )
            XCTAssertEqual(prompts.count, 3)
            for prompt in prompts {
                let typed = driveVietnamesePrompt(
                    keys: prompt.keys,
                    inputMethod: combo.isVNI ? .vni : .telex,
                    smartBilingual: combo.smartBilingual,
                    modernOrthography: combo.modernOrthography
                )
                XCTAssertTrue(
                    OnboardingPracticeSpec.matches(typed: typed, prompt: prompt),
                    "Mismatch for isVNI=\(combo.isVNI) smartBilingual=\(combo.smartBilingual) modern=\(combo.modernOrthography): keys='\(prompt.keys)' produced '\(typed)', expected '\(prompt.expected)'"
                )
            }
        }
    }

    func testAllSevenLatinLanguagesExamplesAndPromptsMatchBundledLexicon() {
        let mapping: [(OnboardingTypingLanguage, DesktopLatinLanguage)] = [
            (.english, .english),
            (.spanish, .spanish),
            (.portuguese, .portuguese),
            (.french, .french),
            (.german, .german),
            (.indonesian, .indonesian),
            (.italian, .italian),
        ]
        let lexicon = DesktopLatinAutoAccentLexicon.shared

        for (onboardLang, latinLang) in mapping {
            // Every Step 1 quick example must exist and transform exactly as displayed
            XCTAssertEqual(onboardLang.quickExamples.count, 6, "Expected 6 quick examples for \(onboardLang.rawValue)")
            for pair in onboardLang.quickExamples {
                let match = lexicon.lookupMatch(rawWord: pair.raw, language: latinLang)
                XCTAssertEqual(
                    match?.replacement,
                    pair.expected,
                    "Quick example mismatch for \(onboardLang.rawValue): '\(pair.raw)' -> '\(match?.replacement ?? "nil")', expected '\(pair.expected)'"
                )
            }

            // Every Step 3 practice prompt must transform via real lexicon to match expected text
            let prompts = OnboardingPracticeSpec.prompts(language: onboardLang)
            XCTAssertEqual(prompts.count, 3)
            for prompt in prompts {
                let typed = driveLatinPrompt(keys: prompt.keys, language: latinLang)
                XCTAssertTrue(
                    OnboardingPracticeSpec.matches(typed: typed, prompt: prompt),
                    "Latin practice mismatch for \(onboardLang.rawValue): keys='\(prompt.keys)' produced '\(typed)', expected '\(prompt.expected)'"
                )
            }
        }
    }

    func testNormalizeAndMatchHandlesNFDWhitespaceCaseAndOrthographyVariants() {
        let prompt = OnboardingPracticeSpec.prompts(
            language: .vietnamese,
            isVNI: false,
            smartBilingual: false,
            modernOrthography: true
        )[2]

        let decomposed = "  Hoà   bình vui vẻ  ".decomposedStringWithCanonicalMapping
        XCTAssertTrue(OnboardingPracticeSpec.matches(typed: decomposed, prompt: prompt))
        XCTAssertTrue(OnboardingPracticeSpec.matches(typed: "hòa bình vui vẻ", prompt: prompt))
        XCTAssertFalse(OnboardingPracticeSpec.matches(typed: "hoa binh vui ve", prompt: prompt))
        XCTAssertFalse(OnboardingPracticeSpec.matches(typed: "   ", prompt: prompt))
    }

    func testNextStepAfterWelcomeSkipsInputSourceOnlyWhenActive() {
        XCTAssertEqual(
            OnboardingPracticeSpec.nextStepAfterWelcome(isInputSourceActive: true),
            .practice
        )
        XCTAssertEqual(
            OnboardingPracticeSpec.nextStepAfterWelcome(isInputSourceActive: false),
            .inputSource
        )
        XCTAssertEqual(
            OnboardingPracticeSpec.nextStepAfterWelcome(isInputSourceActive: true, forceShowInputSourceStep: true),
            .inputSource
        )
    }

    func testClampedWindowSizeAdaptsToSmallAndLargeDisplays() {
        // Large Retina / 1440x900 desktop -> uses full preferred 640x580
        let standard = OnboardingPracticeSpec.clampedWindowSize(visibleWidth: 1440, visibleHeight: 875)
        XCTAssertEqual(standard.width, 640)
        XCTAssertEqual(standard.height, 580)

        // Compact 1280x720 with Dock/panel -> clamps cleanly below visible height
        let compact = OnboardingPracticeSpec.clampedWindowSize(visibleWidth: 1280, visibleHeight: 610)
        XCTAssertEqual(compact.width, 640)
        XCTAssertEqual(compact.height, 562)
        XCTAssertLessThanOrEqual(compact.height, 610 - 48)

        // Very short HiDPI screen (e.g., 580x500 visible) -> never exceeds visible bounds
        let tiny = OnboardingPracticeSpec.clampedWindowSize(visibleWidth: 580, visibleHeight: 500)
        XCTAssertLessThanOrEqual(tiny.width, 580 - 48)
        XCTAssertLessThanOrEqual(tiny.height, 500 - 48)
    }

    func testAutoShowOnLaunchRespectsUpgradeAndBootGuards() {
        XCTAssertTrue(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: false,
                hasPriorInstallPrefs: false,
                isAppBundle: true,
                systemUptimeSeconds: 180,
                suppressedByEnvironment: false,
                explicitLaunchRequested: false
            )
        )
        XCTAssertFalse(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: false,
                hasPriorInstallPrefs: true,
                isAppBundle: true,
                systemUptimeSeconds: 180,
                suppressedByEnvironment: false,
                explicitLaunchRequested: false
            )
        )
        XCTAssertFalse(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: true,
                hasPriorInstallPrefs: false,
                isAppBundle: true,
                systemUptimeSeconds: 180,
                suppressedByEnvironment: false,
                explicitLaunchRequested: false
            )
        )
        XCTAssertFalse(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: false,
                hasPriorInstallPrefs: false,
                isAppBundle: true,
                systemUptimeSeconds: 20,
                suppressedByEnvironment: false,
                explicitLaunchRequested: false
            )
        )
        XCTAssertFalse(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: false,
                hasPriorInstallPrefs: false,
                isAppBundle: false,
                systemUptimeSeconds: 300,
                suppressedByEnvironment: false,
                explicitLaunchRequested: false
            )
        )
        XCTAssertFalse(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: false,
                hasPriorInstallPrefs: false,
                isAppBundle: true,
                systemUptimeSeconds: 300,
                suppressedByEnvironment: true,
                explicitLaunchRequested: false
            )
        )
        XCTAssertTrue(
            OnboardingPracticeSpec.shouldAutoShowOnLaunch(
                onboardingCompleted: true,
                hasPriorInstallPrefs: true,
                isAppBundle: false,
                systemUptimeSeconds: 5,
                suppressedByEnvironment: true,
                explicitLaunchRequested: true
            )
        )
    }
}
