# Linux installation

Choose one installation method. Download links point to the [latest GitHub release](https://github.com/stevedat/VieLotus-IM/releases/latest).

## Automatic installer

The official installer detects the package manager, desktop environment (GNOME, KDE Plasma, XFCE, Cinnamon, MATE, LXQt, Sway/Hyprland), glibc version, and CPU architecture; installs the matching IM framework (IBus or Fcitx5 with GTK3/GTK4, Qt5/Qt6 frontends, and `im-config`); and chooses a prebuilt `.deb` or a native C++20 source build (building natively automatically on Debian 12 / Ubuntu 22.04 with glibc < 2.39):

```sh
curl -fsSL https://stevedat.github.io/VieLotus-IM/install.sh | sh
# or opt in to activate immediately for the current user session:
curl -fsSL https://stevedat.github.io/VieLotus-IM/install.sh | sh -s -- --activate
```

## Debian and Ubuntu (APT / PPA)

Pick the split package that matches your desktop environment so KDE/LXQt systems do not pull in IBus unnecessarily:

- **GNOME (Ubuntu / Debian GNOME):** `sudo apt install ibus-vielotus` (recommended `vielotus-settings` installs automatically; use `--no-install-recommends` for headless C-only installs)
- **KDE Plasma, LXQt, Sway, Hyprland (Fcitx5):** `sudo apt install fcitx5-vielotus` (recommended `vielotus-settings` installs the shared GUI/CLI helper without pulling in IBus)
- **XFCE, Cinnamon, MATE, Budgie:** install `ibus-vielotus` if your desktop uses IBus, or `fcitx5-vielotus` if it uses Fcitx5

Use the Ubuntu PPA when your Ubuntu release and CPU architecture are listed on its [Launchpad page](https://launchpad.net/~stevedat/+archive/ubuntu/vielotus):

```sh
sudo add-apt-repository ppa:stevedat/vielotus
sudo apt update
sudo apt install ibus-vielotus   # GNOME / IBus (+ recommends vielotus-settings)
# or:
sudo apt install fcitx5-vielotus # KDE Plasma / LXQt / Fcitx5 (+ recommends vielotus-settings, zero IBus)
```

## Debian, Ubuntu, Mint: All-in-One `.deb`

Download the matching `vielotus_<version>_<arch>.deb` from the latest release (`amd64` for x86_64, `arm64` for ARM64 — built on Ubuntu 24.04 / glibc 2.39; on Debian 12 or Ubuntu 22.04, use the automatic installer above so it compiles natively against your system glibc), then install it with APT:

```sh
version=2.1.6
arch=amd64 # use arm64 on ARM64
sudo apt install "./vielotus_${version}_${arch}.deb"
```

APT resolves package dependencies. The release page also provides `checksums.sha256` to verify the download.

## Arch Linux and Arch ARM

`CrossPlatform/packaging/arch/PKGBUILD` compiles the C++20 core, Fcitx5 addon, and IBus engine natively against the host Arch libraries (`PKGBUILD.bin` is also included for prebuilt `.deb` repackaging):

```sh
sudo pacman -S --needed base-devel cmake extra-cmake-modules git
# Plus one input-method framework:
sudo pacman -S --needed fcitx5-im  # Fcitx5, including GTK/Qt frontends (KDE/Hyprland/XFCE)
# or
sudo pacman -S --needed ibus       # IBus (GNOME)

git clone --depth 1 https://github.com/stevedat/VieLotus-IM.git
cd VieLotus-IM/CrossPlatform/packaging/arch
makepkg -si
vielotus-settings --activate
```

## First launch and input source by desktop environment

Installing the package registers the IBus engine and/or Fcitx5 addon without changing your active or default input method. Enable **VieLotus – Telex** (or **VNI**) in your desktop's Keyboard / Input Source settings (GNOME Settings, `ibus-setup`, `fcitx5-configtool`, or `im-config`), or explicitly run:

```sh
vielotus-settings --activate
# Or make VieLotus the default (recommended on KDE/Fcitx5 for global state across apps):
vielotus-settings --activate --set-default
```

| Desktop Environment | IM Framework | Debian / Ubuntu Activation Notes |
| --- | --- | --- |
| **GNOME** (Ubuntu / Debian) | IBus | Run `vielotus-settings --activate`, then switch with `Super + Space`. On GNOME Wayland, log out and back in once if `tex` is missing in the top bar or Settings shows `vielotus`. |
| **KDE Plasma 5 & 6** (Kubuntu / Debian) | Fcitx5 | Plain `--activate` only adds VieLotus to `fcitx5/profile`. Pass `--activate --set-default` to also configure KDE Wayland `kwinrc` (without setting `QT_IM_MODULE=fcitx` and preserving an explicit `VirtualKeyboardEnabled=false`) or X11 `im-config` (`-w` on 1.x / `-n` on 0.x) and `GTK/QT/XMODIFIERS` hints. For standalone `fcitx5-vielotus`, configure via `fcitx5-configtool`. |
| **XFCE** (Xubuntu / Debian XFCE) | IBus or Fcitx5 | Plain `--activate` only registers `vielotus` in the active framework (`ibus preload-engines` or `fcitx5/profile`). Pass `--activate --set-default` to also sync X11 `im-config` (`-w` on 1.x / `-n` on 0.x) and `environment.d` hints. Log out and back in once after switching IM frameworks. |
| **Cinnamon / MATE / Budgie** (Mint / Ubuntu / Debian) | IBus or Fcitx5 | Same as XFCE: `--activate` respects whichever daemon is active (`ibus-daemon` or `fcitx5`) to avoid dual-daemon conflicts. |
| **LXQt** (Lubuntu / Debian LXQt) | Fcitx5 | Uses Fcitx5 with Qt5/Qt6 and GTK3/GTK4 frontends; run `vielotus-settings --activate --set-default` and log out/in once on X11. |
| **Sway / Hyprland / niri / COSMIC** | Fcitx5 | Native Wayland `text-input-v3` via `fcitx5`; run `vielotus-settings --activate --set-default` and see the Wayland compositor snippet below. |

### 1-minute Wayland compositor setup (Hyprland, Sway, niri, COSMIC)

Fcitx5 already implements Wayland `zwp_input_method_v2`, `zwp_virtual_keyboard_v1`, and `zwp_text_input_v3`, so `fcitx5-vielotus` runs natively on tiling compositors without needing `evdev` keyboard grabs or adding your user to the `input` group:

1. **Autostart Fcitx5** in your compositor config (pick the line for your compositor):
   ```sh
   # Hyprland (~/.config/hypr/hyprland.conf):
   exec-once = fcitx5 -d --replace

   # Sway (~/.config/sway/config):
   exec fcitx5 -d --replace

   # niri (~/.config/niri/config.kdl):
   spawn-at-startup "fcitx5" "-d" "--replace"
   ```
2. **Environment variables:** Keep `XMODIFIERS=@im=fcitx` (for XWayland apps) and avoid forcing `GTK_IM_MODULE=fcitx` / `QT_IM_MODULE=fcitx` globally so native GTK4/Qt6 clients talk directly over Wayland `text-input-v3`.
3. **Electron & Chromium apps (VS Code, Cursor, Discord, Obsidian, Chrome):** Enable Wayland IME flags so they use `text-input-v3` instead of falling back to XWayland:
   ```sh
   # ~/.config/electron-flags.conf (and ~/.config/code-flags.conf for VS Code):
   --ozone-platform-hint=auto
   --enable-wayland-ime
   --wayland-text-input-version=3
   ```
4. **Verify:** Run `vielotus-settings --doctor` — it checks Fcitx5 status and automatically warns if any running Electron/Chromium app is missing `--enable-wayland-ime`.

For diagnostics, run `vielotus-settings --doctor`. See [Linux test status](TEST_STATUS.md) for CI and maintainer-reported manual results.
