# fcitx5-vielotus (VieLotus for Linux & Windows)

Plugin bộ gõ **VieLotus (VieLotusIM)** dành cho hệ thống **Fcitx5**, hỗ trợ cả **Linux (Wayland & X11)** và **Windows (thông qua `fcitx5-windows` / TSF)**, mặc định Tiếng Việt Telex/VNI + Song ngữ thông minh kèm tuỳ chọn 7 ngôn ngữ Latin.

---

## 1. Kiến Trúc (Architecture)

```
[ Bàn Phím Người Dùng ]
         │
         ▼
[ Fcitx5 (Wayland/X11 trên Linux hoặc TSF trên Windows) ]
         │
         ▼
[ fcitx5-vielotus (C++ Engine Plugin) ]
         │
         ▼ (C-ABI vielotus.h)
[ libVieLotusCAPI (Pure C++20 Core Engine — Sources/VieLotusCoreWindows) ]
```

* **Core Engine**: Đồng bộ thuật toán 100% với lõi Swift 6 của macOS, biên dịch thuần C++20 không phụ thuộc Swift toolchain trên Linux/Windows (Primary regression suite: **100.00% — 9.091/9.091**; đối xứng không ngữ cảnh `ambiguous_both_sides`: **97.33% — 365/375**; bảo toàn âm tiết đường gõ duy nhất `whitelist_safe = never`: **100.00% — 182/182**, đo ngày 2026-10-19).
* **Non-invasive**: Sử dụng chuẩn `Preedit` (`TextFormatFlag::NoFlag` mặc định, có thể bật gạch chân trong cấu hình) và `CommitString` của Fcitx5, không dùng `uinput`, không giả lập phím ảo Backspace.

---

## 2. Hướng Dẫn Biên Dịch trên Linux (Ubuntu / Debian / Fedora / Arch)

### Bước 1: Cài đặt công cụ và thư viện Fcitx5
* **Ubuntu / Debian**:
  ```bash
  sudo apt install -y cmake g++ python3 extra-cmake-modules fcitx5 fcitx5-modules-dev libfcitx5core-dev libfcitx5utils-dev
  ```
* **Arch Linux**:
  ```bash
  sudo pacman -S --needed cmake gcc python extra-cmake-modules fcitx5 fcitx5-devel
  ```

### Bước 2: Biên dịch thư viện lõi `libVieLotusCAPI` (C++20)
Từ thư mục gốc của repository:
```bash
cmake -S CrossPlatform/capi-native -B build/capi-native -DCMAKE_BUILD_TYPE=Release -DVIELOTUS_INSTALL_DEV=ON
cmake --build build/capi-native -j$(nproc)
sudo cmake --install build/capi-native
```
Thư viện chia sẻ `libVieLotusCAPI.so` sẽ được biên dịch trực tiếp từ `Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp` và cài đặt vào hệ thống.

### Bước 3: Biên dịch và cài đặt Fcitx5 plugin
```bash
cd CrossPlatform/fcitx5-vielotus
mkdir build && cd build
cmake .. -DCMAKE_INSTALL_PREFIX=/usr
make -j$(nproc)
sudo make install
```

### Bước 4: Khởi động lại Fcitx5 và kích hoạt
```bash
fcitx5 -r -d
```
Mở `fcitx5-configtool`, thêm **VieLotus (Telex)** hoặc **VieLotus (VNI)** vào danh sách bộ gõ. Nếu cài lẻ `fcitx5-vielotus` trên Debian mà không cài `ibus-vielotus` (nơi chứa `vielotus-settings`), các nút chuyển mã clipboard trên khay Fcitx5 sẽ tự ẩn và nút cài đặt sẽ mở `fcitx5-configtool` nếu có. Để giữ tiếng Việt đồng bộ giữa mọi ứng dụng, đặt `ActiveByDefault=True` và `ShareInputState=All` trong `[Behavior]` của `~/.config/fcitx5/config`.

---

## 3. Hướng Dẫn Biên Dịch trên Windows (`fcitx5-windows`)

1. Cài đặt môi trường `MSYS2` / `MinGW-w64` hoặc `MSVC Clang`.
2. Biên dịch lõi `VieLotusCAPI` (C++20) bằng CMake:
   ```cmd
   cmake -S CrossPlatform/capi-native -B build/capi-native -G "Ninja" -DCMAKE_BUILD_TYPE=Release
   cmake --build build/capi-native
   ```
   Tạo ra `libVieLotusCAPI.dll` / `VieLotusCAPI.dll`.
3. Biên dịch addon Fcitx5 với `fcitx5-windows` SDK:
   ```cmd
   cmake -B build -G "Ninja" -DCMAKE_PREFIX_PATH="C:/path/to/fcitx5-windows-sdk"
   cmake --build build --config Release
   ```
4. Copy `vielotus.dll` và `VieLotusCAPI.dll` vào thư mục `fcitx5/lib/fcitx5/` của Fcitx5-Windows.
