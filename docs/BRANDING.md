# SenBoard (Powered by VieLotus Engine) — Brand Kit v1.0 & Design Tokens

Quy chuẩn thiết kế và nhận diện thương hiệu thống nhất cho **SenBoard** (trước đây là **Sen Việt**, vận hành bởi lõi **VieLotus** / `VieLotusIM`) trên **6 nền tảng**: iOS, Android, macOS, Windows, Linux và Website (`https://senboard.app`).

---

## 1. Định Danh Thương Hiệu & Kỹ Thuật

* **Tên hiển thị sản phẩm (UI, Store, Website):** `SenBoard`
* **Dòng nhận diện lõi (Sub-label / About):** `Powered by VieLotus Engine` / `Vận hành bởi lõi VieLotus`
* **Ghi chú chuyển đổi:** `Formerly Sen Việt` / `Trước đây là Sen Việt`
* **Tên miền sản phẩm:** `https://senboard.app`
* **Tên kỹ thuật (giữ nguyên tương thích tuyệt đối):**
  * Apple Bundle IDs: `org.vielotus.inputmethod.VieLotusIM`, `org.vielotus.*`
  * Android Package ID: `org.vielotus.hardwarekeyboard`
  * Windows Binaries / COM: `VieLotusTIP.dll`, `VieLotusSettings.exe`, `Software\VieLotusIM`
  * Linux Binary / IDs: `vielotus`, `vielotus-settings`, `org.vielotus.VieLotus`

---

## 2. Bảng Màu Chính Thức (`SenBoard-Brand-Kit/tokens/design-tokens.json`)

| Token | Mã HEX | Mục đích sử dụng |
| :--- | :---: | :--- |
| **Charcoal Teal (Primary)** | `#0B4D43` | Màu thương hiệu chính, CTA, thanh nhấn |
| **Deep Teal** | `#073A35` | Trạng thái nhấn (hover), nền đậm |
| **Soft Mint** | `#A7E7C8` | Điểm nhấn cánh sen & accent chế độ tối |
| **Graphite** | `#2B2F33` | Văn bản phụ & bề mặt trung tính tối |
| **Off-White** | `#F8F7F2` | Nền sáng chính thức (Editorial / Mobile Canvas) |
| **Brand Ink** | `#122C2D` | Văn bản chính trên nền sáng |
| **Dark Canvas** | `#0D1917` | Nền tối sâu Obsidian Teal (iOS & Android) |

---

## 3. Đồng Bộ Tài Nguyên Từ Nguồn Duy Nhất

Toàn bộ icon, logo, Adaptive Icon (Android), Dark/Tinted Icon (iOS), `.icns` (macOS), `.ico`/MSIX tiles (Windows), hicolor icons (Linux) và web favicon/OG card (`docs/assets/`) được sinh đồng bộ từ `SenBoard-Brand-Kit/` thông qua:

```sh
python3 scripts/sync_brand_kit.py --verify
```

Website (`docs/`) phục vụ cho Cloudflare Pages (`https://senboard.app`), kèm Cloudflare Functions tại `docs/functions/api/feedback.js`.
