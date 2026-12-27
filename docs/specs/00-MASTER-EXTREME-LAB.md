# 00 — Arquitetura Mestre do Extreme Lab: `DeadlockOPI.exe` (Tier 0 → Tier 5)

> **Autor:** Agent-9 (Extreme Lab Chief Architect)  
> **Data da Consolidação:** 2026-12-27  
> **Alvo:** Deadlock (`citadel`, Source 2, Steam AppID `1422450`) — Snapshot canônico de referência: `ClientVersion=6965`, `ServerVersion=6965`, `SourceRevision=11368517` (`2026-12-25`, commit [`SteamTracking/GameTracking-Deadlock@7710b45d`](https://github.com/SteamTracking/GameTracking-Deadlock/commit/7710b45d095368535a94595755d14ae212893aba))  
> **Documentos Sintetizados (IMUTÁVEIS — somente leitura):**  
> - [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) — Arquitetura Mestre de Matchmaking (Tiers 0 → 4), Caminhos A/B/C e `EXP-M01`..`EXP-M14`  
> - [01-sota-and-bottlenecks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) — Auditoria SOTA, `UnverifiedPGI`, placebos e taxonomia de gargalos  
> - [02-engine-config-and-os.md](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) — `gameinfo.gi` / `machine_convars.vcfg` / `video.txt`, AST 3-Way e `OsTopologyOptimizer`  
> - [03-panorama-ui-optimization.md](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md) — Auditoria `#4361`/`#4365`, `.vcss_c` offline e `CUIEngine::RunScript`  
> - [04-smart-vpk-pipeline.md](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) — Binary Mip-Stripping `.vtex_c`, LOD-Shifting `.vmdl_c`, pruning `.vpcf_c` via VData e `ValvePak`  
> - [05-render-and-engine-hooks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) — `VK_LAYER_DEADLOCK_OPI`, Proxy DX11, `CreateInterface`, `SchemaSystem` e *Dynamic Teamfight Governor*  
> - [06-benchmark-and-app-ux.md](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md) — PresentMon v2/ETW, harness `.dem`, stack C++20/WebView2, UX e snapshots WAL  
> - [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) — Extreme Lab: `MVTX`/`MIDX`/`MDAT` + `meshoptimizer` v1.3, `.vcs` vs SPIR-V Rewriting, `SafetyHook`/`MinHook` (`-insecure`) e Bare-Metal/Linux+Gamescope  
>
> **Nota de Escopo:** Este documento é exclusivamente especificação arquitetural consolidada — **nenhum código de aplicação acompanha esta etapa**. Os documentos [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) e `01`..`07` permanecem integralmente preservados e imutáveis.  
> **Nota de Taxonomia:** A numeração canônica de Tiers adotada aqui é a de [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) (**T0** Base/ETW, **T1** SO/CPU Sets, **T2** Smart VPK `opi_addons/`, **T3** `VK_LAYER` gráfica / *Governor render-only*, **T4** Engine Bridge / `CUIEngine::RunScript`), estendida com **T5** (Extreme Lab de [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). Onde `07` se refere a `04-smart-vpk-pipeline.md` como "Tier 4", a tradução canônica é **Tier 2** (ver Seção 2.6).  
> **Convenção de Evidências:**  
> - **`[CONFIRMADO EM FONTE]`** — verificado diretamente em código-fonte público, dump oficial, `gameinfo.gi`, issue pública, documentação Microsoft/Khronos ou fixture binária citada em `00`..`07`.  
> - **`[HIPÓTESE A VALIDAR IN-GAME]`** — comportamento de runtime em `deadlock.exe`, aceitação de assets/shaders modificados, limiar heurístico ou ganho de performance que **exige** medição controlada em Windows/Linux real antes de virar comportamento padrão ou graduar.

---

## 1. Visão Geral do Extreme Lab & Arquitetura Completa (Tier 0 → Tier 5)

### 1.1 Tese & Papel do Extreme Lab

O [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) consolida os **Tiers 0 → 4**, esgotando os ganhos acessíveis por configuração segura (`gameinfo.gi` / `machine_convars.vcfg` / `video.txt`), afinidade CPU/SO externa, VPK local sem re-encode/sem serializer de malha (`.vtex_c`, `.vpcf_c`, `.vmdl_c` `SwitchDistances`, `.vcss_c`), camada Vulkan *render-only* e bridge semântico `CreateInterface`.

O **Extreme Lab (Tier 5)** — especificado em [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) — **não** substitui nem contamina a arquitetura de matchmaking. Ele atua como uma **bancada paralela de P&D de fronteira** desenhada para testar quatro hipóteses físicas além do teto dos Tiers 0–4:

1. **Geometria estática compilada (`T5.1`):** Decimação offline de `MVTX`/`MIDX`/`MDAT` (e futuramente `MSLT` + `SplitDepthStream`) usando `zeux/meshoptimizer` v1.3 (`version=1, level=3`) — superando props e malhas agregadas que possuem apenas `LOD0`.
2. **ALU & *texture fetches* de shaders compilados (`T5.2`):** Cirurgia de custo *interno* de uber-shaders como `pbr_vulkan_60_ps.vcs` (`13,85 MB`) e `environment_blend_vulkan_50_ps.vcs` (`2,43 MB`), comparando **Via 5.2A** (offline `.vcs` / *combo aliasing*) versus **Via 5.2B** (reescrita SPIR-V em runtime em `vkCreateShaderModule` com `SPIRV-Tools` + `spirv-val` + cache `XXH3-64`).
3. **Hot-paths CPU-side em `.text` (`T5.3`, estritamente `-insecure`):** *Inline/Mid detours* via `SafetyHook` (`C++23` + `Zydis`) ou `MinHook` (`C`) em `panorama.dll` (auditoria `#4365`), `particles.dll`, `scenesystem.dll` e `tier0.dll` (`CVProfile`), para impor orçamentos semânticos pré-submissão e isolar causas-raiz de 6v6 e degradação temporal (25–45 min).
4. **Imposto estrutural do SO (`T5.4`):** Quantificação e corte reversível do *OS tax* em hardware extremo (`<= 8 GB RAM` / iGPU) via **Bare-Metal Session Strip** no Windows (`5.4A`) e **Rota de Referência Linux + Proton + `-vulkan` + Gamescope Embedded + Mesa Anti-Lag** (`5.4B`).

**Princípio estrutural inviolável:** uma **fronteira arquitetural rígida (Firewall VAC / `-insecure`)** separa fisicamente os binários e capacidades da **Trilha Matchmaking (Tiers 0–3)** dos módulos experimentais da **Trilha Extreme Lab (Tiers 4–5 + cirurgia experimental de assets/shaders)**. Recursos da Trilha Extreme Lab só atravessam o firewall para o produto principal se forem aprovados formalmente na **Trilha de Graduação** (Seção 4).

### 1.2 Diagrama Mestre Completo (Tier 0 → Tier 5 + Firewall VAC / `-insecure`)

```mermaid
flowchart TD
    subgraph MM["TRILHA MATCHMAKING (Zero-Injection Default / Pacote Padrao DeadlockOPI.exe)"]
        UI["UI WebView2 (5 Views)\nTrySuspend durante jogo/benchmark"]
        HOST["DeadlockOPI.exe (C++20 Win32 /MT)\nopi_core + Kv1AstPatcher 3-Way + WAL SHA-256\nBackendSelector + ShaderCache + BenchmarkHarness"]
        T0["Tier 0: Base & Telemetria\ngameinfo.gi + machine_convars.vcfg + video.txt\nlocalconfig.vdf (steam -shutdown) + PresentMon v2.6.1 ETW"]
        T1["Tier 1: OsTopologyOptimizer (Opt-in)\nEcoQoS Off + ABOVE_NORMAL\nSetThreadSelectedCpuSets (CCD/P-core) + TimerRes"]
        T2["Tier 2: opi-vpk-tool.exe (Sidecar .NET 10)\nVRF (afc26b9) + ValvePak (c3add49) MIT\n.vtex_c MipStrip + .vpcf_c VData Prune\n.vmdl_c SwitchDistances + .vcss_c Patcher"]
        T3["Tier 3: VK_LAYER_DEADLOCK_OPI (Opt-in)\nVK_ADD_LAYER_PATH (Zero DLL em win64)\nMipLODBias + Auto-Profiler Pass-Skip\nDRS + CAS/NIS (Zero FG) + Governor Render-Only"]
        KS["VAC-Readiness & Kill-Switch Guard\nMonitora -trusted / buildid / crash>=2 / AC dll"]
        T54A["Candidato Graduacao T5.4A:\nWinSessionStrip (allowlist STOP reversivel\n+ EmptyWorkingSet; Standby pre-boot <=8GB)"]
    end

    subgraph FW["FIREWALL VAC / -insecure (Fronteira Fisica de Build, Repo e Runtime)"]
        GATE["SafetyGate / InsecureGuard (Fail-Closed)\n1. Exige token exato -insecure (T4/T5.3)\n2. Recusa -trusted / sessao VAC / rede externa\n3. Pacote/DLL separado fora do instalador padrao\n4. Bloqueio HARD_DENY (Etica + vphysics2/netcode)"]
    end

    subgraph LAB["TRILHA EXTREME LAB (Build/Pacote Separado DeadlockOPI-Lab / P&D)"]
        T4["Tier 4: opi_engine_bridge.dll (C++20)\nCreateInterface + SchemaSystem + CGameEntitySystem\nDamageEvents (escalares, Zero ESP)\nCUIEngine::RunScript + tier0 Probe (#4365)"]
        T51["Tier 5.1: Mesh Surgery Offline\nVRF Reader + StaticMeshFilter (Fail-Closed)\nmeshopt_worker (C++20, zeux/meshoptimizer v1.3)\nMVTX/MIDX/MDAT v1 L3 + MSLT/SplitDepth (Agressivo)"]
        T52A["Tier 5.2A: Spike Offline .vcs\nVcsComboAliaser (offset aliasing em .vcs)\ncitadel/shaders_vulkan_dir / shaders_pc_dir"]
        T52B["Tier 5.2B: VK_LAYER_DEADLOCK_OPI_LAB\nvkCreateShaderModule + SPIRV-Tools (Apache-2.0)\nspirv-opt + spirv-val gate + Cache XXH3-64"]
        T53["Tier 5.3: DeadlockOPI_Lab.dll (C++23)\nSafetyHook (BSL-1.0) + Zydis (fallback: MinHook BSD-2)\npanorama.dll / particles.dll / scenesystem.dll / tier0.dll"]
        T54B["Tier 5.4B: Rota Linux Referencia Dual-OS\nProton + -vulkan + Wayland / Gamescope Embedded\nENABLE_LAYER_MESA_ANTI_LAG + NTSync"]
    end

    subgraph TARGETS["Alvos & Saidas Controladas"]
        GAME_MM["deadlock.exe (AppID 1422450)\nMatchmaking Oficial (-dx11 / -vulkan)"]
        VPK["citadel/opi_addons/pak01_dir.vpk\n(1-Click Restore Vanilla)"]
        GAME_LAB["deadlock.exe -insecure\n(Sandbox / Botmatch / Replay .dem)"]
    end

    UI <--> HOST
    HOST --> T0
    HOST --> T1
    HOST -->|"Subprocesso offline JSONL"| T2
    HOST --> T3
    HOST -.->|"Opt-in apos EXP-T5-06"| T54A
    KS --> HOST
    KS --> T3
    KS -.->|"Kill-Switch -> T0"| T0

    T0 --> GAME_MM
    T1 -.->|"Win32 externo"| GAME_MM
    T2 --> VPK --> GAME_MM
    T3 -.->|"Khronos Loader"| GAME_MM
    T54A -.->|"ServiceController STOP"| GAME_MM

    HOST ==>|"NUNCA carrega T4/T5.3"| GATE
    GATE -->|"Exige -insecure + sem -trusted"| T4
    GATE -->|"Asset Lab Offline (Fail-Closed)"| T51
    GATE -.->|"Spike isolado SHA-256"| T52A
    GATE -->|"Opt-in VK + spirv-val"| T52B
    GATE -->|"VERMELHO: -insecure OBRIGATORIO"| T53
    GATE -->|"Lab OS Comparativo"| T54B

    T51 -.->|"Staging isolado"| VPK
    T52A -.->|"Backup SHA-256"| GAME_LAB
    T52B -.->|"VK_ADD_LAYER_PATH (Lab)"| GAME_LAB
    T4 -.->|"In-process (-insecure)"| GAME_LAB
    T53 -.->|"Detours .text (-insecure)"| GAME_LAB
    T54B -.->|"Dual-boot / TTY dedicado"| GAME_LAB

    T51 -.->|"Graduacao (se EXP-T5-01 Go)"| T2
    T52B -.->|"Graduacao (se EXP-T5-03 Go)"| T3
    T54B -.->|"Graduacao como Guia Linux"| T0
```

### 1.3 Perfis de Hardware Alvo (A/B/C) & O Teto Que o Extreme Lab Ataca

Conforme [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) e [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md):

| Perfil | Definição | Gargalos Que Sobrevivem aos Tiers 0–4 | Alavancas Primárias do Extreme Lab (Tier 5) |
| :--- | :--- | :--- | :--- |
| **Perfil A** | iGPU ou dGPU com **2–4 GB VRAM** (ex.: laptop **8 GB RAM** UMA) | ALU e *texture fetches* internos de uber-shaders PBR (`pbr_vulkan_60_ps.vcs`), *vertex fetch* de cenário `LOD0`, e Windows 11 + DWM disputando 2–3,5 GB de RAM/VRAM compartilhada `[CONFIRMADO EM FONTE]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). | **T5.2B** (SPIR-V rewriting em `pbr`/`denoise_blur`/`xegtao`), **T5.4A/B** (Windows `WinSessionStrip` / Linux `~300–700 MB` idle), **T5.1** (menos vértices em banda UMA), **T5.2A** (única saída 5.2 para DX11-only, *se* `EXP-T5-02` aprovar). |
| **Perfil B** | CPU antiga (`2c/4t–4c/8t`), L3 pequeno, **DDR3–DDR4** | Submissão de draw calls/sombras de props sem `LOD1+`, simulação CPU-side de partículas (`particles.dll` = `208.83 samples/s` no trace `N00demo` `[CONFIRMADO EM FONTE]`, [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md)), *context switches* de serviços/apps em background. | **T5.1** (decimação estática reduz custo de raster/shadow/culling), **T5.3** *(Lab `-insecure`)* (*hard cap* CPU pré-submissão em `particles.dll` + diagnóstico `scenesystem`/`tier0`), **T5.4A/B** (menos ruído de scheduler). |
| **Perfil C** | PC médio com quedas severas de **1% low** em *teamfights* 6v6 e **degradação após 25–45 min** | Picos transientes de ALU + partículas + luzes deferidas em 6v6; causa raiz exata do *drift* 25–45 min (`PanelInvalidation` estilo `#4365`, fragmentação RAM/VRAM/V8 ou *thermal throttling*) segue `[HIPÓTESE A VALIDAR IN-GAME]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md), [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). | **T5.3** *(Lab `-insecure`)* (auditoria conclusiva `#4365` em `panorama.dll` + `CVProfile` `tier0.dll`), **T5.2B** (corte de custo PBR/AO nos picos 6v6), **T5.4B** (isolar se *drift* 35+ min é menor fora do driver/heap Windows). |

### 1.4 Status VAC, `UnverifiedPGI` & `-trusted` (Dezembro de 2026)

1. **`UnverifiedPGI` (`build 6417+`):** `citadel_main_english.txt` contém `Citadel_StartMatchmaking_UnverifiedPGI`, bloqueando matchmaking em *Tools-mode* ou quando alteradas as **7 seções exatas** de `gameinfo.gi`: `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem` e `WorldRenderer` `[CONFIRMADO EM FONTE]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)). `ConVars` e `FileSystem` não constam nessa lista atual, mas **`127` ConVars** (`113` não-debug) têm `gameinfo_cannot_override`.
2. **Binários já carregam infraestrutura VAC / `-trusted`:** o dump `6965` comprova `-trusted`, `-allow_third_party_software`, `-insecure` e `SV: VAC secure mode is activated.` em `deadlock.exe`/`engine2.dll` `[CONFIRMADO EM FONTE]` ([05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)), embora a detecção pública recente seja descrita primariamente como *server-side* (set/2024 "sapo", nov/2025 ondas comportamentais).
3. **Consequência para o Tier 5:**
   - **T5.3 (`.text` detours)** dispara alerta imediato de VAC client-side (na própria [`#4365`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365), o autor alerta: *"You won't be able to play with him - VAC will block you right away"* `[CONFIRMADO EM FONTE]`, [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). Fica **permanentemente travado em `-insecure` + ausência de `-trusted`**.
   - **T5.2A (`.vcs` offline)** ainda não tem comprovação de aceitação via `citadel/opi_addons/` nem de tolerância a `UnverifiedPGI`/integridade de shaders `[HIPÓTESE A VALIDAR IN-GAME]`.
   - **T5.1 (`MVTX`/`MIDX`/`MDAT` via `opi_addons/`)** e **T5.2B (`VK_LAYER` explícita)** operam sem alterar `.text`, mas continuam atrás do Kill-Switch de `-trusted` / `buildid` / `AC dll` até validação empírica (`EXP-M01`, `EXP-M13`, `EXP-T5-01`, `EXP-T5-03`).
   - **T5.4A/B (SO / Linux+Gamescope)** não tocam no processo nem em arquivos do jogo → **risco VAC zero** `[CONFIRMADO EM FONTE]` ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)).

### 1.5 Linha Vermelha Ética & Competitiva (Inviolável — Mesmo em `-insecure`!)

Herdada integralmente de [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md), [04-smart-vpk-pipeline.md](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md), [05-render-and-engine-hooks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) e [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md):

1. **Zero *wallhack*, ESP, *chams* ou leitura tática exibida:** Em T5.1, é proibido usar `meshopt_simplifySloppy` em paredes/pisos/coberturas (buracos gerariam falsas linhas de visão). Em T5.2, é proibido alterar `DepthWrite`, `DepthFunc`, `OpExecutionMode` de profundidade, `F_CLOAK`, `F_ALPHA_TEST` ou `F_DISABLE_DEPTH_WRITE`. Em T4/T5.3, zero renderização de posição/cooldown/alerta inimigo — apenas escalares agregados internos.
2. **Zero remoção de *smokes*, névoa tática, ocludentes ou *telegraphs*:** `fog_plane`, `cs_volumetric_fog`, `deferred_fogging`, `models/heroes/**`, `models/npc/**`, `models/objectives/**`, `models/props_gameplay/**`, partículas `CRITICAL` (AoEs, cones, *parry*, *ultimates*, `C_OP_RenderSound`, `C_OP_RenderStatusEffectCitadel`, `m_PreviewPathParticle`) e overrides `HARD_DENY` (`fog_enable 0`, `r_farz < 7000`, `r_drawdecals 0`, `r_drawparticles 0`, `r_citadel_npr_outlines`, `r_render_portals 0`, `cl_ragdoll_limit 0` até validação Doorman) são **estritamente imutáveis**.
3. **Zero *tampering* de `vphysics2.dll` ou `networksystem.dll` / netcode — e por que é tecnicamente inútil:** No modelo autoritativo de servidor Source/Source 2 (com *client-side prediction* e *lag compensation* `[CONFIRMADO EM FONTE]`, [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)), o cliente não controla colisões, tickrate nem registro de dano. Hookar ou alterar `vphysics2.dll`/`networksystem.dll` **não** alivia carga do servidor nem melhora FPS real — só provoca *rubberbanding*, *prediction errors* (*stutter* extra!), projéteis fantasmas, falha de *parry* e detecção comportamental *server-side*.
4. **Zero *Frame Generation* competitivo & zero redistribuição de assets Valve:** Nenhuma interpolação (`ANR`, `LSFG 4`) é vendida como ganho competitivo; todo asset/shader derivado é processado 100% localmente a partir da instalação do usuário.

---

## 2. Reconciliação de Conflitos, Redundâncias e Sinergias (Tier 5 vs Tiers 0–4)

Esta seção reconcilia explicitamente as tensões arquiteturais, redundâncias e sinergias entre [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) e as specs [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) .. [06-benchmark-and-app-ux.md](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md).

### 2.1 Geometria Estática: `MVTX`/`MIDX`/`MDAT` + `MSLT` + `meshoptimizer` v1.3 (`T5.1`) vs `VmdlLodShifter` (`T2`) vs `sc_instanced_mesh_lod_bias*` (`T0`)

- **Conflito aparente entre `00`/`04` e `07`:**
  - [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) (Seção 2.4) e [04-smart-vpk-pipeline.md](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) adiam `meshoptimizer` offline alegando falta de serializer de `VBIB`/`MVTX`/`MIDX`/`MSLT` no `VRF` (`VBIB.cs:1048` = `NotImplementedException`).
  - [07-tier5-extreme-lab.md](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) (Seção 4.1) **elimina o bloqueio de codec** `[CONFIRMADO EM FONTE]`: [`gameinfo.gi#L266-L276`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi#L266-L276) confirma que o Deadlock compila com `EncodeVertexBuffer 1`, **`EncodeVertexBufferVersion 1`**, **`EncodeVertexBufferLevel 3`**, **`EncodeIndexBuffer 1`**, **`OptimizeForMeshlets 1`**, `TrianglesPerMeshlet 64` e **`SplitDepthStream 1`**. A inspeção cruzada entre `VRF @ afc26b9e` e `zeux/meshoptimizer @ 67a14bf4` (`v1.3` / `1030`) prova **compatibilidade bit-a-bit exata** (`kVertexHeader = 0xa0`, `DecodeVertexVersion = 1`, `TailMinSizeV1 = 24`, `VertexBlockSizeBytes = 8192`, `kIndexHeader = 0xe0`/`0xe1`, `DecodeIndexVersion = 1`, `meshopt_encodeVertexBufferLevel(..., level=3, version=1)` + `meshopt_encodeIndexVersion(1)`).
- **Por que `T5.1` NÃO torna `T0` e `T2` redundantes — e qual é o teto real de segurança/esforço:**
  - **`T0` (`sc_instanced_mesh_lod_bias` / `_shadow`, `sc_screen_size_lod_scale_override`):** custo quase zero, Zero-VPK, mas afeta apenas malhas instanciadas que já possuem LODs compilados (e têm flags `developmentonly defensive`, validação em `EXP-M05`).
  - **`T2` (`VmdlLodShifter` em `m_lodGroupSwitchDistances`):** altera apenas o bloco `DATA` KV3 (já serializável pelo `VRF`!), preserva 100% de `MVTX`/`MIDX`/`MDAT`/`MSLT`/`PHYS`/hitboxes e **cobre props que já têm `LOD1`/`LOD2`**. (Regra imutável: nunca zerar entradas de `m_refLODGroupMasks`, pois `0` = *"sempre visível"*!)
  - **`T5.1` (`MVTX`/`MIDX`/`MDAT` + `meshoptimizer` v1.3):** só entrega ganho marginal **acima** de `T0 + T2` nas malhas estáticas que **não têm `LOD1+` úteis** (ou nos `m_aggregateSceneObjects` densos). Porém o **teto real de segurança e esforço** deixou de ser o codec e passou a ser **4 barreiras estruturais**:
    1. **`OptimizeForMeshlets 1` (`MSLT`):** em malhas com bloco `MSLT` (janela deslizante 6-bit de 64 entradas em `MeshletBuffer.cs`, caminhos `DrawArrayMeshlets`), decimar `MVTX`/`MIDX` sem regenerar `MSLT` **corrompe a renderização** `[CONFIRMADO EM FONTE]` ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)).
    2. **`SplitDepthStream 1`:** remapeamento divergente entre stream de profundidade/posição e stream de atributos quebra *z-buffer*, sombras e *GPU occlusion culling* (`sc_aggregate_gpu_occlusion_culling`); a flag exata no `MDAT` é `[HIPÓTESE A VALIDAR IN-GAME]`.
    3. **Ausência de schema público `AggregateSceneObject_t.h`:** não existe em `DumpSource2/schemas/worldrenderer/` (`7710b45d`, HTTP 404) — exige inspeção de `.vwnod_c` real `[HIPÓTESE A VALIDAR IN-GAME]`.
    4. **Compressão `m_bCompressedZ3 == 1`:** lança `NotSupportedException` no `VRF` (deve abortar fail-closed).
