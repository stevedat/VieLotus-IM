# VieLotus Pure Vietnamese Core Specification (v1)

SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial  
Copyright (c) 2026 Trần Phát Đạt (Steve Dat)

This specification defines the formal contract for **Pure Vietnamese Typing (`smartBilingualEnabled == false`)** and **boundary/safety invariants** shared across the Swift 6 engine (`Sources/VieLotusCore`) and the C++20 native engine (`Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp`).

Executable conformance vectors live at `Tests/Fixtures/pure_vietnamese_core_vectors.json` and are enforced by both `VieLotusCoreTests` (`PureVietnameseCoreSpecTests.swift`) and `WindowsEngineLab` (`main.cpp`).

---

## 1. Three-Layer Architectural Contract

1. **Pure Phonetic Kernel (`SB=OFF`, deterministic)**
   - Governed on Swift by `VietnameseSyllableKernel` (`Sources/VieLotusCore/VietnameseSyllableKernel.swift`) and on C++20 by `namespace vielotus_vn_kernel` (`Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp`).
   - Zero dependency on English lexicons, spell checkers, or Smart Bilingual collision lists: every valid Vietnamese keystroke sequence resolves deterministically to precomposed Unicode NFC Vietnamese output.
2. **Smart Bilingual Layer (`SB=ON`, probabilistic)**
   - Sits strictly outside the phonetic kernel and arbitrates English vs. Vietnamese only when enabled.
   - Because Telex modifier keys (`a, e, o, w, d, s, f, r, x, j, z`) lie inside the ASCII alphabet, isolated single tokens without context (`as, or, is, if, of, down, there, cost`) remain mathematically ambiguous. Non-English Vietnamese words (e.g. `nhoá`, `nhoé`, `xoẹ`, `Soà`, `quếu`, `quều`, `quýu`) MUST NOT be hijacked to literal ASCII when `SB=ON` in isolation.
   - Smart Bilingual quality is always reported with all three benchmark metrics (Primary Suite, `ambiguous_both_sides`, `whitelist_safe = never`) plus measurement date.
3. **Host App Adapter Layer**
   - Uses standard OS input APIs (`InputMethodKit`, `UITextDocumentProxy`, Windows TSF, IBus, Fcitx5). Host behaviors (dropped backspaces, ignored replacement ranges, missing surrounding text) sit outside the core engine.

---

## 2. Phonetic & Orthographic Invariants (`SB=OFF`)

### 2.1 Syllable Segmentation & `qu-` / `gi-` Onsets
- Labialized `qu-` followed by another vowel keeps `u` in the onset; `qươ` is forbidden (`quow → quơ`, `quows → quớ`, including transposed `quswo / quwso / quwos → quớ` without ever flashing `qươ` or `qướ`).
- Palatal `gi-` followed by another vowel (`gia`, `gió`, `giếng`) keeps `i` in the onset; standalone `gi` / `gì` treats `i` as the nucleus.

### 2.2 Tone Placement & Orthography Modes
- **Single-vowel nucleus:** tone sits on that vowel.
- **Open `oa`, `oe`, `uy` without coda:**
  - `modern = true` (default): second vowel (`hoà`, `khoẻ`, `tuý`).
  - `modern = false` (`classic-ortho`): first vowel (`hòa`, `khỏe`, `túy`).
- **Diphthongs with modified second vowel (`uê`, `iê`, `yê`, `uô`, `ươ`, `ưo`, `uơ`, `oă`, `uâ`):** tone ALWAYS sits on the second vowel in BOTH `modern = true` and `modern = false` (`huế`, `thuế`, `tuệ`).
- **Double-`o` monophthongs (`boong`, `choong`, `cooc`, `goong`, `mooc`, `phooc`, `sooc`, `toong`):** in VNI, tone sits on the second `o` (`boóng`, `coóc`).
- **Triphthongs & coda diphthongs:** with coda, tone sits on the last nucleus vowel (`nguyễn`, `tiến`, `biếng`); with falling offglide (`u`, `i`, `y`) and no coda, tone sits on the penultimate nucleus vowel (`người`, `khuỷu`).

### 2.3 Horn Normalization (`ươ` vs. Open `uơ`) & `oao` / `oeo`
- Codaless, glideless open syllables formed via `uo + w` (Telex) or `uo + 7` (VNI) render `uơ` (`uở`, `huơ`, `khuơ`, `thuở`, `quơ`).
- When `w`/`7` was explicitly typed on `u` before `o` (`uwfo → ườ`, `thuwowngr → thưởng`), explicit compound `ươ` is preserved (`hasExplicitUHornBeforeO`).
- VNI double-`7` on `ươ` (`bu7o7c1 → bước`, `bu7o7i3 → bưởi`) absorbs the constructive second `7` onto `o`.
- VNI `uu + 7` (`buu7 → bưu`, `cuu71 → cứu`) and `ươu + 7` (`buou7 → bươu`, `ruou57 → rượu`) apply horn symmetrically with Telex.
- Triphthongs `oao` and `oeo` are valid base nuclei (`khoao`, `khoào`, `khoeo`, `khoèo`, `ngoao`, `ngoẹo`) and MUST NOT collapse via non-adjacent circumflex into `ôa`/`ôe`.

