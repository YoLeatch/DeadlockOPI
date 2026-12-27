# DeadlockOPI

Otimizador standalone, modular e orientado a evidências para **Deadlock (Source 2)** — focado em PCs fracos (**Perfil A:** iGPU / 2–4 GB VRAM, **Perfil B:** CPU antiga / 2–4 cores / DDR3–4, **Perfil C:** PC médio com quedas de `1% low` em teamfights 6v6 e degradação após 25–45 min).

> **Licença:** MIT (`LICENSE`) · **Caminho Arquitetural:** **Caminho B — Modular Híbrido** (`docs/specs/00-MASTER-ARCHITECTURE.md`) · **Postura:** **100% Zero-Injection por padrão (Tier 0/1)** e **Fair-Play estrito**.

## Status do Projeto — Fase 1 (MVP) + Fase 2 (Tier 2 Smart Local VPK) + Fase 3 (Tier 3 Vulkan Layer)

Implementação concluída:
- **`opi_core` (`src/core/`, C++20 puro multiplataforma):**
  - `Kv1AstPatcher`: parser/serializer CST lossless para KV1 + **3-Way Merge** semântico (`gameinfo.gi`, `video.txt`, `machine_convars.vcfg`, `localconfig.vdf`, `libraryfolders.vdf`, `appmanifest_1422450.acf`).
  - `ConVarCatalog`: catálogo gerado do dump real **build `6965`** (`SourceRevision=11368517`) + `fairplay_policy.json` (bloqueio de `UnverifiedPGI`, `HARD_DENY`, `cheat`, `gameinfo_cannot_override`, placebos Source 1 e roteamento `archive → machine_convars.vcfg` / `setting.* → video.txt`).
  - `SnapshotTx`: transações **WAL** com SHA-256, escrita atômica, auto-recovery de `journal.json`, detecção de `PATCH_DETECTED` / `USER_DRIFT` / `DMM_CONFLICT` e restauração Vanilla em 1 clique.
  - `HardwareProfile` + `BackendSelector` + `CpuTopologyPlanner`: recomendação determinística para Perfis A/B/C, `-dx11` default, *hard-block* de `-vulkan` em Intel Arc, `VK_ICD_FILENAMES=none` escopado para `amdvlk64.dll`, e pinning *soft* CCD/V-Cache/P-core (desativado automaticamente em CPUs `≤ 4` cores).
  - `TelemetryModel` + `BottleneckClassifier` + `BenchmarkHarness`: parser PresentMon v2 CSV (`1% low avg` & `integral`, P95/P99), 7 classes de gargalo (incluindo `PROGRESSIVE_UI_DECAY` Min 5 → Min 35 e invalidador `THERMAL_POWER_LIMITED`), harness `.dem` (3 modos), gate `2×noise_floor` e confirmação **ABBA**.
  - `VpkSidecarClient`: construtor de argumentos para `opi-vpk-tool`, parser de progresso JSONL (`stage`/`entry`/`summary`), parser/validação de frescor de `opi-manifest.json` e acoplamento de segurança `K_vpk + r_texture_stream_mip_bias + floor(proxyBias) <= 4` (*Sinner's Sacrifice*).
  - `OpiSharedStateV1`: bloco **seqlock lock-free** (`std::atomic<uint64_t>`, validado com **ThreadSanitizer**) com `mmap` POSIX e `CreateFileMappingW` (`Local\DeadlockOPI_ShmV1`) no Windows — apenas escalares agregados (zero ESP).
  - `SamplerBiasClassifier`: heurística multi-critério 3D vs 2D/UI/shadow com vetos `NEVER_BIAS`, coexistência com FSR negativo e teto *Sinner's Sacrifice*.
  - `SpirvShaderProfiler`: hashing **`XXH3-64`** (xxHash v0.8.2 BSD-2-Clause) sobre SPIR-V/DXBC, veto ético automático de passes com depth/swapchain/telegraphs e invalidação por `deadlock_build_number`.
  - `TeamfightGovernor`: FSM `L0..L3` + PID amortecido + histerese assimétrica (`attack >= 120 ms`, `dwell >= 2500 ms`), salto de emergência VRAM `>= 94%`, monitor de deriva de sessão (Min 5 → Min 40, Perfil C) e **zero Frame Generation** (`data/governor_presets.json`).
  - `KillSwitchGuard`: checagem pré-voo (`-trusted`, DLLs anti-cheat em `win64/`, `boot_pending.lock` `>= 2` crashes em 10 min, Intel Arc / Vulkan features, *build mismatch*), trip runtime em `VK_ERROR_DEVICE_LOST` e rollback limpo (zero arquivos em `game/bin/win64/`).
  - `PrivacySanitizer` + `SettingsStore` + `OpiOrchestrator`: exportação sanitizada por allowlist estrita (zero `steam_id`, caminhos absolutos ou tokens) e notificações thread-safe fora de `std::mutex`.
- **`opi_vk_layer` (`layers/opi_vk_layer/`, Explicit Layer Khronos `VK_LAYER_DEADLOCK_OPI`):**
  - Carregada exclusivamente via `VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS` (zero DLL em `game/bin/win64/`). Intercepta `vkCreateSampler`, `vkCreateShaderModule` (`XXH3-64`), `vkQueueSubmit`/`vkQueueSubmit2`/`vkQueuePresentKHR` (`VK_ERROR_DEVICE_LOST` kill-switch) e passou em **Mesa Lavapipe + `VK_LAYER_KHRONOS_validation` com 0 erros VUID**.
- **`opi-vpk-tool` (`tools/opi-vpk-tool/`, C# `.NET 10` MIT — Tier 2 opt-in em `game/citadel/opi_addons/`):**
  - `VtexMipStripper` (`BC7 K=1`: `-75.00%` VRAM, `K=2`: `-93.75%` VRAM; `ATI2N LZ4 K=1`: `-71.00%` disco comprimido, `K=2`: `-91.72%`), `VmdlLodShifter`, `VpcfSemanticPruner` + `VdataSemanticClassifier`, `SemanticCssPatcher` + `VcssBinaryPatcher` + `EngineLimitsValidator`, e cache incremental em `PipelineRunner`.
- **`opi_cli` (`src/cli/`):** CLI multiplataforma (Linux & Windows) para `inspect`, `presets`, `dry-run` (`--vpk-mip-k <0..2>`), `apply` (`--opi-addons`, `--vpk-mip-k <0..2>`), `vpk-plan`, `vk-preflight`, `governor-sim`, `restore`, `status`, `analyze-csv` e `export-sanitized`.
- **`ui/` (`HTML/CSS/JS`):** interface dark-mode minimalista em 5 views (incluindo toggles opt-in para `tier2_vpk` e `tier3_vk_layer` com modal de risco, ambos desmarcados por padrão) embutida no `DeadlockOPI.exe` via `tools/embed_ui.js`.
- **`src/platform/windows/`:** adaptador Win32/MSVC x64 (`/MT`, UAC `requireAdministrator`), `PresentMonAPI2Loader.dll` (+ fallback `PresentMon.exe` CLI), `DXGI`/`GetLogicalProcessorInformationEx`, `SetThreadSelectedCpuSets`/`EcoQoS`, `steam.exe -shutdown` gracioso (60 s) e host WebView2 com `TrySuspend`.

> **Escopo mantido:** Tiers 4/5 (`opi_engine_bridge.dll` / `DeadlockOPI_Lab.dll`) permanecem fora deste repositório de produto (documentados em `docs/specs/00-MASTER-EXTREME-LAB.md`).

## Build & Testes (Linux CI)

```bash
# Clang/GCC + ASan/UBSan (16 testes unitarios)
cmake -S . -B build-asan -G Ninja -DCMAKE_CXX_COMPILER=g++ -DOPI_ENABLE_SANITIZERS=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure

# Release + Vulkan Loader + Mesa Lavapipe + VK_LAYER_KHRONOS_validation (17 testes)
cmake -S . -B build-vk -G Ninja -DCMAKE_CXX_COMPILER=g++ -DOPI_ENABLE_VULKAN_LOADER_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-vk --parallel
ctest --test-dir build-vk --output-on-failure -V

# ThreadSanitizer no seqlock OpiSharedStateV1
clang++ -std=c++20 -fsanitize=thread -g -O1 -pthread -I src/core/include -I third_party \
  src/core/src/OpiSharedState.cpp tests/cpp/shared_state_seqlock_test.cpp -o /tmp/seqlock_tsan && /tmp/seqlock_tsan

# Testes .NET 10 (Tier 2 opi-vpk-tool)
dotnet test tools/opi-vpk-tool/DeadlockOPI.VpkTool.sln -c Release --verbosity normal

# Testes Node (UI + sync de catálogo)
node tools/embed_ui.js --check
node --test tests/ui/ui_logic_test.js tests/tools/catalog_sync_test.js
```

## Build (Windows MSVC x64 & .NET 10 Publish)

```bat
build.bat tests
dotnet test tools\opi-vpk-tool\DeadlockOPI.VpkTool.sln -c Release --verbosity normal
dotnet publish tools\opi-vpk-tool\src\DeadlockOPI.VpkTool\DeadlockOPI.VpkTool.csproj -c Release -r win-x64 --self-contained false
```

## Guardrails & Linha Vermelha Ética

- **Zero código `GPL-3.0`** embutido ou copiado.
- **Anti-`UnverifiedPGI`:** nunca modifica `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer`, `PGIVersion`, `UserSettingsPathID "USRLOCAL"`, `Game_UILanguage` ou `Game_LowViolence`.
- **Fair-Play (`HARD_DENY`):** bloqueia `fog_enable`, `r_farz < 7000`, `r_drawdecals`, `r_drawparticles`, `mat_fullbright`, `r_citadel_npr_outlines`, `r_render_portals` e `r_particle_max_texture_layers < 4`.
- **Retenção conservadora:** `cl_ragdoll_limit` (*Doorman* ult) e `r_particle_max_detail_level 0` (*telegraphs*) ficam retidos fora dos presets padrão até validação empírica (`EXP-M06`).
- **Teto seguro sem VPK:** `K_vpk + r_texture_stream_mip_bias <= 4` (*Sinner's Sacrifice*).
- **Zero flags mortas de Source 1:** `-novid`, `-nojoy`, `-threads` e `-high` são descartadas pelo catálogo.

## Documentação & Specs

Toda a pesquisa e arquitetura estão preservadas em [`docs/specs/`](docs/specs/):
- [`00-MASTER-ARCHITECTURE.md`](docs/specs/00-MASTER-ARCHITECTURE.md) — Arquitetura principal (Caminho B)
- [`00-MASTER-EXTREME-LAB.md`](docs/specs/00-MASTER-EXTREME-LAB.md) — Trilha separada Extreme Lab (Tier 5)
- `01`..`07` — Auditoria SOTA, Config/OS, Panorama UI, Smart VPK, Render/Hooks, Benchmark/UX e Extreme Lab.
