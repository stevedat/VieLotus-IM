<p align="center">
  <img src="docs/assets/mark-color.svg" alt="SenBoard" width="64" height="64" />
</p>

<h1 align="center">SenBoard (VieLotusIM)</h1>

<p align="center">
  <strong>Native Vietnamese &amp; multilingual input method for macOS, Windows, and Linux</strong><br />
  Smart Bilingual (EN/VI without manual switching) · Zero macOS Accessibility permissions · 100% offline
</p>

<p align="center">
  <strong>English</strong> · <a href="README.vi.md">Tiếng Việt</a>
</p>

<p align="center">
  <a href="https://stevedat.github.io/VieLotus-IM/try/"><strong>Try Online in 5s (WASM)</strong></a> ·
  <a href="https://github.com/stevedat/VieLotus-IM/releases/latest"><strong>Download v2.1.8</strong></a> ·
  <a href="https://github.com/stevedat/VieLotus-IM/issues/new?template=wrong_word.yml"><strong>Report a Wrong Word</strong></a> ·
  <a href="https://github.com/stevedat/VieLotus-IM/discussions"><strong>Discussions</strong></a> ·
  <a href="https://senboard.app"><strong>senboard.app</strong></a>
</p>

<p align="center">
  <img src="docs/assets/showcase/mac-ghostty.png" alt="SenBoard typing mixed Vietnamese and English code in Ghostty terminal on macOS using Pure InputMethodKit" width="820" />
</p>

**SenBoard** (formerly Sen Việt, powered by the **VieLotus Engine**) is a native Vietnamese and multilingual input method (**v2.1.8**). This repository contains the Swift engine and macOS `InputMethodKit` app, plus the C++20 Windows and Linux engines, adapters, and freestanding `wasm32` SDK. iOS and Android apps are distributed separately; their application source is not in this repository.

## Why SenBoard?

