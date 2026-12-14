Name:           vielotus
Version:        2.1.5
Release:        1%{?dist}
Summary:        VieLotusIM (Sen Viet) — Next-Gen Vietnamese Input Method for IBus & Fcitx5
License:        GPL-3.0-only AND FSFAP
URL:            https://github.com/stevedat/VieLotus-IM
Source0:        https://github.com/stevedat/VieLotus-IM/archive/refs/tags/v%{version}/vielotus-%{version}.tar.gz

BuildRequires:  cmake >= 3.16
BuildRequires:  gcc-c++
BuildRequires:  pkgconf-pkg-config
BuildRequires:  python3
BuildRequires:  ibus-devel
BuildRequires:  glib2-devel
BuildRequires:  fcitx5-devel

Requires:       ibus-vielotus = %{version}-%{release}
Recommends:     fcitx5-vielotus = %{version}-%{release}

%description
VieLotusIM (Sen Viet) is a modern Vietnamese input method engine supporting
Telex and VNI with Smart Bilingual English-Vietnamese collision resolution,
MacroEngine, Relaxed Coda, Developer Mode backtick code bypass, and per-app
PresentationRules.

%package -n libvielotus0
Summary:        VieLotusIM shared C-ABI core library

%description -n libvielotus0
Pure C++20 Vietnamese input method core engine shared library.

%package -n ibus-vielotus
Summary:        VieLotusIM plugin for IBus
Requires:       libvielotus0 = %{version}-%{release}
Requires:       ibus
Requires:       python3-gobject

%description -n ibus-vielotus
Native IBus engine and GTK3 settings/doctor utility for VieLotusIM (Sen Viet).

%package -n fcitx5-vielotus
Summary:        VieLotusIM plugin for Fcitx5
Requires:       libvielotus0 = %{version}-%{release}
Requires:       fcitx5

%description -n fcitx5-vielotus
Native Fcitx5 addon for VieLotusIM (Sen Viet).

%prep
%autosetup -n VieLotus-IM-%{version}

%build
cmake -S CrossPlatform/capi-native -B build-core \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_lib} \
    -DVIELOTUS_INSTALL_DEV=ON
cmake --build build-core

cmake -S CrossPlatform/fcitx5-vielotus -B build-fcitx5 \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_lib} \
    -DCMAKE_SKIP_RPATH=ON \
    -DVIELOTUS_LIB_PATH="${PWD}/build-core/libVieLotusCAPI.so" \
    -DVIELOTUS_INCLUDE_DIR="${PWD}/Sources/VieLotusCAPI/include"
cmake --build build-fcitx5

cmake -S CrossPlatform/ibus-vielotus -B build-ibus \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBEXECDIR=lib/ibus \
    -DLIBEXECDIR=%{_prefix}/lib/ibus \
    -DCMAKE_SKIP_RPATH=ON \
    -DVIELOTUS_LIB_PATH="${PWD}/build-core/libVieLotusCAPI.so" \
    -DVIELOTUS_INCLUDE_DIR="${PWD}/Sources/VieLotusCAPI/include"
cmake --build build-ibus

%install
DESTDIR=%{buildroot} cmake --install build-core
DESTDIR=%{buildroot} cmake --install build-fcitx5
DESTDIR=%{buildroot} cmake --install build-ibus

install -Dm644 Resources/typing-modes.yml \
    %{buildroot}%{_datadir}/vielotus/typing-modes.yml
install -Dm644 Resources/typing-modes.yml \
    %{buildroot}%{_datadir}/vielotus/VietLotusIM_VieLotusCore.resources/typing-modes.yml
install -Dm755 CrossPlatform/packaging/linux/vielotus-settings \
    %{buildroot}%{_bindir}/vielotus-settings
ln -sf vielotus-settings %{buildroot}%{_bindir}/vielotus
install -Dm644 CrossPlatform/packaging/linux/vielotus-settings.1 \
    %{buildroot}%{_mandir}/man1/vielotus-settings.1
install -Dm644 CrossPlatform/packaging/linux/vielotus.desktop \
    %{buildroot}%{_datadir}/applications/vielotus.desktop
install -Dm644 CrossPlatform/packaging/linux/org.vielotus.VieLotus.metainfo.xml \
    %{buildroot}%{_datadir}/metainfo/org.vielotus.VieLotus.metainfo.xml