- **Decisão Unificada:**
  1. Manter **`T0` (`sc_instanced_mesh_lod_bias*`) + `T2` (`VmdlLodShifter`)** como rota padrão de geometria no `Caminho B`.
  2. Liberar **`T5.1` em modo Balanceado** apenas como *spike* controlado **somente** para `.vmdl_c`/`.vmesh_c` estáticos **sem `MSLT`, sem `SplitDepthStream`, sem skinning (`BLENDINDICES`/`BLENDWEIGHT`), sem `ANIM`/`MRPH`/`AGRP`/`ASEQ`/`SNAP`/`m_hitboxsets`, sem `m_bCompressedZ3 == 1`** e fora de `models/heroes/**`, `models/npc/**`, `models/objectives/**`, `models/props_gameplay/**`, com `meshopt_SimplifyLockBorder` (e `meshopt_simplifyWithAttributes` preservando UV/normal/lightmap UV!).
  3. **Modo Agressivo (`MSLT` + `SplitDepthStream` + `aggregate`)** fica bloqueado atrás de **`EXP-T5-01`**.
  4. Reconciliar o risco: `07` chamava o risco de `5.1` de *"mesmo perfil de risco do Tier 4"*; pela taxonomia canônica de `00`, um VPK offline em `citadel/opi_addons/` tem risco **Tier 2 (Baixo, Zero-Injection)** — muito abaixo da DLL in-process do Tier 4!

