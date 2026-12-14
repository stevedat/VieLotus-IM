# SenBoard (VieLotusIM)

<p align="center"><a href="README.md">English</a> · <strong>Tiếng Việt</strong></p>

**SenBoard** (trước đây là Sen Việt, vận hành bởi **lõi VieLotus**) — bộ gõ tiếng Việt & đa ngôn ngữ thuần bản địa cho macOS, Windows và Linux (**v2.1.4** · [senboard.app](https://senboard.app)).

Kho này có engine Swift và lớp InputMethodKit cho macOS, cùng engine C++20, lớp tích hợp cho Windows/Linux và SDK WebAssembly `wasm32` độc lập. Ứng dụng iOS và Android được phân phối riêng; mã nguồn ứng dụng không nằm trong kho này.

## Điểm mới trong v2.1.4

- **Giao diện Cài đặt Grouped Native Inspector đồng nhất (macOS, Windows & Linux):** Thiết kế lại cả 3 cửa sổ Cài đặt desktop theo cùng phong cách Lotus Emerald gọn sạch, phân nhóm bằng đường viền mảnh, chuẩn hoá kích thước cửa sổ GTK3 Linux (`686×566`) và tinh gọn menu/thanh công cụ.
- **Đồng nhất lõi gõ `d → đ` trễ cho âm tiết mở (`d...d`) trên Swift & C++20:** Khi tắt Song ngữ hỗ trợ đầy đủ `dud → đu`, `dod → đo`, `did → đi`, `ded → đe`, `dusd → đú`, hoàn tác `dudd → dud`; khi bật Song ngữ vẫn giữ nguyên tiếng Anh (`deed`, `dood`, `didnt`, `disdain`) đồng thời hỗ trợ âm tiết Việt đã có dấu/mũ rõ ràng (`dasd → đá`, `dieeufd → điều`).
- **Tăng cường ổn định chạy bền, ngủ đông & đồng bộ gõ tắt `.txt` UniKey/EVKey:** Giới hạn bộ nhớ đệm & làm sạch khi thức giấc (`NSWorkspace` macOS), đồng hồ `CLOCK_BOOTTIME` khi suspend/hibernate trên Linux, lớp bảo vệ game toàn màn hình Windows TSF, cùng nhập/xuất macro `.txt` trên cả 3 HĐH ([`docs/QA_ENDURANCE_REPORT.md`](docs/QA_ENDURANCE_REPORT.md)).
- **Đầy đủ tính năng 3 nền tảng:** 8 ngôn ngữ gõ offline (`VI / EN / ES / PT / FR / DE / ID / IT`), 15 ngôn ngữ giao diện (gồm RTL tiếng Ả Rập trên Windows), thiết lập nâng cao Tiếng Việt (kiểu dấu mới/cũ & Telex mở rộng `w`) và bảo toàn bàn phím vật lý JIS/Hàn/Trung/Châu Âu.

## Nền tảng

| Nền tảng | Mã nguồn trong kho | Tải ứng dụng |
| --- | --- | --- |
| macOS | Engine Swift và lớp InputMethodKit | [Bản phát hành mới nhất](https://github.com/stevedat/VieLotus-IM/releases/latest) · `brew install --cask stevedat/tap/vielotusim` |
| Windows | Engine C++20 và lớp TSF | [Bản phát hành mới nhất](https://github.com/stevedat/VieLotus-IM/releases/latest) · [Microsoft Store](https://apps.microsoft.com/detail/9PF5K64GXXSH) |
| Linux | Engine C++20, IBus/Fcitx5 và gói Debian | [Cài trên Linux](docs/INSTALL_LINUX.vi.md) · [Bản phát hành mới nhất](https://github.com/stevedat/VieLotus-IM/releases/latest) |
| Web (WASM) | SDK C++20 `wasm32` độc lập ([`CrossPlatform/wasm-sdk`](CrossPlatform/wasm-sdk/)) | [Gõ thử trực tuyến](https://stevedat.github.io/VieLotus-IM/try/) |
| iOS/iPadOS | Không có mã nguồn ứng dụng trong kho | [App Store](https://apps.apple.com/us/app/sen-vi%E1%BB%87t/id6821782799) |
| Android | Không có mã nguồn ứng dụng trong kho | [Google Play](https://play.google.com/store/apps/details?id=org.vielotus.hardwarekeyboard) |

## Tiến độ phân phối mã nguồn mở

| Hệ sinh thái | Trạng thái hiện tại | Kênh phân phối & theo dõi |
| :--- | :--- | :--- |
| **Debian** | Đã vào `testing` (`forky`, `2.0.8-1`) & `unstable` (`sid`, `2.0.13-1`); đã sẵn sàng `2.1.4-1` | [Debian Tracker](https://tracker.debian.org/pkg/vielotus) · [ITP #1152533](https://bugs.debian.org/1152533) |
| **Ubuntu** | Đã vào kho chính thức `tenacious` (26.10: `2.0.8-1` Release, `2.0.13-1` Proposed) + PPA cho bản LTS | [Ubuntu Archive](https://launchpad.net/ubuntu/+source/vielotus) · [PPA](https://launchpad.net/~stevedat/+archive/ubuntu/vielotus) · [`language-selector` LP #2172577](https://bugs.launchpad.net/ubuntu/+source/language-selector/+bug/2172577) |
| **Fedora** | Đã gửi duyệt gói chính thức (`NEW`); Copr hoạt động (`F43–F45` & `Rawhide`, `x86_64`/`aarch64`) | [Bugzilla #2595314](https://bugzilla.redhat.com/show_bug.cgi?id=2595314) · [Copr `stevedat/vielotus`](https://copr.fedorainfracloud.org/coprs/stevedat/vielotus/) |
| **Arch Linux** | `PKGBUILD` biên dịch từ mã nguồn đã kiểm chứng trên CI (`makepkg` + KDE/GNOME Wayland) | [`CrossPlatform/packaging/arch`](CrossPlatform/packaging/arch/) |
| **macOS (Homebrew)** | Cask ký số Developer ID & Apple Notarized đang hoạt động (`v2.1.4`) | [`stevedat/homebrew-tap`](https://github.com/stevedat/homebrew-tap) (`brew install --cask stevedat/tap/vielotusim`) |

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

## Kết quả benchmark

Đo ngày 14/12/2026 trên source snapshot `v2.1.4` đi kèm README bằng `swift run VieLotusCLI --benchmark --json` (và bộ kiểm thử C++20 `VieLotusWinEngineLab`):

| Chỉ số | Swift CLI | Engine C++20 Desktop |
| --- | ---: | ---: |
| Bộ hồi quy chính | 9.091 / 9.091 (100,00%) | 9.091 / 9.091 (100,00%) |
| Va chạm song ngữ không ngữ cảnh (`ambiguous_both_sides`) | 362 / 369 (98,10%) | 369 / 369 (100,00%) |
| Đường gõ tiếng Việt duy nhất (`whitelist_safe = never`) | 179 / 179 (100,00%) | 179 / 179 (100,00%) |

Đây là kết quả của bộ kiểm thử hồi quy, không có nghĩa bộ gõ không lỗi trong mọi ứng dụng hoặc thiết bị. Xem điều kiện đo tại [`docs/BENCHMARK_REPORT.md`](docs/BENCHMARK_REPORT.md).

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

## Quyền riêng tư

Mọi thao tác gõ được xử lý 100% cục bộ ngoại tuyến, không thu thập dữ liệu phím bấm. Trình cập nhật theo yêu cầu trên macOS và Windows chỉ kết nối `senboard.app` (dự phòng GitHub Releases) và đối chiếu SHA-256 khi người dùng chủ động kiểm tra; biểu mẫu phản hồi tuỳ chọn mở `senboard.app/feedback`. Xem [`PRIVACY.md`](PRIVACY.md).

## Giấy phép

Mã nguồn của dự án trong kho này áp dụng **giấy phép kép (Dual-License)**:

- **[GNU General Public License v3.0 (`GPL-3.0-only`)](LICENSE)** — bất kỳ ai cũng có thể sử dụng, sửa đổi và phân phối lại phần mềm cho mọi mục đích theo điều khoản `GPL-3.0-only`; **hoặc**
- **[Giấy phép Thương mại / Nền tảng riêng (`LICENSE-COMMERCIAL.md`)](LICENSE-COMMERCIAL.md)** (`LicenseRef-VieLotus-Commercial`) — lựa chọn thay thế tuỳ chọn cho các bên không muốn áp dụng nghĩa vụ của `GPL-3.0-only` (ví dụ: phân phối lại dạng mã nguồn đóng không công bố mã nguồn tương ứng, điều khoản kho ứng dụng không tương thích GPLv3, OEM hoặc thoả thuận với hãng hệ điều hành).

Thành phần bên thứ ba giữ nguyên điều khoản trong [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md) và tệp bản quyền Debian. Tên thương hiệu và logo được bảo hộ theo [`TRADEMARKS.md`](TRADEMARKS.md); mọi Pull Request bên ngoài cần xác nhận [`CLA.md`](CLA.md) (xem [`CONTRIBUTING.md`](CONTRIBUTING.md)). Ứng dụng iOS và Android phân phối riêng, không thuộc kho này và không nằm trong phạm vi `GPL-3.0-only`.

## Liên kết

- [Kiến trúc](docs/ARCHITECTURE.md)
- [Đóng góp ngược dòng](docs/ECOSYSTEM_CONTRIBUTIONS.vi.md)
- [Chính sách quyền riêng tư](PRIVACY.md)
- [Lịch sử phát hành](https://github.com/stevedat/VieLotus-IM/releases)
- [Báo lỗi](https://github.com/stevedat/VieLotus-IM/issues)
