%global __provides_exclude_from ^%{_libdir}/fcitx5/.*\.so$

Name:           vielotus
Version:        2.1.9
Release:        1%{?dist}
Summary:        Zero-underline Vietnamese input method for IBus and Fcitx5

# Upstream is dual-licensed (GPL-3.0-only OR LicenseRef-VieLotus-Commercial);
# Fedora redistributes these RPMs under GPL-3.0-only plus the permissive
# component licenses documented per subpackage:
# - vielotus: GPL-3.0-only (settings helper, desktop entry, manpages, icons)
#             AND FSFAP (org.vielotus.VieLotus.metainfo.xml)
# - libvielotus / libvielotus-devel: GPL-3.0-only (C++20 engine & C-ABI headers)
#             AND MIT (first-party lexicon tables under
#             Sources/VieLotusCoreWindows/lexicon/*.txt and generated
#             WindowsNativeLexiconGenerated.inc)
# - ibus-vielotus: GPL-3.0-only
# - fcitx5-vielotus: GPL-3.0-only
# Note: Sources/VieLotusCore/Resources/English/{scowl-en.txt,SCOWL-Copyright.txt}
# belong strictly to the macOS Swift 6 target and are never compiled, linked,
# or shipped in any Linux binary RPM produced by this spec.
License:        GPL-3.0-only AND FSFAP
URL:            https://github.com/stevedat/VieLotus-IM
Source0:        %{url}/archive/refs/tags/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  appstream
BuildRequires:  binutils
BuildRequires:  cmake >= 3.16
BuildRequires:  desktop-file-utils
BuildRequires:  extra-cmake-modules
BuildRequires:  fcitx5-devel >= 5.0
BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  glib2-devel
BuildRequires:  ibus-devel >= 1.5
BuildRequires:  ninja-build
BuildRequires:  pkgconf-pkg-config
BuildRequires:  python3

Requires:       bash
Requires:       gtk3
Requires:       hicolor-icon-theme
Requires:       python3
Requires:       python3-gobject
Requires:       (ibus-vielotus = %{version}-%{release} or fcitx5-vielotus = %{version}-%{release})
Suggests:       ibus-vielotus = %{version}-%{release}
Suggests:       fcitx5-vielotus = %{version}-%{release}
Provides:       vielotus-settings = %{version}-%{release}

%description
VieLotus (VieLotusIM / Sen Viet) is a native zero-underline Direct-Commit
Vietnamese input method for IBus and Fcitx5, built from C++20 source.
It supports free-tone Telex and VNI composition (SEN Flex) with Smart
Bilingual English-Vietnamese collision resolution, 8 offline Latin typing
languages, macros, and per-app presentation rules.

By default both engines use the "forward" backend and never open
/dev/uinput unless explicitly opted in by the user.

This package provides the vielotus-settings GTK3/CLI configuration and
activation helper, desktop metadata, and pulls in an engine subpackage.

%package -n libvielotus
Summary:        Shared C-ABI Vietnamese input method core library for VieLotus
License:        GPL-3.0-only AND MIT

%description -n libvielotus
Shared C-ABI core library (libVieLotusCAPI.so) implementing the VieLotus
Vietnamese syllable state machine, SEN Flex free-tone Telex/VNI composition,
and Smart Bilingual English-Vietnamese collision resolution in native C++20.

%package -n libvielotus-devel
Summary:        Development headers and library symlink for libvielotus
License:        GPL-3.0-only AND MIT
Requires:       libvielotus%{?_isa} = %{version}-%{release}

%description -n libvielotus-devel
Header files (vielotus.h, vielotus_native.h) and unversioned shared library
symlink for developing applications against libVieLotusCAPI.

%package -n ibus-vielotus
Summary:        Zero-underline Vietnamese input method engine for IBus
License:        GPL-3.0-only
Requires:       libvielotus%{?_isa} = %{version}-%{release}
Requires:       ibus >= 1.5
Requires:       hicolor-icon-theme
Recommends:     vielotus = %{version}-%{release}
Supplements:    (vielotus and ibus)

%description -n ibus-vielotus
Native zero-underline IBus engine (ibus-engine-vielotus) for VieLotus,
supporting free-tone Telex and VNI with Smart Bilingual English-Vietnamese
restoration on GNOME and other IBus desktops.

