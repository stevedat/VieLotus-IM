<p align="center">
  <img src="docs/assets/mark-color.svg" alt="SenBoard" width="64" height="64" />
</p>

<h1 align="center">SenBoard (VieLotusIM)</h1>

<p align="center">
  <strong>Bộ gõ tiếng Việt &amp; đa ngôn ngữ thuần bản địa cho macOS, Windows và Linux</strong><br />
  Song ngữ Anh–Việt tự động không cần đổi bộ gõ · Không cần quyền Accessibility trên macOS · 100% ngoại tuyến
</p>

<p align="center">
  <a href="README.md">English</a> · <strong>Tiếng Việt</strong>
</p>

<p align="center">
  <a href="https://stevedat.github.io/VieLotus-IM/try/"><strong>Gõ thử ngay 5 giây (WASM)</strong></a> ·
  <a href="https://github.com/stevedat/VieLotus-IM/releases/latest"><strong>Tải bản v2.1.8</strong></a> ·
  <a href="https://github.com/stevedat/VieLotus-IM/issues/new?template=wrong_word.yml"><strong>Báo từ gõ sai</strong></a> ·
  <a href="https://github.com/stevedat/VieLotus-IM/discussions"><strong>Thảo luận</strong></a> ·
  <a href="https://senboard.app"><strong>senboard.app</strong></a>
</p>

<p align="center">
  <img src="docs/assets/showcase/mac-ghostty.png" alt="SenBoard gõ lẫn tiếng Việt và lệnh code mượt mà trong Ghostty terminal trên macOS bằng Pure InputMethodKit" width="820" />
</p>

**SenBoard** (trước đây là Sen Việt, vận hành bởi **lõi VieLotus**) là bộ gõ tiếng Việt & đa ngôn ngữ thuần bản địa (**v2.1.8**). Kho mã nguồn này gồm engine Swift và lớp `InputMethodKit` cho macOS, cùng engine C++20, lớp tích hợp Windows/Linux và SDK WebAssembly `wasm32` độc lập. Ứng dụng iOS và Android được phân phối riêng; mã nguồn ứng dụng không nằm trong kho này.

## Vì sao chọn SenBoard?

