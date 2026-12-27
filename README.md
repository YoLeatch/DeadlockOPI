# DeadlockOPI

Otimizador standalone, modular e orientado a evidências para **Deadlock (Source 2)** — focado em PCs fracos (**Perfil A:** iGPU / 2–4 GB VRAM, **Perfil B:** CPU antiga / 2–4 cores / DDR3–4, **Perfil C:** PC médio com quedas de `1% low` em teamfights 6v6 e degradação após 25–45 min).

> **Licença:** MIT (`LICENSE`) · **Caminho Arquitetural:** **Caminho B — Modular Híbrido** (`docs/specs/00-MASTER-ARCHITECTURE.md`) · **Postura:** **100% Zero-Injection por padrão (Tier 0/1)** e **Fair-Play estrito**.

## Status do Projeto — Fase 1 (MVP)

Implementação concluída nesta fase:
- **`opi_core` (`src/core/`, C++20 puro multiplataforma):**
  - `Kv1AstPatcher`: parser/serializer CST lossless para KV1 + **3-Way Merge** semântico (`gameinfo.gi`, `video.txt`, `machine_convars.vcfg`, `localconfig.vdf`, `libraryfolders.vdf`, `appmanifest_1422450.acf`).
  - `ConVarCatalog`: catálogo gerado do dump real **build `6965`** (`SourceRevision=11368517`) + `fairplay_policy.json` (bloqueio de `UnverifiedPGI`, `HARD_DENY`, `cheat`, `gameinfo_cannot_override`, placebos Source 1 e roteamento `archive → machine_convars.vcfg` / `setting.* → video.txt`).
  - `SnapshotTx`: transações **WAL** com SHA-256, escrita atômica, auto-recovery de `journal.json`, detecção de `PATCH_DETECTED` / `USER_DRIFT` / `DMM_CONFLICT` e restauração Vanilla em 1 clique.
  - `HardwareProfile` + `BackendSelector` + `CpuTopologyPlanner`: recomendação determinística para Perfis A/B/C, `-dx11` default, *hard-block* de `-vulkan` em Intel Arc, `VK_ICD_FILENAMES=none` escopado para `amdvlk64.dll`, e pinning *soft* CCD/V-Cache/P-core (desativado automaticamente em CPUs `≤ 4` cores).
  - `TelemetryModel` + `BottleneckClassifier` + `BenchmarkHarness`: parser PresentMon v2 CSV (`1% low avg` & `integral`, P95/P99), 7 classes de gargalo (incluindo `PROGRESSIVE_UI_DECAY` Min 5 → Min 35 e invalidador `THERMAL_POWER_LIMITED`), harness `.dem` (3 modos), gate `2×noise_floor` e confirmação **ABBA**.
  - `PrivacySanitizer` + `SettingsStore` + `OpiOrchestrator`: exportação sanitizada por allowlist estrita (zero `steam_id`, caminhos absolutos ou tokens) e notificações thread-safe fora de `std::mutex`.
- **`opi_cli` (`src/cli/`):** CLI multiplataforma (Linux & Windows) para `inspect`, `presets`, `dry-run`, `apply`, `restore`, `status`, `analyze-csv` e `export-sanitized`.
- **`ui/` (`HTML/CSS/JS`):** interface dark-mode minimalista em 5 views (Dashboard Diagnóstico, Presets & Camadas, Benchmark Antes/Depois, Snapshots & Restaurar, Log de Patch & Privacidade) embutida no `DeadlockOPI.exe` via `tools/embed_ui.js`.
- **`src/platform/windows/`:** adaptador Win32/MSVC x64 (`/MT`, UAC `requireAdministrator`), `PresentMonAPI2Loader.dll` (+ fallback `PresentMon.exe` CLI), `DXGI`/`GetLogicalProcessorInformationEx`, `SetThreadSelectedCpuSets`/`EcoQoS`, `steam.exe -shutdown` gracioso (60 s) e host WebView2 com `TrySuspend`.

> **Próximas fases (planejadas):** Fase 2 (`tools/opi-vpk-tool`, `.NET 10` MIT em `citadel/opi_addons/`) e Fase 3 (`layers/opi_vk_layer`, `VK_LAYER_DEADLOCK_OPI` isolada + *Teamfight Governor render-only* + Kill-Switch). Tiers 4/5 permanecem fora deste repositório de produto.

## Build & Testes (Linux CI)

```bash
# Clang + ASan/UBSan
cmake -S . -B build-clang -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DOPI_ENABLE_SANITIZERS=ON
cmake --build build-clang
ctest --test-dir build-clang --output-on-failure

# GCC
cmake -S . -B build-gcc -G Ninja -DCMAKE_CXX_COMPILER=g++
cmake --build build-gcc
ctest --test-dir build-gcc --output-on-failure

# Testes Node (UI + sync de catálogo)
node --test tests/ui/ui_logic_test.js tests/tools/catalog_sync_test.js
```

## Build (Windows MSVC x64)

```bat
build.bat tests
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