%package -n fcitx5-vielotus
Summary:        Zero-underline Vietnamese input method addon for Fcitx5
License:        GPL-3.0-only
Requires:       libvielotus%{?_isa} = %{version}-%{release}
Requires:       fcitx5 >= 5.0
Requires:       fcitx5-data
Requires:       hicolor-icon-theme
Recommends:     vielotus = %{version}-%{release}
Supplements:    (vielotus and fcitx5)

%description -n fcitx5-vielotus
Native zero-underline Fcitx5 addon (vielotus.so) for VieLotus, supporting
free-tone Telex and VNI with Smart Bilingual English-Vietnamese restoration
on KDE Plasma and other Fcitx5 desktops.

%prep
%autosetup -n VieLotus-IM-%{version}
# Extract verbatim permissive license notices matching debian/copyright
{
    echo "Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>"
    echo
    awk 'BEGIN{RS=""; FS="\n"} $1=="License: Expat"{for(i=2;i<=NF;i++){sub(/^ /,"",$i); print ($i=="."?"":$i)}}' \
        CrossPlatform/packaging/debian/copyright
} > LICENSE-MIT
{
    echo "Copyright (c) 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com>"
    echo
    awk 'BEGIN{RS=""; FS="\n"} $1=="License: FSFAP"{for(i=2;i<=NF;i++){sub(/^ /,"",$i); print ($i=="."?"":$i)}}' \
        CrossPlatform/packaging/debian/copyright
} > LICENSE-FSFAP
sed 's|/usr/share/doc/libvielotus0/|%{_docdir}/libvielotus/|g' \
    CrossPlatform/packaging/debian/libvielotus0.README.Debian > README.uinput

%build
%set_build_flags

cmake -G Ninja -S CrossPlatform/capi-native -B build-core \
    -DCMAKE_BUILD_TYPE=None \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_lib} \
    -DCMAKE_SKIP_RPATH=ON \
    -DVIELOTUS_INSTALL_DEV=ON \
    -DVIELOTUS_ENABLE_GLOBAL_LATIN=ON \
    -Wno-dev
cmake --build build-core %{?_smp_mflags}

cmake -G Ninja -S CrossPlatform/fcitx5-vielotus -B build-fcitx5 \
    -DCMAKE_BUILD_TYPE=None \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_lib} \
    -DCMAKE_SKIP_RPATH=ON \
    -DVIELOTUS_LIB_PATH="${PWD}/build-core/libVieLotusCAPI.so" \
    -DVIELOTUS_INCLUDE_DIR="${PWD}/Sources/VieLotusCAPI/include" \
    -Wno-dev
cmake --build build-fcitx5 %{?_smp_mflags}

cmake -G Ninja -S CrossPlatform/ibus-vielotus -B build-ibus \
    -DCMAKE_BUILD_TYPE=None \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_lib} \
    -DCMAKE_INSTALL_LIBEXECDIR=%{_libexecdir} \
    -DLIBEXECDIR=%{_libexecdir} \
    -DCMAKE_SKIP_RPATH=ON \
    -DVIELOTUS_LIB_PATH="${PWD}/build-core/libVieLotusCAPI.so" \
    -DVIELOTUS_INCLUDE_DIR="${PWD}/Sources/VieLotusCAPI/include" \
    -Wno-dev
cmake --build build-ibus %{?_smp_mflags}

%install
DESTDIR=%{buildroot} cmake --install build-core
if [ ! -e "%{buildroot}%{_libdir}/libVieLotusCAPI.so" ] && [ -e "%{buildroot}%{_libdir}/libVieLotusCAPI.so.0" ]; then
    ln -sf libVieLotusCAPI.so.0 "%{buildroot}%{_libdir}/libVieLotusCAPI.so"
fi

DESTDIR=%{buildroot} cmake --install build-fcitx5
DESTDIR=%{buildroot} cmake --install build-ibus

install -Dm644 Resources/typing-modes.yml \
    %{buildroot}%{_datadir}/vielotus/typing-modes.yml
install -Dm644 Resources/typing-modes.yml \
    %{buildroot}%{_datadir}/vielotus/VietLotusIM_VieLotusCore.resources/typing-modes.yml
install -d %{buildroot}%{_datadir}/vielotus
printf 'fedora-copr\n' > %{buildroot}%{_datadir}/vielotus/distro-package
chmod 0644 %{buildroot}%{_datadir}/vielotus/distro-package

install -Dm644 CrossPlatform/packaging/linux/70-vielotus-uinput.rules \
    %{buildroot}%{_docdir}/libvielotus/examples/70-vielotus-uinput.rules
