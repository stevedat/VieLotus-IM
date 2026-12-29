Name:           vielotus
Version:        2.1.9
Release:        1%{?dist}
Summary:        Sen Việt (VieLotusIM) - Bộ gõ tiếng Việt thế hệ mới cho Linux (IBus & Fcitx5)

License:        GPL-3.0-only
URL:            https://github.com/stevedat/VieLotus-IM
Packager:       Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM>
ExclusiveArch:  x86_64 aarch64

Requires:       glibc
Requires:       glib2
Requires:       python3
Requires:       python3-gobject
Recommends:     ibus
Recommends:     fcitx5
Provides:       fcitx5-vielotus = %{version}-%{release}
Provides:       ibus-vielotus = %{version}-%{release}

%description
VieLotusIM (Sen Việt) là bộ gõ tiếng Việt cho Linux với engine C++20 và C-ABI,
hỗ trợ IBus và Fcitx5 trên Fedora, RHEL, CentOS Stream và openSUSE.

%install
%ifarch aarch64
DEB_ARCH="arm64"
%else
DEB_ARCH="amd64"
%endif

DEB_FILE="%{_topdir}/SOURCES/vielotus_%{version}_${DEB_ARCH}.deb"
if [ ! -f "${DEB_FILE}" ] && [ -f "dist/linux/vielotus_%{version}_${DEB_ARCH}.deb" ]; then
    DEB_FILE="dist/linux/vielotus_%{version}_${DEB_ARCH}.deb"
fi

mkdir -p "%{_builddir}/deb_extract"
(cd "%{_builddir}/deb_extract" && ar x "${DEB_FILE}" && tar -xf data.tar.* -C "%{buildroot}")

mkdir -p "%{buildroot}%{_libdir}/fcitx5"
if [ "%{_libdir}" != "/usr/lib" ]; then
    ln -sf /usr/lib/libVieLotusCAPI.so "%{buildroot}%{_libdir}/libVieLotusCAPI.so"
    ln -sf /usr/lib/fcitx5/vielotus.so "%{buildroot}%{_libdir}/fcitx5/vielotus.so"
fi

%post
/sbin/ldconfig || :
if command -v ibus >/dev/null 2>&1; then
    ibus write-cache --system >/dev/null 2>&1 || :
fi

%postun
/sbin/ldconfig || :