- **Thuần Việt mặc định + Song ngữ thông minh bật 1 chạm:** Khởi đầu ở chế độ Telex/VNI thuần Việt ổn định; bật **Song ngữ thông minh** bất cứ lúc nào ngay từ thanh Menu / khay hệ thống hoặc Cài đặt để gõ liền mạch tiếng Việt xen kẽ tiếng Anh, tên biến code và lệnh terminal (`same as` vs `chi á`, `git commit -m "fix: không nuốt chữ"`, `download` vs `đồng`), đã kiểm chứng trên bộ 9.091 ca hồi quy mở kèm vế va chạm không ngữ cảnh.
- **Thuần giao thức bản địa — 0 cần quyền Accessibility / không keylogger:** Dùng `InputMethodKit` chính thống trên macOS (không `CGEventTap`, không xin quyền Trợ năng — an toàn tuyệt đối trên máy công ty/MDM), Windows `TSF` chính chủ (x64 & ARM64X, chữ ký Microsoft Store) và `IBus` / `Fcitx5` thuần trên Linux (Wayland & X11).
- **Ổn định trên Terminal, IDE và trình duyệt:** Cơ chế Direct Replacement chuẩn UTF-16 trên macOS và xác minh gửi phím khép kín trên Linux giúp Ghostty, Kitty, Alacritty, VS Code, Cursor, Chrome và Spotlight không bị nuốt chữ hay nhảy con trỏ.
- **100% ngoại tuyến & minh bạch:** Không thu thập phím bấm, giấy phép kép (`GPL-3.0-only` hoặc Thương mại), bộ cài có mã kiểm SHA-256 và trang [gõ thử WebAssembly (`/try/`)](https://stevedat.github.io/VieLotus-IM/try/) chạy ngay trên trình duyệt.

## Tải về & cài đặt

| Nền tảng | Cài đặt / Tải xuống | Mã nguồn trong kho |
| --- | --- | --- |
| **macOS** (13+, Apple Silicon & Intel) | `brew install --cask stevedat/tap/vielotusim` · [VieLotusIM.pkg (Bản mới nhất)](https://github.com/stevedat/VieLotus-IM/releases/latest) | Engine Swift & lớp `InputMethodKit` |
| **Windows** (10 / 11, x64 & ARM64X) | [Microsoft Store](https://apps.microsoft.com/detail/9PF5K64GXXSH) · [Bộ cài `.exe` ngoại tuyến](https://github.com/stevedat/VieLotus-IM/releases/latest) | Engine C++20 & lớp `TSF` |
| **Linux** (Debian, Ubuntu, Fedora, Arch) | [Hướng dẫn cài Linux](docs/INSTALL_LINUX.vi.md) · [Gói `.deb` All-in-One](https://github.com/stevedat/VieLotus-IM/releases/latest) | Engine C++20, `IBus`/`Fcitx5` & gói distro |
| **Web (WASM)** | [Gõ thử trực tuyến — không cần cài](https://stevedat.github.io/VieLotus-IM/try/) | SDK C++20 `wasm32` độc lập ([`CrossPlatform/wasm-sdk`](CrossPlatform/wasm-sdk/)) |
| **iOS / iPadOS** | [App Store](https://apps.apple.com/us/app/sen-vi%E1%BB%87t/id6821782799) | Phân phối riêng (mã nguồn không nằm trong kho) |
| **Android** | [Google Play](https://play.google.com/store/apps/details?id=org.vielotus.hardwarekeyboard) | Phân phối riêng (mã nguồn không nằm trong kho) |

## Gặp từ gõ sai hoặc lỗi trong một ứng dụng?

Mọi báo cáo thực tế đều giúp bộ gõ chính xác hơn — các ca biên xác nhận sẽ được thêm trực tiếp vào bộ kiểm thử hồi quy mở:

- **[Báo từ gõ sai / va chạm Anh–Việt](https://github.com/stevedat/VieLotus-IM/issues/new?template=wrong_word.yml)** *(chỉ mất 15 giây — hoặc gõ thử & báo ngay 1 click trên [`/try/`](https://stevedat.github.io/VieLotus-IM/try/))*
- **[Báo lỗi tương thích ứng dụng hoặc nhảy con trỏ](https://github.com/stevedat/VieLotus-IM/issues/new?template=app_bug.yml)** *(Chrome, VS Code, Ghostty, Zalo, Word, Wayland...)*
- **[Đề xuất tính năng](https://github.com/stevedat/VieLotus-IM/issues/new?template=feature_request.yml)** · **[Thảo luận cộng đồng](https://github.com/stevedat/VieLotus-IM/discussions)** · **[Góp ý kín (không cần tài khoản GitHub)](https://senboard.app/feedback)**

## Kết quả benchmark

Đo ngày 26/12/2026 trên source snapshot `v2.1.8` đi kèm README bằng `swift run VieLotusCLI --benchmark --json` (và bộ kiểm thử C++20 `VieLotusWinEngineLab`):

| Chỉ số | Swift CLI | Engine C++20 Desktop |
| --- | ---: | ---: |
| Bộ hồi quy chính | 9.091 / 9.091 (100,00%) | 9.091 / 9.091 (100,00%) |
| Va chạm song ngữ không ngữ cảnh (`ambiguous_both_sides`) | 362 / 369 (98,10%) | 369 / 369 (100,00%) |
| Đường gõ tiếng Việt duy nhất (`whitelist_safe = never`) | 179 / 179 (100,00%) | 179 / 179 (100,00%) |

Đây là kết quả của bộ kiểm thử hồi quy, không có nghĩa bộ gõ không lỗi trong mọi ứng dụng hoặc thiết bị. Xem điều kiện đo tại [`docs/BENCHMARK_REPORT.md`](docs/BENCHMARK_REPORT.md).

## Tiến độ phân phối mã nguồn mở

| Hệ sinh thái | Trạng thái hiện tại | Kênh phân phối & theo dõi |
| :--- | :--- | :--- |
| **Debian** | Đã vào `testing` (`forky`, `2.0.8-1`) & `unstable` (`sid`, `2.0.13-1`); đã nộp `2.1.5+dfsg-1` lên Mentors | [Debian Tracker](https://tracker.debian.org/pkg/vielotus) · [Mentors](https://mentors.debian.net/package/vielotus/) · [ITP #1152533](https://bugs.debian.org/1152533) |
| **Ubuntu** | Đã vào kho chính thức `tenacious` (26.10: `2.0.13-1` Release) + PPA cho bản LTS | [Ubuntu Archive](https://launchpad.net/ubuntu/+source/vielotus) · [PPA](https://launchpad.net/~stevedat/+archive/ubuntu/vielotus) · [`language-selector` LP #2172577](https://bugs.launchpad.net/ubuntu/+source/language-selector/+bug/2172577) |
| **Fedora** | Đã gửi duyệt gói chính thức (`NEW`); Copr hoạt động (`F43–F45` & `Rawhide`, `x86_64`/`aarch64`) | [Bugzilla #2595314](https://bugzilla.redhat.com/show_bug.cgi?id=2595314) · [Copr `stevedat/vielotus`](https://copr.fedorainfracloud.org/coprs/stevedat/vielotus/) |
| **Arch Linux** | `PKGBUILD` biên dịch từ mã nguồn đã kiểm chứng trên CI (`makepkg` + KDE/GNOME Wayland) | [`CrossPlatform/packaging/arch`](CrossPlatform/packaging/arch/) |
| **macOS (Homebrew)** | Cask ký số Developer ID & Apple Notarized (`v2.1.8`) | [`stevedat/homebrew-tap`](https://github.com/stevedat/homebrew-tap) (`brew install --cask stevedat/tap/vielotusim`) |

## Đóng góp ngược dòng (Upstream)

Các bản vá lỗi biên, kiểm thử đơn vị và đóng gói gửi về các dự án mã nguồn mở cùng hệ sinh thái (sổ cái đầy đủ tại [`docs/ECOSYSTEM_CONTRIBUTIONS.vi.md`](docs/ECOSYSTEM_CONTRIBUTIONS.vi.md)):

| Dự án & Người duy trì | PR & Trạng thái trực tiếp | Lỗi / Ca biên kỹ thuật đóng góp |
| :--- | :--- | :--- |
| **[VietTelex](https://github.com/ptrinh/viettelex)** · Phil Trịnh ([@ptrinh](https://github.com/ptrinh)) | [![#133](https://img.shields.io/github/pulls/detail/state/ptrinh/viettelex/133?label=%23133)](https://github.com/ptrinh/viettelex/pull/133) [![#164](https://img.shields.io/github/pulls/detail/state/ptrinh/viettelex/164?label=%23164)](https://github.com/ptrinh/viettelex/pull/164) | Tách âm tiết nối tiếp `V-C-V` sau âm tiết có dấu (`dduowcj+u`); giữ `aa`/`ee` kéo dài sau `ư`/`ơ` (`uwfaaa` → `ừaaa`, `owfaaa` → `ờaaa`). |
| **[UVie](https://github.com/uvie-project/uvie-rs)** · UVie Project ([@uvie-project](https://github.com/uvie-project)) | [![uvie-rs #20](https://img.shields.io/github/pulls/detail/state/uvie-project/uvie-rs/20?label=uvie-rs%20%2320)](https://github.com/uvie-project/uvie-rs/pull/20) [![uvie-mac #25](https://img.shields.io/github/pulls/detail/state/uvie-project/uvie-mac/25?label=uvie-mac%20%2325)](https://github.com/uvie-project/uvie-mac/pull/25) | Xử lý FSM lõi Rust khi nối nguyên âm sau âm tiết đóng (`dduowcj+u`) và đồng bộ vùng đệm `IMKInputController` trên macOS. |
| **[Ngó Sen](https://github.com/ngosen/ngosen)** · Nguyễn Phi ([@nguyenphivn](https://github.com/nguyenphivn)) | [![#764](https://img.shields.io/github/pulls/detail/state/ngosen/ngosen/764?label=%23764)](https://github.com/ngosen/ngosen/pull/764) [![#768](https://img.shields.io/github/pulls/detail/state/ngosen/ngosen/768?label=%23768)](https://github.com/ngosen/ngosen/pull/768) | Hiển thị ngay tiền tố ngoài từ điển trên preedit (`rose`, giữ `khuỷu`); giữ nguyên từ kéo dài khi nhấn `Space` (`uwfaaa` → `ừaaa `, `owfaaa` → `ờaaa `). |
| **[fcitx5-lotus](https://github.com/LotusInputMethod/fcitx5-lotus)** · Nguyễn Hoàng Kỳ ([@nhktmdzhg](https://github.com/nhktmdzhg)) | [![#697](https://img.shields.io/github/pulls/detail/state/LotusInputMethod/fcitx5-lotus/697?label=%23697)](https://github.com/LotusInputMethod/fcitx5-lotus/pull/697) [![#698](https://img.shields.io/github/pulls/detail/state/LotusInputMethod/fcitx5-lotus/698?label=%23698)](https://github.com/LotusInputMethod/fcitx5-lotus/pull/698) | Khôi phục từ phi Việt trước chữ số ở chế độ Macro (`test123`, giữ `k8s`); giữ `a`/`e` kéo dài sau `ư`/`ơ` (`uwfaaa` → `ừaaa`, giữ `owe`/`twee`). |
| **[XKey](https://github.com/xmannv/xkey)** · [@xmannv](https://github.com/xmannv) | [![#338](https://img.shields.io/github/pulls/detail/state/xmannv/xkey/338?label=%23338)](https://github.com/xmannv/xkey/pull/338) | Giữ nguyên âm tiết hoàn chỉnh có móc/trăng khi dư `w` cuối từ và khi xóa lùi (`dduowcjw` → `đượcw`, `⌫` → `được`). |
| **[Vikey](https://github.com/tonyminibot/Vikey)** · [@tonyminibot](https://github.com/tonyminibot) | [![#126](https://img.shields.io/github/pulls/detail/state/tonyminibot/Vikey/126?label=%23126)](https://github.com/tonyminibot/Vikey/pull/126) | Bảo toàn âm tiết móc/trăng khi dư `w` cuối từ và giữ đủ hai chữ `w` khi hoàn nguyên từ tiếng Anh (`awkward`). |
| **Gói HĐH, báo cáo & đặc tả mở** | [Ubuntu LP #2172577](https://bugs.launchpad.net/ubuntu/+source/language-selector/+bug/2172577) · [`typing-modes.yml`](Resources/typing-modes.yml) | Bản vá `.debdiff` đăng ký `im:vi` cho Ubuntu `language-selector`; quy tắc `Bundle ID` macOS và báo cáo kỹ thuật ([`phuongtai/ViKey#1`](https://github.com/phuongtai/ViKey/issues/1), [`tr-nam/rustype#1`](https://github.com/tr-nam/rustype/issues/1)). |

## Điểm mới trong v2.1.8

- **Lưu bền vững Telex ↔ VNI trong AppContainer / UWP trên Windows:** Bổ sung lệnh COM Broker on-demand (`SetInputMethodTelex` / `SetInputMethodVni`, DISPID `13`/`14`) ghi đồng bộ vào Registry trên STA thread để chuyển đổi Telex ↔ VNI ngay từ menu Taskbar khi đang gõ trong ứng dụng UWP sandbox/Low-IL không bị mất sau khi khởi động lại, vẫn giữ kiến trúc 0 tiến trình nền.
- **Chống xung đột bộ gõ Windows (4 lớp) & UX Taskbar:** Bổ sung 3 chế độ xử lý xung đột bộ gõ nền (`Warn` mặc định, `Auto-Yield`, `Ignore`) trong Cài đặt → Nâng cao cho UniKey/EVKey/OpenKey/GoTiengViet… (kể cả bản portable đổi tên), kiểm tra mục khởi động `Run`/`.lnk`, đóng an toàn qua UAC tường minh (`--close-conflicts-elevated`) cho tiến trình Admin, và guard AppContainer/Low-IL; bấm chuột trái ô `[VI]`/`[EN]` trên Taskbar mở thẳng menu SenBoard như macOS; thêm UTF-8 BOM cho `VieLotus-Setup.iss` (sửa lỗi hiển thị tiếng Việt Publisher) và `--check-conflicts` sau cài đặt (`skipifsilent`).
- **Đồng nhất xử lý gõ & sửa lỗi ca biên 3 nền tảng:** Bổ sung phục hồi dấu sau `Space` + ký tự lạc (`thaay + Space + s + BS + BS + s → thấy`, VNI `thay6 + Space + 1 + BS + BS + 1 → thấy`), phân biệt hậu tố Việt thiếu móc với từ tiếng Anh (`down + Space + BS + s → downs`, `nguoif + Space + BS + w → người`), đồng bộ ngữ cảnh từ mượn trung tính (`check email conf → check email còn`, `gui email bans → gui email bán`) và ngang `đ` đảo thứ tự (`duodcwj → được`) trên cả Swift 6 và C++20.
- **Tối ưu menu nhanh & kiểm thử chịu tải:** Đưa công tắc `Song ngữ thông minh` lên ngay dưới `Đổi ngôn ngữ tiếp theo` (trên `Telex`/`VNI`, chỉ hiện khi ở Tiếng Việt) đồng bộ trên macOS, Windows và Linux IBus/Fcitx5; gia cố che mặt nạ SecureInput `loginwindow` & nhận diện `com.officecommun.search` trên macOS, làm sạch cache surrounding `vl_sur_cache_clear` trên Linux và đo RSS Working Set thực tế bằng `K32GetProcessMemoryInfo` trên Windows.

## Biên dịch và kiểm chứng

Yêu cầu: macOS 13 trở lên và bộ công cụ Swift 6.

```sh
swift test
swift run VieLotusCLI --benchmark
swift build --product VieLotusIM
./scripts/build_imk.sh
```

SwiftPM biên dịch từ source có trong kho, không tải engine nhị phân riêng. Package dùng chế độ ngôn ngữ Swift 5 để tương thích mã nguồn.

Hướng dẫn build Linux và Windows nằm trong [`CrossPlatform`](CrossPlatform/). Tệp đóng gói Debian ở [`CrossPlatform/packaging/debian`](CrossPlatform/packaging/debian/).

## Trạng thái kiểm thử

CI kiểm chứng đầy đủ 6 nền tảng desktop sau mỗi lần push: macOS (unit test + benchmark Swift + build IMK), Windows MSVC (bộ 9.091 ca + TSF lifecycle + trình cài đặt x64/ARM64X), Ubuntu 24.04 (IBus/Fcitx5 trong GTK3/Qt5), Debian Unstable (`dpkg-buildpackage`, `lintian`, `autopkgtest`), Arch Linux (`makepkg` + KDE/GNOME Wayland) và WebAssembly `wasm32` (cổng 9.091 ca). Xem thêm [trạng thái kiểm thử](docs/TEST_STATUS.md) và [danh sách kiểm tra ứng dụng macOS](docs/FIELD_TEST_CHECKLIST.md).

## Quyền riêng tư

Mọi thao tác gõ được xử lý 100% cục bộ ngoại tuyến, không thu thập dữ liệu phím bấm. Trình cập nhật theo yêu cầu trên macOS và Windows chỉ kết nối `senboard.app` (dự phòng GitHub Releases) và đối chiếu SHA-256 khi người dùng chủ động kiểm tra; biểu mẫu phản hồi tuỳ chọn mở `senboard.app/feedback`. Xem [`PRIVACY.md`](PRIVACY.md).

## Giấy phép

Mã nguồn của dự án trong kho này áp dụng **giấy phép kép (Dual-License)**:

- **[GNU General Public License v3.0 (`GPL-3.0-only`)](LICENSE)** — bất kỳ ai cũng có thể sử dụng, sửa đổi và phân phối lại phần mềm cho mọi mục đích theo điều khoản `GPL-3.0-only`; **hoặc**
- **[Giấy phép Thương mại / Nền tảng riêng (`LICENSE-COMMERCIAL.md`)](LICENSE-COMMERCIAL.md)** (`LicenseRef-VieLotus-Commercial`) — lựa chọn thay thế tuỳ chọn cho các bên không muốn áp dụng nghĩa vụ của `GPL-3.0-only` (ví dụ: phân phối lại dạng mã nguồn đóng không công bố mã nguồn tương ứng, điều khoản kho ứng dụng không tương thích GPLv3, OEM hoặc thoả thuận với hãng hệ điều hành).

Thành phần bên thứ ba giữ nguyên điều khoản trong [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md) và tệp bản quyền Debian. Tên thương hiệu và logo được bảo hộ theo [`TRADEMARKS.md`](TRADEMARKS.md); mọi Pull Request bên ngoài cần xác nhận [`CLA.md`](CLA.md) (xem [`CONTRIBUTING.md`](CONTRIBUTING.md)). Ứng dụng iOS và Android phân phối riêng, không thuộc kho này và không nằm trong phạm vi `GPL-3.0-only`.

## Liên kết

- [Kiến trúc](docs/ARCHITECTURE.md)
- [Nhật ký thay đổi](docs/CHANGELOG.md)
- [Đóng góp ngược dòng](docs/ECOSYSTEM_CONTRIBUTIONS.vi.md)
- [Chính sách quyền riêng tư](PRIVACY.md)
- [Lịch sử phát hành](https://github.com/stevedat/VieLotus-IM/releases)
- [Báo lỗi](https://github.com/stevedat/VieLotus-IM/issues) · [Thảo luận](https://github.com/stevedat/VieLotus-IM/discussions)
