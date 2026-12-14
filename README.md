# SenBoard (VieLotusIM)

<p align="center"><strong>English</strong> · <a href="README.vi.md">Tiếng Việt</a></p>

**SenBoard** (formerly Sen Việt, powered by the **VieLotus Engine**) — native Vietnamese & multilingual input method for macOS, Windows, and Linux (**v2.1.4** · [senboard.app](https://senboard.app)).

This repository contains the Swift engine and macOS InputMethodKit shell, plus the C++20 Windows and Linux engines, adapters, and freestanding `wasm32` SDK. iOS and Android apps are distributed separately; their application source is not in this repository.

## What's new in v2.1.4

- **Unified Grouped Native Inspector UI (macOS, Windows & Linux):** Redesigned all three desktop Settings windows around one calm Lotus Emerald aesthetic with hairline-divided panels, fixed Linux GTK3 window sizing (`686×566`), and streamlined status menus & toolbars.
- **Open-syllable deferred `d → đ` (`d...d`) parity across Swift & C++20:** Full parity when Smart Bilingual is off (`dud → đu`, `dod → đo`, `did → đi`, `ded → đe`, `dusd → đú`, `dudd → dud`), while keeping English words (`deed`, `dood`, `didnt`, `disdain`) untouched and supporting unambiguous toned/shaped Vietnamese stems (`dasd → đá`, `dieeufd → điều`) when Smart Bilingual is on.
- **Long-uptime sleep/wake endurance & UniKey/EVKey `.txt` macro sync:** Bounded macOS caches & `NSWorkspace` wake flush, Linux `CLOCK_BOOTTIME` suspend guard windows, Windows TSF fullscreen game guard, and `.txt` macro import/export across all three OSes ([`docs/QA_ENDURANCE_REPORT.md`](docs/QA_ENDURANCE_REPORT.md)).
- **Full desktop parity:** 8 offline typing languages (`VI / EN / ES / PT / FR / DE / ID / IT`), 15 UI languages (with Arabic RTL on Windows), Advanced Vietnamese orthography & Extended Telex `w`, and JIS/Korean/Chinese/European hardware keyboard layout preservation.

## Platforms

| Platform | Source in this repository | Downloads |
| --- | --- | --- |
| macOS | Swift engine and InputMethodKit shell | [Latest release](https://github.com/stevedat/VieLotus-IM/releases/latest) · `brew install --cask stevedat/tap/vielotusim` |
| Windows | C++20 engine and TSF shell | [Latest release](https://github.com/stevedat/VieLotus-IM/releases/latest) · [Microsoft Store](https://apps.microsoft.com/detail/9PF5K64GXXSH) |
| Linux | C++20 engine, IBus/Fcitx5 adapters, Debian packaging | [Install on Linux](docs/INSTALL_LINUX.md) · [Latest release](https://github.com/stevedat/VieLotus-IM/releases/latest) |
| Web (WASM) | Freestanding C++20 `wasm32` SDK ([`CrossPlatform/wasm-sdk`](CrossPlatform/wasm-sdk/)) | [Try online](https://stevedat.github.io/VieLotus-IM/try/) |
| iOS/iPadOS | App source is not included | [App Store](https://apps.apple.com/us/app/sen-vi%E1%BB%87t/id6821782799) |
| Android | App source is not included | [Google Play](https://play.google.com/store/apps/details?id=org.vielotus.hardwarekeyboard) |

## Open-source distribution milestones

| Ecosystem | Current status | Channel & tracking |
| :--- | :--- | :--- |
| **Debian** | In `testing` (`forky`, `2.0.8-1`) & `unstable` (`sid`, `2.0.13-1`); `2.1.4-1` staged | [Debian Tracker](https://tracker.debian.org/pkg/vielotus) · [ITP #1152533](https://bugs.debian.org/1152533) |
| **Ubuntu** | In `tenacious` (26.10) archive (`2.0.8-1` Release, `2.0.13-1` Proposed) + LTS PPA | [Ubuntu Archive](https://launchpad.net/ubuntu/+source/vielotus) · [PPA](https://launchpad.net/~stevedat/+archive/ubuntu/vielotus) · [`language-selector` LP #2172577](https://bugs.launchpad.net/ubuntu/+source/language-selector/+bug/2172577) |
| **Fedora** | Official package review submitted (`NEW`); Copr active (`F43–F45` & `Rawhide`, `x86_64`/`aarch64`) | [Bugzilla #2595314](https://bugzilla.redhat.com/show_bug.cgi?id=2595314) · [Copr `stevedat/vielotus`](https://copr.fedorainfracloud.org/coprs/stevedat/vielotus/) |
| **Arch Linux** | Source `PKGBUILD` verified in CI (`makepkg` + KDE/GNOME Wayland checks) | [`CrossPlatform/packaging/arch`](CrossPlatform/packaging/arch/) |
| **macOS (Homebrew)** | Notarized Developer ID cask live (`v2.1.4`) | [`stevedat/homebrew-tap`](https://github.com/stevedat/homebrew-tap) (`brew install --cask stevedat/tap/vielotusim`) |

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

## Benchmark snapshot

Measured on 2026-12-14 from the `v2.1.4` source snapshot published with this README using `swift run VieLotusCLI --benchmark --json` (and the C++20 `VieLotusWinEngineLab` suite):

| Metric | Swift CLI | C++20 Desktop Engine |
| --- | ---: | ---: |
| Primary suite | 9,091 / 9,091 (100.00%) | 9,091 / 9,091 (100.00%) |
| Symmetric no-context collisions (`ambiguous_both_sides`) | 362 / 369 (98.10%) | 369 / 369 (100.00%) |
| Unique Vietnamese paths (`whitelist_safe = never`) | 179 / 179 (100.00%) | 179 / 179 (100.00%) |

These are regression-suite results, not a claim of error-free typing in every application or device. See [`docs/BENCHMARK_REPORT.md`](docs/BENCHMARK_REPORT.md) for the test conditions.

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

## Privacy

All typing is processed 100% locally offline with zero keystroke telemetry. The optional on-demand macOS and Windows updaters check `senboard.app` (falling back to GitHub Releases) and verify SHA-256 checksums only when invoked; the optional feedback form opens `senboard.app/feedback`. See [`PRIVACY.md`](PRIVACY.md).

## License

Project-owned source in this repository is **dual-licensed** under:

- **[GNU General Public License v3.0 (`GPL-3.0-only`)](LICENSE)** — anyone may use, modify, and redistribute the software for any purpose under the terms of `GPL-3.0-only`; **or**
- **[VieLotus Commercial / Custom Platform License](LICENSE-COMMERCIAL.md)** (`LicenseRef-VieLotus-Commercial`) — an optional alternative for those who prefer not to accept `GPL-3.0-only` obligations (for example, proprietary redistribution without releasing corresponding source, store terms incompatible with GPLv3, OEMs, or OS-vendor agreements).

Third-party materials retain their original notices and licenses listed in [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md) and the Debian copyright file. Official brand names and logos are governed by [`TRADEMARKS.md`](TRADEMARKS.md); external Pull Requests require acceptance of [`CLA.md`](CLA.md) (see [`CONTRIBUTING.md`](CONTRIBUTING.md)). The separately distributed iOS and Android applications are outside this repository and are not covered by `GPL-3.0-only`.

## Links

- [Architecture](docs/ARCHITECTURE.md)
- [Upstream contributions](docs/ECOSYSTEM_CONTRIBUTIONS.md)
- [Privacy policy](PRIVACY.md)
- [Release history](https://github.com/stevedat/VieLotus-IM/releases)
- [Issues](https://github.com/stevedat/VieLotus-IM/issues)
