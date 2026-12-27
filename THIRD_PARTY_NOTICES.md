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

5. **`ValveResourceFormat` v20.1.7467** (`tools/opi-vpk-tool`, NuGet)
   - License: **MIT**
   - Repository: https://github.com/ValveResourceFormat/ValveResourceFormat
   - Also provides the MIT-licensed binary test fixtures (`.vtex_c`, `.vmdl_c`, `.vpcf_c`, `.vcss_c`) under `tools/opi-vpk-tool/tests/DeadlockOPI.VpkTool.Tests/Fixtures/`.

6. **`ValvePak` v7.2.0.221** (`tools/opi-vpk-tool`, NuGet)
   - License: **MIT**
   - Repository: https://github.com/ValveResourceFormat/ValvePak

7. **`SkiaSharp` v4.151.1** (transitive NuGet dependency of `ValveResourceFormat`)
   - License: **MIT**
   - Repository: https://github.com/mono/SkiaSharp

8. **`ValveKeyValue` v0.70.0.499** (transitive NuGet dependency of `ValveResourceFormat`)
   - License: **MIT**
   - Repository: https://github.com/ValveResourceFormat/ValveKeyValue

9. **`xUnit` v2.9.3** (test-only NuGet dependency in `tools/opi-vpk-tool/tests/`)
   - License: **Apache-2.0**
   - Repository: https://github.com/xunit/xunit

10. **`KhronosGroup/Vulkan-Headers` v1.3.275** (`third_party/vulkan/include/`)
    - License: **Apache-2.0**
    - Repository: https://github.com/KhronosGroup/Vulkan-Headers
    - Note: Minimal core C headers (`vulkan.h`, `vulkan_core.h`, `vk_layer.h`, `vk_platform.h`, `vk_icd.h`, `vk_video/*.h`) vendored for zero-SDK builds of `VK_LAYER_DEADLOCK_OPI`.

11. **`Cyan4973/xxHash` v0.8.2** (`third_party/xxhash/xxhash.h`)
    - License: **BSD-2-Clause**
    - Repository: https://github.com/Cyan4973/xxHash
    - Used in header-only `XXH_INLINE_ALL` mode for `XXH3-64` SPIR-V/DXBC shader hashing.

## Planned Permissive Dependencies (Phase 3 Follow-Up)

- `AMD FidelityFX CAS` / `NVIDIA NIS` (MIT) — optional spatial sharpening shaders for DRS scaling in Windows gameplay validation (`EXP-M11`/`EXP-M12`)
