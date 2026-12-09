// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
import Foundation

public protocol SpellCheckerProvider {
    /// Checks if a given string is a valid English dictionary word
    func isWordInEnglishDictionary(_ word: String) -> Bool
}
