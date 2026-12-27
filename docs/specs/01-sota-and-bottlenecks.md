# Spec 01 — Auditoria SOTA, Ecossistema Deadlock & Taxonomia de Gargalos (`DeadlockOPI.exe`)

> **Autor:** Agent-1 (SOTA & Bottleneck Auditor)  
> **Data da auditoria:** 2026-12-27  
> **Escopo:** Pesquisa técnica, auditoria de repositórios/ferramentas reais, separação de *real vs placebo*, taxonomia de gargalos Source 2 / Deadlock, riscos VAC/fair-play e especificação de arquitetura e base de conhecimento para `DeadlockOPI.exe`.  
> **Regra de evidência:** Toda ConVar, struct, flag, formato ou afirmação técnica está classificada explicitamente como **`[CONFIRMADO EM FONTE]`** (com URL exata) ou **`[HIPÓTESE A VALIDAR IN-GAME]`**. Nenhum offset, ganho percentual universal ou comportamento in-game não medido foi inventado.  
> **Perfis de hardware alvo:**  
> - **Perfil A:** iGPU ou dGPU com pouca VRAM (2–4 GB VRAM)  
> - **Perfil B:** CPU antiga / poucos núcleos / cache L3 pequeno / DDR3–DDR4  
> - **Perfil C:** PC médio com quedas severas de *1% low* / *frametime* em *teamfights* 6v6 e degradação progressiva após 25–45 min

---

## 1. Resumo Executivo & Hipótese Central