### 2.2 Cirurgia de Shaders: Offline `.vcs` (`T5.2A`) vs Runtime `VK_LAYER` SPIR-V Rewriting (`T5.2B`) vs `VK_LAYER` Auto-Profiler Pass-Skip (`T3`)

- **Tensão entre `05` (`T3`) e `07` (`T5.2A` vs `T5.2B`):**
  - **[05-render-and-engine-hooks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) (`T3`)** propõe *Auto-Profiler* DXBC/SPIR-V para **pular *passes* fullscreen inteiros** (ex.: `bloom`, `DOF`, `blur` secundário), o que **não** reduz o custo **interno** de `pbr_vulkan_60_ps.vcs` (`13,85 MB`, CRC `00955e9fa8` idêntico ao `_50_ps.vcs`) nem de `environment_blend_vulkan_50_ps.vcs` (`2,43 MB`) em superfícies opacas/cenário `[CONFIRMADO EM FONTE]` ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)).
  - **Via `T5.2A` (Offline `.vcs`):** shaders vivem fora de `pak01_dir.vpk` — em `citadel/shaders_vulkan_dir.vpk` (`303` arq., `44,58 MB`), `citadel/shaders_pc_dir.vpk` (`261` arq., `16,57 MB`) e `core/shaders_vulkan_dir.vpk` (`572` arq., `8,40 MB`) `[CONFIRMADO EM FONTE]`. Reempacotar `.vcs` esbarra em: (a) **DXBC sem decompilador aberto** (`VfxShaderFileDXBC.cs:55`: `"DXBC decompilation is currently not supported."`); (b) **`ReadMetadata` desabilitado** (`&& false` em `VfxShaderFileVulkan.cs` linhas `100` e `140` por layouts opacos v3/v5!); (c) **dicionários Zstd** (`2bc2fa87` tipo `3` e `255df362` tipo `5`) + `offsetToEndOfFile` + `HashMD5` + `vcsVersion` exata (`68`/`69`/`70`/`72`?) `[HIPÓTESE A VALIDAR IN-GAME]`; (d) ausência de confirmação pública de que `citadel/opi_addons/` sobrescreve `shaders/vfx/*.vcs`.
  - **Via `T5.2B` (Runtime `VK_LAYER` `vkCreateShaderModule` + `SPIRV-Tools`):** acoplamento **zero** ao container `.vcs` proprietário; usa `KhronosGroup/SPIRV-Tools` (`Apache-2.0`, ativo em dez/2026) com gate obrigatório **`spirv-val`** em 100% dos módulos reescritos e cache persistente **`spirv_cache/<build_id>/<xxh3_64>.spv`** (evita *shader compile stutter* a partir do 2º run; pula automaticamente se `VK_EXT_shader_object` / `shaderModuleIdentifier` impedir rewrite seguro).
- **Sinergia & Lacuna Residual:**
  - **`T3` Pass-Skip** e **`T5.2B` SPIR-V Rewriting** são **complementares na mesma `VK_LAYER`** (desde que **não** dupliquem trabalho!): *passes* removíveis inteiros (bloom/DOF/motion blur) devem ser ignorados pelo *Pass-Skip* `T3` (custo zero de compilação/dispatch), enquanto `T5.2B` atua **dentro** de shaders que **não podem** ser pulados (ex.: `pbr`, `environment_blend`, ou redução de taps em `denoise_blur`/`xegtao`).
  - **Ponto cego honesto de `T5.2B`:** funciona **somente em `-vulkan`**. GPUs/iGPUs antigas bloqueadas em `-dx11` (Intel Arc em crash VK, `amdvlk64.dll` legado, ou sem `VulkanRequireSubgroupWaveOpSupport` / `VulkanRequireDescriptorIndexing` — Seção 2.3 de [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md)) **não** se beneficiam de `T5.2B`. Para elas, a única hipótese 5.2 é o ***Combo Aliasing* Zero-Recompile (`5.2A-Lite`)** (apontar `StaticComboEntries` / `m_byteCodeIndex` pesados para combos mais leves já compilados no mesmo `.vcs`, ex.: `F_DETAIL=1 → 0`), sujeito a `EXP-T5-02`.
- **Decisão Unificada:** **Via `T5.2B` é a rota primária do Pilar 5.2** (como extensão opcional `VK_LAYER_DEADLOCK_OPI_LAB`, graduável para `T3` após `EXP-T5-03`). **Via `T5.2A` edição DXBC/SPIR-V é REJEITADA**; apenas `5.2A-Lite` (*combo aliasing*) permanece como *spike* isolado em `EXP-T5-02`.

### 2.3 Hot-Paths CPU & Runtime: `.text` Inline Detours (`T5.3`) vs `CreateInterface`/`SchemaSystem`/`CUIEngine` (`T4`) vs `OsTopologyOptimizer` (`T1`)

- **Escopo distinto (complementares, jamais substitutos):**
  - **`T1` (`OsTopologyOptimizer`):** Zero-Injection externo (`GetLogicalProcessorInformationEx` + `SetThreadSelectedCpuSets` + `EcoQoS` off). Resolve latência **cross-CCD Ryzen** (`~79–80 ns` vs `~15–19 ns`) e cores P/E Intel — sobrevivente real de `#4361` — mas **não** reduz trabalho executado dentro de `particles.dll`, `scenesystem.dll` ou `panorama.dll`.
  - **`T4` (`opi_engine_bridge.dll`):** Interfaces oficiais Source 2 (`CreateInterface`: `VEngineCvar007`, `SchemaSystem_001`, `PanoramaUIEngine001`), `CGameEntitySystem` (`kChunkSize=512`), `CCitadelUserMessage_Damage`, `CUIEngine::RunScript` (`WH_GETMESSAGE`) e `tier0.dll` `ILoggingListener` `[CONFIRMADO EM FONTE]` ([03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md), [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)). Entrega telemetria causal e mutação de ConVars/CSS, porém **não** intercepta funções internas sem interface pública (como `CParticleCollection::RenderSelfInternal` ou `PanelInvalidation` em `CUtlRBTree`). *(Nota: `ICvar::StripDevelopmentFlags()` no T4 muta flags em `tier0.dll` — risco VAC alto, já restrito ao Lab!)*
  - **`T5.3` (`DeadlockOPI_Lab.dll` — Inline/Mid Detours `.text`):** Intercepta diretamente os hot-paths confirmados em `GameTracking-Deadlock@7710b45d` (`particles.dll`: `RenderBatchedCollections`, `RenderSelfInternal`, `GPUSimulateParticles`, `C_OP_RenderModels::PostSimulate`, `C_OP_IntraParticleForce::AddForces`; `scenesystem.dll`: `KickoffBatchList`, `Thread_RenderLayerDrawList`, `RenderAView`, `DrawArray`, `DrawArrayMeshlets`; `tier0.dll`: `CVProfile` / `CVProfNode` / `CThreadPool::StopThreads`) e `panorama.dll` (`CUIEngine::RunFrame`, `PanelInvalidation`, `SetVisible` via sig scan) `[CONFIRMADO EM FONTE]` (strings) / `[HIPÓTESE A VALIDAR IN-GAME]` (layout/ABI/sigs) ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)).
- **`SafetyHook` (`C++23` + `Zydis`) vs `MinHook` (`C`):**
  - `SafetyHook` (`be6ba4be`, `BSL-1.0`) vence em segurança de engenharia reversa Source 2 por causa do `Zydis` (alargamento de *short branches*, fixup RIP-relative, instruções AVX modernas), `MidHook` (sem reescrever prólogo inteiro), `~SafetyHookInline()` RAII e thread-freezing com fixup de `RIP` na criação e remoção `[CONFIRMADO EM FONTE]` ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). Exigir **C++23** **não** quebra o host `DeadlockOPI.exe` (`C++20`) porque `DeadlockOPI_Lab.dll` é um **alvo/binário totalmente separado**!
  - `MinHook` (`v1.3.4`, `e1a9a8dc`, `BSD-2-Clause`) fica apenas como **fallback leve** se algum ambiente C++20/MinGW não suportar C++23 (seu disassembler HDE não cobre AVX-512/exóticas).
