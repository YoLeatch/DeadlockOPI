# 00 — Arquitetura Mestre Consolidada: `DeadlockOPI.exe`

> **Autor:** Agent-7 (Chief Architect & Synthesizer)  
> **Data da Consolidação:** 2026-12-27  
> **Alvo:** Deadlock (`citadel`, Source 2, Steam AppID `1422450`) — Snapshot de referência principal: `ClientVersion=6965`, `ServerVersion=6965`, `SourceRevision=11368517` (`2026-12-25`, commit [`SteamTracking/GameTracking-Deadlock@7710b45d`](https://github.com/SteamTracking/GameTracking-Deadlock/commit/7710b45d095368535a94595755d14ae212893aba))  
> **Documentos Sintetizados (Wave 1):**  
> - [01-sota-and-bottlenecks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) — Auditoria SOTA, `UnverifiedPGI`, placebos e taxonomia de gargalos  
> - [02-engine-config-and-os.md](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) — `gameinfo.gi` / `machine_convars.vcfg` / `video.txt`, AST 3-Way e topologia CPU/SO  
> - [03-panorama-ui-optimization.md](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md) — Auditoria `#4361`/`#4365`, `.vcss_c` offline e `CUIEngine::RunScript`  
> - [04-smart-vpk-pipeline.md](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) — Binary Mip-Stripping `.vtex_c`, LOD-Shifting `.vmdl_c`, pruning `.vpcf_c` via VData e `ValvePak`  
> - [05-render-and-engine-hooks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) — `VK_LAYER_DEADLOCK_OPI`, Proxy DX11, interfaces `CreateInterface` e *Dynamic Teamfight Governor*  
> - [06-benchmark-and-app-ux.md](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md) — PresentMon v2/ETW, harness `.dem`, stack C++20/WebView2, UX e snapshots WAL  
>
> **Nota de Escopo:** Este documento é exclusivamente especificação arquitetural consolidada — **nenhum código de aplicação acompanha esta etapa**.  
> **Convenção de Evidências:**  
> - **`[CONFIRMADO EM FONTE]`** — verificado diretamente em código-fonte, dump oficial, issue pública, documentação Microsoft/Khronos ou fixture binária citada.  
> - **`[HIPÓTESE A VALIDAR IN-GAME]`** — inferência arquitetural, limiar heurístico, compatibilidade de runtime ou ganho de performance que **exige** medição controlada em Windows + `deadlock.exe` real antes de virar comportamento padrão.

---

## 1. Visão Geral & Arquitetura em Camadas (Tier 0 → Tier 4)

### 1.1 Tese Arquitetural Unificada

As ferramentas existentes no ecossistema Deadlock — [`Sqooky/OptimizationLock`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock), [`dacooderr/OptiLock`](https://github.com/dacooderr/OptiLock), [`CompLock`](https://deadlockconfig.com/docs/benchmarks/), [`deadlock-mod-manager`](https://github.com/deadlock-mod-manager/deadlock-mod-manager), [`simulieren/deadtune`](https://github.com/simulieren/deadtune) e [`baxter-society/shiv`](https://github.com/baxter-society/shiv) — param na edição estática de arquivos e/ou na redistribuição manual de VPKs. Elas não medem se a máquina é *CPU-bound*, *GPU-bound*, *VRAM-bound* ou vítima de degradação temporal (25–45 min), não fazem ciclo fechado (*Apply → Medir → Comparar → Rollback*), não roteiam ConVars `archive` corretamente e continuam carregando ConVars removidas, bloqueadas (`gameinfo_cannot_override`) ou perigosas para `UnverifiedPGI` `[CONFIRMADO EM FONTE]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)).

O **`DeadlockOPI.exe`** adota uma arquitetura em **5 Tiers estritamente desacoplados e cumulativos**, operando em **malha fechada** (toda camada só permanece ativa se superar o piso de ruído estatístico naquela máquina específica) e com **Zero-Injection por padrão**:

- **Tier 0 — Base Pura & Telemetria Zero-Injection *(Default / Matchmaking-Safe)*:**  
  Auditoria via `Knowledge Base` versionada por build, *3-Way Merge* AST/CST lossless multi-arquivo (`gameinfo.gi` + `machine_convars.vcfg` + `video.txt` + `localconfig.vdf`), seletor inteligente de backend (`-dx11` vs `-vulkan` com *deny-list* de hardware), gestão seletiva de shader cache, snapshots transacionais WAL SHA-256 + `appmanifest_1422450.acf` Patch Guard, telemetria **PresentMon v2.6.1 / ETW** e harness científico `.dem` / `botmatch`.
- **Tier 1 — Otimização Externa de Topologia CPU & SO *(Opt-in / Zero-Injection)*:**  
  Desativação de `EcoQoS` (`SetProcessInformation`), prioridade `ABOVE_NORMAL`, detecção determinística de topologia (`GetLogicalProcessorInformationEx` — L3/V-Cache em dual-CCD Ryzen e `EfficiencyClass` P/E Intel), posicionamento suave de threads críticas (`SetThreadSelectedCpuSets`) e `NtSetTimerResolution` opcional com restauração ao sair.
- **Tier 2 — Smart Local VPK Pipeline & Panorama Offline *(Opt-in / Zero-Injection, via `citadel/opi_addons/`)*:**  
  Worker CLI efêmero fora de processo (`opi-vpk-tool.exe`, .NET 10) reaproveitando [`ValveResourceFormat @ afc26b9`](https://github.com/ValveResourceFormat/ValveResourceFormat/tree/afc26b9e3a930fcc58da19726c3484a424e6a983) e [`ValvePak @ c3add49`](https://github.com/ValveResourceFormat/ValvePak/tree/c3add494825b3f9076ebf44550eb1e9b16b3c534) para gerar **localmente** (zero redistribuição Valve, zero CSDK de 3 GB se aprovado em `EXP-M03`):
  1. **Binary Mip-Stripping** em `.vtex_c` (`K=1..2`, zero re-encode BCn/LZ4/Zstd);
  2. **Pruning Semântico** de `.vpcf_c` com whitelist fail-closed derivada de `abilities.vdata` / `heroes.vdata` / `npc_units.vdata`;
  3. **Binary LOD-Shifting** em `.vmdl_c` via `m_lodGroupSwitchDistances` (`DATA` KV3);
  4. **Panorama CSS Patcher** offline em `.vcss_c` (blur, `box-shadow`, `opacity-mask` decorativas, `transition`/`@keyframes`).
- **Tier 3 — Camada Gráfica Isolada & Governor *Render-Only* *(Opt-in / Risco VAC Baixo–Médio em VK, Médio em DX11)*:**  
  Preferencialmente **`VK_LAYER_DEADLOCK_OPI`** via `VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS` (zero DLL em `game/bin/win64/`), ou proxy `dxgi.dll` (experimental, se `-vulkan` não for viável): `MipLODBias` seletivo 3D, *Auto-Profiler* DXBC/SPIR-V para bypass ético de pós-FX secundários, DRS + **CAS/NIS** (MIT, **zero Frame Generation**) e *Dynamic Teamfight Governor* **render-only** (`L0..L3` com histerese).
- **Tier 4 — Engine Bridge & Lab Semântico *(Isolado / Experimental / `-insecure` ou Opt-in de Alto Risco)*:**  
  Módulo separado `opi_engine_bridge.dll` reaproveitando o know-how de `deadlock-gsi-dev` (`CreateInterface` `VEngineCvar007`, `SchemaSystem`, `CGameEntitySystem`, `CCitadelUserMessage_Damage`, `CUIEngine::RunScript` + `tier0.dll` `ILoggingListener`) para **correlação causal de laboratório** (habilidades → `p99`), sonda `#4365` e modo *context-aware* do *Teamfight Governor* (`L0..L3` preditivo). **Desativado e fisicamente ausente no `Modo Seguro`.**

### 1.2 Diagrama Mestre de Arquitetura (Ponta a Ponta)

```mermaid
flowchart TD
    UI["UI WebView2 - 5 Views Minimalistas\nSuspensa via TrySuspend durante Jogo/Benchmark"]
    IPC["Bridge IPC JSON Tipada\nuint64 como string / Zero tokens crus"]

    subgraph HOST["DeadlockOPI.exe (C++20 Win32 /MT - Zero GC - Residente)"]
        CORE["opi_core (C++20 puro - Build & ctest 100% Linux CI)"]
        KB["Knowledge Base & Policy Engine\ncatalog 6965 + Fair-Play Hard-Deny + UnverifiedPGI Guard"]
        MERGER["Kv1AstPatcher (3-Way Merge CST Lossless)\nBASE / TARGET / DESIRED"]
        TX["Snapshot & Patch Guard (WAL + SHA-256)\nappmanifest_1422450.acf + steam.exe -shutdown"]
        BACK["BackendSelector\nDXGI Vendor/Driver + Crash .mdmp Rules"]
        CACHE["ShaderCacheManager\nDX/VK/Fossilize (Limpeza Seletiva)"]
        HW["HardwareProbe\nCpuTopology / DXGI VRAM / SMBIOS / IOCTL"]
        OSOPT["Tier 1: OsTopologyOptimizer\nSetThreadSelectedCpuSets + EcoQoS Off + TimerRes"]
        CLASS["BottleneckClassifier\nCPU / GPU / VRAM / Shader / Cap / UI-Decay 5m-35m"]
        BENCH["BenchmarkHarness\nBaseline -> T0 -> T1 -> T2 -> T3 + ABBA Gate"]
        KS["VAC-Readiness & Kill-Switch Guard\n-trusted / build mismatch / crash>=2 / AC dll"]
    end

    subgraph TELEM["Telemetria Zero-Injection (Tier 0)"]
        PM2["PresentMonAPI2Loader (v2.6.1 / ETW)\nFallback: PresentMon.exe CLI MIT"]
    end

    subgraph SIDECAR["Tier 2: opi-vpk-tool.exe (Sidecar .NET 10 Efemero)"]
        VRF["ValveResourceFormat (afc26b9) + ValvePak (c3add49)"]
        VTEX["VtexMipStripper (.vtex_c sem re-encode)"]
        VPCF["VpcfSemanticPruner (VData BFS Whitelist)"]
        VMDL["VmdlLodShifter (SwitchDistances KV3)"]
        VCSS["PanoramaCssPatcher (.vcss_c + engine-facts)"]
    end

    subgraph OPT_T3["Tier 3: Camada Grafica Isolada (Opt-in)"]
        VK["VK_LAYER_DEADLOCK_OPI\nVK_ADD_LAYER_PATH (Zero DLL em win64)"]
        DX["dxgi.dll Proxy (DX11 Experimental)"]
        SHM["Shared Memory Lock-Free\nLocal\\DeadlockOPI_ShmV1 (Seqlock)"]
        GOV["Dynamic Teamfight Governor\nFSM L0..L3 + PID + Histerese"]
    end

    subgraph OPT_T4["Tier 4: Lab / Engine Bridge (Isolado / -insecure)"]
        BRG["opi_engine_bridge.dll\nICvar / SchemaSystem / EntitySys / DamageEvents"]
        PANO_RT["CUIEngine::RunScript + tier0 Probe\nWH_GETMESSAGE + kRestoreScript"]
    end

    GAME["deadlock.exe (AppID 1422450)\ngame/citadel/ + userdata/1422450/"]
    FILES["Alvos Gerenciados:\ngameinfo.gi (ConVars+SearchPaths)\nmachine_convars.vcfg (archive)\nvideo.txt (setting.*)\nlocalconfig.vdf (LaunchOptions)\ncitadel/opi_addons/pak01_dir.vpk"]

    UI <--> IPC
    IPC <--> CORE
    CORE --- KB
    CORE --- MERGER
    CORE --- TX
    CORE --- BACK
    CORE --- CACHE
    CORE --- CLASS
    CORE --- BENCH

    HW --> BACK
    HW --> OSOPT
    BENCH --> CLASS
    BENCH --> TX
    TX --> MERGER
    MERGER --> FILES
    TX --> FILES
    CACHE --> GAME
    OSOPT -.->|"Win32 externo (sem DLL)"| GAME

    PM2 -.->|"ETW read-only"| GAME
    PM2 --> CLASS

    TX -->|"Subprocesso offline (JSONL stdout)"| SIDECAR
    SIDECAR --- VRF
    VRF --- VTEX
    VRF --- VPCF
    VRF --- VMDL
    VRF --- VCSS
    SIDECAR --> FILES

    KS -->|"Default: Safe"| CORE
    KS -->|"Opt-in VK/DX"| OPT_T3
    KS -->|"Lab / -insecure"| OPT_T4
    KS -.->|"Trigger Kill-Switch"| TX

    PM2 --> SHM
    SHM <--> GOV
    GOV --> VK
    GOV --> DX
    BRG -.->|"Apenas escalares agregados (Zero ESP)"| SHM
    BRG --> PANO_RT
    VK -.->|"Loader Khronos"| GAME
    DX -.->|"win64 proxy"| GAME
    BRG -.->|"In-process"| GAME
```

### 1.3 Perfis de Hardware Alvo (Critério Transversal)

| Perfil | Definição | Gargalos Dominantes | Tiers Principais |
| :--- | :--- | :--- | :--- |
| **Perfil A** | iGPU ou dGPU com **2–4 GB VRAM** | *Fill-rate*, banda compartilhada (UMA), `r_texture_pool_size` (`1600 MB`) + `MinStreamingPoolSizeMB` (`1024 MB`) + framebuffers HDR (`Float16HDRBackBuffer`) forçando *VRAM thrashing* / paginação PCIe, texturas sem mip (ex.: mira Vindicta `4096×4096`) `[CONFIRMADO EM FONTE]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md)). | **Tier 0** (`video.txt`, `mat_viewportscale`, FSR) + **Tier 2** (`.vtex_c` `K=1..2`, `.vpcf_c` luzes, `.vcss_c` shadows) + **Tier 3 VK** (`MipLODBias` residual / DRS) |
| **Perfil B** | CPU antiga (`2c/4t–4c/8t`), cache L3 pequeno, **DDR3–DDR4** (possivelmente *single-channel*) | Saturação de 1–2 threads (`Main` / `Render` / `Panorama` / `Audio`), simulação CPU de partículas, `cloth`/`boneflex`/`ragdoll`, *layout/paint* Panorama e *overhead* de apps em segundo plano (WebView2/overlays) `[CONFIRMADO EM FONTE]` ([02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md), [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md)). | **Tier 0** (`dmm-clean` CPU, `UI suspensa`, `EcoQoS` off) + **Tier 2** (`.vpcf_c` `m_nMaxParticles`, `.vmdl_c` LOD-shift, `.vcss_c` animações infinitas). **Não aplicar pinning de afinidade em ≤4 cores!** |
| **Perfil C** | PC médio com quedas severas de **1% low / frametime** em *teamfights* 6v6 e **degradação progressiva após 25–45 min** | Explosão simultânea de partículas/luzes deferidas/transparências em 6v6, latência cross-CCD (Ryzen dual-CCD) ou P+E (Intel híbrido), e provável deriva de sessão pós-30 min (RAM/VRAM/V8/Panorama ou thermal throttling — causa raiz exata `[HIPÓTESE A VALIDAR IN-GAME]`) `[CONFIRMADO EM FONTE]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md), [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md)). | **Tier 0** (`r_vma_defrag_threshold_mb`, monitor *UI-Decay* Min 5→35, shader cache, `fps_max`) + **Tier 1** (CCD/V-Cache ou P-cores) + **Tier 2** (`.vpcf_c` `C_OP_RenderDeferredLight`) + **Tier 3** (*Teamfight Governor*) |

### 1.4 Status VAC, `-trusted` & `UnverifiedPGI` em Dezembro de 2026

1. **Bloqueio de matchmaking (`UnverifiedPGI`):** Desde o build `6417` (`2026-03-27`), `citadel_main_english.txt` contém `Citadel_StartMatchmaking_UnverifiedPGI`: bloqueia entrada em matchmaking se algum membro estiver em *Tools-mode* ou com alterações não suportadas em **7 seções exatas de `gameinfo.gi`**: `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem` e `WorldRenderer` `[CONFIRMADO EM FONTE]` ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)). As seções `ConVars` e `FileSystem` **não** estão na lista atual, porém **`127` ConVars** (`113` não-debug) possuem a flag `gameinfo_cannot_override` ([DMM `catalog.json`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json), [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)).
2. **Infraestrutura VAC / `-trusted` embarcada no binário:** Embora em dez/2026 a comunidade relate operação primariamente *server-side* (sistema "sapo" desde set/2024 e ondas comportamentais em nov/2025 — `r/DeadlockTheGame 1or6yap` / `1ys36vh`), o dump de `deadlock.exe` e `engine2.dll` (`build 6965`) comprova que o cliente **já carrega `-trusted`, `-allow_third_party_software`, `-insecure` e strings `SV: VAC secure mode is activated.`** `[CONFIRMADO EM FONTE]` ([05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)).
3. **Diretriz de engenharia obrigatória:** Projetar **como se `-trusted` e VAC client-side fossem ativados amanhã**. Por isso, **Tier 0/1 são o padrão irrevogável**, **Tier 2** usa `citadel/opi_addons/` com restauração vanilla em 1 clique e monitora enforcement sobre `SearchPaths`, e **Tier 3/4** ficam fisicamente isolados com **Kill-Switch automático** (detecta `-trusted`, mismatch de `buildid`, `crash_counter >= 2`, `DXGI_ERROR_DEVICE_REMOVED`/`VK_ERROR_DEVICE_LOST` ou surgimento de DLL anti-cheat em `game/bin/win64/`).

