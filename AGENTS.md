# VietLotusIM repository notes

## Scope

This public repository contains the Swift engine and macOS InputMethodKit app, plus the C++20 Windows and Linux engines/adapters. The iOS and Android application source is maintained outside this repository.

Project-owned source in this repository is dual-licensed under GNU GPL v3.0 (`GPL-3.0-only`, see `LICENSE`) OR a separate commercial/custom platform license (`LicenseRef-VieLotus-Commercial`, see `LICENSE-COMMERCIAL.md`). Keep third-party notices with their corresponding files and packages, enforce `CLA.md` on external pull requests, and respect `TRADEMARKS.md`. Do not add mobile application source, signing credentials, build outputs, or private product integrations to the public export.

## Build and verify

Run on macOS 13 or later with the Swift 6 toolchain:

```sh
swift test
swift run VieLotusCLI --benchmark
swift build --product VieLotusIM
```

The Swift package compiles `Sources/VieLotusCore` from source. It does not fetch a prebuilt core binary.

Linux and Windows build steps are maintained under `CrossPlatform/` and `scripts/`.

## Release rules

GitHub Releases contain only downloadable installers and `checksums.sha256`. Do not upload core framework archives, source packages, APT metadata, or build products. The release workflow verifies the installer allowlist and checksum manifest.

Benchmark notes must report the primary suite together with `ambiguous_both_sides` and the single-path `whitelist_safe = never` result. Include the suite conditions and measurement date.

## Debian packaging & Linux activation invariants

Follow these rules whenever modifying `CrossPlatform/packaging/debian/`, `CrossPlatform/packaging/linux/vielotus-settings`, `Sources/VieLotusCoreWindows/lexicon/`, or `scripts/build_debian_source_pkg.sh`:

1. **`debian/changelog` hygiene:** Never accumulate separate entries for upstream versions that were never uploaded to Debian. Fold all unreleased changes into a single concise stanza directly above the last version uploaded to Debian, listing **only** Linux and Debian packaging changes (omit macOS/Windows items and benchmark numbers).
2. **No IBus cache maintainer scripts:** Do not add `debian/ibus-vielotus.postinst` or `postrm` scripts that run `ibus write-cache --system`. `ibus-daemon` validates component directory mtimes and rebuilds its cache automatically; running `ibus write-cache --system` on purge leaves `/var/cache/ibus/bus/registry` behind (piuparts failure).
3. **Scoped `vielotus-settings --activate` vs `--set-default`:**
   - Plain `vielotus-settings --activate` (without `--set-default`) must **only** add the VieLotus entry to the active input-method list (`fcitx5/profile`, IBus `preload-engines`, or GNOME `sources`) and reload/restart an already-running daemon if paused for profile editing. It must **never** call `im-config`, write `~/.config/environment.d/fcitx5-vielotus.conf`, push `GTK_IM_MODULE`/`QT_IM_MODULE`/`XMODIFIERS` to systemd/D-Bus, modify `kwinrc`, touch `fcitx5/config`, start an unrelated IM daemon, or alter `DefaultIM` / GNOME `mru-sources`.
   - Global framework/session setup (`im-config -w` on 1.x / `-n` on 0.x, `environment.d`, `kwinrc` `InputMethod`, `fcitx5/config`, `DefaultIM`, GNOME `mru-sources`) is allowed **only** with explicit `--set-default` or an explicit user GUI action. Always support both `im-config 1.x` (`-w`) and `0.x` (`-n`).
   - Even with `--set-default`, **never overwrite an explicit `VirtualKeyboardEnabled=false`** in `kwinrc` (only set `VirtualKeyboardEnabled=true` when the key is unset/empty).
4. **DFSG source tarball provenance:** Any optional wordlist enabled in Debian builds must have its origin/license documented in `Sources/VieLotusCoreWindows/lexicon/README.md` and `debian/copyright`, and must be called out explicitly in the sponsor upload email. While a table's provenance is unverified, exclude **all** copies of that data (including `12_global_latin_autocorrect.txt`, `global-latin-autocorrect.txt`, and `prebuilt/.../WindowsNativeLexiconGenerated.inc`) from the Debian `.orig.tar.gz` via `Files-Excluded` (`+dfsg` repack) in addition to passing `-DVIELOTUS_ENABLE_GLOBAL_LATIN=OFF`.
5. **Context-free autocorrect safety:** Context-free autocorrect tables must never rewrite valid, correctly spelled words of the target language into different words (e.g. `de: waren -> wären`, `fr: fuit -> fuît`, `es: publico -> público`, `en: cant -> can't`, `wont -> won't`).