%files
/etc/ld.so.conf.d/vielotus.conf
/usr/bin/vielotus
/usr/bin/vielotus-settings
/usr/include/vielotus.h
/usr/lib/libVieLotusCAPI.so
/usr/lib/vielotus/*
/usr/lib/fcitx5/vielotus.so
/usr/lib/*-linux-gnu/fcitx5/vielotus.so
/usr/lib/ibus/ibus-engine-vielotus
%if "%{_libdir}" != "/usr/lib"
%{_libdir}/libVieLotusCAPI.so
%{_libdir}/fcitx5/vielotus.so
%endif
/usr/share/applications/vielotus.desktop
/usr/share/applications/ibus-setup-vielotus*.desktop
/usr/share/doc/vielotus/README.md
/usr/share/fcitx5/addon/vielotus.conf
/usr/share/fcitx5/inputmethod/vielotus-telex.conf
/usr/share/fcitx5/inputmethod/vielotus-vni.conf
/usr/share/ibus/component/vielotus.xml
/usr/share/icons/hicolor/*/apps/vielotus.png
/usr/share/metainfo/org.vielotus.VieLotus.metainfo.xml
/usr/share/man/man1/*
/usr/share/vielotus/*

%changelog
* Tue Dec 29 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.9-1
- Release 2.1.9: Interactive desktop onboarding, 9-mode clipboard conversion parity, Vim-compatible language CLI with fail-fast persistence, 1-key Backspace Vietnamese macro undo, Linux suspend/resume & X11 Compose hardening, and Swift/C++20 parity fixes

* Sat Dec 26 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.8-1
- Release 2.1.8: On-demand Windows COM broker InputMethod persistence for AppContainer/UWP hosts (DISPID 13/14) and unified cross-platform release alignment

* Sat Dec 26 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.7-1
- Release 2.1.7: Post-Space stray-key re-arming, incomplete-Vietnamese vs restored-English suffix handling, neutral loanword context parity, stale surrounding cache invalidation (vl_sur_cache_clear), Smart Bilingual toggle placed above Telex/VNI for Vietnamese, and 4-layer Windows competing-IME conflict handling

* Thu Dec 24 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.6-1
- Release 2.1.6: Smart Bilingual default-off with 1-click tray toggles, safe language-switch hotkeys with GNOME/Fcitx5 conflict checks, dynamic GNOME IBus InputMode symbol & OSD, bounded per-app language memory, scoped --activate, and im-config 1.x/0.x compatibility

* Mon Dec 14 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.5-1
- Release 2.1.5: Modular Linux/Debian packaging split (vielotus-settings), canonical Linux App-ID normalizer, closed-loop Tier-1/Tier-2 delivery verifier, and consistent VL_PYTHON handling

* Mon Dec 14 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.4-1
- Release 2.1.4: Unified Grouped Native Inspector Settings UI across macOS, Windows & Linux (streamlined menus/toolbars), unified open-syllable deferred stroke-d (d...d) Swift/C++20 engine parity, 3-platform sleep/wake endurance hardening, and UniKey/EVKey .txt macro sync

* Sun Dec 13 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.3-1
- Release 2.1.3: Full desktop feature parity across macOS, Windows & Linux — 15 UI languages (with Arabic RTL on Windows), 8 offline typing languages backed by MIT/DFSG-clean global-latin-autocorrect lexicon, Advanced Vietnamese settings (modern oà/uý vs òa/úy & Extended Telex w->ư), portable .senviet.json macro sync, and SHA-256 verified desktop updater

* Sun Dec 13 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.2-1
- Release 2.1.2: Multi-layout & CJK hardware keyboard preservation across macOS, Windows TSF & Linux IBus/Fcitx5 (JIS, Korean, Chinese, European AZERTY/QWERTZ/UK/US-Intl Dead Keys/AltGr, Dvorak, Colemak), plus Debian/Ubuntu multi-DE activation hardening and zombie-safe process checks

* Fri Dec 11 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.1-1
- Release 2.1.1: Pure Vietnamese core parity (docs/PURE_VIETNAMESE_CORE_SPEC.md + 111 shared JSON vectors, VNI sd9t -> sđt, Swift/C++20 coda & reshape fixes), unlocked macOS Smart Bilingual toggle (default On), Chromium Direct per-focus Google Docs fallback, and Linux CI/packaging alignment

* Thu Dec 10 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.1.0-1
- Release 2.1.0: SenBoard desktop refresh, GPL-3.0-only OR Commercial dual-license, Zero-Underline Direct-Commit IBus/Fcitx5, C++20 8 Latin languages + additive C-ABI, language-aware MacroEngine, and Windows TSF cross-process VI/EN persistence

* Thu Nov 26 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.11-1
- Release 2.0.11: Desktop VI-EN localization, Auto launch-at-login, arm64/been bilingual precision, and Windows Store MSIX Smart App Control in-place TSF fix

* Wed Nov 25 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.10-1
- Release 2.0.10: VNI alphanumeric/mixed-case/digit-bridge parity, literal Numpad 0-9, Windows TSF Telex/VNI switching fixes, and Linux IBus/Fcitx5/DEP-8 hardening

* Mon Nov 23 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.9-1
- Release 2.0.9: CLI/Homebrew-safe macOS installer scripts (exact pkill -x and detached launch)

* Sun Nov 22 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.8-1
- Release 2.0.8 with Swift 6 / C++20 engine parity updates and freestanding WebAssembly SDK

* Fri Nov 20 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.6-1
- Preserve existing Fcitx5 profile entries and DefaultIM during --activate unless --set-default is passed

* Thu Nov 19 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.5-1
- Remove unsolicited IM activation, XDG autostart onboarding, and global fontconfig overrides on Linux

* Tue Nov 17 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.4-1
- Release of VieLotusIM (Sen Việt) v2.0.4 with Swift↔C++ compound-head bilingual parity

* Sat Nov 14 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.3-1
- Release of VieLotusIM (Sen Việt) v2.0.3 with SEN Flex Policy 3B+ fixes, Wayland/KDE hardening, and C++20 native engine updates

* Wed Nov 11 2026 Trần Phát Đạt (Steve Dat) <https://github.com/stevedat/VieLotus-IM> - 2.0.2-1
- Release of VieLotusIM (Sen Việt) v2.0.2 with MacroEngine, RelaxedCoda, DeveloperMode, PresentationRules & Doctor
