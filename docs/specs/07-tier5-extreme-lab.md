# 07 — Tier 5: Extreme Lab (`DeadlockOPI.exe`)

> **Documento de Pesquisa & Especificação Técnica — Agent-8 (Tier 5 Extreme Lab Researcher)**
> **Escopo:** Pesquisa de fronteira e especificação de engenharia (sem código de aplicação) para os **4 pilares experimentais do Tier 5** do `DeadlockOPI.exe`: **(5.1)** Binary Writer `MVTX`/`MIDX`/`MDAT` + `meshoptimizer`, **(5.2)** Cirurgia de Shaders Compilados (Offline `.vcs` vs Runtime `VK_LAYER` SPIR-V Rewriting), **(5.3)** Inline Detours `.text` (`MinHook` vs `SafetyHook`) travados em `-insecure`, e **(5.4)** Bare-Metal Session Strip (Windows reversível) & Rota OS Mínimo (Linux + Proton/Native + Gamescope + RADV/Mesa).
> **Dependências diretas de contexto:** [03-panorama-ui-optimization.md](file:///home/antigravity/deadlock-opi-research/docs/specs/03-panorama-ui-optimization.md), [04-smart-vpk-pipeline.md](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md), [05-render-and-engine-hooks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md), [SKILL.md](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md), [source2-internals.md](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/source2-internals.md) e [hooks-and-panorama.md](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/hooks-and-panorama.md).
> **Aviso de isolamento:** Nenhum recurso do **Tier 5** entra no perfil padrão (`Modo Seguro / Matchmaking`). Recursos que alteram bytecode `.text` (**Pilar 5.3**) são **estritamente travados em `-insecure` / Lab Only**.

### Legenda Obrigatória de Evidências
- `[CONFIRMADO EM FONTE]` — Verificado diretamente em código-fonte público, schema, `gameinfo.gi`, dump de strings, issue ou documentação oficial citada com URL e commit SHA exato.
- `[HIPÓTESE A VALIDAR IN-GAME]` — Comportamento de runtime em `deadlock.exe`, aceitação de arquivos modificados ou ganho líquido de FPS/frametime/VRAM ainda não testados em partida real no Windows (ou Linux real).

### Commits & Snapshots de Referência Auditados
| Repositório | Commit SHA / Data | Uso nesta Especificação |
| :--- | :--- | :--- |
| `ValveResourceFormat/ValveResourceFormat` | `afc26b9e3a930fcc58da19726c3484a424e6a983` | `MeshOptimizerVertexDecoder.cs`, `MeshOptimizerIndexDecoder.cs`, `VBIB.cs`, `MeshVertexBuffer.cs`, `MeshIndexBuffer.cs`, `MeshletBuffer.cs`, `WorldNode.cs`, `CompiledShader/*` |
| `zeux/meshoptimizer` | `67a14bf4845963b35b67f857234ab3baf62260d9` (`v1.3` / `1030`) | `src/meshoptimizer.h`, `src/vertexcodec.cpp`, `src/indexcodec.cpp` (codec v0/v1, simplificadores e meshlets) |
| `SteamTracking/GameTracking-Deadlock` | `7710b45d095368535a94595755d14ae212893aba` (`2026-12-25`) | `gameinfo.gi`, `shaders_vulkan_dir.txt`, `shaders_pc_dir.txt`, `core/shaders_vulkan_dir.txt`, `particles_strings.txt`, `scenesystem_strings.txt`, `tier0_strings.txt`, `materialsystem2_strings.txt`, `shaders_vulkan_dir/shaders/vfx/*.slang` |
| `ValveSoftware/csgo-osx-linux` | Issue `#4365` (fechada `2026-07-17`) | Anatomia do bug `PanelInvalidation` (`CUtlRBTree`), detours em `panorama.dll` e correção oficial da Valve em abr/2026 |
| `cursey/safetyhook` | `be6ba4beaa226c6f51b361f2616fcf7042461bd1` (`2026-12-27`) | Biblioteca C++23 (`BSL-1.0`) + `Zydis` para inline/mid hooks com thread freezing |
| `TsudaKageyu/minhook` | `e1a9a8dc1cb777e789fe310bdf11928f86dbc81a` (`v1.3.4`, `2026-12-24`) | Biblioteca C pura (`BSD-2-Clause`) + HDE para inline hooks x86/x64 |
| `Sqooky/Deadlock-Optimization-Resources` | `29a3cc14ceec9846117e03195027e73551feb678` | Flags Linux/Proton (`ENABLE_LAYER_MESA_ANTI_LAG`, `PROTON_FSR4_UPGRADE`, `PROTON_ENABLE_WAYLAND`), kernels e profiling ETW/`perf` |
| `KhronosGroup/SPIRV-Tools` | HEAD (`2026-12-27`, `Apache-2.0`) | Infraestrutura `spirv-opt` / IR rewriting para **Via 5.2B** |
| `ValveSoftware/gamescope` | HEAD (`2026-12-23`) | Microcompositor SteamOS (`embedded` DRM/KMS, `--immediate-flips`, `--rt`, FSR/NIS) |

### Perfis de Hardware Obrigatórios
- **Perfil A — iGPU / GPU com pouca VRAM (2–4 GB VRAM):** gargalo severo em largura de banda de memória (UMA DDR3/DDR4 ou barramento 64–128 bit), *fill-rate* de pixel shaders PBR, *overdraw* e pressão de RAM/VRAM compartilhada.
- **Perfil B — CPU antiga / poucos núcleos / cache L3 pequeno / DDR3–DDR4:** gargalo em submissão de *draw calls*, simulação CPU de partículas (`particles.dll`), *culling* e *batching* (`scenesystem.dll`), *layout/invalidation* de UI (`panorama.dll`) e contenção com processos de fundo do SO.
- **Perfil C — PC médio com quedas severas de 1% low / frametime em teamfights 6v6 e degradação após 25–45 min:** gargalo combinado de *spikes* transientes em 6v6 (partículas + *deferred lights* + shader ALU + UI) e degradação temporal (fragmentação/deriva de RAM/VRAM, possíveis filas de invalidação ou pressão de *working set* do SO).

---

## 1. Resumo Executivo & Hipótese Central

### Hipótese Central
Os Tiers 1–4 do `DeadlockOPI.exe` esgotam praticamente todo o ganho acessível via ConVars públicos/seguros, mip-stripping `.vtex_c`, LOD-shifting `.vmdl_c`, pruning `.vpcf_c`, patch `.vcss_c` e proxies gráficos sem reescrita de shader/geometria. O **Tier 5 (Extreme Lab)** testa a hipótese de que é possível romper o próximo teto físico de performance em **PCs muito fracos (Perfis A e B)** e **teamfights 6v6 (Perfil C)** atacando diretamente os quatro últimos gargalos reais da pilha:

1. **Geometria estática compilada (`Pilar 5.1`):** Mesmo deslocando `m_lodGroupSwitchDistances`, muitos *aggregate meshes* e props estáticos de cenário possuem apenas `LOD0` (ou `LOD` distante insuficientemente agressivo). Como descobrimos que o Deadlock usa **codec `meshoptimizer` v1 exato** (`EncodeVertexBufferVersion 1`, `EncodeVertexBufferLevel 3`, `EncodeIndexBuffer 1`), um *Binary Writer* dedicado consegue decimar **apenas geometria estática não-rigged**, preservando `PHYS`, hitboxes, bounding boxes e clusters.
2. **ALU e *texture fetches* de shaders compilados (`Pilar 5.2`):** No Deadlock, apenas `pbr_vulkan_60_ps.vcs` (`13,85 MB`) e `environment_blend_vulkan_50_ps.vcs` (`2,43 MB`) concentram a maior parte do custo de sombreamento de cenário. Entre cirurgia offline `.vcs` (**Via 5.2A**) e **reescrita SPIR-V em runtime na `VK_LAYER_DEADLOCK_OPI` (`vkCreateShaderModule`, Via 5.2B)**, a **Via 5.2B** elimina o acoplamento frágil ao container `.vcs` proprietário da Valve e sobrevive muito melhor a patches semanais.
3. **Hot-paths CPU-side e causas-raiz em `.text` (`Pilar 5.3`, estritamente `-insecure`):** Em cenários de laboratório offline/sandbox, *inline detours* seguros (`SafetyHook` ou `MinHook`) permitem diagnosticar e cortar diretamente o trabalho *antes* da geração de vértices/draw calls em `particles.dll`, `scenesystem.dll` e `panorama.dll` (caso padrão equivalente à `#4365` reproduza no Deadlock), além de nomear/instrumentar threads reais via `tier0.dll`.
4. **Overhead estrutural do SO em 8 GB RAM / iGPU (`Pilar 5.4`):** Em hardware extremo, o próprio Windows 11 + serviços/overlays/DWM consome 2–4 GB de RAM e tempo de scheduler valioso. Um **Bare-Metal Session Strip 100% reversível** (em tempo de sessão, sem destruir Windows Update/Defender) no Windows e uma **Rota de Referência Extrema Linux + Proton + Gamescope + RADV/Mesa** isolam quanto do gargalo vem do jogo versus do SO.

### Veredito Executivo dos 4 Pilares

| Pilar | Abordagem Recomendada no Extreme Lab | Viabilidade Técnica | Esforço de Eng. | Risco VAC / Matchmaking | Perfil Mais Beneficiado |
| :--- | :--- | :---: | :---: | :---: | :---: |
| **5.1 — `MVTX`/`MIDX`/`MDAT` + `meshoptimizer`** | Binary Writer C++/Rust/C# usando `zeux/meshoptimizer` v1.3 (`version=1, level=3`), inicialmente sem `MSLT` (classic VB/IB) | **Média–Alta** *(codec 100% confirmado!)* | **Alto** (formato `MSLT` + `SplitDepthStream` + `MDAT`) | **Baixo** (VPK local; mesmo perfil de risco do Tier 4) | **Perfil B** e **Perfil A** |
| **5.2A — Cirurgia Offline `.vcs`** | Desempacotar `vcs2`/KV3 v70+ → alterar DXBC/SPIR-V → reempacotar `.vcs` | **Baixa–Média** *(metadata opaca + override não confirmado)* | **Muito Alto** (DXBC sem decompilador aberto em VRF!) | **Baixo–Médio** (se overrides `.vcs` forem aceitos) | **Perfil A** |
| **5.2B — Runtime SPIR-V Rewriting (`VK_LAYER`)** | Interceptar `vkCreateShaderModule` + `SPIRV-Tools` + cache em disco `XXH3-64` | **Alta** *(API Vulkan oficial + Apache-2.0)* | **Médio–Alto** (heurística de *passes* / risco de regressão visual) | **Baixo–Médio** (explicit layer, zero patch em `.text`) | **Perfil A** e **Perfil C** |
| **5.3 — Inline Detours `.text` (`MinHook`/`SafetyHook`)** | Lab/diagnóstico em `panorama.dll`, `particles.dll`, `scenesystem.dll`, `tier0.dll` | **Alta** (engenharia reversa viável com `deadlock-gsi-dev`) | **Médio** (manutenção pesada a cada patch) | **Crítico** — **PROIBIDO fora de `-insecure`** | **Perfil B** e **Perfil C** |
| **5.4 — Bare-Metal Windows / Linux+Gamescope** | Windows: sessão reversível (nunca debloat destrutivo) / Linux: Proton + Wayland ou Gamescope embedded + Mesa Anti-Lag | **Muito Alta** | **Baixo–Médio** | **Zero** (apenas nível SO / Vulkan loader oficial) | **Perfil A** (8 GB/iGPU) e **Perfil B** |

### Linha Vermelha Ética & Competitiva (Inviolável — Mesmo em `-insecure`!)
Conforme estabelecido em [05-render-and-engine-hooks.md](file:///home/antigravity/deadlock-opi-research/docs/specs/05-render-and-engine-hooks.md#L40-L48) e [04-smart-vpk-pipeline.md](file:///home/antigravity/deadlock-opi-research/docs/specs/04-smart-vpk-pipeline.md#L34-L37), **nenhuma pesquisa ou experimento do Tier 5 pode violar fair-play**:

1. **Zero *wallhacks*, *chams*, ESP ou leitura tática:** Nenhum shader reescrito (5.2), malha decimada (5.1) ou detour (5.3) pode tornar paredes/coberturas translúcidas, alterar depth test (`OpExecutionMode` / `DepthWrite` / `DepthFunc`), remover *occluders* ou destacar heróis através da geometria.
2. **Zero remoção de *smokes*, neblina tática ou telegráficos de habilidade:** Shaders de *smoke*/fog volumétrica tática (`fog_plane`, `cs_volumetric_fog`, `deferred_fogging`), AoEs, cones, indicadores de Ultimate, efeitos de *parry* e modelos `models/heroes/**`, `models/npc/**`, `models/objectives/**` são **estritamente imutáveis**.
3. **Zero *tampering* de `vphysics2` ou `networksystem` / netcode — e por que isso é tecnicamente inútil (além de antiético):**
   - No modelo multiplayer clássico da Valve (Source/Source 2) — autoritativo no servidor com *client-side prediction* e *lag compensation* — **o servidor é a única fonte de verdade** para posições, colisões, projéteis e dano (`[CONFIRMADO EM FONTE]` sobre o modelo autoritativo Source/Source 2 e replicação de `C_CitadelGameRules` / `PlayerDataGlobal_t` em `deadlock-gsi-dev`).
   - Alterar colisões, tickrate, `m_flSimulationTime` ou pacotes em `vphysics2.dll` / `networksystem.dll` no cliente **não reduz carga do servidor nem concede vantagem real**; produz apenas **dessincronização client-side severa**: *rubberbanding* (o servidor corrige o estado local no snapshot seguinte causando *prediction errors* e *stutter* extra!), projéteis/habilidades fantasmas que não registram dano, falha de *parry* e quebra de interpolação. Além disso, é o vetor primário de banimento do anti-cheat comportamental *server-side* introduzido pela Valve desde set/2024 (ver Seção 4.7 de `05-render-and-engine-hooks.md`).
4. **Isolamento rígido `-insecure` para o Pilar 5.3:** O módulo de *inline detours* em `.text` **DEVE** verificar a presença literal de `-insecure` na linha de comando do `deadlock.exe` (e ausência de `-trusted` / sessão VAC conectada) antes de sequer chamar `MH_Initialize()` ou `safetyhook::create_inline()`. Sem `-insecure`, o binário recusa inicialização e permanece inerte.

---

## 2. O que já existe hoje (e por que não basta)

| Frente / Pilar | Soluções Atuais | Lacuna Estrutural Comprovada |
| :--- | :--- | :--- |
| **5.1 — Geometria Estática** | `ValveResourceFormat` (`VRF`, MIT) decodifica `MVTX`/`MIDX`/`MSLT` e `meshoptimizer`; `04-smart-vpk-pipeline.md` implementa LOD-shifting em `DATA` (`m_lodGroupSwitchDistances`). | `VRF` **não serializa** `VBIB`/`MBUF`/`MVTX`/`MIDX`/`MSLT` (`VBIB.cs:1048` lança `NotImplementedException` `[CONFIRMADO EM FONTE]`). Props e malhas agregadas sem `LOD1`/`LOD2` úteis permanecem em `LOD0` full-poly mesmo com LOD-shifting. |
| **5.2 — Shaders Compilados** | `VRF` (`CompiledShader/`) lê `.vcs` v58–v72 e decompila SPIR-V via `SPIRV-Cross`; `05-render-and-engine-hooks.md` propõe bypass de *passes* inteiros fullscreen (`bloom`/`blur`/`DOF`). | `VRF` **não decompila DXBC** (`VfxShaderFileDXBC.cs:55` diz `"DXBC decompilation is currently not supported."` `[CONFIRMADO EM FONTE]`) e **não tem writer `.vcs`**. Bypass de pass fullscreen não alivia o custo **interno** do uber-shader `pbr_vulkan_60_ps.vcs` (`13,85 MB`) ou `environment_blend` (`2,43 MB`) em superfícies opacas do cenário! |
| **5.3 — Hot-Paths CPU `.text`** | `05-render-and-engine-hooks.md` usa ConVars (`VEngineCvar007`) e `03-panorama-ui-optimization.md` usa `CUIEngine::RunScript` (Via B). A issue `csgo-osx-linux#4365` demonstrou detours manuais no CS2 para diagnosticar `PanelInvalidation`. | ConVars como `cl_particle_max_count` ou `r_particle_max_detail_level` são globais/grosseiros (sem orçamento dinâmico CPU por frame antes da emissão de vértices). Não existe harness open-source para Deadlock aplicando *hard cap* CPU-side isolado em `-insecure` nem instrumentação interna de threads/VProf de `tier0.dll`. |
| **5.4 — OS / Bare-Metal** | Scripts comunitários de "Windows debloat" (ex.: Tiny11 Core, scripts PowerShell agressivos em gists/GitHub) e flags soltas de Proton/Linux em `Sqooky/Deadlock-Optimization-Resources`. | Scripts de debloat **destroem irreversivelmente** Windows Update, Defender, Microsoft Store e Gaming Services/Xbox `[CONFIRMADO EM FONTE]`. Guias comunitários Linux frequentemente repetem flags **obsoletas ou míticas** (ex.: `RADV_PERFTEST=gpl`, já padrão desde o Mesa 23.1!) e confundem status nativo vs Proton do Deadlock. |

---

## 3. Alternativas Técnicas Exploradas

### 3.1 Conservadora / Referência Lab
- **5.1:** Não reescrever buffers binários; manter apenas LOD-shifting via `DATA` KV3 (Tier 4 / `04-smart-vpk-pipeline.md`) e adicionar apenas um *analyzer* read-only (`VRF` + `meshopt_analyzeVertexCache`) para quantificar quais props e `m_aggregateSceneObjects` realmente carecem de `LOD1+` antes de investir no writer.
- **5.2:** Usar apenas **Via 5.2B em modo passivo (inspeção)** dentro de `VK_LAYER_DEADLOCK_OPI`: logar hashes `XXH3-64` de SPIR-V em `vkCreateShaderModule`, executar `spirv-opt` padrão (`-O` / `--inline-entry-points-exhaustive` / dead-code elim, estritamente semântico/lossless) e medir se o compilador da Valve/driver ainda deixa oportunidades óbvias.
- **5.3:** Apenas *profiling* **read-only** via detours em `-insecure` (sem alterar lógica do jogo!): medir tempos de `PanelInvalidation`, `CParticleCollection::RenderBatchedCollections`, `CSceneSystem::KickoffBatchList` e mapear threads via `tier0.dll` (`CVProfile`).
- **5.4:** **Zero alterações persistentes no Windows** — apenas encerramento assistido de apps pesados do usuário (navegadores, launchers secundários, overlays) + Power Plan `High Performance` reversível; no Linux, rodar **Proton Experimental / Proton-CachyOS + `-vulkan`** em sessão Wayland padrão.

### 3.2 Balanceada
- **5.1:** Binary Writer `MVTX`/`MIDX`/`MDAT` operando **exclusivamente em `.vmdl_c`/`.vmesh_c` estáticos clássicos sem `MSLT` e sem `SplitDepthStream`** (fallback seguro para meshes sem meshlets), usando `meshopt_simplify` com `meshopt_SimplifyLockBorder` (meta: 40–60% dos triângulos), re-indexação + `meshopt_optimizeVertexCache` + `meshopt_optimizeVertexFetch` + re-encode `version=1, level=3`.
- **5.2 (Via 5.2B — Preferencial):** Reescrita SPIR-V **conservadora** em `vkCreateShaderModule` para *fragment shaders* do cenário identificados em calibração offline (ex.: folding de branch de *detail texture* ou *parallax* quando marcado por fingerprint estrutural verificável + whitelist ética), **com cache em disco por `(build_id, spirv_xxh3_64, profile_id)`** para zero compile-stutter em partidas subsequentes.
- **5.3 (`-insecure` apenas):** *Mitigation hook* condicional em `panorama.dll` (apenas se `EXP-T5-05` comprovar loop equivalente à `#4365` no Deadlock) + **hard cap** de orçamento CPU em `particles.dll` que degrada apenas submissões secundárias acima de um teto de `ms/frame` (ex.: `2.5 ms`).
- **5.4:** **Bare-Metal Session Strip reversível** no Windows (snapshot do estado original → `EmptyWorkingSet` seletivo em processos de fundo + pausa temporária apenas de serviços em *allowlist* segura como `SysMain`/`WSearch`/telemetria não-crítica + restauração garantida via `ServiceController` + *mutex* de recuperação após crash/reboot!). No Linux: `ENABLE_LAYER_MESA_ANTI_LAG=1 PROTON_ENABLE_WAYLAND=1 PROTON_USE_NTSYNC=1 %command% -vulkan`.

### 3.3 Agressiva
- **5.1:** Binary Writer completo suportando **`MVTX` + `MIDX` + `MDAT` + `MSLT` (meshlets!) + `SplitDepthStream`**, incluindo simplificação de **`m_aggregateSceneObjects`** compilados nos `worldnodes`, com `meshopt_simplifyWithAttributes` (pesos de UV/normal) e fallback `meshopt_simplifySloppy` para props muito distantes/pequenos (`error <= 0.02`). **Risco alto:** recriar o layout `MSLT` de janela deslizante 6-bit e os streams separados de profundidade/cor sem erro exige validação rigorosa em `deadlock.exe`.
- **5.2 (Via 5.2A + 5.2B):** **Via 5.2A** offline em `shaders_vulkan_dir.vpk` / `shaders_pc_dir.vpk` substituindo *static combos* inteiros pesados (ex.: redirecionar variantes com `F_DETAIL`/`F_ADVANCED_TRANSLUCENCY` para variantes mais simples compiladas pela própria Valve no mesmo `.vcs` — *combo aliasing*, sem sequer precisar recompilar DXBC/SPIR-V!) + **Via 5.2B** agressiva simplificando loops de amostragem em `pbr` / `xegtao` / `denoise_blur` no SPIR-V.
- **5.3 (`-insecure` apenas):** Detours com `SafetyHook` (`MidHook` + `InlineHook`) em `scenesystem.dll` (`CAggregateSceneObjectDesc::DrawArray` / `CInstancedMeshSceneObjectDesc::DrawArrayMeshlets`) e `particles.dll` (`C_OP_RenderModels::PostSimulate`, `GPUSimulateParticles`) para descarte antecipado baseado em orçamento CPU-side estrito por frame + desabilitação seletiva de *overlays* internos em teste.
- **5.4:** No Windows: limpeza controlada de *Standby List* via `NtSetSystemInformation(SystemMemoryListInformation)` (requer elevação e `SeProfileSingleProcessPrivilege`) apenas quando memória livre < limite em máquinas de **8 GB RAM / iGPU**. No Linux: **Gamescope em modo *embedded* (DRM/KMS direto em TTY dedicado)** sem desktop environment (`gamescope -W ... -H ... --immediate-flips --rt -f -- ...`) com janela mínima de RAM (~150–400 MB de SO idle vs ~2–3,5 GB no Windows 11).

### 3.4 Inédita — Fronteira Extreme Lab
Quatro ideias genuinamente inéditas combinando as descobertas de código real desta pesquisa:

1. **Combo Aliasing Zero-Recompile em `.vcs` (Via 5.2A-Lite):** Em vez de decompilar/editar DXBC (inviável no `VRF`) ou recompilar HLSL/Slang sem o `shadercompiler` da Valve, o otimizador reescreve apenas a **tabela de offsets `StaticComboEntries` / `m_byteCodeIndex`** dentro do `.vcs` para apontar combos caros (ex.: combo com `F_DETAIL=1`) para o *payload* já compilado de um combo mais leve **do mesmo shader** (ex.: `F_DETAIL=0`), **preservando metadados de assinatura e bindings quando compatíveis**! *(Requer validação in-game se overrides `.vcs` são aceitos e compatibilidade de `ConstantBufferBindingSlots` / `AttribMap` — ver Seção 4.2.)*
2. **Vulkan SPIR-V Spec-Constant & Branch-Folding Cache (Via 5.2B):** Combinando a descoberta de `SpecializationConstant` em `VfxShaderFileVulkan.cs` com interceptação em `vkCreateShaderModule` (`VK_LAYER_DEADLOCK_OPI`), o rewriter injeta *early-out* ou constante de *compile-time* em *feature toggles* internos de fragment shaders do cenário (permitindo que o **próprio compilador backend do driver** — LLVM/ACO/Intel IGC — execute *dead-code elimination* real e elimine *texture fetches* inteiros na compilação do pipeline PSO!), mantendo cache persistente `spirv_cache/<build>/<xxh3>.spv`.
3. **Budget-Aware Particle & Aggregate Pre-Submission Governor em `-insecure` (5.3):** Em vez de `cl_particle_max_count` fixo (cego para importância competitiva), um detour em `CParticleCollection::RenderBatchedCollections` cruza o *handle* / ponteiro da definição da partícula contra a **mesma whitelist semântica `CRITICAL`/`SECONDARY`/`AMBIENT` do `SemanticClassifier` (`04-smart-vpk-pipeline.md`)**: sob excesso de tempo CPU em 6v6, pula renderização/submissão **somente** de coleções `AMBIENT`/`SECONDARY`, garantindo 100% de orçamento para `CRITICAL`!
4. **Dual-OS Reproducible Benchmark Frame (Windows Bare-Metal vs Linux Gamescope):** Usar o mesmo replay 6v6 + `PresentMon` (Windows) / `MangoHud` + `perf` (Linux) + `VK_LAYER_DEADLOCK_OPI` (idêntica em ambos os SOs!) para quantificar exatamente o *OS tax* (RAM/VRAM/1% low) em uma APU de 8 GB RAM (Perfis A e B).

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1 Pilar 5.1 — Binary Writer `MVTX`/`MIDX`/`MDAT` + `meshoptimizer`

#### (a) Prova Definitiva: O Deadlock USA `meshoptimizer` v1!
A inspeção direta de `game/citadel/gameinfo.gi` (linhas 266–276) em `SteamTracking/GameTracking-Deadlock` (`7710b45d`) confirma a configuração exata do compilador de malhas da Valve (`[CONFIRMADO EM FONTE]`: [`gameinfo.gi#L266-L276`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi#L266-L276)):
```text
MeshCompiler
{
    OptimizeForMeshlets 1
    TrianglesPerMeshlet 64        // Maximum valid value currently is 126
    UseMikkTSpace 1
    EncodeVertexBuffer 1
    EncodeVertexBufferVersion 1
    EncodeVertexBufferLevel 3
    EncodeIndexBuffer 1
    SplitDepthStream 1
}
```
E mais abaixo (`WorldRendererBuilder`, linhas 286–289): `UseAggregateInstances "1"`, `AggregateInstancingMeshlets "1"`, `BakePropsWithExtraVertexStreams "1"`, `MergeTranslucents "1"` (`[CONFIRMADO EM FONTE]`).

#### (b) Compatibilidade Bit-a-Bit de Codec: `ValveResourceFormat` vs `zeux/meshoptimizer` v1.3 (`1030`)
Inspeção cruzada direta entre `VRF` (`afc26b9e`) e `zeux/meshoptimizer` (`67a14bf4`):

| Parâmetro de Codec | `ValveResourceFormat` (`afc26b9e`) | `zeux/meshoptimizer` (`67a14bf4`, v1.3 / `1030`) | Compatibilidade |
| :--- | :--- | :--- | :---: |
| **Vertex Header Byte** | `VertexHeader = 0xa0` ([`MeshOptimizerVertexDecoder.cs#L12`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Compression/MeshOptimizerVertexDecoder.cs#L12)) | `kVertexHeader = 0xa0` ([`vertexcodec.cpp#L123`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/vertexcodec.cpp#L123)) | **100% Exata** |
| **Vertex Format Version** | `DecodeVertexVersion = 1` (suporta `v0` e `v1`; `BitsV1 = [0,1,2,4,8]`, `TailMinSizeV1 = 24`, `TailMinSizeV0 = 32`, `VertexBlockSizeBytes = 8192`, `VertexBlockMaxSize = 256`) | `kDecodeVertexVersion = 1`, `gEncodeVertexVersion = 1`, `kTailMinSizeV1 = 24`, `kTailMinSizeV0 = 32`, `kVertexBlockSizeBytes = 8192`, `kVertexBlockMaxSize = 256` ([`vertexcodec.cpp#L125-L133`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/vertexcodec.cpp#L125-L133)) | **100% Exata** (`v1`!) |
| **Vertex Compression Level** | Decodifica todos os níveis `0..3` de `v1` (via `control` bytes `vertexSize / 4`) | `meshopt_encodeVertexBufferLevel(..., level=3, version=1)` — requer `version = 1` para nível surtir efeito (`level` ∈ `[0..3]`, default `2`, Deadlock usa **`3`**!) ([`meshoptimizer.h#L368-L377`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/meshoptimizer.h#L368-L377)) | **100% Exata** |
| **Index Header Byte** | `IndexHeader = 0xe0` ([`MeshOptimizerIndexDecoder.cs#L13`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Compression/MeshOptimizerIndexDecoder.cs#L13)) | `kIndexHeader = 0xe0` (listas de triângulos; `kSequenceHeader = 0xd0` para sequências) ([`indexcodec.cpp#L13-L14`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/indexcodec.cpp#L13-L14)) | **100% Exata** |
| **Index Format Version** | `DecodeIndexVersion = 1` (`0xe1` = v1, `0xe0` = v0) | `gEncodeIndexVersion = 1`, `kDecodeIndexVersion = 1`; `meshopt_encodeIndexVersion(1)` ([`indexcodec.cpp#L16-L17`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/indexcodec.cpp#L16-L17)) | **100% Exata** |
| **Compressão Externa Zstd / Z3** | `VBIB.cs#L427-L455`: `MDAT` possui `m_bMeshoptCompressed`, `m_bCompressedZSTD` (Zstd **após** meshopt!) e `m_bCompressedZ3` (lança `NotSupportedException`!) | Não aplica Zstd; camada externa `Zstd` opcional sobre o buffer meshopt | **Regras claras:** abortar se `m_bCompressedZ3 == 1` |

`[CONFIRMADO EM FONTE]` — **Conclusão chave:** Não existe bloqueio de codec! Um buffer gerado por `meshopt_encodeVertexBufferLevel(..., level=3, version=1)` e `meshopt_encodeIndexBuffer(...)` (com `meshopt_encodeIndexVersion(1)`) **é byte-compatível com o decodificador do Source 2 / VRF** (respeitando `vertex_size % 4 == 0 && vertex_size <= 256` e `index_count % 3 == 0`).

*(Nota: em `MeshOptimizerVertexDecoder.cs`, a linha 19–20 também reflete `TailMinSizeV1 = 24` e `TailMinSizeV0 = 32`, e `VRF` herda os próprios vetores de teste de `zeux/meshoptimizer/demo/tests.cpp` em [`Tests/Compression/MeshOptimizerTest.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/Tests/Compression/MeshOptimizerTest.cs).)*

#### (c) Anatomia Real de `MVTX`, `MIDX`, `MDAT`, `MSLT` e `WorldNode`
Verificado diretamente no `VRF` (`afc26b9e`) `[CONFIRMADO EM FONTE]`:
- **`MVTX`** ([`MeshVertexBuffer.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Blocks/MeshVertexBuffer.cs)) e **`MIDX`** ([`MeshIndexBuffer.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Blocks/MeshIndexBuffer.cs)): herdam `RawBinary` — são **blobs crus**, sem header próprio! Todo metadado fica no bloco **`MDAT`** (KV3 v5).
- **`MDAT` / `VBIB.cs#L386-L456`:** cada buffer em `m_vertexBuffers` / `m_indexBuffers` aponta para `m_nBlockIndex` (índice do bloco `MVTX`/`MIDX` no container `Resource`), flags `m_bMeshoptCompressed`, `m_bCompressedZSTD`, `m_bCompressedZ3`, mais `m_inputLayoutFields[]` (`m_pSemanticName`, `m_nSemanticIndex`, `m_Format` `DXGI_FORMAT`, `m_nOffset`, `m_nSlot`, `m_nSlotType`, `m_nInstanceStepRate`, `m_szShaderSemantic`).
- **`MBUF`** ([`MBUF.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Blocks/MBUF.cs)): subclasse direta de `VBIB` (formato intermediário/legado); `VBIB.Serialize()` lança `NotImplementedException` (`VBIB.cs:1048-1051`).
- **`MSLT`** ([`MeshletBuffer.cs#L5-L76`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Blocks/MeshletBuffer.cs#L5-L76)): **descoberta crítica de complexidade!** Em malhas com meshlets, `MIDX` é usado apenas pelo caminho clássico VS/FS; **o caminho meshlet usa `MSLT` diretamente**:
  - Cada entrada é um `uint32` (concatenação de `m_nVertexCount` entradas por meshlet).
  - Bits altos (`entry >> 18`, 14 bits): lista de vértices locais do meshlet (referência em `MVTX` em `m_nVertexOffset + localIndex`).
  - Bits baixos (`entry & 0x3FFFF`, 18 bits, para `t = 0 .. m_nTriangleCount - 1`): **3 referências de 6 bits** em janela deslizante de 64 entradas (`(maxIntroduced + 1) & 63` introduz novo vértice; outro valor reutiliza dentro da janela de 64!).
  - **Nota crítica:** Como `gameinfo.gi` define `OptimizeForMeshlets 1` e `TrianglesPerMeshlet 64`, e `scenesystem_strings.txt` confirma `CBaseSceneObjectDesc::DrawArrayMeshlets`, `CAggregateSceneObjectDesc::DrawArray` e `CInstancedMeshSceneObjectDesc::DrawArrayMeshlets` `[CONFIRMADO EM FONTE]`, **se um mesh estático do Deadlock tiver bloco `MSLT`, decimar apenas `MVTX`/`MIDX` sem regenerar `MSLT` corromperá a renderização!**
- **`WorldNode.cs`** ([`WorldNode.cs#L17-L45`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/WorldNode.cs#L17-L45)): expõe `m_sceneObjects`, `m_aggregateSceneObjects` (`m_nLayer` separado) e `m_clutterSceneObjects` (`BeginCullSize`, `EndCullSize`, `Tiles`). O schema textual `AggregateSceneObject_t.h` **não** consta em `DumpSource2/schemas/worldrenderer/` do Deadlock (404 verificado em `7710b45d` — somente `World_t.h`, `NodeData_t.h`, `CVoxelVisibility.h`, `WorldBuilderParams_t.h`, etc. foram dumpados); os campos exatos de `m_aggregateSceneObjects` no Deadlock ficam marcados como `[HIPÓTESE A VALIDAR IN-GAME]` (inspecionar diretamente em um `.vwnod_c` real do `pak01_dir.vpk` via `Source2Viewer-CLI`).
- **Armadilha de `SplitDepthStream 1`:** Quando ativo, pode existir um stream de profundidade/posição separado do stream de atributos (color/normal/tangent/UV). Decimar o stream principal **sem** remapeamento idêntico no stream de profundidade gera *z-fighting*, sombras quebradas e falhas de *GPU occlusion culling* (`sc_aggregate_gpu_occlusion_culling`) `[HIPÓTESE A VALIDAR IN-GAME]` quanto à flag exata em `MDAT`.

#### (d) APIs `zeux/meshoptimizer` Aplicáveis à Decimação Estática
Confirmadas em [`src/meshoptimizer.h`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/meshoptimizer.h#L466-L740) `[CONFIRMADO EM FONTE]`:
- `meshopt_simplify(...)`: simplificação preservando topologia; flags recomendadas: `meshopt_SimplifyLockBorder` (não abrir frestas em bordas de tile/chunk/costura UV!) e `meshopt_SimplifyErrorAbsolute` (quando usando `meshopt_simplifyScale` para erro máximo em unidades de mundo, ex.: `<= 2.0` unidades).
- `meshopt_simplifyWithAttributes(...)`: incorpora até `32` floats de atributo (ex.: UV `TEXCOORD0` + normal decodificada + lightmap UV `TEXCOORD1`!) na métrica de erro, evitando distorção de textura/lightmap em cenário! **Essencial para `environment_blend` e superfícies com lightmap!**
- `meshopt_simplifySloppy(...)`: alternativa agressiva **sem** garantia de topologia — útil apenas para *clutter* / props minúsculos distantes (nunca para paredes/pisos/coberturas onde buracos criariam falsas linhas de visão = violação ética!).
- Pós-processamento obrigatório antes de gravar: `meshopt_optimizeVertexCache` → `meshopt_optimizeOverdraw` (`threshold = 1.05`) → `meshopt_optimizeVertexFetchRemap` + remap de **todos** os streams (incluindo *depth stream*!) → `meshopt_buildMeshlets` (`max_vertices = 64`, `max_triangles = 64` alinhado a `TrianglesPerMeshlet 64`, quando `MSLT` presente) → `meshopt_encodeVertexBufferLevel(..., level=3, version=1)` + `meshopt_encodeIndexBuffer(...)` (`version=1`).
- **Exclusão obrigatória (fail-closed):** rejeitar imediatamente qualquer `.vmdl_c`/`.vmesh_c` que: (1) case com `models/heroes/**`, `models/npc/**`, `models/objectives/**`, `models/props_gameplay/**`; (2) contenha atributos `BLENDINDICES`/`BLENDWEIGHT`/`BLENDWEIGHTS` (skinning!); (3) possua blocos `ANIM`, `MRPH`, `AGRP`, `ASEQ`, `SNAP` ou `m_hitboxsets` não-vazios; (4) use `m_bCompressedZ3 == 1`; (5) tenha `SplitDepthStream` / `MSLT` se o writer estiver em modo Balanceado (até PoC do modo Agressivo passar). **`PHYS`, `m_modelSkeleton`, bounding boxes (`m_vBoundsMin`/`Max`) e clusters de visibilidade permanecem 100% intactos.**

---

### 4.2 Pilar 5.2 — Cirurgia de Shaders Compilados (Offline `.vcs` vs Runtime SPIR-V)

#### (a) Como o Deadlock Empacota Shaders `.vcs` (`SteamTracking/GameTracking-Deadlock`)
Verificado diretamente no commit `7710b45d` `[CONFIRMADO EM FONTE]`:
- **NÃO existem `.vcs` dentro de `game/citadel/pak01_dir.txt`!** Eles ficam em VPKs de shaders dedicados separados (`game/citadel/shaders_vulkan_dir.vpk`, `game/citadel/shaders_pc_dir.vpk` e `game/core/shaders_vulkan_dir.vpk`, `game/core/shaders_pc_dir.vpk`).
- **Inventário real e tamanhos medidos** ([`shaders_vulkan_dir.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/shaders_vulkan_dir.txt), [`shaders_pc_dir.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/shaders_pc_dir.txt), [`core/shaders_vulkan_dir.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/core/shaders_vulkan_dir.txt)):

| Pacote | Arquivos | Tamanho Total | Principais Alvos / Maiores `.vcs` |
| :--- | :---: | :---: | :--- |
| `citadel/shaders_vulkan_dir` | `303` | **`44,58 MB`** | `pbr_vulkan_60_ps.vcs` (`13,85 MB`, CRC `00955e9fa8` **idêntico** ao `_50_ps.vcs`!), `spritecard_vulkan_50_vs.vcs` (`3,87 MB`), `rtx_pathtracer_vulkan_60_rtx.vcs` (`3,52 MB`), `spritecard_vulkan_50_ps.vcs` (`2,94 MB`), `environment_blend_vulkan_50_ps.vcs` (`2,43 MB`), `deferred_lighting_vulkan_50_cs.vcs` (`175,8 KB`), `denoise_blur_vulkan_50_ps.vcs` (`48,1 KB`), `citadel_snow_vulkan_50_ps.vcs` (`46,3 KB`), `cs_volumetric_fog_vulkan_50_cs.vcs` (`17,6 KB`), `xegtao_vulkan_50_cs.vcs` (`13,5 KB`), `motionblur_cs_vulkan_50_cs.vcs` (`7,7 KB`), `bloom_downsample_vulkan_50_ps.vcs` (`4,3 KB`), `ssao_convert_depth_vulkan_50_ps.vcs` (`2,1 KB`) |
| `citadel/shaders_pc_dir` | `261` | **`16,57 MB`** | `pbr_pc_50_ps.vcs` (`10,95 MB`), `spritecard_pc_50_vs.vcs` (`1,49 MB`), `spritecard_pc_50_ps.vcs` (`1,35 MB`), `environment_blend_pc_50_ps.vcs` (`1,01 MB`), `pbr_pc_50_vs.vcs` (`909,5 KB`), `deferred_lighting_pc_50_cs.vcs` (`512,4 KB`), `denoise_blur_pc_50_ps.vcs` (`78,3 KB`), `citadel_snow_pc_50_ps.vcs` (`29,5 KB`), `cs_volumetric_fog_pc_50_cs.vcs` (`25,8 KB`) |
| `core/shaders_vulkan_dir` | `572` | **`8,40 MB`** | `rtx_pathtracer_vulkan_60_rtx.vcs` (`2,23 MB`), `spritecard_vulkan_50_vs.vcs` (`2,22 MB`), `spritecard_vulkan_50_ps.vcs` (`1,70 MB`), `cull_instanced_meshes_vulkan_50_cs.vcs` (`245,5 KB`), `cull_aggregate_fragments_vulkan_50_cs.vcs` (`135,8 KB`) |

- **Features reais do uber-shader `pbr`** confirmadas em [`pbr.slang`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/shaders_vulkan_dir/shaders/vfx/pbr.slang) (`Version = 15`, `VULKAN_SM_60`, programs `ps, vs, rtx`): `F_DETAIL`, `F_ADVANCED_TRANSLUCENCY`, `F_SECONDARY_UV`, `F_PAINT_VERTEX_COLORS`, `F_ENABLE_TEXTURE_TRANSFORMS`, `F_OVERRIDE_BLOOM_AMOUNT`, `F_CLOAK` (nota: **NUNCA** remover `F_CLOAK`, `F_ALPHA_TEST`, `F_DISABLE_DEPTH_WRITE` — afetam legibilidade/visibilidade!).
- **Override `.vcs` em `citadel/opi_addons/`:** Como `gameinfo.gi` **não** declara search paths separados para shaders (usa `Game citadel` / `Game core`), não há confirmação em fonte pública de que o `CMaterialMode::FindOrLoadVfx` / filesystem do Deadlock aceita sobrescrever `shaders/vfx/*.vcs` via `citadel/opi_addons/pak01_dir.vpk` (vs exigir patch direto em `shaders_vulkan_dir.vpk`). Marcado explicitamente como **`[HIPÓTESE A VALIDAR IN-GAME]`** (`EXP-T5-02`).

#### (b) Anatomia Interna Real do Formato `.vcs` (`ValveResourceFormat/CompiledShader`)
Auditado em `VRF` (`afc26b9e`) `[CONFIRMADO EM FONTE]`:
1. **Dois envelopes suportados** ([`VfxProgramData.cs#L20-L541`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/VfxProgramData.cs#L20-L541)):
   - **Binário `vcs2` (`MAGIC = 0x32736376`):** `int32 VcsVersion` (`58..72` suportadas pelo VRF; `>= 64` lê `uint32 AdditionalFiles` flags `HasPixelShaderRenderState`, `HasRaytracing`, `HasMeshShader`; `>= 68` remove Hull/Domain). Em seguida: `ProgramHashes` (GUIDs MD5 por programa), `VariableDescriptionVersionHash` (GUID), `VariableSourceMax`, `StaticComboArray`, `StaticComboRules`, `DynamicComboArray`, `DynamicComboRules`, `VariableDescriptions`, `TextureChannelProcessors`, `ExtConstantBufferDescriptions`, `VsInputSignatures` (somente `Features`/`VertexShader`), tabela de `combosCount` entradas (`int64 staticComboId[]` + `int32 fileOffset[]`), e **`int32 offsetToEndOfFile`** validado contra `BaseStream.Length`!
   - **Resource KV3 (`VcsVersion >= 70`):** envelope `Resource` padrão (`HeaderVersion = 12`) com `DATA` `BinaryKV3` (`m_programHashes`, `m_variableDescriptionVersionHash`, `m_byteCodeIndex` esparso etc.). *(Qual versão exata — 68, 69, 70 ou 72 — o Deadlock atual grava nos `.vcs` locais exige leitura direta no cliente Windows: `[HIPÓTESE A VALIDAR IN-GAME]`.)*
2. **Compressão dos blocos de static combo** ([`VfxStaticComboVcsEntry.cs#L14-L154`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/VfxStaticComboVcsEntry.cs#L14-L154)):
   - Se `int32 compressionTypeOrSize >= 0`: pode ser cru ou `LZMA_MAGIC = 0x414D5A4C` + `int32 uncompSize` + `int32 compSize`.
   - Se `< 0` (`compressionType = -compressionTypeOrSize`): lê `int32 uncompSize`, `int32 compSize` e aplica:
     - `1` = **Uncompressed**
     - `2` = **Zstd sem dicionário**
     - `3` = **Zstd com dicionário `2bc2fa87`** ([`ZstdDictionary.cs#L90`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/ZstdDictionary.cs#L90))
     - `4` = **Raw LZ4 block** (NÃO é LZ4 frame!)
     - `5` = **Zstd com dicionário `255df362`** (adicionado em 2025! [`ZstdDictionary.cs#L98`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/ZstdDictionary.cs#L98))
3. **Bytecode interno (`ShaderFiles[]`):**
   - **DXBC (`VfxShaderFileDXBC.cs`):** `int32 Size` + `byte[Size]` (DXBC cru) + `Guid HashMD5` (`16 B`). **Bloqueio crítico:** `VRF` **não** decompila nem recompila DXBC!
   - **Vulkan SPIR-V (`VfxShaderFileVulkan.cs#L294-L312` e `#L128-L148`):** `int32 Size` → `int32 Version` (`2..6`) → `int32 BytecodeSize` → `byte[BytecodeSize]` (SPIR-V) → `int32 attribMapSize` + `byte[attribMapSize]` (`AttribMap`) → **bloco de metadata opaco** (`72 B/entry` em v4+ desktop; `ReadMetadata` está desabilitado com `&& false` no VRF nas linhas 100 e 140 porque v3 desktop tem layouts ambíguos e v5 é desconhecido!) → `Guid HashMD5` (`16 B`).

#### (c) Comparativo Crítico: Via 5.2A (Offline `.vcs`) vs Via 5.2B (Runtime `VK_LAYER` SPIR-V Rewriting)

| Critério | **Via 5.2A — Cirurgia Offline `.vcs`** | **Via 5.2B — Runtime SPIR-V Rewriting (`VK_LAYER_DEADLOCK_OPI`)** |
| :--- | :--- | :--- |
| **APIs cobertas** | DX11 (DXBC) e Vulkan (SPIR-V) — mas DXBC não tem toolkit aberto tão limpo quanto SPIR-V | **Somente Vulkan** (`-vulkan` nativo do Deadlock — já preferencial em `05-render-and-engine-hooks.md`!) |
| **Acoplamento ao formato proprietário Valve** | **Extremo:** precisa acompanhar `vcsVersion` (58..72+), `ZstdDictionary` (`2bc2fa87`/`255df362`), metadata v3/v5 opaca em `VfxShaderFileVulkan`, `offsetToEndOfFile`, `ProgramHashes` e `HashMD5` | **ZERO!** Intercepta SPIR-V **puro e padronizado Khronos** diretamente em `vkCreateShaderModule(device, pCreateInfo, ...)` |
| **Tooling open-source pronto** | Inexistente para write-back `.vcs` ou edição DXBC segura | **`KhronosGroup/SPIRV-Tools`** (`Apache-2.0`, ativo em dez/2026): parser, validator (`spirv-val`) e otimizador (`spirv-opt`) oficiais! |
| **Sobrevivência a patches semanais** | **Baixa:** qualquer update de shader invalida `.vcs` ou troca dicionário Zstd / `VariableDescriptionVersionHash` | **Alta:** regras estruturais baseadas em reflexão SPIR-V (`OpDecorate`, `OpImageSample*`, `OpEntryPoint`, nº de taps) + cache por `XXH3-64` |
| **Risco de *shader compile stutter* (PSO)** | Baixo após load (mas exige revalidar `steam` fossilize cache) | **Médio no 1º run** — mitigado por **cache em disco `spirv_cache/<build>/<xxh3>.spv`** + pré-aquecimento (`Pipeline Cache` do driver) |
| **Granularidade dinâmica (Governor 5C)** | **Não** (estático no disco; só muda reiniciando o jogo) | **Parcial:** pode emitir variantes *lite* na criação de módulos para perfis estáticos por sessão (`L0` vs `Perfil A UltraLow`) |
| **Risco de invalidar `pPipelineCache` / Steam Fossilize** | Alto se `HashMD5` não bater com cache pré-compilado | Baixo–Médio (Fossilize/driver usa o bytecode efetivamente passado a `vkCreateShaderModule`; **atenção:** `VK_EXT_shader_object` ou `shaderModuleIdentifier` exigem passthrough se usados!) |
| **Veredito Técnico** | **Apenas "Combo Aliasing" experimental (`EXP-T5-02`)** | **ROTA PRIMÁRIA RECOMENDADA para o Pilar 5.2 (`EXP-T5-03`)** |

**Conclusão chave:** No **Perfil A** (onde o *uber-shader* `pbr` e passes como `denoise_blur`/`xegtao`/`bloom_downsample` dominam *fill-rate* e banda), a **Via 5.2B** permite remover/enxugar amostragem redundante (ex.: colapsar loop de *detail normal*, forçar *early-out* em passes secundários ou reduzir taps de blur/AO em shaders **aprovados em whitelist**) mantendo `spirv-val` verde com **0** riscos de corrupção do container `.vcs`! *(Limitação honesta: **não** ajuda quem é estritamente DX11-only em iGPU antiga sem suporte a `VulkanRequireSubgroupWaveOpSupport` + `VulkanRequireDescriptorIndexing` — nesses casos, a única saída 5.2 seria Combo Aliasing DXBC em `5.2A` se `EXP-T5-02` funcionar.)*

---

### 4.3 Pilar 5.3 — Inline Detours Cirúrgicos em `.text` (`-insecure` / Lab Only)

#### (a) Anatomia Real de `ValveSoftware/csgo-osx-linux#4365` (Lição Arquitetural)
Verificado diretamente no corpo e comentários da issue [`#4365`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365) (aberta `2026-03-19`, corrigida pela Valve ~`2026-04-06`, fechada `2026-07-17`) `[CONFIRMADO EM FONTE]`:
- **Mecanismo da falha no CS2:** Abrir e fechar ESC/TAB rapidamente (`< 0,5 s`) chamava `SetVisible(true)` → inseria painéis `ParticleScenePanel` (`startActive="true"`) na fila **`CUtlRBTree`** de invalidação do `CUIEngine` → `SetVisible(false)` **não os removia**. No frame seguinte, `PanelInvalidation` dentro de `CUIEngine::RunFrame` tentava atualizar o painel oculto, falhava em completar a inicialização e **o re-inseria como "dirty" em loop infinito**, elevando o custo de `0,06 ms/s` para `108,34 ms/s` em ~2 min!
- **Offsets documentados no CS2 (APENAS referência histórica — NÃO reutilizar no Deadlock!):** `CUIEngine+0x4E8` (`count`), `+0x4EC` (`capacity`), `+0x4F0` (`data`, nós `CUtlRBTree` de `24 B`: `left`, `right`, `parent`, `color/flags`, `panelHandle` 64-bit). No Deadlock, os offsets exatos são **`[HIPÓTESE A VALIDAR IN-GAME]`** e **jamais** podem ser hardcoded — usar pattern scan + validação estrutural (`deadlock-gsi-dev`).
- **Lição crítica de *hook hygiene*:** Zerar `count = 0` diretamente fora da UI thread ou durante iteração da árvore causaria *use-after-free* / corrupção de `CUtlRBTree`. Um detour correto **precisa** operar dentro de `CUIEngine::RunFrame` / `SetVisible` (na UI thread!) e remover **apenas** nós cujos painéis estejam `!IsVisible()` e presos em *dirty loop* acima de `N` frames consecutivos (ex.: `N >= 120`).
- **Aviso explícito do próprio autor na `#4365`:** *"You won't be able to play with him - VAC will block you right away"* — reforçando o bloqueio **absoluto** em `-insecure`!

#### (b) Comparativo Técnico: `MinHook` vs `SafetyHook`

| Critério | **`MinHook` (`v1.3.4`, `e1a9a8dc`)** | **`SafetyHook` (`be6ba4be`, `2026-12-27`)** |
| :--- | :--- | :--- |
| **Linguagem / Padrão** | C puro (compila em C/C++17/C++20, MSVC & MinGW) | **C++23** (requer MSVC 2022+ / Clang moderno; **incompatível com projetos C++20 sem upgrade!**) |
| **Licença** | `BSD-2-Clause` (`LICENSE.txt` `[CONFIRMADO EM FONTE]`) | **`BSL-1.0`** (`Boost`, muito permissiva `[CONFIRMADO EM FONTE]`) |
| **Disassembler / Realocação** | HDE interno (minimalista; **não** cobre instruções AVX-512/exóticas mais novas) | **`Zydis`** (`zyantific/zydis`): suporte completo a x86/x64 moderno, alargamento automático de *short branches* → *near*, fixup de RIP-relative (`lea`, `jmp`, `call`) e branches internos ao trampolim `[CONFIRMADO EM FONTE]` |
| **Thread Freezing & IP Fixup** | Congela threads (`CreateToolhelp32Snapshot` + `SuspendThread` + `GetThreadContext`) com melhorias em v1.3.4 (`2025-03-28`), porém sem RAII | Congela todas as threads, **corrige `RIP` afetado tanto na criação quanto na remoção** (`~SafetyHookInline()` RAII) `[CONFIRMADO EM FONTE]` |
| **Tipos de Hook** | Inline detour clássico (`MH_CreateHook`) | `InlineHook`, **`MidHook`** (inspeção de registradores `Context` sem reescrever prólogo inteiro!), `VmtHook` `[CONFIRMADO EM FONTE]` |
| **Footprint / Complexidade** | Mínimo (~30 KB, zero deps externas) | Maior (depende de `Zydis` estático, compilação C++23) |
| **Recomendação `DeadlockOPI`** | Bom fallback se manter toolchain C++20 de `deadlock-gsi-dev` | **RECOMENDADO para o módulo Lab `-insecure` isolado** (`DeadlockOPI_Lab.dll`, compilado em C++23), principalmente pela segurança de realocação RIP-relative/Zydis em binários MSVC pesados do Source 2! |

#### (c) Alvos Verificados para Experimentos `-insecure` (Símbolos Reais de `GameTracking-Deadlock`)
Reaproveitando `dl::mem::ModuleTextRange`, `dl::mem::FindPattern`, `dl::mem::ResolveRipRelative` e guards SEH (`__try`/`__except`) do contexto local [`source2-internals.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/source2-internals.md#L9-L20):

| Módulo DLL | Símbolos Reais Confirmados (`GameTracking-Deadlock` `7710b45d`) | Objetivo do Experimento `-insecure` | Perfil Alvo | Status |
| :--- | :--- | :--- | :---: | :---: |
| **`panorama.dll`** | *(Padrão de `CUIEngine::RunScript` já confirmado em `hooks-and-panorama.md`; `CUIEngine::RunFrame`, `PanelInvalidation`, `SetVisible` a localizar via sig scan)* | Medir tempo por frame da fila `CUtlRBTree`; testar remoção segura de painéis ocultos presos em loop (`#4365`) ou *debounce* de *layout storm* em menus/shop | **B, C** | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **`particles.dll`** | `CParticleCollection::RenderBatchedCollections`, `CParticleCollection::RenderSelfInternal`, `CParticleCollection::GPUSimulateParticles`, `C_OP_RenderModels::PostSimulate`, `C_OP_IntraParticleForce::AddForces` ([`particles_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/particles_strings.txt)) | *Hard cap* CPU-side de orçamento por frame (ex.: `2.5 ms`): pular `RenderSelfInternal` **apenas** de coleções `AMBIENT`/`SECONDARY` após estourar orçamento; **100%** `CRITICAL` preservado | **B, C** | `[CONFIRMADO EM FONTE]` (símbolos) / `[HIPÓTESE A VALIDAR IN-GAME]` (layout/sig) |
| **`scenesystem.dll`** | `CSceneSystem::KickoffBatchList`, `CSceneSystem::Thread_RenderLayerDrawList`, `CSceneSystem::RenderAView`, `CAggregateSceneObjectDesc::DrawArray`, `CBaseSceneObjectDesc::DrawArrayMeshlets`, `CInstancedMeshSceneObjectDesc::DrawArrayMeshlets`, `CAnimatableSceneObjectDesc::DrawPrimitiveMeshlets` ([`scenesystem_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/scenesystem_strings.txt)) | Telemetria fina de custo *culling vs rendering jobs* (`jobs %s culling (%.3f ms), %s rendering (%.3f ms)`) e *throttle* experimental apenas de *passes* decorativos não-críticos (ex.: sombras secundárias / clutter instanced), nunca opacos/occluders/heróis | **B, C** | `[CONFIRMADO EM FONTE]` (símbolos) / `[HIPÓTESE A VALIDAR IN-GAME]` (layout/sig) |
| **`tier0.dll`** | `CVProfile`, `CVProfNode` (`AddBudgetGroupName`, `CalcBudgetGroupTimes_Recursive`, `BudgetGroupNameToBudgetGroupID`), `CThreadPool::StopThreads` ([`tier0_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/tier0_strings.txt)) | Identificação exata *in-process* de `Main`/`Render`/`Panorama`/`Audio`/worker threads (vs heurística externa de CPU time do Tier 1!) e captura de spikes internos VProf sem depender de UI | **B, C** | `[CONFIRMADO EM FONTE]` (símbolos) / `[HIPÓTESE A VALIDAR IN-GAME]` (ABI exata) |

*(Nota sobre `VirtualProtect`: só é necessário para escrever o trampolim no `.text` via `SafetyHook`/`MinHook` dentro de `-insecure` — e **nunca** em `vphysics2.dll`, `networksystem.dll` ou módulos anti-cheat. Antes de qualquer hook, `IsAddressInExpectedModule()` + checagem de assinatura de prólogo com `Zydis`.)*

---

### 4.4 Pilar 5.4 — Bare-Metal Session Strip (Windows) & Rota OS Mínimo (Linux/Proton/Gamescope)

#### (a) Windows Bare-Metal Session Strip (Reversível) vs Scripts "Debloat" Destrutivos
Comparativo técnico com base em falhas documentadas de scripts PowerShell/ISOs modificadas (`Tiny11 Core`, scripts de registro desabilitando `DisableAntiSpyware` / removendo `Microsoft.GamingServices` / quebrando Windows Update — `[CONFIRMADO EM FONTE]`: [Microsoft Q&A](https://learn.microsoft.com/en-us/answers/questions/4316197/windows-defender-windows-update-not-working), [Flamingo](https://www.flamingo.run/blog/how-to-debloat-windows-11), [WindowsForum](https://windowsforum.com/news/safe-windows-11-debloat-5-common-failure-modes-and-how-to-avoid-them.404205/)):

| Ação | Scripts "Debloat" Comunitários | **Bare-Metal Session Strip (`DeadlockOPI`)** | Segurança / Reversibilidade |
| :--- | :--- | :--- | :---: |
| **Defender / Windows Update / Store / Xbox Gaming** | Desativa ou remove pacotes permanentemente → quebra patches de segurança, `Edge WebView2`, Xbox/Steam deps e exige `DISM`/`SFC` ou reinstalação | **INTOCÁVEIS** (hard-blocklist: `WinDefend`, `WdNisSvc`, `wuauserv`, `mpssvc`, `CryptSvc`, `Steam Client Service`, `GamingServices`, áudio `Audiosrv`, rede `Dhcp`/`Dnscache`) | **100% Seguro** |
| **Serviços não-essenciais em partida** (ex.: `SysMain`, `WSearch`, `DiagTrack`, `Spooler`, `MapsBroker`) | `Set-Service -StartupType Disabled` permanente | **Pausa temporária em sessão** (`ControlService(STOP)` sem mudar `StartupType` no registro!) + **restauração automática** ao fechar `deadlock.exe` ou no boot seguinte via sentinela | **100% Reversível** |
| **Apps de fundo / Overlays (Discord HW Accel, navegadores, launchers, RGB)** | Não gerenciam dinamicamente ou usam `taskkill /F` cego | Aviso + suspensão graciosa (`NtSuspendProcess` opcional apenas para allowlist explícita de apps **não-sistema** escolhidos pelo usuário) ou fechamento limpo | **Alta** (evitar suspender processos com mutex de áudio/input/Steam!) |
| **Working-Set / Standby List (8 GB RAM + iGPU!)** | Cleaners residentes rodando a cada 5 min (causando **mais** *hard page faults* e stutters!) | **Disparo único pré-partida** (antes do boot do jogo): `EmptyWorkingSet` apenas em processos idle não-críticos e, **opcional/opt-in Admin**, `NtSetSystemInformation(SystemMemoryListInformation=80, MemoryPurgeStandbyList=4)` (`SeProfileSingleProcessPrivilege` — API NT não documentada, usada por ferramentas como ISLC/WiseMemoryOptimizer `[CONFIRMADO EM FONTE]`: [`WiseMemoryOptimizer_Native`](https://github.com/sarasen33pl-bit/WiseMemoryOptimizer_Native)). **Nunca purgar em loop durante teamfight!** | **Média** (ganho real em 8 GB RAM compartilhada com iGPU é `[HIPÓTESE A VALIDAR IN-GAME]`; purgar cache em máquina de 16–32 GB geralmente **piora** tempos de load!) |
| **DWM / Compositor / Fullscreen** | Tweaks obsoletos de `DisableDesktopComposition` (removido no Win8+) | Validar **Fullscreen Exclusivo** + **Optimizations for Windowed Games** (Win11 Flip Model) + desativar *Game Bar/DVR* em sessão (`AppCaptureEnabled`) — zero risco ao DWM | **100% Seguro** |

#### (b) Rota de Referência Extrema Multi-Plataforma: Linux + Proton/Native + Gamescope + RADV/Mesa
Verificação direta de fontes de 2025–2026 ([`Sqooky/Deadlock-Optimization-Resources`](https://github.com/Sqooky/Deadlock-Optimization-Resources/blob/29a3cc14ceec9846117e03195027e73551feb678/README.md), [ProtonDB `1422450`](https://www.protondb.com/app/1422450), [Phoronix CachyOS](https://www.phoronix.com/news/CachyOS-July-2025), [`GloriousEggroll/proton-ge-custom#379`](https://github.com/GloriousEggroll/proton-ge-custom/issues/379), [`CachyOS/proton-cachyos#212`](https://github.com/CachyOS/proton-cachyos/issues/212), [r/DeadlockTheGame `1wxcj84`](https://www.reddit.com/r/DeadlockTheGame/comments/1wxcj84/deadlock_barely_gets_60fps_on_low_and_rx6600/), [dsrtfbbg379/gamescope-deep-dive](https://github.com/dsrtfbbg379/gamescope-deep-dive)):

- **Status Nativo vs Proton (dez/2026):** Relatos em ProtonDB e Reddit de nov–dez/2026 indicam que o Deadlock é amplamente jogado **via Proton (Experimental / GE-Proton / Proton-CachyOS)** com `-vulkan` (a Valve otimiza o build Windows para Steam Deck/Proton; o cliente nativo Linux é historicamente menos estável ou inexistente como rota principal — `[CONFIRMADO EM FONTE]` pelos relatos em [r/linux_gaming `1xwverl`](https://www.reddit.com/r/linux_gaming/comments/1xwverl/deadlock_shows_how_it_can_work/) e [r/DeadlockTheGame `1xqwz1j`](https://www.reddit.com/r/DeadlockTheGame/comments/1xqwz1j/deadlock_on_linux/)).
- **Auditoria Real das Variáveis & Flags (Separando Fato de Mito!):**

| Flag / Variável | Efeito Real Verificado | Ressalvas / Armadilhas | Status |
| :--- | :--- | :--- | :---: |
| **`ENABLE_LAYER_MESA_ANTI_LAG=1`** | Ativa a layer Vulkan implícita `VK_AMD_anti_lag` do Mesa (latência reduzida AMD RADV) | Requer Mesa moderno (patches entraram em 2025 no CachyOS/Mesa); útil primariamente em **GPUs/APUs AMD**. Sem efeito em NVIDIA proprietário | `[CONFIRMADO EM FONTE]` (`Sqooky`, `Phoronix`, `ProtonDB`) |
| **`PROTON_FSR4_UPGRADE=1` / `PROTON_FSR4_RDNA3_UPGRADE=1`** | Substitui DLL do FSR 3.1 pelo FSR 4 (ou variante INT8 para RDNA3) via `protonfixes` em **GE-Proton / Proton-CachyOS** | **Muitas regressões documentadas!** Quebrou entre GE-Proton10-25→10-26 ([`#379`](https://github.com/GloriousEggroll/proton-ge-custom/issues/379)) e em builds 2026 de `proton-cachyos` ([`#212`](https://github.com/CachyOS/proton-cachyos/issues/212)); exige Mesa >= 25.2/25.3 e **Deadlock selecionado em FSR3 no `-vulkan`** (`PROTON_FSR4_INDICATOR=1` valida se ativou). **Atenção:** FSR4 é *mais pesado* em GPUs muito fracas (**Perfil A** iGPU antiga) — validar se não reduz FPS vs FSR3.1! | `[CONFIRMADO EM FONTE]` (existência/regressões) / `[HIPÓTESE A VALIDAR IN-GAME]` (ganho em Deadlock) |
| **`PROTON_ENABLE_WAYLAND=1`** | Roda Wine/Proton nativamente em Wayland sem XWayland | Reportado como mais fluido em AMD (`Sqooky`, `r/DeadlockTheGame`), mas NVIDIA historicamente perde margem em Wayland segundo `Sqooky` | `[CONFIRMADO EM FONTE]` |
| **`PROTON_USE_NTSYNC=1`** | Usa módulo de sincronização kernel `ntsync` (substituindo `fsync`/`esync`) para *frametimes* mais estáveis | Requer módulo kernel `ntsync` carregado (`/etc/modules-load.d/ntsync.conf`) | `[CONFIRMADO EM FONTE]` |
| **`RADV_PERFTEST=gpl`** | Habilitava *Graphics Pipeline Library* (GPL) no RADV para reduzir *shader stutter* | **OBSOLETO em Mesa moderno!** GPL é **padrão desde Mesa 23.1** (2023); não faz efeito adicional em distros 2025/2026 (`ValveSoftware/Proton#5465`) | `[CONFIRMADO EM FONTE]` |
| **`gamescope` (Embedded DRM/KMS vs Nested)** | Em modo **embedded** (TTY dedicado, sem KDE/GNOME), elimina o compositor de desktop (DRM/KMS direto), viabiliza `--immediate-flips` (menor latência) e `--rt` (scheduling tempo real com `CAP_SYS_NICE`), além de FSR/NIS de hardware | Em modo **nested** (dentro de Plasma/GNOME), adiciona **overhead** de compositor duplo! Nota: `--nested-refresh` / `-r` teve bugs reportados no backend Wayland ([`gamescope#1479`](https://github.com/ValveSoftware/gamescope/issues/1479)) e `--expose-wayland` tem histórico instável — preferir modo embedded com XWayland interno do gamescope ou Wayland puro *sem* gamescope | `[CONFIRMADO EM FONTE]` |
| **`gamemoderun` / `scx_lavd` / `LACT`** | Fixa governor CPU em `performance` (`cpupower`) e perfil GPU `COMPUTE` (`LACT`, citado em `1wxcj84` para RX 6600/9070XT) | Ganho maior em **Perfil B** (evita clock ramp stutter) | `[CONFIRMADO EM FONTE]` |

- **Por que Linux + WM mínimo / Gamescope Embedded é referência de laboratório para Perfis A & B:** Uma sessão `Arch`/`CachyOS` com kernel `ntsync` + `gamescope` embedded (ou `i3`/`MangoWC`, citados em `Sqooky`) reduz o *footprint* base de RAM do SO para **~300–700 MB** (liberando **1,5–2,5 GB extras** de RAM/VRAM compartilhada em laptops de 8 GB com iGPU **Perfil A**!) e oferece suporte nativo à mesma `VK_LAYER_DEADLOCK_OPI` (compilada como `.so` Linux e `.dll` Windows). *(Nota: a **comparação quantitativa exata** de 1% low no Deadlock em PC fraco Windows vs Linux permanece `[HIPÓTESE A VALIDAR IN-GAME]` — `EXP-T5-07`.)*

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

### 5.1 Impacto Potencial Estimado por Técnica × Perfil (a medir em Windows/Linux real!)

| Pilar / Técnica | Perfil A (iGPU / 2–4 GB VRAM) | Perfil B (CPU antiga / DDR3–4 / poucos cores) | Perfil C (6v6 1% low & drift 25–45 min) | Grau de Confiança |
| :--- | :--- | :--- | :--- | :---: |
| **5.1: Binary Writer `MVTX`/`MIDX` + `meshoptimizer` (cenário estático)** | **Alto** (menos vértices/vertex fetch em banda UMA + economia de VRAM de geometria) | **Alto** (menor custo de *raster/vertex/shadow submission* em props sem LOD1+) | **Médio** (alivia picos ao girar câmera para clusters densos no mid) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5.2A: Combo Aliasing `.vcs` offline** | **Alto** (corta features caras no `pbr` em DX11 e Vulkan) | Baixo | **Médio** (menor tempo GPU em superfícies sobrepostas) | `[HIPÓTESE A VALIDAR IN-GAME]` *(override `.vcs` incerto)* |
| **5.2B: Runtime SPIR-V Rewriting (`VK_LAYER`)** | **Muito Alto** (reduz ALU e *texture fetches* em `pbr`/`xegtao`/`denoise_blur` sem lutar contra `.vcs`) | Baixo | **Alto** (reduz pico GPU de transparências + PBR em teamfight 6v6) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5.3: Inline Detours `-insecure` (`panorama.dll` `#4365` / `particles.dll` / `scenesystem.dll`)** | Baixo–Médio (menos vértices submetidos) | **Muito Alto** (única forma de impor *hard cap* CPU-side semântico por frame em partículas/cena e corrigir loop Panorama!) | **Muito Alto** (corta spikes 6v6 na raiz CPU e confirma se `#4365` gera drift 25–45 min) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5.4A: Bare-Metal Session Strip (Windows reversível, 8 GB RAM)** | **Alto em 8 GB** (reduz paginação SSD/HDD e disputa UMA iGPU↔SO) | **Médio–Alto** (reduz *context switches* de serviços/browsers em 2c/4t–4c/8t) | **Médio** (menor contenção de memória em sessões 45 min) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5.4B: Linux + Proton + Gamescope Embedded + RADV/Mesa** | **Muito Alto em 8 GB/AMD** (SO ~400–700 MB vs Windows ~2–3,5 GB; Anti-Lag Mesa; cache Vulkan GPL nativo) | **Médio–Alto** (scheduler BORE/`ntsync` + zero bloat DWM) | **Médio–Alto** (testar se drift 25–45 min é menor fora do driver/heap Windows!) | `[HIPÓTESE A VALIDAR IN-GAME]` |

### 5.2 Matriz de Riscos Críticos & Mitigações Obrigatórias

| Risco | Severidade | Probabilidade | Pilar | Mitigação Obrigatória |
| :--- | :---: | :---: | :---: | :--- |
| **Banimento VAC / anti-cheat por uso acidental de *detours* `.text` em matchmaking** | **Catastrófica** | Certíssima (se usado online!) | **5.3** | Trava dupla *hardcoded* em `DeadlockOPI_Lab.dll`: abortar se `-insecure` ausente na linha de comando **OU** se `-trusted` presente **OU** se `IS_LOCAL_MATCH` / loopback não confirmado. UI em aba isolada vermelha *"Lab Only — Offline"*. |
| **Quebra de fair-play (buracos em parede, remoção de *smoke*/fog, alteração de depth/oclusão)** | **Catastrófica (Ética)** | Média (sem guardrails) | **5.1, 5.2, 5.3** | `5.1`: `meshopt_SimplifyLockBorder` + *exclude globs* + preservar `PHYS`/bounds + zero `SimplifySloppy` em estrutura do mapa. `5.2`: rejeitar qualquer SPIR-V que escreva `Depth`/`Stencil`, use `fog_plane`/`volumetric_fog` ou `F_CLOAK`/`F_ALPHA_TEST`. `5.3`: **jamais** hookar `vphysics2`/`networksystem`. |
| **Corrupção visual severa em `MSLT` / `SplitDepthStream` ao reescrever `MVTX`/`MIDX`** | Alta | Alta (se ignorado) | **5.1** | Feature gate no modo Balanceado: pular automaticamente meshes com bloco `MSLT` ou múltiplos streams de profundidade até `EXP-T5-01` validar re-encode completo de `MSLT` (janela deslizante 6-bit) e *depth stream*! |
| **Rejeição de `.vcs` alterado ou `HashMD5` divergente / override ignorado** | Alta | Alta | **5.2A** | Priorizar **Via 5.2B** (SPIR-V em `vkCreateShaderModule`); manter `5.2A` apenas como *spike* controlado em `EXP-T5-02` com backup SHA-256. |
| **Crash de driver / `VK_ERROR_DEVICE_LOST` por SPIR-V inválido** | Alta | Média | **5.2B** | Rodar **`spirv-val`** (`SPIRV-Tools`) em **100%** dos módulos reescritos antes de devolver ao `vkCreateShaderModule`; em qualquer erro ou `VK_ERROR_DEVICE_LOST`, fallback automático para bytecode original + marcação de hash em *denylist*! |
| **Instabilidade / crash pós-patch por mudança de prólogo ou offset em `.text`** | Alta | **Certíssima** (patches semanais) | **5.3** | Pattern scan dinâmico + validação de instrução com `Zydis` + assinatura de `dwBuildNumber`; em mismatch, *fail-safe* silencioso (zero hooks aplicados). |
| **Serviços Windows ficarem parados após crash / queda de energia** | Média | Média | **5.4A** | Nunca alterar `StartupType` no registro (apenas `STOP` em sessão — reboot restaura tudo automaticamente!), mais `snapshot.json` + tarefa de restauração no próximo boot do `DeadlockOPI.exe`. |
| **Hard page faults / *stutter* por purge repetido de *Standby List*** | Média | Alta (se abusivo) | **5.4A** | Permitir `MemoryPurgeStandbyList` **apenas 1 vez antes do boot do jogo** em máquinas `<= 8 GB RAM`, desabilitado por padrão em `>= 16 GB`. |
| **Regressão de performance com `PROTON_FSR4_UPGRADE=1` em iGPU fraca** | Média | Alta | **5.4B** | Em **Perfil A**, preferir FSR2/FSR3.1 nativo (ou NIS/CAS); testar FSR4 apenas em GPUs com aceleração FP8/INT8 compatível (RDNA3/4), validando `PROTON_FSR4_INDICATOR=1`. |

---

## 6. Especificação de Implementação

### 6.1 Arquitetura Modular Isolada (Tier 5 Extreme Lab)

```mermaid
flowchart TD
    UI["DeadlockOPI.exe (Supervisor)"] --> GATE["SafetyGate (Modo Normal vs Extreme Lab vs -insecure)"]

    subgraph P51["Pilar 5.1 — Mesh Pipeline Offline"]
        VRFREAD["MeshReader (VRF / C# .NET 10: MDAT + MVTX + MIDX + MSLT)"]
        FILTER["StaticMeshFilter (Fail-Closed: sem skin, morph, hitbox, heroes)"]
        MOPT["meshopt_worker (C++20 + zeux/meshoptimizer v1.3: simplify + cache + encode v1 L3)"]
        REPACK["S2ContainerWriter (MDAT KV3 + MVTX/MIDX/MSLT + PHYS verbatim)"]
    end

    subgraph P52["Pilar 5.2 — Shader Surgery"]
        V52A["Via 5.2A Spike: VcsComboAliaser (.vcs offset aliasing)"]
        V52B["Via 5.2B: VK_LAYER_DEADLOCK_OPI SpirvRewriter (vkCreateShaderModule)"]
        SOPT["SPIRV-Tools (spirv-opt pass + spirv-val gate)"]
        SCACHE["DiskCache (spirv_cache/build/xxh3_64.spv)"]
    end

    subgraph P53["Pilar 5.3 — Inline Detours (-insecure ONLY)"]
        LOCK["InsecureGuard (exige -insecure, recusa -trusted)"]
        SH["SafetyHook C++23 + Zydis (InlineHook / MidHook)"]
        HPANO["panorama.dll (diag/mitigacao CUtlRBTree)"]
        HPART["particles.dll (cap CPU AMBIENT/SECONDARY)"]
        HSCENE["scenesystem.dll (telemetria culling/draw)"]
        HTIER["tier0.dll (CVProfile + ID exato de threads)"]
    end

    subgraph P54["Pilar 5.4 — Bare-Metal OS Strip"]
        WINSTRIP["WinSessionStrip (Backup servicos + EmptyWorkingSet + Standby pre-boot)"]
        LINUX["LinuxRefProfile (Proton + Wayland/Gamescope embedded + Mesa Anti-Lag + NTSync)"]
    end

    GATE -->|"Opt-in Offline Asset Lab"| P51
    VRFREAD --> FILTER --> MOPT --> REPACK
    GATE -->|"Opt-in Vulkan Explicit Layer"| V52B
    V52B --> SCACHE
    V52B -->|"Cache miss"| SOPT --> SCACHE
    GATE -.->|"Spike isolado"| V52A
    GATE -->|"Opt-in VERMELHO + -insecure"| LOCK
    LOCK --> SH
    SH --> HPANO
    SH --> HPART
    SH --> HSCENE
    SH --> HTIER
    GATE --> WINSTRIP
    GATE --> LINUX
```

### 6.2 Contratos Binários, Estruturas & Schemas

#### (a) Contrato `MeshRewriteJob` (Ponte C# `VRF` ↔ C++ `meshopt_worker` — Pilar 5.1)
Como `VRF` já decodifica `MDAT` (KV3 v5), `Zstd`, `meshopt` e `Resource` em .NET 10, enquanto `zeux/meshoptimizer` é C++ nativo MIT com SIMD (`SSSE3`/`AVX`/`AVX512`), a arquitetura mais limpa e testável é invocar um worker C++20 (`meshopt_worker`, CLI/DLL C ABI) passando um buffer binário sem cópia:

```cpp
// ABI v1 para o worker C++20 de decimação estática (usando zeux/meshoptimizer v1.3 / 1030)
struct MeshRewriteConfigV1 {
    uint32_t magic;                  // 'OPIM' (0x4F50494D)
    uint32_t version;                // 1
    uint32_t vertexCount;
    uint32_t vertexStride;           // Obrigatoriamente múltiplo de 4 e <= 256 (exigência vertexcodec)
    uint32_t positionOffset;         // Offset float3 POSITION no stride
    uint32_t indexCount;             // Múltiplo de 3
    uint32_t indexSize;              // 2 (uint16) ou 4 (uint32)
    uint32_t hasSplitDepthStream;    // 1 = inclui stream extra a remapear junto
    uint32_t hasMeshlets;            // 1 = regenerar MSLT (max_vertices=64, max_triangles=64)
    uint32_t maxVerticesPerMeshlet;  // 64 (alinhado a gameinfo.gi TrianglesPerMeshlet)
    uint32_t maxTrianglesPerMeshlet; // 64
    uint32_t targetIndexCount;       // ex.: 0.50f * indexCount
    float    maxAbsoluteError;       // unidades Source 2 (convertido via meshopt_simplifyScale)
    uint32_t simplifyOptions;        // meshopt_SimplifyLockBorder (1<<0) [+ opcional Sparse]
    uint32_t encodeVertexVersion;    // 1 (OBRIGATÓRIO para Deadlock!)
    uint32_t encodeVertexLevel;      // 3 (OBRIGATÓRIO — gameinfo.gi EncodeVertexBufferLevel 3!)
    uint32_t encodeIndexVersion;     // 1 (OBRIGATÓRIO — header 0xe1!)
    uint32_t attributeCount;         // 0..32 (floats extras: normal + UV0 + lightmap UV1)
};
```

#### (b) Re-encoder `MSLT` (Janela Deslizante 6-bit — Conforme `MeshletBuffer.cs`)
Caso `hasMeshlets == 1` (modo Agressivo, após `EXP-T5-01`), o worker reconstrói o bloco `MSLT` após `meshopt_buildMeshlets`:
- Para cada meshlet `(vertices[0..V-1], triangles[0..T-1])`:
  - Emite `V` palavras `uint32`: `entry[i] = ((uint32_t)vertices[i] << 18) | triBits[i]`.
  - Mantém `int maxIntroduced = -1`. Para cada triângulo `t = 0..T-1`, codifica 3 índices locais `k = 0..2` em 6 bits cada (`k*6`):
    - Se `idx` é inédito (`idx == maxIntroduced + 1`): `ref = (idx & 0x3F)`, `maxIntroduced++`.
    - Se `idx` já foi introduzido **dentro da janela `[maxIntroduced - 63 .. maxIntroduced]`**: `ref = (idx & 0x3F)`.
    - Se `idx` caiu fora da janela de 64 entradas, o meshlet é inválido e deve ser dividido (por construção `max_vertices = 64` evita isso!).
- **Verificação obrigatória:** decodificar cada meshlet emitido usando o próprio algoritmo de `MeshletBuffer.DecodeMeshlet()` e exigir igualdade exata de índices!

#### (c) Política JSON de Reescrita SPIR-V em Runtime (`spirv_rewrite_policy.json` — Via 5.2B)
```json
{
  "schema_version": 1,
  "deadlock_build_id": "26147187",
  "mode": "conservative_verified_only",
  "cache_dir": "%LOCALAPPDATA%\\DeadlockOPI\\spirv_cache",
  "require_spirv_val": true,
  "skip_if_shader_object_ext": true,
  "ethical_veto_patterns": [
    "writes_frag_depth",
    "fog_or_smoke_volume",
    "hero_cloak_or_outline",
    "ui_panorama_present"
  ],
  "rules": [
    {
      "id": "pbr_disable_detail_layer_world",
      "stage": "Fragment",
      "min_image_samples": 6,
      "action": "run_spirv_opt_and_fold_detail_branch",
      "verified_hashes_xxh3": []
    },
    {
      "id": "blur_ao_reduce_taps",
      "stage": "Fragment_or_Compute",
      "target_families": ["denoise_blur", "xegtao", "bloom_downsample"],
      "action": "cap_loop_bound_half",
      "verified_hashes_xxh3": []
    }
  ]
}
```

#### (d) Contrato `Bare-Metal Session Strip` (`session_strip_policy.json` — Pilar 5.4A)
```json
{
  "schema_version": 1,
  "mode": "session_only_reversible",
  "stop_services_allowlist": ["SysMain", "WSearch", "DiagTrack", "MapsBroker", "Spooler"],
  "hard_protected_services": ["WinDefend", "WdNisSvc", "wuauserv", "mpssvc", "CryptSvc", "Audiosrv", "AudioEndpointBuilder", "Dhcp", "Dnscache", "GamingServices"],
  "empty_working_set_background_apps": true,
  "purge_standby_list_preboot_only": {
    "enabled": false,
    "require_ram_mb_at_most": 8192,
    "require_admin_consent": true
  },
  "restore_on_game_exit": true,
  "crash_recovery_sentinel": "%LOCALAPPDATA%\\DeadlockOPI\\strip_session_active.json"
}
```

#### (e) Perfil de Referência Linux (`launch-linux-extreme.sh` — Pilar 5.4B)
Exemplo documentado de referência para testes comparativos (Perfil A/B AMD RDNA/APU):
```bash
# Opção A — Wayland Nativo (recomendada quando em sessão leve MangoWC / i3 / Plasma)
ENABLE_LAYER_MESA_ANTI_LAG=1 \
PROTON_ENABLE_WAYLAND=1 \
PROTON_USE_NTSYNC=1 \
gamemoderun %command% -vulkan

# Opção B — Gamescope Embedded (TTY dedicado, Perfil A 8 GB RAM; validar -r sem bug Wayland)
gamescope -W 1920 -H 1080 -w 1280 -h 720 -F fsr -f --immediate-flips --rt -- \
  env ENABLE_LAYER_MESA_ANTI_LAG=1 PROTON_USE_NTSYNC=1 %command% -vulkan
```
*(Opcional RDNA3/4, **somente** se benchmark confirmar ganho > custo GPU: `PROTON_FSR4_RDNA3_UPGRADE=1` ou `PROTON_FSR4_UPGRADE=1` + `PROTON_FSR4_INDICATOR=1` em GE-Proton/Proton-CachyOS compatível.)*

#### (f) Contrato de Guarda `-insecure` (Pilar 5.3 — `DeadlockOPI_Lab.dll`)
1. Ao carregar (`LazyInit()` fora de `DllMain`, evitando *loader lock*): parsear `GetCommandLineW()`.
2. **Condição obrigatória de abort (fail-closed):** se **não** contiver token exato `-insecure` **OU** contiver `-trusted`, retornar `LAB_REFUSED_NOT_INSECURE`, não inicializar `SafetyHook`, não chamar `VirtualProtect` e gravar aviso no log.
3. Carregar assinaturas de `panorama.dll`, `particles.dll`, `scenesystem.dll` e `tier0.dll` via `dl::mem::FindPattern` + `Zydis` decode check (se instrução inicial não corresponder ao esperado → ignorar apenas aquele hook!).
4. Ao receber sinal de *unload* ou `Ctrl+Shift+F11`: resetar objetos `SafetyHookInline` / `SafetyHookMid` (RAII: congela threads, restaura bytes originais, ajusta `RIP` e libera trampolins).

### 6.3 Plano de PoC & Testes Offline em Linux (Sem `deadlock.exe`)
Como este ambiente dispõe de **Linux x64**, `.NET 8/10`, `gcc`/`g++`, `cmake`, `Rust/Cargo` e `Python 3.12`:
1. **PoC 5.1 — Roundtrip `meshoptimizer` ↔ `VRF` bit-exact:**
   - Compilar `zeux/meshoptimizer` (`67a14bf4`) em Linux; gerar uma malha estática sintética (e decodificar `lod_test.vmdl_c` das fixtures `VRF/Tests/Files/`), rodar `meshopt_simplify(LockBorder)` → `optimizeVertexCache` → `optimizeVertexFetch` → `encodeVertexBufferLevel(level=3, version=1)` → `encodeIndexBuffer(version=1)`.
   - Alimentar os bytes gerados diretamente em `MeshOptimizerVertexDecoder.DecodeVertexBuffer` e `MeshOptimizerIndexDecoder.DecodeIndexBuffer` do `VRF` (`.NET 10`) e exigir **diff = 0 byte-a-byte**!
   - Adicionar teste unitário do encoder/decoder `MSLT` (janela deslizante de 64 entradas, incluindo meshlet com > 64 vértices!) validando contra `MeshletBuffer.DecodeMeshlet`.
   - Testar `StaticMeshFilter` garantindo rejeição de qualquer modelo com `BLENDINDICES`/`BLENDWEIGHT`, `MRPH`, `ANIM`, `models/heroes/**` ou `m_bCompressedZ3 == 1`.
2. **PoC 5.2B — Layer Vulkan + `SPIRV-Tools` sob Lavapipe:**
   - Construir `opi_vk_layer.so` com `vkCreateShaderModule` interceptado, compilando/re-otimizando shaders SPIR-V sintéticos (gerados com `glslang`/`spirv-as`) usando `SPIRV-Tools` (`spirv-opt` + `spirv-val`) e cache `XXH3-64`.
   - Executar app Vulkan headless sob **Mesa Lavapipe + `VK_LAYER_KHRONOS_validation`**: exigir **0 VUID errors**, hit 100% no cache na 2ª execução e fallback limpo quando um pass propositalmente inválido é rejeitado pelo `spirv-val`.
   - *(Opcional 5.2A)*: testar leitura de header `.vcs` e parser `VfxStaticComboVcsEntry` contra fixtures `.vcs` (se presentes em `VRF/Tests/Files/`).
3. **PoC 5.3 — Testes Lógicos & Safety Gates (sem `deadlock.exe`):**
   - Testar `InsecureGuard` com linhas de comando mockadas (`-vulkan`, `-vulkan -insecure`, `-insecure -trusted`, `my-insecure-flag`) garantindo aceitação **apenas** do token exato `-insecure` sem `-trusted`.
   - Testar o *budget governor* de partículas com séries sintéticas de `(tier, cpu_cost_us)` verificando que `CRITICAL` **nunca** é descartado mesmo sob 10× sobrecarga.
4. **PoC 5.4 — Testes de Máquina de Estados do `WinSessionStrip`:**
   - Mockar `ServiceManager` em testes unitários validando que `hard_protected_services` nunca podem ser paradas mesmo se inseridas manualmente no JSON, que `StartupType` nunca é alterado e que o `crash_recovery_sentinel` restaura serviços após simulação de falha.

### 6.4 Validação Windows (`-insecure` / Sandbox / Replay)
- Executar **exclusivamente** em Sandbox, Bot Match ou Replay salvo com `-insecure` para `5.3`, e usar **PresentMon / CapFrameX** (protocolo ABBA, 5 pares) + **ETW/PerfView** (`FrameAccumulateTime`) comparando sempre contra o baseline Tier 4 (`04-smart-vpk-pipeline.md` + `05-render-and-engine-hooks.md`).
- Para **5.4B (Linux)**, coletar **MangoHud CSV** (`FPS`, `1% low`, `0.1% low`, `frametime`, `VRAM`, `RAM`) + `perf record` / `apitrace` (conforme `Sqooky`).

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

> Todos os experimentos abaixo são **`[HIPÓTESE A VALIDAR IN-GAME]`** e determinam quais ideias do Extreme Lab amadurecem para release opcional ou são descartadas.

| ID | Experimento | Perfil | Procedimento Curto | Critério Go / No-Go |
| :---: | :--- | :---: | :--- | :--- |
| **EXP-T5-01** | **Aceitação in-game de `.vmdl_c` reescrito (`MVTX`/`MIDX`/`MDAT` + `MSLT` + `SplitDepthStream`)** | A, B | Escolher 3 props estáticos de cenário do `pak01_dir.vpk` (1 sem `MSLT`, 1 com `MSLT`, 1 `aggregate`). Decimar 50% com `meshopt_simplify(LockBorder)` + `encode v1 level 3`, empacotar em `opi_addons/` e inspecionar no Hideout/mapa (silhueta, sombra, oclusão, `PHYS`). | Sem crash, sem flicker/z-fighting, colisão intacta, redução visível de vértices/tempo GPU em `stats`. Se `MSLT` falhar, travar 5.1 em meshes sem `MSLT`. |
| **EXP-T5-02** | **Override `.vcs` em `citadel/opi_addons/` & `VcsVersion` real + Combo Aliasing (Via 5.2A)** | A | Ler `VcsVersion` (68/70/72?) e compressão real (`Zstd dict` vs `LZ4`) de `pbr_vulkan_60_ps.vcs` e `pbr_pc_50_ps.vcs`. Testar se o Deadlock carrega `.vcs` modificado a partir de `opi_addons/` ou exige `shaders_vulkan_dir.vpk`; testar *combo aliasing* `F_DETAIL=1 → 0`. | Confirmar se override funciona sem erro de shader (magenta) nem bloqueio de matchmaking. Se não funcionar ou quebrar metadata opaca, **descartar Via 5.2A**. |
| **EXP-T5-03** | **Runtime SPIR-V Rewriting em `VK_LAYER_DEADLOCK_OPI` (Via 5.2B)** | A, C | Ativar `VK_LAYER_DEADLOCK_OPI` no Deadlock `-vulkan` em replay 6v6 fixo; (i) medir apenas `spirv-opt -O` lossless; (ii) testar regra de *early-out*/redução de taps em `denoise_blur`, `xegtao` e branch `F_DETAIL` do `pbr`; validar cache `XXH3-64` no 2º run. | `0` erros VUID/`spirv-val`, `0` artefatos/quebra de visibilidade, >= 10% redução de *GPU Busy* em **Perfil A** e zero stutter no 2º run. |
| **EXP-T5-04** | **Auditoria `-insecure` de `panorama.dll` (`#4365` / `PanelInvalidation`)** | B, C | Com `DeadlockOPI_Lab.dll` (`SafetyHook`, `-insecure`), localizar `CUIEngine::RunFrame`, `PanelInvalidation` e `SetVisible`. Reproduzir abertura/fechamento rápido (`< 0,5 s`) de ESC/Shop/TAB por 3 min e medir `ms/s` da fila `CUtlRBTree` + crescimento em sessão de 35 min. | Determinar conclusivamente se o bug `#4365` ou equivalente existe no Deadlock Dez/2026+. Se existir, validar patch seguro apenas na UI thread. |
| **EXP-T5-05** | **Hard Cap CPU-side em `particles.dll` & Telemetria `scenesystem.dll`/`tier0.dll` (`-insecure`)** | B, C | Hookar `CParticleCollection::RenderBatchedCollections` e `CSceneSystem::KickoffBatchList` + mapear threads via `tier0.dll` em replay 6v6. Comparar baseline vs cap `2.5 ms` descartando somente `AMBIENT`/`SECONDARY` acima do teto. | Melhora >= 15% no **1% low** em 6v6 nos Perfis B/C, **0** descarte de partículas `CRITICAL` e comparação clara vs ConVar `r_particle_max_detail_level`. |
| **EXP-T5-06** | **Bare-Metal Session Strip Windows em Máquina de 8 GB RAM / iGPU** | A, B | Testar em laptop Windows 11 com 8 GB RAM e iGPU (dual-channel vs single-channel): (A) normal com apps abertos; (B) apps fechados manualmente; (C) `WinSessionStrip` (serviços + `EmptyWorkingSet`); (D) `(C)` + `MemoryPurgeStandbyList` **pré-boot**. Medir `Available RAM`, *hard page faults/s*, `PresentMon` 1% low e restauração pós-jogo. | Verificar se `(D)` supera `(C)` sem causar stutters de recarregamento e confirmar 100% dos serviços restaurados após encerramento e após kill forçado. |
| **EXP-T5-07** | **Benchmark Dual-OS: Windows Bare-Metal vs Linux (Proton + Gamescope Embedded + Mesa Anti-Lag)** | A, B, C | No mesmo hardware físico (dual-boot, preferencialmente APU AMD 8–16 GB RAM), rodar o mesmo replay 6v6 (3 runs) em: (1) Windows 11 stock, (2) Windows `WinSessionStrip`, (3) Linux CachyOS/Arch + Proton + Wayland, (4) Linux + `gamescope` embedded `--immediate-flips --rt`, testando também `PROTON_FSR4_RDNA3_UPGRADE=1` vs FSR3.1 nativo. | Quantificar em ms/FPS/MB o *OS tax* real do Windows vs Linux, latência `ENABLE_LAYER_MESA_ANTI_LAG=1`, impacto de FSR4 vs FSR3.1 e comportamento do drift pós-35 min. |

---

### Referências Técnicas Principais
- **`ValveResourceFormat/ValveResourceFormat` (`afc26b9e`):** [`MeshOptimizerVertexDecoder.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Compression/MeshOptimizerVertexDecoder.cs) | [`MeshOptimizerIndexDecoder.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Compression/MeshOptimizerIndexDecoder.cs) | [`VBIB.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Blocks/VBIB.cs) | [`MeshletBuffer.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Blocks/MeshletBuffer.cs) | [`WorldNode.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/WorldNode.cs) | [`VfxProgramData.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/VfxProgramData.cs) | [`VfxStaticComboVcsEntry.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/VfxStaticComboVcsEntry.cs) | [`VfxStaticComboData.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/VfxStaticComboData.cs) | [`VfxShaderFileDXBC.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/Blocks/ShaderFile/VfxShaderFileDXBC.cs) | [`VfxShaderFileVulkan.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/Blocks/ShaderFile/VfxShaderFileVulkan.cs) | [`ZstdDictionary.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/CompiledShader/ZstdDictionary.cs)
- **`zeux/meshoptimizer` (`67a14bf4`, v1.3 / `1030`):** [`src/meshoptimizer.h`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/meshoptimizer.h) | [`src/vertexcodec.cpp`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/vertexcodec.cpp) | [`src/indexcodec.cpp`](https://github.com/zeux/meshoptimizer/blob/67a14bf4845963b35b67f857234ab3baf62260d9/src/indexcodec.cpp)
- **`SteamTracking/GameTracking-Deadlock` (`7710b45d`):** [`gameinfo.gi`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi) | [`shaders_vulkan_dir.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/shaders_vulkan_dir.txt) | [`shaders_pc_dir.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/shaders_pc_dir.txt) | [`core/shaders_vulkan_dir.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/core/shaders_vulkan_dir.txt) | [`pbr.slang`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/shaders_vulkan_dir/shaders/vfx/pbr.slang) | [`particles_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/particles_strings.txt) | [`scenesystem_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/scenesystem_strings.txt) | [`tier0_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/tier0_strings.txt) | [`materialsystem2_strings.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/materialsystem2_strings.txt)
- **Hooking, SPIR-V & Issue `#4365`:** [`ValveSoftware/csgo-osx-linux#4365`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4365) | [`cursey/safetyhook`](https://github.com/cursey/safetyhook) | [`TsudaKageyu/minhook`](https://github.com/TsudaKageyu/minhook) | [`KhronosGroup/SPIRV-Tools`](https://github.com/KhronosGroup/SPIRV-Tools)
- **Windows Session & Linux/Proton/Gamescope:** [`Sqooky/Deadlock-Optimization-Resources`](https://github.com/Sqooky/Deadlock-Optimization-Resources) | [`ProtonDB 1422450`](https://www.protondb.com/app/1422450) | [`Phoronix CachyOS July 2025`](https://www.phoronix.com/news/CachyOS-July-2025) | [`proton-ge-custom#379`](https://github.com/GloriousEggroll/proton-ge-custom/issues/379) | [`proton-cachyos#212`](https://github.com/CachyOS/proton-cachyos/issues/212) | [`ValveSoftware/Proton#5465`](https://github.com/ValveSoftware/Proton/issues/5465) | [`ValveSoftware/gamescope`](https://github.com/ValveSoftware/gamescope) ([`#1479`](https://github.com/ValveSoftware/gamescope/issues/1479)) | [`gamescope-deep-dive`](https://github.com/dsrtfbbg379/gamescope-deep-dive) | [`WiseMemoryOptimizer_Native`](https://github.com/sarasen33pl-bit/WiseMemoryOptimizer_Native) | [Microsoft Q&A (debloat)](https://learn.microsoft.com/en-us/answers/questions/4316197/windows-defender-windows-update-not-working) | [Flamingo (Tiny11 Core)](https://www.flamingo.run/blog/how-to-debloat-windows-11) | [WindowsForum (debloat failures)](https://windowsforum.com/news/safe-windows-11-debloat-5-common-failure-modes-and-how-to-avoid-them.404205/)