### 1.5 Linha Vermelha Ética & Competitiva (Inviolável em Todos os Tiers)

O `DeadlockOPI.exe` é estritamente um otimizador de desempenho e consistência de frametime — **nunca** uma ferramenta de vantagem informacional ou quebra de visibilidade. São **permanentemente bloqueados (`HARD_DENY`)**:

- **Zero ESP / wallhack / chams / leitura tática exibida:** nenhum dado de `CGameEntitySystem` / `PlayerDataGlobal_t` (no Tier 4) pode renderizar posição inimiga, cooldowns adversários ou alertas fora da visão natural; apenas **escalares agregados internos** (contagem de heróis em raio, eventos de dano/s, flag *paused*) alimentam o *Governor* ([05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)).
- **Zero remoção de névoa tática, oclusão ou geometria:** `fog_enable 0`, `fog_override`, `r_enable_volume_fog 0`, `r_enable_gradient_fog 0`, `r_enable_cubemap_fog 0`, `r_farz` agressivo (`< 7000`), `r_mapextents 6800`, `sc_disable_culling_boxes`, `sc_only_render_opaque`, `mat_fullbright 1`, `r_drawworld 0`, `r_render_portals 0`, `r_drawdecals 0`.
- **Zero alteração de silhuetas/outlines/parry/telegraphs:** `r_citadel_npr_outlines`, `r_citadel_see_thru_walls_opacity`, `citadel_player_outline_enemies`, `r_citadel_cloak_fresnel_effect`, `r_drawparticles 0`, `r_particle_max_draw_distance`, `r_particle_max_texture_layers < 4`, `cl_ragdoll_limit 0` *(ver reconciliação do Doorman na Seção 2.7)*, e qualquer remoção de `C_OP_RenderSound`, `C_OP_RenderStatusEffectCitadel` ou partículas ligadas a `*Parry*` / `*Ult*` / `m_PreviewPathParticle` em VData ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md), [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md), [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)).
- **Zero alteração de câmera, input, rede ou automação de gameplay:** sem mexer em `citadel_camera_*`, *aim/trigger*, pacotes de `networksystem.dll` ou `cl_drawhud 0` como "preset de jogo".
- **Zero redistribuição de assets Valve:** todo VPK de Tier 2 é gerado 100% localmente a partir do `pak01_dir.vpk` do próprio usuário ([04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md)).
- **Zero *Frame Generation* no caminho competitivo:** nenhuma interpolação de quadros é vendida como "ganho de FPS" ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)).

---

## 2. Resolução de Conflitos, Redundâncias e Sinergias entre as 6 Frentes

Esta seção reconcilia explicitamente contradições, sobreposições e divergências menores detectadas durante a leitura cruzada das specs `01`..`06`, fixando **uma única decisão arquitetural** para cada ponto.

### 2.1 Mip-Stripping Offline (`.vtex_c`) vs `MipLODBias` no Proxy vs `r_texture_stream_mip_bias <= 4`

- **Tensão entre specs:**  
  - [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) propõe `r_texture_stream_mip_bias` até `4` (lembrando que `> 4`, como `6`/`8` no OptiLock, quebra as luzes das *Sinner's Sacrifice* sem o VPK *Sinner's Light Fix*) e [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) confirma via DMM `curated/video.ts` que **`video.txt` vence `gameinfo.gi`** para essa chave.  
  - [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) propõe **Binary Mip-Stripping offline** em `.vtex_c` (`K=1..2`), truncando os maiores mips no disco **sem re-encode BCn/LZ4/Zstd** (economia matemática real de **75% a 93,75%** da VRAM alocada por textura elegível, superando o piso `min: 512` de `r_texture_stream_max_resolution` e cobrindo texturas `nonstreaming`).  
  - [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) propõe **`MipLODBias` seletivo (`+0.5..+1.5`)** em `CreateSamplerState`/`vkCreateSampler` (com `clamp(-4.0, +2.5)` por coexistir com `r_citadel_fsr_enable_mip_bias true`).
- **O que é redundante vs complementar:**  
  - **Empilhar os três cegamente é erro grave:** se o `.vtex_c` já caiu `2048→512` (`K=2`), somar `r_texture_stream_mip_bias = 4` + proxy `+1.5` derrubaria a amostragem efetiva para `~16–32 px` ("massinha"), destruindo leitura competitiva e estourando o bug das *Sinner's Sacrifice*.  
  - **`MipLODBias` (05) não economiza VRAM alocada** — reduz apenas tráfego de amostragem/cache L2 em GPUs limitadas por banda — enquanto **`.vtex_c` (04) economiza VRAM física real** e previne paginação PCIe no Perfil A.
- **Decisão Arquitetural Unificada (Orçamento Combinado `EffectiveMipShift`):**  
  1. **Regra de Teto:** `K_vpk + r_texture_stream_mip_bias + floor(proxyMipBias) <= 4` para texturas de cenário que possam afetar *Sinner's Sacrifice* (a menos que as texturas das *Sinner's* sejam excluídas do stripping ou corrigidas localmente).  
  2. **Modo Pure Safe (sem Tier 2):** escrever `r_texture_stream_mip_bias` **obrigatoriamente em `video.txt`** (espelhando em `gameinfo.gi` apenas se ausente no menu), limitado a `0–1` (Competitivo/Leve), `2` (Ultra Leve) e **`4` máx** (Potato), combinado com `r_texture_stream_max_resolution` (`512`/`1024`) e `r_allow_low_gpu_memory_mode 1`.  
  3. **Modo com Tier 2 ativo (Perfil A):** o `VtexMipStripper` (`K=1` ou `K=2`) assume a redução de VRAM; `r_texture_stream_mip_bias` cai para **`0`** (ou `1` residual) e o `MipLODBias` do proxy Tier 3 fica **desligado** (exceto pulso transitório `+0.5` em `L3` para alívio de banda em iGPU).

### 2.2 Panorama VPK Patcher Offline (`.vcss_c`) vs `CUIEngine::RunScript` Runtime vs `#4361` / `#4365`