### 2.4 Free-Order Modifiers & Mutual-Exclusion Reshapes
- **Deferred offglide circumflex (`au+a → âu`, `ay+a → ây`, `eu+e → êu`, `oi+o → ôi`):** valid in SenFlex (`aua → âu`, `caya → cây`, `toio → tôi`, `neues → nếu`, `bieues → biếu`, `khuaya → khuây`, `yeue → yêu`, `vayaj → vậy`). Does NOT apply to `oa+o` or `oe+o`.
- **Late circumflex after inline tone (`biesen → biến`, `bieseng → biếng`, `buofong → buồng`, `chuyesen → chuyến`, `chuaran → chuẩn`, `huese → huế`, `dueje → duệ`):** supported in SenFlex without misplacing the tone mark.
- **Mutual-exclusion reshapes:** `ươ ↔ uô` (Telex `trường+o → truồng`, VNI `truo7ng26 → truồng`), `ơ ↔ ô`, `ă ↔ â`, plus offglide reshapes (`cawya → cây`, `dawua → dâu`, `towio → tôi`, `ddowifo → đồi`).
- **Palatal coda wait for plain `e`:** extending `đen`/`đec` with `h` defers overflow locking so `ddenhe → đênh` and `ddeches → đếch`.
- **Deferred initial `đ` (`SB=OFF`):** open and closed stems allow deferred terminal `d` (`dad → đa`, `daid → đai`, `diemde → điêm`) when `smartBilingualEnabled == false`.

### 2.5 Stop-Coda Tone Validation & Escape / Saturation
- Checked codas (`-c`, `-ch`, `-p`, `-t`) permit only level (`0`), acute (`1`/`s`), or dot (`5`/`j`) tones.
- Typing a disallowed stop-coda tone followed immediately by `s`/`j` (Telex) or `1`/`5` (VNI) recovers cleanly (`acfs → ác`, `awcfs → ắc`, `achfs → ách`, `apfs → áp`, `ac21 → ác`, `a8c21 → ắc`, `ap21 → áp`) and MUST NEVER flash `àc`.
- Invalid or disjoint trailing codas (`acf + x`, `acf + as`, `acf + xs`) reject subsequent tone keys literally (`acfx`, `acfas`, `acfxs`).
- Classic contiguous double/triple escapes (`aaa`, `eee`, `ooo`, `ddd`, `ww`, `aww`, `oww`, `uww`, VNI `66..99`, `11..55`), Policy 3B+ saturation (`trưởngw`, `đượcu`, `khiême`, VNI `truo7ng266 → truòng6`), and `z`/`0` tone-only clearing remain intact.
- VNI consonant-only `đ` abbreviations stroke `d`/`D` at index `0` or index `1` of a non-doubled stem (`sd9t → sđt`, `SD9T → SĐT`, `bd9s → bđs`, double-`9` escape `sd99 → sd9`), while acronyms with `d` at index `≥ 2` (`ssd9`, `hdd9`) and vowelled words with trailing `d` (`ipad9`) remain literal.

### 2.6 Boundary, Reset, UTF-16 & Unicode NFC Guarantees
- All intermediate and committed outputs MUST be valid **Unicode NFC**.
- Every replacement's UTF-16 backspace count MUST satisfy `0 ≤ backspaces ≤ currentBuffer.utf16.count` and MUST NEVER split UTF-16 surrogate pairs (e.g. `🇻🇳`, `😀`).
- `vielotus_reset_session` clears all active word and committed-edit history (`clearHistory()`), guaranteeing a subsequent session never re-opens a previous field's word.
- In `SB=OFF`, `_` acts as a word delimiter (`file_tieengs_vieetj → file_tiếng_việt`). In `SB=ON`, `_` stays a technical delimiter for `snake_case` code protection.

---

## 3. Documented Cross-Engine Divergences & Deferred Scope (v2.1.x)

1. **Default Backspace Style (by design):**
   - Swift `VieLotusCore` defaults to **Apple Semantic Backspace** (`vieetj< → viêt`, `trường< → trương`), configurable via `BackspaceStyle.gboardCharacter`.
   - C++20 `WindowsNativeEngine` uses **Character Backspace** (`vieetj< → việ`, `trường< → trườn`).
   - Differential-fuzzer `boundary_telex` cases containing `<` after emoji prefixes (`"🇻🇳 " + "dduowcj<s"`, `"😀" + "vieetj<"`, `"a😀b" + "truowngf<<"`) differ solely for this reason (0 UTF-16 offset or NFC divergence).
2. **Post-coda duplicate modifier on untoned closed circumflex (`khieeme`):**
   - Swift SenFlex applies Policy 3B+ saturation (`khieeme → khiême`).
   - C++20 cancels the untoned circumflex on duplicate (`khieeme → khiem`) to match Windows/Linux escape expectations.
3. **Out-of-scope for v2.1.x (tracked roadmap):**
   - Telex triple-`o` convention (`booong` vs `boong`) in pure Telex.
   - Consolidating the three FSM loops (`VietnameseEngine`, `InputGrammarParser`, `WindowsNativeEngine`) into one `PureSyllableReducer`.
   - Phonotactic vs. dictionary parity for out-of-dictionary proper nouns and ethnic toponyms.
   - Mid-word caret insertion (`editAt`) in C++20 and non-US dead-key keyboard layouts.