%files
%license LICENSE
%doc README.md

%files -n libvielotus0
%license LICENSE
%{_libdir}/libVieLotusCAPI.so*
%{_includedir}/vielotus.h
%{_includedir}/vielotus_native.h
%{_datadir}/vielotus/typing-modes.yml
%{_datadir}/vielotus/VietLotusIM_VieLotusCore.resources/typing-modes.yml

%files -n ibus-vielotus
%{_bindir}/vielotus
%{_bindir}/vielotus-settings
%{_mandir}/man1/vielotus-settings.1*
%{_prefix}/lib/ibus/ibus-engine-vielotus
%{_datadir}/ibus/component/vielotus.xml
%{_datadir}/ibus-vielotus/typing-modes.yml
%{_datadir}/icons/hicolor/*/apps/ibus-vielotus.png
%{_datadir}/applications/vielotus.desktop
%{_datadir}/metainfo/org.vielotus.VieLotus.metainfo.xml

%files -n fcitx5-vielotus
%{_libdir}/fcitx5/vielotus.so
%{_datadir}/fcitx5/addon/vielotus.conf
%{_datadir}/fcitx5/inputmethod/vielotus-telex.conf
%{_datadir}/fcitx5/inputmethod/vielotus-vni.conf
%{_datadir}/fcitx5/vielotus/typing-modes.yml
%{_datadir}/icons/hicolor/*/apps/fcitx-vielotus.png

%changelog
* Mon Dec 14 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.5-1
- Release 2.1.5: Modular Linux/Debian packaging split (vielotus-settings), canonical Linux App-ID normalizer, closed-loop Tier-1/Tier-2 delivery verifier, consistent VL_PYTHON handling, and ibus-vielotus icons

* Mon Dec 14 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.4-1
- Release 2.1.4: Unified Grouped Native Inspector Settings UI across macOS, Windows & Linux (streamlined menus/toolbars), unified open-syllable deferred stroke-d (d...d) Swift/C++20 engine parity, 3-platform sleep/wake endurance hardening, and UniKey/EVKey .txt macro sync

* Sun Dec 13 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.3-1
- Release 2.1.3: Full desktop feature parity across macOS, Windows & Linux — 15 UI languages (with Arabic RTL on Windows), 8 offline typing languages backed by MIT/DFSG-clean global-latin-autocorrect lexicon, Advanced Vietnamese settings (modern oà/uý vs òa/úy & Extended Telex w->ư), portable .senviet.json macro sync, and SHA-256 verified desktop updater

* Sun Dec 13 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.2-1
- Release 2.1.2: Multi-layout & CJK hardware keyboard preservation across macOS, Windows TSF & Linux IBus/Fcitx5 (JIS, Korean, Chinese, European Dead Keys/AltGr/AZERTY/QWERTZ/UK), plus Debian/Ubuntu multi-DE activation hardening and zombie-safe process checks

* Fri Dec 11 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.1-1
- Release 2.1.1: Pure Vietnamese core parity (docs/PURE_VIETNAMESE_CORE_SPEC.md + 111 shared JSON vectors, VNI sd9t -> sđt), Linux CI/packaging alignment, and macOS Smart Bilingual & Chromium Direct fixes

* Thu Dec 10 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.0-1
- Release 2.1.0: Pure C++20 source-built release with Zero-Underline IBus/Fcitx5, 8 Latin languages + additive C-ABI, and dual-license GPL-3.0-only OR LicenseRef-VieLotus-Commercial

* Thu Nov 26 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.11-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.11

* Wed Nov 25 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.10-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.10

* Mon Nov 23 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.9-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.9

* Sun Nov 22 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.8-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.8

* Fri Nov 20 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.6-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.6 (preserve existing Fcitx5 profile entries and DefaultIM unless --set-default)

* Thu Nov 19 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.5-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.5 (strict opt-in IM activation, no unsolicited desktop/fontconfig mutation)

* Tue Nov 17 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.4-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.4

* Sat Nov 14 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.3-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.3

* Wed Nov 11 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.2-1
- Official Pure C++20 source-built release of Sen Việt (VieLotusIM) 2.0.2