- **Contradição factual encontrada entre `02` e `01`/`03`:**  
  - [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) (Seção 4.3A) trata os "5 defeitos de Panorama UI" de [`csgo-osx-linux#4361`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361) (blur `gaussian()` caro por painel, DOM traversals, V8 closure leaks) como se fossem fatos comprovados repetidos no Deadlock.  
  - **[01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) e [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md) corrigem esse equívoco com fontes primárias `[CONFIRMADO EM FONTE]`:**  
    - **`#4361` foi parcialmente REFUTADA** e fechada pelo próprio autor (`Pulcomaru`, `2026-03-19`), que admitiu ter sido gerada por IA sobre o repo arquivado `stefanx111/panorama-cs2` (parado em `2024-02-19`). Os testadores `thouravi` e `Angel-foxxo` mostraram que trocar `gaussian()` por `mipmapgaussian()` **não** deu ganho de FPS no CS2 (o blur é computado em pós-processamento e amostrado) e que não havia leak contínuo de texturas.  
    - **O bug REAL encontrado depois foi [`#4365`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365):** loop infinito na fila `PanelInvalidation` (`CUtlRBTree` em `CUIEngine+0x4E8/0x4EC/0x4F0`) disparado por `ParticleScenePanel` (`startActive="true"`) não removido após `SetVisible(false)` ao alternar ESC/TAB (`0.06 ms/s → 108.34 ms/s` em 2 min; corrigido no CS2 em abril/2026). *(Paralelamente, `#4362` segue aberta sobre degradação de 1 core/estado após partidas longas.)*  
    - **Realidade confirmada no Deadlock (`GameTracking-Deadlock`):** apenas **`6` scripts `.js`** (`async.js` + `5` em `post_game/`), **`0`** ocorrências de `FindChildTraverse`, **`1`** `RegisterForUnhandledEvent` (devidamente desregistrado em `async.js`). Por outro lado, o Deadlock tem **`287` `.css` e `309` `.xml`** (`14` com `gaussian(`, `25` `world-blur`, `98` `box-shadow`, `83` `opacity-mask`, `177` `transition-property`, `176` `animation-iteration-count`). No trace ETW real `N00demo` (`176.61s`), `panorama.dll` consumiu **`79.58 samples/s`** — relevante (~7–8%), porém atrás de `particles` (`208.83`), `client` (`172.03`), `amdxx64` (`154.59`), `rendersystemdx11` (`121.80`), `scenesystem` (`121.29`) e `soundsystem` (`103.34`).
- **O que sobrevive e como reconciliar Via A vs Via B:**  
  1. De `#4361` sobrevive a física real da latência **cross-CCD Ryzen** (`~79–80 ns` Infinity Fabric vs `~15–19 ns` intra-CCD), endereçada no **Tier 1** (`02`).  
  2. **Via A (Offline `.vcss_c` em Tier 2, [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md)) é a rota principal:** custo zero de JS/CPU em runtime, Zero-Injection, sem CSDK de 3 GB se o patcher direto `.vcss_c` (`DATA` UTF-8 + CRC32 + política `SrMa`) passar no teste in-game (`EXP-M03`). **Regra crítica da engine:** **nunca emitir `opacity-mask: none;`** (deletar a declaração inteira!) e validar todos os limites de `panorama.dll` (`2047`/`256`/`4095`/`1023`, sem `+`/`~`, via `engine-facts.json`).  
  3. **Via B (`CUIEngine::RunScript` em Tier 4, [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md)/[05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)) fica restrita ao Lab/Experimental:** nunca substituir Via A para estilos estáticos, e **nunca** alternar `.OpiCombatLowFx` no `#Hud` em alta frequência (risco de *invalidation storm*!). Exige histerese (`enter 300ms`, `exit 3000ms`, `cooldown 5000ms`), `null` (não `""`) para limpar inline styles e `kRestoreScript` no shutdown. Seu maior valor hoje é o **probe diagnóstico** de `5s` via `tier0.dll` para investigar `#4365` no Deadlock (`EXP-M09`). **Jamais** escrever diretamente em `CUIEngine+0x4E8/0x4EC` em matchmaking!

### 2.3 DXVK-Windows vs `-vulkan` Nativo (`FSR 3.1.4` + `XeSS`) vs Proxy DX11 (`dxgi.dll`) vs `VK_LAYER_DEADLOCK_OPI`

- **Conflito menor entre specs:** [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md) ainda menciona DXVK-Windows como possível "Camada 3 opt-in" e sugere `-vulkan` como teste inicial para iGPU/Perfil A (por causa do FSR3). Já [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) e [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) **rejeitam DXVK-Windows** e documentam **bloqueios reais de hardware em `-vulkan`**.
- **Decisão Arquitetural Definitiva:**
  1. **DXVK-Windows (`v3.2.1`) — DESCARTADO da linha de produto:** O Deadlock já embarca `rendersystemvulkan.dll` nativo com `CVkFsr2Upscaler`, **`CVkFsr3Upscaler` (`FSR 3.1.4` via `amd_fidelityfx_vk.dll`)**, **`CVkXessUpscaler`** e `CVkDlssUpscaler` (`[CONFIRMADO EM FONTE]`, [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)). DXVK adiciona camada de tradução D3D11→Vulkan, picos de CPU no loading via GPL, gasto extra de RAM/VRAM (prejudicial no Perfil A) e risco VAC/assinatura ao colocar `d3d11.dll`/`dxgi.dll` em `game/bin/win64/` (`Intel Community 143999`). *(Nota de higiene: `.dxvk-cache`/`DXVK_STATE_CACHE` foram removidos no 2.7; 3.0+ usa `%LOCALAPPDATA%\dxvk`; `DXVK_ASYNC` nunca existiu no DXVK oficial.)*
  2. **Matriz do `BackendSelector` (`-dx11` vs `-vulkan`):**
     - **Intel Arc (`VendorId 0x8086`, A/B-series):** **forçar `-dx11`** por padrão devido a crash documentado `VK_ERROR_DEVICE_LOST` em `-vulkan` ao entrar no Hideout ([Intel `143964`](https://community.intel.com/t/intel-arc-a770-vk-error-device-lost-in-deadlock-vulkan-city-never-sleeps-hideout-crash/143964) / [`143999`](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)).
     - **AMD legado / Boot Camp (`amdvlk64.dll`):** `deadlock.exe` sonda o Vulkan loader *mesmo sob `-dx11`* e crasha no logo da Valve → **forçar `-dx11` + `VK_ICD_FILENAMES=none` escopado exclusivamente no processo filho** ([02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)).
     - **iGPUs antigas sem `VulkanRequireSubgroupWaveOpSupport` / `VulkanRequireDescriptorIndexing`:** checar extensões exigidas por `gameinfo.gi`; se ausentes, **forçar `-dx11`** (com FSR2 ou NIS/CAS espacial) ([05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)).
     - **NVIDIA Turing+ / AMD RDNA2–4 modernos:** não há vencedor universal de FPS médio (`HyperPC` mostra Radeon mais rápida em DX11; CS2 ago/2026 mostra DX11 `907` vs VK `819`, enquanto outros citam melhor variância de frametime em VK). **Default Windows = `-dx11`**, oferecendo **A/B assistido para `-vulkan`** (que destrava `FSR 3.1.4` e `XeSS` nativos e `VK_LAYER_DEADLOCK_OPI`), com fallback automático para `-dx11` se houver crash no boot. **Nunca** forçar *"Prefer layered on DXGI Swapchain"* no driver NVIDIA (bugs `xemu #2845` −50% FPS e `Windows-Dev-Performance #139` Win11 24H2 + Discord — [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md)).
  3. **`VK_LAYER_DEADLOCK_OPI` vence Proxy DX11 (`dxgi.dll`) no Tier 3:** a explicit layer Khronos via `VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS` põe **zero arquivos em `game/bin/win64/`** e evita gravar `HKLM\...\ExplicitLayers` (que updates de driver costumam apagar — `Vulkan-Ecosystem #38`, [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md)). Já `dxgi.dll` side-by-side exige wrapping de `CRenderContextDx11_SoftwareCommandLists` (*deferred contexts*), arrisca *Loader Lock* e colide frontalmente com futuro `-trusted`.
  4. **Por que `apex-compute/ANR`, `OptiScaler`, `LSFG 4` e `Special K` ficam FORA:**
     - [`apex-compute/ANR`](https://github.com/apex-compute/ANR) (`FG-V.B20`, nov/2026): **não** otimiza FPS base nem renderização Source 2; hoje entrega apenas `ANR FG` (beta fechada sobre **OptiScaler** GPL-3.0) + `nr-record` (sem licença SPDX). Requer **DLSS-G nativo** — o Deadlock habilita apenas `SupportsDLSS 1` (SR, **sem DLSS-G**!), falha em DX11→DX12 (`#105`), Optimus (`#77`) e causa `DEVICE_REMOVED` (`#97`), além de ~214 MB de VRAM e latência extra de interpolação ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)). Aproveitamos apenas o *conceito* de captura/replay A/B offline do `nr-record`.
     - `LSFG 4` (`2026-12-18`): captura externa WGC (baixo risco VAC), porém o 1º quadro intermediário exige **~60% mais carga de GPU vs 3.1**, aumenta *input lag* e piora Perfil A/B ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md)).
     - `OptiScaler`: GPL-3.0, perda ~10% em DX11on12 e aviso explícito contra jogos online ([05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)).
     - `Special K`: injeção `dxgi.dll` + driver kernel `WinRing0x64.sys` com CVEs de escalação de privilégio ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md)).

### 2.4 LOD-Shifting Binário (`.vmdl_c`) vs `meshoptimizer` vs `sc_instanced_mesh_lod_bias*` vs `r_lod`

- **Fato confirmado:** **`r_lod` e `r_rootlod` NÃO existem no dump `6965`** ([01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)), e **`sc_force_lod_level` é `cheat gameinfo_cannot_override`** ([02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md), [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md)).
- **`meshoptimizer` offline ([04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md)) e decimação em runtime ([05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md)):** **Inviáveis no MVP / descartados em runtime.** Modelos modernos do Deadlock substituíram `VBIB` por blocos **`MVTX` + `MIDX` + `MDAT`** (e `MSLT` meshlets), e `VRF` lança `NotImplementedException` em `VBIB.cs:1048` (sem serializer de vértice/índice/meshlet). Em runtime, *skinning*, `EncodeVertexBuffer 1`, `SplitDepthStream 1` e *reverse depth* inviabilizam decimação em `DrawIndexed`.
- **Decisão Unificada:** Combinar **Tier 0** (`sc_instanced_mesh_lod_bias` / `_shadow`, `sc_screen_size_lod_scale_override` — afeta apenas instâncias, Zero-VPK) com **Tier 2** (`VmdlLodShifter` alterando **`m_lodGroupSwitchDistances`** no bloco `DATA` KV3, preservando `MVTX`/`MIDX`/`MDAT`/`PHYS`/`m_hitboxsets` verbatim e excluindo `models/heroes/**`, `models/npc/**`, `models/objectives/**`). **Armadilha proibida:** nunca zerar entradas de `m_refLODGroupMasks` — máscara `0` significa *"sempre visível em todos os LODs"* (`ModelLodInfo.cs:164`, [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md))!

### 2.5 Stack do App: `C++20 Win32 + WebView2` vs `ValveResourceFormat`/`ValvePak` (.NET 10) vs Rust

