# Cài đặt trên Linux

Chọn một cách cài. Tệp tải nằm trong [bản phát hành GitHub mới nhất](https://github.com/stevedat/VieLotus-IM/releases/latest).

## Trình cài đặt tự động

Trình cài đặt chính thức nhận diện package manager, môi trường desktop (GNOME, KDE Plasma, XFCE, Cinnamon, MATE, LXQt, Sway/Hyprland), phiên bản glibc và kiến trúc CPU; tự cài đúng khung bộ gõ (IBus hoặc Fcitx5 kèm đầy đủ frontend GTK3/GTK4, Qt5/Qt6 và `im-config`) rồi cài gói `.deb` hoặc biên dịch C++20 bản địa (tự động biên dịch bản địa trên Debian 12 / Ubuntu 22.04 có glibc < 2.39):

```sh
curl -fsSL https://stevedat.github.io/VieLotus-IM/install.sh | sh
# hoặc cài kèm kích hoạt ngay cho phiên hiện tại:
curl -fsSL https://stevedat.github.io/VieLotus-IM/install.sh | sh -s -- --activate
```

## Debian và Ubuntu (APT / PPA)

Chọn đúng gói theo môi trường desktop đang dùng (tránh kéo nhầm IBus lên KDE/LXQt):

- **GNOME (Ubuntu / Debian GNOME):** `sudo apt install ibus-vielotus` (gói khuyên dùng `vielotus-settings` sẽ tự cài kèm; dùng `--no-install-recommends` nếu muốn cài thuần C không GUI)
- **KDE Plasma, LXQt, Sway, Hyprland (Fcitx5):** `sudo apt install fcitx5-vielotus` (gói khuyên dùng `vielotus-settings` cài bảng cài đặt & CLI mà không kéo theo IBus)
- **XFCE, Cinnamon, MATE, Budgie:** cài `ibus-vielotus` nếu đang dùng IBus, hoặc `fcitx5-vielotus` nếu dùng Fcitx5

Dùng PPA trên Ubuntu khi phiên bản Ubuntu và kiến trúc máy có trong [Launchpad](https://launchpad.net/~stevedat/+archive/ubuntu/vielotus):

```sh
sudo add-apt-repository ppa:stevedat/vielotus
sudo apt update
sudo apt install ibus-vielotus   # GNOME / IBus
# hoặc:
sudo apt install fcitx5-vielotus # KDE Plasma / LXQt / Fcitx5
```

## Debian, Ubuntu, Mint: gói All-in-One `.deb`

Tải đúng gói `vielotus_<version>_<arch>.deb` từ bản phát hành mới nhất (`amd64` cho x86_64, `arm64` cho ARM64 — biên dịch trên Ubuntu 24.04 / glibc 2.39; với Debian 12 / Ubuntu 22.04 hãy dùng trình cài đặt tự động ở trên để tự biên dịch bản địa), rồi cài bằng APT:

```sh
version=2.1.5
arch=amd64 # dùng arm64 cho máy ARM64
sudo apt install "./vielotus_${version}_${arch}.deb"
```

APT tự xử lý các gói phụ thuộc. Bản phát hành có `checksums.sha256` để kiểm tra tệp tải xuống.

## Arch Linux và Arch ARM

`CrossPlatform/packaging/arch/PKGBUILD` biên dịch lõi C++20, plugin Fcitx5 và engine IBus bản địa theo đúng thư viện hệ thống Arch (`PKGBUILD.bin` cũng được cung cấp nếu muốn đóng gói lại từ `.deb`):

```sh
sudo pacman -S --needed base-devel cmake extra-cmake-modules git
# Kèm ít nhất một bộ khung nhập liệu:
sudo pacman -S --needed fcitx5-im  # Fcitx5, gồm frontend GTK/Qt (KDE/Hyprland/XFCE)
# hoặc
sudo pacman -S --needed ibus       # IBus (GNOME)

git clone --depth 1 https://github.com/stevedat/VieLotus-IM.git
cd VieLotus-IM/CrossPlatform/packaging/arch
makepkg -si
vielotus-settings --activate
```

## Khởi chạy và thêm bộ gõ theo từng môi trường desktop

Cài đặt gói chỉ đăng ký engine IBus và/hoặc addon Fcitx5 mà **không tự ý thay đổi bộ gõ mặc định** của hệ thống (tuân thủ chuẩn Debian Policy). Thêm **VieLotus – Telex** (hoặc **VNI**) trong phần Cài đặt Bàn phím của desktop, hoặc chạy chủ động:

```sh
vielotus-settings --activate
# Hoặc đặt VieLotus làm mặc định (khuyên dùng trên KDE/Fcitx5 để dùng chung mọi ứng dụng):
vielotus-settings --activate --set-default
```

| Môi trường Desktop | Khung IM | Lưu ý kích hoạt trên Debian / Ubuntu |
| --- | --- | --- |
| **GNOME** (Ubuntu / Debian) | IBus | Chạy `vielotus-settings --activate`, chuyển bộ gõ bằng `Super + Space`. Trên GNOME Wayland, đăng xuất rồi đăng nhập lại 1 lần nếu thanh trên cùng chưa hiện `tex` hoặc chỉ hiện `vielotus`. |
| **KDE Plasma 5 & 6** (Kubuntu / Debian) | Fcitx5 | Chạy `--activate` chỉ thêm VieLotus vào `fcitx5/profile`. Thêm `--set-default` (`vielotus-settings --activate --set-default`) để đồng thời liên kết KDE Wayland `kwinrc` (không đặt `QT_IM_MODULE=fcitx` và giữ nguyên `VirtualKeyboardEnabled=false` nếu đã tắt) hoặc cấu hình X11 `im-config` (`-w` trên 1.x / `-n` trên 0.x) cùng các biến `GTK/QT/XMODIFIERS`. Nếu cài riêng `fcitx5-vielotus`, cấu hình qua `fcitx5-configtool`. |
| **XFCE** (Xubuntu / Debian XFCE) | IBus hoặc Fcitx5 | Chạy `--activate` chỉ thêm `vielotus` vào danh sách bộ gõ hiện hành (`ibus preload-engines` hoặc `fcitx5/profile`). Thêm `--set-default` để đồng bộ X11 `im-config` (`-w` trên 1.x / `-n` trên 0.x) và `environment.d`. Đăng xuất/đăng nhập lại 1 lần sau khi đổi khung IM. |
| **Cinnamon / MATE / Budgie** (Mint / Ubuntu / Debian) | IBus hoặc Fcitx5 | Giống XFCE: `--activate` tôn trọng daemon đang chạy (`ibus-daemon` hoặc `fcitx5`) và không tạo xung đột dual-daemon. |
| **LXQt** (Lubuntu / Debian LXQt) | Fcitx5 | Khuyên dùng Fcitx5 kèm `fcitx5-frontend-qt5`/`qt6` và `gtk3`/`gtk4`; chạy `vielotus-settings --activate --set-default` rồi đăng xuất/đăng nhập lại 1 lần trên X11. |
| **Sway / Hyprland / niri / COSMIC** | Fcitx5 | Dùng Wayland `text-input-v3` qua `fcitx5`; chạy `vielotus-settings --activate --set-default` và xem đoạn cấu hình nhanh bên dưới. |

### Cấu hình nhanh 1 phút cho Hyprland, Sway, niri, COSMIC (Wayland `text-input-v3`)

Fcitx5 đã cài sẵn `zwp_input_method_v2`, `zwp_virtual_keyboard_v1` và `zwp_text_input_v3`, nên `fcitx5-vielotus` chạy thuần Wayland trên các tiling compositor mà **không cần `evdev` grab hay thêm user vào nhóm `input`**:

1. **Tự chạy Fcitx5** trong tệp cấu hình compositor (chọn đúng dòng cho compositor bạn dùng):
   ```sh
   # Hyprland (~/.config/hypr/hyprland.conf):
   exec-once = fcitx5 -d --replace

   # Sway (~/.config/sway/config):
   exec fcitx5 -d --replace

   # niri (~/.config/niri/config.kdl):
   spawn-at-startup "fcitx5" "-d" "--replace"
   ```
2. **Biến môi trường:** Giữ `XMODIFIERS=@im=fcitx` (cho app XWayland) và không ép `GTK_IM_MODULE=fcitx` / `QT_IM_MODULE=fcitx` toàn cục để app GTK4/Qt6 nói chuyện trực tiếp qua Wayland `text-input-v3`.
3. **Ứng dụng Electron & Chromium (VS Code, Cursor, Discord, Obsidian, Chrome):** Bật cờ Wayland IME để app dùng `text-input-v3` thay vì tụt về XWayland:
   ```sh
   # ~/.config/electron-flags.conf (và ~/.config/code-flags.conf cho VS Code):
   --ozone-platform-hint=auto
   --enable-wayland-ime
   --wayland-text-input-version=3
   ```
4. **Kiểm tra:** Chạy `vielotus-settings --doctor` — công cụ sẽ tự phát hiện nếu có ứng dụng Electron/Chromium đang mở bị thiếu `--enable-wayland-ime`.

Chẩn đoán môi trường bằng `vielotus-settings --doctor`. Xem [trạng thái kiểm thử Linux](TEST_STATUS.md).