install -Dm644 CrossPlatform/packaging/linux/vielotus-uinput.conf \
    %{buildroot}%{_docdir}/libvielotus/examples/vielotus-uinput.conf
install -Dm644 README.uinput \
    %{buildroot}%{_docdir}/libvielotus/README.uinput

install -Dm755 CrossPlatform/packaging/linux/vielotus-settings \
    %{buildroot}%{_bindir}/vielotus-settings
ln -sf vielotus-settings %{buildroot}%{_bindir}/vielotus
install -Dm644 CrossPlatform/packaging/linux/vielotus-settings.1 \
    %{buildroot}%{_mandir}/man1/vielotus-settings.1
ln -sf vielotus-settings.1 %{buildroot}%{_mandir}/man1/vielotus.1
install -Dm644 CrossPlatform/packaging/linux/vielotus.desktop \
    %{buildroot}%{_datadir}/applications/vielotus.desktop
install -Dm644 CrossPlatform/packaging/linux/org.vielotus.VieLotus.metainfo.xml \
    %{buildroot}%{_datadir}/metainfo/org.vielotus.VieLotus.metainfo.xml

for sz in 16x16 24x24 32x32 48x48 64x64 128x128 256x256 512x512; do
    if [ -f "CrossPlatform/linux-icons/hicolor_${sz}_apps/vielotus.png" ]; then
        install -Dm644 "CrossPlatform/linux-icons/hicolor_${sz}_apps/vielotus.png" \
            "%{buildroot}%{_datadir}/icons/hicolor/${sz}/apps/vielotus.png"
    fi
done

%check
if nm -D -u build-fcitx5/vielotus.so | grep -iqE 'preedit|InputPanel'; then
    echo "ERROR: Forbidden preedit/InputPanel symbol in fcitx5/vielotus.so" >&2
    exit 1
fi
if nm -D -u build-ibus/ibus-engine-vielotus | grep -iqE 'preedit|InputPanel'; then
    echo "ERROR: Forbidden preedit/InputPanel symbol in ibus-engine-vielotus" >&2
    exit 1
fi
LD_LIBRARY_PATH="${PWD}/build-core" \
    ./build-ibus/ibus-engine-vielotus --self-test
desktop-file-validate %{buildroot}%{_datadir}/applications/vielotus.desktop
appstreamcli validate --no-net %{buildroot}%{_datadir}/metainfo/org.vielotus.VieLotus.metainfo.xml
HOME="$(mktemp -d)" \
    XDG_CONFIG_HOME="$(mktemp -d)" \
    VIELOTUS_DISTRO_MARKER="%{buildroot}%{_datadir}/vielotus/distro-package" \
    %{buildroot}%{_bindir}/vielotus-settings --status | grep -Fx "PACKAGE_CHANNEL=distro"

%files
%license LICENSE LICENSE-COMMERCIAL.md docs/THIRD_PARTY_NOTICES.md LICENSE-FSFAP
%doc README.md
%{_bindir}/vielotus
%{_bindir}/vielotus-settings
%{_mandir}/man1/vielotus.1*
%{_mandir}/man1/vielotus-settings.1*
%{_datadir}/applications/vielotus.desktop
%{_datadir}/metainfo/org.vielotus.VieLotus.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/vielotus.png
%dir %{_datadir}/vielotus
%{_datadir}/vielotus/distro-package

%files -n libvielotus
%license LICENSE LICENSE-COMMERCIAL.md docs/THIRD_PARTY_NOTICES.md LICENSE-MIT
%dir %{_docdir}/libvielotus
%dir %{_docdir}/libvielotus/examples
%{_docdir}/libvielotus/README.uinput
%{_docdir}/libvielotus/examples/70-vielotus-uinput.rules
%{_docdir}/libvielotus/examples/vielotus-uinput.conf
%{_libdir}/libVieLotusCAPI.so.0
%{_libdir}/libVieLotusCAPI.so.0.2.4
%dir %{_datadir}/vielotus
%dir %{_datadir}/vielotus/VietLotusIM_VieLotusCore.resources
%{_datadir}/vielotus/typing-modes.yml
%{_datadir}/vielotus/VietLotusIM_VieLotusCore.resources/typing-modes.yml

%files -n libvielotus-devel
%license LICENSE LICENSE-MIT
%{_libdir}/libVieLotusCAPI.so
%{_includedir}/vielotus.h
%{_includedir}/vielotus_native.h