- **Tensão entre specs:** [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md) recomenda **`C++20 Win32 + WebView2`** (reuso direto de `DeadlockGSI-Launcher.exe`, `/MT`, `~1–4 MB`, zero GC, ABI C nativa 1:1 com `PresentMonAPI.h`, e `opi_core` 100% testável em Linux CI com GCC/Clang + ASan/UBSan), mas descarta `.NET` como host residente. Já [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) e [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md) dependem criticamente de **`ValveResourceFormat @ afc26b9`** e **`ValvePak @ c3add49`** (**C# .NET 10**, MIT), únicos com `BinaryKV3.Serialize()` (v4/v5, LZ4/Zstd), `Panorama.Serialize()`, `Package.Save()` (VPK v2 multi-chunk 100 MiB) e validação `Resource.Read()`.
- **Decisão Arquitetural (*Host Nativo + Sidecar Efêmero*):**  
  1. **Host residente (`DeadlockOPI.exe`):** **C++20 Win32 + WebView2** (`/std:c++20 /EHsc /O2 /W4 /utf-8 /MT`), mantendo o runtime **mínimo durante gameplay** (WebView2 suspenso via `ICoreWebView2_3::TrySuspend`, meta de overhead `<= 1.5%` FPS médio / `<= 2.0%` 1% low no Perfil B).  
  2. **Sidecar offline (`opi-vpk-tool.exe`):** **C# .NET 10 CLI** (chamado **somente com `deadlock.exe` fechado** para gerar/reconstruir `citadel/opi_addons/pak01_dir.vpk`, reportando progresso via **JSONL em stdout**). Ao terminar, encerra e devolve **100% da RAM** ao SO! Como [`VRF AGENTS.md`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/AGENTS.md) alerta que Native AOT exige `-p:CheckAot=true` por riscos de reflexão, empacotar inicialmente como *self-contained single-file trimmed* (testado em CI) e avaliar AOT só depois.  
  3. **Quando Rust faria sentido?** Apenas se o projeto fosse *greenfield* (sem reaproveitar `DeadlockGSI-Launcher.exe`) e quisesse eliminar totalmente o tamanho do sidecar .NET em disco (usando `vpkmerge`/`morphic::kv3` + port manual de `VtexMipStripper` e `ModelLodInfo`). Hoje o ganho de velocidade de entrega e confiabilidade dos parsers VRF/ValvePak em C# compensa amplamente o sidecar offline.

### 2.6 Telemetria (PresentMon vs Hooks), `.dem` Automation & Protocolo Multi-Arquivo (`UnverifiedPGI` / `archive` / `USRLOCAL`)

- **Telemetria:** Em **produção (Tier 0–3)**, **somente `PresentMon API v2.6.1` / ETW out-of-process** (+ `IDXGIAdapter3::QueryVideoMemoryInfo` + fallback `PresentMon.exe` CLI MIT; `pmSetTelemetryPollingPeriod(500)` e `pmSetEtwFlushPeriod(250)` em sessão longa; privilégio Admin herdado do padrão `DeadlockGSI-Launcher.exe` ou grupo `Performance Log Users`). Hooks internos (`deadlock-gsi-dev`, `05`) **nunca** entram no caminho de telemetria padrão — só no **Tier 4 / Lab `-insecure`**.
- **Automação `.dem`:** [06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md) prova que Deadlock usa `PBDEMS2` / `playdemo` (via `deadlock-dolly`, que porém usa `-dev -insecure` + DLL). Como `+playdemo` / `+demo_gototick` / `timedemoquit` **sem `-insecure`** são **`[HIPÓTESE A VALIDAR IN-GAME]`**, o Harness **obriga fallback em 3 modos**: **(1)** `.dem` CLI em tempo real **`demo_timescale 1`** *(nunca `timedemo` fast-forward, pois distorce pacing/VSync!)*; **(2)** `.dem` semi-assistido (comando 1-clique + detecção ETW de estabilidade); **(3)** `citadel_botmatch_6v6_spectator.cfg` / Sandbox / Hideout.
- **Roteamento Obrigatório Multi-Arquivo & Invariantes `gameinfo.gi`:**  
  1. **Unificar o patcher:** usar **o AST/CST 3-Way Merge lossless de [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)** (preserva trivia, comentários, blocos aninhados `rate`/`speaker_config` e chaves duplicadas!), usando marcadores canônicos `// BEGIN DeadlockOPI` / `// END DeadlockOPI` ([06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md), substituindo `// <OPI_START>` de `01`) apenas para inserções novas — resolvendo incidentes como [DMM #875](https://github.com/deadlock-mod-manager/deadlock-mod-manager/issues/875).  
  2. **7 seções `UnverifiedPGI` intocáveis:** `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer` (mais `PGIVersion`, `ResourceCompiler`, `BakedLighting` herdados de `TARGET`).  
  3. **ConVars `archive` (`437` no dump `6965`):** conforme provado em [`Sqooky#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102) ([02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)), editar `archive` em `gameinfo.gi` **é ignorado** para jogadores existentes! Roteamento automático obrigatório: `archive` → **`machine_convars.vcfg`**; `setting.*` → **`video.txt`** (preservando `VendorID`/`DeviceID`, **sem `attrib +R`** pois o menu reseta — reconciliar pré-launch!); demais válidas → **`gameinfo.gi` (`ConVars {}`)**.  
  4. **`UserSettingsPathID "USRLOCAL"`:** **jamais comentar/remover** (força modo Low Violence com heróis roxos Drifter/Mina — [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)).  
  5. **`FileSystem/SearchPaths`:** preservar `Game_UILanguage citadel_*LANGUAGE*` (fontes de heróis) e `Game_LowViolence`; ao adicionar VPK, **inserir explicitamente `Mod citadel` e `Write citadel`** (evita `FATAL ERROR: Unable to read default keybinding configuration user_keys_default` — `#102`).  
  6. **`localconfig.vdf`:** exigir **`steam.exe -shutdown` gracioso (até 60 s, nunca `TerminateProcess`)** antes de gravar `LaunchOptions` ([06](file:///home/antigravity/deadlock-opi-research/docs/specs/06-benchmark-and-app-ux.md)).

### 2.7 Reconciliação de Divergências de Contagem e Detalhes Menores

| Divergência Encontrada | Specs Envolvidas | Explicação / Fato Confirmado | Decisão Canônica (`DeadlockOPI.exe`) |
| :--- | :---: | :--- | :--- |
| **`5.127` ConVars vs `4.927` ConVars** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) vs [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) | `01` lê `DMM catalog.json` (`2026.12.26-1`), que inclui **`4.800` ativas + `127` bloqueadas = `4.927` vivas** (idêntico ao `DumpSource2/convars.txt` de `02`!) **+ `194` removidas + `6` `notConvar` = `5.127`**. | Exibir ambos os conceitos separados: `4.927` vivas (build `6965`) + `200` entradas históricas/inválidas para auditoria. |
| **`target_build 6905` vs `ClientVersion 6965`** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) vs [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)/[04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md)/[05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) | `6905` (`2026-12-10`) é o último *stock `gameinfo.gi`* arquivado no histórico DMM; `6965` (`2026-12-25`, `7710b45d`) é o snapshot mais recente de `GameTracking-Deadlock`. | Ancorar catálogo e testes no snapshot **`6965`**, mantendo histórico `6905` para testes de *diff/rebase*. |
| **`127` vs `1.110` bloqueadas `gameinfo_cannot_override`** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) vs [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) | **`127`** (`113` não-debug) carregam explicitamente `gameinfo_cannot_override` no dump `6965`. O `cvars_we_cannot_set.txt` do Sqooky (`1.110` linhas) agrega também *cheats*/devonly/flags estendidas. | Bloquear **todas** as `cheat` + `gameinfo_cannot_override` + `replicated` em Tier 0/1 (contagem exata por flag). |
| **`cl_ragdoll_limit` (Fair-Play vs OK)** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) vs [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) | `01` alerta (via DMM `consensus.ts`/`rules.ts`) que alterar `cl_ragdoll_limit` pode ocultar indicador da **ult do Doorman**; `02` classificava `0`/`3`/`8` como `OK`. | **Fail-closed:** bloquear `cl_ragdoll_limit 0` e reter `cl_ragdoll_limit` fora dos presets padrão até validação cega com o Doorman em `EXP-M06`. |
| **`panorama_max_fps`, `r_citadel_enable_pano_world_blur`, `panorama_disable_blur`, `panorama_disable_render_target_cache`** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md), [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md) | `panorama_max_fps`, `panorama_max_overlay_fps`, `r_citadel_enable_pano_world_blur` e `AllowPanoramaMipGeneration` **não existem** no dump `6965`. `panorama_disable_blur` **existe** (`false`, `developmentonly hidden defensive`). `panorama_disable_render_target_cache` tem default C++ `true`, **mas** o `gameinfo.gi` stock define **`"0"`** (cache ligado!). | Descartar as 4 ausentes; manter `panorama_disable_render_target_cache "0"`; testar `panorama_disable_blur` em release (`EXP-M05`). |
| **`-novid` e `-nojoy` (placebo vs sugestão)** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md) vs [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) | `02` achou strings em `launch_options.txt` e sugeriu `-novid -nojoy -dx11`; `01` prova que stock `gameinfo.gi` já desliga joystick (`cl_joystick_enabled 0`, `panorama_joystick_enabled 0`) e flags não geram FPS in-game. | **NÃO** adicionar `-novid`, `-nojoy`, `-threads` ou `-high` por padrão; emitir **apenas** `-dx11` ou `-vulkan` (e `+exec deadlock_opi` se usado). |
| **`citadel/opi_addons/pak01_dir.vpk` vs `citadel/addons/pak95_dir.vpk`** | [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) vs [03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md) | `04` propõe pasta isolada `opi_addons/` (estilo `DeadLockyAddons`); `03` usa `addons/pak95_*` com risco de colisão `pak01..pak99`. | Padrão = **`citadel/opi_addons/pak01_dir.vpk`** (isolado, uninstall em 1 pasta, zero colisão!). Modo compatibilidade `addons/pak95_*` apenas se usuário quiser mods cosméticos vencendo o OPI. |
| **`r_texture_pool_size` (`256` vs `768` vs `1600`)** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md), [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) | `01` cita `256` MB (`dmm-clean`); `02` propõe `768`/`1024`/`1600`/`VRAM×0.6`; `04` alerta que reduzir pool sem cortar mips gera *eviction thrashing*! | Calcular `pool_size` como função de `(VRAM_Budget, MipStrip_K)` e calibrar em `EXP-M07` (nunca `256 MB` sem mip-stripping!). |
| **`r_particle_max_detail_level 0` vs `1–2`** | [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) vs [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) | `02` usa `0` em Ultra Leve/Potato; `05` pede cautela com telegraphs e prefere `1–2`. | **Default seguro `>= 1`** até auditoria visual cega (Blind A/B) confirmar que `0` não suprime telegraphs (`EXP-M06`). |
| **`r_citadel_upscaling` enum (`0..4`)** | [01](file:///home/antigravity/deadlock-opi-research/docs/specs/01-sota-and-bottlenecks.md), [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md), [05](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md) | `01` (`video.ts`): `0=Stretch, 1=FSR, 2=FSR2, 3=FSR3, 4=DLSS`; `05` (GameBanana): `0=Off, 2=FSR2, 4=DLSS` (XeSS indefinido). | Marcar enum exato de FSR3/XeSS no Vulkan como `[HIPÓTESE A VALIDAR IN-GAME]` em `EXP-M02`. |
| **`r_farz` / `r_size_cull_threshold_shadow` (cheat)** | [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) vs [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) | `#102` (build `6819`) viu ambos aplicarem via `gameinfo.gi` mesmo com flag `cheat` sem `gameinfo_cannot_override`. | Manter **ambas bloqueadas** nos presets (e `r_farz < 7000` em `HARD_DENY` ético). |
| **`mat_vsync`** | [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) | Inexistente como ConVar no dump `6965`; existe apenas como `setting.mat_vsync` em `video.txt`. | Rotear exclusivamente para `video.txt`. |

---

## 3. Matriz Comparativa Unificada de Todas as Alternativas

> Legenda: **Tier** = `T0`..`T4`, `Desc.` = Descartado, `Bloq.` = Bloqueado/Linha Vermelha. Ganhos qualitativos calibrados pelas evidências das specs `01`..`06` — **nenhum percentual universal é prometido antes de medição Windows (`EXP-M*`)**.

| Técnica | Tier | Ganho CPU | Ganho GPU | Ganho 1% Low | Redução VRAM | Perfis Beneficiados (A/B/C) | Clareza Competitiva | Risco VAC | Resistência a Patches | Esforço | Status de Verificação |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :--- |
| **`video.txt` gerenciado** (Sombras, SSAO, Fog Quality, Bloom/DoF, `mat_viewportscale`, FSR/DLSS, `r_low_latency`) | T0 | Baixo–Médio | **Alto** | Médio–Alto | Médio | **A**, B, C | Alta (preserva mira/UI) | Nenhum | Alta (AST preserva `DeviceID`) | Baixo | `[CONFIRMADO EM FONTE]` (ganho exato `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **Roteamento `archive` → `machine_convars.vcfg`** (`enable_boneflex`, `violence_*`, `fps_max`, `citadel_video_preset`, `engine_no_focus_sleep`, `snd_mixahead`) | T0 | Médio | Baixo | Médio | Baixo | **B**, C, A | Alta | Nenhum | Alta | Baixo | `[CONFIRMADO EM FONTE]` (`#102`/dump `6965`) |
| **Patcher 3-Way KV1 `gameinfo.gi`** (`ConVars {}` ativas `dmm-clean`, preserva `USRLOCAL` e 7 seções `UnverifiedPGI`) | T0 | **Médio–Alto** | Médio | **Médio–Alto** *(ref. CompLock Linux +14,3%)* | Baixo–Médio | A, **B**, **C** | Alta (filtro Fair-Play) | Nenhum | **Alta** (rebase por `buildid`) | Médio | `[CONFIRMADO EM FONTE]` (efetividade `devonly` em `6965` `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **ConVars `release` de memória/partículas/sombras** (`r_allow_low_gpu_memory_mode`, `r_vma_defrag_threshold_mb`, `r_citadel_disable_particle_lights`, `lb_barnlight_shadowmap_scale`, `r_citadel_drop_shadow_update_frequency`) | T0 | Médio | Médio | **Médio–Alto** | **Médio** | **A**, B, **C** | Alta | Nenhum | Alta | Baixo | `[CONFIRMADO EM FONTE]` (flags `release`; delta `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **Seletor Inteligente Backend (`-dx11` / `-vulkan` + regras Intel Arc & `VK_ICD_FILENAMES=none` `amdvlk64`)** | T0 | Baixo–Médio | Variável (vendor) | **Alto (estabilidade)** | Baixo | **A**, B, C | Alta | Nenhum | Alta | Baixo–Médio | `[CONFIRMADO EM FONTE]` (crashes Arc/`amdvlk64`; A/B `6965` `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **`-vulkan` nativo + `FSR 3.1.4` (`CVkFsr3Upscaler`) / `XeSS` (`CVkXessUpscaler`)** | T0 | Baixo–Médio | **Alto** (GPUs compat.) | Médio | Médio | **A** (modernas), C | Alta | Nenhum | Alta | Baixo | `[CONFIRMADO EM FONTE]` (strings DLL; enum/ganho `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **Gestão & Limpeza Seletiva de Shader Cache** (pós-patch / driver / regressão) | T0 | Baixo | Nulo | **Alto** (elimina *stutter*) | Baixo | A, B, **C** | Alta | Nenhum | Alta | Baixo | `[CONFIRMADO EM FONTE]` |
| **Patch Guard (`appmanifest_1422450.acf`) + Snapshots WAL SHA-256 + `localconfig.vdf` (`steam -shutdown`)** | T0 | Infra | Infra | Infra (evita regressão pós-patch) | Infra | A, B, C | Alta | Nenhum | **Muito Alta** | Médio | `[CONFIRMADO EM FONTE]` |
| **Telemetria Externa `PresentMon API v2.6.1` / ETW + `DXGI QueryVideoMemoryInfo` + fallback CLI** | T0 | Infra (`≤1.5%` overhead) | Infra | Infra (viabiliza *gate*) | Infra | A, B, C | Alta | **Nenhum** (zero-injection) | Alta | Médio | `[CONFIRMADO EM FONTE]` (métricas VK/PSO DX11 `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **Harness Auto-Tuning `.dem` (`demo_timescale 1` / semi-assistido / `botmatch`) + ABBA + Detector *UI-Decay*** | T0 | Infra | Infra | Infra (elimina placebo) | Infra | A, B, **C** | Alta | Nenhum | Média (`playdemo` CLI) | Médio–Alto | `[HIPÓTESE A VALIDAR IN-GAME]` (CLI sem `-insecure`) |
| **`OsTopologyOptimizer`** (`GetLogicalProcessorInformationEx` + `SetThreadSelectedCpuSets` CCD/V-Cache ou P-core) | T1 | Médio (dual-CCD/P+E) | Nulo | **Alto** (dual-CCD / híbrido) | Nulo | **C** (dual-CCD/P+E); *Zero em ≤4c* | Alta | Nenhum | Alta | Médio | `[CONFIRMADO EM FONTE]` (APIs Win32; delta `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **`EcoQoS` Off (`SetProcessInformation`) + `ABOVE_NORMAL_PRIORITY_CLASS`** | T1 | Baixo–Médio | Nulo | Médio (notebooks/Win11) | Nulo | **B**, **C**, A (laptop) | Alta | Nenhum | Alta | Baixo | `[CONFIRMADO EM FONTE]` (APIs Win32; delta `[HIPÓTESE A VALIDAR IN-GAME]`) |
| **`NtSetTimerResolution(0.5 ms)` (escopo app vs `GlobalTimerResolutionRequests=1`)** | T1 | Baixo | Nulo | Baixo–Médio (frame cap) | Nulo | B, C *(pior bateria)* | Alta | Nenhum | Média (Win11 policy) | Baixo | `[HIPÓTESE A VALIDAR IN-GAME]` (pode ser placebo sem reg. Win11) |
| **`MMCSS ("Games")` externo (`AvSetMmThreadCharacteristicsW`)** | Desc. | N/A | N/A | N/A | N/A | — | N/A | N/A | N/A | N/A | `[CONFIRMADO EM FONTE]` (**só afeta *calling thread*** — inviável sem injeção) |
| **Binary Mip-Stripping em `.vtex_c` (`K=1..2`, zero re-encode BCn/LZ4/Zstd)** | T2 | Baixo (banda UMA) | Médio (banda/cache) | **Alto** (elimina *thrashing*) | **Altíssima (75%–93,75% / tex)** | **A**, **C**, B (APU) | Alta (exclui UI/herói) | Baixo *(vigiar `addons`)* | Alta (rebuild incremental) | Médio | `[CONFIRMADO EM FONTE]` (layout/VRF); runtime `FALLBACK_BITS` `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Pruning Semântico `.vpcf_c`** (`BinaryKV3.Serialize` + whitelist BFS `1.842` `.vpcf` VData + `m_bDisableOperator`/`m_bDisableChild`) | T2 | **Alto** | **Alto** (luzes deferidas) | **Altíssimo (6v6)** | Baixo–Médio | **C**, **B**, **A** | **Alta** (fail-closed VData) | Baixo | Alta (re-deriva do VData) | Alto | `[CONFIRMADO EM FONTE]` (`vpkmerge` em `.vsndevts_c`); `.vpcf_c` `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Panorama `.vcss_c` Offline Patcher** (direto VRF / fallback `Reduced_CSDK_12`: `box-shadow`, `opacity-mask` decor., `transition`/`@keyframes`) | T2 | Médio (UI thread) | Médio (overdraw/blend) | Médio–Alto *(menus/6v6)* | Baixo–Médio | A, **B**, **C** | Alta (preserva máscaras estrut.) | Baixo | Alta (AST CSS + `engine-facts`) | Médio | `[CONFIRMADO EM FONTE]` (formato/limites); `.vcss_c` sem `SrMa` `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Panorama `.vcss_c` apenas `gaussian()` → `mipmapgaussian()`** (`#4361`) | T2 | Nulo–Baixo | Nulo–Baixo | Nulo–Baixo | Nulo | A *(talvez `none`)* | Alta | Baixo | Alta | Baixo | `[HIPÓTESE A VALIDAR IN-GAME]` (refutado ganho em CS2 `#4361`) |
| **Binary LOD-Shifting em `.vmdl_c`** (`m_lodGroupSwitchDistances` em `DATA` KV3; exclui heróis/objetivos) | T2 | Médio (submissão) | Baixo–Médio | Médio | Baixo | **B**, C, A | Alta (hitbox/física intactos) | Baixo | Alta | Médio | `[CONFIRMADO EM FONTE]` (schema/VRF); visual `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Vindicta Scope Downscale (`4096² → 1080p`) + Sinner's Light Fix (local)** | T2 | Nulo | Baixo | Médio (ao mirar/lutar) | **Alto** (pico pontual) | **A**, C | Alta | Baixo | Média (asset alvo) | Baixo | `[CONFIRMADO EM FONTE]` (ecossistema Sqooky/OptiLock) |
| **Simplificação `.vmat_c` (stub `4×4` em texturas aux., sem tocar `F_*`)** | T2 (v2) | Baixo | Médio | Baixo–Médio | Médio | **A**, C | Alta | Baixo | Média | Médio | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Mutação de flags `F_*` em `.vmat_c` (sem recompilar `.vcs`)** | Desc. | N/A | N/A | N/A | N/A | — | Baixa (risco magenta) | Baixo | Baixa | Alto | `[CONFIRMADO EM FONTE]` (risco de combo ausente no `.vcs`) |
| **Patching `.vxml_c` offline (remover/editar AST `LaCo` BinaryKV3)** | Adiado | Baixo | Baixo | Baixo | Nulo | — | Média (risco `Unable to find child`) | Baixo | Baixa | Alto | `[HIPÓTESE A VALIDAR IN-GAME]` (evitar no MVP) |
| **`meshoptimizer` offline em `.vmdl_c` (`MVTX`/`MIDX`/`MSLT`)** | Adiado | Médio | Baixo–Médio | Baixo–Médio | Baixo | B, A | Média | Baixo | Baixa | **Muito Alto** | `[CONFIRMADO EM FONTE]` (`VBIB.cs:1048` = `NotImplementedException`) |
| **`VK_LAYER_DEADLOCK_OPI`** (`VK_ADD_LAYER_PATH`: `MipLODBias` seletivo + *Auto-Profiler* SPIR-V + CAS/NIS) | T3 | Nulo (GPU-side) | **Alto** | Médio–Alto (DRS 6v6) | Baixo (banda) | **A**, **C** | Alta (vetos 2D/UI/shadow) | **Baixo–Médio** (zero DLL em `win64`) | Alta (zero hashes fixos) | **Alto** | `[CONFIRMADO EM FONTE]` (Khronos spec); ganho/vetos `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Proxy DX11 (`dxgi.dll` / `d3d11.dll`: `MipLODBias` + *Auto-Profiler* DXBC + DRS/CAS/NIS)** | T3 | Nulo (GPU-side) | **Alto** | Médio–Alto | Baixo | **A** (iGPU s/ VK), C | Alta (com vetos) | **Médio** (`-trusted` risco) | Média (`SoftwareCommandLists`) | **Alto** | `[HIPÓTESE A VALIDAR IN-GAME]` (`KnownDLLs`/loader Win10-11) |
| **`Dynamic Teamfight Governor` — *Render-Only*** (FSM `L0..L3` + PID + histerese) | T3 | Baixo | **Alto (6v6)** | **Muito Alto** | Médio (em `L3`) | **A**, **C** | Alta (0 *pumping*) | Baixo–Médio (via VK layer) | Alta | Alto | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`Dynamic Teamfight Governor` — *Context-Aware*** (`deadlock-gsi-dev` SEH + `DamageEvents` agregados) | T4 | Baixo | **Alto (6v6)** | **Altíssimo** *(preditivo)* | Médio | **B**, **C**, A | Alta (zero ESP!) | **Médio–Alto** (DLL in-process) | Média (pattern scan + Schema) | **Muito Alto** | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Hooks Nativos Source 2 (`VEngineCvar007`, `ParticleSystemMgr003`, `SceneSystem_002`)** | T4 | **Alto** (pré-draw) | Médio | **Alto** | Médio | **B**, **C** | Alta (sem `cheat`) | **Alto** (`StripDevelopmentFlags`) | Média–Baixa (patches) | **Muito Alto** | `[CONFIRMADO EM FONTE]` (interfaces); efeito `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Panorama Runtime Via B (`CUIEngine::RunScript` + `WH_GETMESSAGE` + `.OpiCombatLowFx` + probe `tier0`)** | T4 | Médio (se histerese ok) | Baixo–Médio | Médio (ou *piora* s/ cooldown) | Nulo (diagn. leak) | B, **C** (diagnóstico) | Alta (nunca oculta info) | **Alto** (DLL + `WH_GETMESSAGE`) | Média–Baixa | Alto | `[CONFIRMADO EM FONTE]` (GSI padrão); ganho líquido `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Zerar `CUIEngine+0x4E8/0x4EC` (`PanelInvalidation` `#4365` em memória)** | Bloq. | Alto *(se bug existir)* | N/A | Alto *(se bug existir)* | N/A | C *(só se `#4365` reproduzir)* | Alta | **Altíssimo** (escrita engine) | Muito Baixa | Alto | `[HIPÓTESE A VALIDAR IN-GAME]` (pesquisa `-insecure` only) |
| **`DXVK-Windows` (`v3.2.1` — `d3d11.dll`/`dxgi.dll` em `win64/`)** | Desc. | Negativo (GPL loading) | Baixo–Médio (legado) | Negativo–Médio | **Negativo** (RAM/VRAM extra) | Nenhum (superado por `-vulkan`) | Alta | **Médio–Alto** (`win64` DLL) | Média | Baixo | `[CONFIRMADO EM FONTE]` (rejeitado por `01`/`02`/`05`) |
| **`OptiScaler` (`v0.9.5`/`v10` — `dxgi.dll` + D3D11on12 + GPL-3.0)** | Desc. | Negativo | Baixo (~−10% interop) | Negativo | Negativo | Nenhum | Média | **Alto** (aviso anti-cheat) | Baixa | Médio | `[CONFIRMADO EM FONTE]` (incompatível online) |
| **`apex-compute/ANR` (`FG-V.B20` — Frame Gen via OptiScaler, exige DLSS-G)** | Desc. | **0% ganho CPU** | **0% FPS base** (FG) | Negativo (latência) | **Negativo (~214 MB VRAM)** | Nenhum | Baixa (artefatos) | **Alto** (OptiScaler) | Baixa (beta fechada) | Médio | `[CONFIRMADO EM FONTE]` (**sem DLSS-G no Deadlock!**) |
| **`Lossless Scaling` (`LSFG 4` — captura WGC externa)** | Desc. | 0% | **Negativo (~+60% 1º frame vs 3.1)** | Negativo (input lag) | Negativo | Nenhum (competitivo) | Baixa (mira/oclusão) | Baixo (externo) | Alta | Baixo | `[CONFIRMADO EM FONTE]` (contra-indicado competitivo) |
| **`Special K` (`SKIF` — `dxgi.dll` + `WinRing0x64.sys`)** | Desc. | Negativo | Nulo | Marginal (DX11) | Nulo | Nenhum | Alta | **Alto + CVE Kernel** | Baixa | Baixo | `[CONFIRMADO EM FONTE]` (risco segurança + VAC) |
| **Decimação de vértices em runtime (`DrawIndexed`/`vkCmdDrawIndexed`)** | Desc. | Catastrófico | Catastrófico (staging/CS) | Catastrófico | Negativo | Nenhum | Quebra silhueta/depth | Alto | Zero | Muito Alto | `[CONFIRMADO EM FONTE]` (inviável com skinning/`SplitDepthStream`) |
| **Culling cego de *draw calls* no proxy 5A (`DrawIndexedIndirect`/meshlets)** | Desc. | Nulo | Baixo | Instável | Nulo | Nenhum | **VIOLAÇÃO** (apaga projéteis) | Médio–Alto | Zero | Alto | `[CONFIRMADO EM FONTE]` (agregados por meshlets) |
| **Edição das 7 seções `UnverifiedPGI` em `gameinfo.gi`** | Bloq. | Baixo–Médio | Médio–Alto *(hipotético)* | Baixo–Médio | Baixo | Nenhum (bloqueia fila!) | Média (crash `DistanceField=0`) | **Bloqueio de fila** | Muito Baixa | Baixo | `[CONFIRMADO EM FONTE]` (`build 6417+`) |
| **Placebos Source 1 / Flags mortas (`-threads`, `-high`, `-novid`, `-nojoy`, `mat_queue_mode`, `cl_forcepreload`, `r_lod`, `panorama_max_fps`, `r_citadel_enable_pano_world_blur`, `dsd_slow_cpu`)** | Desc. | **0 ou Negativo** (`-threads`/`-high`) | 0 | **0 ou Negativo** | 0 | Nenhum | Alta | Nenhum | Zero | Zero | `[CONFIRMADO EM FONTE]` (ausentes/removidos ou prejudiciais) |
| **Overrides `FAIRPLAY_VIOLATION`** (`fog_enable 0`, `r_farz<7000`, `r_drawdecals 0`, `r_drawparticles 0`, `mat_fullbright`, `r_citadel_npr_outlines`, `r_render_portals 0`, `cl_ragdoll_limit 0` [Doorman], `r_particle_max_texture_layers<4`) | Bloq. | Variável | Variável | Variável | Baixo | **PROIBIDO** | **VIOLAÇÃO ÉTICA / GAME-BREAKING** | Alto | Baixa | — | `[CONFIRMADO EM FONTE]` (Linha Vermelha) |
| **Driver `Threaded optimization` (OpenGL) & `NVIDIA layered DXGI Swapchain` forçado** | Desc. | 0 | **Negativo (−50% em bugs)** | Negativo | 0 | Nenhum | Alta | Nenhum | Baixa | Baixo | `[CONFIRMADO EM FONTE]` (`xemu #2845` / `Win11 24H2 #139`) |

---

## 4. Top Inovações Inéditas ("O que ainda não existe no Deadlock")

Ordenadas por **`ROI × Viabilidade Técnica`** (maior impacto mensurável nos Perfis A/B/C com menor risco de ban/quebra pós-patch):

1. **#1 — Patcher Semântico 3-Way KV1 Multi-Alvo + Watchdog `appmanifest_1422450.acf` (`Tier 0`)**  
   - *Por que ninguém construiu ainda:* `OptimizationLock` e `OptiLock` usam cópia monolítica de arquivo ou regex Python linha-a-linha ([02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md)); `deadlock-mod-manager` (`DMM`) gerencia `gameinfo.gi` e `catalog.json` mas sofre incidentes de sobrescrita (`#875`) e não orquestra `machine_convars.vcfg` (`archive`) + `video.txt` + `localconfig.vdf` (`steam.exe -shutdown`) numa única transação WAL; `deadtune` e `shiv` não fazem rebase semântico automático disparado por `buildid` nem classificam ConVars mortas/bloqueadas em *runtime loop*.  
   - *Diferencial:* 100% Zero-Injection, sobrevive a patches semanais da Valve, respeita `UnverifiedPGI`, corrige `archive` silenciosamente ignorados (`#102`), preserva `USRLOCAL` e coexistência com `DMM`.  
   - *Ponte `deadlock-gsi-dev`:* disciplina de separação core puro (`opi_core` testável em Linux sem `deadlock.exe`), `settings.json` hot-reload e validação SHA-256.

2. **#2 — Binary Mip-Stripping Zero Re-Encode em `.vtex_c` Guiado por Orçamento de VRAM (`Tier 2`)**  
   - *Por que ninguém construiu ainda:* Todo mod atual de textura (`Sqooky Texture Downscaler WIP`, `Vindicta Scope`, `deadtune`) depende de re-encodar ou redistribuir/baixar pacotes ou compilar via SDK pesado. A constatação binária de [04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md) de que os mips ficam **do menor para o maior** no fim do arquivo (permitindo truncar `K=1..2` sem descomprimir LZ4/Zstd nem re-encodar BC7/DXT, economizando 75%–93,75% da VRAM!) ainda **não existe** em nenhuma ferramenta pública do Deadlock.  
   - *Diferencial:* Executa em segundos localmente sobre o `pak01_dir.vpk` do próprio usuário, sem redistribuição de assets Valve, escolhendo primeiro as maiores texturas de cenário para atingir o orçamento de 2 GB / 4 GB VRAM (Perfil A).  
   - *Ponte `deadlock-gsi-dev`:* padrão local `AssetSync` (extração do `pak01_dir.vpk` do usuário + cache incremental + `ValveResourceFormat`/`ValvePak`).

3. **#3 — Pruning Semântico de `.vpcf_c` com Whitelist Fail-Closed via VData (`Tier 2`)**  
   - *Por que ninguém construiu ainda:* Packs de GameBanana apagam partículas às cegas (quebrando telegraphs/fair-play), enquanto `r_particle_max_detail_level` e `cl_particle_max_count` são controles globais cegos. Ninguém cruzou os **`1.842` `.vpcf` únicos** referenciados em `abilities.vdata`, `heroes.vdata` e `npc_units.vdata` com propagação BFS (`m_Children` + `m_hFallback`) usando `BinaryKV3.Serialize()` (provado in-game em `vpkmerge`) para desligar `C_OP_RenderDeferredLight` / `C_OP_RenderVolumetricEmitter` apenas em `AMBIENT`/`SECONDARY` ([04](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md)).  
   - *Diferencial:* Ataca diretamente o principal gargalo de **1% low em teamfights 6v6** (Perfis B/C, `particles.dll` = `208.83 samples/s` no ETW!) mantendo 100% dos *parries*, *ultimates*, *AoEs* e cues de som.  
   - *Ponte `deadlock-gsi-dev`:* reuso direto da infraestrutura de leitura de `abilities.vdata`/`heroes.vdata`/`npc_units.vdata` (e `MurmurHash2LowerCase` `0x31415926` para mapear habilidades → partículas).

4. **#4 — Auto-Tuning Científico por Replay (`.dem`) + Detector Longitudinal de *UI-Decay* (Min 5 → Min 35) (`Tier 0`)**  
   - *Por que ninguém construiu ainda:* `OptimizationLock`, `OptiLock`, `CompLock`, `DMM`, `deadtune` e `shiv` param no botão *"Apply"*. `CapFrameX` e `PresentMon` medem capturas curtas sem saber o que é `gameinfo.gi`, `appmanifest` ou deriva entre o minuto 5 e o minuto 35.  
   - *Diferencial:* Fecha o loop *Baseline → Camada → Gate Estatístico (ABBA / `2×noise_floor`) → Keep/Rollback* usando apenas ETW externo (**zero-injection**) e detecta especificamente a degradação pós-25–45 min do **Perfil C**, sem confundir com *thermal throttling*.  
   - *Ponte `deadlock-gsi-dev`:* reuso direto do host **C++20 Win32 + WebView2** (`DeadlockGSI-Launcher.exe`), UAC `requireAdministrator` para ETW, `uint64` como string JSON, concorrência sem callback sob mutex e **Lab Mode** opcional para calibrar o classificador contra eventos reais.

5. **#5 — Patcher Binário Standalone `.vcss_c` Sem `resourcecompiler.exe` (Zero-CSDK / Zero-Dota2) (`Tier 2`)**  
   - *Por que ninguém construiu ainda:* `rszyma/deadlock-modbox` e `mntbliss/Deadlock-QoL-HUD-Mod` exigem `Reduced_CSDK_12` (~3 GB + Wine/Nix); `Hantu-Raya/sr2compiler` exige Dota 2 Workshop Tools instalado. Nenhum otimizador explorou o fato de `.vcss_c` guardar **UTF-8 plano** no bloco `DATA` (`CRC32` + `ImageEntry[]`) reserializável via `VRF` com validação automática contra os limites desmontados de `panorama.dll` (`engine-facts.json`) ([03](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md)).  
   - *Diferencial:* Patcher CSS *patch-resilient* (AST semântica, zero diff por linha) em `< 2s`, acessível para PCs fracos sem espaço para 3 GB de SDK. *(Pendente `EXP-M03`.)*

6. **#6 — `Thread-Group Affinity Profiler` Externo (`Tier 1`)**  
   - *Por que ninguém construiu ainda:* Process Lasso exige configuração manual por nome de thread e não diferencia automaticamente CCD com 3D V-Cache (`Cache.Size` `96 MiB` vs `32 MiB`) de CCD comum nem identifica threads `Main`/`Render`/`Panorama` sem DLL. O design de [02](file:///home/antigravity/deadlock-opi-research/docs/specs/02-engine-config-and-os.md) usa `GetLogicalProcessorInformationEx` + `EnumWindows` + `ThreadQuerySetWin32StartAddress` (apenas base/tamanho de DLLs) + `SetThreadSelectedCpuSets` (*soft placement*) sem injetar nada.  
   - *Ponte `deadlock-gsi-dev`:* reaproveita o conceito de `FindGameThread()` (janela principal SDL/Source 2) e arquitetura de threads Source 2 documentada em `hooks-and-panorama.md`.

7. **#7 — *Dynamic Teamfight Governor* (`L0..L3` + *Auto-Profiler* SPIR-V/DXBC Zero-Hardcode) (`Tier 3 / Tier 4`)**  
   - *Por que ninguém construiu ainda:* Toda solução do ecossistema é **estática** (força o jogador a rodar borrado no *lane* só para sobreviver ao *6v6*). Em `Tier 3`, opera em modo *render-only* via `VK_LAYER_DEADLOCK_OPI` (zero DLL em `win64/`, zero FG, **CAS/NIS MIT** + histerese anti-*pumping*). Em `Tier 4` (Lab/Opt-in), torna-se **preditivo** antecipando a rampa pré-colisão de *teamfights*!  
   - *Ponte `deadlock-gsi-dev`:* `SchemaSystem` dinâmico + `CGameEntitySystem` (`kChunkSize=512`, `m_bDormant`) + `CCitadelUserMessage_Damage` (msgId `300`) + `CUIEngine::RunScript` (`WH_GETMESSAGE`) + `tier0.dll` `ILoggingListener` — já dominados no projeto GSI, usados **estritamente** para escalares agregados (zero ESP) e correlação causal offline (`habilidade → p99 ms`, `EXP-M10`).

---

## 5. Os 3 Caminhos de Produto Recomendados

| Dimensão | **Caminho A — Pure Safe** *(100% Zero-Injection / VAC-Proof)* | **Caminho B — Modular Híbrido** *(RECOMENDADO)* | **Caminho C — Engine Lab** *(Máxima Agressividade)* |
| :--- | :--- | :--- | :--- |
| **Escopo de Tiers** | **Tier 0 + Tier 1** *(nenhum VPK, nenhuma DLL, nenhuma layer)* | **Tier 0 + Tier 1 + Tier 2 (`opi_addons/` opt-in) + Tier 3 (`VK_LAYER` opcional só após validação)** *(Tier 4 apenas em build Lab `-insecure` separado)* | **Todos os Tiers (0 → 4)** em runtime, incluindo `dxgi.dll` proxy, `VEngineCvar007` (`StripDevelopmentFlags`) e `CUIEngine::RunScript` |
| **Ganho Esperado — Perfil A** *(iGPU / 2–4 GB VRAM)* | **Médio–Alto** (`video.txt`, `mip_bias <= 4`, `mat_viewportscale`, FSR2/3 nativo, `r_allow_low_gpu_memory_mode`) | **Altíssimo** (soma **Binary Mip-Stripping `.vtex_c` −75% a −93,75% VRAM/tex** + poda de luzes `.vpcf_c` + `.vcss_c` shadows) | **Altíssimo+** (marginal sobre B: `MipLODBias` residual/DRS dinâmico + bypass pós-FX) |
| **Ganho Esperado — Perfil B** *(CPU antiga / DDR3–4)* | **Médio–Alto** (`dmm-clean` CPU, `machine_convars.vcfg`, `EcoQoS` off, WebView2 suspenso) | **Alto** (soma poda `m_nMaxParticles` em `.vpcf_c` + LOD-shift `.vmdl_c` + remoção animações infinitas `.vcss_c`) | **Alto+** (`ParticleSystemMgr003`/hooks pré-draw + ConVars `defensive` em tempo real) |
| **Ganho Esperado — Perfil C** *(6v6 1% low & 25–45 min)* | **Médio** (`r_vma_defrag_threshold_mb`, CCD/P-core, monitor *UI-Decay*, shader cache, `fps_max`) | **Muito Alto** (soma poda `C_OP_RenderDeferredLight` em 6v6 + menor pressão no pool de VRAM após 30+ min + *Governor render-only* `VK_LAYER`) | **Máximo teórico** (*Governor* preditivo *context-aware* + probe/mitigação `#4365` em runtime) |
| **Risco VAC / `UnverifiedPGI`** | **Efetivamente Nulo** (`ConVars` seguras, zero `UnverifiedPGI`, zero DLL/VPK) | **Nulo no padrão (T0/T1); Baixo em T2** (`opi_addons/` c/ 1-click vanilla); **Baixo–Médio em T3 VK** *(com Kill-Switch)* | **Alto** (DLL in-process, `WH_GETMESSAGE`, mutação `ConVarData`, `dxgi.dll` sob futuro `-trusted`) |
| **Esforço de Engenharia** | **Baixo–Médio** (4–6 semanas MVP) | **Médio–Alto** (MVP T0/T1 + v1 T2 em +4–6 semanas + T3 VK em v2) | **Muito Alto** (manutenção contínua de pattern scans + engenharia reversa) |
| **Custo de Manutenção Pós-Patch** | **Mínimo** (só sincronizar `catalog.json` / `convars.txt`) | **Baixo–Médio** (`opi-vpk-tool` auto-reconstroi por `buildid` + VData; T3 zero hashes hardcoded) | **Alto** (offsets/vtables/`ICvar`/IDs XML quebram em patches semanais) |
| **Veredito** | Excelente como **MVP** / modo padrão de segurança absoluta. | **Melhor equilíbrio ROI × segurança × inovação inédita.** Cobre A, B e C em profundidade sem expor contas ao VAC. | Manter **apenas como projeto irmão de pesquisa (`-insecure` / Sandbox / Replay)** para gerar dados causais (`EXP-M10`) que alimentam o Caminho B! |

---

## 6. Roadmap Faseado (MVP → v1 → v2)

### 6.1 Separação Estrita: Linux CI (Agora) vs Rig Windows MSVC + Deadlock Real

| Fase | **O que construir e testar AGORA em Linux CI** *(zero Windows, zero `deadlock.exe`)* | **O que exige Rig Windows MSVC + Deadlock Real** |
| :--- | :--- | :--- |
| **Fase 0 — Desbloqueio Empírico (`Lab Experiments`)** | Scripts offline sobre `GameTracking-Deadlock@7710b45d` (`abilities/heroes/npc_units.vdata`, 287 `.css`, `gameinfo.gi` stock/Sqooky/OptiLock/Kaizuchaneru) e fixtures `VRF` (`BC7_testgrid`, `ATI2N`, `lod_test.vmdl_c`, `flame_dash_light.vpcf_c`). Varredura de `ParticleScenePanel` nos 309 `.xml` (checando se padrão `#4365` existe no Deadlock). | Executar a bateria crítica **`EXP-M01` → `EXP-M07`** (abaixo) antes de congelar presets padrão ou promover Tier 2/3. |
| **Fase 1 — MVP (`Caminho A`, Tier 0 + Tier 1 base)** | **`opi_core` (C++20 puro, CMake + GCC/Clang + ASan/UBSan + `ctest`):** `Kv1AstPatcher` (round-trip byte-a-byte em stock `678` linhas, Sqooky `1.506`, OptiLock `1.215`, `rate {}` aninhado, duplicatas), `3-Way Merge` (regressão `DMM #875`), `ConVarCatalog` (regras `archive`/`cannot_override`/`removed`/`notConvar`/`HARD_DENY`), `SnapshotTx` WAL + `appmanifest` (`StateFlags`), `BackendSelector` mockado, `CpuTopologyProbe` mockado (7950X3D, 13700K, i5-7400), `TelemetryModel` (CSV PresentMon v2, `1% low avg/integral`), `BottleneckClassifier` (7 classes sintéticas), `BenchmarkHarness` (ABBA + thermal invalidation), `PrivacySanitizer` + testes JS da UI (`node --test`). | Compilar `DeadlockOPI.exe` em MSVC x64 (`/MT`, WebView2 static loader, UAC `requireAdministrator` / `Performance Log Users`), implementar `PresentMonAPI2Loader` + fallback CLI, `Win32/DXGI/SMBIOS/IOCTL` probe, `steam.exe -shutdown` (60s), `TrySuspend` WebView2, `SetThreadSelectedCpuSets` + `EcoQoS` off. Validar `EXP-M01`, `EXP-M02`, `EXP-M05`..`EXP-M08`. |
| **Fase 2 — v1 (`Caminho B`, Tier 2 `opi-vpk-tool.exe`)** | **Sidecar C# .NET 10 (`dotnet test` no Linux — SDKs 8/10 já instalados!):** `VtexMipStripper` bit-exact (`GenerateBitmap(0)` == original `mip K`, `REDI`/`RED2` SHA-256 intactos), `VpcfSemanticPruner` (`1.842` `.vpcf` VData BFS + `m_nBehaviorVersion >= 5` + fail-closed), `VmdlLodShifter` (`m_lodGroupSwitchDistances`, sem `mask=0`), `SemanticCssPatcher` + `EngineLimitsValidator` (nos 287 `.css`, idempotência, zero `opacity-mask: none`), `VpkBuilder` (`ValvePak` v2 `WriteChunkSize=100 MiB`, `Source2Viewer-CLI --vpk_verify`). | Validar `EXP-M03`, `EXP-M04` e `EXP-M06` (aceitação in-game de `.vcss_c` sem `SrMa`, `.vtex_c` com `FALLBACK_BITS`, `.vpcf_c` v4/v5, `.vmdl_c` LOD-shift, *Blind A/B* de fair-play, rebuild incremental pós-patch simulado e 1-Click Vanilla). Se `EXP-M03` falhar → ligar adaptador `Reduced_CSDK_12`. |
| **Fase 3 — v2 (`Caminho B+` Tier 3 VK + Lab Tier 4 opcional)** | `opi_vk_layer.so` testada em Linux **Mesa Lavapipe + `VK_LAYER_KHRONOS_validation`** (`0` VUID errors em `vkCreateSampler` / `vkCmdWriteTimestamp` / `pNext`), testes unitários do *Teamfight Governor* FSM+PID (TSan no seqlock `OpiSharedStateV1`), testes do classificador de *samplers* (`0` falsos positivos em `NEVER_BIAS`), hashing `XXH3-64` em SPIR-V/DXBC sintéticos. | Validar `EXP-M09` (`#4365` / 45–60 min), `EXP-M10` (Lab `deadlock-gsi-dev` `DamageEvents → p99`), `EXP-M11` (`VK_LAYER_DEADLOCK_OPI` em Windows + `MipLODBias` + `Auto-Profiler`), `EXP-M12` (*Governor render-only* vs *context-aware*), `EXP-M13` (Kill-Switch `-trusted`/crash/build mismatch). *(Proxy DX11 `dxgi.dll` somente se houver demanda residual de GPUs sem Vulkan e `EXP-M14` aprovar.)* |

### 6.2 Grafo de Dependência dos Experimentos Críticos Bloqueadores (`EXP-M*`)

```mermaid
flowchart LR
    E1["EXP-M01: UnverifiedPGI\n(ConVars + opi_addons)"] --> E5["EXP-M05: ConVars devonly/release\ne precedencia video.txt"]
    E1 --> E3["EXP-M03: .vcss_c sem SrMa\n& .vtex_c FALLBACK_BITS"]
    E1 --> E4["EXP-M04: .vpcf_c v4/v5\n& .vmdl_c LOD-shift"]
    E2["EXP-M02: DX11 vs Vulkan\n+ enum FSR3/XeSS + PresentMon caps"] --> E7["EXP-M07: Benchmarks A/B/C\n(T0+T1+T2 & pool_size)"]
    E3 --> E6["EXP-M06: Blind A/B Fair-Play\n(Sinner, Doorman, telegraphs, blur)"]
    E4 --> E6
    E5 --> E7
    E6 --> E7
    E2 --> E8["EXP-M08: CLI .dem sem -insecure\n+ overhead OPI Perfil B"]
    E7 --> E9["EXP-M09: Drift 25-45 min\ne sonda #4365 ESC/TAB"]
    E9 --> E10["EXP-M10: Lab GSI (-insecure)\nDamageEvents -> p99"]
    E2 --> E11["EXP-M11: VK_LAYER_DEADLOCK_OPI\nMipLODBias + Auto-Profiler"]
    E10 --> E12["EXP-M12: Governor Render-Only\nvs Context-Aware"]
    E11 --> E12
    E11 --> E13["EXP-M13: Auditoria -trusted\n& Kill-Switch"]
```

| ID Unificado | Origem (`01`..`06`) | Bloqueia qual decisão? | Critério Binário Go / No-Go |
| :--- | :--- | :--- | :--- |
| **`EXP-M01`** | `01:EXP-07`, `02:EXP-02`, `04:EXP-01`, `06:E5` | Matchmaking com `ConVars {}` + `opi_addons/` + DMM + `steam -shutdown` | Fila oficial (solo/party) aceita `ConVars` seguras + `citadel/opi_addons/` sem `UnverifiedPGI`; 100% rollback SHA-256 em `localconfig.vdf` e `gameinfo.gi`. |
| **`EXP-M02`** | `01:EXP-01`, `02:EXP-07/09`, `05:E3/E6`, `06:E2/E6` | Matriz `BackendSelector`, enum `r_citadel_upscaling`, métricas `PM_METRIC_*` | Mapeia DX11 vs Vulkan por vendor (incl. Intel Arc), valores exatos de FSR3/XeSS e quais `PM_METRIC_*` retornam `AVAILABLE` (com/sem HAGS). |
| **`EXP-M03`** | `03:EXP-01`, `04:EXP-01` | Viabilidade **Zero-CSDK** (`.vcss_c`) e **Zero Re-encode** (`.vtex_c`) | `.vcss_c` (`SrMa` mantido/removido) carrega sem erros no VConsole; `.vtex_c` (`K=2`, LZ4/Zstd, `FALLBACK_BITS` verbatim) renderiza nítido em mip `K=2`. |
| **`EXP-M04`** | `04:EXP-02/03`, `03:EXP-02` | Viabilidade de pruning `.vpcf_c`, LOD-shift `.vmdl_c` (e `.vxml_c` s/ `LaCo`) | Engine aceita `BinaryKV3.Serialize` (v4 Uncomp vs v5 LZ4) honrando `m_bDisableOperator`/`m_bDisableChild` (`ver>=5`) e `m_lodGroupSwitchDistances` sem flicker/colisão quebrada. |
| **`EXP-M05`** | `01:EXP-03/04/10`, `02:EXP-01`, `03:EXP-05`, `05:E5` | Limpeza definitiva de *no-ops* em `gameinfo.gi` | Tabela `efetivo == desejado` para ConVars `developmentonly`/`hidden` (incl. `panorama_disable_blur`, `r_citadel_disable_particle_lights`, precedência `video.txt`, `-threads`/`-high`/`r_low_latency`). |
| **`EXP-M06`** | `02:EXP-03`, `04:EXP-06`, `03:EXP-03/04` | Gate de **Fair-Play & Legibilidade** (presets + Panorama blur/#4361) | Blind A/B 6v6: zero perda de *telegraphs* (`r_particle_max_detail_level 0/1`, `cl_ragdoll_limit` vs **Doorman**!), luzes *Sinner's Sacrifice* OK em `mip_bias=4`, e delta real de `gaussian` vs `mipmapgaussian` vs `none` + `box-shadow` + `@keyframes`. |
| **`EXP-M07`** | `01:EXP-02`, `02:EXP-04/05/06`, `04:EXP-04/05` | Calibração real **Perfis A/B/C** (`pool_size`, Tier 1 CPU Sets, `EcoQoS`/`TimerRes`) | Ganho ≥ 3% em `1% low`/`p99` (acima do ruído) para manter cada alavanca; queda mensurável de VRAM/eviction no Perfil A; zero regressão em quad-core. |
| **`EXP-M08`** | `06:E1/E4/E7` | Automação `.dem` default & overhead do app em Perfil B | `+playdemo` estável `>= 9/10` (senão Modo 2/3); overhead `DeadlockOPI` suspenso **≤ 1,5% FPS avg / ≤ 2,0% 1% low**; SMBIOS/L3 acerto `>= 90%`. |
| **`EXP-M09`** | `01:EXP-05`, `02:EXP-08`, `03:EXP-06/08`, `05:E7`, `06:E3` | Causa raiz do **Perfil C (25–45 min)** e `#4365` no Deadlock | 2 partidas seguidas (45–60 min) + spam ESC/TAB 10×: separar VRAM leak vs RAM/V8 vs `PanelInvalidation` vs throttling; validar `r_vma_defrag_threshold_mb` e limiar `min35/min5 >= 1.25`. |
| **`EXP-M10`** | `01:EXP-06`, `03:EXP-07` | Correlação causal *Lab (`-insecure`)* | Top-10 habilidades/cenários (`m_nSubclassID` + `DamageEvents`) responsáveis pelo pior `p99` em 6v6; custo isolado de `SetHasClass('OpiCombatLowFx')`. |
| **`EXP-M11`** | `05:E2/E4` | Tier 3 `VK_LAYER_DEADLOCK_OPI` (Windows real) | 0 VUID errors, 0 borrado em Panorama/fontes/minimapa/sombras, economia `>= 1.0 ms` GPU no *Auto-Profiler* ético. |
| **`EXP-M12`** | `05:E8` | *Dynamic Teamfight Governor* (`render-only` vs `context-aware`) | `1% low >= 90%` do estático `L3`, mantendo nitidez `L0` em `>= 70%` do tempo, zero *pumping* visível. |
| **`EXP-M13`** | `05:E9` | Segurança & Rollback do Tier 3/4 | Forçar `-trusted`, drift de `buildid`, `crash_counter=2` e `DEVICE_REMOVED` → 100% rollback limpo para Tier 0. |
| **`EXP-M14`** *(Opcional)* | `05:E1`, `03:EXP-08`, `04:EXP-08` | Proxy DX11 (`dxgi.dll`), downscale UI `.vtex_c` (`paper_tile_1k`), `.vmat_c` stub `4×4` | Só executar se houver demanda comprovada após `EXP-M07` e `EXP-M11`. |

---

## 7. Checklist de Decisões para Próxima Etapa (Plano de Implementação)

Marque/confirme os 10 pontos abaixo para destravar o repositório de código e iniciar a **Fase 1 (Linux CI + scripts da Fase 0)**:

- [ ] **1. Caminho de Produto:** Confirmar **Caminho B — Modular Híbrido (Recomendado)** *(MVP = Tier 0/1 Pure Safe; v1 = Tier 2 VPK local; v2 = Tier 3 `VK_LAYER` opcional; Tier 4 apenas em build Lab `-insecure`)* — ou optar por **A (Pure Safe definitivo)** / **C (Engine Lab)**.
- [ ] **2. Stack & Sidecar:** Confirmar **Host `DeadlockOPI.exe` em C++20 Win32 + WebView2** (`/MT`, reuso de `DeadlockGSI-Launcher.exe`) + **Sidecar offline `opi-vpk-tool.exe` em C# .NET 10** (*self-contained trimmed*, jsonl stdout, encerra após build). *(Alternativa: tudo em Rust + port manual de codecs VRF.)*
- [ ] **3. Pasta de Montagem do Tier 2:** Confirmar padrão **`game/citadel/opi_addons/pak01_dir.vpk`** (isolada, zero colisão com mods `addons/pak01..99`, com `Mod citadel` + `Write citadel` explícitos) + opção *Compatibilidade* em `citadel/addons/pak95_dir.vpk`.
- [ ] **4. Política de Fallbacks de Ferramentas:** Confirmar **(a)** `PresentMonAPI2Loader` (com opção de instalar `PresentMonSharedService` MSI verificado) + fallback **`PresentMon.exe` CLI**; **(b)** se `EXP-M03` falhar para `.vcss_c`, usar **`Reduced_CSDK_12`** como adaptador opcional (sem forçar download de 3 GB no padrão).
- [ ] **5. Política de Backend Gráfico:** Confirmar **`-dx11` default no Windows**, *hard-block* de `-vulkan` em **Intel Arc** (e `VK_ICD_FILENAMES=none` escopado para `amdvlk64.dll`), A/B assistido para **`-vulkan`** (`FSR 3.1.4` / `XeSS` / `VK_LAYER`), e **DXVK-Windows / OptiScaler / ANR / LSFG 4 / Special K fora do produto**.
- [ ] **6. Escopo do MVP (Fase 1):** Confirmar inclusão no MVP de: `Kv1AstPatcher` 3-Way (`gameinfo.gi` + `machine_convars.vcfg` + `video.txt`), `localconfig.vdf` via `steam.exe -shutdown`, `appmanifest` Patch Guard, `PresentMon` + classificador (incl. *UI-Decay* 5m→35m), harness `.dem` 3 modos, `HardwareProbe` + `BackendSelector`, `ShaderCacheManager`, e `OsTopologyOptimizer` (Tier 1 opt-in).
- [ ] **7. Política de Elevação / Privilégio:** Confirmar `requireAdministrator` (padrão `DeadlockGSI-Launcher.exe`, simplifica ETW/PresentMon e `OpenThread`) vs alternativa *worker* elevado sob demanda / grupo `Performance Log Users`.
- [ ] **8. Guardrails Conservadores Ativados por Padrão:** Confirmar retenção de `cl_ragdoll_limit` (risco Doorman) e `r_particle_max_detail_level 0` (risco *telegraphs*) fora dos presets padrão até aprovação no `EXP-M06`; confirmar remoção de `-novid`/`-nojoy`/`-threads`/`-high` das launch options geradas.
- [ ] **9. Licença & Nome do Repositório:** Confirmar se o código será privado/MIT/GPL-3.0 (lembrando que `VRF`, `ValvePak`, `PresentMon`, `CAS` e `NIS` são **MIT**; **não** embutir código GPL-3.0 de `OptimizationLock`/`OptiLock`/`DMM`/`OptiScaler` diretamente se o projeto não for GPL-3.0!).
- [ ] **10. Acesso ao Rig de Validação Windows:** Informar quais perfis reais de hardware estarão disponíveis (A: iGPU/2–4 GB VRAM, B: CPU antiga, C: PC médio) para priorizar a ordem de execução de `EXP-M01` → `EXP-M09` assim que o núcleo Linux CI estiver verde.

---

*Fim da Arquitetura Mestre Consolidada — Agent-7 (Chief Architect & Synthesizer).*