- **Pure Vietnamese by default + 1-click Smart Bilingual:** Starts in predictable pure Telex/VNI for traditional Vietnamese typing; enable **Smart Bilingual** anytime from the Menu Bar / System Tray or Settings to type mixed Vietnamese, English, code identifiers, and CLI commands seamlessly (`same as` vs `chi á`, `git commit -m "fix: không nuốt chữ"`, `download` vs `đồng`), verified against an open 9,091-case regression suite with symmetric no-context collision checks.
- **Pure native OS protocols — zero Accessibility / keylogger permissions:** Uses official Apple `InputMethodKit` on macOS (zero `CGEventTap`, zero Accessibility prompts — safe on managed work laptops), official Windows `TSF` (x64 & ARM64X, Microsoft Store signed), and native Linux `IBus` & `Fcitx5` (Wayland & X11).
- **Terminal, IDE & browser reliable:** Direct UTF-16 replacement on macOS and closed-loop delivery verification on Linux keep Ghostty, Kitty, Alacritty, VS Code, Cursor, Chrome, and Spotlight free from dropped keys or cursor jumps.
- **100% offline & verifiable:** Zero keystroke telemetry, dual-licensed (`GPL-3.0-only` or Commercial), SHA-256 verified installers, and an instant in-browser [WebAssembly playground (`/try/`)](https://stevedat.github.io/VieLotus-IM/try/).

## Download & install

| Platform | Install / Download | Source in this repository |
| --- | --- | --- |
| **macOS** (13+, Apple Silicon & Intel) | `brew install --cask stevedat/tap/vielotusim` · [VieLotusIM.pkg (Latest release)](https://github.com/stevedat/VieLotus-IM/releases/latest) | Swift engine & `InputMethodKit` shell |
| **Windows** (10 / 11, x64 & ARM64X) | [Microsoft Store](https://apps.microsoft.com/detail/9PF5K64GXXSH) · [Offline Setup `.exe`](https://github.com/stevedat/VieLotus-IM/releases/latest) | C++20 engine & `TSF` shell |
| **Linux** (Debian, Ubuntu, Fedora, Arch) | [Install guide](docs/INSTALL_LINUX.md) · [All-in-One `.deb`](https://github.com/stevedat/VieLotus-IM/releases/latest) | C++20 engine, `IBus`/`Fcitx5` adapters & packaging |
| **Web (WASM)** | [Try online — no install needed](https://stevedat.github.io/VieLotus-IM/try/) | Freestanding C++20 `wasm32` SDK ([`CrossPlatform/wasm-sdk`](CrossPlatform/wasm-sdk/)) |
| **iOS / iPadOS** | [App Store](https://apps.apple.com/us/app/sen-vi%E1%BB%87t/id6821782799) | Distributed separately (source not in this repo) |
| **Android** | [Google Play](https://play.google.com/store/apps/details?id=org.vielotus.hardwarekeyboard) | Distributed separately (source not in this repo) |

## Found a mistyped word or app issue?

Real-world typing reports directly improve the engine — confirmed edge cases are added to the public regression suite:

- **[Report a wrong word / English–Vietnamese collision](https://github.com/stevedat/VieLotus-IM/issues/new?template=wrong_word.yml)** *(takes 15 seconds — or test & report in 1 click on [`/try/`](https://stevedat.github.io/VieLotus-IM/try/))*
- **[Report an app compatibility or cursor bug](https://github.com/stevedat/VieLotus-IM/issues/new?template=app_bug.yml)** *(Chrome, VS Code, Ghostty, Zalo, Word, Wayland...)*
- **[Request a feature](https://github.com/stevedat/VieLotus-IM/issues/new?template=feature_request.yml)** · **[Join GitHub Discussions](https://github.com/stevedat/VieLotus-IM/discussions)** · **[Private feedback (no GitHub account needed)](https://senboard.app/feedback)**

## Benchmark snapshot

Measured on 2026-12-26 from the `v2.1.8` source snapshot published with this README using `swift run VieLotusCLI --benchmark --json` (and the C++20 `VieLotusWinEngineLab` suite):

| Metric | Swift CLI | C++20 Desktop Engine |
| --- | ---: | ---: |
| Primary suite | 9,091 / 9,091 (100.00%) | 9,091 / 9,091 (100.00%) |
| Symmetric no-context collisions (`ambiguous_both_sides`) | 362 / 369 (98.10%) | 369 / 369 (100.00%) |
| Unique Vietnamese paths (`whitelist_safe = never`) | 179 / 179 (100.00%) | 179 / 179 (100.00%) |

These are regression-suite results, not a claim of error-free typing in every application or device. See [`docs/BENCHMARK_REPORT.md`](docs/BENCHMARK_REPORT.md) for the test conditions.

## Open-source distribution milestones

| Ecosystem | Current status | Channel & tracking |
| :--- | :--- | :--- |
| **Debian** | In `testing` (`forky`, `2.0.8-1`) & `unstable` (`sid`, `2.0.13-1`); `2.1.5+dfsg-1` on Mentors | [Debian Tracker](https://tracker.debian.org/pkg/vielotus) · [Mentors](https://mentors.debian.net/package/vielotus/) · [ITP #1152533](https://bugs.debian.org/1152533) |
| **Ubuntu** | In `tenacious` (26.10) archive (`2.0.13-1` Release) + LTS PPA | [Ubuntu Archive](https://launchpad.net/ubuntu/+source/vielotus) · [PPA](https://launchpad.net/~stevedat/+archive/ubuntu/vielotus) · [`language-selector` LP #2172577](https://bugs.launchpad.net/ubuntu/+source/language-selector/+bug/2172577) |
| **Fedora** | Official package review submitted (`NEW`); Copr active (`F43–F45` & `Rawhide`, `x86_64`/`aarch64`) | [Bugzilla #2595314](https://bugzilla.redhat.com/show_bug.cgi?id=2595314) · [Copr `stevedat/vielotus`](https://copr.fedorainfracloud.org/coprs/stevedat/vielotus/) |
| **Arch Linux** | Source `PKGBUILD` verified in CI (`makepkg` + KDE/GNOME Wayland checks) | [`CrossPlatform/packaging/arch`](CrossPlatform/packaging/arch/) |
| **macOS (Homebrew)** | Notarized Developer ID cask (`v2.1.8`) | [`stevedat/homebrew-tap`](https://github.com/stevedat/homebrew-tap) (`brew install --cask stevedat/tap/vielotusim`) |

## Upstream contributions

Patches, unit tests, and packaging contributions submitted to peer open-source projects (full ledger in [`docs/ECOSYSTEM_CONTRIBUTIONS.md`](docs/ECOSYSTEM_CONTRIBUTIONS.md)):

| Project & Maintainer | PRs & Live Status | Contributed Fix / Scope |
| :--- | :--- | :--- |
| **[VietTelex](https://github.com/ptrinh/viettelex)** · Phil Trịnh ([@ptrinh](https://github.com/ptrinh)) | [![#133](https://img.shields.io/github/pulls/detail/state/ptrinh/viettelex/133?label=%23133)](https://github.com/ptrinh/viettelex/pull/133) [![#164](https://img.shields.io/github/pulls/detail/state/ptrinh/viettelex/164?label=%23164)](https://github.com/ptrinh/viettelex/pull/164) | Post-toned `V-C-V` syllable splitting (`dduowcj+u`); preserve literal `aa`/`ee` elongation after `ư`/`ơ` (`uwfaaa` → `ừaaa`, `owfaaa` → `ờaaa`). |
| **[UVie](https://github.com/uvie-project/uvie-rs)** · UVie Project ([@uvie-project](https://github.com/uvie-project)) | [![uvie-rs #20](https://img.shields.io/github/pulls/detail/state/uvie-project/uvie-rs/20?label=uvie-rs%20%2320)](https://github.com/uvie-project/uvie-rs/pull/20) [![uvie-mac #25](https://img.shields.io/github/pulls/detail/state/uvie-project/uvie-mac/25?label=uvie-mac%20%2325)](https://github.com/uvie-project/uvie-mac/pull/25) | Rust FSM post-toned closed-syllable continuation (`dduowcj+u`) and macOS `IMKInputController` multi-syllable buffer sync. |
| **[Ngó Sen](https://github.com/ngosen/ngosen)** · Nguyễn Phi ([@nguyenphivn](https://github.com/nguyenphivn)) | [![#764](https://img.shields.io/github/pulls/detail/state/ngosen/ngosen/764?label=%23764)](https://github.com/ngosen/ngosen/pull/764) [![#768](https://img.shields.io/github/pulls/detail/state/ngosen/ngosen/768?label=%23768)](https://github.com/ngosen/ngosen/pull/768) | Show non-dictionary prefixes immediately in preedit (`rose`, keeping `khuỷu`); keep stretched words on `Space` (`uwfaaa` → `ừaaa `, `owfaaa` → `ờaaa `). |
| **[fcitx5-lotus](https://github.com/LotusInputMethod/fcitx5-lotus)** · Nguyễn Hoàng Kỳ ([@nhktmdzhg](https://github.com/nhktmdzhg)) | [![#697](https://img.shields.io/github/pulls/detail/state/LotusInputMethod/fcitx5-lotus/697?label=%23697)](https://github.com/LotusInputMethod/fcitx5-lotus/pull/697) [![#698](https://img.shields.io/github/pulls/detail/state/LotusInputMethod/fcitx5-lotus/698?label=%23698)](https://github.com/LotusInputMethod/fcitx5-lotus/pull/698) | Restore non-Vietnamese words before digits in Macro mode (`test123`, keeping `k8s`); preserve `a`/`e` elongation after `ư`/`ơ` (`uwfaaa` → `ừaaa`, keeping `owe`/`twee`). |
| **[XKey](https://github.com/xmannv/xkey)** · [@xmannv](https://github.com/xmannv) | [![#338](https://img.shields.io/github/pulls/detail/state/xmannv/xkey/338?label=%23338)](https://github.com/xmannv/xkey/pull/338) | Keep completed horn/breve syllables intact on trailing `w` and Backspace (`dduowcjw` → `đượcw`, `⌫` → `được`). |
| **[Vikey](https://github.com/tonyminibot/Vikey)** · [@tonyminibot](https://github.com/tonyminibot) | [![#126](https://img.shields.io/github/pulls/detail/state/tonyminibot/Vikey/126?label=%23126)](https://github.com/tonyminibot/Vikey/pull/126) | Preserve completed horn/breve syllables on trailing `w` and retain both `w` keys on English restore (`awkward`). |
| **OS packaging, reports & open spec** | [Ubuntu LP #2172577](https://bugs.launchpad.net/ubuntu/+source/language-selector/+bug/2172577) · [`typing-modes.yml`](Resources/typing-modes.yml) | `.debdiff` registering `im:vi` in Ubuntu `language-selector`; macOS `Bundle ID` compatibility rules and technical reports ([`phuongtai/ViKey#1`](https://github.com/phuongtai/ViKey/issues/1), [`tr-nam/rustype#1`](https://github.com/tr-nam/rustype/issues/1)). |

## What's new in v2.1.8

- **Windows AppContainer / UWP Telex ↔ VNI persistence:** Added on-demand COM `LocalServer32` broker commands (`SetInputMethodTelex` / `SetInputMethodVni`, DISPID `13`/`14`) with synchronous STA Registry writes so switching Telex ↔ VNI from the Taskbar menu inside sandboxed UWP/Low-IL apps persists cleanly across reboots with zero background daemon.
- **Windows Competing-IME Conflict Protection & Taskbar UX:** Added a 4-layer conflict mechanism (`Warn` default, `Auto-Yield`, `Ignore`) in Settings → Advanced for hook-based IMEs (UniKey, EVKey, OpenKey, GoTiengViet, etc.), including renamed portable copies, Startup `Run`/`.lnk` checks, explicit UAC safe-close (`--close-conflicts-elevated`), and AppContainer/Low-IL safety guards; left-clicking `[VI]`/`[EN]` on the Windows Taskbar now opens the SenBoard menu directly (matching macOS); fixed UTF-8 BOM publisher encoding and added post-install `--check-conflicts` (`skipifsilent`) in `VieLotus-Setup.iss`.
- **Cross-Platform Typing & Peer-Audit Fixes:** Added post-Space stray-key re-arming (`thaay + Space + s + BS + BS + s → thấy`, VNI `thay6 + Space + 1 + BS + BS + 1 → thấy`), incomplete-Vietnamese vs restored-English suffix handling (`down + Space + BS + s → downs`, `nguoif + Space + BS + w → người`), neutral loanword context parity (`check email conf → check email còn`, `gui email bans → gui email bán`), and transposed stroke-d parity (`duodcwj → được`) across Swift 6 and C++20.
- **Unified Quick Menu & Endurance Hardening:** Placed the 1-click `Smart Bilingual` toggle immediately below `Next Language` (above `Telex`/`VNI`, Vietnamese-only) across macOS, Windows, and Linux IBus/Fcitx5; hardened macOS `loginwindow` SecureInput masking & `com.officecommun.search` detection, Linux `vl_sur_cache_clear`, and Windows `K32GetProcessMemoryInfo` real Working Set RSS tracking.

## Build and verify

Requirements: macOS 13 or later and the Swift 6 toolchain.

```sh
swift test
swift run VieLotusCLI --benchmark
swift build --product VieLotusIM
./scripts/build_imk.sh
```

The Swift package uses Swift 5 language mode for source compatibility. The engine source and its tests are included; SwiftPM does not download a proprietary engine binary.

Linux and Windows build instructions are in [`CrossPlatform`](CrossPlatform/). Debian packaging files are in [`CrossPlatform/packaging/debian`](CrossPlatform/packaging/debian/).

## Test status

CI verifies all 6 desktop targets on every push: macOS Swift tests/benchmark + IMK build, Windows MSVC 9,091-case & TSF lifecycle suite + x64/ARM64X installers, Ubuntu 24.04 IBus/Fcitx5 GTK3/Qt5 widgets, Debian Unstable (`dpkg-buildpackage`, `lintian`, `autopkgtest`), Arch Linux (`makepkg` + KDE/GNOME Wayland), and WebAssembly `wasm32` 9,091-case gate. See [platform test status](docs/TEST_STATUS.md) and the [macOS field-test checklist](docs/FIELD_TEST_CHECKLIST.md).

## Privacy

All typing is processed 100% locally offline with zero keystroke telemetry. The optional on-demand macOS and Windows updaters check `senboard.app` (falling back to GitHub Releases) and verify SHA-256 checksums only when invoked; the optional feedback form opens `senboard.app/feedback`. See [`PRIVACY.md`](PRIVACY.md).

## License

Project-owned source in this repository is **dual-licensed** under:

- **[GNU General Public License v3.0 (`GPL-3.0-only`)](LICENSE)** — anyone may use, modify, and redistribute the software for any purpose under the terms of `GPL-3.0-only`; **or**
- **[VieLotus Commercial / Custom Platform License](LICENSE-COMMERCIAL.md)** (`LicenseRef-VieLotus-Commercial`) — an optional alternative for those who prefer not to accept `GPL-3.0-only` obligations (for example, proprietary redistribution without releasing corresponding source, store terms incompatible with GPLv3, OEMs, or OS-vendor agreements).

Third-party materials retain their original notices and licenses listed in [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md) and the Debian copyright file. Official brand names and logos are governed by [`TRADEMARKS.md`](TRADEMARKS.md); external Pull Requests require acceptance of [`CLA.md`](CLA.md) (see [`CONTRIBUTING.md`](CONTRIBUTING.md)). The separately distributed iOS and Android applications are outside this repository and are not covered by `GPL-3.0-only`.

## Links

- [Architecture](docs/ARCHITECTURE.md)
- [Changelog](docs/CHANGELOG.md)
- [Upstream contributions](docs/ECOSYSTEM_CONTRIBUTIONS.md)
- [Privacy policy](PRIVACY.md)
- [Release history](https://github.com/stevedat/VieLotus-IM/releases)
- [Issues](https://github.com/stevedat/VieLotus-IM/issues) · [Discussions](https://github.com/stevedat/VieLotus-IM/discussions)
