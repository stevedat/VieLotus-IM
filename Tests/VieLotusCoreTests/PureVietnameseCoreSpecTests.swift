// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)

import Foundation
import XCTest
@testable import VieLotusCore

/// Executes the shared cross-engine conformance vectors in `Tests/Fixtures/pure_vietnamese_core_vectors.json`
/// through `InputSessionManager`, verifying final output, forbidden intermediate flashes, Unicode NFC,
/// UTF-16 surrogate-safe backspace bounds, and cross-session reset isolation.
final class PureVietnameseCoreSpecTests: XCTestCase {

    private struct VectorSuite: Decodable {
        let version: Int
        let vectors: [VectorCase]
    }

    private struct VectorCase: Decodable {
        let id: String
        let mode: String
        let modern: Bool
        let sb: Bool
        let seq: String
        let prefix: String?
        let expected: String?
        let expectedSwift: String?
        let expectedCpp: String?
        let forbidSteps: [String]?
    }

    private func popUTF16Units(_ buffer: inout String, count: Int) -> Bool {
        let units = Array(buffer.utf16)
        guard count >= 0, count <= units.count else { return false }
        let kept = Array(units.prefix(units.count - count))
        // Reject splits that leave an unpaired leading surrogate behind.
        if let last = kept.last, UTF16.isLeadSurrogate(last) {
            return false
        }
        buffer = String(decoding: kept, as: UTF16.self)
        return true
    }

    func testSharedPureVietnameseCoreJSONVectors() throws {
        let fixtureURL = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent()
            .deletingLastPathComponent()
            .appendingPathComponent("Fixtures/pure_vietnamese_core_vectors.json")
        let data = try Data(contentsOf: fixtureURL)
        let suite = try JSONDecoder().decode(VectorSuite.self, from: data)
        XCTAssertEqual(suite.version, 1)
        XCTAssertGreaterThanOrEqual(suite.vectors.count, 80)

        for vec in suite.vectors {
            guard let expected = vec.expectedSwift ?? vec.expected else {
                XCTFail("Vector '\(vec.id)' missing expected output")
                continue
            }

            let session = InputSessionManager()
            session.setInputMethod(vec.mode == "vni" ? .vni : .telex)
            session.setGrammarProfile(.senFlex)
            session.setSmartBilingualEnabled(vec.sb)
            session.setModernOrthography(vec.modern)

            let prefix = vec.prefix ?? ""
            var buf = prefix
            var segmentSteps: [String] = []

            for ch in vec.seq {
                if ch == "|" {
                    session.reset()
                    session.clearHistory()
                    buf = prefix
                    segmentSteps.removeAll(keepingCapacity: true)
                    continue
                }
                if ch == "<" {
                    let action = session.handleBackspace()
                    switch action {
                    case .replace(let bs, let txt):
                        XCTAssertTrue(popUTF16Units(&buf, count: bs), "[\(vec.id)] invalid UTF-16 backspace \(bs) on '\(buf)'")
                        buf.append(txt)
                    case .reset, .passThrough:
                        if !buf.isEmpty { buf.removeLast() }
                    case .consumed, .commit:
                        break
                    }
                } else if session.isWordBoundary(ch) {
                    if session.isComposing {
                        let action = session.commitWord(smartBilingualEnabled: vec.sb, boundaryChar: ch)
                        switch action {
                        case .commit(let bs, let txt, _), .replace(let bs, let txt):
                            XCTAssertTrue(popUTF16Units(&buf, count: bs), "[\(vec.id)] invalid UTF-16 commit bs \(bs) on '\(buf)'")
                            buf.append(txt)
                            buf.append(ch)
                        case .passThrough, .consumed, .reset:
                            buf.append(ch)
                        }
                    } else {
                        buf.append(ch)
                    }
                } else {
                    let action = session.handleCharacter(ch)
                    switch action {
                    case .replace(let bs, let txt):
                        XCTAssertTrue(popUTF16Units(&buf, count: bs), "[\(vec.id)] invalid UTF-16 replace bs \(bs) on '\(buf)'")
                        buf.append(txt)
                    case .passThrough:
                        buf.append(ch)
                    case .consumed, .commit, .reset:
                        break
                    }
                }
                XCTAssertEqual(buf, buf.precomposedStringWithCanonicalMapping, "[\(vec.id)] non-NFC step '\(buf)'")
                segmentSteps.append(buf)
            }

            if session.isComposing {
                let action = session.commitWord(smartBilingualEnabled: vec.sb, boundaryChar: nil)
                switch action {
                case .commit(let bs, let txt, _), .replace(let bs, let txt):
                    XCTAssertTrue(popUTF16Units(&buf, count: bs), "[\(vec.id)] invalid UTF-16 final commit bs \(bs) on '\(buf)'")
                    buf.append(txt)
                default:
                    break
                }
                segmentSteps.append(buf)
            }

            XCTAssertEqual(buf, buf.precomposedStringWithCanonicalMapping, "[\(vec.id)] non-NFC final '\(buf)'")
            XCTAssertEqual(buf, expected, "[\(vec.id)] seq='\(vec.seq)' mismatch: got '\(buf)', expected '\(expected)'")

            if let forbiddenList = vec.forbidSteps {
                for forbidden in forbiddenList {
                    XCTAssertFalse(
                        segmentSteps.contains(forbidden),
                        "[\(vec.id)] hit forbidden step '\(forbidden)' in \(segmentSteps)"
                    )
                }
            }
        }
    }
}