- **Reconciliação sobre `#4365` (`CUtlRBTree`):** os offsets `CUIEngine+0x4E8/0x4EC/0x4F0` pertencem ao **CS2** (apenas referência histórica — **nunca** reusar no Deadlock!) e zerar `count = 0` fora da UI thread causa *use-after-free* `[CONFIRMADO EM FONTE]` ([03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md), [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). Em `T5.3` (`-insecure`), qualquer mitigação precisa rodar **na UI thread**, via pattern scan dinâmico, limpando apenas nós `!IsVisible()` presos por `N >= 120` frames.
- **Sinergia com `T2` (`04`):** O *hard cap* CPU de `particles.dll` em `T5.3` reaproveita **exatamente** a classificação `CRITICAL`/`SECONDARY`/`AMBIENT` derivada pelo `SemanticClassifier` de `04-smart-vpk-pipeline.md` (`1.842` `.vpcf` de VData) — nunca descarta `CRITICAL`!

### 2.4 Bare-Metal Session Strip (`T5.4A`) & Linux + Proton + Gamescope (`T5.4B`) vs Defaults Windows (`T0/T1`)

- **Conflito com scripts comunitários e guias obsoletos:**
  - **Windows "Debloat" destrutivo** (Tiny11 Core, remoção permanente de `WinDefend`/`wuauserv`/`GamingServices`/`WebView2`) → **REJEITADO** por quebrar segurança, `Edge WebView2` e Steam deps `[CONFIRMADO EM FONTE]` ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)).
  - **Complementaridade com `T0`/`T1`:** `T0` suspende o WebView2 do próprio `DeadlockOPI` (`TrySuspend`) e `T1` cuida de `EcoQoS`/`ABOVE_NORMAL`/CPU Sets do `deadlock.exe`. **`T5.4A` (`WinSessionStrip`)** complementa os dois no **nível do SO inteiro** (foco em máquinas **`<= 8 GB RAM` / iGPU**) com: pausa temporária **apenas** de serviços em *allowlist* (`SysMain`, `WSearch`, `DiagTrack`, `MapsBroker`, `Spooler`) via `ControlService(STOP)` **sem alterar `StartupType` no registro**, `EmptyWorkingSet` pré-partida em apps *idle* não-críticos e `MemoryPurgeStandbyList` **disparo único pré-boot opt-in** exclusivamente para `<= 8 GB RAM` *(nunca em loop nem em `>= 16 GB`, onde piora loads e gera hard page faults!)*. `WinDefend`, `WdNisSvc`, `wuauserv`, `mpssvc`, `CryptSvc`, `Audiosrv`, `Dhcp`, `Dnscache`, `Steam Client Service` e `GamingServices` ficam em **`hard_protected_services`** inviolável.
  - **Rota Linux + Proton (`T5.4B`):** o Deadlock em dez/2026 é jogado primariamente via **Proton (Experimental / GE-Proton / Proton-CachyOS) + `-vulkan`**, não nativo `[CONFIRMADO EM FONTE]` ([07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md)). Flags comunitárias reconciliadas:
    - **`RADV_PERFTEST=gpl`:** **OBSOLETO / REMOVER** (GPL é padrão desde Mesa `23.1`, 2023; `ValveSoftware/Proton#5465`).
    - **`PROTON_FSR4_UPGRADE=1` / `PROTON_FSR4_RDNA3_UPGRADE=1`:** **NÃO usar como default**, especialmente no Perfil A — regressões documentadas entre GE-Proton `10-25 → 10-26` (`#379`) e `proton-cachyos` (`#212`), além de maior custo GPU que FSR 3.1 em iGPUs antigas `[CONFIRMADO EM FONTE]`. Testar somente com `PROTON_FSR4_INDICATOR=1` em RDNA3/4 (`EXP-T5-07`).
    - **`ENABLE_LAYER_MESA_ANTI_LAG=1`**, **`PROTON_USE_NTSYNC=1`**, **`PROTON_ENABLE_WAYLAND=1`** (AMD; cautela em NVIDIA), `gamemoderun` / `LACT` (`COMPUTE`): **validados como úteis**, e **`gamescope` apenas em modo *embedded* (DRM/KMS direto em TTY)** (`--immediate-flips --rt`), **evitando *nested*** (adiciona overhead de compositor duplo) e evitando `-r`/`--nested-refresh` em Wayland (`gamescope#1479`) e `--expose-wayland` instável `[CONFIRMADO EM FONTE]`.
  - **Sinergia única:** `VK_LAYER_DEADLOCK_OPI` compila tanto `.dll` (Windows) quanto `.so` (Linux), tornando `EXP-T5-07` um experimento Dual-OS perfeitamente controlado!

### 2.5 Integração de Stack (*Host C++20/WebView2 + Sidecar* Sem Inflar o App de Matchmaking)

Para preservar a disciplina de [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) (`DeadlockOPI.exe` `/MT`, `~1–4 MB`, zero GC, `<= 1.5%` FPS avg / `<= 2.0%` 1% low no Perfil B), **nenhuma dependência pesada ou experimental do Tier 5 é linkada no executável principal de matchmaking**:

| Componente | Linguagem / Toolchain | Licença | Como se Encaixa na Arquitetura | Impacto no Pacote Padrão `DeadlockOPI.exe` |
| :--- | :--- | :---: | :--- | :--- |
| **`DeadlockOPI.exe` + `opi_core`** | **C++20 Win32 `/MT` + WebView2** | Própria | Host residente (T0 + T1 + orquestração T2/T3 + opcional T5.4A após `EXP-T5-06`). | **Base** (inalterado!) |
| **`opi-vpk-tool.exe`** | **C# .NET 10 CLI** (self-contained trimmed) | `MIT` (`VRF`/`ValvePak`) | Sidecar offline efêmero (T2); encerra após gerar `opi_addons/pak01_dir.vpk` (JSONL stdout). | **Zero RAM em gameplay** |
| **`meshopt_worker`** (`T5.1`) | **C++20 nativo** (`zeux/meshoptimizer` v1.3 SIMD) | `MIT` | **Preferencial: subprocesso CLI** (ou DLL C ABI via P/Invoke de `opi-vpk-tool.exe`, contrato `MeshRewriteConfigV1` magic `'OPIM'`). **Vantagem do subprocesso:** isola crashes de parser/buffer e permite uso/teste idêntico em Linux CI. Só empacotar se `T5.1` graduar! | **Zero** até graduação (e zero em runtime mesmo graduado!) |
| **`opi_vk_layer_lab`** (`T5.2B`) | **C++20** + **`KhronosGroup/SPIRV-Tools`** | `Apache-2.0` (`SPIRV-Tools`) | Build/manifesto **separado** (`VK_LAYER_DEADLOCK_OPI_LAB`) para não inflar o `opi_vk_layer` enxuto de `T3` (o binário `SPIRV-Tools` tem dezenas de MB estático se incluir todo `spirv-opt` + `spirv-val`!). Em matchmaking padrão, o usuário carrega apenas `T3` puro (ou nenhuma layer). | **Zero** no pacote padrão |
| **`DeadlockOPI_Lab.dll`** (`T5.3`) | **C++23** + **`SafetyHook`** + `Zydis` | `BSL-1.0` (`SafetyHook`) *(validar SPDX transitivo de `Zydis`)* | **Binário e target/repositório fisicamente separados** (`DeadlockOPI-Lab.exe` / pasta isolada). Não muda o padrão `/std:c++20` do `DeadlockOPI.exe` e **nunca** é instalado no diretório padrão de matchmaking! | **ZERO (fisicamente ausente!)** |
| **`WinSessionStrip`** (`T5.4A`) | **C++20 Win32** (dentro de `opi_core`/helper) | Própria | Zero deps externas (usa `ControlService`, `EmptyWorkingSet`, `NtSetSystemInformation` opt-in). Só aparece se `EXP-T5-06` aprovar. | **Desprezível (< 50 KB)** |

### 2.6 Reconciliação de Divergências de Nomenclatura e Detalhes Menores (`07` vs `00`..`06`)

| Divergência Detectada | Specs Envolvidas | Fato Confirmado | Decisão Canônica (`00-MASTER-EXTREME-LAB.md`) |
| :--- | :---: | :--- | :--- |
| **Rotulagem `T4` vs `T2` para `04-smart-vpk-pipeline.md`** | [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) vs [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) | `07` chama `04` (VPK offline / LOD-shifting) de "Tier 4"; `00` consolidou `04` + `.vcss_c` como **Tier 2** e reservou **Tier 4** para `opi_engine_bridge.dll` / `CUIEngine::RunScript`. | Usar **exclusivamente** a taxonomia canônica de `00` (**T0 → T5**): `5.1` offline VPK tem perfil de risco **Tier 2 (Baixo)**, não Tier 4. |
| **`deadlock_build_id: "26147187"` vs `ClientVersion 6965`** | [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) vs [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) | `6965` é a `ClientVersion` de `GameTracking-Deadlock@7710b45d`; o exemplo JSON de `spirv_rewrite_policy.json` em `07` usa `"26147187"` (formato de `buildid` Steam `appmanifest`). | **Nunca hardcodar `buildid`!** Ler `buildid` dinamicamente de `appmanifest_1422450.acf` e registrar `(ClientVersion, appmanifest_buildid)` juntos no cache `spirv_cache/`. |
| **Numeração `EXP-T5-04`/`05` no texto vs tabela de `07`** | [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) | Na linha 86 de `07`, o texto cita `EXP-T5-05` para `#4365`; na tabela final (linhas 508–509), **`EXP-T5-04`** é `panorama.dll`/`#4365` e **`EXP-T5-05`** é `particles.dll`/`scenesystem.dll`/`tier0.dll`. | Adotar os IDs da tabela oficial: **`EXP-T5-04` = `panorama.dll` (`#4365`)** e **`EXP-T5-05` = `particles`/`scenesystem`/`tier0`**. |
| **`meshoptimizer` "Adiado" (`00`) vs "Viável no codec" (`07`)** | [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) vs [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) | O codec é **100% compatível** (`v1, level 3`), mas `MSLT` e `SplitDepthStream` impedem serialização trivial. | Mantido fora do MVP (`Caminho B` usa `T0 + T2`), promovido a **P&D ativo em `T5.1`** (`EXP-T5-01`). |
| **`Steam Client Service` na allowlist/blocklist de `T5.4A`** | [07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) | Citado na tabela (linha 257) como intocável, ausente no exemplo JSON `hard_protected_services` (linha 442). | **Obrigatório incluir** `"Steam Client Service"` em `hard_protected_services` na implementação real! |

---

## 3. Matriz Comparativa Unificada — Extreme Lab (Tier 0 → Tier 5)

