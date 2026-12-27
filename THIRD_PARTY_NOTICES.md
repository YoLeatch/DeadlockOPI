# Third-Party Notices

`DeadlockOPI` is licensed under the **MIT License**. This project intentionally
avoids copying, vendoring, or linking any `GPL-3.0` code (such as
`OptimizationLock`, `OptiLock`, `deadlock-mod-manager`, or `OptiScaler`).

## Vendored / Referenced Dependencies

1. **`nlohmann/json` v3.11.3** (`third_party/nlohmann/json.hpp`)
   - License: **MIT**
   - Copyright (c) 2013-2022 Niels Lohmann
   - Repository: https://github.com/nlohmann/json

2. **`GameTechDev/PresentMon` API v2 ABI Reference** (`src/platform/windows/PresentMonAbi.hpp`)
   - License: **MIT**
   - Copyright (c) 2017-2026 Intel Corporation
   - Repository: https://github.com/GameTechDev/PresentMon
   - Note: Loaded dynamically via `PresentMonAPI2Loader.dll` (or `PresentMon.exe` CLI fallback) when installed on the user's system.

3. **`Microsoft.Web.WebView2` SDK** (downloaded at build time in Windows CI into `third_party/webview2/`, not committed)
   - License: **BSD-3-Clause** (Microsoft Corporation)

4. **Test Fixture & Catalog Source (`SteamTracking/GameTracking-Deadlock`)**
   - `tests/fixtures/stock_gameinfo.gi` and generated `data/convar_catalog.json` are derived from Deadlock build `6965` (`SourceRevision=11368517`) public game tracking dumps for offline testing and ConVar metadata validation only. Deadlock and Source 2 are trademarks of Valve Corporation. No proprietary game assets (VPK/textures/models/shaders) are redistributed.

## Planned Permissive Dependencies (Phase 2 & Phase 3)

- `ValveResourceFormat` (MIT) — Phase 2 sidecar `opi-vpk-tool`
- `ValvePak` (MIT) — Phase 2 sidecar `opi-vpk-tool`
- `AMD FidelityFX CAS` / `NVIDIA NIS` (MIT) — Phase 3 `VK_LAYER_DEADLOCK_OPI`
- `xxHash` (BSD-2-Clause) — Phase 3 SPIR-V hashing