A comunidade de Deadlock já possui um ecossistema maduro de **edição estática** de configuração (`gameinfo.gi`, `video.txt`) e empacotamento de VPKs de performance — liderado por [Sqooky/Sqooky-configs-or-Optimizationlock](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock), [dacooderr/OptiLock](https://github.com/dacooderr/OptiLock), [deadlock-mod-manager/deadlock-mod-manager](https://github.com/deadlock-mod-manager/deadlock-mod-manager), [simulieren/deadtune](https://github.com/simulieren/deadtune) e [rszyma/deadlock-modbox](https://github.com/rszyma/deadlock-modbox) `[CONFIRMADO EM FONTE]`.

No entanto, a auditoria de código e dados reais (dezembro de 2026) revela **três rupturas estruturais** que inviabilizam continuar resolvendo performance apenas com *presets* estáticos copiados da internet:

1. **Bloqueio progressivo pela Valve (`UnverifiedPGI` + `gameinfo_cannot_override`):**  
   - Em `citadel_main_english.txt` (build `6417`, `2026-03-27`), a Valve adicionou a string `Citadel_StartMatchmaking_UnverifiedPGI`: *"Unable to enter matchmaking while any party member is running Tools-mode, or has unsupported changes to the following sections of their 'gameinfo.gi': Engine2, MaterialSystem2, NetworkSystem, Particles, RenderSystem, SceneSystem, WorldRenderer"* `[CONFIRMADO EM FONTE]` ([GameTracking-Deadlock `citadel_main_english.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/resource/localization/citadel_main/citadel_main_english.txt), [DMM `curated/rules.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/rules.ts)).  
   - **Achado crítico:** o texto **atual** não menciona a seção `ConVars` (ao contrário do alerta antigo citado em [Sqooky README](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock) e na [thread #122053 do fórum](https://forums.playdeadlock.com/threads/valve-please-optimize-the-game-before-you-disallow-configs.122053/)), **mas** a Valve adicionou a flag `gameinfo_cannot_override` diretamente às ConVars mais sensíveis — **127 bloqueadas** (113 não-*debug*) no dump mais recente do catálogo (`convarBuild: 6965`, versão `2026.12.26-1`) `[CONFIRMADO EM FONTE]` ([DMM `catalog.json`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json)). Em `Sqooky/Sqooky-configs-or-Optimizationlock`, o arquivo [`cvars_we_cannot_set.txt`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/cvars_we_cannot_set.txt) lista **1.110 linhas** de ConVars marcadas com `gameinfo_cannot_override` (incluindo *cheat*/*developmentonly*) `[CONFIRMADO EM FONTE]`.
2. **Obsolescência silenciosa e mitos de Source 1:**  
   - O catálogo `catalog.json` do Deadlock Mod Manager identifica **194 ConVars removidas** (`removed`) e **6 entradas que sequer são ConVars** (`notConvar`, ex.: `cl_interp`, `mat_set_shader_quality`, `enable_priority_boost`, `vprof_on`) ainda presentes em configs comunitárias `[CONFIRMADO EM FONTE]` ([DMM `catalog.json`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json), [DMM `curated/removed.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/removed.ts)).  
   - Até mesmo o `gameinfo.gi` ativo do OptimizationLock contém ConVars já removidas (`panorama_max_fps`, `r_particle_explicit_fetch`, `r_texture_stream_resolution_bias`), bloqueadas (`r_texture_lod_scale`) ou já iguais ao padrão stock (`r_particle_batch_collections`) `[CONFIRMADO EM FONTE]` ([Sqooky `gameinfo.gi`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/Sqooky's%20.gi/gameinfo.gi), [GameTracking-Deadlock `gameinfo.gi`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi)).  
   - Além disso, `video.txt` tem **precedência** sobre `gameinfo.gi` para opções do menu de vídeo (`r_citadel_shadow_quality`, `r_texture_stream_mip_bias`, `r_citadel_ssao_quality`, `r_citadel_fog_quality`, `r_citadel_upscaling`, `r_low_latency`, `fps_max`, `mat_viewportscale`) `[CONFIRMADO EM FONTE]` ([DMM `curated/video.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/video.ts), [DMM `curated/consensus.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/consensus.ts)).
3. **Ausência total de diagnóstico em runtime e ciclo fechado (Closed-Loop):**  
   - **Nenhuma** ferramenta auditada mede `CPU busy vs GPU busy`, *1% low* / *0.1% low* segmentado por fase de partida (*laning*, *mid-game*, *teamfight* 6v6, degradação 25–45 min), pressão de VRAM ou saúde da fila do Panorama UI (`CUIEngine`), nem executa benchmark A/B reversível com *rollback* automático `[CONFIRMADO EM FONTE]`.

**Hipótese Central do `DeadlockOPI.exe`:**  
Para os Perfis A, B e C, o maior ganho líquido *VAC-safe* e duradouro após o *City Never Sleeps* (`2026-09-29`, build `6711`) não virá de empilhar mais centenas de ConVars não verificadas em `gameinfo.gi`, mas de um **otimizador standalone orientado a diagnóstico real (*closed-loop*)** que combine:
1. Um motor **Zero-Injection por padrão** que audita `gameinfo.gi` + `video.txt` + *launch options* + backend gráfico (`-dx11` vs `-vulkan` vs DXVK 3.x) + caches de shader + estado do SO (afinidade CCD/P+E, planos de energia, overlays concorrentes), descartando ConVars mortas/bloqueadas/placebo e bloqueando alterações *unfair* ou de risco `UnverifiedPGI`.
2. Um **Knowledge Base Engine** (JSON versionado por `build` do Deadlock) com classificação explícita *Real / Dependente de Hardware / Ignorado (`video.txt`) / Bloqueado (`gameinfo_cannot_override`) / Removido / Placebo / Risco Fair-Play / Risco `UnverifiedPGI`*.
3. Uma camada **opcional e isolada de telemetria diagnóstica** (usando ETW/PresentMon *out-of-process* no modo padrão *VAC-safe*, e **nunca** injetando em matchmaking competitivo; o know-how *in-process* de [deadlock-gsi-dev](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md) é aproveitado para correlação de habilidades/entidades/fases apenas em *Sandbox / Replays / `-insecure` / Live Spectate* ou telemetria offline de validação `[HIPÓTESE A VALIDAR IN-GAME]` sobre política VAC em Deadlock).

---

## 2. O que já existe hoje (e por que não basta)

### 2.1 Repositórios e Ferramentas da Comunidade Deadlock

| Projeto | Tipo / Stack | Última atividade | O que faz bem | Lacunas / Problemas verificados | Classificação |
| :--- | :--- | :--- | :--- | :--- | :--- |
| [Sqooky/Sqooky-configs-or-Optimizationlock](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock) *(alias `Sqooky/OptimizationLock`, 682★, GPL-3.0)* | Repositório de `gameinfo.gi`, `video.txt`, updater Python/PS1/BAT e VPKs (`Blur Disabler`, `Clutter be Gone`, `Sinner Light Fix`, `Vindicta Scope Downscale`, `Texture Downscaler WIP`) | `2026-12-14` | Maior curadoria de presets (Sqooky, Eskay, Boot, Kaizuchaneru, Piggy), dumps `convars.txt` (14.761 linhas) e `cvars_we_cannot_set.txt` (1.110 linhas), mods direcionados a VRAM (ex.: escopo Vindicta 4096×4096 sem mipmaps → 1080p). | Presets manuais/estáticos; contém ConVars já removidas (`panorama_max_fps`, `r_particle_explicit_fetch`, `r_texture_stream_resolution_bias`), bloqueadas (`r_texture_lod_scale`) e de risco fair-play/pop-in (`r_farz "6800"`, `r_mapextents "6800"`, `r_drawdecals "0"` em presets extremos). README ainda cita texto antigo de bloqueio sobre `ConVars`. Sem telemetria nem A/B. | `[CONFIRMADO EM FONTE]` |
| [Sqooky/Deadlock-Optimization-Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources) *(26★)* | *Awesome-list* Markdown de recursos Windows/Linux/ETW | `2026-06-13` | Boa referência inicial para DXVK, PerfView/ETW, `apitrace` e extração bruta de *launch flags*. | Recomenda `-threads x` e `-high` (sem evidência de ganho no Source 2; podem piorar *stutter* em CPUs modernas), lista DXVK `2.7.1` (desatualizado frente ao `v3.2.1` de `2026-12-08`) e recomenda `tiny11`/debloat sem medição controlada. | `[CONFIRMADO EM FONTE]` |
| [dacooderr/OptiLock](https://github.com/dacooderr/OptiLock) *(107★, GPL-3.0, `v6.1d`)* | Presets `gameinfo.gi` + `video.txt` + `Essential Fixes` VPKs + traduções + `cvarlist.md` | `2026-11-14` | Presets segmentados (`Recommended`, `Potato`, `Ultra Potato`), `EssentialFixes.vpk` (4:3 fix + Sinner's Light Fix), `ScopeDownscale.vpk`, `SoulContainer.vpk`. | Instrui substituição manual de `gameinfo.gi` inteiro e cópia manual de `video.txt` após `DEVICEID` (alto risco de erro/crash). Lista mods externos como `'Fullbright' Mod` (zona cinzenta/risco de fair-play). Sem diagnóstico nem rollback automatizado. | `[CONFIRMADO EM FONTE]` |
| [deadlock-mod-manager/deadlock-mod-manager](https://github.com/deadlock-mod-manager/deadlock-mod-manager) *(698★, GPL-3.0, Rust/Tauri + TS)* | Mod manager + engine completo `perf_config` (`analyze.rs`, `live.rs`, `patch.rs`, `resolve.rs`, `staging.rs`, `video.rs`) + catálogo `packages/perf-catalog` | `2026-12-27` | **Melhor SOTA atual em engenharia de configs:** esquema `catalog.json` (`2026.12.26-1`, `5.127` ConVars, `4.800` ativas, `127` bloqueadas, `194` removidas, `6` `notConvar`), histórico de `stock` builds (até `6905`, `2026-12-10`), consenso `DMM Clean` (92 entradas com filtro `HIDES_THINGS`), proteção `guardedSections` (`UnverifiedPGI`), detecção de `video.txt` vencendo `gameinfo.gi`, overlay não-destrutivo com *strip/patch*. | Foco em **gestão de mods/configs estáticos**. Não mede FPS/*frametime*/1% low, não identifica se o usuário é *CPU-bound*, *GPU-bound* ou *VRAM-bound*, não gerencia backend DX11/Vulkan/DXVK nem shader cache, e não monitora degradação progressiva (25–45 min) nem *teamfights* 6v6. | `[CONFIRMADO EM FONTE]` |
| [simulieren/deadtune](https://github.com/simulieren/deadtune) *(0★, GPL-3.0, Rust/egui)* | Editor standalone de `gameinfo.gi` + `video.txt` + gerador local de addons VPK + editor HUD | `2026-11-07` | 772 ConVars catalogadas com *apply classes* honestas (*live*, *live in sandbox*, *needs restart*, *ignored*), 9 presets (incl. SideLock via download verificado por hash), reconstrução local de addons a partir do `pak01` (blur, clutter, Vindicta scope, downscaler de texturas 50%/25%), rollback e *trial launch*. | **Mais próximo conceitualmente** de um app standalone, mas: (a) não faz telemetria nem benchmark; (b) inclui *"Practice mode"* que edita `SceneSystem` (risco direto de `UnverifiedPGI`); (c) não audita DX11/Vulkan/DXVK/shader cache/SO/overlays; (d) sem correlação de *teamfights* 6v6 ou degradação temporal. | `[CONFIRMADO EM FONTE]` |
| [rszyma/deadlock-modbox](https://github.com/rszyma/deadlock-modbox) *(3★, Nix/Shell)* | Builder reproduzível de mods UI via formato `diffmod/v1` (`.patch` → `Source 2 Viewer` → `resourcecompiler.exe` → VPK) | `2026-11-19` | Demonstra composição determinística e limpa de patches em UI Panorama (ex.: `remove-esc-menu-animations.patch`) usando `Reduced_CSDK_12` + Wine headless. | Exige Linux x86_64 + Nix flakes + `bindfs` + download de ~3 GB (`CSDK`), inacessível ao usuário final Windows; focado em QoL de UI, não em auditoria/otimização de performance. Ainda assim, inspira o pipeline de patches reproduzíveis. | `[CONFIRMADO EM FONTE]` |

### 2.2 Backends Gráficos e Ferramentas Externas Auditadas

| Ferramenta / Backend | Evidência técnica real | Impacto nos Perfis A / B / C | Limitação / Risco VAC | Classificação |
| :--- | :--- | :--- | :--- | :--- |
| **`-dx11` (nativo)** | Backend maduro em drivers antigos Windows; `Sqooky` relata que DX11 suportava apenas FSR2 enquanto Vulkan suporta FSR3 ([Sqooky Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources)). Por outro lado, [HyperPC (2026-10-21)](https://hyperpc.ae/company/blog/deadlock-fps) cita teste de usuário Radeon com ~117 FPS (DX11) vs ~99 FPS (Vulkan) — não existe vencedor universal. `NVNGX` no stock `gameinfo.gi` ativa `SupportsDLSS 1` ([GameTracking-Deadlock](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi)); `video.ts` lista `r_citadel_upscaling`: `0=Stretch, 1=FSR, 2=FSR2 (TAA), 3=FSR3 (TAA), 4=NVIDIA DLSS`. | **A:** bom se driver Vulkan da iGPU for problemático. **B:** pode sofrer mais overhead de *draw calls* em GPUs AMD antigas. **C:** depende do driver/build. | Baixo risco (nativo). Necessita A/B local na build atual para checar disponibilidade real de FSR3 no DX11 vs Vulkan (`[HIPÓTESE A VALIDAR IN-GAME]`). | `[CONFIRMADO EM FONTE]` (com ressalva de A/B por GPU) |
| **`-vulkan` (nativo)** | Adicionado ao Deadlock após o início dos convites; stock `gameinfo.gi` já inclui `VulkanMutableSwapchain 1`, `VulkanRequireSubgroupWaveOpSupport 1`, `VulkanRequireDescriptorIndexing 1`, `VulkanStagingPMBSizeLimitMB 384`, `VulkanDefrag 1` ([GameTracking-Deadlock](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi)). Relatado como mais rápido por parte dos usuários Linux/AMD e suporte a FSR3, **mas** apresenta *crash* no startup em certas GPUs/drivers Intel ([Intel Community #143999](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999)). | **A:** VRAM/staging pode ser sensível; verificar *crash* em iGPU Intel. **B:** melhor potencial em drivers AMD/Linux. **C:** menor variância de frametime em alguns benchmarks de CS2 ([Reddit r/GlobalOffensive](https://www.reddit.com/r/GlobalOffensive/comments/1o8ihgr/benchmarking_dx11_vs_vulkan_performance_october/): DP 3.31 vs 9.10, apesar de média menor no CS2). | Risco zero de VAC. Primeira compilação de pipelines pode gerar *stutter* temporário. | `[CONFIRMADO EM FONTE]` |
| **DXVK no Windows (`v3.2.1`, `2026-12-08`)** | Traduz D3D11 → Vulkan colocando `d3d11.dll` e `dxgi.dll` em `Deadlock/game/bin/win64` ([doitsujin/dxvk](https://github.com/doitsujin/dxvk/releases), [Sqooky Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources)). Desde o DXVK 2.0 usa **`VK_EXT_graphics_pipeline_library` (GPL)** para compilar shaders no carregamento (reduzindo *draw-time hitching*, mas gerando pico de CPU no loading) e desde o DXVK 3.0 mantém cache intermediário em **`%LOCALAPPDATA%\dxvk`** (`*.dxvk.bin` + `*.dxvk.lut`). **Obsoleto:** `.dxvk-cache` / `DXVK_STATE_CACHE` foram **removidos no 2.7**; `DXVK_ASYNC` nunca existiu no DXVK oficial (apenas no fork `gplasync`) ([dxvk.dev/shader-stutter](https://dxvk.dev/shader-stutter/)). | **A:** pode reduzir *overhead* em GPUs antigas, mas consome RAM/VRAM extra para staging/pipelines (risco em 2–4 GB VRAM). **B:** GPL causa carga alta de CPU no carregamento em CPUs fracas. **C:** só compensa se D3D11 nativo estiver pior que Vulkan e `-vulkan` nativo tiver bug no driver. | **RISCO VAC ELEVADO/INCERTO:** substituir `d3d11.dll`/`dxgi.dll` na pasta `win64` é percebido como risco de ban/assinatura de módulo ([Intel Community #143999](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999)). **Não usar por padrão em matchmaking.** | `[CONFIRMADO EM FONTE]` |
| **[OptiScaler](https://github.com/optiscaler/OptiScaler) (`v0.9.5` / `v10` nightly)** | Intercepta APIs de upscaling/FG para trocar DLSS/FSR/XeSS (inclui FSR `4.1.2` INT8 oficial para RDNA2 e APUs/iGPUs `FSR4L-i8`; v10 adicionou suporte a DX11 FG e `LatencyFlex 2`) ([OptiScaler Releases](https://github.com/optiscaler/OptiScaler/releases)). No Linux, [Sqooky Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources) nota que FG não funcionou de forma confiável. | **A:** pode melhorar *qualidade visual* em resoluções internas baixas (upscaling), mas **não reduz custo de CPU**; FSR4 INT8 exige suporte de hardware/driver compatível. **B/C:** não resolve gargalo de CPU nem degradação temporal. | **RISCO VAC ALTO:** DLL proxy/hooking (`dxgi.dll`/`winmm.dll`) + overlay no processo do jogo. Fora da zona segura para matchmaking. | `[CONFIRMADO EM FONTE]` |
| **Special K (SKIF)** | Framework de injeção local/global (`dxgi.dll`) para controle de *frame pacing*, Reflex externo e monitoramento — usa opcionalmente o driver kernel `WinRing0x64.sys` (`SK_WinRing0`), com vulnerabilidades documentadas de escalação de privilégio ([Special K Wiki](https://wiki.special-k.info/specialk/tools)). | **C:** apenas teórico para *frame pacing* em D3D11. **A/B:** não resolve VRAM nem CPU. | **RISCO VAC ALTO + Risco de segurança** (injeção DLL + driver kernel `WinRing0`). Inaceitável em um otimizador *standalone* competitivo. | `[CONFIRMADO EM FONTE]` |
| **Lossless Scaling (`LSFG 4`, `2026-12-18`)** | Pós-processamento externo de janela + geração de quadros por IA/fluxo óptico; no `LSFG 4` (Win11 24H2 padrão `WGC` + `Queue target 0`), **a carga de GPU para gerar o 1º quadro intermediário aumentou ~60% na média** em relação ao `3.1` (quadros subsequentes são mais baratos) ([SteamDB Patchnotes 19655272](https://steamdb.info/patchnotes/19655272/)). Não atua no processo do jogo (menor risco VAC), mas **aumenta *input lag***, gera artefatos de oclusão/mira e depende de *base FPS* estável ([Reddit r/losslessscaling](https://www.reddit.com/r/losslessscaling/comments/1xufbgj/advice_needed_for_lossless_scaling_setup/)). | **A:** **piora** FPS base em iGPU/2–4 GB VRAM devido ao custo adicional de GPU (~+60% no 1º frame vs 3.1). **B:** Deadlock é fortemente CPU-bound; FG mascara fluidez visual sem melhorar *tick/response time*. **C:** aceitável apenas para quem prioriza fluidez visual casual em vez de latência competitiva. | **Baixo risco VAC** (captura externa WGC/DXGI). **Desrecomendado para competitivo** — nunca chamar de "ganho de FPS". | `[CONFIRMADO EM FONTE]` |
| **Overrides de Driver (NVIDIA Profile Inspector / AMD Adrenalin)** | Modificação de perfil do driver por executável (`LOD Bias`, `Shader Cache Size`, `Power Management`, `Low Latency`). Em NPI, forçar `LOD Bias (DX)` positivo (`0x00000078`) exige hacks de `AA_MODE_REPLAY_MODE_ALL` em DX11 e gera visual "massinha"/legibilidade ruim (e shimmering em valores negativos); `Threaded optimization` é controle **OpenGL** e **não acelera** renderizadores DX11/Vulkan do Deadlock ([HyperPC](https://hyperpc.ae/company/blog/deadlock-fps), [Reddit r/nvidia](https://www.reddit.com/r/nvidia/comments/11t5ujd/if_i_want_to_force_negative_lod_bias_in_nvidia/), [Epiccarry WoW NPI](https://epiccarry.com/blogs/optimizing-graphic-settings-for-better-fps-in-world-of-warcraft-the-war-within/)). | **A:** `LOD bias` positivo reduz banda de amostragem de textura, mas não substitui `r_texture_stream_mip_bias` / *downscale* para economizar VRAM de fato (`[HIPÓTESE A VALIDAR IN-GAME]` no Deadlock DX11). **C:** `Shader Cache Size` e `Prefer maximum performance` só ajudam se houver *eviction* ou queda de clock ocioso. | Baixo risco (driver oficial), mas overrides agressivos de transparência/LOD que quebram oclusão ou legibilidade de habilidades cruzam a linha de fair-play. | `[CONFIRMADO EM FONTE]` |
| **[`apex-compute/ANR`](https://github.com/apex-compute/ANR) (*Apex Neural Rendering*, `FG-V.B20`, `2026-11-19`)** | **Esclarecimento técnico essencial:** ANR **não é** um otimizador de FPS base nem um motor de renderização para Source 2. Hoje (nov/2026) o repositório (3.472★) entrega **apenas `ANR FG` (Beta)** — geração de quadros neural — empacotada como *addon* para **OptiScaler** (`anr-fg-addon`/`anr-fg-full`), mais o gravador/replayer `nr-record` (`SR` e `RR` estão marcados como *"Beta soon"*, código-fonte *"coming soon"*). Requer **inputs DLSS-G** em jogos D3D12 ou Vulkan ([ANR README](https://github.com/apex-compute/ANR/blob/main/README.md), [ANR Releases](https://github.com/apex-compute/ANR/releases)). **Fato decisivo para Deadlock:** o `gameinfo.gi` oficial do Deadlock habilita apenas `SupportsDLSS 1` (SR, **sem DLSS-G** — [GameTracking-Deadlock](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi)), tornando `ANR FG` nativamente **inaplicável** no Deadlock hoje (além de ser *frame generation* = quadros interpolados com latência extra, não FPS real de simulação/render, e exigir injeção OptiScaler). | **A/B/C:** **0% de ganho de FPS base / CPU.** Não resolve *teamfights* 6v6, nem degradação temporal, nem *VRAM thrashing* (adiciona overhead de VRAM/GPU para o modelo neural). | **Alto risco VAC** (usa OptiScaler / substituição DLL `dxgi.dll`/`winmm.dll`) + **incompatível** com Deadlock sem DLSS-G. | `[CONFIRMADO EM FONTE]` |

### 2.3 Por que "o que já existe" não basta (6 *Whitespaces* Reais)

1. **Diagnóstico ausente de gargalo real:** ninguém separa automaticamente se o usuário sofre de *VRAM thrashing* (A), *CPU single-thread / cache L3 / scheduling* (B), *frametime spikes* em 6v6 (C), *shader stutter* ou *network jitter* disfarçado de stutter.
2. **Placebo vs Real dinâmico por build:** os guias do YouTube e READMEs misturam flags mortas de Source 1 (`-novid`, `-nojoy`, `-threads`, `-high`, `mat_queue_mode`), ConVars removidas (`194`), bloqueadas (`127`), sobrescritas por `video.txt`, e comandos *cheat/unfair*. Só `deadlock-mod-manager` rastreia `status` estático, e `deadtune` rastreia *apply class*, mas **nenhum** cruza isso com medição empírica de frametime por perfil A/B/C.
3. **Ciclo fechado (Apply → Medir → Comparar → Rollback):** todas as ferramentas param no botão *"Apply"*. Não há validação automatizada (ex.: PresentMon/ETW antes vs depois em cena comparável).
4. **Cegueira temporal (25–45 min) e de combate (6v6):** ninguém correlaciona eventos de partida (tempo de jogo, contagem de entidades/partículas/ultimates, transições de loja/ESC/TAB) com degradação de *1% low* e uso de RAM/VRAM/working set.
5. **Orquestração de Shader Cache & Backends por GPU:** nenhum otimizador gerencia com segurança `-dx11` vs `-vulkan`, limpeza seletiva de caches (`DirectX Shader Cache`, AMD, NVIDIA `DXCache`, `%LOCALAPPDATA%\dxvk`) após patch do Deadlock ou driver, sem apagar caches alheios.
6. **Governança automática de Fair-Play & `UnverifiedPGI`:** configs como `OptiLock`, `Kaizuchaneru` e `SideLock` ainda recomendam ou editam seções protegidas (`SceneSystem`, etc.), `r_farz`, `r_drawdecals 0` ou packs que escondem indicadores críticos de habilidades — sem um validador estrito que separe otimização competitiva legítima de vantagem desleal ou bloqueio de fila.

---

## 3. Alternativas Técnicas Exploradas

### 3.1 Conservadora / *Zero-Injection* (Recomendada como Modo Padrão — VAC-Safe 100%)
- **Mecanismo:** Processo externo standalone (`DeadlockOPI.exe`) sem tocar em `deadlock.exe`, sem DLLs proxy em `win64/`, sem edição das 7 seções protegidas de `UnverifiedPGI`.
- **Ações:**
  - Auditoria e geração de **overlay mínimo** em `gameinfo.gi` apenas com ConVars `active` (não bloqueadas por `gameinfo_cannot_override`, não *removed*, não *gameplay/visibility*, não controladas por `video.txt`).
  - Edição segura de `cfg/video.txt` preservando o cabeçalho até `DEVICEID` (evita o bug de reset/crash documentado em [OptiLock](https://github.com/dacooderr/OptiLock)).
  - Teste guiado A/B de backend (`-dx11` vs `-vulkan`), upscaling (`FSR`/`FSR2`/`FSR3`/`DLSS` e `mat_viewportscale`), cap de FPS (`fps_max`) e Reflex (`r_low_latency`).
  - Diagnóstico e tuning reversível de SO *user-mode*: afinidade CCD0 em CPUs dual-CCD Ryzen (`~80ns` cross-CCD vs `~15ns` intra-CCD citado em [csgo-osx-linux#4361](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361) `[HIPÓTESE A VALIDAR IN-GAME]` no Deadlock), evitar *E-cores* em Intel híbridos, detecção de *overlays* concorrentes (Discord, Steam, NVIDIA App, Game Bar, RTSS) e limpeza seletiva de shader cache pós-patch.
  - Coleta de performance **100% out-of-process** via ETW / PresentMon (CPU busy, GPU busy, frametime, 1% low, 0.1% low, memória privada, VRAM via PDH/DXGI `QueryVideoMemoryInfo`).
- **Prós:** Risco VAC efetivamente nulo; fácil de manter após patches; compatível com matchmaking oficial; atende **Perfis A, B e C** em sua maior parte.
- **Contras:** Não consegue alterar ConVars bloqueadas por `gameinfo_cannot_override` nem inspecionar internals do Panorama (`CUIEngine`) ou entidades do jogo ao vivo.

### 3.2 Balanceada (*Zero-Injection* + VPKs Seletivos Gerados Localmente + Telemetria Fora de Matchmaking)
- **Mecanismo:** Tudo da alternativa Conservadora + **gerador local de VPKs de performance** (padrão `deadlock-modbox` / `deadtune`) extraídos do `pak01_dir.vpk` do próprio usuário **sem** redistribuir assets da Valve e com *whitelist* rígida de fair-play.
- **Ações adicionais:**
  - *Downscale* direcionado de texturas **sem mipmaps / gigantes** de alto impacto em VRAM (ex.: caso comprovado da mira da Vindicta 4096×4096 sem mipmap → 1080p em [Sqooky Vindicta Scope Downscale](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/Performance%20Improving%20Mods/Vindicta%20Scope%20Downscale/readme.md)), e *downscale* opcional de texturas de ambiente (50%/25%) **apenas para Perfil A (2–4 GB VRAM)**, preservando silhuetas/cores de habilidades e Sinner's Sacrifice (`Sinner Light Fix`).
  - Desativação opcional de **blur de UI** (`Blur Disabler`) e **poluição ambiental cosmética** (`city_ambient` — velas, fumaça distante, corvos, sem tocar em `abilities`, `walker`, `dash_trail` ou sinais de dano/ultimates).
  - Telemetria de **fases e habilidades** usando a arquitetura [deadlock-gsi-dev](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md) (`SchemaSystem`, `CGameEntitySystem`, `PlayerDataGlobal_t`, `DamageEvents`, `tier0` `ILoggingListener`) **exclusivamente em modo laboratório/validação offline** (*Sandbox*, *Bot Match*, *Replay/Demo*, `-insecure`), gerando perfis de recomendação para o modo *Zero-Injection*.
- **Prós:** Resolve diretamente o gargalo do **Perfil A** (VRAM 2–4 GB) e parte do *stutter* de UI no **Perfil C** sem depender de pacotes desatualizados do GameBanana.
- **Contras:** Depende da Valve manter `Game citadel/addons` permitido em matchmaking (risco médio futuro se `UnverifiedPGI` passar a checar VPKs — `[HIPÓTESE A VALIDAR IN-GAME]`); exige reconstrução automática após patches.

### 3.3 Agressiva (NÃO recomendada para Matchmaking — Alto Risco VAC / `UnverifiedPGI`)
- **Mecanismo:**
  1. Edição das 7 seções protegidas de `gameinfo.gi` (`Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer` — estilo *SideLock* / `Practice mode` do `deadtune`).
  2. Substituição de DLLs em `win64/` (**DXVK 3.x**, **OptiScaler**, **Special K**, **ANR FG**).
  3. **Injeção de DLL em runtime** (ex.: limpar fila `PanelInvalidation` do `CUIEngine` via hook/escrita em `panorama.dll`, análogo ao PoC em [csgo-osx-linux#4365](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365), onde o próprio autor alertou: *"VAC will block you right away"*).
- **Por que evitar no produto final:** Bloqueio de matchmaking (`UnverifiedPGI`), instabilidade/crashes (ex.: `Engine2/RenderingPipeline/DistanceField = 0` crasha após Hideout segundo [DMM `rules.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/rules.ts)), e risco inaceitável de **banimento VAC**. Se existir no repositório de pesquisa, deve ficar isolado sob flag explícita `-insecure` / *Offline Lab Only*.

### 3.4 *Inédita — O que ainda não existe* (Diferenciais do `DeadlockOPI.exe`)
1. **ConVar Auditor & Verifier (Estático + Runtime-Aware):** Motor que importa automaticamente o `catalog.json` / `convars.txt` da build instalada + `video.txt` + `gameinfo.gi` + Steam `localconfig.vdf` (launch options) e emite um **veredito por item**: `REAL_EFFECTIVE`, `OVERRIDDEN_BY_VIDEO_TXT`, `BLOCKED_GAMEINFO_FLAG`, `REMOVED_CONVAR`, `NOT_CONVAR`, `SOURCE1_PLACEBO`, `UNVERIFIED_PGI_RISK`, `FAIRPLAY_VIOLATION` ou `HARDWARE_CONDITIONAL`.
2. **Diagnóstico Multi-Fase Sem Injeção + Correlação Causal (Lab → Produção):**  
   - **Produção (*Matchmaking-Safe*):** ETW/PresentMon + DXGI/PDH + detecção passiva de janelas/foco/uso de RAM/VRAM + assinatura temporal de degradação (ex.: queda monotônica de GPU busy + subida de CPU 1-core + crescimento de working set entre min 5 e min 35 → alerta *"Possível degradação temporal Source 2 / Panorama — reinicie entre partidas"*).  
   - **Laboratório (*Sandbox / Replays / `-insecure`*):** acopla o coletor existente [deadlock-gsi-dev](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md) para correlacionar **exatamente** picos de `frametime` (`p99`/`p99.9`) com `m_nSubclassID` de habilidades/ultimates (`CCitadelUserMessage_Damage`), contagem de entidades em `CGameEntitySystem`, e eventos de Panorama (`HudProbeLogListener` via `tier0.dll`), gerando **regras baseadas em dados reais** para o otimizador *Zero-Injection*.
3. **Closed-Loop A/B Harness:** Executa protocolo automatizado de *baseline* vs *candidato* (ex.: `-dx11` vs `-vulkan`, preset de `r_citadel_upscaling`, afinidade CCD0/P-core, `r_texture_pool_size` adequado à VRAM real), exigindo delta estatístico mínimo em **1% low / p99 frametime** antes de persistir a mudança — caso contrário, faz *rollback* automático.
4. **Watchdog Inteligente de Cache de Shaders & Patches:** Monitora `PGIVersion` / build ID em `gameinfo.gi` (e versão de driver GPU). Ao detectar patch grande (estilo *City Never Sleeps*), oferece *preflight* que: (a) reaplica overlay limpo sem perder `video.txt`, (b) avisa para **limpar seletivamente** o shader cache antigo quando houver regressão medida, e (c) invalida VPKs gerados localmente e os recompila contra o novo `pak01_dir.vpk`.

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1 Real vs Placebo / Mito Legado de Source 1 (Launch Options & ConVars)

| Item | Tipo | Evidência verificada | Efeito real no Deadlock (Source 2) | Status |
| :--- | :--- | :--- | :--- | :--- |
| `-dx11` / `-vulkan` | Launch flag | Presente no código extraído ([Sqooky Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources)); comparados em [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps). | **REAL (Condicional ao hardware/driver).** Altera renderizador, disponibilidade de FSR3 e estabilidade de drivers. Testar A/B obrigatório. | `[CONFIRMADO EM FONTE]` |
| `-novid` | Launch flag | **Ausente** na lista de flags extraídas do binário ([Sqooky Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources)); [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps) marca *"support and benefit not verified"*. | **PLACEBO / LEGADO SOURCE 1.** Sem impacto de FPS in-game (não há vídeo Bink de intro que afete partida). | `[CONFIRMADO EM FONTE]` (ausência na lista extraída; validar startup in-game) |
| `-nojoy` | Launch flag | **Ausente** na lista extraída do binário; e o stock `gameinfo.gi` já define `"cl_joystick_enabled" "0"` e `"panorama_joystick_enabled" "0"` ([GameTracking-Deadlock](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi)). | **PLACEBO / REDUNDANTE.** Deadlock já desliga joystick por padrão no `gameinfo.gi`. | `[CONFIRMADO EM FONTE]` |
| `-threads x` | Launch flag | **Ausente** na lista extraída de [Sqooky Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources), embora o próprio README a repita citando a Valve Wiki antiga. Em CS2 (Source 2), [csgo-osx-linux#3691](https://github.com/ValveSoftware/csgo-osx-linux/issues/3691) reporta que aumentar `-threads` **piorou micro-stuttering**; além disso, o stock `gameinfo.gi` já ativa paralelismo nativo (`iv_parallel_restore 1`, `cl_interp_parallel 1`, `parallel_perform_invalidate_physics 1`, `sv_parallel_checktransmit 2`). | **PLACEBO ou PREJUDICIAL.** Pode degradar *1% low* em CPUs modernas / híbridas. | `[CONFIRMADO EM FONTE]` (CS2 + stock `gameinfo.gi`); `[HIPÓTESE A VALIDAR IN-GAME]` no Deadlock |
| `-high` | Launch flag | **Ausente** na lista extraída do Deadlock. Em [csgo-osx-linux#3998](https://github.com/ValveSoftware/csgo-osx-linux/issues/3998), aponta-se que forçar prioridade alta pode causar *starvation* de threads de áudio/input/OS. | **ARRISCADO / SEM GANHO COMPROVADO.** Preferir agendamento/afinidade controlada (ex.: CCD0) medida via ETW. | `[CONFIRMADO EM FONTE]` (CS2); `[HIPÓTESE A VALIDAR IN-GAME]` no Windows/Deadlock |
| `-fullscreen` / `-freq` / `-refresh` | Launch flag | [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps): preferir menu de vídeo; comportamento não verificado no binário atual. | **REDUNDANTE / PLACEBO.** Configurado corretamente via `video.txt` / menu. | `[CONFIRMADO EM FONTE]` |
| `-noreflex` | Launch flag | Experimento de fórum (jan/2025) citado em [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps) reportou *0.1% low* mais estável com cap no driver NVIDIA vs Reflex, mas levantou alertas de latência. | **CONDICIONAL (CPU-bound).** Pode melhorar pacing em alguns cenários ou piorar latência; exigir A/B com `r_low_latency` `0/1/2`. | `[HIPÓTESE A VALIDAR IN-GAME]` |
| `mat_queue_mode 2` | ConVar Source 1 | **Inexistente** em `convars.txt` de Deadlock; [csgo-osx-linux#3998](https://github.com/ValveSoftware/csgo-osx-linux/issues/3998) confirma que Source 2 ignora. | **PLACEBO (Source 1).** | `[CONFIRMADO EM FONTE]` |
| `cl_forcepreload 1` | ConVar Source 1 | **Inexistente** em Deadlock; Valve (John McDonald) pediu explicitamente para parar de usar pois causa *stutter* em despejo de memória ([csgo-osx-linux#3998](https://github.com/ValveSoftware/csgo-osx-linux/issues/3998)). | **PLACEBO / PREJUDICIAL.** | `[CONFIRMADO EM FONTE]` |
| `r_particle_batch_collections` | ConVar Source 2 | **Já vale `"1"`** no stock `gameinfo.gi` ([GameTracking-Deadlock](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi)). | **REDUNDANTE** (já otimizada pela Valve). | `[CONFIRMADO EM FONTE]` |
| `cl_interp`, `mat_set_shader_quality`, `enable_priority_boost`, `vprof_on`, `cl_removedecals`, `cl_physics_highlight_active` | Comandos / legados | Classificados como `notConvar` em [DMM `catalog.json`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json) (`mat_set_shader_quality` é comando de console, não ConVar). | **INVÁLIDO em `gameinfo.gi`** (silenciosamente ignorados). | `[CONFIRMADO EM FONTE]` |
| `panorama_max_fps`, `r_particle_explicit_fetch`, `r_texture_stream_resolution_bias`, `threadpool_thread_limit`, `animgraph_enable_parallel_op_evaluation`, `r_particle_parallel_simulation`, `dsp_slow_cpu`, `m_rawinput`, `battery_saver`, `r_lod` | ConVars antigas / removidas | Listadas em [DMM `curated/removed.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/removed.ts) (parte das **194 removidas** na build `6965`). | **MORTAS / REMOVIDAS.** Inúteis na build atual. | `[CONFIRMADO EM FONTE]` |
| `r_shadows`, `r_citadel_mboit_quality`, `r_citadel_gpu_culling`, `r_enable_volume_fog`, `r_enable_cubemap_fog`, `r_enable_gradient_fog`, `r_drawparticles`, `r_texture_lod_scale`, `lb_enable_dynamic_lights`, `lb_enable_sunlight`, `lb_enable_baked_shadows`, `csm_max_shadow_dist_override`, `sc_disable_spotlight_shadows`, `sc_fade_distance_scale_override` *(+99 outras não-debug)* | ConVars bloqueadas | Marcadas com flag **`gameinfo_cannot_override`** no dump atual (`127` bloqueadas / `113` não-debug em [DMM `catalog.json`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json); `1.110` linhas com flags estendidas em [`cvars_we_cannot_set.txt`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/cvars_we_cannot_set.txt)). | **BLOQUEADAS via `gameinfo.gi`.** Qualquer preset que prometa FPS mexendo nelas via `gameinfo.gi` hoje está entregando placebo (ou exigindo `SceneSystem`, que aciona risco `UnverifiedPGI`). | `[CONFIRMADO EM FONTE]` |
| `r_citadel_upscaling`, `mat_viewportscale`, `r_citadel_shadow_quality`, `r_citadel_ssao_quality`, `r_citadel_fog_quality`, `r_texture_stream_mip_bias`, `r_post_bloom`, `r_effects_bloom`, `r_arealights`, `r_depth_of_field`, `r_low_latency`, `fps_max` | Opções de `video.txt` | [DMM `curated/video.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/video.ts): menu grava em `video.txt`, que **vence** `gameinfo.gi`. | **REAL (alto impacto) — mas edite em `video.txt`!** (`mat_viewportscale` 1.5x linear ≈ 44% dos pixels internos em 1080p segundo [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps)). | `[CONFIRMADO EM FONTE]` |
| `r_ssao`, `r_ssao_blur`, `r_ssao_strength`, `lb_enable_shadow_casting`, `lb_dynamic_shadow_penumbra`, `lb_csm_draw_alpha_tested`, `lb_csm_draw_translucent`, `sparseshadowtree_enable_rendering`, `r_citadel_distancefield_shadows`, `r_citadel_disable_particle_lights`, `panorama_disable_blur`, `panorama_disable_box_shadow`, `panorama_allow_transitions`, `r_texture_pool_size`, `r_texture_budget_threshold`, `r_texturefilteringquality`, `cl_ragdoll_default_scale`, `enable_boneflex`, `ik_final_fixup_enable`, `cloth_sim_on_tick`, `volume_fog_enable_jitter`, `r_update_particles_on_render_only_frames`, `r_limit_particle_job_duration`, `v8_maximum_heap_size_mb`, `engine_low_latency_sleep_after_client_tick` | ConVars ativas de consenso (`dmm-clean`) | 92 ConVars em consenso de ≥3 linhagens e ≥75% acordo, **não** bloqueadas e **fora** de `HIDES_THINGS` em [DMM `catalog.json`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json) (`dmm-clean`). | **CANDIDATAS REAIS (ganho varia por perfil).** Ex.: `r_texture_pool_size` (default `1600` MB) e `r_texture_budget_threshold` (`0.7`) impactam Perfil A; `panorama_disable_blur`, `r_citadel_disable_particle_lights`, `cloth_sim_on_tick`, `ik_final_fixup_enable` ajudam Perfis B/C. Quantificar delta exato in-game! | `[CONFIRMADO EM FONTE]` (existência/status); `[HIPÓTESE A VALIDAR IN-GAME]` (delta ms por perfil) |
| `r_particle_max_texture_layers < 4`, `r_drawdecals 0`, `cl_ragdoll_limit`, `r_farz 6800`, `r_mapextents 6800`, `r_render_portals 0` | ConVars perigosas / quebram jogo | [Sqooky `gameinfo.gi`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/Sqooky's%20.gi/gameinfo.gi), [DMM `curated/consensus.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/consensus.ts), [DMM `curated/rules.ts`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/rules.ts). | **QUEBRAM LEGIBILIDADE / GAMEPLAY:** apagam fogo Infernus/Paige/Drifter, slam do Lash, ult do Warden, indicador da ult do Doorman, portais do Doorman e causam pop-in de prédios/heróis. **Bloquear no `DeadlockOPI.exe`!** | `[CONFIRMADO EM FONTE]` |

### 4.2 Taxonomia de Gargalos do Deadlock por Fase da Partida

Baseado em evidências de [csgo-osx-linux#4361](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361), [#4362](https://github.com/ValveSoftware/csgo-osx-linux/issues/4362), [#4365](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365), [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps), [UltimateMove](https://ultimatemove.eu/en/deadlock-fps-drop-after-update/) e na arquitetura de entidades/Panorama documentada em [deadlock-gsi-dev](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md):

| Fase / Fenômeno | Sintoma típico | Causa técnica provável (Source 2 / Deadlock) | Perfil mais afetado | Evidência & Status |
| :--- | :--- | :--- | :---: | :--- |
| **1. *Laning* (0–10 min)** | FPS base baixo porém estável; picos em *troopers* + *abilities* iniciais ou ao abrir *Shop*/escopo. | GPU fillrate/shaders base (sombras, SSAO, fog, `r_citadel_upscaling`), texturas sem mipmap (ex.: mira Vindicta 4096×4096) e custo inicial de Panorama (`Shop`/HUD). CPU em `7.7 ms` vs GPU `3.6 ms` já observado até em 5900X + RX 7800 XT em Low ([HyperPC](https://hyperpc.ae/company/blog/deadlock-fps)). | **A** (GPU/VRAM) e **B** (CPU) | `[CONFIRMADO EM FONTE]` (relato de usuário + asset Vindicta); `[HIPÓTESE A VALIDAR IN-GAME]` (peso exato do HUD em 2026) |
| **2. *Mid-Game* (10–25 min)** | Micro-*stutters* em *zipline*, rotações rápidas e primeiras lutas 3v3–4v4; *traversal* / streaming. | Streaming de geometria/texturas (`r_texture_pool_size` default `1600` MB vs `MinStreamingPoolSizeMB 1024`), atualização de partições espaciais (`always_perform_full_spatial_partition_update 1` no stock), mais heróis fora/dentro de PVS (`CGameSceneNode::m_bDormant`). | **A** e **B** | `[CONFIRMADO EM FONTE]` (ConVars stock); `[HIPÓTESE A VALIDAR IN-GAME]` (custo de streaming/PVS na rota *zipline*) |
| **3. *Teamfight* 6v6 com Ultimates** | Queda abrupta de *1% low* / *0.1% low* (travadas de 30–100 ms) justamente nos segundos decisivos; uso de GPU cai enquanto 1 thread satura. | Explosão simultânea de: (a) simulação/overdraw de partículas e luzes dinâmicas de habilidades (`r_citadel_disable_particle_lights`, `lb_enable_dynamic_lights`, `r_particle_max_texture_layers`); (b) *modifier stacks*, `C_CitadelPlayerPawn` ativos e replicação de rede/dano (`CCitadelUserMessage_Damage`); (c) **contention de cache L3 / largura de banda DDR3–DDR4** e thread principal. | **B** e **C** | `[CONFIRMADO EM FONTE]` (relatos de teamfight/CPU-bound em [UltimateMove](https://ultimatemove.eu/en/deadlock-fps-drop-after-update/) e [HyperPC](https://hyperpc.ae/company/blog/deadlock-fps)); `[HIPÓTESE A VALIDAR IN-GAME]` (peso isolado de cada ultimate) |
| **4. Degradação Progressiva (25–45 min / múltiplas partidas)** | FPS começa normal e degrada drasticamente até exigir reinício; GPU cai para ~10–40% de uso (clock ocioso). | **ALERTA DE VERIFICAÇÃO (`#4361` vs `#4365`):** Em CS2, **`#4361` foi parcialmente REFUTADO** — foi gerado por IA sobre repositório desatualizado de 3 anos; `Angel-foxxo` e `thouravi` refutaram o mito do `gaussian()` blur caro por painel e de *leak* de texturas Panorama ([csgo-osx-linux#4361](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361)). O **bug REAL** encontrado pelo mesmo autor em **`#4365`** foi um **loop infinito na fila `PanelInvalidation` (`CUtlRBTree` em `CUIEngine+0x4E8/0x4EC/0x4F0`)** disparado ao abrir/fechar ESC/TAB rapidamente com `ParticleScenePanel` (`startActive="true"`), escalando de `0.06 ms/s` para `108.34 ms/s` em 2 min — já corrigido no CS2 em abril/2026 ([csgo-osx-linux#4365](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365)). **Paralelamente**, [#4362](https://github.com/ValveSoftware/csgo-osx-linux/issues/4362) segue aberta sobre degradação de 1 core/estado de servidor após mortes/rodadas. No Deadlock, degradação após partidas longas é reportada, mas **não está provado** se é `PanelInvalidation`, crescimento de heap V8 (`v8_maximum_heap_size_mb`), *memory leak* de VRAM/RAM ou bug de servidor ([UltimateMove](https://ultimatemove.eu/en/deadlock-fps-drop-after-update/)). | **C** (e **A** se houver crescimento de VRAM) | `[CONFIRMADO EM FONTE]` (`#4361` refutada, `#4365` provada/corrigida no CS2, `#4362` aberta); **`[HIPÓTESE A VALIDAR IN-GAME]`** se Deadlock compartilha bug de `PanelInvalidation` / V8 / leak em 25–45 min |
| **5. *Shader Compilation Stutter*** | Engasgo isolado na primeira vez que uma habilidade/efeito aparece após patch (ex.: *City Never Sleeps* `2026-09-29`) ou update de driver, sumindo nas repetições seguintes. | Compilação em *draw-time* pelo driver DX11/Vulkan quando cache está frio ou invalidado; em DXVK sem GPL, trava no *draw*; com GPL, pico de CPU no loading ([dxvk.dev/shader-stutter](https://dxvk.dev/shader-stutter/)). | **A**, **B** e **C** | `[CONFIRMADO EM FONTE]` |
| **6. *VRAM Thrashing*** | Quedas severas e *stutters* recorrentes mesmo em cenas calmas; uso de VRAM colado no limite (2–4 GB) + pico de PCIe/RAM compartilhada. | `r_texture_pool_size` default (`1600` MB) + `MinStreamingPoolSizeMB 1024` + framebuffers HDR (`Float16HDRBackBuffer 1` / `R11G11B10F` em stock `gameinfo.gi`) + shadow atlas `6144×6144` (`DefaultShadowTextureWidth/Height`) + texturas grandes sem mipmap (escopo Vindicta). Estourar 2–4 GB força paginação para DDR3/DDR4! | **A** | `[CONFIRMADO EM FONTE]` (valores no stock `gameinfo.gi` e `convars.txt`); `[HIPÓTESE A VALIDAR IN-GAME]` (consumo real em MB por mapa/herói em 2026) |

### 4.3 Esclarecimento Específico sobre `ValveSoftware/csgo-osx-linux#4361` (Lição de Higiene)
Incluir `#4361` sem auditar os comentários seria um erro grave de pesquisa. A leitura integral das issues `#4361` e `#4365` comprova:
- **O que é mito/erro em `#4361`:** afirmação de que `gaussian()` blur no Panorama custa caro repetidamente por painel (refutado por `Angel-foxxo`, dev de Source2Viewer: é calculado uma vez no pós-processamento e reutilizado) e que o Panorama vaza texturas continuamente `[CONFIRMADO EM FONTE]` ([csgo-osx-linux#4361](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361)).
- **O que é fato aproveitável de `#4361`:** afinidade cross-CCD em Ryzen (`~80ns` vs `~15ns` intra-CCD) e o ganho de FPS reportado em fóruns antigos do Deadlock ao desligar HUD (`cl_drawhud`, que requer `sv_cheats` — portanto *unplayable*/apenas diagnóstico) `[CONFIRMADO EM FONTE]`.
- **O que é a causa real em `#4365`:** `SetVisible(false)` não removia `ParticleScenePanel` da fila `PanelInvalidation` (`CUtlRBTree`), gerando loop infinito de CPU após abrir/fechar ESC/TAB rapidamente `[CONFIRMADO EM FONTE]` ([csgo-osx-linux#4365](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365)). **Implicação para DeadlockOPI:** validar no Deadlock (via *Lab* / `ETW` / teste ESC+TAB rápido) se existe regressão similar antes de propor qualquer mitigação!

### 4.4 Conexão com o Know-How Provado em `deadlock-gsi-dev`
O usuário já possui uma base sólida e testada em [`deadlock-gsi-dev`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md) que reduz drasticamente o custo de pesquisa em laboratório (*nunca* em matchmaking oficial):
- **Leitura segura SEH + `SchemaSystem` dinâmico** ([`source2-internals.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/source2-internals.md)): permite ler `m_eGameState`, `m_nMatchID`, contagem de entidades em `CGameEntitySystem` (`kChunkSize=512`, `kMaxChunks=64`), `m_bDormant` (separar entidades visíveis vs dormentes fora de PVS), `m_vecAbilities` e `m_pModifierProp` (MSVC x64 RTTI) sem quebrar a cada patch.
- **Vtable hooks & protobuf `CCitadelUserMessage_Damage` (msgId `300`)** ([`hooks-and-panorama.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/hooks-and-panorama.md)): no *Lab*, permite marcar o timestamp exato de cada habilidade/ultimate (`ability_id` via `MurmurHash2LowerCase` `0x31415926`) e cruzar com spikes de `PresentMon` / ETW.
- **Panorama `CUIEngine::RunScript` (na thread de UI via `WH_GETMESSAGE`) + `tier0.dll` `ILoggingListener`**: permite instrumentação **zero-disk-I/O** em *Sandbox/Replay* para contar painéis ativos, validar se abrir/fechar Shop/ESC/TAB gera degradação e testar `$.Msg` sem tocar na fila de matchmaking. *(Nota: **não** alterar visibilidade de HUD nem zerar `CUIEngine+0x4E8` em matchmaking real por risco VAC!)*
- **Separação pura para testes offline** (`WalkAt`, `InitializeAt`, memória sintética em `gsi_tests.exe`): padrão idêntico ao que o `DeadlockOPI.exe` deve adotar para rodar testes unitários em Linux sem `deadlock.exe`.

### 4.5 Linha Vermelha de Fair-Play & VAC-Safety

| Técnica | Risco VAC | Fair-Play | Política `DeadlockOPI.exe` |
| :--- | :---: | :---: | :--- |
| Leitura/escrita segura em `gameinfo.gi` (`ConVars` ativas) e `video.txt` | **Nenhum** | Permitido (desde que sem `HIDES_THINGS`/`gameplay`) | **PERMITIDO (Modo Padrão)** |
| ETW / PresentMon / DXGI `QueryVideoMemoryInfo` / afinidade CPU | **Nenhum** | Permitido | **PERMITIDO (Modo Padrão)** |
| Limpeza seletiva de shader cache + launch flags (`-dx11`/`-vulkan`) | **Nenhum** | Permitido | **PERMITIDO (Modo Padrão)** |
| VPKs locais (Vindicta scope downscale, UI blur, `city_ambient` leve, Sinner fix) | **Baixo** *(vigiar updates)* | Permitido se preservar habilidades/silhuetas | **OPCIONAL (Aviso explícito)** |
| Edição das 7 seções de `UnverifiedPGI` (`SceneSystem`, `Engine2`, etc.) | **Bloqueio de fila** | Risco de *exploit*/crash | **BLOQUEADO em perfil Ranked-Safe** |
| DXVK Windows / OptiScaler / ANR FG / Special K (`dxgi.dll`, `d3d11.dll`, `WinRing0`) | **Médio–Alto** | Frame-gen adiciona lag; proxy DLL é vetor de detecção | **NÃO SUPORTADO / BLOQUEADO** |
| Injeção DLL em `deadlock.exe` (incluindo hooks `panorama.dll`/`networksystem.dll`) | **ALTÍSSIMO** | — | **PROIBIDO em Matchmaking** *(somente `-insecure` / Lab offline)* |
| Remover névoa tática (`fog_enable 0`), `r_farz` baixo, `r_drawdecals 0`, `r_drawparticles 0`, `mat_fullbright 1`, *outlines/glow* através de paredes, `cl_ragdoll_limit` (oculta ult Doorman), `r_particle_max_texture_layers < 4`, `r_render_portals 0`, esconder inimigos/habilidades críticas | **N/A–Alto** | **VIOLAÇÃO / WALLHACK / GAME-BREAKING** | **LINHA VERMELHA — BLOQUEADO PERMANENTEMENTE** |

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

| Estratégia / Alavanca | Perfil A (iGPU / 2–4 GB VRAM) | Perfil B (CPU antiga / DDR3–DDR4 / cache baixo) | Perfil C (PC médio: 1% low 6v6 & queda 25–45 min) | Risco Técnico / Colateral | Risco VAC / Matchmaking |
| :--- | :---: | :---: | :---: | :--- | :---: |
| **`video.txt` otimizado** (Sombras Low, SSAO Off, Fog Low, Bloom/DoF/AreaLights Off, `mat_viewportscale` / FSR / DLSS) | **Alto (+)** | Baixo–Médio (+) | Médio (+) | Baixo; preservar legibilidade de texto/mira com sharpness moderado | Nenhum |
| **Controle de Texturas & VRAM Pool** (`r_texture_stream_mip_bias 2`, `r_texture_pool_size` ajustado, `r_texture_budget_threshold 0.7`) | **Muito Alto (+)** (evita thrashing) | Baixo (+) | Baixo–Médio (+) | Se mip bias > 3, luzes do Sinner's Sacrifice quebram sem VPK *Sinner Light Fix* | Nenhum (via `ConVars`/`video.txt`) |
| **VPK Vindicta Scope Downscale (4K→1080p) + Texture Downscaler 50%/25%** | **Muito Alto (+)** | Baixo (0/+) | Baixo (+) | Manter reconstrução local pós-patch; downscaler 25% reduz clareza/iluminação ([Sqooky WIP](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/Performance%20Improving%20Mods/Texure%20Downscaler%20wip/README.md)) | Baixo (acompanhar `citadel/addons`) |
| **ConVars CPU/Animação/Física ativas (`dmm-clean`)** (`cloth_sim_on_tick 0`, `ik_final_fixup_enable 0`, `enable_boneflex 0`, `cl_simulate_dormant_entities 0`, `r_limit_particle_job_duration 1`) | Baixo–Médio (+) | **Alto (+)** | **Alto (+)** (melhora *1% low* em 6v6) | Possível artefato visual menor em capas/ragdolls; testar delta real por patch | Nenhum (`active`, não *guarded*) |
| **ConVars Partículas/Luzes/Panorama ativas** (`r_citadel_disable_particle_lights 1`, `panorama_disable_blur 1`, `panorama_disable_box_shadow 1`, `panorama_allow_transitions 0`) | Médio–Alto (+) | Médio (+) | **Alto (+)** (combate 6v6 + HUD) | `panorama_allow_transitions 0` remove animações de UI (estético) | Nenhum |
| **A/B `-dx11` vs `-vulkan` + limpeza seletiva de shader cache pós-patch** | Médio–Alto (+) (evita crash Intel/AMD) | Médio (+) | **Alto (+)** (elimina *shader stutter* e escolhe melhor pacing) | Recompilação inicial causa *stutter* na 1ª partida pós-limpeza | Nenhum |
| **Tuning de SO** (afinidade CCD0, evitar E-cores, fechar overlays concorrentes, `fps_max` estável vs Reflex `0/1/2`) | Baixo (+) | **Alto (+)** | **Alto (+)** (estabiliza *1% low* e latência) | Afinidade errada piora em CPUs single-CCD; aplicar **só** se topologia detectada justificar | Nenhum |
| **Watchdog de Degradação Temporal (25–45 min)** (alerta + diagnóstico VRAM/RAM/CPU 1-core + restart guiado) | Médio (+) | Médio (+) | **Muito Alto (+)** (mitiga colapso após longas sessões) | Mitigação operacional (reinício entre partidas), não corrige bug interno da Valve | Nenhum |
| **DXVK 3.x / OptiScaler / ANR FG / Special K** | Negativo–Médio (VRAM/GPU overhead) | **Negativo (0/−)** (não alivia CPU + input lag) | **Negativo (−)** (piora latência competitiva) | Quebra assinatura/DLLs, risco de `WinRing0` (Special K) | **Médio–Alto (EVITAR)** |
| **Edição das 7 seções `UnverifiedPGI` (`SceneSystem`, etc.)** | Alto (+) *(hipotético)* | Médio (+) | Médio (+) | Crashes (`DistanceField=0`), bloqueio imediato ou futuro de matchmaking | **Bloqueio de fila** |

---

## 6. Especificação de Implementação

### 6.1 Arquitetura Modular (`DeadlockOPI.exe` — *Zero-Injection First*)

O projeto deve separar estritamente **núcleo puro e testável offline (Linux/Windows)** de adaptadores de SO/Windows (`ETW`/`PresentMon`, `PDH`/`DXGI`, registro/Steam VDF), seguindo a disciplina de testabilidade de [deadlock-gsi-dev](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md).

```mermaid
flowchart TD
    UI["CLI / GUI Leve (Win32 ou egui)"] --> ORCH["OPI Orchestrator (Closed-Loop Controller)"]

    ORCH --> DISC["Discovery & Safe Backup\n(Steam VDF, gameinfo.gi, video.txt, pak01, GPU/CPU topo)"]
    ORCH --> KB["Knowledge Base Engine\n(rules_schema.json: Real vs Placebo vs Blocked vs FairPlay)"]
    ORCH --> AUDIT["Config Auditor & Diff Planner\n(precedencia video.txt > gameinfo.gi, UnverifiedPGI guard)"]
    ORCH --> PATCH["Non-Destructive Patcher\n(overlay gameinfo.gi + preservacao DEVICEID video.txt)"]
    ORCH --> VPK["Optional Local VPK Builder\n(Vindicta 4K->1080p, Blur, city_ambient, Sinner Fix)"]
    ORCH --> OS["OS & Cache Lifecycle\n(CCD/P-core affinity, shader cache seletivo, overlays)"]
    ORCH --> TELEM["Out-of-Process Telemetry\n(ETW / PresentMon, DXGI VRAM, RAM, 1% low por fase)"]

    LAB["Lab Mode Optional (-insecure / Replay Only)\ndeadlock-gsi-dev Adapter (SchemaSystem + DamageEvents + tier0)"] -.->|"Correlacao causal\nhabilidades/ultimates -> p99"| KB
    TELEM --> DIAG["Bottleneck Classifier\n(VRAM / CPU / 6v6 Spike / Temporal 25-45m / Shader)"]
    DIAG --> AB["A/B Evaluator & Rollback Gate\n(delta p99 / 1% low significativo?)"]
    AB --> PATCH
    AB --> OS
```

### 6.2 Módulos e Responsabilidades

1. **`Discovery & Safe Backup`:** Localiza instalação do Deadlock (`AppID 1422450`), lê `PGIVersion` em `gameinfo.gi`, detecta `CPU` (núcleos físicos, HT/SMT, topologia CCD/L3 e P+E via `GetLogicalProcessorInformationEx`), `GPU` (vendor, VRAM dedicada via DXGI `AdapterDesc`, driver), `RAM` e tipo de disco. Cria snapshot SHA-256 antes de qualquer escrita.
2. **`Knowledge Base Engine` (`kb/deadlock_rules.v1.json`):** Consome periodicamente (ou em pacote offline embutido) dados sincronizados do [`GameTracking-Deadlock`](https://github.com/SteamTracking/GameTracking-Deadlock) e do esquema do [`deadlock-mod-manager/packages/perf-catalog`](https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/src/schema.ts), enriquecido com nossa camada de **auditoria de placebos, perfis A/B/C e fair-play**.
3. **`Config Auditor & Diff Planner`:** Reproduz a regra de precedência real do motor (`video.txt` > `gameinfo.gi`), normaliza booleanos/números (`true`/`1`, `0.500`/`0.5`), remove/avisa sobre as 194+ ConVars mortas, 127+ bloqueadas (`gameinfo_cannot_override`), 6+ `notConvar`, flags legadas (`-novid`, `-nojoy`, `-threads`, `-high`), bloqueia as 7 seções `UnverifiedPGI` em modo Ranked e aplica *hard deny* às regras `FAIRPLAY_VIOLATION`.
4. **`Non-Destructive Patcher`:** Escreve bloco delimitado por marcadores próprios (ex.: `// <OPI_START> ... // <OPI_END>`) dentro de `ConVars {}` em `gameinfo.gi` (sem destruir `rate {}` nem alterações de terceiros) e modifica `video.txt` estritamente **abaixo de `DEVICEID`**. Rollback atômico via arquivo temporário + rename.
5. **`OS & Cache Lifecycle`:** Gerencia afinidade **opcional e reversível** (ex.: CCD0 apenas se ≥2 CCDs detectados), alerta sobre overlays ativos e realiza limpeza **seletiva** de shader cache (`DirectX Shader Cache` / `DXCache` específico / `%LOCALAPPDATA%\dxvk` se detectado resíduo) somente após mudança de `PGIVersion`, driver ou regressão confirmada.
6. **`Out-of-Process Telemetry & Bottleneck Classifier`:** Captura CSV/stream de `PresentMon` (ou ETW equivalente) + `QueryVideoMemoryInfo` + CPU por núcleo + working set a cada 1–5 s. Classifica janelas em: `VRAM_THRASHING`, `SHADER_COMPILE_SPIKE`, `CPU_SINGLE_THREAD_OR_CACHE`, `TEAMFIGHT_BURST_DROP`, `TEMPORAL_DEGRADATION_25_45M`, `GPU_BOUND_FILLRATE`, `EXTERNAL_OVERLAY_INTERFERENCE`, ou `UNKNOWN_NEEDS_LAB`.
7. **`A/B Evaluator & Rollback Gate`:** Exige 3 execuções comparáveis (ou pares de cenas padronizadas no Sandbox/Replay) comparando mediana de `frametime`, `1% low`, `0.1% low` e `p99`; se a variante candidata piorar `p99` em >3% ou melhorar menos que o ruído (`±1.5%`), dispara *rollback* automático.
8. **`Lab Mode Adapter` (isolado, fora do executável de matchmaking ou bloqueado sem `-insecure`/Replay):** Integra `deadlock-gsi-dev` para correlacionar `m_nSubclassID` de habilidades/ultimates e `CGameEntitySystem` count com os timestamps de `PresentMon`, realimentando `kb/deadlock_rules.v1.json`.

### 6.3 Schemas JSON (Base de Conhecimento & Diagnóstico)

#### A. `kb/deadlock_rules.v1.json` — Regras Placebo vs Real, Bloqueios e Perfis
```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "schema_version": "1.0.0",
  "game_appid": 1422450,
  "target_build": 6905,
  "convar_dump_build": 6965,
  "pgi_version_hash": "48C04ECAFC6448F8D3F41F0AA3A15D065501751CF45FBE32DF6CB951BC4F7F6E",
  "updated_at": "2026-12-27T00:00:00Z",
  "guarded_sections_unverified_pgi": [
    "Engine2",
    "MaterialSystem2",
    "NetworkSystem",
    "Particles",
    "RenderSystem",
    "SceneSystem",
    "WorldRenderer"
  ],
  "rules": [
    {
      "id": "launch_nojoy",
      "kind": "launch_flag",
      "key": "-nojoy",
      "verdict": "SOURCE1_PLACEBO",
      "apply_target": "launch_options",
      "fairplay": "SAFE",
      "unverified_pgi_risk": false,
      "vac_risk": "NONE",
      "recommended_action": "REMOVE",
      "profiles": {
        "A": { "expected_impact": "NONE" },
        "B": { "expected_impact": "NONE" },
        "C": { "expected_impact": "NONE" }
      },
      "evidence_level": "CONFIRMED_SOURCE",
      "sources": [
        "https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/gameinfo.gi",
        "https://github.com/Sqooky/Deadlock-Optimization-Resources"
      ],
      "rationale": "Ausente na lista de flags extraidas; stock gameinfo.gi ja define cl_joystick_enabled=0 e panorama_joystick_enabled=0."
    },
    {
      "id": "cvar_r_shadows",
      "kind": "convar",
      "key": "r_shadows",
      "verdict": "BLOCKED_GAMEINFO_FLAG",
      "apply_target": "gameinfo_convars",
      "valve_flags": ["cheat", "gameinfo_cannot_override"],
      "fairplay": "SAFE",
      "unverified_pgi_risk": false,
      "vac_risk": "NONE",
      "recommended_action": "USE_VIDEO_TXT_EQUIVALENT",
      "superseding_key": "video.txt:setting.r_citadel_shadow_quality",
      "profiles": {
        "A": { "expected_impact": "NONE_VIA_GAMEINFO" },
        "B": { "expected_impact": "NONE_VIA_GAMEINFO" },
        "C": { "expected_impact": "NONE_VIA_GAMEINFO" }
      },
      "evidence_level": "CONFIRMED_SOURCE",
      "sources": [
        "https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json"
      ],
      "rationale": "Bloqueada via flag gameinfo_cannot_override; ajustar r_citadel_shadow_quality em video.txt."
    },
    {
      "id": "cvar_r_farz",
      "kind": "convar",
      "key": "r_farz",
      "verdict": "FAIRPLAY_VIOLATION",
      "apply_target": "gameinfo_convars",
      "fairplay": "BLOCKED_VISIBILITY",
      "unverified_pgi_risk": false,
      "vac_risk": "NONE",
      "recommended_action": "HARD_DENY",
      "profiles": {
        "A": { "expected_impact": "UNSAFE_POPIN" },
        "B": { "expected_impact": "UNSAFE_POPIN" },
        "C": { "expected_impact": "UNSAFE_POPIN" }
      },
      "evidence_level": "CONFIRMED_SOURCE",
      "sources": [
        "https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/curated/consensus.ts"
      ],
      "rationale": "Altera distancia de desenho causando pop-in de predios e jogadores."
    },
    {
      "id": "cvar_r_texture_pool_size",
      "kind": "convar",
      "key": "r_texture_pool_size",
      "verdict": "REAL_CONDITIONAL",
      "apply_target": "gameinfo_convars",
      "default_value": "1600",
      "value_type": "int",
      "min_value": 128,
      "recommended_values": { "A_2GB": "256", "A_4GB": "512", "B": "stock", "C": "stock" },
      "fairplay": "SAFE",
      "unverified_pgi_risk": false,
      "vac_risk": "NONE",
      "recommended_action": "AB_TEST",
      "profiles": {
        "A": { "expected_impact": "HIGH_VRAM_RELIEF" },
        "B": { "expected_impact": "NEUTRAL" },
        "C": { "expected_impact": "NEUTRAL" }
      },
      "evidence_level": "HYPOTHESIS_INGAME",
      "sources": [
        "https://github.com/deadlock-mod-manager/deadlock-mod-manager/blob/main/packages/perf-catalog/data/catalog.json"
      ],
      "rationale": "Presente no consenso dmm-clean (256); ganho exato contra VRAM thrashing em 2-4 GB precisa de A/B in-game."
    }
  ]
}
```

#### B. `diag/session_report.v1.json` — Relatório de Diagnóstico & Bottleneck
```json
{
  "schema_version": "1.0.0",
  "session_id": "2026-12-27T12:00:00Z_b6905",
  "mode": "production_zero_injection",
  "hardware_profile": {
    "classified_tier": "PROFILE_C",
    "cpu": "string",
    "cpu_ccd_count": 1,
    "cpu_has_hybrid_cores": false,
    "ram_gb": 16,
    "gpu": "string",
    "vram_mb": 8192,
    "driver_version": "string",
    "storage_type": "NVMe|SATA_SSD|HDD"
  },
  "game_config_snapshot": {
    "build": 6905,
    "pgi_version": "string",
    "renderer_flag": "-dx11|-vulkan|default",
    "video_txt_hash": "sha256",
    "gameinfo_hash": "sha256",
    "audit_findings": {
      "placebo_count": 0,
      "removed_convar_count": 0,
      "blocked_convar_count": 0,
      "overridden_by_video_txt_count": 0,
      "unverified_pgi_violations": 0,
      "fairplay_violations": 0
    }
  },
  "phase_metrics": [
    {
      "phase": "laning|mid_game|teamfight_6v6|late_session_25_45m",
      "duration_sec": 300,
      "fps_avg": 0.0,
      "fps_1pct_low": 0.0,
      "fps_01pct_low": 0.0,
      "frametime_p99_ms": 0.0,
      "cpu_busy_p50_ms": 0.0,
      "gpu_busy_p50_ms": 0.0,
      "vram_used_peak_mb": 0,
      "ram_private_mb_start": 0,
      "ram_private_mb_end": 0,
      "single_core_saturation_pct": 0.0,
      "suspected_bottlenecks": ["TEAMFIGHT_BURST_DROP", "TEMPORAL_DEGRADATION_25_45M"],
      "confidence": 0.0
    }
  ],
  "recommended_actions": [
    {
      "action_id": "test_vulkan_vs_dx11",
      "priority": 1,
      "vac_safe": true,
      "reversible": true,
      "requires_restart": true,
      "validation_status": "PENDING_AB"
    }
  ]
}
```

### 6.4 Fluxos Principais
1. **Auditoria Inicial (Safe Scan):** Ler `gameinfo.gi`, `cfg/video.txt` e launch options → rodar `Config Auditor` contra `deadlock_rules.v1.json` → exibir relatório separando *o que funciona hoje* do que virou *placebo/removido/bloqueado/sobrescrito*.
2. **Diagnóstico em Partida (Zero-Injection):** Coletar `PresentMon` + `DXGI VRAM` + CPU/RAM em janela deslizante de 60 s (e agregado 0–10 min, 10–25 min, 25–45+ min) → detectar queda monotônica de `GPU busy` + saturação de 1 thread + crescimento de RAM/VRAM → classificar gargalo principal por perfil A/B/C.
3. **Otimização Closed-Loop:** Propor **uma alavanca por vez** (com backup prévio), exigir A/B (mínimo 3 amostras em cena fixa/replay), calcular delta em `1% low` / `p99`, aplicar ou executar *rollback* automático.

### 6.5 Estratégia de Testes Offline em Linux + Validação Windows
- **Linux (CI / Offline — sem `deadlock.exe`):**
  1. **Parser KeyValues / `gameinfo.gi`:** rodar contra fixtures reais (`stock-6905`, `OptimizationLock`, `OptiLock`, `Kaizuchaneru`, `CRLF`/`LF`, comentários inline, `rate {}` aninhado) garantindo *round-trip* idempotente e preservação de blocos externos.
  2. **Parser `video.txt`:** validar preservação byte-a-byte de tudo até `DEVICEID` (inclusive) e normalização de booleanos/floats.
  3. **Motor de Regras (`Config Auditor`):** validar detecção de `SOURCE1_PLACEBO`, `REMOVED_CONVAR`, `BLOCKED_GAMEINFO_FLAG`, `NOT_CONVAR`, `OVERRIDDEN_BY_VIDEO_TXT`, `UNVERIFIED_PGI_RISK` e `FAIRPLAY_VIOLATION` sobre snapshots fixos de `catalog.json`.
  4. **Classificador de Gargalos Sintético:** injetar séries temporais simuladas de `PresentMon` + VRAM/RAM (simulando Perfis A, B e C, *shader spike*, *VRAM thrashing* e colapso temporal) e asserir classificação + *rollback gate* corretos.
- **Windows (Validação Real com Deadlock):** smoke test de backup/restore SHA-256, verificação de não acionamento de `UnverifiedPGI` na fila oficial e execução do protocolo da Seção 7.

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

> Nenhum número de FPS será prometido antes da conclusão destes experimentos controlados (mesma build, mesmo driver, cena/replay repetível, 3 rodadas por variante, `PresentMon` CSV anexado):

| ID | Pergunta / Hipótese a Validar | Perfis | Protocolo de Teste Controlado | Critério de Sucesso / Rejeição |
| :--- | :--- | :---: | :--- | :--- |
| **EXP-01** | `-dx11` vs `-vulkan` (e suporte real de FSR3 em cada backend na build atual `6905+`) | A, B, C | Replay/Sandbox fixo + rota *zipline* + *teamfight* com bots; 3× cada backend após *warm-up* de shaders (2ª passagem). Coletar `avg`, `1% low`, `0.1% low`, `CPU busy`, `GPU busy`, VRAM. | Vencedor exige ganho ≥3% em `1% low`/`p99` sem crashes ou artefatos. |
| **EXP-02** | Impacto real de `r_texture_pool_size` (`256` / `512` / `1600`) + `r_texture_stream_mip_bias` (`0/1/2`) + VPK `Vindicta Scope Downscale` | **A** | GPU/iGPU 2–4 GB VRAM; partida de 20 min com uso repetido de escopo Vindicta + rota completa no mapa. Monitorar `DXGI Dedicated VRAM Usage` e picos >33 ms. | Eliminação de paginação para RAM compartilhada e redução de *stutters* >33 ms. |
| **EXP-03** | Delta real das 92 ConVars `dmm-clean` em blocos (Sombras/Luzes vs Física/Animação vs Partículas vs Panorama) | **A, B, C** | Aplicar bloco a bloco sobre stock limpo (`video.txt` idêntico) com 3 rodadas cada; isolar quais blocos movem `CPU busy` e quais movem `GPU busy`. | Descartar qualquer bloco com ganho `<1.5%` (dentro do ruído). |
| **EXP-04** | Flags legadas (`-threads`, `-high`, `-noreflex`) vs stock + `r_low_latency` `0/1/2` | **B, C** | Medir `1% low`, `0.1% low`, `p99` e latência *click-to-photon* (ou `PresentMon` `ClickToPhoton` / `RenderLatency` Reflex) em carga de CPU. | Confirmar se `-threads`/`-high` são nulos ou prejudiciais no Deadlock atual. |
| **EXP-05** | **Deadlock sofre do bug `PanelInvalidation` (análogo a CS2 `#4365`) ou degradação V8/VRAM após 25–45 min?** | **C** | **Parte 1 (Zero-Injection):** jogar 2 partidas consecutivas (45–70 min) logando `PresentMon` + RAM/VRAM/CPU-1-core; testar abrir/fechar ESC/TAB rapidamente 10×. **Parte 2 (Lab `-insecure` / Sandbox):** instrumentar `tier0`/Panorama/ETW (`PerfView`/`WPA`) para atribuir ms a `panorama.dll` vs `particles.dll` vs `client.dll`. | Confirmar ou refutar crescimento temporal de `PanelInvalidation` / V8 / working set no Deadlock. |
| **EXP-06** | Correlação de *teamfights* 6v6 com habilidades/ultimates específicas | **B, C** | No **Lab (`-insecure` / Replay)** acoplar `deadlock-gsi-dev` (`DamageEvents` + `EntitySystem` count + `m_vecAbilities`) ao log `PresentMon` durante replay de partida 6v6 de 40 min. | Mapear top-10 habilidades/cenários responsáveis pelo pior `p99` de *frametime*. |
| **EXP-07** | Estado real da fila oficial (`UnverifiedPGI`) com `gameinfo.gi` modificado apenas em `ConVars {}` + `Game citadel/addons` | **A, B, C** | Testar entrada em fila (party e solo) na build mais recente com: (a) stock, (b) apenas bloco `ConVars` `dmm-clean`, (c) apenas `citadel/addons` com VPK benigno (`Blur Disabler`), (d) uma chave de `SceneSystem` (espera-se bloqueio ou aviso). | Validar fronteira exata de aceitação do matchmaking na build vigente. |
| **EXP-08** | Afinidade CCD0 (Ryzen dual-CCD) e isolamento de P-cores (Intel híbrido) | **B, C** | Medir `1% low` / `p99` com afinidade padrão do Windows vs travado em CCD0/P-cores em 3 execuções de replay intenso. | Habilitar recomendação automática **apenas** se delta em `p99` ≥3%. |
| **EXP-09** | Custo real de *overlays* comuns (Steam, Discord, NVIDIA App, Game Bar, RTSS) | **B, C** | Desabilitar um por vez sobre baseline idêntico; medir `1% low`, `p99` e `GPU/CPU busy`. | Ranquear apenas interferências reproduzíveis. |
| **EXP-10** | Precedência exata entre `video.txt` e `gameinfo.gi` + comportamento pós-patch (`PGIVersion`) | **A, B, C** | Definir `r_citadel_shadow_quality 3` em `video.txt` e `0` em `gameinfo.gi`, validar no jogo qual prevalece; repetir para `r_texture_stream_mip_bias`, `fps_max`, `r_low_latency` e `r_citadel_upscaling`. | Confirmar lista de chaves *superseded* para o `Config Auditor`. |

---

*Fim da especificação — Agent-1 (SOTA & Bottleneck Auditor).*
