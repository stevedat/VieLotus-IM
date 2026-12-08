# Third-party and per-file license notices

Project-owned code in this repository is dual-licensed under
[GNU GPL v3.0 (`GPL-3.0-only`)](../LICENSE) OR
[`LicenseRef-VieLotus-Commercial`](../LICENSE-COMMERCIAL.md).
Anyone may use, modify, and redistribute it for any purpose under `GPL-3.0-only`.
Third-party materials and permissively licensed files retain their own notices
and license terms listed below.

## SCOWL word list (Third-party)

`Sources/VieLotusCore/Resources/English/scowl-en.txt` is derived from SCOWL
(including public-domain Moby / 12Dicts / UK frequency / ENABLE components and
notices from Kevin Atkinson, Princeton University WordNet 1.6, J Ross Beresford
UKACD, Benjamin Titze VarCon, and Geoff Kuenning Ispell). Its full copyright
notices and verbatim terms (including UKACD's verbatim-notice requirement) are
preserved in
[`SCOWL-Copyright.txt`](../Sources/VieLotusCore/Resources/English/SCOWL-Copyright.txt)
and in [`debian/copyright`](../CrossPlatform/packaging/debian/copyright).

## First-party files under distinct permissive licenses

- **Expat (MIT):**
  - `Sources/VieLotusCoreWindows/lexicon/00_initial_onsets.txt` through
    `11_extended_english_escapes.txt` and `README.md`
  - `Sources/VieLotusCoreWindows/prebuilt/VieLotusLexicon/`
    (`WindowsNativeLexiconGenerated.inc`)
  - `Sources/VieLotusCoreWindows/scripts/generate_lexicon_hashes.py`
  - `scripts/audit_telex_lexicon.py`
- **FSFAP:**
  - `CrossPlatform/packaging/linux/org.vielotus.VieLotus.metainfo.xml`

## Debian metadata

Debian package copyright and license declarations are maintained in
[`debian/copyright`](../CrossPlatform/packaging/debian/copyright),
which is authoritative for source packages submitted to Debian.

## Apple frameworks

The macOS target links system frameworks supplied by Apple, including AppKit,
InputMethodKit, and NaturalLanguage. They are Apple system libraries (under
GPLv3's System Libraries exception) and are not part of this repository's source.

## Related projects and upstream collaboration

The project documentation names peer Vietnamese input methods as prior-art
references and records upstream bug fixes and tests in
[`docs/ECOSYSTEM_CONTRIBUTIONS.md`](ECOSYSTEM_CONTRIBUTIONS.md), including
**UniKey** (Phạm Kim Long), **OpenKey** (Mai Vũ Tuyên),
**Bamboo** (Lương Thanh Lam), **VietTelex** (Phil Trịnh — #133, #164),
**UVie** (UVie Project — uvie-rs#20, uvie-mac#25),
**Ngó Sen** (Nguyễn Phi — #764, #768),
**fcitx5-lotus** (Nguyễn Hoàng Kỳ — #697, #698),
**XKey** (xmannv — #338), **Vikey** (tonyminibot — #126),
and **PHTV** (Phạm Hùng Tiến).

Those references do not grant rights to their code. Any third-party code or
data added to this repository must retain its upstream notice and compatible
license.