> Legenda: **Tier** = `T0`..`T5`, `Desc.` = Descartado/Obsoleto, `Bloq.` = Bloqueado/Proibido (Linha Vermelha). Todos os ganhos são qualitativos e calibrados pelas evidências das specs [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md)..[07](file:///home/antigravity/deadlock-opi-research/docs/specs/07-tier5-extreme-lab.md) — **nenhum percentual universal de FPS é prometido antes de medição em hardware real (`EXP-M*` / `EXP-T5-*`)**.

| Técnica | Tier | Ganho CPU | Ganho GPU | Ganho 1% Low | Redução VRAM | Perfis Beneficiados (A/B/C) | Clareza Competitiva | Risco VAC | Resistência a Patches | Esforço | Status de Verificação |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :--- |
| **`video.txt` + `machine_convars.vcfg` (`archive`) + `Kv1AstPatcher` 3-Way (`gameinfo.gi` `dmm-clean`, `UnverifiedPGI` intacto)** | T0 | **Médio–Alto** | **Alto** | **Médio–Alto** | Médio | **A**, **B**, **C** | Alta (filtro Fair-Play) | **Nenhum** | **Alta** (rebase `buildid`) | Baixo–Médio | `[CONFIRMADO EM FONTE]` (ganho exato `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **Seletor Backend (`-dx11` / `-vulkan` + Arc/`amdvlk64` + `FSR 3.1.4` / `XeSS`) + Shader Cache + WAL/`appmanifest`** | T0 | Baixo–Médio | **Alto** (upscaling) | **Alto** (estabilidade) | Médio | **A**, B, **C** | Alta | **Nenhum** | **Muito Alta** | Médio | `[CONFIRMADO EM FONTE]` (enum FSR3/XeSS `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **Telemetria `PresentMon v2.6.1` / ETW + Harness `.dem` + Detector *UI-Decay* (Min 5 → 35)** | T0 | Infra (`≤1.5%`) | Infra | Infra (gate ABBA) | Infra | A, B, **C** | Alta | **Nenhum** | Alta | Médio–Alto | `[CONFIRMADO EM FONTE]` (API); `.dem` sem `-insecure` `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`OsTopologyOptimizer` (`SetThreadSelectedCpuSets` CCD/P-core) + `EcoQoS` Off + `ABOVE_NORMAL`** | T1 | Médio | Nulo | **Alto** (dual-CCD / P+E) | Nulo | **B**, **C**, A (laptop) | Alta | **Nenhum** | Alta | Baixo–Médio | `[CONFIRMADO EM FONTE]` (APIs Win32); delta `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Binary Mip-Stripping `.vtex_c` (`K=1..2`, zero re-encode BCn/LZ4/Zstd)** | T2 | Baixo (UMA) | Médio (banda) | **Alto** (sem *thrashing*) | **Altíssima (75%–93,75% / tex)** | **A**, **C**, B (APU) | Alta (exclui UI/herói) | Baixo (`opi_addons/`) | Alta | Médio | `[CONFIRMADO EM FONTE]` (layout/VRF); `FALLBACK_BITS` `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Pruning Semântico `.vpcf_c` (whitelist BFS `1.842` `.vpcf` VData) + Panorama `.vcss_c` Offline** | T2 | **Alto** | **Alto** (luzes/overdraw) | **Altíssimo (6v6)** | Baixo–Médio | A, **B**, **C** | **Alta** (fail-closed) | Baixo (`opi_addons/`) | Alta | Médio–Alto | `[CONFIRMADO EM FONTE]` (formatos); `.vpcf_c`/`.vcss_c` `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Binary LOD-Shifting `.vmdl_c` (`m_lodGroupSwitchDistances` KV3; `PHYS`/hitboxes intactos)** | T2 | Médio | Baixo–Médio | Médio | Baixo | **B**, C, A | Alta | Baixo (`opi_addons/`) | Alta | Médio | `[CONFIRMADO EM FONTE]` (schema/VRF); visual `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`VK_LAYER_DEADLOCK_OPI` (`MipLODBias` + *Auto-Profiler* Pass-Skip + DRS + CAS/NIS + *Governor Render-Only*)** | T3 | Baixo | **Alto** | **Muito Alto (6v6)** | Médio (`L3`) | **A**, **C** | Alta (vetos 2D/UI/shadow) | **Baixo–Médio** (zero DLL `win64`) | Alta | Alto | `[CONFIRMADO EM FONTE]` (Khronos spec); ganho `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`opi_engine_bridge.dll` (`CreateInterface`, `SchemaSystem`, *Governor Context-Aware* + `CUIEngine::RunScript` Via B)** | T4 | Médio–Alto | **Alto (6v6)** | **Altíssimo** *(preditivo)* | Médio | **B**, **C**, A | Alta (zero ESP!) | **Alto** (DLL in-process / `StripDevFlags`) | Média–Baixa | Muito Alto | `[CONFIRMADO EM FONTE]` (interfaces); ganho/estab. `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.1` — `MVTX`/`MIDX`/`MDAT` + `meshoptimizer` v1.3 (`version=1, level=3`, Balanceado sem `MSLT`/`SplitDepth`)** | T5 | **Alto** (culling/shadow) | **Alto** (vertex fetch UMA) | Médio | Baixo–Médio (geom.) | **A**, **B**, C | Alta (`LockBorder`, `PHYS` intacto) | **Baixo** *(perfil T2, `opi_addons/`)* | Média (re-run por VPK) | Alto | `[CONFIRMADO EM FONTE]` (codec `0xa0`/`0xe0`/`0xe1`); in-game `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.1` — `MVTX`/`MIDX`/`MDAT` + `MSLT` (janela 6-bit) + `SplitDepthStream` + `m_aggregateSceneObjects` (Agressivo)** | T5 | **Alto–Muito Alto** | **Alto** (UMA/props mid) | Médio–Alto | Baixo–Médio | **A**, **B**, C | Alta (exclui paredes c/ *Sloppy*) | **Baixo** *(perfil T2)* | Baixa–Média (schema `WorldNode` opaco) | **Muito Alto** | `[HIPÓTESE A VALIDAR IN-GAME]` (`AggregateSceneObject_t.h` 404; `EXP-T5-01`) |
| **`T5.2A` — *Combo Aliasing* Offline em `.vcs` (`StaticComboEntries` / `m_byteCodeIndex`, zero recompile)** | T5 | Baixo | **Alto** (DX11 + VK) | Médio | Baixo | **A** *(única saída 5.2 DX11)*, C | Média–Alta (se assinatura bater) | **Baixo–Médio** (`UnverifiedPGI`?) | **Baixa** (`vcsVersion`/dict Zstd/MD5) | **Muito Alto** | `[HIPÓTESE A VALIDAR IN-GAME]` (override `.vcs` incerto; `EXP-T5-02`) |
| **`T5.2A` — Decompilação / Edição Direta de Bytecode DXBC em `.vcs`** | Desc. | N/A | N/A | N/A | N/A | — | N/A | Baixo–Médio | Zero | Inviável | `[CONFIRMADO EM FONTE]` (`VfxShaderFileDXBC.cs:55` sem decompilador; `ReadMetadata` off) |
| **`T5.2B` — `VK_LAYER` SPIR-V Passivo (`spirv-opt -O` lossless + cache `XXH3-64` + `spirv-val`)** | T5 | Nulo | Baixo *(a medir)* | Baixo | Nulo | **A**, C *(Vulkan only)* | **Altíssima** (semântico) | **Baixo–Médio** (explicit layer) | **Alta** (zero `.vcs`) | Médio | `[CONFIRMADO EM FONTE]` (`SPIRV-Tools`); ganho `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.2B` — `VK_LAYER` SPIR-V Rewriting Ativo (`pbr` detail/branch-fold + `denoise_blur`/`xegtao` taps + `spirv-val` + `XXH3-64`)** | T5 | Nulo | **Muito Alto** | **Alto (6v6)** | Nulo | **A** *(VK)*, **C** | Alta (veto depth/fog/`F_CLOAK`) | **Baixo–Médio** (explicit layer) | **Alta** (reflexão SPIR-V) | Médio–Alto | `[CONFIRMADO EM FONTE]` (API VK/`SPIRV-Tools`); ganho/visual `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.3` — `SafetyHook` (`C++23` + `Zydis`, `BSL-1.0`): Detours `.text` em `panorama` (`#4365`), `particles` (cap CPU), `scenesystem`, `tier0`** | T5 | **Muito Alto** | Médio (menos verts) | **Muito Alto (6v6)** | Baixo (diag. leak) | **B**, **C** | Alta (usa `CRITICAL` VData) | **Crítico — APENAS `-insecure`** | **Baixa** (sigs quebram semanal) | Médio–Alto | `[CONFIRMADO EM FONTE]` (símbolos/`SafetyHook`); runtime `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.3` — `MinHook` (`v1.3.4`, `C` puro, `BSD-2-Clause`, fallback HDE) para detours `.text`** | T5 | **Muito Alto** *(mesmo alvo)* | Médio | **Muito Alto (6v6)** | Baixo | **B**, **C** | Alta | **Crítico — APENAS `-insecure`** | **Baixa** (HDE < `Zydis` em AVX) | Médio | `[CONFIRMADO EM FONTE]` (lib C); superado por `SafetyHook` + `Zydis` |
| **`T5.4A` — Windows `WinSessionStrip` Reversível (`ControlService(STOP)` allowlist + `EmptyWorkingSet`, `StartupType` intacto)** | T5 | **Médio–Alto** | Nulo | **Alto em 8 GB** | **Alto em 8 GB UMA** (SO livre) | **A (8 GB)**, **B**, C | **Altíssima** | **Nenhum** | **Muito Alta** | Baixo–Médio | `[CONFIRMADO EM FONTE]` (APIs Win32); ganho `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.4A` — `MemoryPurgeStandbyList` (`NtSetSystemInformation`) — disparo único pré-boot `<= 8 GB RAM`** | T5 | Baixo | Nulo | Médio *(ou neg. em ≥16 GB)* | **Médio (8 GB)** | **A (8 GB UMA)**; *OFF ≥16 GB* | **Altíssima** | **Nenhum** | Média (API NT não doc.) | Baixo | `[HIPÓTESE A VALIDAR IN-GAME]` (`EXP-T5-06`; nunca rodar em loop!) |
| **`T5.4B` — Linux + Proton + `-vulkan` + Wayland + `PROTON_USE_NTSYNC=1` + `ENABLE_LAYER_MESA_ANTI_LAG=1`** | T5 | **Médio–Alto** | Baixo–Médio | **Alto** (sem DWM) | **Muito Alto (SO ~300–700 MB)** | **A (AMD/8 GB)**, **B**, C | **Altíssima** | **Nenhum** | Alta | Baixo–Médio | `[CONFIRMADO EM FONTE]` (flags reais); delta vs Win `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`T5.4B` — Linux + `gamescope` Embedded (DRM/KMS, `--immediate-flips --rt`)** | T5 | **Médio–Alto** | Baixo | **Alto** (latência/sem comp.) | **Muito Alto (~1,5–2,5 GB livres vs Win11)** | **A (8 GB/AMD)**, **B**, C | **Altíssima** | **Nenhum** | Média (`#1479` em `-r`) | Médio | `[CONFIRMADO EM FONTE]` (embedded > nested); delta `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`PROTON_FSR4_UPGRADE=1` / `RDNA3_UPGRADE` (Linux)** | Desc. (A) | 0% | **Negativo em iGPU** (mais pesado que FSR3.1) | Negativo / Regressões | Negativo | Apenas RDNA3/4 (*se* validar) | Média–Alta | **Nenhum** | **Baixa** (`#379`, `#212`) | Baixo | `[CONFIRMADO EM FONTE]` (regressões); testar só c/ indicador (`EXP-T5-07`) |
| **`RADV_PERFTEST=gpl` (Linux)** | Desc. | **0%** | **0%** | **0%** | **0%** | Nenhum | Alta | **Nenhum** | Zero (obsoleto Mesa 23.1+) | Zero | `[CONFIRMADO EM FONTE]` (`ValveSoftware/Proton#5465`) |
| **Scripts de "Debloat" destrutivo Windows (`Tiny11 Core` / desabilitar Defender, Update, `GamingServices`)** | Bloq. | Baixo–Médio | Nulo | Marginal vs `T5.4A` | Médio (irreversível) | **PROIBIDO** | N/A | **Nenhum** (risco SO!) | **Zero** (quebra `WebView2`/patches) | Baixo | `[CONFIRMADO EM FONTE]` (falhas Microsoft Q&A / Flamingo / WindowsForum) |
| **Zerar `CUIEngine+0x4E8/0x4EC` (`#4365`) em memória fora de `-insecure` (ou sem UI thread)** | Bloq. | Alto *(se bug existir)* | N/A | Alto *(se bug existir)* | N/A | C *(só lab `-insecure`)* | Alta | **Altíssimo (VAC imediato)** | Muito Baixa (offsets CS2) | Alto | `[CONFIRMADO EM FONTE]` (`#4365`: aviso VAC + risco *use-after-free*) |
| **Tampering em `vphysics2.dll` / `networksystem.dll` (colisão, tickrate, `m_flSimulationTime`, pacotes)** | Bloq. | **0%** (servidor autoritativo!) | **0%** | **Catastrófico** (*rubberbanding*) | **0%** | **PROIBIDO** | **VIOLAÇÃO** (dessync/parry) | **Altíssimo (ban comport.)** | Zero | Muito Alto | `[CONFIRMADO EM FONTE]` (modelo autoritativo Source 2) |
| **`DXVK-Windows` / `OptiScaler` (`GPL-3.0`) / `apex-compute/ANR` / `LSFG 4` / `Special K` (`WinRing0`)** | Desc. | Negativo | 0% base (ou −10% interop) | Negativo (input lag/stutter) | **Negativo** (`ANR` ~214 MB) | Nenhum | Baixa (FG/artefatos) | **Médio–Alto** (`win64` DLL / CVE kernel) | Baixa | Médio | `[CONFIRMADO EM FONTE]` (rejeitados em `00`, `01`, `05`) |
| **Overrides `FAIRPLAY_VIOLATION` (`fog_enable 0`, `r_farz<7000`, `r_drawparticles 0`, `cl_ragdoll_limit 0`) & 7 seções `UnverifiedPGI`** | Bloq. | Variável | Variável | Variável | Baixo | **PROIBIDO** | **VIOLAÇÃO ÉTICA** | **Bloqueio de fila / Alto** | Muito Baixa | — | `[CONFIRMADO EM FONTE]` (Linha Vermelha `build 6417+`) |

---

## 4. Ranking de Moonshots do Extreme Lab & "Trilha de Graduação"

Ordenados por **`Ganho Extremo × Viabilidade Real`**, separando o que pode **graduar** para a Trilha Matchmaking (`Caminho B`) do que pertence **permanentemente** ao Lab `-insecure`:

| Rank | Moonshot do Extreme Lab | Ganho × Viabilidade | Destino na Trilha de Graduação | Condição Objetiva para Graduar (ou Motivo da Retenção) |
| :---: | :--- | :---: | :--- | :--- |
| **#1** | **`T5.4B` — Perfil Referência Linux + Proton + `-vulkan` + Gamescope Embedded + Mesa Anti-Lag** | **Altíssimo × Muito Alta** *(risco VAC zero; `~1,5–2,5 GB` livres em 8 GB)* | **GRADUÁVEL → Guia Oficial / Preset `T0` Multi-OS (`Caminho B`)** | Aprovar **`EXP-T5-07`** (quantificar ganho líquido em dual-boot 8 GB/AMD e confirmar estabilidade sem `-r` Wayland e sem `PROTON_FSR4_UPGRADE` em iGPU). |
| **#2** | **`T5.4A` — Windows `WinSessionStrip` Reversível (+ `Standby` pré-boot `<= 8 GB`)** | **Alto (8 GB) × Muito Alta** *(risco VAC zero; 100% reversível)* | **GRADUÁVEL → Módulo Opt-in `T1` (`Caminho B`)** | Aprovar **`EXP-T5-06`**: ganho real de 1% low / queda de *hard page faults* em 8 GB RAM + **100%** restauração de serviços pós-saída e pós-`kill` forçado + `"Steam Client Service"` em `hard_protected_services`. |
| **#3** | **`T5.2B` — `VK_LAYER` Runtime SPIR-V Rewriting (`SPIRV-Tools` + `spirv-val` + `XXH3-64`)** | **Muito Alto (Perfil A/C) × Alta** *(zero `.vcs`, API Khronos oficial)* | **GRADUÁVEL → Extensão Opt-in `T3` (`Caminho B+`)** | Aprovar **`EXP-T5-03`** + **`EXP-M11`/`EXP-M13`**: `0` erros VUID/`spirv-val`, `0` artefatos/quebra ética, `>= 10%` queda *GPU Busy* no Perfil A, `0` stutter no 2º run e Kill-Switch `-trusted` funcional. *(Limitação: só `-vulkan`.)* |
| **#4** | **`T5.1` (Balanceado) — Binary Writer `MVTX`/`MIDX`/`MDAT` (`meshoptimizer` v1.3, `v1 L3`) sem `MSLT`** | **Alto (Perfil A/B) × Média–Alta** *(codec bit-a-bit confirmado!)* | **GRADUÁVEL → Stage Opcional em `T2` (`opi_addons/`)** | Aprovar roundtrip bit-exact em Linux CI + **`EXP-T5-01`** + **`EXP-M06`**: zero flicker/colisão quebrada, `PHYS`/hitboxes intactos, ganho mensurável **acima** de `T2` `VmdlLodShifter` em `EXP-M07`. |
| **#5** | **`T5.1` (Agressivo) — Re-encode `MSLT` (janela 6-bit) + `SplitDepthStream` + `m_aggregateSceneObjects`** | **Alto+ × Média–Baixa** *(complexidade de `MSLT` + ausência de schema `AggregateSceneObject_t.h`)* | **GRADUÁVEL (v3) → `T2` (`opi_addons/`)** | Apenas *após* #4 graduar, inspecionar `.vwnod_c` real, validar `SplitDepthStream` em `EXP-T5-01` sem falhas de *GPU occlusion culling* ou sombras. |
| **#6** | **`T5.2A-Lite` — *Combo Aliasing* Zero-Recompile em `.vcs` (`StaticComboEntries` / `m_byteCodeIndex`)** | **Alto (salva DX11-only!) × Baixa–Média** *(única rota 5.2 sem `-vulkan`, porém frágil a patches/metadata)* | **GRADUÁVEL CONDICIONAL → `T2` (apenas DX11-only)** | Aprovar **`EXP-T5-02`**: confirmar aceitação em `opi_addons/` (ou patch seguro), compatibilidade de `ConstantBufferBindingSlots`/`AttribMap`/MD5, zero magenta e zero bloqueio `UnverifiedPGI`. **Se falhar → descartar definitivamente.** |
| **#7** | **`T5.3` — *Budget-Aware* Particle/Scene Pre-Submission Governor (`SafetyHook` + `CRITICAL` VData)** | **Muito Alto (Perfil B/C) × Alta (Lab) / Zero (Online)** | **PERMANENTEMENTE NO LAB `-insecure`** *(NUNCA gradua!)* | **Bloqueio VAC absoluto.** *Porém*, gera **inteligência graduável**: os dados causais `EXP-T5-05` identificam quais `.vpcf_c` mais pesam na CPU para podar estaticamente em **`T2` `VpcfSemanticPruner`** (`Caminho B`, VAC-Safe!). |
| **#8** | **`T5.3` — Sonda/Mitigação `#4365` (`panorama.dll` `CUtlRBTree`) + Instrumentação `tier0.dll` `CVProfile`** | **Muito Alto (se `#4365` existir) × Alta (Lab) / Zero (Online)** | **PERMANENTEMENTE NO LAB `-insecure`** *(NUNCA gradua!)* | **Bloqueio VAC absoluto.** Se **`EXP-T5-04`** comprovar o bug no Deadlock, o achado **gradua** via: (a) relatório/PR para a Valve corrigir nativamente, ou (b) contorno offline em `.vxml_c` / `.vcss_c` (`T2`, se viável sem `LaCo`). |

> **Regra de ouro da Trilha de Graduação:** nenhum item sobe para `Caminho B` por intuição — precisa passar **(1)** gate CI Linux, **(2)** gate empírico Windows/Dual-OS (`EXP-T5-*` + `EXP-M*`), **(3)** *Blind A/B* de fair-play, **(4)** rollback 1-clique SHA-256 e **(5)** revisão VAC/`-trusted`.

---

## 5. Os 4 Caminhos de Produto (A, B, C + Caminho D — Extreme Lab Edition)

Os **Caminhos A, B e C** definidos em [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md) permanecem intactos; o **Caminho D — Extreme Lab Edition** nasce como a bancada paralela de P&D que **retroalimenta** o **Caminho B**.

| Dimensão | **Caminho A — Pure Safe** *(ref. [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md))* | **Caminho B — Modular Híbrido** *(RECOMENDADO — ref. [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md))* | **Caminho C — Engine Lab** *(ref. [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md))* | **Caminho D — Extreme Lab Edition** *(NOVO — Bancada P&D Paralela)* |
| :--- | :--- | :--- | :--- | :--- |
| **Escopo de Tiers** | **T0 + T1** *(Zero VPK, Zero DLL, Zero Layer)* | **T0 + T1 + T2 (`opi_addons/`) + T3 (`VK_LAYER` opcional)** *(+ graduados de D: `T5.4A`/`T5.4B`/`T5.1`/`T5.2B` só após aprovação!)* | **T0 → T4** em runtime (`dxgi.dll`, `StripDevelopmentFlags`, `CUIEngine::RunScript`) | **Todos os Tiers 0 → 5** em ambiente controlado (`T5.1` + `T5.2A/B` + **`T5.3` travado em `-insecure`** + `T5.4A/B` Dual-OS) |
| **Empacotamento** | `DeadlockOPI.exe` puro | `DeadlockOPI.exe` + `opi-vpk-tool.exe` + `VK_LAYER` T3 opcional | App único com DLLs arriscadas (*não recomendado online*) | **Build/pacote separado `DeadlockOPI-Lab.exe` + `DeadlockOPI_Lab.dll` (`C++23`) + `opi_vk_layer_lab` (`SPIRV-Tools`) + `meshopt_worker`** (*descarregado/ausente no pacote padrão!*) |
| **Ganho Potencial A / B / C** | A: Médio–Alto / B: Médio–Alto / C: Médio | **A: Altíssimo / B: Alto / C: Muito Alto** *(cresce a cada graduação de D!)* | Marginal sobre B com alto risco | **Máximo teórico da pesquisa** (quebra `LOD0`, ALU interna `pbr`, *hard cap* CPU `particles` e *OS tax* Win vs Linux) |
| **Risco VAC / `UnverifiedPGI`** | **Efetivamente Nulo** | **Nulo (T0/T1); Baixo (T2); Baixo–Médio (T3 VK c/ Kill-Switch)** | Alto em matchmaking | **Controlado por firewall:** `T5.3`/`T4` = **exclusivo `-insecure` offline** (proibido matchmaking); `T5.4` = Nulo |
| **Custo de Engenharia / Manutenção** | Baixo–Médio / Mínimo | Médio–Alto / Baixo–Médio | Muito Alto / Alto (quebra semanal) | **Alto (P&D)** — mas **zero** custo de manutenção imposto ao usuário final do `Caminho B`! |
| **Papel Estratégico** | MVP / Segurança absoluta | **Produto Principal** para contas reais | Superado como produto pelo par **B + D** | **Motor de Descobertas:** valida `EXP-T5-01`..`07`, descobre causas-raiz (`#4365`, Top-10 `.vpcf` CPU, *OS tax*) e promove vencedores para o **Caminho B** |

---

## 6. Roadmap do Extreme Lab (Lab-Alpha → Lab-Beta → Graduação)

### 6.1 Separação Estrita: PoCs/Testes em Linux CI vs Validação Windows MSVC + Deadlock `-insecure`

| Fase do Lab | **O que construir e testar AGORA em Linux CI** *(zero Windows, zero `deadlock.exe`)* | **O que exige Windows MSVC + Deadlock `-insecure` (ou Dual-OS)** |
| :--- | :--- | :--- |
| **Lab-Alpha — PoCs Offline & Contratos Binários** *(paralelo à Fase 1/2 de [00](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md))* | **1. PoC `T5.1` (`meshoptimizer` v1.3 ↔ `VRF`):** compilar `zeux/meshoptimizer@67a14bf4` (`C++20`/CMake), rodar `simplify(LockBorder)` → `optimizeVertexCache` → `optimizeVertexFetch` → `encodeVertexBufferLevel(level=3, version=1)` → `encodeIndexBuffer(version=1)` sobre malha sintética e fixture `lod_test.vmdl_c`; validar **diff = 0 byte-a-byte** no `MeshOptimizerVertexDecoder`/`IndexDecoder` (`.NET 10`). Testes unitários do encoder/decoder **`MSLT`** (janela 6-bit, incluindo >64 vértices!) contra `MeshletBuffer.DecodeMeshlet`, e do `StaticMeshFilter` fail-closed (`BLENDINDICES`/`MRPH`/`ANIM`/`heroes`/`m_bCompressedZ3 == 1`).<br>**2. PoC `T5.2B` (`SPIRV-Tools` + Lavapipe):** compilar `opi_vk_layer_lab.so` interceptando `vkCreateShaderModule` com `SPIRV-Tools` (`spirv-opt` + `spirv-val`) e cache `XXH3-64`; rodar headless sob **Mesa Lavapipe + `VK_LAYER_KHRONOS_validation`** exigindo `0` VUID errors, `100%` cache hit no 2º run e fallback automático ao injetar SPIR-V inválido.<br>**3. PoC `T5.2A` (parser `.vcs`):** validar leitura de envelope `vcs2` e `VfxStaticComboVcsEntry` (Zstd dict/LZ4) sobre fixtures `.vcs` disponíveis em `VRF/Tests/Files/` *(read-only/spike)*.<br>**4. PoC `T5.3` (gates lógicos + build `SafetyHook`):** testes unitários de `InsecureGuard` (`-vulkan`, `-vulkan -insecure`, `-insecure -trusted`, `my-insecure-flag`), *budget governor* com séries sintéticas (`CRITICAL` nunca descartado sob `10×` sobrecarga), e validação de compilação/mock de wrappers sobre `SafetyHook` (`C++23`, ou cross-check CMake se MSVC/Windows-only na parte thread-freeze Win32).<br>**5. PoC `T5.4A` (FSM `WinSessionStrip`):** mock de `ServiceManager` provando que `hard_protected_services` (incluindo `"Steam Client Service"`) nunca são paradas, `StartupType` nunca muda e `crash_recovery_sentinel` restaura após falha. | Nada ainda — CI Linux precisa estar verde antes de tocar em `deadlock.exe`. |
| **Lab-Beta — Validação Empírica Real (`-insecure` / Dual-OS)** *(exige `EXP-M*` pré-requisitos verdes)* | Analisar CSVs/traces ETW/MangoHud e `.vwnod_c`/`.vcs` reais extraídos localmente pelo usuário (verificando `VcsVersion` real, `SplitDepthStream` no `MDAT` e schema de `m_aggregateSceneObjects`). | Compilar **`DeadlockOPI_Lab.dll`** (`MSVC 2022+ /std:c++23`), **`meshopt_worker.exe`**, **`opi_vk_layer_lab.dll`** e **`WinSessionStrip`**. Executar **`EXP-T5-01` → `EXP-T5-07`** exclusivamente em Sandbox / Botmatch / Replay `.dem` (`-insecure` obrigatório em `T5.3` e `T4`), com **PresentMon** (ABBA, 5 pares) + **ETW/PerfView** + **MangoHud/`perf`** (Linux). |
| **Graduação → `Caminho B`** | Isolar feature flags, remover qualquer dependência `C++23`/`SafetyHook` do build padrão, rodar suíte de regressão Linux CI + validação SHA-256 / licença SPDX (`MIT`/`Apache-2.0`/`BSL-1.0`/`BSD-2-Clause`). | Promover **apenas** vencedores aprovados: `T5.4B` (guia oficial Linux), `T5.4A` (módulo `T1`), `T5.2B` (extensão `T3`), `T5.1` (stage opcional `T2`), e `T5.2A-Lite` (se `EXP-T5-02` Go). **Descartar imediatamente** qualquer experimento reprovado (ex.: `5.2A` se override `.vcs` falhar). |

### 6.2 Grafo de Dependências: Pré-Requisitos `EXP-M*` → Experimentos `EXP-T5-*`

```mermaid
flowchart LR
    M1["EXP-M01: UnverifiedPGI\n(ConVars + opi_addons)"] --> T501["EXP-T5-01: .vmdl_c MVTX/MIDX\n+ MSLT + SplitDepthStream"]
    M4["EXP-M04: .vpcf_c v4/v5\n& VmdlLodShifter T2"] --> T501
    M1 --> T502["EXP-T5-02: Override .vcs &\nCombo Aliasing (Via 5.2A)"]
    M2["EXP-M02: DX11 vs Vulkan\n+ FSR3/XeSS + PresentMon"] --> T503["EXP-T5-03: VK_LAYER SPIR-V\nRewriting + XXH3-64 (Via 5.2B)"]
    M11["EXP-M11: VK_LAYER T3\nMipLODBias + Auto-Profiler"] --> T503
    M13["EXP-M13: Kill-Switch\n-trusted / crash / buildid"] --> T503
    M8["EXP-M08: Harness .dem &\nOverhead Perfil B"] --> T506["EXP-T5-06: WinSessionStrip\nWindows 8 GB RAM / iGPU"]
    M7["EXP-M07: Benchmarks A/B/C\n(T0+T1+T2 baseline)"] --> T506
    M9["EXP-M09: Drift 25-45 min\ne sonda #4365 ESC/TAB"] --> T504["EXP-T5-04: SafetyHook -insecure\npanorama.dll CUtlRBTree"]
    M10["EXP-M10: Lab GSI (-insecure)\nDamageEvents -> p99"] --> T505["EXP-T5-05: SafetyHook -insecure\nparticles + scenesystem + tier0"]
    M4 --> T505
    M7 --> T507["EXP-T5-07: Dual-OS\nWin Bare-Metal vs Linux Gamescope"]
    T506 --> T507
    T503 --> T507
    T501 --> GRAD["Trilha de Graduacao\n-> Caminho B (T1 / T2 / T3)"]
    T503 --> GRAD
    T506 --> GRAD
    T507 --> GRAD
    T502 -.->|"Condicional DX11-only"| GRAD
    T504 -.->|"Inteligencia -> PR Valve / T2"| GRAD
    T505 -.->|"Top-10 .vpcf CPU -> T2"| GRAD
```

### 6.3 Resumo dos Critérios Binários `EXP-T5-01` .. `EXP-T5-07` (com Pré-Requisitos `EXP-M*`)

| ID | Experimento | Pré-Req. `EXP-M*` | Ambiente | Critério Binário Go / No-Go & Fallback |
| :---: | :--- | :---: | :---: | :--- |
| **`EXP-T5-01`** | `.vmdl_c` `MVTX`/`MIDX`/`MDAT` + `MSLT` + `SplitDepthStream` (`v1 L3`) | `EXP-M01`, `EXP-M04` | Windows (`opi_addons/`) | 0 crash/flicker/z-fighting, `PHYS` intacto, ganho > `VmdlLodShifter` (`T2`). Se `MSLT` falhar → travar `T5.1` em malhas sem `MSLT`. |
| **`EXP-T5-02`** | `VcsVersion` real, override `.vcs` em `opi_addons/` e *Combo Aliasing* (`5.2A`) | `EXP-M01` | Windows (backup SHA-256) | Zero magenta e aceitação sem `UnverifiedPGI`. Se falhar ou metadata opaca quebrar → **descartar `5.2A` definitivamente**. |
| **`EXP-T5-03`** | `VK_LAYER_DEADLOCK_OPI_LAB` SPIR-V Rewriting (`5.2B`) | `EXP-M02`, `EXP-M11`, `EXP-M13` | Windows `-vulkan` | `0` erros VUID/`spirv-val`, `0` artefato/violação ética, `>= 10%` redução *GPU Busy* Perfil A, `0` stutter no 2º run. |
| **`EXP-T5-04`** | Auditoria `-insecure` de `panorama.dll` (`#4365` / `CUtlRBTree`) | `EXP-M09` | Windows **`-insecure`** | Concluir se loop existe em dez/2026+ (3 min spam ESC/Shop/TAB + 35 min). Só mitigar em `-insecure` na UI thread. |
| **`EXP-T5-05`** | *Hard cap* CPU `particles.dll` (`2.5 ms`) + telemetria `scenesystem`/`tier0` | `EXP-M10`, `EXP-M04` | Windows **`-insecure`** | `>= 15%` melhora no **1% low** 6v6 (B/C), `0` descarte de `CRITICAL`, comparativo vs `r_particle_max_detail_level`. |
| **`EXP-T5-06`** | `WinSessionStrip` (Windows 11, **8 GB RAM / iGPU**) + `Standby` pré-boot | `EXP-M07`, `EXP-M08` | Windows (8 GB real) | `(D)` vs `(C)` sem stutter de reload; **100%** dos serviços restaurados após saída normal e após `kill` forçado. |
| **`EXP-T5-07`** | Benchmark Dual-OS: Windows Stock/Strip vs Linux Proton Wayland / Gamescope Embedded | `EXP-M07`, `EXP-T5-03`, `EXP-T5-06` | Dual-boot (APU AMD 8–16 GB) | Quantificar *OS tax* (FPS/1% low/RAM/VRAM/drift 35 min), `ENABLE_LAYER_MESA_ANTI_LAG=1` e `PROTON_FSR4_RDNA3_UPGRADE=1` vs FSR 3.1. |

---

## 7. Checklist de Decisões & Gate de Segurança do Extreme Lab

### 7.1 Critérios Objetivos *Go / No-Go* & Travas Obrigatórias de Segurança

Nenhuma entrega do Extreme Lab pode ser compilada/executada em `deadlock.exe` sem satisfazer **todos** os gates abaixo:

- **Gate `-insecure` / Anti-VAC (Obrigatório em `T5.3` e `T4`):**
  1. Verificação em `LazyInit()` (**fora de `DllMain`**, evitando *loader lock*) sobre `GetCommandLineW()`: **exigir token exato `-insecure` E ausência de `-trusted`**. Substrings (ex.: `my-insecure-flag`) retornam `LAB_REFUSED_NOT_INSECURE`.
  2. Exigir confirmação de contexto local/offline (Sandbox / Botmatch / Replay `.dem` — zero conexão a servidor seguro/matchmaking) antes de instalar qualquer detour.
  3. Antes de qualquer `VirtualProtect`/patch: `IsAddressInExpectedModule()` + pattern scan dinâmico + verificação de prólogo via `Zydis` + assinatura `buildid` (mismatch → *fail-safe* silencioso com zero hooks).
  4. Unload seguro RAII (`~SafetyHookInline()` / `~SafetyHookMid()`, atalho `Ctrl+Shift+F11`).
- **Gate Ético & Estabilidade (`T5.1`, `T5.2B`, `T5.3`):**
  1. `T5.1`: `StaticMeshFilter` fail-closed + `meshopt_SimplifyLockBorder` + zero `SimplifySloppy` em estrutura do mapa + `PHYS`/bounds/hitboxes 100% preservados + verificação de roundtrip `MeshletBuffer.DecodeMeshlet()`.
  2. `T5.2B`: `spirv-val` ativo em **100%** dos shaders reescritos (`require_spirv_val: true`); rejeição de qualquer módulo que escreva `Depth`/`Stencil` ou case com `fog`/`smoke`/`F_CLOAK`/`F_ALPHA_TEST`; fallback automático para bytecode original + *denylist* de hash em qualquer erro ou `VK_ERROR_DEVICE_LOST`.
  3. `T5.3`: **proibição rígida** de hookar `vphysics2.dll`, `networksystem.dll` ou módulos anti-cheat; **0** descarte de partículas `CRITICAL`.
- **Gate de Reversibilidade (`T5.4A`):**
  1. `hard_protected_services` obrigatório contendo `WinDefend`, `WdNisSvc`, `wuauserv`, `mpssvc`, `CryptSvc`, `Audiosrv`, `AudioEndpointBuilder`, `Dhcp`, `Dnscache`, `GamingServices` e **`Steam Client Service`**.
  2. **Proibido** alterar `StartupType` no registro — apenas `ControlService(STOP)` em sessão + `crash_recovery_sentinel`.
  3. `MemoryPurgeStandbyList` travado em **`enabled: false` por padrão**, exigindo consentimento Admin + `RAM <= 8192 MB` + disparo único pré-boot.

### 7.2 Política de Repositório / Binário Separado

- **Separação física obrigatória:** **`DeadlockOPI_Lab.dll`**, **`DeadlockOPI-Lab.exe`** e **`opi_vk_layer_lab`** **NÃO** entram no instalador, release ZIP, updater nem pasta de execução padrão do `DeadlockOPI.exe` (`Modo Seguro / Matchmaking`)!
- **Opção recomendada:** **Repositório separado** (ou *subproject/branch* isolado com CI e release própria, **sem** target de empacotamento compartilhado com o instalador principal), exibindo aba/banner vermelho explícito `"LAB ONLY — -insecure / OFFLINE"` e sem compartilhamento de assinatura de binário de produção.
- **Motivo:** evita vazamento acidental de DLL de *hooking* em máquinas de jogadores reais (risco catastrófico de banimento VAC caso `-trusted`/VAC client-side seja ativado) e impede o inchaço do host `DeadlockOPI.exe` com `SPIRV-Tools` / `Zydis`.

### 7.3 Matriz de Licenciamento & Conformidade SPDX

| Dependência / Fonte | Licença SPDX | Uso Permitido / Componente | Obrigações & Alertas |
| :--- | :---: | :--- | :--- |
| **`cursey/safetyhook`** | **`BSL-1.0`** | `DeadlockOPI_Lab.dll` (`T5.3`) | Permissiva (compatível c/ MIT/proprietário); manter notice do texto BSL-1.0 em fonte. *(Validar licença SPDX transitiva do submódulo/vendor `zyantific/zydis` antes de redistribuição.)* |
| **`KhronosGroup/SPIRV-Tools`** | **`Apache-2.0`** | `opi_vk_layer_lab` (`T5.2B`) | Permissiva; exige preservação de `LICENSE`, **`NOTICE`** e atenção à cláusula de patentes (incompatível com `GPL-2.0-only`, **compatível** com MIT/BSL-1.0/`GPL-3.0`). |
| **`ValveResourceFormat` / `ValvePak` / `zeux/meshoptimizer` / `PresentMon` / `CAS` / `NIS`** | **`MIT`** | `opi-vpk-tool.exe`, `meshopt_worker`, `T0`, `T3` | Altamente permissiva; manter aviso de copyright. |
| **`TsudaKageyu/minhook`** *(fallback)* | **`BSD-2-Clause`** | Fallback opcional de `T5.3` | Permissiva; manter copyright/disclaimer. |
| **`OptiScaler` / `Sqooky/OptimizationLock` / `OptiLock` / `DMM`** | **`GPL-3.0`** | **NÃO embutir** | Copyleft forte: **proibido** copiar/linkar código diretamente se `DeadlockOPI` / `DeadlockOPI-Lab` não forem `GPL-3.0`. Usar apenas como referência conceitual/auditoria. |
| **`apex-compute/ANR` (`nr-record`)** | *Sem SPDX declarada* | **NÃO embutir** | Apenas inspiração conceitual de captura/replay offline. |

### 7.4 Checklist de Aprovação do Usuário (Antes de Iniciar Implementação)

Marque/confirme os **12 itens** abaixo para liberar a execução da **Fase Lab-Alpha (Linux CI)** do Extreme Lab sem tocar na trilha principal do [00-MASTER-ARCHITECTURE.md](file:///home/antigravity/deadlock-opi-research/docs/specs/00-MASTER-ARCHITECTURE.md):

- [ ] **1. Aprovação do Caminho D paralelo:** Confirmar **Caminho D — Extreme Lab Edition** como bancada separada de P&D que retroalimenta o **Caminho B** (sem alterar o pacote padrão de matchmaking).
- [ ] **2. Isolamento de Repositório/Binário:** Confirmar repositório (ou release/target 100% isolado) para `DeadlockOPI-Lab.exe` / `DeadlockOPI_Lab.dll` / `opi_vk_layer_lab` — **fisicamente ausentes** do instalador do `DeadlockOPI.exe`.
- [ ] **3. Política de Licença:** Confirmar licença-alvo (ex.: **MIT / Privado** usando apenas `MIT` + `BSD-2-Clause` + `BSL-1.0` + `Apache-2.0` e zero código `GPL-3.0`), autorizando auditoria do lockfile SPDX de `Zydis` antes de qualquer release.
- [ ] **4. Stack `T5.1` (`meshoptimizer` v1.3):** Confirmar **`meshopt_worker` como subprocesso CLI C++20 separado** (contrato `MeshRewriteConfigV1` `'OPIM'`, testável em Linux CI) chamado por `opi-vpk-tool.exe` — em vez de P/Invoke no primeiro momento — e trava no modo **Balanceado (sem `MSLT`/`SplitDepthStream`)** até `EXP-T5-01` passar.
- [ ] **5. Prioridade `T5.2` (Shaders):** Confirmar **Via `T5.2B` (`VK_LAYER_DEADLOCK_OPI_LAB` + `SPIRV-Tools` + `spirv-val` + `XXH3-64`)** como rota primária e **`T5.2A-Lite` (*Combo Aliasing* `.vcs`)** apenas como *spike* rápido descartável em `EXP-T5-02` (sem tentar decompilar DXBC).
- [ ] **6. Engine de Hooking `T5.3`:** Confirmar **`SafetyHook` (`C++23` + `Zydis`)** como padrão do binário separado `DeadlockOPI_Lab.dll` (`MinHook` apenas fallback), mantendo `DeadlockOPI.exe` em **`C++20`**.
- [ ] **7. Trava Rígida `-insecure`:** Confirmar gate duplo *fail-closed* (`-insecure` literal presente + `-trusted` ausente + offline/Sandbox) + proibição total de hooks em `vphysics2.dll`/`networksystem.dll` e de escrita direta em `CUIEngine+0x4E8/0x4EC` fora da UI thread `-insecure`.
- [ ] **8. Política `T5.4A` (Windows):** Confirmar exclusão total de scripts "debloat" destrutivos, inclusão obrigatória de `"Steam Client Service"` em `hard_protected_services` e `MemoryPurgeStandbyList` **desligado por padrão** (opt-in único pré-boot apenas em `<= 8 GB RAM`).
- [ ] **9. Política `T5.4B` (Linux):** Confirmar remoção de `RADV_PERFTEST=gpl` e `PROTON_FSR4_UPGRADE=1` dos defaults, priorizando `ENABLE_LAYER_MESA_ANTI_LAG=1`, `PROTON_USE_NTSYNC=1`, Wayland nativo (AMD) e `gamescope` *embedded* (sem `-r` Wayland).
- [ ] **10. Critérios de Graduação:** Confirmar que `T5.1`, `T5.2B`, `T5.4A` e `T5.4B` só sobem para o `Caminho B` após aprovação dos respectivos `EXP-T5-*` + `EXP-M*` + *Blind A/B* de fair-play, e que **`T5.3` nunca gradua** para matchmaking.
- [ ] **11. Início Imediato em Linux CI (Lab-Alpha):** Autorizar a execução dos 5 PoCs offline em Linux (roundtrip `meshoptimizer` v1.3 ↔ `VRF` + `MSLT`, `opi_vk_layer_lab.so` + `SPIRV-Tools` em Lavapipe, parser `.vcs`, testes lógicos `InsecureGuard`/governor e FSM mock `WinSessionStrip`).
- [ ] **12. Hardware Real para Lab-Beta:** Indicar disponibilidade de **(a)** laptop Windows `<= 8 GB RAM` / iGPU (Perfil A — `EXP-T5-06`), **(b)** CPU antiga (Perfil B — `EXP-T5-05`), **(c)** PC médio (Perfil C — `EXP-T5-04`) e **(d)** máquina **dual-boot Linux/Windows** AMD (para `EXP-T5-07`), priorizando os experimentos conforme o rig disponível.

---

*Fim da Arquitetura Mestre do Extreme Lab — Agent-9 (Extreme Lab Chief Architect).*