%files -n ibus-vielotus
%license LICENSE
%{_libexecdir}/ibus-engine-vielotus
%{_datadir}/ibus/component/vielotus.xml
%dir %{_datadir}/ibus-vielotus
%{_datadir}/ibus-vielotus/typing-modes.yml
%{_datadir}/icons/hicolor/*/apps/ibus-vielotus.png

%files -n fcitx5-vielotus
%license LICENSE
%{_libdir}/fcitx5/vielotus.so
%{_datadir}/fcitx5/addon/vielotus.conf
%{_datadir}/fcitx5/inputmethod/vielotus-telex.conf
%{_datadir}/fcitx5/inputmethod/vielotus-vni.conf
%dir %{_datadir}/fcitx5/vielotus
%{_datadir}/fcitx5/vielotus/typing-modes.yml
%{_datadir}/icons/hicolor/*/apps/fcitx-vielotus.png

%changelog
* Tue Dec 29 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.9-1
- Update to upstream 2.1.9: interactive onboarding guide, 9-mode clipboard
  conversion, Vim-compatible --get-lang/--set-lang/--im-select CLI with
  fail-fast config persistence, 1-key Vietnamese macro undo, CLOCK_BOOTTIME
  suspend/resume & stale barrier reset, X11 Compose commit-before-passthrough,
  email/numeric field bypass, and URI/domain/VNI parity fixes

* Sat Dec 26 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.8-1
- Update to upstream 2.1.8 release tag

* Sat Dec 26 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.7-1
- Update to upstream 2.1.7: post-Space stray-key re-arming, incomplete-Vietnamese
  vs restored-English suffix handling, neutral loanword context parity, stale
  surrounding cache invalidation (vl_sur_cache_clear), and Smart Bilingual tray
  toggle placed above Telex/VNI when Vietnamese is active

* Thu Dec 24 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.6-1
- Update to upstream 2.1.6: Smart Bilingual default-off on fresh profiles with
  1-click IBus/Fcitx5 toggles, configurable language-switch hotkeys with
  immediate hot-reload, GNOME IBus dynamic InputMode symbol & transient D-Bus
  OSD, read-only GNOME/Fcitx5 hotkey conflict checks, bounded per-app language
  memory, scoped --activate, and im-config 1.x (-w) / 0.x (-n) compatibility

* Tue Dec 15 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.5-2
- Add Requires: fcitx5-data on fcitx5-vielotus for /usr/share/fcitx5 directory ownership
- Exclude private Fcitx5 plugin module from RPM Provides (__provides_exclude_from)
- Document per-subpackage license breakdown and clarify macOS-only SCOWL file is unused in Linux RPMs

* Mon Dec 14 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.1.5-1
- Update to upstream 2.1.5 matching Debian unstable 2.1.5-1
- Package dedicated ibus-vielotus.png hicolor icons (with hicolor-icon-theme)
- Enable MIT/DFSG-clean 12_global_latin_autocorrect.txt (-DVIELOTUS_ENABLE_GLOBAL_LATIN=ON)
  for 8 offline Latin typing languages
- Install /usr/share/vielotus/distro-package marker (PACKAGE_CHANNEL=distro)
  and add Provides: vielotus-settings on vielotus for seamless upgrades
- Add canonical Linux App-ID normalizer (vl_normalize_linux_app_id), upgraded
  closed-loop direct-commit delivery verifier (zero preedit/InputPanel symbols),
  Unified Grouped Native Inspector GTK3 UI, and consistent VL_PYTHON handling

* Wed Dec 09 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.13-1
- Update to upstream 2.0.13 matching Debian unstable 2.0.13-1
- Default direct-commit backend to "forward"; never open /dev/uinput unless
  explicitly selected ("uinput"), with example udev/modules-load rules under docs
- Keep Fcitx5 config/DefaultIM and GNOME current/mru-sources unchanged on
  vielotus-settings --activate unless --set-default is passed
- Disable optional 12_global_latin_autocorrect.txt (-DVIELOTUS_ENABLE_GLOBAL_LATIN=OFF)
- Split libvielotus and libvielotus-devel; clarify GPL-3.0-only licensing and
  include docs/THIRD_PARTY_NOTICES.md, LICENSE-MIT, and LICENSE-FSFAP

* Sun Nov 22 2026 Trần Phát Đạt (Steve Dat) <ttd1232004@gmail.com> - 2.0.8-1
- Official C++20 source-built release 2.0.8
