# 05 — Hooks Agressivos de Renderização & Motor Source 2 (`DeadlockOPI.exe`)

> **Documento de Pesquisa e Especificação Técnica — Agent-5 (Aggressive Render & Engine Hook Researcher)**
> **Escopo:** Abordagens **5A** (Proxy Gráfico DX11 + Vulkan Explicit Layer), **5B** (Hooks Nativos de Motor Source 2), **5C** (*Dynamic Teamfight Governor*) e **Arquitetura de VAC-Readiness, Isolamento & Kill-Switch**.
> **Snapshot de referência do Deadlock:** `SteamTracking/GameTracking-Deadlock`, commit [`7710b45d`](https://github.com/SteamTracking/GameTracking-Deadlock/commit/7710b45d095368535a94595755d14ae212893aba) (`2026-12-25`, patch notes SteamDB `27678042`).
> **Contexto local consultado:** [SKILL.md](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md), [source2-internals.md](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/source2-internals.md) e [hooks-and-panorama.md](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/hooks-and-panorama.md).
> **Convenção de Evidências:** Toda API, interface, ConVar, flag, mecanismo anti-cheat ou afirmação comportamental é marcada como **`[CONFIRMADO EM FONTE]`** (com URL/arquivo exato) ou **`[HIPÓTESE A VALIDAR IN-GAME]`**. Nenhum RVA, slot de vtable ou ConVar foi inventado.

---

## 1. Resumo Executivo & Hipótese Central

### 1.1 Diagnóstico e Hipótese Central

Configurações estáticas (`video.txt`, `autoexec.cfg`, `gameinfo.gi`) tratam uma partida de **Deadlock** como se a carga de renderização e simulação fosse constante. Na prática, o custo por frame oscila drasticamente entre três regimes: *lane phase* (baixa densidade de habilidades e partículas), *teamfights 6v6* (explosão simultânea de partículas, luzes dinâmicas, transparências com *overdraw* e *UI world panels*) e degradação tardia de sessão (25–45 min, com relatos recorrentes de *stuttering* progressivo e suspeita de vazamento/fragmentação de RAM ou VRAM).

**Hipótese Central:** É possível recuperar frametime e estabilidade de **1% low** sem violar fair-play e sem depender de hashes frágeis ou *frame generation* (que adiciona latência de entrada) combinando três camadas desacopladas e reversíveis:

1. **Camada 5A — Proxy Gráfico Isolado (`dxgi.dll` side-by-side para DX11 e `VK_LAYER_DEADLOCK_OPI` explícita para Vulkan):** intercepta criação de *samplers* (`MipLODBias` seletivo apenas em recursos 3D do mundo), faz *auto-profiling* de custo GPU por *pixel shader* (DXBC/SPIR-V via *timestamp queries* em *ring buffer* assíncrono) para bypass seguro de pós-FX secundários e gerencia DRS/upscaling focado em latência mínima.
2. **Camada 5B — Hooks Nativos de Motor Source 2 (CPU-side):** atua **antes** da submissão de *draw calls* para a GPU através de interfaces reais exportadas via `CreateInterface` (`VEngineCvar007`, `SceneSystem_002`, `ParticleSystemMgr003`, `VMaterialSystem2_001`, `WorldRendererMgr001`), reduzindo trabalho de CPU em partículas, *shadow cascades*, *clutter*, orçamento de *texture streaming* e UI Panorama.
3. **Camada 5C — *Dynamic Teamfight Governor* (Inédito):** controlador em malha fechada (FSM com histerese + PID amortecido) que transita dinamicamente entre níveis `L0` (qualidade limpa) → `L3` (proteção máxima em *teamfight 6v6*), guiado por telemetria de renderização e — opcionalmente — pelo contexto semântico da partida obtido via padrão SEH + `SchemaSystem` + `CGameEntitySystem` + `DamageEvents` herdado da arquitetura `deadlock-gsi-dev`.

### 1.2 Síntese de Viabilidade por Camada

| Camada | Vetor de Ganho Principal | Viabilidade Técnica | Risco VAC / Trusted Mode | Recomendação Arquitetural |
| :--- | :--- | :--- | :--- | :--- |
| **5A — Vulkan Explicit Layer (`VK_LAYER_DEADLOCK_OPI`)** | GPU-side (`MipLODBias`, bypass pós-FX, *profiling*, VRAM) | **Alta** (loader oficial Khronos, zero DLL no diretório do jogo) | **Baixo–Médio** (layer explícita sem patch de código do jogo) | **Padrão preferencial para Vulkan** (também desbloqueia `CVkFsr3Upscaler` e `CVkXessUpscaler` nativos!) |
| **5A — DX11 Proxy (`dxgi.dll` / `d3d11.dll`)** | GPU-side + *auto-profiler* + DRS/CAS/NIS | **Alta** (padrão usado por OptiScaler/ReShade/DXVK) | **Médio** (DLL não assinada carregada no processo; pode ser bloqueada por `-trusted`) | **Modo Experimental** até confirmação de enforcement VAC/`-trusted` |
| **5B — Engine Hooks (`CreateInterface` / `VEngineCvar007`)** | **CPU-side** (antes dos *draw calls*: partículas, luzes, *shadows*, Panorama) | **Média–Alta** (interfaces e ConVars confirmados; `FCVAR_DEVELOPMENTONLY`/`DEFENSIVE` e `StripDevelopmentFlags()` exigem cautela) | **Alto** se alterar flags em memória (`ConVarData`) ou hookar vtables de motor | **Apenas `Modo Experimental`**; em `Modo Seguro`, usar somente ConVars `release` |
| **5C — *Dynamic Teamfight Governor*** | Estabilidade de **1% low** em 6v6 + mitigação de drift 25–45 min | **Alta** (funciona em modo *render-only* e em modo *context-aware* opcional) | Depende do atuador (baixo com ConVars `release` / médio–alto com in-process telemetry) | **Núcleo diferenciador do `DeadlockOPI.exe`** |

### 1.3 Perfis de Hardware Avaliados

Todas as decisões desta especificação são avaliadas explicitamente contra três perfis:

- **Perfil A — iGPU / GPU com pouca VRAM (2–4 GB VRAM):** gargalo em largura de banda de memória, *fill-rate*, *texture pool thrashing* (`r_texture_pool_size` padrão `1600` MB + `MinStreamingPoolSizeMB 1024`) e *spill* VRAM → RAM sistêmica.
- **Perfil B — CPU antiga / poucos núcleos / cache pequeno / DDR3–DDR4:** gargalo em *draw call submission*, simulação CPU de partículas (`cl_particle_simulate`), *shadow caster culling*, *layout/paint* Panorama e *thread contention* na fila de comandos.
- **Perfil C — PC médio com quedas severas de 1% low / frametime em 6v6 e degradação após 25–45 min:** gargalo combinado de *spikes* transientes em *teamfights* (sobrecarga de partículas + *overdraw* + luzes dinâmicas + sombras) e degradação temporal (fragmentação de memória/VRAM, crescimento de *allocations* ou *thermal throttling*).

### 1.4 Linha Vermelha Ética & Competitiva (Fair-Play Obrigatório)

O `DeadlockOPI.exe` é estritamente um **otimizador de desempenho e latência**, nunca uma ferramenta de vantagem informacional ou perceptiva injusta. As proibições abaixo são **invioláveis** em todos os modos (inclusive *Modo Experimental*):

1. **Proibição absoluta de *wallhacks*, *chams*, ESP ou leitura tática para exibição:** nenhum dado lido via `CGameEntitySystem` / `PlayerDataGlobal_t` pode ser renderizado como posição de inimigos, cooldowns adversários, direção de visão ou alertas fora da visão natural do jogador. A telemetria opcional da Abordagem 5C consome **apenas escalares agregados internos** (ex.: contagem de heróis num raio, taxa de eventos de dano/s, flag booleana de *pause*/*gameState*) exclusivamente para modular orçamento gráfico.
2. **Proibição de remoção de *smokes*, neblina tática, *occluders*, *walls* ou telegráficos de habilidade:** o *auto-bypass* de shaders (5A) e o controle de partículas (5B) operam com **blacklist obrigatória** para: depth/stencil, passes de opacidade/oclusão, geometria de mapa/cobertura, efeitos de *ability telegraph* (cones, áreas de Ultimate, *indicators*), silhuetas/contornos (`r_citadel_npr_outlines`, `r_citadel_see_thru_walls_opacity` — ambos `cheat`, jamais tocados), barras de vida e modelos de heróis.
3. **Proibição de desativar visibilidade de entidades ou `fog_enable` em partidas:** ConVars como `fog_enable`, `fog_override`, `r_drawparticles` (total), `r_drawworld`, `sc_disable_culling_boxes`, `r_particle_max_draw_distance`, `r_citadel_cloak_fresnel_effect` e `sc_only_render_opaque` são terminantemente proibidas.
4. **Proibição de manipulação de *gameplay*, *input*, câmera ou rede:** sem alterações em `citadel_camera_*`, sem *auto-aim/trigger*, sem manipulação de pacotes em `networksystem.dll` (hooks de `DamageEvents` apenas leem de forma passiva para contagem de eventos/s no modo experimental).
5. **Isolamento de UI:** nenhum overlay deve ocultar ou destacar inimigos; apenas métricas de performance e nível do Governor (`L0`–`L3`) são permitidas se o usuário ativar diagnóstico.

---

## 2. O que já existe hoje (e por que não basta)

### 2.1 Soluções Existentes no Ecossistema Deadlock / PC

| Solução Atual | Como Opera | Limitações Estruturais frente aos Perfis A / B / C |
| :--- | :--- | :--- |
| **`video.txt` + Configs `gameinfo.gi` da comunidade** (ex.: [`Sqooky/Sqooky-configs-or-Optimizationlock`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock)) `[CONFIRMADO EM FONTE]` | Sobrescreve ConVars de inicialização (`gpu_mem_level`, `r_low_latency`, etc.) e parâmetros de `video.txt` (frequentemente travado como *read-only* — relatos em [r/DeadlockTheGame `1wzl8q1`](https://www.reddit.com/r/DeadlockTheGame/comments/1wzl8q1/custom_videotxt_resets_every_time_i_open_settings/)). | **Estático:** não adapta orçamento entre *lane* e *6v6*; quebra a cada patch quando Valve altera flags (`FCVAR_GAMEINFO_CANNOT_OVERRIDE` / `DefensiveConCommands 1`); usuários precisam escolher entre qualidade borrada a partida toda ou quedas de 1% low no mid/late game. |
| **Upscalers nativos do Deadlock** (`CDx11Fsr2Upscaler`, `CDxDlssUpscaler`, `CVkFsr2Upscaler`, `CVkFsr3Upscaler`, `CVkXessUpscaler`, `CVkDlssUpscaler`) `[CONFIRMADO EM FONTE]` | Integrados em `rendersystemdx11.dll` e `rendersystemvulkan.dll` ([DX11 strings](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/rendersystemdx11_strings.txt), [Vulkan strings](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/rendersystemvulkan_strings.txt)). | **Assimetria DX11 vs Vulkan:** no DX11 existem apenas FSR2 e DLSS (sem FSR3 e sem XeSS!); **não há DRS em malha fechada** ajustando resolução dinamicamente em 6v6; e não cortam custo CPU de partículas/sombras (ineficazes no Perfil B). |
| **ReShade (`dxgi.dll` / Vulkan layer)** ([reshade.me/compatibility](https://reshade.me/compatibility)) `[CONFIRMADO EM FONTE]` | Proxy gráfico para pós-processamento e injeção de shaders. | **Adiciona** custo GPU em vez de remover; não expõe *Dynamic Governor*, não reduz custo CPU Source 2, e `dxgi.dll` genérica de terceiros é frequentemente bloqueada por anti-cheats (ex.: relatórios EAC em jogos online). |
| **OptiScaler** ([`optiscaler/OptiScaler`](https://github.com/optiscaler/OptiScaler)) `[CONFIRMADO EM FONTE]` | Middleware GPL-3.0 que intercepta chamadas de upscalers (DLSS2+/FSR2+/XeSS) e redireciona para outro backend (FSR 3.1, FSR 4, XeSS, DLSS, RCAS/MAS). | **Sem suporte oficial validado a Deadlock DX11 sem penalidade:** em DX11, FSR3/XeSS exigem interop **D3D11on12**, com **penalidade de até ~10%** de performance documentada no próprio README! Além disso, exibe aviso explícito: *"Do not use this mod with online games. It may trigger anti-cheat software and cause bans!"* |
| **Apex Neural Rendering (`apex-compute/ANR`)** ([`apex-compute/ANR`](https://github.com/apex-compute/ANR), release [`FG-V.B20`](https://github.com/apex-compute/ANR/releases/tag/FG-V.B20), nov/2026) `[CONFIRMADO EM FONTE]` | Pacote beta fechado (`anr-fg-full`) empacotado sobre **OptiScaler** (GPL-3.0) para *Frame Generation* (`ANR FG`), além do gravador open-source `nr-record`. Promete `ANR SR` e `ANR RR` (*"Beta soon"*). | **Inadequado para Deadlock competitivo hoje** (análise detalhada na Seção 4.5): foco atual é **Frame Generation** (adiciona latência de input), exige jogo com **DLSS-G nativo** (Deadlock **não** tem DLSS-G), não possui código-fonte/licença aberta para o runtime neural, e falha em DX11→DX12 interop ([issue #105](https://github.com/apex-compute/ANR/issues/105)). |
| **DXVK no Windows** ([`doitsujin/dxvk`](https://github.com/doitsujin/dxvk/releases)) `[CONFIRMADO EM FONTE]` | Traduz chamadas D3D11 para Vulkan via `dxgi.dll` + `d3d11.dll`. | **Redundante frente ao `-vulkan` nativo do Source 2:** o Deadlock já possui `rendersystemvulkan.dll` nativo (com `CVkFsr3Upscaler`, `CVkXessUpscaler`, `CFossilizeStateCreator`). Traduzir DX11→Vulkan adiciona camada de *translation overhead*, risco de *shader compile stutter* e incompatibilidade potencial com `-trusted`. |

### 2.2 Evidência do Problema Crônico no Perfil C (25–45 min)

Relatos recentes da comunidade em **setembro–dezembro de 2026** confirmam degradação progressiva não explicada apenas por gráficos estáticos:

- Jogadores relatam quedas severas após **2–3 partidas ou 30–45 minutos**, resolvidas apenas reiniciando o cliente ([r/DeadlockTheGame `1xng40k`](https://www.reddit.com/r/DeadlockTheGame/comments/1xng40k/deadlock_is_turning_unplayable_for_the_wrong/), nov/2026; [`1wgvstf`](https://www.reddit.com/r/DeadlockTheGame/comments/1wgvstf/game_is_always_awfuly_lagging_after_30_mins_of/), set/2026) `[CONFIRMADO EM FONTE]`.
- Relatos de **dezembro de 2026** indicam que o problema pode ocorrer tanto em DX11 quanto em Vulkan, mesmo com *FPS cap*, sugerindo possível vazamento/fragmentação de memória ou pressão de *resource pool* além de simples compilação de shaders ([r/DeadlockTheGame `1yaov5s`](https://www.reddit.com/r/DeadlockTheGame/comments/1yaov5s/help_been_dealing_with_this_stutter_for_quite_a/)) `[CONFIRMADO EM FONTE]`.
- O próprio `game/citadel/gameinfo.gi` confirma parâmetros agressivos de pool que pressionam GPUs de 2–4 GB (`Perfil A`): `MinStreamingPoolSizeMB "1024"`, `VulkanStagingPMBSizeLimitMB "384"` e `r_texture_pool_size 1600` MB (`convars.txt`), enquanto `r_texture_eager_eviction` inicia em `false` `[CONFIRMADO EM FONTE]`.

### 2.3 Por que as Soluções Existentes Não Bastam

Nenhuma solução pública combina: **(a)** corte **dinâmico** em malha fechada (evitando degradar nitidez fora de combate), **(b)** atuação dupla **GPU-side (5A)** + **CPU-side (5B)** antes dos *draw calls*, **(c)** *auto-profiling* resistente a patches sem depender de hashes hardcoded, **(d)** *latência mínima* (zero *frame generation*) e **(e)** arquitetura **VAC-Ready** com *kill-switch* e rollback automático para Zero-Injection.

---

## 3. Alternativas Técnicas Exploradas

### 3.1 Conservadora / Zero-Injection

- **Mecanismo:** Nenhuma DLL carregada no processo `deadlock.exe` e nenhuma modificação de memória ou camada gráfica. Limita-se a:
  - Geração gerenciada de `video.txt` / opções de lançamento (`-vulkan`, `-dx11`, `+r_allow_low_gpu_memory_mode 1`, `+fps_max`, etc.) usando apenas ConVars marcadas com `release` no `DumpSource2/convars.txt` (ex.: `r_citadel_disable_particle_lights`, `r_citadel_drop_shadow_update_frequency`, `lb_barnlight_shadowmap_scale`, `r_vma_defrag_threshold_mb`, `engine_low_latency_sleep_after_client_tick`).
  - Telemetria externa *out-of-process* (ex.: PresentMon / ETW / `IDXGI`/PDH/NVML) para alertar sobre pressão de VRAM (Perfil A) ou degradação pós-30 min (Perfil C) e sugerir reinício entre partidas.
  - Ativação do backend nativo **Vulkan** (`-vulkan`) quando benéfico para acessar `CVkFsr3Upscaler` e `CVkXessUpscaler` `[CONFIRMADO EM FONTE]`.
- **Limitações:** Zero adaptação em tempo real durante *teamfights 6v6*; não consegue aplicar `MipLODBias` seletivo em *samplers* 3D sem tocar na UI; não consegue pular passes de pós-FX secundários; não controla ConVars `developmentonly`/`defensive` (como `cl_particle_sim_fallback_threshold_ms` ou `r_citadel_fog_quality`).
- **Papel no `DeadlockOPI.exe`:** É o **`Modo Seguro (Matchmaking)`** padrão e também o destino de *rollback* imediato do **Kill-Switch VAC**.

### 3.2 Balanceada

- **Mecanismo:** **Vulkan Explicit Layer (`VK_LAYER_DEADLOCK_OPI`)** carregada exclusivamente via variáveis de ambiente (`VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS`, **sem** modificar `game/bin/win64/` nem registro `HKLM`), combinada com o ***Dynamic Teamfight Governor* em modo *render-only*** (sem leitura de memória do `client.dll`).
- **Ações permitidas na camada balanceada:**
  - Injeção de `mipLodBias` seletivo em `vkCreateSampler` usando heurísticas de *sampler 3D* (protegendo UI/Panorama/fontes).
  - Telemetria GPU via `vkCmdWriteTimestamp` / `VK_EXT_memory_budget` (`VRAM pressure` no Perfil A e *memory drift* no Perfil C).
  - Bypass controlado (com *whitelist* ética e proteção contra *culling* tático) de passes de pós-FX secundários catalogados em *auto-profiling*.
  - *Dynamic shader/pass budget* + *sharpening* leve via **FidelityFX CAS** (MIT) ou **NIS** (MIT) se escala dinâmica for aplicada sobre o *swapchain*/render target.
- **Vantagens:** Nenhum arquivo dentro de `game/bin/win64/`; zero `CreateRemoteThread`; zero `VirtualProtect` em código do jogo; compatível com o *loader* oficial Khronos.
- **Limitações:** Depende do jogador aceitar `-vulkan` (cujo desempenho bruto vs DX11 varia por GPU/driver — ver Seção 4.2); sem hooks 5B, não corta custo CPU de simulação de partículas e *scene graph* no Perfil B.

### 3.3 Agressiva

- **Mecanismo:** **Proxy DX11 (`dxgi.dll` side-by-side em `game/bin/win64/`)** *ou* **`VK_LAYER_DEADLOCK_OPI`** somado à **Camada 5B (módulo `DeadlockOPI_Engine.dll` isolado)** acessando interfaces Source 2 via `CreateInterface`:
  - `tier0.dll` → `VEngineCvar007` (`ICvar`): ajuste dinâmico em runtime de ConVars seguras (ex.: `cl_particle_sim_fallback_threshold_ms`, `r_particle_max_detail_level`, `lb_dynamic_shadow_resolution_base`, `r_texture_stream_mip_bias`, `sc_clutter_density_*`, `panorama_disable_blur`, `panorama_disable_box_shadow`).
  - Avaliação de hooks controlados (apenas *Modo Experimental / Sandbox*) em `ParticleSystemMgr003`, `SceneSystem_002`, `VMaterialSystem2_001` e `PanoramaUIEngine001` para *budgeting* dinâmico CPU-side antes da geração de *draw calls*.
  - `Auto-Profiler` DX11 (`ID3D11Query` TIMESTAMP + DISJOINT) + hashing DXBC para bypass de pós-FX em GPUs onde DX11 supera Vulkan.
- **Trade-off crítico:** Máximo ganho potencial nos Perfis **B** (CPU-side) e **C** (6v6 *frame pacing*), porém **maior risco operacional e anti-cheat**:
  1. `dxgi.dll` no diretório do binário pode ser bloqueada em um futuro `-trusted`.
  2. Chamar `ICvar::StripDevelopmentFlags()` ou escrever em `ConVarData` altera flags em memória do `tier0.dll` — vetor típico de detecção se Valve ativar verificações de integridade *client-side*.
  3. Instabilidade após patches do Deadlock (como ocorre com `metamod-source` em atualizações Source 2, ex.: [issue #244](https://github.com/alliedmodders/metamod-source/issues/244) `[CONFIRMADO EM FONTE]`).

### 3.4 Inédita — O que ainda não existe

**`Dynamic Teamfight Governor` (Abordagem 5C):** até onde nossa pesquisa alcançou (GitHub, Reddit, OptiScaler, ANR, configs comunidade), **não existe nenhum otimizador para Deadlock** que feche uma malha de controle em tempo real combinando:

1. **Predição/Antecipação semântica da *teamfight*** (opcional, reusando padrão SEH + `SchemaSystem` + `CGameEntitySystem` + `DamageEvents` de `deadlock-gsi-dev`): em vez de reagir *depois* que o frametime já estourou de 8 ms para 28 ms (o que gera um *stutter* visível de entrada no combate!), o Governor detecta a **rampa pré-colisão** (aumento de densidade de heróis em raio curto + *channeling*/ultimates disparadas + salto na taxa de `CCitadelUserMessage_Damage`) e pré-escala para `L1`/`L2` **antes** do pico de partículas/overdraw.
2. **Envelope assimétrico + histerese anti-oscilação** (`attack` rápido ~100–250 ms, `release` lento ~2–4 s, *dwell time* mínimo por nível): elimina o *pumping* visual (resolução/nitidez pulando para cima e para baixo a cada habilidade).
3. **Sensor de degradação de sessão (Perfil C):** acompanha a deriva secular do *baseline* de frametime `p99` em regime de *lane* (ex.: minuto 5 vs minuto 35) e do crescimento monotônico de VRAM/RAM commit, disparando automaticamente *eviction*/ajuste progressivo de `r_texture_pool_size` e recomendação de *restart* limpo ao término da partida (nunca durante).
4. **Auto-Profiler Zero-Hardcode por GPU:** substitui tabelas estáticas de hashes DXBC/SPIR-V (que quebram a cada patch do Source 2) por calibração assistida de 15–30 s em Sandbox/Replay com classificação automática de custo × risco ético.

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1 Abordagem 5A-1 — Carregamento de `dxgi.dll` / `d3d11.dll` vs Vulkan Explicit Layer

#### DX11 Proxy (`dxgi.dll` / `d3d11.dll` em `game/bin/win64/`)

- **Localização confirmada do executável:** `SteamApps\common\Deadlock\game\bin\win64\deadlock.exe` ([Bridgeplay discussion #142](https://github.com/raymondchins/Bridgeplay/discussions/142), [Deadlock forums #95561](https://forums.playdeadlock.com/threads/bugs-in-player-model-rendering.95561/)) `[CONFIRMADO EM FONTE]`.
- **Referências em `rendersystemdx11.dll`:** o dump `rendersystemdx11_strings.txt` confirma presença das strings `dxgi.dll`, `d3d11.dll`, `CreateDXGIFactory`, `CreateDXGIFactory1`, `D3D11CreateDevice` e `LoadLibraryW` ([rendersystemdx11_strings.txt](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/rendersystemdx11_strings.txt)) `[CONFIRMADO EM FONTE]`.
- **Ordem de pesquisa Win32:** segundo a documentação oficial da Microsoft, para apps não empacotados com *Safe DLL Search Mode* ativo, a ordem é: (1) DLL Redirection → (2) API sets → (3) SxS manifest → (4) Loaded-module list → (5) **`KnownDLLs`** (`HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\KnownDLLs`) → (6) Package graph → **(7) pasta do executável (`game/bin/win64/`)** → (8) `System32`. Se o app chamar `LoadLibraryExW` com `LOAD_LIBRARY_SEARCH_SYSTEM32` ou `SetDefaultDllDirectories`, a pasta do executável é ignorada ([Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order)) `[CONFIRMADO EM FONTE]`.
- **Status de sideloading:** projetos como OptiScaler e ANR FG instruem instalar o proxy `dxgi.dll` diretamente na pasta do `.exe` no Windows sem opções de lançamento ([`apex-compute/ANR` README](https://github.com/apex-compute/ANR/blob/main/README.md)) `[CONFIRMADO EM FONTE]`. **Porém**, o mecanismo exato que `rendersystemdx11.dll` usa para carregar `dxgi.dll`/`d3d11.dll` (IAT vs `LoadLibraryW("dxgi.dll")` vs `LoadLibraryExW` com `LOAD_LIBRARY_SEARCH_SYSTEM32`) e a ausência de `dxgi.dll`/`d3d11.dll` em `KnownDLLs` no build Windows 10/11 alvo devem ser verificados em runtime/PE (`dumpbin /imports`) `[HIPÓTESE A VALIDAR IN-GAME]`.
- **Por que preferir `dxgi.dll` em vez de `d3d11.dll` (quando usar proxy DX11)?** `dxgi.dll` intercepta `CreateDXGIFactory`/`CreateDXGIFactory1`/`CreateDXGIFactory2` + `IDXGISwapChain::Present`/`ResizeBuffers` e `IDXGIAdapter3::QueryVideoMemoryInfo`, além de permitir encadeamento seguro com `GetSystemDirectoryW() + "\\dxgi.dll"`. Para interceptar `CreateSamplerState`/`CreatePixelShader`, faz-se *IAT/export hook* ou proxy complementar em `d3d11.dll` (`D3D11CreateDevice` / `D3D11CreateDeviceAndSwapChain`), encapsulando o `ID3D11Device` e `ID3D11DeviceContext` retornados (atenção: `ID3D11DeviceContext` de *deferred contexts* — Deadlock usa `r_dx11_software_cmd_lists true` e `CRenderContextDx11_SoftwareCommandLists`, confirmado em [`rendersystemdx11_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/rendersystemdx11_strings.txt) `[CONFIRMADO EM FONTE]` — exige wrapping também em `CreateDeferredContext`!).
- **Armadilha de *Loader Lock*:** nunca inicializar threads de profiling, `GetModuleHandle`, `CoInitializeEx` ou carregar a DLL real do sistema (`System32\dxgi.dll`) dentro de `DllMain` com espera síncrona — isso causa deadlock estrutural sob *loader lock* ([Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-best-practices)) `[CONFIRMADO EM FONTE]`. Usar *lazy initialization* na primeira chamada exportada (`CreateDXGIFactory*` / `D3D11CreateDevice`).

#### Vulkan Explicit Layer (`VK_LAYER_DEADLOCK_OPI`)

- **Descoberta oficial Khronos:** o Vulkan Loader lê manifestos JSON em `HKLM\SOFTWARE\Khronos\Vulkan\ExplicitLayers` e `HKCU\SOFTWARE\Khronos\Vulkan\ExplicitLayers` (Windows 64-bit), e adicionalmente nas pastas definidas por **`VK_ADD_LAYER_PATH`** (adicionada antes da lista padrão) ou **`VK_LAYER_PATH`** (substitui as chaves de registro) ([`KhronosGroup/Vulkan-Loader` `LoaderLayerInterface.md`](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md), [`LoaderApplicationInterface.md`](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderApplicationInterface.md)) `[CONFIRMADO EM FONTE]`.
- **Ativação sem tocar no jogo ou registro do sistema:** o `DeadlockOPI.exe` pode iniciar `deadlock.exe -vulkan` (ou orientar launch via Steam/wrapper) com:
  - `VK_ADD_LAYER_PATH=<pasta_gerenciada>\vulkan`
  - `VK_INSTANCE_LAYERS=VK_LAYER_DEADLOCK_OPI` (usando separador `;` no Windows; carrega apenas neste processo — zero impacto em outros jogos/apps Vulkan!) `[CONFIRMADO EM FONTE]`.
- **Ressalva de privilégios:** o Vulkan Loader ignora `HKCU` caso o processo alvo rode como Administrador ([`LoaderLayerInterface.md`](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md)) `[CONFIRMADO EM FONTE]`. Por isso o modo por variável de ambiente (`VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS`) é mais limpo que registro persistente.
- **Compatibilidade com layers da Valve:** `rendersystemvulkan_strings.txt` confirma `DISABLE_VK_LAYER_VALVE_steam_fossilize_1` `[CONFIRMADO EM FONTE]`. Uma *explicit layer* bem comportada deve encadear fielmente `pNext` (`VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO` / `VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO`), encaminhar *handles* desconhecidos e degradar para *passthrough* puro se qualquer criação falhar (padrão comprovado em produção por layers como [`AlanBacker/dlss5-vk-bridge`](https://github.com/AlanBacker/dlss5-vk-bridge)) `[CONFIRMADO EM FONTE]`.
- **Vantagem oculta de Vulkan no Deadlock:** diferente do DX11, `rendersystemvulkan.dll` expõe **`CVkFsr2Upscaler`, `CVkFsr3Upscaler`, `CVkXessUpscaler` e `CVkDlssUpscaler`** e embarca `amd_fidelityfx_vk.dll` com FSR `2.3.3` e `3.1.4` ([`amd_fidelityfx_vk_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/amd_fidelityfx_vk_strings.txt)) `[CONFIRMADO EM FONTE]`.

### 4.2 Abordagem 5A-2 — `MipLODBias` Seletivo: Separando Mundo 3D de UI/Panorama/Fontes

As APIs oficiais confirmam suporte direto ao campo de bias na criação do *sampler*:
- **DX11:** `D3D11_SAMPLER_DESC::MipLODBias` (`FLOAT`) em `ID3D11Device::CreateSamplerState` — somado ao LOD calculado (ex.: mip 3 + bias `+1.5` → mip `4.5`, reduzindo tráfego de textura e *cache misses* em iGPUs/Perfil A) ([Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ns-d3d11-d3d11_sampler_desc)) `[CONFIRMADO EM FONTE]`.
- **Vulkan:** `VkSamplerCreateInfo::mipLodBias` (`float`) em `vkCreateSampler` — limitado por `VkPhysicalDeviceLimits::maxSamplerLodBias` ([Vulkan RefPages](https://docs.vulkan.org/refpages/latest/refpages/source/VkSamplerCreateInfo.html), [Samplers Spec](https://docs.vulkan.org/spec/latest/chapters/samplers.html)) `[CONFIRMADO EM FONTE]`. **Nota crítica Vulkan:** *immutable samplers* em `VkDescriptorSetLayoutBinding::pImmutableSamplers` não podem ser substituídos após criação do *descriptor set layout* ([Khronos spec via ImGui #5502](https://github.com/ocornut/imgui/issues/5502)) `[CONFIRMADO EM FONTE]` — portanto a interceptação deve ocorrer já em `vkCreateSampler` (ou `vkCreateDescriptorSetLayout` ao inspecionar `pImmutableSamplers`, atentando para `maxSamplerAllocationCount`).

Além disso, o Deadlock já possui `r_citadel_fsr_enable_mip_bias true` (`developmentonly clientdll defensive`) `[CONFIRMADO EM FONTE]`, o que exige **composição aditiva limitada** (`biasFinal = clamp(origBias + governorBias, -4.0f, +2.5f)`) para não conflitar com o bias negativo usado por FSR/DLSS!

#### Heurística Multi-Critério (Sampler 3D Mundo vs 2D UI/Panorama/Fontes/Shadow)

Aplicar `MipLODBias > 0` cegamente borra fontes, ícones de habilidade, minimapa, *shadow maps*, LUTs e *post-processing*. Propomos um classificador por **pontuação ponderada (`Score_3D`)** calculada na criação + refinada por observação de *bind context* (`[HIPÓTESE A VALIDAR IN-GAME]` quanto aos padrões exatos emitidos pelo Source 2/Deadlock):

| Sinal / Campo | DX11 (`D3D11_SAMPLER_DESC`) | Vulkan (`VkSamplerCreateInfo`) | Classificação Sugerida |
| :--- | :--- | :--- | :--- |
| **Comparação (Shadow Maps / Depth)** | `ComparisonFunc != NEVER` ou `D3D11_FILTER_COMPARISON_*` | `compareEnable == VK_TRUE` | **BLOQUEAR (`NEVER_BIAS`)** — é shadow/PCF! |
| **Coordenadas não normalizadas** | *(N/A no DX11)* | `unnormalizedCoordinates == VK_TRUE` | **BLOQUEAR (`NEVER_BIAS`)** — tipicamente lookup exato 2D/UI |
| **Filtro Point / Nearest** | `MIN_MAG_MIP_POINT` ou `MIN_MAG_POINT_*` | `minFilter == NEAREST && magFilter == NEAREST` | **BLOQUEAR (`NEVER_BIAS`)** — data texture / LUT / G-buffer / pixel-crisp UI |
| **Sem mipmaps (`MaxLOD <= MinLOD + 0.01f`)** | `MaxLOD <= 0.0f` ou `MaxLOD - MinLOD <= 0.5f` | `maxLod <= minLod + 0.01f` | **BLOQUEAR (`NEVER_BIAS`)** — UI/render target fullscreen/LUT/font atlas |
| **Anisotrópico (`MaxAnisotropy >= 2`)** | `Filter == ANISOTROPIC` && `MaxAnisotropy >= 2` | `anisotropyEnable == VK_TRUE && maxAnisotropy >= 2.0f` | **FORTE SINAL 3D (`+3`)** — Panorama/fontes não usam filtragem anisotrópica |
| **Endereçamento `WRAP` / `REPEAT` em U e V** | `AddressU == WRAP && AddressV == WRAP` | `addressModeU == REPEAT && addressModeV == REPEAT` | **SINAL 3D (`+2`)** — materiais PBR/mundo repetem UV; UI/fontes usam `CLAMP` |
| **Endereçamento `CLAMP` + Trilinear/Aniso** | `CLAMP` + `LINEAR_MIP_LINEAR` + `MaxLOD > 1.0` | `CLAMP_TO_EDGE` + `MIPMAP_MODE_LINEAR` + `maxLod > 1.0` | **AMBÍGUO (`0`)** — requer validação pelo *bind pass* (ex.: *decal*/hero UV 0–1 vs Panorama) |
| **Pass / Render Target Context (`Bind`)** | `RTV` possui `DSV` ativo (depth test `ENABLED`) + viewport 3D / `IndexCount >= 3` | Dentro de *render pass* com *depth attachment* escrito/testado | **CONFIRMA 3D (`+3`)**; se `DSV == nullptr` e pass escreve no backbuffer final → **UI/Panorama/PostFX (`-5`)** |
| **Slot / SRV Format (`Bind`)** | Formatos comprimidos `BC1`/`BC3`/`BC4`/`BC5`/`BC7` | `VK_FORMAT_BC1_*..BC7_*` | **SINAL 3D (`+2`)** — texturas *streaming* de cenário/herói (fontes usam `R8_UNORM` / `BGRA8`) |

- **Regra segura de decisão:** para cada *sampler* criado, mantemos um par `{origSampler, biasedSampler[L1..L3]}` (cacheado e com teto de `maxSamplerAllocationCount` em Vulkan, ex.: máx. 64 variantes). **Somente** quando `Score_3D >= +4` e nenhum veto (`NEVER_BIAS`) estiver ativo o *proxy* realiza o *swap* do handle no `PSSetSamplers` (DX11) ou `vkUpdateDescriptorSets` / *cloned sampler table* (Vulkan — exigindo cuidado extremo com *descriptor indexing* habilitado em `gameinfo.gi`: `"VulkanRequireDescriptorIndexing" "1"` `[CONFIRMADO EM FONTE]`).
- **Implicação para o *Governor* (5C):** manter pré-criados os *samplers* `L1` (`+0.5`), `L2` (`+1.0`), `L3` (`+1.5`) **antes** da *teamfight* evita `CreateSamplerState`/`vkCreateSampler` em meio ao combate. *(Nota: em Vulkan com bindless/descriptor arrays compartilhados entre 3D e UI, o swap no `vkCreateSampler` afeta todos os usuários do sampler — por isso os vetos acima + validação visual do minimapa/fontes no Experimento E2 são mandatórios!)*

### 4.3 Abordagem 5A-3 — Auto-Profiler GPU & Bypass de Passes/Shaders (Sem Hashes Hardcoded)

- **Fundamento DX11 (`ID3D11Query`):** o padrão oficial exige **trio** de queries em *ring buffer* de 3–4 frames de latência (para **nunca** bloquear CPU com `while (GetData == S_FALSE)`): 1× `D3D11_QUERY_TIMESTAMP_DISJOINT` (fornece `Frequency` e flag `Disjoint` caso clock oscile/throttle) e 2× `D3D11_QUERY_TIMESTAMP` (início/fim) ([Microsoft Learn `D3D11_QUERY`](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ne-d3d11-d3d11_query), [MJP DX11 Profiling](https://therealmjp.github.io/posts/profiling-in-dx11-with-queries/), [Reedbeta GPU Profiling 101](https://www.reedbeta.com/blog/gpu-profiling-101/)) `[CONFIRMADO EM FONTE]`. **Nota Source 2:** `rendersystemdx11_strings.txt` mostra que o próprio Source 2 usa `m_pQueryGpuTimeDisjoint` e `m_pQueryGpuTime[0..2]` e recomenda evitar `End(end)` pós-`Present`, para não incluir tempo de CPU ocioso entre *command buffer kicks* `[CONFIRMADO EM FONTE]`.
- **Fundamento Vulkan (`vkCmdWriteTimestamp`):** usa `VkQueryPool` (`VK_QUERY_TYPE_TIMESTAMP`) + `VkPhysicalDeviceLimits::timestampPeriod` (ns/tick) e `vkGetQueryPoolResults` **sem** `VK_QUERY_RESULT_WAIT_BIT` (evita *stall*). Atenção: `vkCmdWriteTimestamp` deve respeitar `timestampValidBits` da fila e granularidade de *render pass* (em *tilers*/iGPUs móveis ou Intel/AMD integradas, timestamps *within render pass* podem ter baixa precisão — preferir limites de *pass*/*dispatch* `[HIPÓTESE A VALIDAR IN-GAME]`).
- **Hashing resistente a patch (DXBC / SPIR-V):**
  - **DX11:** em `ID3D11Device::CreatePixelShader(pShaderBytecode, BytecodeLength, ...)`, calcula `XXH3-64` sobre o bytecode DXBC (`'DXBC'` magic) + armazena assinatura estrutural (número de SRVs/samplers/UAVs/CBs e instruções de amostragem/ALU se parseado do chunk `SHDR`/`SHEX`).
  - **Vulkan:** em `vkCreateShaderModule(pCreateInfo->pCode, codeSize)`, calcula `XXH3-64` sobre palavras SPIR-V + extrai `OpEntryPoint` (`Fragment` vs `Compute`), dimensões de `Input`/`Output` e presença de `OpImageSample*`.
  - **Vantagem:** em vez de depender de hashes fixos que morrem a cada patch do Source 2, o **Modo Auto-Profiler** (ativável em Sandbox/Replay por 20 s) mede o custo médio `gpu_ms/frame` de cada grupo `(pixel_shader_hash, render_target_size_ratio, has_dsv, blend_enabled)` e ordena os maiores consumidores!
- **Regras de classificação para Bypass Seguro (guardrail ético + visual):**
  - **Candidatos elegíveis (pós-FX secundários):** `has_dsv == false`, *fullscreen quad/triangle* (`VertexCount <= 6` ou `Dispatch`), `RT_in != RT_out` (não é o *clear* nem o *blit* final do *swapchain*), `alpha_blend` de *bloom*/blur/glare/vignette/volumetric fog overlay/DOF. **Validação obrigatória do usuário:** no modo calibração, o tool aplica *bypass temporário* (1 s) e exibe preview/toggle A/B antes de salvar no manifesto `shader_profile_<game_build>.json` (invalidado automaticamente quando `dwBuildNumber` ou `steam.inf` mudar).
  - **Proibição absoluta (veto automático):** shaders que escrevem em `Depth/Stencil`, shaders com *depth test* em cena opaca (`has_dsv == true` e `blend == false`), shaders do último *pass* de apresentação/UI Panorama, e qualquer shader suspeito de ser *smoke*, *ability indicator* ou *occluder*.
  - **Limitação real:** em um *deferred/forward+* como o Source 2, desligar um *pass* de *bloom*/*blur* economiza GPU (Perfil A e C), mas **reduz muito pouco** o custo CPU de *draw calls* (Perfil B). Além disso, o *pass* de fog volumétrico (`g_vVolFog_VolumeScale_Shift_Near_Range`, confirmado em [`materialsystem2_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/materialsystem2_strings.txt) `[CONFIRMADO EM FONTE]`) pode impactar legibilidade/paridade competitiva — portanto **fog tática nunca é removida**; apenas blur/bloom/DOF/SSAO secundário ou downsample de qualidade equivalente ao menu oficial.

### 4.4 Culling de Draw Calls Decorativos & Por Que NÃO Fazer Decimação de Vértices em Tempo Real

- **Heurística segura de culling de *draw calls* decorativos (limitada):**
  - Candidatos teóricos: *decals* pequenos, *grass/clutter* distante (`IndexCount` baixo, sem *depth write* ou *shadow-only* secundário) ou *alpha-test* decorativo.
  - **Por que é frágil no proxy gráfico (5A):** no nível de `ID3D11DeviceContext::DrawIndexed` / `vkCmdDrawIndexed`, **não existe metadado semântico** ("isto é grama" vs "isto é projétil/mina/cabo de habilidade"). Além disso, o Deadlock usa **`sc_aggregate_indirect_draw_compaction true` (`release`)**, **`sc_aggregate_gpu_occlusion_culling true`** e **meshlets** (`OptimizeForMeshlets 1`, `TrianglesPerMeshlet 64` em [`gameinfo.gi`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi)) `[CONFIRMADO EM FONTE]`, onde dezenas/centenas de objetos são submetidos em **um único** `DrawIndexedInstancedIndirect` / `vkCmdDrawIndexedIndirect`!
  - **Conclusão técnica:** *culling* de objetos decorativos **deve ser feito na Camada 5B** (ConVars/engine: `sc_clutter_*`, `r_grass_*`, `r_decals`, `r_size_cull_threshold`), **não** por descarte cego de `DrawIndexed` no proxy 5A (alto risco de apagar telegráficos de habilidades ou heróis distantes — violando a Linha Vermelha e quebrando gameplay).

- **Por que NÃO fazer decimação de vértices em tempo real em `DrawIndexed`/`vkCmdDrawIndexed`:**
  1. **Skinning & animação esquelética:** heróis e *troopers* usam *vertex shaders* com matrizes de ossos em *Constant Buffers* / *Structured Buffers* e *blend weights*; remover/alterar índices ou vértices destrói topologia, causa *spikes* de triângulos degenerados cobrindo a tela (*artifacting* / perda de visibilidade) e quebra *morph targets*.
  2. **Imutabilidade e custo de *readback*:** *vertex/index buffers* no Source 2 são comprimidos (`EncodeVertexBuffer 1`, `EncodeVertexBufferLevel 3`, `SplitDepthStream 1` em [`gameinfo.gi`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi)) `[CONFIRMADO EM FONTE]` e alocados em VRAM (`DEVICE_LOCAL` / `D3D11_USAGE_IMMUTABLE`). Decimar em runtime exigiria `staging copy` GPU→CPU (catastrófico para latência e barramento PCIe no Perfil A) ou compute shader de simplificação (mais caro na GPU do que rasterizar os triângulos originais!).
  3. **Desacoplamento *Depth Pre-Pass* / *Shadow Pass*:** Source 2 usa `SplitDepthStream 1` e *reverse depth*; decimar um passe sem decimar exatamente os outros gera *z-fighting*, *shadow acne* severo e falha de *occlusion culling*.
  4. **Alternativa correta:** usar o sistema de LOD já compilado no `.vmdl` via parâmetros do motor (`sc_instanced_mesh_lod_bias`, `sc_screen_size_lod_scale_override`, `r_particle_max_detail_level`).

### 4.5 DRS, Upscaling de Latência Mínima & Comparativo com `apex-compute/ANR` e `OptiScaler`

**Princípio competitivo:** **Zero Frame Generation** (FSR3-FG, DLSS-G, XeFG e ANR FG ficam explicitamente **excluídos** porque introduzem no mínimo 1 frame de fila/interpolação e dessincronizam *tracking* de mira e *parry* no Deadlock).

| Tecnologia / Projeto | Licença / Fonte | APIs Suportadas | Impacto de Latência | Integração / Convivência com Deadlock |
| :--- | :--- | :--- | :--- | :--- |
| **FSR2 nativo** (`CDx11Fsr2Upscaler` / `CVkFsr2Upscaler`) `[CONFIRMADO EM FONTE]` | Embutido no jogo | DX11 & Vulkan | **Baixa** (sem FG; reduz tempo GPU em Perfil A) | Preferencial em DX11 para GPUs AMD/Intel/GTX antigas. Ajustável via `r_citadel_upscaling` e `r_citadel_fsr2_sharpness`. |
| **FSR3.1.4 nativo** (`CVkFsr3Upscaler`) & **XeSS nativo** (`CVkXessUpscaler`) `[CONFIRMADO EM FONTE]` | Embutido no jogo (`amd_fidelityfx_vk`) | **Somente Vulkan** no Deadlock! | **Baixa** (sem FG; `r_citadel_fsr3_min_reactiveness`) | **Grande vantagem do `-vulkan`**: usar upscaler temporal mais novo nativamente, sem `dxgi.dll` nem penalidade de interop! |
| **DLSS nativo** (`CDxDlssUpscaler` / `CVkDlssUpscaler`) `[CONFIRMADO EM FONTE]` | Proprietário (`nvngx_dlss`) | DX11 & Vulkan | **Baixa** (RTX apenas) | Usar nativamente em RTX; `r_dlss_preset` e `r_citadel_dlss_settings_mode` existem no schema. |
| **AMD FidelityFX CAS** ([`GPUOpen-Effects/FidelityFX-CAS`](https://github.com/GPUOpen-Effects/FidelityFX-CAS)) `[CONFIRMADO EM FONTE]` | **MIT** | DX11 / DX12 / Vulkan | **Mínima** (1 pass espacial, ~0.05–0.2 ms) | Ideal para o `DeadlockOPI` combinar com **DRS espacial** (`mat_viewportscale` ou *render target downscale* pré-UI) em GPUs sem suporte temporal eficiente ou para nitidez pós-`MipLODBias`. |
| **NVIDIA Image Scaling (NIS v1.0.3)** ([`NVIDIAGameWorks/NVIDIAImageScaling`](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling)) `[CONFIRMADO EM FONTE]` | **MIT** | DX11 / DX12 / Vulkan (cross-vendor!) | **Mínima** (6-tap espacial + *adaptive sharpening*, sem histórico temporal) | Excelente alternativa leve a FSR2 em **iGPUs fracas (Perfil A)** onde o *overhead* dos *compute passes* temporais do FSR2/3 pode consumir parte do ganho em 720p/1080p `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **OptiScaler** ([`optiscaler/OptiScaler`](https://github.com/optiscaler/OptiScaler)) `[CONFIRMADO EM FONTE]` | **GPL-3.0** | DX11 (via D3D11on12 ~10% perda), DX12, Vulkan | **Baixa–Média** (maior se via D3D11on12) | Incompatível com objetivo *anti-cheat-safe* e código proprietário/fechado (além da licença copyleft GPL-3.0 e aviso explícito contra uso online). **Não embutir.** |
| **Apex Neural Rendering (`apex-compute/ANR`)** ([repo](https://github.com/apex-compute/ANR), [`FG-V.B20`](https://github.com/apex-compute/ANR/releases/tag/FG-V.B20)) `[CONFIRMADO EM FONTE]` | `nr-record`: no repo (sem licença SPDX declarada!); `ANR FG`: binário beta fechado + wrapper **OptiScaler** (GPL-3.0) | `ANR FG`: D3D12/Vulkan em jogos com **DLSS-G nativo**; `ANR SR`/`RR`: *"Beta soon"* | **Alta (FG)** — afirma 1.01 ms (2X) e 214 MB VRAM na RTX 5090, mas interpolação ainda retém frame real! | **Incompatível com Deadlock hoje:** (1) Deadlock **não** tem DLSS-G; (2) ANR SR (upscaling) ainda não foi lançado; (3) issue aberta [#105](https://github.com/apex-compute/ANR/issues/105) reporta falha DX11→DX12 (`0x887E0003`) e [#77](https://github.com/apex-compute/ANR/issues/77) mostra problemas em laptops Optimus (iGPU+dGPU — crítico no Perfil A!); (4) [#97](https://github.com/apex-compute/ANR/issues/97) reporta `DXGI_ERROR_DEVICE_REMOVED`. **Útil apenas como inspiração:** o padrão de captura lossless/replay `nr-record` serve como referência para validar qualidade visual offline (Seção 6.5)! |

#### Comparativo Direto: `apex-compute/ANR` vs `DeadlockOPI` Render Proxy (5A)

| Critério | `apex-compute/ANR` (nov/2026) | `DeadlockOPI` Render Proxy (5A + 5C) |
| :--- | :--- | :--- |
| **Objetivo primário** | Frame Generation neural (`ANR FG`); futuro SR/RR | Estabilidade de **1% low**, redução de carga GPU/CPU real, **latência mínima** |
| **VRAM adicional** | ~214 MB reportados pelo vendor (em 4K na RTX 5090) — pesado em Perfil A (2–4 GB) | **< 8–16 MB** (buffers de timestamp + cache de *samplers* + shader CAS/NIS) |
| **Dependência de API do jogo** | Exige DLSS-G nativo (inexistente no Deadlock) | Funciona sobre DX11 (`dxgi.dll`) ou Vulkan (`VK_LAYER_DEADLOCK_OPI`) nativos |
| **Efeito no Perfil B (CPU-bound)** | **Nenhum** (até aumenta carga em captura/interop) | **Sim**, via Camada 5B (partículas/sombras/Panorama antes dos *draw calls*) |
| **Risco VAC / `-trusted`** | Alto (usa OptiScaler `dxgi.dll` + hooks NVNGX) | Baixo em Vulkan Explicit Layer (5A-VK) + kill-switch; Médio em DX11 proxy |
| **Valor aproveitável** | Arquitetura `nr-record` (captura para A/B offline) | Replicar ideia de *trace/replay* offline para validar `MipLODBias` e bypass de shaders |

#### Comparativo: `VK_LAYER_DEADLOCK_OPI` vs `dxgi.dll` Proxy vs `DXVK-Windows`

| Critério | `VK_LAYER_DEADLOCK_OPI` (Vulkan nativo) | `dxgi.dll` Proxy (DX11 nativo) | `DXVK-Windows` (`dxgi.dll`+`d3d11.dll`) |
| :--- | :--- | :--- | :--- |
| **Arquivos no `game/bin/win64/`** | **Zero** (via `VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS`) | 1–2 DLLs (`dxgi.dll` / `d3d11.dll`) | 2 DLLs + cache `.dxvk-cache` |
| **Upscalers nativos disponíveis** | FSR2.3.3, **FSR3.1.4**, **XeSS**, DLSS | FSR2, DLSS *(sem FSR3/XeSS)* | FSR2, DLSS (traduzidos DX11→VK) |
| **Overhead de tradução de API** | **Mínimo** (passthrough no Vulkan Loader) | **Mínimo** (wrapping fino DX11) | **Alto** (emulação D3D11 sobre Vulkan) |
| **Compatibilidade driver antigo (Perfil A/B)** | Exige `VulkanRequireSubgroupWaveOpSupport 1` e `DescriptorIndexing 1` (`gameinfo.gi`) — **GPUs muito antigas falham**! | **Máxima** (DX11 FL 11_0 em iGPUs antigas) | Exige Vulkan 1.3 recente — ruim em iGPUs antigas |
| **Risco anti-cheat / Trusted Mode** | **Baixo–Médio** (mecanismo oficial Khronos) | **Médio** (DLL não assinada no exe dir) | **Médio–Alto** (substitui runtime D3D inteiro) |
| **Veredito** | **Alvo primário em GPUs compatíveis com Vulkan** | **Alvo secundário / iGPUs antigas (Perfil A)** | **Descartado** (inferior ao `-vulkan` nativo) |

### 4.6 Abordagem 5B — Interfaces Reais Source 2 & ConVars Verificadas

Extraído diretamente de [`DumpSource2/interfaces.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/DumpSource2/interfaces.txt) e [`alliedmodders/hl2sdk` (`deadlock` branch)](https://github.com/alliedmodders/hl2sdk/blob/deadlock/public/icvar.h):

| Módulo DLL (`game/bin/win64/` ou `game/citadel/bin/win64/`) | Interface (`CreateInterface`) | Evidência | Uso em 5B / 5C |
| :--- | :--- | :--- | :--- |
| `tier0.dll` | `VEngineCvar007`, `VStringTokenSystem001`, `VProcessUtils002` | `[CONFIRMADO EM FONTE]` | Consulta/alteração de ConVars (`ICvar`), logging listener (`LoggingSystem_RegisterLoggingListener` já usado em `deadlock-gsi-dev`). |
| `scenesystem.dll` | `SceneSystem_002`, `RenderingPipelines_001`, `SceneUtils_001` | `[CONFIRMADO EM FONTE]` | Inspeção de *layers* de cena (`CSceneSystem`), *lightbinner*, *culling* CPU-side (*hooks* futuros `[HIPÓTESE A VALIDAR IN-GAME]`). |
| `particles.dll` | `ParticleSystemMgr003` | `[CONFIRMADO EM FONTE]` | `IParticleSystemMgr` — *budgeting* / *profiling* de sistemas de partículas em 6v6 (`particle_profile_spike`). |
| `materialsystem2.dll` | `VMaterialSystem2_001`, `PostProcessingSystem_001`, `MaterialUtils_001`, `FontManager_001`, `TextLayout_001` | `[CONFIRMADO EM FONTE]` | Controle de pós-FX e qualidade de shaders (`mat_set_shader_quality`). |
| `rendersystemdx11.dll` | `RenderDeviceMgr001`, `RenderUtils_001`, `VRenderDeviceMgrBackdoor001` | `[CONFIRMADO EM FONTE]` | Descoberta do backend DX11 ativo / *device* sem precisar hookar `D3D11CreateDevice` (risco anti-cheat alto!). |
| `rendersystemvulkan.dll` | `RenderDeviceMgr001`, `RenderUtils_001` | `[CONFIRMADO EM FONTE]` | Idem para Vulkan. |
| `worldrenderer.dll` | `WorldRendererMgr001` | `[CONFIRMADO EM FONTE]` | Camadas de mundo e vegetação/grama (`WorldRenderer/Grass*`). |
| `engine2.dll` | `RenderService_001`, `GameResourceServiceClientV001`, `GameEventSystemClientV001` | `[CONFIRMADO EM FONTE]` | `GameResourceServiceClientV001` + `0x58` dá fallback para `CGameEntitySystem` (`source2-internals.md`); `GameEventSystemClientV001` (slots `14..17`) alimenta `DamageEvents`. |
| `networksystem.dll` | `NetworkMessagesVersion001` | `[CONFIRMADO EM FONTE]` | Slots `3`/`4`/`5` usados por `DamageEvents` (`CCitadelUserMessage_Damage`, msgId `300`) em `hooks-and-panorama.md`. |
| `panorama.dll` | `PanoramaUIEngine001` | `[CONFIRMADO EM FONTE]` | Execução segura na UI thread (`CUIEngine::RunScript` + `WH_GETMESSAGE`) para modo CSS leve em 6v6. |
| `schemasystem.dll` | `SchemaSystem_001` | `[CONFIRMADO EM FONTE]` | Resolução dinâmica de offsets `class::field` em runtime. |
| `animationsystem.dll` | `AnimationSystem_001`, `AnimationSystemUtils_001` | `[CONFIRMADO EM FONTE]` | Investigação futura de custo CPU de *bone evaluation* distante `[HIPÓTESE A VALIDAR IN-GAME]`. |
| `meshsystem.dll` | `MeshSystem001` | `[CONFIRMADO EM FONTE]` | Metadados de *meshlets* e LODs (read-only). |

#### Mecanismo `ICvar` e Flags `FCVAR_*` Confirmadas (`hl2sdk` branch `deadlock`)

Em [`public/icvar.h`](https://github.com/alliedmodders/hl2sdk/blob/deadlock/public/icvar.h) e [`public/tier1/convar.h`](https://github.com/alliedmodders/hl2sdk/blob/deadlock/public/tier1/convar.h) `[CONFIRMADO EM FONTE]`:
- `ICvar::FindConVar(const char* name, bool allow_defensive = false)` — exige `allow_defensive = true` para localizar ConVars com `FCVAR_DEFENSIVE` (`1ull << 32`).
- `ICvar::StripDevelopmentFlags()` — remove `FCVAR_DEVELOPMENTONLY | FCVAR_DEFENSIVE` de todas as ConVars/Comandos que possuem `FCVAR_DEFENSIVE`! *(**Atenção:** nunca chamar no `Modo Seguro` — altera flags internas na memória do `tier0.dll`!)*
- Flags confirmadas: `FCVAR_RELEASE` (`1ull << 19`), `FCVAR_CHEAT` (`1ull << 14`), `FCVAR_REPLICATED` (`1ull << 13`), `FCVAR_DEFENSIVE` (`1ull << 32`), `FCVAR_GAMEINFO_CANNOT_OVERRIDE` (`1ull << 34`), `FCVAR_DEVELOPMENTONLY` (confirmada por `ShouldBeHidden()` em `convar.h` e pela tag `developmentonly` em `convars.txt`, embora o bit numérico exato não tenha sido listado no trecho consultado).
- **Observação crítica sobre `gameinfo.gi`:** o arquivo oficial define `DefensiveConCommands 1` `[CONFIRMADO EM FONTE]`. Se o cliente aplica ou não restrições server-side sobre ConVars `developmentonly defensive` durante matchmaking competitivo (e não apenas `FCVAR_CHEAT`) é **`[HIPÓTESE A VALIDAR IN-GAME]`**.

#### Catálogo Verificado de ConVars de Otimização (GPU & CPU-side antes dos *draw calls*)

Todas extraídas de [`DumpSource2/convars.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/DumpSource2/convars.txt) `[CONFIRMADO EM FONTE]`:

| Eixo | ConVar (Default) | Flags Reais | Perfil Alvo | Elegível 5B/5C? | Risco Ético / VAC |
| :--- | :--- | :--- | :---: | :--- | :--- |
| **Partículas (CPU/GPU)** | `r_citadel_disable_particle_lights` (`false`) | `clientdll release` | A, B, C | **Sim (Modo Seguro!)** | Nenhum — mantém partículas visíveis, apenas remove luz dinâmica por partícula! |
| **Partículas (CPU/GPU)** | `cl_max_particle_pvs_aabb_edge_length` (`0`) | `release` | B, C | **Sim (testar efeito)** | Nenhum |
| **Partículas (CPU)** | `cl_particle_sim_fallback_threshold_ms` (`6`) | `developmentonly defensive` | B, C | Sim (Experimental) | Baixo ético (degrada detalhe de simulação sob carga extrema, **testar se não oculta ultimates!**) |
| **Partículas (CPU)** | `cl_particle_sim_fallback_base_multiplier` (`5`) | `developmentonly defensive` | B, C | Sim (Experimental) | Baixo–Médio (idêntico acima) |
| **Partículas (CPU/GPU)** | `r_particle_max_detail_level` (`3`, min `0`) | `developmentonly defensive` | A, B, C | Sim (Experimental) | Validar telegráficos em `1`–`2` |
| **Partículas (CPU/GPU)** | `r_particle_max_size_cull` (`1200`) | `developmentonly defensive` | A, C | **Atenção:** pode cortar fumaças/efeitos grandes — manter conservador! | **Alto ético se baixo demais** |
| **Partículas (Sombras)** | `r_particle_cables_cast_shadows` (`true`) | `developmentonly defensive gameinfo_cannot_override` | A, B, C | Sim (Experimental) | Nenhum |
| **Sombras** | `lb_barnlight_shadowmap_scale` (`1`) | `release` | A, C | **Sim (Modo Seguro!)** | Nenhum |
| **Sombras** | `r_citadel_drop_shadow_update_frequency` (`1`) | `clientdll release` | B, C | **Sim (Modo Seguro!)** | Nenhum |
| **Sombras** | `lb_dynamic_shadow_resolution_base` (`1024`, 128..2048) | `developmentonly defensive` | A, C | Sim (Experimental) | Nenhum |
| **Sombras** | `lb_csm_cascade_size_override` (`-1`) | `developmentonly defensive` | A, B, C | Sim (Experimental) | Nenhum |
| **Sombras** | `r_citadel_shadow_quality` (`1`) / `r_citadel_shadow_caching` (`true`) | `developmentonly clientdll defensive` | A, B, C | Sim (Experimental) | Nenhum |
| **Sombras** | `r_citadel_distancefield_shadows` (`true`) | `developmentonly clientdll defensive` | A, C | Sim (Experimental) | Nenhum |
| **VRAM / Textures** | `r_allow_low_gpu_memory_mode` (`true`) | `release` | **A**, C | **Sim (Modo Seguro!)** | Nenhum |
| **VRAM / Defrag** | `r_vma_defrag_threshold_mb` (`256`) | `release` | **A**, **C** | **Sim (Modo Seguro!)** | Nenhum (chave para mitigar fragmentação pós-30 min!) |
| **VRAM / Streaming** | `r_texture_pool_size` (`1600`) | `developmentonly defensive` | **A**, **C** | Sim (Experimental) | Nenhum |
| **VRAM / Streaming** | `r_texture_stream_mip_bias` (`0`) | `developmentonly defensive` | **A**, C | Sim (Experimental) | Nenhum (alternativa nativa ao `MipLODBias` de proxy!) |
| **VRAM / Eviction** | `r_texture_eager_eviction` (`false`) | `developmentonly defensive` | **A**, **C** | Sim (Experimental) | Nenhum (testar *hitching* ao ejetar!) |
| **LOD / Clutter (CPU)** | `sc_instanced_mesh_lod_bias` (`1.25`) / `_shadow` (`1.75`) | `developmentonly defensive` | A, **B**, C | Sim (Experimental) | Nenhum |
| **LOD / Clutter (CPU)** | `sc_clutter_density_full_size` (`0.0075`) / `_none_size` (`0.0035`) | `developmentonly defensive` | A, **B**, C | Sim (Experimental) | Nenhum (props decorativos minúsculos) |
| **LOD / Decals (CPU)** | `r_decals` (`2048`) / `r_grass_quality` (`2`) / `r_grass_end_fade` (`3000`) | `developmentonly` (+ `replicated` em `r_decals`!) | A, **B**, C | `r_grass_*` sim; **`r_decals` evitar** (`replicated`!) | Nenhum (não alterar `replicated`!) |
| **Resolução / Upscaling** | `mat_viewportscale` (`1`, min `0.001563`) | `developmentonly clientdll defensive` | **A**, C | Sim (Experimental — DRS nativo!) | Nenhum (atenção: validar se altera UI ou só cena 3D) |
| **Resolução / Upscaling** | `r_citadel_upscaling` (`4`), `r_citadel_fsr_enable_mip_bias` (`true`), `r_citadel_fsr_rcas_sharpness` (`0.25`) | `developmentonly clientdll defensive` | A, C | Sim (Experimental) | Nenhum |
| **Pós-FX** | `r_effects_bloom` (`true`), `r_depth_of_field` (`true`), `r_ssao` (`true`), `r_citadel_ssao_quality` (`3`) | `developmentonly` (+ `clientdll defensive`) | A, C | Sim (Experimental) | Nenhum |
| **Pós-FX / Fog** | `r_citadel_fog_quality` (`1`, 0..1) | `developmentonly clientdll defensive` | A, C | Sim (Experimental — *qualidade*, não remoção) | Validar paridade de visibilidade `0` vs `1` |
| **Panorama UI (CPU/GPU)** | `panorama_disable_blur` (`false`), `panorama_disable_box_shadow` (`false`), `panorama_disable_draw_text_shadow` (`false`), `panorama_suspend_animation` (`false`), `panorama_worldpanel_update_culling` (`false`) | `developmentonly hidden defensive` | **B**, C | Sim (Experimental) | Nenhum (ganho real em 6v6 com dezenas de *world panels*!) |
| **Latência** | `engine_low_latency_sleep_after_client_tick` (`false`), `r_low_latency` (`1`) | `release` / `developmentonly defensive` | A, B, C | Sim (`engine_low_latency...` em Seguro!) | Nenhum |
| **PROIBIDAS (Fair-Play / Cheat)** | `fog_enable`, `fog_override`, `r_drawparticles`, `r_shadows`, `r_drawworld`, `r_citadel_see_thru_walls_opacity`, `r_citadel_npr_outlines`, `r_particle_max_draw_distance`, `sc_disable_culling_boxes`, `cl_particle_simulate` | `cheat` (`+ gameinfo_cannot_override`) | — | **NUNCA TOCAR** | **VIOLAÇÃO ÉTICA / RISCO CRÍTICO DE BAN** |

> **Comandos nativos de profiling úteis encontrados em `DumpSource2` (`[CONFIRMADO EM FONTE]`):** `particle_profile <systems|operators> <frames>`, `particle_profile_spike <systems|operators> <threshold_ms>`, `dump_panorama_render_command_stats`, `game_particle_manager_list_active` e `mat_set_shader_quality <0|1>`. *(O uso em matchmaking deve ser validado; ideais para experimentos em Sandbox/Replay.)*
> **Nota sobre `r_citadel_upscaling`:** `convars.txt` mostra default `4`; uma página de comunidade ([GameBanana #658776](https://gamebanana.com/mods/658776)) mapeia `0 = Off`, `2 = FSR2`, `4 = DLSS`. Os valores exatos para **FSR3** e **XeSS** no Vulkan ficam como **`[HIPÓTESE A VALIDAR IN-GAME]`**.

### 4.7 Status Real do VAC & `-trusted` no Deadlock em 2026

- **Detecção atual no Deadlock (set/2024 → dez/2026):** em setembro de 2024 a Valve introduziu o sistema *server-side* que permite transformar *cheaters* detectados em sapo ([Swap.gg](https://swap.gg/pt/blog/deadlocks-new-anti-cheat-and-hints-at-cs2s)) `[CONFIRMADO EM FONTE]`. Em novembro de 2025, a Valve apertou limiares comportamentais em experimento de ondas de banimento focadas em movimento/precisão ([r/DeadlockTheGame `1or6yap`](https://www.reddit.com/r/DeadlockTheGame/comments/1or6yap/update_to_anticheat/)) `[CONFIRMADO EM FONTE]`. Em 23 de dezembro de 2026, discussões comunitárias continuam relatando que o Deadlock opera primariamente com anti-cheat *server-side* e sem bloqueio clássico VAC ativo equivalente ao CS2 neste momento ([r/DeadlockTheGame `1ys36vh`](https://www.reddit.com/r/DeadlockTheGame/comments/1ys36vh/why_can_people_with_a_valve_anti_cheat_ban_on/)) `[CONFIRMADO EM FONTE]`.
- **Infraestrutura VAC / Trusted JÁ EMBARCADA no binário:** o dump real do `deadlock.exe` e `engine2.dll` comprova que a base `source2launcher` do Deadlock **já contém**:
  - `-trusted` e `-allow_third_party_software` ([`deadlock.exe_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/deadlock.exe_strings.txt)) `[CONFIRMADO EM FONTE]`.
  - `SV: VAC secure mode is activated.` / `disabled.`, `-insecure` e `Ignore VAC and auth errors for client connected via localhost...` ([`engine2_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/engine2_strings.txt)) `[CONFIRMADO EM FONTE]`.
- **Conclusão de engenharia:** **não se pode projetar assumindo que VAC permanecerá desligado.** A Valve pode habilitar verificação estrita de `-trusted` (similar ao CS2, bloqueando DLLs não assinadas como `dxgi.dll` e penalizando *Trust Factor* com `-allow_third_party_software`) ou módulos VAC *client-side* em qualquer patch de 2027. Por isso, **isolamento físico, separação de modos e kill-switch automático** (Seção 6.3) são requisitos P0.

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

### 5.1 Impacto Estimado por Técnica × Perfil (a confirmar em benchmarks reais!)

| Técnica | Perfil A (iGPU / 2–4 GB VRAM) | Perfil B (CPU fraca / cache pequeno) | Perfil C (6v6 1% low & drift 25–45 min) | Classificação de Ganho |
| :--- | :--- | :--- | :--- | :--- |
| **5A: `MipLODBias` seletivo 3D (`+0.5` a `+1.5`)** | **Alto** (reduz banda de memória e *thrashing* de cache L2/VRAM) | Neutro | Médio (alivia *fill-rate* em explosões próximas) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5A: Auto-Profiler + Bypass pós-FX secundários (bloom/DOF/blur)** | **Alto** (economiza *fullscreen passes* caros em iGPU) | Baixo | **Médio–Alto** (recupera 1–3 ms GPU em 6v6) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5A: DRS dinâmico + CAS/NIS (MIT, sem FG)** | **Muito Alto** (evita cair abaixo do alvo em *fights* densas) | Baixo (não reduz *draw calls*) | **Alto** (suaviza *frame pacing* GPU-bound) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5A: `-vulkan` nativo + `CVkFsr3Upscaler`/`CVkXessUpscaler`** | Variável (depende suporte Vulkan/wave ops da iGPU!) | Médio–Alto (em GPUs com driver Vulkan moderno) | Médio (observar drift VRAM Vulkan histórico!) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5B: Partículas (`r_citadel_disable_particle_lights` + fallback threshold)** | Médio | **Muito Alto** (corta simulação CPU + *dynamic light binning*) | **Muito Alto** (principal causa de *spikes* 6v6!) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5B: Sombras (`lb_dynamic_shadow_resolution_base` / `barnlight_shadowmap_scale` / `csm`)** | **Alto** | **Alto** (menos *shadow caster passes* na CPU) | **Alto** | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5B: VRAM pool + defrag (`r_allow_low_gpu_memory_mode`, `r_vma_defrag_threshold_mb`, `r_texture_pool_size`)** | **Muito Alto** (previne *spill* VRAM→RAM) | Baixo | **Muito Alto** (ataca diretamente drift 25–45 min!) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5B: Panorama leve (`panorama_disable_blur/box_shadow` + CSS dinâmico)** | Médio | **Alto** (reduz *layout/paint/comp layers* em UI thread) | **Médio–Alto** (*world panels* de 12 heróis + *troopers*) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **5C: *Dynamic Teamfight Governor* (pré-escala + histerese)** | **Alto** | **Alto** | **Muito Alto** (elimina *spike* na entrada da *teamfight*!) | `[HIPÓTESE A VALIDAR IN-GAME]` |

### 5.2 Matriz de Riscos Técnicos, Competitivos e Anti-Cheat

| Risco | Severidade | Probabilidade | Camada | Mitigação Obrigatória |
| :--- | :---: | :---: | :---: | :--- |
| **Ativação futura de VAC / `-trusted` bloqueando `dxgi.dll` ou detectando patch em `ConVarData`** | **Crítica** | Média–Alta (médio prazo) | 5A-DX11, 5B | `Modo Seguro` padrão (Zero-Injection); Kill-Switch imediato (Seção 6.3); nunca chamar `StripDevelopmentFlags()` fora do Modo Experimental; preferir `VK_LAYER` explícita em Vulkan. |
| **Crash / Deadlock sob *Loader Lock* no boot de `deadlock.exe`** | Alta | Média | 5A-DX11 | *Lazy init* fora de `DllMain`, zero threads/waits em `DLL_PROCESS_ATTACH`, contador de crashes consecutivos (`>= 2` → rollback automático para Zero-Injection). |
| **Borrado acidental de UI/Panorama/fontes ou *shadow acne* por `MipLODBias`** | Média | Alta (sem heurística) | 5A | Classificador multi-critério com vetos (`ComparisonFunc`, `POINT`, `MaxLOD <= 0.5`, `unnormalizedCoordinates`), validação visual em Sandbox (E2) e tecla de emergência `Ctrl+Shift+F12` (*passthrough*). |
| **Oscilação visual (*pumping*) causada pelo Governor** | Média | Alta (PID puro) | 5C | Máquina de estados finitos (FSM) com 4 níveis discretos (`L0..L3`), *attack* rápido / *release* lento, *dwell time* mínimo (`2500 ms`) e banda morta (*deadband*) no erro de frametime. |
| **Remoção acidental de telegráfico de Ultimate / efeito tático** | **Crítica (Ética)** | Baixa–Média | 5A, 5B | Blacklist rígida no *Auto-Profiler*; proibição absoluta de ConVars `cheat` e de `r_particle_max_size_cull` agressivo; revisão visual obrigatória de habilidades de área antes de liberar preset. |
| **Quebra pós-patch do Deadlock (mudança de offsets / `ICvar` layout / shader hashes)** | Alta | **Certíssima** (patches semanais) | 5A, 5B, 5C | `SchemaSystem` dinâmico + `Probe()` (`deadlock-gsi-dev`); manifesto de perfil indexado por `dwBuildNumber`; em mismatch, desativa 5B/bypass e cai para `Modo Seguro` sem crashar o jogo. |
| **VRAM/RAM extra do próprio `DeadlockOPI`** | Baixa | Baixa | 5A, 5B | Alocação estática/ring-buffer (< 16 MB VRAM, < 30 MB RAM), zero *frame buffering* ou captura de imagem ativa em gameplay. |
| **Incompatibilidade de `r_vulkan` com iGPUs antigas (Perfil A)** | Média | Alta | 5A-VK | Detecção prévia de suporte Vulkan `subgroup` + `descriptorIndexing` (exigidos por `gameinfo.gi`); fallback automático para DX11. |

---

## 6. Especificação de Implementação

### 6.1 Arquitetura de Módulos e Isolamento Físico

O projeto é dividido em **binários desacoplados**, permitindo que o usuário execute **100% em `Modo Seguro` (Zero-Injection)** ou ative módulos experimentais isolados com remoção em 1 clique:

```text
%LOCALAPPDATA%\DeadlockOPI\
  ├── DeadlockOPI.exe                # App principal / Supervisor / Kill-Switch / UI
  ├── manifest.json                  # SHA-256 de todos os arquivos gerenciados + build Deadlock
  ├── profiles\
  │     ├── shader_profile_<build>.json
  │     └── governor_presets.json
  ├── safe_backup\                   # Backup atômico de video.txt e configs originais
  ├── vulkan_layer\                  # ZERO arquivos em game/bin/win64!
  │     ├── VK_LAYER_DEADLOCK_OPI.json
  │     └── opi_vk_layer.dll
  └── experimental\                  # Somente instalado sob opt-in explícito ("Modo Experimental")
        ├── dxgi.dll                 # Proxy DX11 (copiado para game/bin/win64/ só com manifest)
        └── opi_engine_bridge.dll    # Módulo 5B/5C (CreateInterface + SchemaSystem + SEH)
```

```mermaid
flowchart TD
    UI["DeadlockOPI.exe (Supervisor & UI)"]
    KS["VAC-Readiness & Kill-Switch Guard"]
    IPC["Shared Memory IPC (Local\\DeadlockOPI_ShmV1)"]
    GOV["Dynamic Teamfight Governor (5C FSM + PID)"]

    subgraph SAFE["Modo Seguro (Zero-Injection)"]
        CFG["video.txt / Launch Options / ConVars 'release'"]
        ETW["Telemetria Externa (PresentMon / VRAM Budget)"]
    end

    subgraph EXP5A["Camada 5A (Proxy Gráfico Isolado)"]
        VK["VK_LAYER_DEADLOCK_OPI (VK_ADD_LAYER_PATH)"]
        DX["dxgi.dll Proxy (DX11 - Experimental)"]
        SAMP["Selective MipLODBias Classifier"]
        PROF["Auto-Profiler (DXBC/SPIR-V + Timestamp Ring)"]
        DRS["DRS + CAS/NIS (MIT, Zero FG)"]
    end

    subgraph EXP5B["Camada 5B (Engine Bridge - Experimental)"]
        CVAR["VEngineCvar007 / ICvar (ConVars seguras)"]
        PANO["PanoramaUIEngine001 (CSS leve na UI thread)"]
        CTX["Contexto Opcional SEH (EntitySys + DamageEvents)"]
    end

    UI --> KS
    KS -->|"OK (Safe)"| SAFE
    KS -->|"Opt-in + Assinatura OK"| EXP5A
    KS -->|"Opt-in + Build Match"| EXP5B
    KS -.->|"Detecção -trusted / VAC / Crash>=2"| SAFE

    ETW --> IPC
    PROF --> IPC
    CTX -->|"Apenas escalares agregados (sem ESP!)"| IPC
    IPC --> GOV
    GOV -->|"L0..L3 Targets"| IPC
    IPC --> SAMP
    IPC --> PROF
    IPC --> DRS
    IPC --> CVAR
    IPC --> PANO
```

### 6.2 Estruturas de Dados e Schemas Principais

#### (a) Bloco de Memória Compartilhada Lock-Free (`Local\DeadlockOPI_ShmV1`)

Sem locks bloqueantes no *render thread* (usa *seqlock* `uint64_t seq` par/ímpar, padrão similar ao já validado em ferramentas como CapFrameX):

```cpp
// ABI v1 — alinhamento fixo 64 bytes para evitar false sharing
struct alignas(64) OpiSharedStateV1 {
    uint32_t magic;              // 'OPIS' (0x4F504953)
    uint32_t version;            // 1
    uint64_t seq;                // ímpar = escrita em andamento, par = consistente

    // Telemetria 5A / Externa (sempre preenchida)
    float    frameTimeMs_ema;    // Média exponencial rápida (alfa=0.25)
    float    frameTimeMs_p99_2s; // Percentil 99 da janela móvel de 2 s
    float    gpuTimeMs_last;     // Última amostra válida de TIMESTAMP query (ring N-3)
    uint32_t vramUsedMB;
    uint32_t vramBudgetMB;
    float    sessionMinutes;     // Tempo contínuo desde boot do deadlock.exe
    float    laneBaselineMs;     // Linha de base de frametime em lane (para drift Perfil C)

    // Telemetria Semântica Opcional 5C (zero coordenadas de inimigos!)
    uint8_t  hasGameContext;     // 0 = render-only, 1 = bridge 5B/GSI ativo
    uint8_t  gameState;          // C_CitadelGameRules::m_eGameState (>= 7 = ativa)
    uint8_t  isPaused;           // m_bGamePaused || m_bServerPaused
    uint8_t  heroesInCombatRad;  // Contagem agregada (0..12) num raio do pawn local
    uint8_t  activeUltimates;    // Contagem de m_bChanneling/ult recente em PVS
    uint8_t  damageEventsPerSec; // Taxa de CCitadelUserMessage_Damage (msgId 300)

    // Estado e Saídas do Governor (L0..L3)
    uint8_t  governorLevel;      // 0=L0, 1=L1, 2=L2, 3=L3
    uint8_t  killSwitchTripped;  // 1 = passthrough total imediato!
    uint8_t  activeApi;          // 0=none, 1=DX11, 2=Vulkan
    uint8_t  _pad[3];
    float    targetRenderScale;  // [0.67 .. 1.00]
    float    targetMipLodBias;   // [0.00 .. 1.50]
    uint32_t postFxSkipMask;     // bitmask de grupos validados no shader_profile
    uint32_t particleBudgetTier; // 0..3
    uint8_t  panoramaLiteMode;   // 0=normal, 1=sem blur/box-shadow
    uint8_t  _pad2[15];
};
```

#### (b) Schema do Manifesto de Perfil de Shaders (`shader_profile_<build>.json`)

```json
{
  "schema_version": 1,
  "deadlock_build_number": 0,
  "graphics_api": "vulkan",
  "generated_at_utc": "2026-12-27T08:45:00Z",
  "entries": [
    {
      "hash_xxh3_64": "0x0000000000000000",
      "stage": "pixel_or_compute",
      "rt_ratio": "1.0x_or_0.5x",
      "has_depth_attachment": false,
      "alpha_blend": true,
      "avg_gpu_ms_sandbox": 0.0,
      "classification": "postfx_candidate",
      "ethical_veto": false,
      "user_verified_ab": false,
      "skip_from_level": 2
    }
  ]
}
```

#### (c) Fluxo e Tabela de Níveis do *Dynamic Teamfight Governor* (5C)

##### Equação de Pressão e Controle Híbrido (PID + FSM)

Seja $T_{\text{target}}$ o orçamento de frametime desejado (ex.: `6.94 ms` para 144 Hz ou `16.67 ms` para 60 Hz) e $e(t)$ o erro normalizado de sobrecarga:

$$e(t) = \frac{T_{\text{eff}}(t) - T_{\text{target}}}{T_{\text{target}}}, \quad T_{\text{eff}}(t) = 0.65 \cdot T_{\text{p99,2s}}(t) + 0.35 \cdot T_{\text{ema}}(t)$$

A pressão instantânea $P(t)$ combina erro de frametime, componente derivativo amortecido (antecipa rampa), pressão de VRAM (Perfil A), deriva temporal de sessão (Perfil C) e *boost* preditivo opcional do contexto da partida (5C):

$$P(t) = \text{clamp}\left( K_p e(t) + K_d \max\!\left(0, \frac{de}{dt}\right) + w_{\text{vram}} \max\!\left(0, \frac{V_{\text{used}}}{V_{\text{budget}}} - 0.80\right) + w_{\text{ctx}} C_{\text{fight}}(t),\; 0,\; 1 \right)$$

Onde $C_{\text{fight}}(t) \in [0, 1]$ (ativo apenas quando `hasGameContext == 1 && gameState >= 7 && !isPaused`):
- `C_fight = clamp(0.15 * max(0, heroesInCombatRad - 2) + 0.25 * activeUltimates + 0.02 * damageEventsPerSec, 0, 1)`
- **Histerese e envelope assimétrico (anti-oscilação):**
  - *Subir nível (`L_k -> L_{k+1}`):* se $P(t) > \theta^{\uparrow}_k$ por `>= 120 ms` (ataque rápido para absorver início de *teamfight*).
  - *Descer nível (`L_k -> L_{k-1}`):* somente se $P(t) < \theta^{\downarrow}_k$ (onde $\theta^{\downarrow}_k = \theta^{\uparrow}_k - 0.15$) **e** tempo mínimo no nível atual (`dwell_time >= 2500 ms`, liberação lenta).
  - *Salto de emergência:* se `T_ema > 1.8 * T_target` por 4 frames consecutivos ou `vramUsed / vramBudget >= 0.94`, salta direto para `L2` ou `L3`.
  - *Pré-game / Pause / Menu:* força `L0` imediatamente (`gameState < 7 || isPaused`).
  - *Monitor de Deriva (Perfil C):* a cada 5 min em `lane` (`heroesInCombatRad <= 2`), compara `laneBaselineMs(t)` vs `laneBaselineMs(5 min)`. Se crescer `>= +20%` ou VRAM crescer `>= +35%` sem pico de cena, eleva o **piso mínimo** de `L0` para `L1` (evitando *thrashing*) e notifica o usuário para reiniciar o cliente **após** o fim da partida.

| Nível | Cenário Típico | Escala DRS (`targetRenderScale`) | `MipLODBias` 3D Aditivo | Pós-FX Bypass (5A validado) | Budget Partículas / Sombras (5B) | Panorama UI (5B) |
| :---: | :--- | :---: | :---: | :---: | :--- | :--- |
| **`L0`** | Menu, *lane* leve, pause | `1.00` (nativo ou preset base do usuário) | `0.00` | Nenhum | Defaults do perfil base | Normal |
| **`L1`** | Skirmish / Drift 25–45 min (Perfil C) / VRAM > 80% (Perfil A) | `0.90` (+ CAS/NIS leve) | `+0.50` | DOF secundário / *motion blur* se ativo | `r_citadel_disable_particle_lights 1`, `r_citadel_drop_shadow_update_frequency 2`, `sc_clutter_*` reduzido | Normal |
| **`L2`** | *Teamfight* 3v3–5v5 / pressão sustentada | `0.80` (+ CAS/NIS) | `+1.00` | + `r_effects_bloom 0` / *blur passes* secundários | `r_particle_max_detail_level 2`, `cl_particle_sim_fallback_threshold_ms 4`, `lb_dynamic_shadow_resolution_base 512`, `r_texture_pool_size` ajustado (Perfil A) | Sem `blur` / `box-shadow` |
| **`L3`** | **Proteção máxima 6v6** / *ultimates* múltiplas / VRAM > 94% | `0.67` (+ CAS/NIS) | `+1.50` | + `r_ssao 0` / `r_citadel_fog_quality 0` *(somente se validado ético!)* | `r_particle_max_detail_level 1`, `cl_particle_sim_fallback_threshold_ms 2`, `lb_dynamic_shadow_resolution_base 256`, `r_texture_eager_eviction 1` (emergência Perfil A) | Lite (`panorama_disable_blur/box_shadow/text_shadow 1` + CSS leve via `CUIEngine::RunScript`) |

### 6.3 Fluxo de VAC-Readiness, Isolamento, Kill-Switch & Remoção 1-Clique

#### Separação de Modos

- **`Modo Seguro (Matchmaking)` [DEFAULT]:** Zero-Injection. Nenhuma DLL em `game/bin/win64/`, nenhuma `VK_LAYER` ativa, nenhum handle de escrita em memória do `deadlock.exe`. Aplica apenas otimizações estáticas `release` + monitoramento externo (ETW/PresentMon) + alerta de drift pós-30 min.
- **`Modo Balanceado (Vulkan Explicit Layer)`:** Ativado via checkbox explícito; **zero** modificação em `game/bin/win64/` — usa apenas variáveis de ambiente passadas ao lançar o jogo (`VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS`). Não toca em `tier0.dll` nem `client.dll`.
- **`Modo Experimental (5A-DX11 / 5B Engine Bridge)`:** Exige confirmação explícita de risco (*"Pode ser afetado por futuras ativações de VAC/`-trusted`"*), cria snapshot SHA-256 em `manifest.json` e ativa automaticamente o **Watchdog / Kill-Switch**.

#### Gatilhos do Kill-Switch Automático (Rollback → Zero-Injection)

```mermaid
stateDiagram-v2
    [*] --> PreFlightCheck
    PreFlightCheck --> SafeMode: "-trusted detectado OU build mismatch OU crash_counter >= 2 OU módulo AC novo"
    PreFlightCheck --> BalancedVK: "Modo Balanceado + Vulkan OK"
    PreFlightCheck --> Experimental: "Opt-in + manifest íntegro"

    BalancedVK --> RuntimeWatch
    Experimental --> RuntimeWatch

    RuntimeWatch --> Passthrough: "Ctrl+Shift+F12 OU DXGI_DEVICE_REMOVED / VK_ERROR_DEVICE_LOST"
    RuntimeWatch --> SafeModeRollback: "LoadLibrary bloqueada OU erro VAC / Trusted OU assinatura divergente"
    Passthrough --> SafeModeRollback: "Próximo boot do jogo"
    SafeModeRollback --> SafeMode: "Remove dxgi.dll + limpa env/reg + restaura backup"
```

1. **Pré-voo (antes de iniciar o Deadlock):**
   - Verifica argumentos de lançamento Steam (`localconfig.vdf`) procurando `-trusted` (se presente → aborta 5A/5B imediatamente).
   - Verifica `dwBuildNumber` / `game/citadel/steam.inf` contra o último build validado no `manifest.json` (se mudou → desativa 5B e invalida `shader_profile_*.json`).
   - Verifica `game/bin/win64/` contra *allowlist* conhecida de DLLs Valve; surgimento de qualquer novo módulo com assinatura/nome ligado a anti-cheat (`vac`, `anticheat`, `trusted`) → **trava em `Modo Seguro`**.
   - Verifica arquivo sentinela `boot_pending.lock` (`crash_counter >= 2` em menos de 10 min → rollback automático).
2. **Em tempo real:**
   - Captura `DXGI_ERROR_DEVICE_REMOVED`, `DXGI_ERROR_DEVICE_RESET` ou `VK_ERROR_DEVICE_LOST` → aciona `killSwitchTripped = 1` (todas as funções retornam *passthrough* puro imediato).
   - Monitora `logging listener` (`tier0.dll`) ou falha de conexão a servidor seguro contendo strings de erro VAC / `trusted` / `challenge timed out` → grava flag persistente `force_safe_mode = true` e avisa o usuário.
3. **Remoção limpa com 1 clique (`RollbackToClean()`):**
   - Confirma que `deadlock.exe` não está rodando.
   - Lê `manifest.json`, confere SHA-256 e apaga **exclusivamente** os arquivos criados pelo `DeadlockOPI` em `game/bin/win64/` (ex.: `dxgi.dll`, se existir).
   - Remove eventual chave `HKCU\SOFTWARE\Khronos\Vulkan\ExplicitLayers` (se o usuário escolheu registro em vez de env var).
   - Restaura `video.txt` / `gameinfo.gi` originais a partir de `safe_backup/` (somente se foram alterados pelo OPI) e confirma hash limpo no relatório final.

### 6.4 Estratégia de Testes Offline em Linux + Validação Windows

Seguindo a regra de ouro de `deadlock-gsi-dev` (testabilidade offline sem `deadlock.exe`):

#### Testes Automatizados Offline (Linux — CI)

1. **Testes unitários do *Governor* (C++20 / Catch2 ou gtest, portável):**
   - Alimenta séries sintéticas de frametime/VRAM/contexto (`lane` → pico 6v6 → pausa → *lane* → drift 40 min) e valida: transições `L0→L1→L2→L3`, ausência de oscilação (*<= 1 transição por 2.5 s*), retorno imediato a `L0` em `isPaused == 1`, salto de emergência em VRAM `> 94%` e detecção de drift `+20%`.
2. **Testes do Classificador de *Samplers* (`MipLODBias`):**
   - Roda tabela de descritores sintéticos (`D3D11_SAMPLER_DESC` / `VkSamplerCreateInfo`: shadow PCF, font atlas `CLAMP`/`MaxLOD=0`, LUT `POINT`, PBR `ANISOTROPIC`/`REPEAT`, decal `CLAMP`/`MIPMAP_LINEAR`) garantindo **0 falsos positivos** nos vetos (`NEVER_BIAS`).
3. **Testes de Hashing DXBC/SPIR-V & Filtro Ético do *Shader Profile*:**
   - Gera módulos SPIR-V mínimos (via `spirv-as` ou buffers sintéticos) e DXBC sintéticos; verifica estabilidade de `XXH3-64`, rejeição de `has_depth_attachment == true && !alpha_blend`, rejeição de build divergente e integridade do seqlock `OpiSharedStateV1` sob *threads* concorrentes (TSan!).
4. **Validação da Vulkan Explicit Layer (Linux Mesa/Lavapipe):**
   - Compila `opi_vk_layer.so` com `VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS=VK_LAYER_DEADLOCK_OPI` rodando `vkcube` / app headless sob **Lavapipe** (software Vulkan) + **Vulkan Validation Layers (`VK_LAYER_KHRONOS_validation`)** para assegurar **0 VUID errors** em `vkCreateSampler`, `vkCmdWriteTimestamp` e *dispatch chain*!
5. **Cross-build / Análise estática Windows:**
   - Verifica compilação do core compartilhado com `x86_64-w64-mingw32-g++` (quando aplicável) e `manifest.json` + rollback lógico com filesystem mockado.

#### Validação Windows (Deadlock Real — Sandbox/Replay antes de Matchmaking)

1. `dumpbin /imports game\bin\win64\rendersystemdx11.dll` para confirmar carregamento exato de `dxgi.dll`/`d3d11.dll` e checar `KnownDLLs` no `regedit`.
2. Execução de testes em **Sandbox / Bot Match / Replay salvo** (nunca *live matchmaking* na primeira validação!), registrando `PresentMon` (`Average`, `1% low`, `0.2% low`, `MsUntilDisplayed`, `GPU Busy`) em A/B com `Modo Seguro` vs `5A-VK` vs `5A-DX11` vs `5B` vs `5C`.
3. Captura de screenshots sincronizadas em **3 cenas fixas** (fonte de texto Panorama / minimapa / *teamfight* de replay 6v6 com ultimates) garantindo **zero borrado de UI** e **zero perda de telegráfico tático** (inspirado no fluxo A/B offline do `nr-record` do repo `apex-compute/ANR`!).

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

> Todos os itens abaixo representam **`[HIPÓTESE A VALIDAR IN-GAME]`** que não podem ser encerrados apenas em pesquisa estática/Linux:

| ID | Experimento | Perfil | Procedimento Curto | Critério de Sucesso / Go-No-Go |
| :---: | :--- | :---: | :--- | :--- |
| **E1** | **Mecanismo real de carga DXGI/DX11 & `KnownDLLs`** | Todos | Rodar `dumpbin /imports` em `rendersystemdx11.dll`, listar `KnownDLLs` (Win10 e Win11) e testar `dxgi.dll` *passthrough* vazio em Sandbox com Process Monitor. | Confirmar se `dxgi.dll` em `game/bin/win64/` é carregada sem falhas, sem *deadlock* e com `-trusted` ausente vs presente. |
| **E2** | **`VK_LAYER_DEADLOCK_OPI` em Windows + `-vulkan` + Heurística `MipLODBias`** | A, C | Carregar layer via `VK_ADD_LAYER_PATH` + `VK_INSTANCE_LAYERS` no `deadlock.exe -vulkan`. Logar todos os `VkSamplerCreateInfo` + `pImmutableSamplers` criados no boot e testar bias `+0.5..+1.5`. | 0 erros de validação, 0 borrado em Panorama/fontes/minimapa/shadow maps, e redução mensurável de tráfego/tempo GPU no Perfil A. |
| **E3** | **Benchmark nativo DX11 vs Vulkan + FSR2 vs FSR3 vs XeSS vs NIS/CAS** | A, B, C | Em um mesmo **replay 6v6 de 3 min** (usando `PresentMon`), comparar DX11 (FSR2 / off / NIS) vs Vulkan (FSR2 / FSR3.1.4 / XeSS / off) nos Perfis A, B e C. | Definir por arquitetura de GPU quando recomendar `-vulkan` (acesso a FSR3/XeSS) vs `-dx11`. |
| **E4** | **Auto-Profiler DXBC/SPIR-V & Bypass Ético de Pós-FX** | A, C | Executar modo calibração em Sandbox/Replay com `TIMESTAMP` ring (`N-3`); identificar top-10 shaders fullscreen sem *depth*; validar visualmente bypass de bloom/DOF/blur/SSAO. | >= 1.0 ms de economia GPU no Perfil A/C em 6v6, **0** remoção de *smoke*, *occluder* ou indicador de habilidade. |
| **E5** | **Aceitação real de ConVars `release` vs `developmentonly defensive` (5B)** | B, C | Testar `VEngineCvar007` (`FindConVar(name, true)`) em Sandbox e partida customizada/casual: verificar quais ConVars aplicam efeito real **sem** chamar `StripDevelopmentFlags()`. | Medir ganho CPU real (ms/frame na *main/render thread*) de `r_citadel_disable_particle_lights`, `cl_particle_sim_fallback_threshold_ms`, `lb_dynamic_shadow_resolution_base` e `panorama_disable_blur`. |
| **E6** | **Validação de `r_citadel_upscaling` & `mat_viewportscale` (DRS)** | A, C | Testar transição de `mat_viewportscale` (`1.0 → 0.8 → 0.67 → 1.0`) em runtime dentro de replay: medir custo de realocação de *render targets*, *hitching* e se a UI Panorama permanece em resolução nativa `1.0`. | Troca de escala < 1 ms sem *frame hitch* e sem borrar HUD Panorama. Mapear enum exato de FSR3/XeSS em `r_citadel_upscaling`. |
| **E7** | **Perfil C: Reprodução e Mitigação do Drift de 25–45 min** | C (e A) | Rodar sessão de 50 min (2 partidas/replays consecutivos) coletando `Private Bytes`, `VRAM Used/Budget`, `Working Set` e `p99` em *lane* a cada 5 min com `r_vma_defrag_threshold_mb`, `r_texture_pool_size` e `r_texture_eager_eviction`. | Identificar se o vazamento/degradação é VRAM, RAM ou CPU/entidades, e se o ajuste dinâmico reduz a queda de 1% low no minuto 35+. |
| **E8** | **Testes do *Dynamic Teamfight Governor* (5C) em Replay 6v6** | B, C | Comparar (i) estático `L0`, (ii) estático `L3`, (iii) Governor *render-only* e (iv) Governor *context-aware* (com `heroesInCombatRad` + `activeUltimates` + `DamageEvents`) no mesmo replay 6v6. | 1% low do modo (iv) >= 90% do estático `L3`, mantendo nitidez `L0` em >= 70% do tempo da partida e **0** *pumping* visível. |
| **E9** | **Auditoria `-trusted` / VAC & Comportamento do Kill-Switch** | Todos | Forçar `-trusted`, alterar artificialmente `dwBuildNumber` no manifesto e simular `crash_counter = 2` e `DXGI_ERROR_DEVICE_REMOVED`. | Confirmar 100% de rollback limpo para `Modo Seguro`, `manifest.json` íntegro e `game/bin/win64/` sem resíduos. |

---

### Referências Técnicas Principais

- **Source 2 / Deadlock (SteamTracking, commit `7710b45d`, 2026-12-25):**
  - [`DumpSource2/interfaces.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/DumpSource2/interfaces.txt)
  - [`DumpSource2/convars.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/DumpSource2/convars.txt)
  - [`game/citadel/gameinfo.gi`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi)
  - [`deadlock.exe_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/deadlock.exe_strings.txt) | [`engine2_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/engine2_strings.txt) | [`rendersystemdx11_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/rendersystemdx11_strings.txt) | [`rendersystemvulkan_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/rendersystemvulkan_strings.txt) | [`amd_fidelityfx_vk_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/amd_fidelityfx_vk_strings.txt) | [`materialsystem2_strings.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/bin/win64/materialsystem2_strings.txt)
- **SDK Source 2 (`alliedmodders/hl2sdk`, branch `deadlock`):** [`public/icvar.h`](https://github.com/alliedmodders/hl2sdk/blob/deadlock/public/icvar.h) | [`public/tier1/convar.h`](https://github.com/alliedmodders/hl2sdk/blob/deadlock/public/tier1/convar.h)
- **Padrões / Dump Runtime:** [`dougwithseismic/dezlock-dump`](https://github.com/dougwithseismic/dezlock-dump/blob/main/patterns.json) e referência local `deadlock-gsi-dev`
- **Direct3D 11 & Windows Loader:** [DLL Search Order](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order) | [DLL Best Practices (Loader Lock)](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-best-practices) | [`D3D11_SAMPLER_DESC`](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ns-d3d11-d3d11_sampler_desc) | [`D3D11_QUERY`](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ne-d3d11-d3d11_query) | [MJP DX11 Profiling](https://therealmjp.github.io/posts/profiling-in-dx11-with-queries/) | [Reedbeta GPU Profiling 101](https://www.reedbeta.com/blog/gpu-profiling-101/)
- **Vulkan Loader & Spec:** [`LoaderLayerInterface.md`](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md) | [`LoaderApplicationInterface.md`](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderApplicationInterface.md) | [`VkSamplerCreateInfo`](https://docs.vulkan.org/refpages/latest/refpages/source/VkSamplerCreateInfo.html) | [Samplers Spec](https://docs.vulkan.org/spec/latest/chapters/samplers.html)
- **Upscaling & Neural Rendering:** [`apex-compute/ANR`](https://github.com/apex-compute/ANR) (release [`FG-V.B20`](https://github.com/apex-compute/ANR/releases/tag/FG-V.B20), issues [`#77`](https://github.com/apex-compute/ANR/issues/77), [`#97`](https://github.com/apex-compute/ANR/issues/97), [`#105`](https://github.com/apex-compute/ANR/issues/105)) | [`optiscaler/OptiScaler`](https://github.com/optiscaler/OptiScaler) | [`GPUOpen-Effects/FidelityFX-CAS`](https://github.com/GPUOpen-Effects/FidelityFX-CAS) | [`GPUOpen-LibrariesAndSDKs/FidelityFX-SDK`](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) | [`NVIDIAGameWorks/NVIDIAImageScaling`](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling) | [`doitsujin/dxvk`](https://github.com/doitsujin/dxvk/releases)
- **VAC / Degradação 25–45 min:** [Swap.gg (2024)](https://swap.gg/pt/blog/deadlocks-new-anti-cheat-and-hints-at-cs2s) | [r/DeadlockTheGame `1or6yap` (nov/2025)](https://www.reddit.com/r/DeadlockTheGame/comments/1or6yap/update_to_anticheat/) | [r/DeadlockTheGame `1ys36vh` (dez/2026)](https://www.reddit.com/r/DeadlockTheGame/comments/1ys36vh/why_can_people_with_a_valve_anti_cheat_ban_on/) | [r/DeadlockTheGame `1xng40k` (nov/2026)](https://www.reddit.com/r/DeadlockTheGame/comments/1xng40k/deadlock_is_turning_unplayable_for_the_wrong/) | [r/DeadlockTheGame `1yaov5s` (dez/2026)](https://www.reddit.com/r/DeadlockTheGame/comments/1yaov5s/help_been_dealing_with_this_stutter_for_quite_a/)
