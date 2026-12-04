# VieLotusIM / SenBoard — Commercial & Custom Licensing

**Copyright (c) 2026 Trần Phát Đạt (Steve Dat) `<ttd1232004@gmail.com>`**
**Effective Version:** `v2.1.0` and all subsequent releases

Beginning with **v2.1.0**, the public desktop source code of **VieLotusIM** (powering **SenBoard** / **Sen Việt** on macOS, Windows, Linux, and WebAssembly) is **dual-licensed** under:

1. **GNU General Public License v3.0 (`GPL-3.0-only`)** — see [`LICENSE`](LICENSE); **OR**
2. **VieLotus Commercial / Custom License (`LicenseRef-VieLotus-Commercial`)** — described below.

You may choose **either** license depending on how you use, embed, or distribute the software.

---

## 1. Open-Source License (`GPL-3.0-only`)

Use the software free of charge under the terms of the [GNU General Public License Version 3](LICENSE) if:

- You are an individual end user running the software on your personal or work computer;
- You are a Linux distribution maintainer packaging VieLotusIM for Debian, Ubuntu, Fedora, Arch, openSUSE, or other OSI/DFSG-compliant repositories; or
- You are developing an open-source derivative work whose complete corresponding source code is distributed under **`GPL-3.0-only`** in full compliance with the GPLv3 terms.

---

## 2. Commercial & Custom Platform License (`LicenseRef-VieLotus-Commercial`)

A separate written license from the copyright holder is **required** if you wish to use, modify, link, embed, or redistribute v2.1.0+ source code or compiled binaries in any context that does **not** comply with `GPL-3.0-only`, including:

- **Closed-source / proprietary applications** (desktop, mobile, web, or embedded) that incorporate the linguistic engine, bilingual collision arbiter, zero-underline direct-commit pipeline, or platform adapters;
- **App Store / Mobile Store distribution** (Apple App Store, Mac App Store, Google Play, Microsoft Store, or enterprise MDM stores) where platform terms conflict with GPLv3 copyleft obligations;
- **Commercial SDKs, SaaS products, or OEM hardware/firmware** bundling the engine or WASM SDK without releasing the combined work under `GPL-3.0-only`.

### Platform & OS-Vendor Collaboration Track (Apple, Microsoft, OS Vendors)

The entire VieLotusIM engine is clean-room authored by a single copyright holder (`Trần Phát Đạt`), with strict Contributor License Agreement ([`CLA.md`](CLA.md)) provenance so that intellectual property ownership remains 100% clear and auditable.

Operating system vendors and platform engineering teams (such as **Apple Inc.**, **Microsoft Corporation**, or other OS maintainers) interested in native system-level integration are invited to contact the copyright holder directly for a **Custom Platform License** — which may include **royalty-free attribution-based licensing**, technical collaboration, or commercial terms negotiated through official legal channels.

---

## 3. Scope, Historical Releases & Mobile Editions

- **Non-Retroactivity (`<= v2.0.11`):** Public releases tagged up through **`v2.0.11`** were published under the MIT License and remain available under the terms of the MIT License as originally distributed. All new commits, features, and releases from **`v2.1.0`** onward are dual-licensed under `GPL-3.0-only OR LicenseRef-VieLotus-Commercial`.
- **Proprietary Mobile Editions:** Official **SenBoard / Sen Việt** applications for **iOS, iPadOS (App Store)** and **Android (Google Play)**, along with proprietary mobile UI, cloud/backup integrations, private dictionaries, and internal diagnostic suites, are developed and distributed separately under proprietary store terms and are **not** licensed under `GPL-3.0-only`.
- **Third-Party Materials:** Third-party wordlists and assets retain their original licenses as documented in [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md) and [`CrossPlatform/packaging/debian/copyright`](CrossPlatform/packaging/debian/copyright).
- **Trademarks:** Neither `GPL-3.0-only` nor any historical MIT release grants rights to use project trademarks. See [`TRADEMARKS.md`](TRADEMARKS.md).

---

## 4. Licensing Inquiries

To request a Commercial License, OEM agreement, or OS-Vendor Custom License, please contact:

- **Copyright Holder:** Trần Phát Đạt (Steve Dat)
- **Email:** `ttd1232004@gmail.com`
- **Subject Line:** `[VieLotusIM Commercial / Platform Licensing] <Organization Name>`
