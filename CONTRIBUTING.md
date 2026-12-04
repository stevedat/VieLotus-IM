# Contributing to VieLotusIM / SenBoard

Thank you for helping improve **VieLotusIM** (powering **SenBoard** / **Sen Việt**)!

---

## 1. Issues, Bug Reports & Linguistic Edge Cases (No CLA Required)

Anyone can open an issue without signing a CLA to report:

- Typing edge cases (Telex / VNI syllable collisions, English–Vietnamese Smart Bilingual mismatches, or multi-language auto-accent issues);
- Application or OS compatibility bugs on macOS (`InputMethodKit`), Windows (`Win32 TSF`), or Linux (`IBus` / `Fcitx5` across X11 & Wayland);
- Packaging bugs on Debian, Ubuntu, Fedora, Arch, or openSUSE.

Please include your OS/distro version, display protocol (Wayland/X11 if on Linux), target app, exact keystroke sequence, expected output, and actual output.

---

## 2. Pull Requests & Contributor License Agreement (CLA Required)

Starting with **v2.1.0**, VieLotusIM is **dual-licensed** under [`GPL-3.0-only`](LICENSE) and [`LicenseRef-VieLotus-Commercial`](LICENSE-COMMERCIAL.md).

To keep the Project's intellectual property clean and support both open-source desktop releases and commercial/OS-vendor licensing:

1. **CLA Confirmation:** Every Pull Request containing code, tests, wordlists, or documentation must explicitly confirm acceptance of [`CLA.md`](CLA.md) by adding this line to the PR description:
   > `I have read and agree to the VieLotusIM Contributor License Agreement (CLA.md), and I certify that I have the right to submit this contribution under its terms.`
2. **Clean-Room Rule:** Do **not** copy source code from third-party GPL-only or proprietary IME projects into your Pull Request. Independent clean-room implementations and regression test cases are welcome.
3. **SPDX Header:** New project source files should include:
   ```text
   SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
   ```

---

## 3. Verification Before Opening a Pull Request

- **macOS / Swift Core:**
  ```sh
  swift test
  swift run VieLotusCLI --benchmark
  swift build --product VieLotusIM
  ```
- **Linux (`ibus-vielotus` & `fcitx5-vielotus`):**
  - Both engines must remain 100% Zero-Underline Direct-Commit (`nm -D -u` must report zero `preedit` / `InputPanel` symbols).
  - Verify `ibus-engine-vielotus --self-test` and `bash -n` on modified packaging scripts.
- **Trademarks:** Do not introduce unauthorized third-party brand marks; see [`TRADEMARKS.md`](TRADEMARKS.md).
