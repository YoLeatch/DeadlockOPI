# Especificação Técnica 02 — Configuração da Engine Source 2 (`gameinfo.gi` / `video.txt` / `machine_convars.vcfg`) & Topologia de CPU/SO

> **Projeto:** `DeadlockOPI.exe` (Otimizador standalone para Deadlock / Source 2 — AppID `1422450`)  
> **Escopo:** Agent-2 (Engine Config & OS Topology Researcher)  
> **Referência de Build:** `ClientVersion=6965`, `ServerVersion=6965`, `SourceRevision=11368517` (`2026-12-25`) — [`SteamTracking/GameTracking-Deadlock`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/steam.inf) (`commit 7710b45d095368535a94595755d14ae212893aba`) `[CONFIRMADO EM FONTE]`  
> **Garantia de Camada:** **Camada 0 / Camada 1 = 100% Zero-Injection (VAC-Safe)** — sem DLL injetada em `deadlock.exe`, sem `WriteProcessMemory`, sem hooks de vtable, sem `WH_GETMESSAGE` e sem remoção de névoa tática, oclusores ou alteração de *outlines* competitivos.  
> **Nota sobre código:** Este documento especifica arquitetura, contratos, AST/schemas e protocolos de teste — **nenhum código de aplicação é implementado nesta etapa**.

### Legenda de Classificação de Evidências
- **`[CONFIRMADO EM FONTE]`** — Verificado diretamente em arquivo real de repositório, dump oficial da build `6965`, issue pública com evidência, documentação oficial Microsoft Learn ou benchmark reproduzível (URL exata citada).
- **`[HIPÓTESE A VALIDAR IN-GAME]`** — Inferência técnica fundamentada que depende de execução controlada em Windows + `deadlock.exe` real (detalhada na Seção 7).

### Perfis de Hardware Alvo (Avaliação Obrigatória)
| Perfil | Descrição | Gargalo Dominante |
| :--- | :--- | :--- |
| **Perfil A** | iGPU / GPU de entrada com pouca VRAM (2–4 GB VRAM) | Fillrate, largura de banda de memória compartilhada, *texture pool thrashing*, pós-processamento e volumetria |
| **Perfil B** | CPU antiga, poucos núcleos (2c/4t – 4c/8t), cache L3 pequeno, RAM DDR3 / DDR4 lenta | Overhead de thread principal (`Main` / `Panorama` / `SoundMix`), *draw call batching*, partículas CPU, `cloth` / `boneflex` / `ragdolls` e *timer coalescing* do Windows |
| **Perfil C** | PC médio com quedas severas de *1% low* / frametime em teamfights 6v6 e degradação progressiva após 25–45 min | *Scheduling* cross-CCD (AMD) ou P/E-core (Intel), *EcoQoS*/throttling, picos de partículas/áudio/HUD em 6v6, acúmulo de heap V8/Panorama e *cache thrashing* / recompilação de shaders |

---

## 1. Resumo Executivo & Hipótese Central

A investigação empírica do `gameinfo.gi` oficial da build `6965` (`678` linhas, `81` ConVars no bloco `ConVars`, `PGIVersion "48C04ECAFC6448F8D3F41F0AA3A15D065501751CF45FBE32DF6CB951BC4F7F6E"`), cruzada com os **`4.927` ConVars** do dump [`DumpSource2/convars.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/DumpSource2/convars.txt) `[CONFIRMADO EM FONTE]`, revelou quatro falhas estruturais graves nas otimizações manuais distribuídas hoje pela comunidade (`Sqooky/OptimizationLock`, `dacooderr/OptiLock`, `Kaizuchaneru`):

1. **Mutação de seções protegidas pelo matchmaking:** A string de erro oficial [`Citadel_StartMatchmaking_UnverifiedPGI`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/resource/localization/citadel_main/citadel_main_english.txt) bloqueia matchmaking caso existam *"unsupported changes"* em **7 seções exatas**: `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem` e `WorldRenderer` `[CONFIRMADO EM FONTE]`. Em nossa auditoria automatizada, `Sqooky's .gi` altera **61 chaves** nessas 7 seções, `OptiLock` altera **32 chaves** e `Kaizuchaneru` altera **9 chaves** (além de reverter `PGIVersion` e `BakedLighting` para antes do patch!) `[CONFIRMADO EM FONTE]`. As seções `ConVars` e `FileSystem` **não estão** nessa lista `[CONFIRMADO EM FONTE]`.
2. **Placebos, ConVars removidos e flags ignoradas:** Dos `4.927` ConVars da build `6965`, **`3.074`** são `developmentonly`, **`1.138`** são `cheat`, **`437`** são `archive`, **`633`** são `release` e **`127`** carregam `gameinfo_cannot_override` `[CONFIRMADO EM FONTE]`. Nos arquivos da comunidade auditados, encontramos até **34 ConVars inexistentes na build `6965`** (incluindo o typo `dsd_slow_cpu` em Sqooky), até **34 ConVars bloqueados por `gameinfo_cannot_override`** e até **60 ConVars `cheat`** `[CONFIRMADO EM FONTE]`.
3. **Efeito invisível da flag `archive` (`machine_convars.vcfg`):** Em teste de runtime na build `6819` documentado em [`Sqooky/Sqooky-configs-or-Optimizationlock#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102), ConVars com flag `archive` (ex.: `cl_ragdoll_limit`, `enable_boneflex`, `func_break_max_pieces`, `violence_agibs`, `violence_hblood`, `violence_hgibs`, `fps_max`, `fps_max_ui`, `engine_no_focus_sleep`) **não têm efeito via `gameinfo.gi`** para qualquer jogador que já abriu o jogo antes, porque o valor salvo em `Steam/userdata/<steamID3>/1422450/local/cfg/machine_convars.vcfg` sobrescreve o default do `gameinfo.gi` `[CONFIRMADO EM FONTE]`.
4. **Quebra de idioma, keybinds, modo Low Violence e `video.txt`:** Comentar `UserSettingsPathID "USRLOCAL"` para redirecionar `video.txt` força o cliente em **modo Low Violence** (deixando heróis como Drifter e Mina roxos), conforme alertado no próprio [`Sqooky's .gi/gameinfo.gi`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/Sqooky's%20.gi/gameinfo.gi) `[CONFIRMADO EM FONTE]`. Adicionar `Game citadel/addons` sem `Mod citadel` e `Write citadel` causa `FATAL ERROR: Unable to read default keybinding configuration user_keys_default` ([`#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102)), e remover `Game_UILanguage` quebra fontes customizadas dos heróis ([`r/DeadlockTheGame/comments/1wyqf9e`](https://www.reddit.com/r/DeadlockTheGame/comments/1wyqf9e/how_to_i_fix_this_name_of_the_characters_without/)) `[CONFIRMADO EM FONTE]`.

### Hipótese Central
> **H1:** Um motor **100% Zero-Injection** composto por **(a) Patcher Semântico 3-Way (AST KV1)** atuando de forma coordenada sobre os **3 arquivos nativos** (`gameinfo.gi` apenas em `ConVars`/`FileSystem` seguros, `machine_convars.vcfg` para `archive` ConVars e `video.txt` dentro de `userdata/<steamID3>/1422450/local/cfg/`) **+ (b) Otimizador Externo de Topologia de CPU & SO** (agrupando threads críticas do `deadlock.exe` no mesmo CCD/V-Cache ou em P-cores via `SetThreadSelectedCpuSets` / `SetThreadAffinityMask`, desativando `EcoQoS` e aplicando `NtSetTimerResolution` com escopo ao processo + seletor seguro de backend `-dx11` / `-vulkan`) **+ (c) Gestão de Shader Cache**, entregará ganhos reproduzíveis de FPS médio (foco em **Perfis A/B**) e redução significativa de variância de frametime / *1% low* (foco em **Perfil C**), sobrevivendo intacto a patches da Valve e preservando mods de terceiros e *fair-play* competitivo. `[HIPÓTESE A VALIDAR IN-GAME]`

### Linha Vermelha de Fair-Play & VAC-Safety
Na **Camada 0/1 (Zero-Injection)**:
- **Proibido** qualquer DLL injection, hook de memória, modificação de executáveis/DLLs em `game/bin/win64/` (incluindo *dropping* não-autorizado de `d3d11.dll`/`dxgi.dll` do DXVK no modo padrão).
- **Proibido** aplicar ConVars que removam informações táticas ou alterem visibilidade competitiva:
  - Remoção de névoa tática (`fog_enable 0`, `r_enable_volume_fog 0`, `r_enable_gradient_fog 0`, `r_enable_cubemap_fog 0` — além de `cheat`/`gameinfo_cannot_override`).
  - Desabilitar culling/oclusores ou forçar renderização através de geometria (`sc_disable_culling_boxes`, `r_farz` agressivo `< 7000`, `r_mapextents` extremo, `mat_fullbright`).
  - Manipulação de *outlines*/silhuetas de inimigos (`r_citadel_npr_outlines`, `r_citadel_npr_outlines_max_dist`, `citadel_player_outline_enemies` — também `gameinfo_cannot_override`).
  - Remoção total de partículas de habilidades (`r_drawparticles 0` — `cheat`/`gameinfo_cannot_override`), que ocultaria *telegraphs* de ultimates.
- **Permitido (Safe Competitive):** Qualidade de sombras, densidade de `clutter` decorativo, LOD/bias de textura até `<= 4` (sem quebrar luzes das *Sinner's Sacrifice*), *fallbacks* de partículas não-críticas sob carga, bloom/DoF/SSAO/blur de UI Panorama, `cloth`/`ragdoll`/`boneflex`/`gibs` cosméticos, configurações de áudio não-táticas (reverb/pathing já são `0` em stock) e ajustes externos de escalonamento de SO.

---

## 2. O que já existe hoje (e por que não basta)

### 2.1 Auditoria Quantitativa do Ecossistema Atual vs Build `6965`
Todos os números abaixo foram obtidos por parser KV1 comparando diretamente cada arquivo com o [`gameinfo.gi` stock](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi) (`678` linhas, `81` ConVars) e o [`DumpSource2/convars.txt`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/DumpSource2/convars.txt) (`4.927` ConVars) `[CONFIRMADO EM FONTE]`:

| Projeto / Artefato | Commit / Data | Diffs fora de `ConVars` | Em 7 seções protegidas\* | Total / Alterados em `ConVars` | Ausentes no dump `6965` | `gameinfo_cannot_override` | `cheat` | `archive` (sombreados) | `replicated` | `devonly` / `release` |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Stock Valve** | `7710b45d` (`2026-12-25`) | `0` | `0` | `81` / `0` | — | — | — | — | — | — |
| [`Sqooky's .gi`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/Sqooky's%20.gi/gameinfo.gi) | `23582523` (`2026-12-14`) | `66` | **`61`** (`SceneSystem:24`, `RenderSystem:15`, `Particles:13`, `WorldRenderer:8`, `Engine2:1`) | `408` / `327` | **`34`** (ex.: `dsd_slow_cpu`) | **`16`** | **`60`** | **`16`** | `6` | `221` / `13` |
| [`OptiLock Recommended`](https://github.com/dacooderr/OptiLock/blob/main/OptiLock%20FPS%20Config%20%28Recommended%29/gameinfo.gi) | `906dacfa` (`2026-11-14`) | `53` | **`32`** (`NetworkSystem`, `RenderSystem`, `SceneSystem`, `WorldRenderer`) | `490` / `418` | **`11`** | **`27`** | **`58`** | **`17`** | **`57`** | `316` / `30` |
| [`OptiLock Ultra Potato`](https://github.com/dacooderr/OptiLock/blob/main/OptiLock%20Ultra%20Potato%20Config/gameinfo.gi) | `906dacfa` (`2026-11-14`) | `53` | **`32`** | `490` / `418` | **`11`** | **`27`** | **`58`** | **`17`** | **`57`** | `316` / `30` |
| [`Kaizuchaneru Min Spec`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/kaizuchanerus%20minimum%20spec/gameinfo.gi) | `23582523` (`2026-12-14`) | `24` | **`9`** (+ `PGIVersion` antigo!) | `328` / `247` | **`24`** | **`33`** | **`51`** | **`9`** | `9` | `174` / `11` |
| [`Kaizuchaneru Extreme-Low`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/kaizuchanerus%20minimum%20spec/gameinfo-EXTREME-LOW.gi) | `23582523` (`2026-12-14`) | `24` | **`9`** (+ `PGIVersion` antigo!) | `331` / `250` | **`24`** | **`34`** | **`52`** | **`9`** | `9` | `176` / `11` |

*\*Seções listadas em `Citadel_StartMatchmaking_UnverifiedPGI`: `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer` `[CONFIRMADO EM FONTE]`.*

### 2.2 Ferramentas de Configuração, Updaters e Benchmarks Existentes
- **Sqooky [`gameinfo_updater.py`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/auto%20updater/gameinfo_updater.py):** Script Python que baixa um `gameinfo.gi` inteiro do GitHub e reaplica *locks* via regex (`CONVAR_RE`). **Limitações:** (a) substitui o arquivo inteiro com base num *upstream* comunitário (pode ficar atrasado após patch da Valve); (b) regex linha-a-linha não modela blocos aninhados (`rate`, `speaker_config`, `voice_always_sample_mic`); (c) não atualiza `machine_convars.vcfg` nem `video.txt`; (d) não faz merge 3-way preservando mods de `SearchPaths` `[CONFIRMADO EM FONTE]`.
- **`dacooderr/OptiLock` (`video.txt` + VPK mods):** Instrui colar manualmente `video.txt` após `DeviceID` e substituir `gameinfo.gi` inteiro `[CONFIRMADO EM FONTE]`. **Problemas reais encontrados nos arquivos:** (a) remove `UserSettingsPathID`, `LegacyUserSettingsPathID` e `Game_LowViolence` e injeta `citadel/grimoire` em `SearchPaths`; (b) `video.txt` contém chave duplicada (`setting.r_particle_max_detail_level`), valores abaixo do mínimo (`volume_fog_width/height/depth "0"` quando o dump exige `min: 64/64/48`), tipo errado em `video(No Shadows).txt` (`"setting.r_citadel_fog_quality" "false"` em vez de `"0"`) e dezenas de chaves `setting.*` ausentes do dump `6965`; (c) alerta corretamente que `r_texture_stream_mip_bias > 4` quebra as luzes das *Sinner's Sacrifice* sem o mod VPK *Sinner's Light Fix* `[CONFIRMADO EM FONTE]`.
- **CompLock ([`deadlockconfig.com/docs/benchmarks/`](https://deadlockconfig.com/docs/benchmarks/), build `6861`, `2026-11-16`):** Benchmark exemplar em replay determinístico de 5 teamfights 6v6 (Ryzen 7 9800X3D, RX 9070, 2560×1440, Low, Vulkan, Arch Linux + Proton):
  - `gameinfo.gi` CompLock vs stock: **+16,3% ± 1,1 FPS médio** / **+14,3% ± 1,2 1% low** (`314,7 → 365,6` / `151,3 → 172,9`).
  - `soundcap.vpk` (mod): **+9,7%** avg / **+11,1%** 1% low (`225 µs`/frame economizados).
  - `particlepruning.vpk` (mod): **+9,3%** avg / **+6,3%** 1% low (`215 µs`/frame).
  - `HUD++` (mod): **+7,9%** avg / **+8,1%** 1% low (`200 µs`/frame).
  - `nocloth_dir.vpk` + `cloth_update false`: **+2,8%** avg / **+3,4%** 1% low (`72 µs`/frame).
  - **Por que não basta:** benchmarks foram feitos apenas em **Linux/Proton + CPU topo de linha (`9800X3D`, single-CCD)** já com *main thread* pinada manualmente no core 2 e em cenário CPU-bound; não cobre Windows 10/11, iGPU/2–4 GB VRAM (Perfil A), CPUs antigas DDR3/DDR4 (Perfil B) nem gestão automática de topologia CCD/P+E-cores ou `EcoQoS` `[CONFIRMADO EM FONTE]`. Além disso, a comunidade relata ceticismo sobre o updater fechado/não-assinado do CompLock ([`r/DeadlockTheGame/comments/1y4hmlv`](https://www.reddit.com/r/DeadlockTheGame/comments/1y4hmlv/complock_mod_app/)).
- **[`baxter-society/shiv`](https://github.com/baxter-society/shiv/blob/main/docs/comparison.md) (Rust, nov/2026):** Evolução notável — editor pesquisável de ConVars em `gameinfo.gi` com presets (`Pretty`, `Balanced`, `Sweaty`, `Potato`), integração in-place com CompLock sem substituir o arquivo inteiro e baixo footprint (`45 ms` startup, `156 MB` PSS idle). **Por que não basta:** é focado em *mod management* (melhor testado em Linux, `.exe` Windows não assinado); não faz otimização externa de topologia CPU/CCD/P-E-cores, `NtSetTimerResolution`, `EcoQoS`/MMCSS, gestão automatizada de `machine_convars.vcfg` (`archive`) + `video.txt` + `appmanifest` ou seletor de backend DX11/Vulkan por hardware/driver `[CONFIRMADO EM FONTE]`.
- **Process Lasso / RTSS / LatencyTimerTuner (ex.: [`RobRun-LatencyTimerTuner`](https://github.com/MotormanShack/RobRun-LatencyTimerTuner)):** Ferramentas genéricas de Windows que aplicam afinidade manual *process-wide*, `High` priority ou `NtSetTimerResolution` global. **Por que não basta:** afinidade manual de processo inteiro em CPUs 4c/8t ou híbridas pode estrangular threads de worker/áudio, e o usuário comum não sabe distinguir CCD com 3D V-Cache de CCD padrão nem detectar threads críticas (`Main`/`Render`/`Panorama`) dentro do `deadlock.exe` `[CONFIRMADO EM FONTE]` (comportamento de afinidade genérica em `OptiLock` README).

---

## 3. Alternativas Técnicas Exploradas

### 3.1 Conservadora / Zero-Injection *(Default da Camada 0/1)*
- **Engine Config:** Merge 3-way AST exclusivamente sobre:
  - `game/citadel/gameinfo.gi` → **somente** bloco `ConVars` (apenas chaves existentes no schema/dump, sem `gameinfo_cannot_override`, sem `cheat` e sem `archive`) e preservação intacta de `FileSystem/SearchPaths`. **Zero edições nas 7 seções protegidas.**
  - `Steam/userdata/<steamID3>/1422450/local/cfg/machine_convars.vcfg` → **somente** ConVars `archive` seguros (`cl_ragdoll_limit`, `enable_boneflex`, `fps_max`, `fps_max_ui`, `engine_no_focus_sleep`, `violence_*`, `citadel_video_preset`).
  - `Steam/userdata/<steamID3>/1422450/local/cfg/video.txt` → **somente** chaves `setting.*` validadas (preservando `VendorID`, `DeviceID`, resolução e monitor). **Mantém `UserSettingsPathID "USRLOCAL"` ativo** (evita Low Violence).
- **SO:** Apenas *flags* e APIs Win32 não-destrutivas com escopo ao processo `deadlock.exe` e reversão automática ao encerrar: `SetProcessInformation(ProcessPowerThrottling)` para desativar EcoQoS, `SetPriorityClass(ABOVE_NORMAL_PRIORITY_CLASS)` (evita *starvation* de áudio/input), `NtSetTimerResolution` opcional com restauração no `atexit`/watchdog e `launch options` nativas (`-novid`, `-nojoy`, `-dx11`/`-vulkan`).
- **Risco:** Mínimo. 100% compatível com matchmaking e VAC-Safe.

### 3.2 Balanceada *(Opt-in guiado — Zero-Injection)*
- Tudo da Conservadora, mais:
  - **Otimizador de Topologia CPU/SO** (`GetLogicalProcessorInformationEx` + `SetThreadSelectedCpuSets` — *soft hint* que permite ao kernel evitar migração cross-CCD sem causar *deadlock* em picos).
  - **Seletor Automático de Backend** (`-dx11` vs `-vulkan` com *deny-list* de bugs conhecidos, ex.: Intel Arc em Vulkan, + `VK_ICD_FILENAMES=none` apenas no ambiente do processo filho para drivers AMD legados/Boot Camp que crasham ao sondar `amdvlk64.dll`).
  - **Gestão de Shader Cache** (diagnóstico de tamanho, limpeza seletiva apenas após update de driver/crash detectado, e verificação do `shadercache/1422450` do Steam).
  - Uso de `autoexec.cfg` mínimo para comandos de sessão permitidos (`citadel_damage_text_cumulative_mode`, `fps_max`, etc.), acionado por `+exec deadlock_opi` sem poluir `autoexec.cfg` do usuário.
  - Ajuste de `r_texture_stream_mip_bias` até `3` ou `4` (limite seguro sem artefato em *Sinner's Sacrifice*).

### 3.3 Agressiva *(Experimental — Desabilitada por padrão, com aviso explícito)*
- Edição controlada de subchaves em `SceneSystem` / `WorldRenderer` / `Particles` (ex.: `VolumetricFog 0`, `CubemapFog 0`, `CSMCascadeResolution 0`) — **ALTO RISCO** de disparar `Citadel_StartMatchmaking_UnverifiedPGI` `[CONFIRMADO EM FONTE]` (string existe; enforcement exato por chave é `[HIPÓTESE A VALIDAR IN-GAME]`).
- `SetThreadAffinityMask` (*hard pinning*) separando a thread principal das demais threads (técnica usada manualmente no benchmark CompLock) e `HIGH_PRIORITY_CLASS` + `GlobalTimerResolutionRequests=1` no registro do Windows 11 (altera política global do kernel, maior consumo/calor em notebooks).
- **DXVK-Windows** (`d3d11.dll`/`dxgi.dll` em `game/bin/win64/`): **NÃO recomendado e bloqueado por padrão.** Embora usuários em Intel Arc relatem contorno ao crash Vulkan rodando `-dx11` + DXVK 3.1 ([Intel Community `143999`](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999)), a própria thread alerta para o risco potencial de VAC/hash-check ao colocar DLLs substitutas na pasta do jogo no Windows `[CONFIRMADO EM FONTE]`.
- `r_texture_stream_mip_bias > 4` (ex.: `6` ou `8` como em `OptiLock Potato/Ultra`): exige mod VPK *Sinner's Light Fix* para evitar luzes quebradas `[CONFIRMADO EM FONTE]` (logo, sai da camada puramente de configuração).

### 3.4 Inédita — O que ainda não existe
Nenhum utilitário atual para Deadlock combina as quatro inovações abaixo de forma **100% Zero-Injection**:

1. **Patcher Semântico 3-Way KV1 Multi-Alvo Guiado por Schema:** Lê o `gameinfo.gi` instalado na máquina (`TARGET`), compara com o *snapshot* da última build conhecida (`BASE`) e aplica apenas o *delta* do preset (`DESIRED`) **roteando automaticamente cada ConVar ao arquivo certo** (`gameinfo.gi` vs `machine_convars.vcfg` vs `video.txt`) com base nas flags reais extraídas de `DumpSource2/convars.txt` (`archive`, `gameinfo_cannot_override`, `cheat`, `min`/`max`). Preserva comentários, ordem, blocos aninhados (`rate`, `speaker_config`), novas chaves de patches da Valve e `SearchPaths` de mods (`addons`, `grimoire`, `Game_UILanguage`).
2. **Thread-Group Affinity Profiler Externo (Zero-Injection):** Descobre automaticamente, via Win32 (`CreateToolhelp32Snapshot`, `GetThreadTimes`, `GetThreadDescription`, `NtQueryInformationThread(ThreadQuerySetWin32StartAddress)` em leitura externa sem `ReadProcessMemory` de estado do jogo nem DLL), qual subconjunto de threads do `deadlock.exe` pertence à classe crítica (`Main`/`Game`, `Render`/`DX11`/`Vulkan`, `Panorama`/V8) e agrupa-as no mesmo **CCD0 / CCD com 3D V-Cache** (AMD) ou **P-cores** (Intel híbrido) via `SetThreadSelectedCpuSets` — atacando o gargalo de latência cross-CCD reportado na [`ValveSoftware/csgo-osx-linux#4361`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361) sem usar `Process Lasso` manual.
3. **Watcher Transacional de `appmanifest_1422450.acf` + Reconciliação Pós-Patch:** Monitora `StateFlags`, `buildid` e SHA-256 do `gameinfo.gi`; ao detectar atualização do Deadlock pela Valve, **nunca** restaura backup velho sobre arquivo novo (erro que afetou `Kaizuchaneru` na [`#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102)) — faz rebase semântico automático sobre o novo stock e invalida ConVars descontinuados.
4. **Seletor Inteligente de Backend & Guarda de Shader Cache por Vendor/Geração:** Usa `DXGI` (`IDXGIAdapter1::GetDesc1`) + versão de driver + histórico de crash dumps (`*.mdmp`) para escolher automaticamente `-dx11`, `-vulkan` ou `-dx11` com `VK_ICD_FILENAMES=none` (escopado no processo filho), prevenindo `VK_ERROR_DEVICE_LOST` e crashes de loader Vulkan no startup.

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1 Estrutura Real do `gameinfo.gi` (`ClientVersion=6965`) e Regras do Engine
Da inspeção direta de [`game/citadel/gameinfo.gi`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi) `[CONFIRMADO EM FONTE]`:
- Formato: **Valve KeyValues 1 (KV1)** — chaves e valores opcionalmente entre aspas, comentários `//`, blocos `{ ... }`, suporte a **chaves duplicadas** (ex.: `Game` em `SearchPaths` e até `snd_steamaudio_enable_pathing "0"` duplicado nas linhas 570 e 573 do arquivo stock!) e **objetos aninhados dentro de `ConVars`** (`rate`, `voice_always_sample_mic`, `speaker_config` com `min`/`default`/`max`/`version`).
- `FileSystem/SearchPaths` (linhas 62–75): `Game_UILanguage citadel_*LANGUAGE*`, `Game_LowViolence citadel_lv`, `Game citadel`, `Game core`. Não possui `Mod` nem `Write` no stock porque a própria engine assume o **primeiro** caminho `Game` quando omitidos (comentário linhas 55–56). Se `citadel/addons` for inserido antes de `citadel`, é **obrigatório** inserir `Mod citadel` e `Write citadel` ([`#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102)).
- `FileSystem/UserSettingsPathID`: `"USRLOCAL"` (linha 77) direciona configs de usuário e `video.txt` para `Steam/userdata/<steamID3>/1422450/local/cfg/`.
- **`ConVars` stock relevantes (81 entradas):** A Valve já habilita em stock várias otimizações modernas: `cl_aggregate_particles "true"`, `r_particle_batch_collections "1"`, `cl_interp_parallel "1"`, `iv_parallel_restore "1"`, `parallel_perform_invalidate_physics "1"`, `parallel_update_surrounding_bounds_in_spatial_partition_update "1"`, `phys_cull_internal_mesh_contacts "1"`, `disable_source_soundscape_trace "1"`, `snd_steamaudio_enable_reverb "0"`, `snd_steamaudio_enable_pathing "0"`, `snd_steamaudio_load_reverb_data "0"`, `snd_steamaudio_load_pathing_data "0"`, `snd_steamaudio_load_occlusion_data "0"`, `snd_steamaudio_load_dimensions_data "1"`, `panorama_disable_render_target_cache "0"`, `panorama_skip_composition_layer_content_paint "1"`, `lb_cubemap_normalization_max "1"`, `fps_max "400"`, `fps_max_ui "120"`. `[CONFIRMADO EM FONTE]`
- **`Memory` (linhas 670–677):** `"ShowInsufficientPageFileMessageBox" "1"` e `"ShowLowAvailableVirtualMemoryMessageBox" "1"` — útil saber para diagnósticos do Perfil A/B com pouca RAM. `[CONFIRMADO EM FONTE]`
- **Precedência de aplicação (Source 2):**
  1. Default compilado em C++ (`DumpSource2/convars.txt`).
  2. `gameinfo.gi` → `ConVars` (sobrescreve o default de código, conforme nota oficial em [`machine_convars_default.vcfg`](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/cfg/machine_convars_default.vcfg)) `[CONFIRMADO EM FONTE]` — exceto os `127` ConVars com `gameinfo_cannot_override`.
  3. `Steam/userdata/<steamID3>/1422450/local/cfg/machine_convars.vcfg` → vence `gameinfo.gi` para ConVars `archive` (`437` entradas) `[CONFIRMADO EM FONTE]`.
  4. `Steam/userdata/<steamID3>/1422450/local/cfg/video.txt` → bloco `"video.cfg"` com chaves `"setting.*"` e identificadores `"VendorID"`/`"DeviceID"`. **Aviso:** abrir o menu de Vídeo in-game pode reescrever/resetar `video.txt` mesmo em *read-only* ([`r/DeadlockTheGame/comments/1wzl8q1`](https://www.reddit.com/r/DeadlockTheGame/comments/1wzl8q1/custom_videotxt_resets_every_time_i_open_settings/)) `[CONFIRMADO EM FONTE]` — logo, **não** usar `attrib +R`; reconciliar antes de lançar o jogo.
  5. `autoexec.cfg` / `+exec <nome>`: executa comandos permitidos após init; ConVars `developmentonly` e `cheat` são bloqueados em console/autoexec fora de modo dev `[HIPÓTESE A VALIDAR IN-GAME]` (comportamento padrão Source 2, porém não testado chave-a-chave na build `6965`).

### 4.2 Catálogo Verificado de ConVars por Subsistema (Build `6965`)

Legenda de coluna **Onde aplicar**:
- `GI` = `gameinfo.gi` → `ConVars` (não-`archive`, não-`cannot_override`, não-`cheat`).
- `MCFG` = `machine_convars.vcfg` (possui flag `archive`).
- `VTXT` = `video.txt` (`setting.<nome>`).
- `BLOQ` = bloqueado (`cheat` e/ou `gameinfo_cannot_override`) — **não aplicar na Camada 0/1**.
- `DESC` = inexistente no dump `6965` (Source 1 / removido / typo) — **descartar**.

#### A. Geometria, LOD, Culling & Física/Ragdolls
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `r_size_cull_threshold` | `0.8` | `developmentonly` | `GI` (`0.8`–`2.0`? testar pop-in) | OK (se ≤`2.0`) | `[CONFIRMADO EM FONTE]` (dump); efeito `[HIPÓTESE A VALIDAR IN-GAME]` |
| `r_size_cull_threshold_shadow` | `0.2` | `cheat` | `BLOQ` (relatado aplicado em `#102` build `6819` — divergência `cheat` sem `gameinfo_cannot_override`!) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump); revalidar em `6965` |
| `r_farz` | `-1` | `clientdll cheat` | `BLOQ` (evitar clip agressivo; `#102` viu `4500` aplicar na build `6819`) | **Linha vermelha se `< 7000`** | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `sc_screen_size_lod_scale_override` | `-1` | `developmentonly defensive` | `GI` (`0.25`–`0.75` ou `-1`) | OK | `[CONFIRMADO EM FONTE]` (dump); ganho `[HIPÓTESE A VALIDAR IN-GAME]` |
| `sc_instanced_mesh_lod_bias` | `1.25` | `developmentonly defensive` | `GI` (`1.5`–`3.0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_instanced_mesh_lod_bias_shadow` | `1.75` | `developmentonly defensive` | `GI` (`2.5`–`4.0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_instanced_mesh_size_cull_bias` | `1.5` | `developmentonly defensive` | `GI` (`2.0`–`4.0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_instanced_mesh_size_cull_bias_shadow` | `2` | `developmentonly defensive` | `GI` (`3.0`–`5.0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_instanced_mesh_motion_vectors` | `true` | `developmentonly defensive` | `GI` (`false` se upscaling TAA/FSR desligado) | OK | `[CONFIRMADO EM FONTE]` (dump); risco com FSR2/DLSS `[HIPÓTESE A VALIDAR IN-GAME]` |
| `sc_clutter_enable` | `true` | `developmentonly menubar_item` | `GI` (`false` em Ultra/Potato) | OK (props decorativos) | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_layer_batch_threshold` | `128` | `developmentonly defensive` | `GI` (tuning CPU batching) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_layer_batch_threshold_fullsort` | `80` (stock `GI`: `20`) | `developmentonly defensive` | `GI` (manter `20` stock ou testar `80`–`128`) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`/dump) |
| `sc_aggregate_gpu_culling` / `sc_aggregate_gpu_occlusion_culling` | `true` / `true` | `developmentonly defensive` | Manter `true` | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_force_lod_level` / `sc_fade_distance_scale_override` / `sc_disable_culling_boxes` | `-1` / `-1` / `false` | `cheat gameinfo_cannot_override` | `BLOQ` | **Linha vermelha (`culling_boxes`)** | `[CONFIRMADO EM FONTE]` (dump) |
| `cloth_update` | `true` | `developmentonly clientdll` | `GI` (`false` — CompLock +2,8% avg com VPK) | OK | `[CONFIRMADO EM FONTE]` (dump + CompLock) |
| `cloth_sim_on_tick` | `true` | `developmentonly clientdll` | `GI` (`false`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `enable_boneflex` | `true` | `clientdll archive` | **`MCFG`** (`false`) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `cl_ragdoll_limit` | `20` | `clientdll archive` | **`MCFG`** (`0` ou `3`) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `func_break_max_pieces` | `15` | `gamedll archive replicated` | **`MCFG`** (`0` — `replicated` pode ser ignorado pelo server!) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `citadel_player_model_force_highest_lod` | `true` | `clientdll release` | `GI` (`false` em Ultra/Potato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `citadel_portrait_world_renderer_off` | `false` | `developmentonly clientdll` | `GI` (`true` em Leve/Ultra/Potato — desliga render 3D do retrato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_lod`, `r_rootlod`, `r_drawmodeldecals`, `sc_disable_procedural_rendering`, `citadel_npc_force_animate_every_tick` | — | **Ausentes** | **`DESC`** (Source 1 / obsoletos) | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

#### B. Partículas, Overdraw & Violência/Gore
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `cl_aggregate_particles` | `false` (stock `GI`: `true`) | `developmentonly defensive` | `GI` (manter `true` do stock) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `r_particle_batch_collections` | `false` (stock `GI`: `1`) | `developmentonly` | `GI` (manter `1` do stock) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `cl_max_particle_pvs_aabb_edge_length` | `0` (stock `GI`: `100`) | `release` | `GI` (manter `100` stock; testar `50` em Potato) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `cl_particle_fallback_base` | `0` | `developmentonly defensive` | `GI` / `VTXT` (`2`→`5`) | OK (testar legibilidade de AoE) | `[CONFIRMADO EM FONTE]` (dump) |
| `cl_particle_fallback_multiplier` | `0` | `developmentonly defensive` | `GI` / `VTXT` (`2`→`10`) | OK (testar legibilidade) | `[CONFIRMADO EM FONTE]` (dump) |
| `cl_particle_sim_fallback_threshold_ms` | `6` | `developmentonly defensive` | `GI` (`3`→`1` em Ultra/Potato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `cl_particle_sim_fallback_base_multiplier` | `5` | `developmentonly defensive` | `GI` (`5`→`10`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_particle_max_detail_level` | `3` (min `0`, max `3`) | `developmentonly defensive` | `GI` / `VTXT` (`2`→`0`) | Atenção: validar *telegraphs* em `0` | `[CONFIRMADO EM FONTE]` (dump) |
| `r_particle_max_size_cull` | `1200` | `developmentonly defensive` | `GI` (cuidado: valores altos desativam culling p/ salvar CPU) | OK | `[CONFIRMADO EM FONTE]` (descrição do dump) |
| `r_particle_enable_fastpath` | `true` | `developmentonly` | `GI` (manter `true`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_particle_mixed_resolution_viewstart` | `500` | `developmentonly` | `GI` (reduzir p/ `250`–`0` p/ Perfil A) | OK | `[CONFIRMADO EM FONTE]` (dump); efeito `[HIPÓTESE A VALIDAR IN-GAME]` |
| `r_particle_cables_cast_shadows` / `r_particle_cables_render` / `r_RainParticleDensity` | `true` / `true` / `1` | `gameinfo_cannot_override` | `BLOQ` | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_drawparticles` | `true` | `cheat gameinfo_cannot_override` | `BLOQ` | **Linha vermelha** | `[CONFIRMADO EM FONTE]` (dump) |
| `violence_hblood` / `violence_hgibs` / `violence_agibs` | `true` | `archive` | **`MCFG`** (`false` em Ultra/Potato) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `cl_impacteffects` | `true` | `developmentonly clientdll defensive` | `GI` (`false` em Potato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_particle_shadows`, `r_particle_skip_update`, `r_particle_depth_feathering`, `r_particle_low_res_render`, `r_citadel_half_res_noisy_effects`, `r_citadel_mboit`, `r_citadel_screenspace_particles_full_res` | — | **Ausentes** | **`DESC`** | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

#### C. Sombras & Iluminação
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `r_citadel_shadow_quality` | `1` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`1` ou `0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_shader_quality` | `2` (`0`..`2`) | `developmentonly clientdll defensive` | `GI` (`0`=low, `1`=med, `2`=high) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_distancefield_shadows` | `true` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`false` em Leve+) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_ssao_quality` | `3` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_distancefield_ao_quality` | `0` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_enable_shadow_casting` | `true` | `developmentonly defensive` | `GI` / `VTXT` (`false` em Ultra/Potato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_dynamic_shadow_resolution` | `true` | `developmentonly defensive` | `GI` (`true`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_dynamic_shadow_resolution_base` | `1024` (`128`..`2048`) | `developmentonly defensive` | `GI` (`512`→`128`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_dynamic_shadow_resolution_quantization` | `64` (`8`..`128`) | `developmentonly defensive` | `GI` (`64`→`128` ou `32`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_csm_override_staticgeo_cascades` / `..._value` | `false` / `-1` | `developmentonly defensive` | `GI` / `VTXT` (`true` / `0` em Potato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_sun_csm_size_cull_threshold_texels` | `10` | `developmentonly defensive` | `GI` (`15`→`30`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_csm_draw_alpha_tested` / `lb_csm_draw_translucent` | `true` / `true` | `developmentonly defensive` | `GI` (`false` em Leve+) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `csm_viewmodel_shadows` | `false` | `developmentonly defensive` | `GI` (`false`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `lb_barnlight_shadowmap_scale` | `1` | `release` | `GI` (`0.5` em Ultra/Potato) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `sc_disable_baked_lighting` | `false` | `developmentonly defensive` | **Evitar** (`true` escurece/quebra leitura em mapas com baked lightmap) | Risco visual | `[CONFIRMADO EM FONTE]` (dump); impacto `[HIPÓTESE A VALIDAR IN-GAME]` |
| `r_shadows`, `csm_max_shadow_dist_override`, `lb_enable_dynamic_lights`, `lb_enable_lights`, `lb_enable_baked_shadows`, `lb_enable_sunlight`, `lb_enable_envmaps`, `lb_enable_fog_mixed_shadows`, `lb_mixed_shadows`, `lb_shadow_map_cull_empty_mixed`, `sc_disable_spotlight_shadows`, `r_citadel_gpu_culling_shadows`, `mat_fullbright` | vários | `cheat` e/ou `gameinfo_cannot_override` | `BLOQ` | **Linha vermelha (`mat_fullbright`, apagar luzes)** | `[CONFIRMADO EM FONTE]` (dump) |
| `r_arealights`, `r_area_lights`, `r_screen_space_shadows`, `csm_cascade_res`, `cl_globallight_freeze`, `cl_globallight_shadow_mode`, `r_citadel_shadow_cache`, `lb_enable_newsum` | — | **Ausentes** | **`DESC`** | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

#### D. Fog, Volumetria, Água, Céu & Decals
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `r_citadel_fog_quality` | `1` (`0`..`1`) | `developmentonly clientdll defensive` | `GI` / `VTXT` (`0`) | OK (não remove névoa tática, só qualidade) | `[CONFIRMADO EM FONTE]` (dump) |
| `volume_fog_width` / `height` / `depth` | `240`/`160`/`128` (min `64`/`64`/`48`) | `developmentonly defensive` | `GI` / `VTXT` (respeitar mínimos `64`/`64`/`48`!) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_distancefield_enable` | `true` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`false` em Ultra/Potato — testar iluminação!) | OK | `[CONFIRMADO EM FONTE]` (dump); efeito `[HIPÓTESE A VALIDAR IN-GAME]` |
| `r_citadel_distancefield_farfield_enable` | `true` | `developmentonly clientdll gameinfo_cannot_override` | `BLOQ` | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_draw3dskybox` | `true` | `developmentonly clientdll defensive` | `GI` (`false` em Ultra/Potato — céu 2D mantido) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `fog_enable`, `r_enable_volume_fog`, `r_enable_gradient_fog`, `r_enable_cubemap_fog`, `r_drawskybox` | `true` | `cheat` / `gameinfo_cannot_override` | `BLOQ` | **Linha vermelha (névoa tática)** | `[CONFIRMADO EM FONTE]` (dump) |
| `r_decals` | `2048` | `developmentonly gamedll clientdll replicated defensive` | `GI` (pode ser ignorado por `replicated` em multiplayer) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_character_decal_resolution` | `1024` (min `256`) | `developmentonly defensive` | `GI` (`256` em Ultra/Potato — OptiLock usava `0.001` fora do min!) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `fog_enableskybox`, `r_3dsky`, `r_water`, `r_cheapwater`, `r_drawwater`, `r_displacement_mapping`, `r_decals_max_per_surface`, `r_render_portals`, `r_env_map_uses_height_map` | — | **Ausentes** | **`DESC`** | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

#### E. Pós-Processamento, AA, Upscaling & Panorama UI
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `r_effects_bloom` / `r_post_bloom` / `r_depth_of_field` | `true`/`false`/`true` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`false`/`false`/`false`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_antialiasing` | `1` | `developmentonly clientdll defensive` | `GI` / `VTXT` (`0` em Leve+) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_upscaling` | `4` | `developmentonly clientdll defensive` | `VTXT` (Perfil A: testar FSR vs `0` + `mat_viewportscale`) | OK | `[CONFIRMADO EM FONTE]` (dump); enum exato `[HIPÓTESE A VALIDAR IN-GAME]` |
| `mat_viewportscale` | `1` (`0.001563`..`1`) | `developmentonly clientdll defensive` | `VTXT` (Perfil A: `0.75`–`0.67` se GPU-bound) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_dashboard_render_quality` | `true` | `developmentonly clientdll snapshot_ignored defensive` | `GI` / `VTXT` (`false` em Leve+) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `panorama_disable_blur` | `false` | `developmentonly hidden defensive` | `GI` (`true` em Leve+ — ataca custo de blur Panorama de `#4361`) | OK | `[CONFIRMADO EM FONTE]` (dump + `#4361`) |
| `panorama_disable_box_shadow` | `false` | `developmentonly hidden defensive` | `GI` (`true` em Ultra/Potato — altera contorno do hitmarker segundo Sqooky) | OK | `[CONFIRMADO EM FONTE]` (dump + Sqooky) |
| `panorama_allow_transitions` | `true` | `developmentonly hidden defensive` | `GI` (`false` em Leve+) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `panorama_disable_render_target_cache` | `true` (stock `GI`: `0`) | `developmentonly hidden defensive` | `GI` (manter `0` do stock — cache ativo!) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `panorama_skip_composition_layer_content_paint` | `true` | `developmentonly hidden defensive` | `GI` (manter `1` do stock) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `panorama_min_comp_layer_cache_cost` | `4096` | `developmentonly hidden defensive` | **NÃO zerar em Perfil A** (Sqooky relata `+~300 MB` VRAM quando `0`!) | OK | `[CONFIRMADO EM FONTE]` (dump + Sqooky) |
| `panorama_use_new_occlusion_invalidation` | `true` | `developmentonly hidden defensive` | `GI` (manter `true`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `citadel_damage_text_cumulative_mode` | `0` | `clientdll archive userinfo` | **`MCFG`** (opcional; CompLock mede `+1,8%` avg com HUD++) | OK | `[CONFIRMADO EM FONTE]` (dump + CompLock) |
| `r_citadel_depthoffield_enable` / `r_postprocess_enable` / `citadel_player_outline_enemies` | `false`/`true`/`true` | `gameinfo_cannot_override` | `BLOQ` | **Linha vermelha (`outline_enemies`)** | `[CONFIRMADO EM FONTE]` (dump) |
| `r_citadel_motion_blur`, `r_citadel_outlines`, `r_reduce_flash`, `r_citadel_enable_pano_world_blur`, `panorama_max_fps`, `panorama_max_overlay_fps` | — | **Ausentes** | **`DESC`** | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

#### F. Áudio DSP & Steam Audio
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `snd_steamaudio_enable_reverb` / `load_reverb_data` / `load_pathing_data` / `load_occlusion_data` / `load_materials_data` | `0` / `true`... (stock `GI` já define `0`!) | `release` / `developmentonly defensive` | `GI` (manter `0` do stock!) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `snd_steamaudio_load_dimensions_data` | `true` (stock `GI`: `1`) | `developmentonly defensive` | `GI` (`1` stock; testar `0` no Perfil B) | Atenção: pode alterar áudio espacial | `[CONFIRMADO EM FONTE]` (stock `GI`); impacto `[HIPÓTESE A VALIDAR IN-GAME]` |
| `snd_steamaudio_enable_pathing` / `snd_soundmixer_update_maximum_frame_rate` | `false` / `10` (stock `GI`: `0`) | `cheat` | Stock já define `0`; `BLOQ` p/ override novo | OK | `[CONFIRMADO EM FONTE]` (stock `GI` / dump) |
| `snd_mixahead` | `0.001` | `archive snapshot_ignored` | **`MCFG`** (Perfil B se houver estalos: `0.025`–`0.05`; padrão `0.001`–`0.015`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `snd_spatialize_lerp` | `0` | `archive release` | **`MCFG`** (`0`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `disable_source_soundscape_trace` | `false` (stock `GI`: `1`) | `developmentonly gamedll defensive` | `GI` (manter `1` stock) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `audio_enclosure_calc_enabled` | `true` (stock `GI`: `0`) | `developmentonly gamedll clientdll replicated` | `GI` (manter `0` stock) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `dsp_slow_cpu`, `dsd_slow_cpu`, `dsp_enhance_stereo`, `snd_async_fullyasync`, `snd_ziak_occlusion_bounces` | — | **Ausentes** | **`DESC`** (`dsd_slow_cpu` é typo real em Sqooky!) | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

#### G. Threading, Job System, Memória, Texture Streaming & Latência
| ConVar | Default (`6965`) | Flags no dump (`6965`) | Onde / Ação | Fair-Play | Status |
| :--- | :---: | :--- | :--- | :---: | :--- |
| `r_low_latency` | `1` | `developmentonly defensive` | `GI` / `VTXT` (`1` ou `2` NV Reflex+Boost; `0` em iGPU se causar overhead) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `engine_low_latency_sleep_after_client_tick` | `false` | `release` | `GI` (`true` se capado; `false` stock se ilimitado — testar em Perfil C) | OK | `[CONFIRMADO EM FONTE]` (dump); efeito `[HIPÓTESE A VALIDAR IN-GAME]` |
| `engine_no_focus_sleep` | `20` | `archive` | **`MCFG`** (`0` ou `20` em notebook) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `fps_max` / `fps_max_ui` | `120` / `0` (stock `GI`: `400`/`120`) | `archive release` / `archive` | **`MCFG`** (cap `-3` Hz abaixo da taxa VRR ou estável p/ Perfil C!) | OK | `[CONFIRMADO EM FONTE]` (`#102`/dump) |
| `thread_pool_option` | `-1` | `hidden release` | Manter `-1` (auto) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_threaded_particles` | `true` | `developmentonly defensive` | `GI` (`true`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `iv_parallel_restore`, `cl_interp_parallel`, `parallel_perform_invalidate_physics`, `parallel_update_surrounding_bounds_in_spatial_partition_update` | `false` (stock `GI`: `1`) | `developmentonly` | `GI` (manter `1` stock; testar `0` no Perfil B **apenas** em dual-core extremo) | OK | `[CONFIRMADO EM FONTE]` (stock `GI`) |
| `r_texture_pool_size` | `1600` | `developmentonly defensive` | `GI` (Perfil A 2 GB: `768`–`1024`; 4 GB: `1536`–`2048`; Perfil C 8+ GB: `3072`+) | OK | `[CONFIRMADO EM FONTE]` (dump); sizing `[HIPÓTESE A VALIDAR IN-GAME]` |
| `r_texture_stream_mip_bias` | `0` | `developmentonly defensive` | `GI` / `VTXT` (`0`→`4` max sem mod VPK!) | OK (`<= 4` evita bug Sinner's Sacrifice) | `[CONFIRMADO EM FONTE]` (dump + OptiLock/Sqooky) |
| `r_texture_stream_max_resolution` | `2147483647` (min `512`) | `developmentonly defensive` | `GI` (Perfil A: `1024` ou `512`!) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_texture_budget_dynamic` / `threshold` / `update_period` | `true` / `0.9` / `0.1` | `developmentonly defensive` | `GI` (`true`, `0.85`, `0.5` em Perfil A) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_texture_streaming_timesliced` | `true` | `developmentonly defensive` | `GI` (`true`) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `r_texture_nonstreaming_load` | `true` | `developmentonly defensive` | `GI` (manter `true` salvo teste de stutter) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `citadel_video_preset` | `3` (`0`..`3`) | `clientdll archive` | **`MCFG`** (`0` em Leve+) | OK | `[CONFIRMADO EM FONTE]` (dump) |
| `mat_queue_mode`, `cl_threaded_bone_setup`, `r_texture_stream_resolution_bias`, `r_texture_stream_lowres_drop_rate`, `sc_allow_d3d11_async_creation`, `r_async_compute_fog`, `mat_vsync` | — | **Ausentes** | **`DESC`** (`mat_vsync` existe só como `setting.mat_vsync` em `video.txt`, não como ConVar no dump!) | — | `[CONFIRMADO EM FONTE]` (ausentes no dump `6965`) |

> **Nota sobre `Launch Options` verificadas em [`Sqooky/launch_options.txt`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/launch_options.txt):** Existem como strings da engine: `-dx11`, `-vulkan`, `-novid`, `-nohltv`, `-nojoy`, `-high`, `-condebug`, `-vconsole`, `-force_allow_excl_fullscreen`, `-mainthreadpriority`, `-threads`, `-maxtextureres`, `-maxtexturepoolsize_2gb`, `-noqueuedpacketthread`, `-dx11renderthreadstack`, `+mat_clearshadercache`, `-safe`, `-autoconfig`, `-windowed`, `-noborder`, `-fullscreen`. **Não** apareceram no dump `-notexturestreaming` (citado em fóruns Steam — `[HIPÓTESE A VALIDAR IN-GAME]`), `-swapchain`, nem `-vulkan_disable_async_pipelines`. (`+exec` funciona via prefixo de ConCommand `+cmd`, comprovado pelo CompLock usando `+exec suite_dpl`). `[CONFIRMADO EM FONTE]`

### 4.3 Análise de Viabilidade do Otimizador Externo de Topologia de CPU & SO (100% Zero-Injection)

#### A. Degradação Progressiva & Latência Cross-CCD (`#4361`)
A issue [`ValveSoftware/csgo-osx-linux#4361`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361) (março/2026) documenta o colapso progressivo de utilização de GPU em Source 2 (CS2) atribuído a **5 defeitos de Panorama UI** (incluindo *blur* `gaussian()`, travessias de DOM, *event handler/closure leaks* no V8 e texturas sem descarga) **amplificados pela falta de afinidade de threads** em CPUs dual-CCD AMD (`5900X`, `5950X`, `7950X3D`) e híbridas Intel (12ª/13ª+ gen) `[CONFIRMADO EM FONTE]`. A issue cita **79–80 ns** de latência cross-CCD via Infinity Fabric vs **15–19 ns** intra-CCD (~5,3× penalidade) `[CONFIRMADO EM FONTE]`. Nos comentários da própria `#4361`:
- Os mesmos sintomas de degradação após partidas longas e picos de UI Panorama são reportados no **Deadlock** ([`threads/612`](https://forums.playdeadlock.com/threads/large-fps-drop-when-in-game-ui-is-visible.612/), [`threads/34405`](https://forums.playdeadlock.com/threads/fps-drop-after-long-play-time.34405/), [`threads/111816`](https://forums.playdeadlock.com/threads/vram-memory-leak.111816/)), alinhados ao ganho de **+7,9% avg / +8,1% 1% low** do `HUD++` no benchmark CompLock `[CONFIRMADO EM FONTE]`.
- **Nuance honesta:** Um comentarista em `#4361` testou trocar `gaussian()` por `mipmapgaussian()` no CS2 e não mediu ganho de FPS (enquanto desligar o HUD deu +20%), e máquinas single-CCD (`7800X3D`) ainda sofrem degradação por acúmulo de heap V8 `[CONFIRMADO EM FONTE]`. Portanto, afinidade de CPU **mitiga o amplificador cross-CCD**, mas **não elimina sozinha** o *memory/GC leak* do Panorama após 25–45 min no Perfil C!

#### B. Detecção de Topologia Win32 (`GetLogicalProcessorInformationEx`)
Via [`GetLogicalProcessorInformationEx`](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getlogicalprocessorinformationex) `[CONFIRMADO EM FONTE]`:
- `RelationCache` (`Level == 3`) → agrupa núcleos lógicos que compartilham o mesmo **L3 cache (CCD/CCX)**; em CPUs **AMD X3D dual-CCD** (ex.: `7900X3D`/`7950X3D`/`9950X3D`), o CCD com 3D V-Cache possui **`Cache.Size` muito maior** (`96 MiB` vs `32 MiB`) — detecção 100% determinística sem lista hardcoded de modelos! `[HIPÓTESE A VALIDAR IN-GAME]` (comportamento reportado no hardware X3D).
- `RelationProcessorCore` → lê `EfficiencyClass` (em Intel híbrido 12ª–15ª gen: valor **maior = P-core**, menor = E-core) e `Flags == LTP_PC_SMT` (mapeia pares SMT para evitar colocar `Main` e `Render` no mesmo núcleo físico). `[CONFIRMADO EM FONTE]` (spec Win32).
- `RelationProcessorDie` / `RelationNumaNode` → fallback para CPUs servidor/HEDT/multi-socket.

#### C. Identificação Externa de Threads Críticas (Sem DLL Injection)
Na arquitetura Source 2 (também refletida no [`deadlock-gsi-dev`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/hooks-and-panorama.md)), há três classes quentes:
1. **Main / Game Window Thread:** Identificável 100% externamente via `EnumWindows` + `GetWindowThreadProcessId` filtrando a janela principal do `deadlock.exe` (visível, classe SDL/Source 2) — exatamente como `FindGameThread()` sem precisar do hook `WH_GETMESSAGE`. `[CONFIRMADO EM FONTE]` (conceito Win32 + referência `hooks-and-panorama.md`).
2. **Threads de Render (`d3d11.dll`, `dxgi.dll`, `vulkan-1.dll`, driver ICD) e Panorama/V8 (`panorama.dll` / `v8.dll`):** Heurística externa combinando:
   - `GetThreadDescription` (se a engine/driver nomear threads — ex.: `MainThrd`, `RenderThread`, `JobSystem`, etc.);
   - `NtQueryInformationThread(ThreadQuerySetWin32StartAddress)` cruzado com `EnumProcessModulesEx` / `GetModuleInformation` (apenas base/tamanho de DLLs mapeadas — **sem** ler memória do jogo);
   - Amostragem diferencial de `GetThreadTimes` (tempo de CPU em janelas de `1 s` durante partida ativa — threads que consomem >15% de um core e fazem *context switches* correlacionados com o `present`). `[HIPÓTESE A VALIDAR IN-GAME]` — verificar se `OpenThread(THREAD_SET_LIMITED_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION)` sofre qualquer restrição em `deadlock.exe`.
3. **Aplicação via [`SetThreadSelectedCpuSets`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setthreadselectedcpusets) (preferida) vs `SetThreadAffinityMask`:**
   - `SetThreadSelectedCpuSets` usa *CPU Set IDs* (`GetSystemCpuSetInformation`), funciona além de 64 threads lógicos e **sobrepõe a afinidade default do processo** agindo como *soft/strong placement* que evita *hangs* quando todas as threads tentam saturar poucos núcleos `[CONFIRMADO EM FONTE]` (Microsoft Learn).
   - **Estratégia por topologia:**
     - *AMD Dual-CCD / X3D:* `Main` + `Render` + `Panorama` no CCD0 (ou CCD de maior L3 / V-Cache), idealmente em **núcleos físicos distintos** (evitando irmão SMT entre `Main` e `Render`); threads de áudio/workers secundários podem permanecer no mesmo CCD (se ≥ 8 cores) ou transbordar para CCD1 caso o CCD0 sature.
     - *Intel Híbrido (P+E):* `Main` + `Render` + `Panorama` + `Audio` nos **P-cores**; `JobSystem`/download/background nos **E-cores** apenas se o escalonador nativo (`Intel Thread Director`) mostrar queda de *1% low*.
     - *Perfil B (≤ 4 núcleos físicos, CCD único):* **NÃO** restringir afinidade! Apenas elevar `Main`+`Render` sem SMT contention (se aplicável) — restringir em quad-core **piora** os *1% lows*.

#### D. Avaliação Técnica de APIs de SO (Ganhos vs Riscos)
| Mecanismo | API / Detalhe Técnico | Perfil Alvo | Ganho Esperado | Risco / Ressalva | Classificação |
| :--- | :--- | :---: | :--- | :--- | :--- |
| **Desativar EcoQoS / Power Throttling** | [`SetProcessInformation`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setprocessinformation) com [`PROCESS_POWER_THROTTLING_EXECUTION_SPEED`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/ns-processthreadsapi-process_power_throttling_state) (`StateMask = 0`) + desativar `PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION` | B, C (notebooks e Win11) | Evita queda de clock/migração p/ E-cores quando janela é parcialmente ocluída/overlay aberto | Leve aumento de consumo em bateria; sempre reverter ou só aplicar com jogo em AC/ativo | `[CONFIRMADO EM FONTE]` (Microsoft Learn); ganho `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Timer Resolution (escopo processo)** | `NtSetTimerResolution(5000, TRUE, &cur)` (`0.5 ms`) dentro de um *companion* (ou aviso de `Win11 22H2+`): **atenção!** segundo Microsoft Learn, no Win11 se a janela fica minimizada/ocluída o SO pode ignorar o pedido; *requests* em processo externo **não** afetam automaticamente `deadlock.exe` sem `GlobalTimerResolutionRequests = 1` (usado por [`RobRun-LatencyTimerTuner`](https://github.com/MotormanShack/RobRun-LatencyTimerTuner))! | B, C | Reduz *jitter* de `Sleep(1)`/`WaitForSingleObject` de `15.6 ms` para `~0.5–1.0 ms` | Em Win11 padrão (`GlobalTimerResolutionRequests=0`), chamar `NtSetTimerResolution` só no `DeadlockOPI.exe` **pode ser placebo**! Aumenta interrupções/consumo | `[CONFIRMADO EM FONTE]` (doc Win11); impacto real `[HIPÓTESE A VALIDAR IN-GAME]` |
| **MMCSS (`"Games"`)** | [`AvSetMmThreadCharacteristicsW(L"Games", &idx)`](https://learn.microsoft.com/en-us/windows/win32/api/avrt/nf-avrt-avsetmmthreadcharacteristicsw) **só funciona na thread chamadora (*calling thread*)**! | — | **Inviável em Zero-Injection** sem injetar código no `deadlock.exe`! | Única ação externa possível é **auditar** (somente leitura) `HKLM\...\Multimedia\SystemProfile\Tasks\Games` — não modificar registro silenciosamente | `[CONFIRMADO EM FONTE]` (Microsoft Learn — *calling thread*!) |
| **Prioridade de Processo / GPU** | `SetPriorityClass(ABOVE_NORMAL_PRIORITY_CLASS)` (Conservadora) vs `HIGH_PRIORITY_CLASS` (Agressiva). Não usar `REALTIME`. Para GPU priority (`D3DKMTSetProcessSchedulingPriorityClass`) — API não-documentada/frágil em WDDM | B, C | Reduz preempção por browsers/Discord em CPU fraca (Perfil B) | `HIGH` pode causar *starvation* de mouse/áudio USB em 2c/4t; `ABOVE_NORMAL` é seguro | `[CONFIRMADO EM FONTE]` (Win32); GPU priority `[HIPÓTESE A VALIDAR IN-GAME]` |
| **Gestão de Shader Cache** | Diretórios reais no Windows ([Lumin Tweaks](https://lumintweaks.com/guides/shader-cache-stutter), [rTS Wiki](https://rtech.support/guides/clearing-shader-cache/)): `%LOCALAPPDATA%\D3DSCache`, `%LOCALAPPDATA%\NVIDIA\DXCache` & `GLCache`, `%LOCALAPPDATA%\AMD\DxCache`/`DxcCache`/`VkCache`, `%USERPROFILE%\AppData\LocalLow\Intel\ShaderCache` + Steam `steamapps\shadercache\1422450` (Fossilize/Vulkan) | A, B, C | Limpeza **somente após corrupção/update de driver** evita crashes; **não** limpar antes de toda partida (causa stutter de recompilação!) | Limpeza indevida **piora** *1% low* nas primeiras 2–3 partidas | `[CONFIRMADO EM FONTE]` |

#### E. Seletor Automático de Backend (`-dx11` vs `-vulkan` vs `DXVK-Windows`)
Evidências reais coletadas em 2025–2026:
- **Intel Arc (A-series / B-series):** Crashes persistentes **`VK_ERROR_DEVICE_LOST`** em `-vulkan` ao entrar no Hideout/transição ([Intel Community `143964`](https://community.intel.com/t/intel-arc-a770-vk-error-device-lost-in-deadlock-vulkan-city-never-sleeps-hideout-crash/143964), [`143999`](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999), out/2026); `-dx11` roda estável → **Regra automática: forçar `-dx11`** quando `VendorId == 0x8086` (Intel Arc/Xe) até que driver >= versão corrigida seja validada. `[CONFIRMADO EM FONTE]`
- **AMD legado / Boot Camp (`amdvlk64.dll`):** `deadlock.exe` sonda o Vulkan loader **mesmo com `-dx11`**, causando crash no logo da Valve em drivers antigos ([`r/DeadlockGame/comments/1yh35m2`](https://www.reddit.com/r/DeadlockGame/comments/1yh35m2/psa_bug_report_deadlock_crashing_after_valve_logo/), dez/2026) → **Regra automática:** detectar crash dump com `amdvlk64.dll` ou driver AMD legado e passar `VK_ICD_FILENAMES=none` **escopado apenas no processo filho** + `-dx11` (nunca poluir variáveis globais do Windows sem permissão!). `[CONFIRMADO EM FONTE]`
- **NVIDIA (Turing+ / RTX 20/30/40/50) & AMD RDNA2–4 modernos:** Em Source 2 no Windows, `-dx11` costuma oferecer média ligeiramente superior em algumas builds (ex.: benchmark CS2 ago/2026: `907` vs `819` FPS em DX11 vs Vulkan — [`r/GlobalOffensive/comments/1w19ubx`](https://www.reddit.com/r/GlobalOffensive/comments/1w19ubx/benchmarking_dx11_vs_vulkan_performance_august_28/)), enquanto Vulkan reduz *shader stutter* após pré-cache em GPUs AMD recentes e elimina certos crashes específicos de DX11 ([Deadlock forums `75769`](https://forums.playdeadlock.com/threads/crashing-to-desktop-constantly-since-latest-update.75769/) / [NVIDIA Linux `615`](https://forums.developer.nvidia.com/t/615-release-feedback-discussion/382815?page=11)). → **Regra:** Default `-dx11` no Windows; oferecer **A/B Assistido `-vulkan`** com fallback automático para `-dx11` caso detecte crash no boot/Hideout. `[HIPÓTESE A VALIDAR IN-GAME]` (comparativo Deadlock Windows build `6965`).
- **DXVK-Windows:** **Desabilitado / Fora da Camada 0/1** pelo risco de integridade/VAC em multiplayer Windows ([`143999`](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999)). `[CONFIRMADO EM FONTE]`

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

### 5.1 Impacto Estimado por Perfil & Presets Concretos
> *Nota de transparência:* Os ganhos percentuais em Perfis A/B/C para Windows build `6965` são `[HIPÓTESE A VALIDAR IN-GAME]`, calibrados qualitativamente a partir do único benchmark público determinístico (CompLock build `6861` Linux: `+16,3%` avg / `+14,3%` 1% low apenas de `gameinfo.gi`).

| Estratégia | Perfil A (iGPU / 2–4 GB VRAM) | Perfil B (CPU antiga / DDR3–4) | Perfil C (6v6 1% low / 25–45 min) | Risco Matchmaking / VAC |
| :--- | :---: | :---: | :---: | :---: |
| **Patcher 3-Way `gameinfo.gi` + `MCFG` + `VTXT` (Safe)** | **Alto** (VRAM/fillrate: mip bias, pool size, fog/shadow/bloom/SSAO) | **Alto** (CPU: partículas fallback, `cloth`/`boneflex`/`ragdoll`, portrait off, Panorama blur off) | **Médio–Alto** (`1% low` em teamfights: partículas + blur UI + `fps_max` estável) | **Zero** (não toca as 7 seções protegidas; Zero-Injection) |
| **Topologia CPU (`SetThreadSelectedCpuSets`)** | Baixo (normalmente 1 CCD/mobile) | Neutro/Baixo (não restringir ≤4 cores!) | **Alto em dual-CCD/X3D e P+E** (elimina cross-CCD ~79 vs ~15 ns); **Zero** em single-CCD | **Zero** (API Win32 externa) |
| **Desativar EcoQoS + `ABOVE_NORMAL`** | Médio (notebooks iGPU c/ throttling) | **Médio–Alto** (menos preempção por apps de fundo) | **Médio** (reduz *spikes* ao receber notificação/overlay) | **Zero** (API Win32 externa) |
| **`NtSetTimerResolution` (`0.5 ms`)** | Baixo (pior bateria) | Médio (se `GlobalTimerResolutionRequests=1` ativo) | Baixo–Médio (reduz *jitter* de frame capper) | **Zero** |
| **Seletor Backend `-dx11` / `-vulkan`** | **Alto (estabilidade)** (evita crash Intel Arc Vulkan) | Médio (`-dx11` menor RAM em drivers antigos) | Médio (fallback automático se crash/stutter) | **Zero** (`launch options` oficiais) |
| **Edição das 7 seções protegidas (`SceneSystem`, etc.)** | Médio–Alto (potencial) | Baixo | Baixo | **Alto (`UnverifiedPGI`!)** — **Proibido na Camada 0/1** |
| **DXVK-Windows DLL drop** | Médio (Intel Arc/legado) | Baixo | Baixo | **Alto (risco VAC/hash!)** — **Proibido na Camada 0/1** |

### 5.2 Tabelas Concretas de Presets (100% Verificados no Dump `6965`, Zero-Injection & Fair-Play)

**Política de segurança comum a todos os 4 presets:**
- **Zero alterações** em `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer` e `PGIVersion`.
- **Mantém intacto** `FileSystem/UserSettingsPathID "USRLOCAL"` (evita Low Violence) e `Game_UILanguage` / `Game_LowViolence`.
- **Mantém intactos** todos os ConVars stock benéficos (`cl_aggregate_particles "true"`, `r_particle_batch_collections "1"`, `cl_interp_parallel "1"`, `iv_parallel_restore "1"`, `disable_source_soundscape_trace "1"`, `snd_steamaudio_enable_reverb "0"`, `snd_steamaudio_enable_pathing "0"`, `panorama_disable_render_target_cache "0"`, `panorama_skip_composition_layer_content_paint "1"`).
- **Nenhum** ConVar `cheat`, `gameinfo_cannot_override`, ausente no dump `6965` ou que viole a Linha Vermelha de Fair-Play.

| ConVar / Flag | Alvo | Stock (`6965`) | **Competitivo** *(Perfil C / Balanceado)* | **Leve** *(Perfil B / C fraco)* | **Ultra Leve** *(Perfil A 4GB / B antigo)* | **Potato / iGPU** *(Perfil A 2GB / CPU fraca)* |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `r_citadel_shader_quality` | `GI` | `2` | `1` | `0` | `0` | `0` |
| `r_citadel_shadow_quality` | `GI`+`VTXT` | `1` | `1` | `0` | `0` | `0` |
| `r_citadel_distancefield_shadows` | `GI`+`VTXT` | `true` | `true` | `false` | `false` | `false` |
| `lb_enable_shadow_casting` | `GI`+`VTXT` | `true` | `true` | `true` | `false` | `false` |
| `lb_dynamic_shadow_resolution_base` | `GI` | `1024` | `512` | `256` | `128` | `128` |
| `lb_csm_override_staticgeo_cascades` | `GI`+`VTXT` | `false` | `false` | `false` | `true` | `true` |
| `lb_csm_override_staticgeo_cascades_value` | `GI`+`VTXT` | `-1` | `-1` | `-1` | `0` | `0` |
| `lb_sun_csm_size_cull_threshold_texels` | `GI` | `10` | `15` | `20` | `30` | `30` |
| `lb_csm_draw_alpha_tested` | `GI` | `true` | `true` | `false` | `false` | `false` |
| `lb_csm_draw_translucent` | `GI` | `true` | `false` | `false` | `false` | `false` |
| `lb_barnlight_shadowmap_scale` | `GI` | `1` | `1` | `0.5` | `0.5` | `0.5` |
| `r_citadel_ssao_quality` | `GI`+`VTXT` | `3` | `0` | `0` | `0` | `0` |
| `r_citadel_distancefield_ao_quality` | `GI`+`VTXT` | `0` | `0` | `0` | `0` | `0` |
| `r_citadel_fog_quality` | `GI`+`VTXT` | `1` | `0` | `0` | `0` | `0` |
| `volume_fog_width` / `height` / `depth` | `GI`+`VTXT` | `240`/`160`/`128` | `128`/`96`/`64` | `64`/`64`/`48` | `64`/`64`/`48` | `64`/`64`/`48` |
| `r_distancefield_enable` | `GI`+`VTXT` | `true` | `true` | `true` | `false` | `false` |
| `r_draw3dskybox` | `GI` | `true` | `true` | `true` | `false` | `false` |
| `r_citadel_antialiasing` | `GI`+`VTXT` | `1` | `0` | `0` | `0` | `0` |
| `r_effects_bloom` / `r_post_bloom` / `r_depth_of_field` | `GI`+`VTXT` | `true`/`false`/`true` | `false`/`false`/`false` | `false`/`false`/`false` | `false`/`false`/`false` | `false`/`false`/`false` |
| `r_dashboard_render_quality` | `GI`+`VTXT` | `true` | `true` | `false` | `false` | `false` |
| `panorama_disable_blur` | `GI` | `false` | `true` | `true` | `true` | `true` |
| `panorama_disable_box_shadow` | `GI` | `false` | `false` | `false` | `true` | `true` |
| `panorama_allow_transitions` | `GI` | `true` | `true` | `false` | `false` | `false` |
| `citadel_portrait_world_renderer_off` | `GI` | `false` | `false` | `true` | `true` | `true` |
| `citadel_player_model_force_highest_lod` | `GI` | `true` | `true` | `true` | `false` | `false` |
| `sc_clutter_enable` | `GI` | `true` | `true` | `false` | `false` | `false` |
| `sc_instanced_mesh_lod_bias` / `..._shadow` | `GI` | `1.25` / `1.75` | `1.5` / `2.0` | `2.0` / `3.0` | `2.5` / `4.0` | `3.0` / `4.0` |
| `sc_instanced_mesh_size_cull_bias` / `..._shadow` | `GI` | `1.5` / `2` | `1.75` / `2.5` | `2.5` / `3.5` | `3.0` / `4.0` | `3.5` / `5.0` |
| `sc_screen_size_lod_scale_override` | `GI` | `-1` | `-1` | `0.5` | `0.25` | `0.15` |
| `r_size_cull_threshold` | `GI` | `0.8` | `0.8` | `1.0` | `1.4` | `1.8` |
| `cloth_update` / `cloth_sim_on_tick` | `GI` | `true` / `true` | `false` / `false` | `false` / `false` | `false` / `false` | `false` / `false` |
| `cl_particle_fallback_base` / `multiplier` | `GI`+`VTXT` | `0` / `0` | `1` / `2` | `3` / `5` | `5` / `5` | `5` / `10` |
| `cl_particle_sim_fallback_threshold_ms` / `base_mult` | `GI` | `6` / `5` | `4` / `5` | `2` / `8` | `1` / `10` | `1` / `10` |
| `r_particle_max_detail_level` | `GI`+`VTXT` | `3` | `2` | `1` | `0` | `0` |
| `cl_max_particle_pvs_aabb_edge_length` | `GI` | `100` (stock GI) | `100` | `80` | `64` | `50` |
| `r_particle_mixed_resolution_viewstart` | `GI` | `500` | `400` | `250` | `100` | `0` |
| `cl_impacteffects` | `GI` | `true` | `true` | `true` | `false` | `false` |
| `r_character_decal_resolution` | `GI` | `1024` | `512` | `256` | `256` | `256` |
| `r_texture_stream_mip_bias` | `GI`+`VTXT` | `0` | `0` | `1` | `2` | **`4`** *(teto seguro sem mod!)* |
| `r_texture_stream_max_resolution` | `GI` | `2147483647` | `2147483647` | `2048` | `1024` | `512` |
| `r_texture_pool_size` (MB) | `GI` | `1600` | *auto* (`VRAM×0.6`, min `1600`) | `1600` | `1024` | `768` |
| `r_texture_budget_threshold` / `update_period` | `GI` | `0.9` / `0.1` | `0.9` / `0.25` | `0.85` / `0.5` | `0.85` / `0.5` | `0.8` / `0.5` |
| `setting.mat_viewportscale` | `VTXT` | `1.0` | `1.0` | `1.0` | `0.85` | `0.67` *(ou `0.75`)* |
| `r_low_latency` | `GI`+`VTXT` | `1` | `1` (ou `2` NV) | `1` | `1` | `0` *(se iGPU gargalar)* |
| `enable_boneflex` | **`MCFG`** | `true` | `true` | `false` | `false` | `false` |
| `cl_ragdoll_limit` | **`MCFG`** | `20` | `8` | `3` | `0` | `0` |
| `violence_hblood` / `violence_hgibs` / `violence_agibs` | **`MCFG`** | `true` | `true` | `false` | `false` | `false` |
| `citadel_video_preset` | **`MCFG`** | `3` | `0` | `0` | `0` | `0` |
| `fps_max` / `fps_max_ui` | **`MCFG`** | `400` / `120` | `refresh-3` / `60` | `cap estável` / `45` | `60`–`90` / `30` | `60` / `30` |
| `engine_no_focus_sleep` | **`MCFG`** | `20` | `20` | `20` | `20` | `20` |
| `snd_mixahead` | **`MCFG`** | `0.001` | `0.001` | `0.015` | `0.025` | `0.025` |
| `Launch Options` sugeridas | Steam | — | `-novid -nojoy -dx11` | `-novid -nojoy -dx11` | `-novid -nojoy -dx11` | `-novid -nojoy -dx11` |
| `OS Topology` (Opt-in Balanceada) | Win32 | off | `CCD/P-core + NoEcoQoS` | `NoEcoQoS + AboveNormal` | `NoEcoQoS + AboveNormal` | `NoEcoQoS` *(sem affinity em ≤4c)* |

*(Qualquer divergência de tipo ou efeito visual colateral — ex.: `r_particle_max_detail_level 0` ocultando telegraphs, `r_distancefield_enable false` alterando iluminação de área, ou `snd_mixahead 0.025` adicionando latência de áudio — deve ser auditada na Seção 7 antes de promover o preset para padrão.)*

### 5.3 Riscos Principais e Mitigações
1. **ConVar `archive` revertido ou silenciosamente ignorado:** Mitigado roteando automaticamente flags `archive` para `machine_convars.vcfg` com o jogo fechado.
2. **Corrupção de `gameinfo.gi` / erro `"Failed to parse KeyValues"`:** Mitigado por round-trip test do AST, verificação de balanceamento de chaves/aspas e escrita atômica (`*.tmp` → `fsync` → `ReplaceFileW` / `MoveFileExW`) com rollback por SHA-256.
3. **Update da Valve sobrescrevendo configs ou mudando `PGIVersion`:** Mitigado pelo watcher de `appmanifest_1422450.acf` + merge 3-way automático baseado no novo stock.
4. **Reset de `video.txt` ao abrir Settings in-game:** Mitigado não usando `ReadOnly` e exibindo alerta + botão "Reaplicar antes de jogar" (watcher pré-launch).
5. **Over-pinning em CPUs ≤ 4 núcleos ou conflito com driver AMD X3D V-Cache:** Mitigado por detecção de `coreCount`, modo *soft hint* (`SetThreadSelectedCpuSets`) e telemetria antes/depois (reversão com 1 clique se *1% low* cair).

---

## 6. Especificação de Implementação

### 6.1 Arquitetura de Módulos (Core Agnóstico Testável em Linux + Adaptador Win32)

```mermaid
flowchart TD
    UI["Launcher UI / CLI"] --> ORCH["OpiOrchestrator"]
    ORCH --> WATCH["SteamManifestWatcher (appmanifest_1422450.acf)"]
    ORCH --> CAT["ConVarCatalog (DumpSource2 schema + policy)"]
    ORCH --> MERGE["Kv1AstPatcher (3-Way Merge: BASE/TARGET/DESIRED)"]
    ORCH --> TX["TransactionalBackupStore (SHA-256 + atomic replace)"]
    ORCH --> BACK["BackendSelector (DXGI + mdmp crash rules)"]
    ORCH --> SHADER["ShaderCacheManager (DX/VK/Steam Fossilize)"]
    ORCH --> OSOPT["OsTopologyOptimizer (Win32 Zero-Injection)"]

    MERGE --> GI["gameinfo.gi (ConVars/SearchPaths safe)"]
    MERGE --> MCFG["machine_convars.vcfg (archive ConVars)"]
    MERGE --> VTXT["video.txt (setting.* + VendorID/DeviceID)"]
    MERGE --> AEX["deadlock_opi.cfg (+exec opcional)"]

    OSOPT --> TOPO["CpuTopologyProbe (GetLogicalProcessorInformationEx)"]
    OSOPT --> THR["ThreadClassifier (EnumWindows + StartAddr + CPU%)"]
    OSOPT --> APPLY["Affinity/QoS/Timer (CpuSets + EcoQoS + NtSetTimerRes)"]
    TX --> GI
    TX --> MCFG
    TX --> VTXT
```

### 6.2 Especificação do Patcher Semântico 3-Way (AST KV1)
1. **Lexer / Parser com Preservação de Trivia (CST/AST lossless):**
   - Cada nó armazena `leading_trivia` (espaços, tabs, newlines, comentários `//...`), `key_token` (com ou sem aspas originais), `separator_trivia`, `value` (`Scalar` | `Block`), `trailing_trivia`, e `duplicate_index` (chave repetida em ordem, ex.: múltiplos `Game` em `SearchPaths` ou `snd_steamaudio_enable_pathing` duplicado).
   - **Round-trip invariant:** `Serialize(Parse(bytes)) === bytes` byte-a-byte quando nenhuma mutação é aplicada.
   - Suporta blocos aninhados em `ConVars` (`rate { min / default / max }`, `speaker_config`, `voice_always_sample_mic`). Caso um preset peça mutação escalar sobre chave que virou bloco aninhado na Valve, o patcher **rejeita com warning** em vez de corromper a estrutura.
2. **Algoritmo de Merge 3-Way:**
   - Entradas: `BASE` (último `gameinfo.gi` stock ou último estado gravado pelo OPI), `TARGET` (arquivo real atual em disco — pode conter novas chaves de patch da Valve e mods em `SearchPaths`), `DESIRED` (delta do preset filtrado pelo `ConVarCatalog`).
   - **Regras:**
     - Seção protegida (`Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer`, `PGIVersion`, `ResourceCompiler`, `BakedLighting`): **sempre herda `TARGET` intacto**.
     - `FileSystem/SearchPaths`: **sempre preserva** entradas de mods existentes do usuário (`citadel/addons`, `citadel/grimoire`, `Game_UILanguage`, `Game_LowViolence`). Se detectar `Game citadel/addons` sem `Mod citadel` / `Write citadel`, alerta o usuário e oferece auto-correção.
     - `FileSystem/UserSettingsPathID`: **nunca remove/comenta**. Se já estiver comentado por config comunitária anterior, oferece restaurar `"USRLOCAL"` para corrigir o bug de Low Violence.
     - `ConVars`: para cada chave `(k, v_desired)` em `DESIRED`:
       - Valida contra `ConVarCatalog`: rejeita `missing`, `cheat`, `gameinfo_cannot_override`, `policy_blocked` (Fair-Play) e faz *clamp* `[min, max]` / verificação de tipo (`bool`/`int`/`float`).
       - Roteia `archive` → `machine_convars.vcfg`, `setting.*` → `video.txt`, demais válidas → `gameinfo.gi/ConVars` (sempre mantendo `deadlock.exe` **fechado** antes de gravar!).
       - Novas chaves adicionadas pela Valve em `TARGET` (que não existiam em `BASE`) são **preservadas**.
       - Bloco gerenciado delimitado por comentários opcionais apenas para novas chaves inseridas, com idempotência garantida.

### 6.3 Estruturas de Dados & Schemas (JSON / Contratos C++20 ou Rust)

#### Schema 1: `ConVarCatalogEntry` (gerado offline a partir de `DumpSource2/convars.txt` + `fairplay_policy.json`)
```json
{
  "schema_version": 1,
  "game_build": { "client_version": 6965, "source_revision": 11368517, "date": "2026-12-25" },
  "name": "r_texture_stream_mip_bias",
  "value_type": "float",
  "default_value": "0",
  "min_value": 0,
  "max_value": 8,
  "safe_max_without_vpk": 4,
  "flags": ["developmentonly", "defensive"],
  "target_files": ["gameinfo.gi", "video.txt"],
  "fairplay_class": "SAFE",
  "validation_status": "CONFIRMED_IN_DUMP"
}
```

#### Schema 2: `BackupTransactionManifest` (rollback atômico por SHA-256)
```json
{
  "tx_id": "2026-12-27T09-00-00Z_ultra_leve",
  "steam_app_id": 1422450,
  "appmanifest_buildid": "26147187",
  "appmanifest_state_flags": 4,
  "stock_pgi_version": "48C04ECAFC6448F8D3F41F0AA3A15D065501751CF45FBE32DF6CB951BC4F7F6E",
  "files": [
    {
      "role": "gameinfo.gi",
      "path": "...\\Deadlock\\game\\citadel\\gameinfo.gi",
      "backup_blob": "backups/<sha256_before>.bak",
      "sha256_before": "...",
      "sha256_after": "...",
      "size_after": 19420
    },
    {
      "role": "machine_convars.vcfg",
      "path": "...\\Steam\\userdata\\<steamID3>\\1422450\\local\\cfg\\machine_convars.vcfg",
      "backup_blob": "backups/<sha256_before>.bak",
      "sha256_before": "...",
      "sha256_after": "..."
    },
    {
      "role": "video.txt",
      "path": "...\\Steam\\userdata\\<steamID3>\\1422450\\local\\cfg\\video.txt",
      "backup_blob": "backups/<sha256_before>.bak",
      "sha256_before": "...",
      "sha256_after": "..."
    }
  ],
  "state": "COMMITTED"
}
```

#### Schema 3: `CpuTopologySnapshot` & `OsTuningPlan`
```json
{
  "vendor": "AuthenticAMD",
  "logical_count": 32,
  "physical_count": 16,
  "is_hybrid_p_e": false,
  "ccds": [
    { "id": 0, "l3_bytes": 100663296, "is_vcache_preferred": true, "physical_cores": [0,1,2,3,4,5,6,7], "cpu_set_ids": [256,257,258,259,260,261,262,263,264,265,266,267,268,269,270,271] },
    { "id": 1, "l3_bytes": 33554432,  "is_vcache_preferred": false, "physical_cores": [8,9,10,11,12,13,14,15], "cpu_set_ids": [272,273,274,275,276,277,278,279,280,281,282,283,284,285,286,287] }
  ],
  "plan": {
    "mode": "BALANCED_SOFT_CPUSETS",
    "critical_threads_target_cpu_sets": [256, 258, 260, 262, 264, 266, 268, 270],
    "disable_eco_qos": true,
    "priority_class": "ABOVE_NORMAL",
    "timer_resolution_100ns": 5000,
    "backend_flag": "-dx11",
    "env_overrides_child": { "VK_ICD_FILENAMES": null }
  }
}
```

### 6.4 Fluxo de Execução e Detecção Automática de Patch (`appmanifest_1422450.acf`)
1. **Descoberta Steam:** Lê `Steam/steamapps/libraryfolders.vdf` (KV1) e localiza `steamapps/appmanifest_1422450.acf` + `userdata/<steamID3>/1422450/local/cfg/`.
2. **Gate de estado ACF:** Só permite escrita quando **`StateFlags == "4"`** (`FullyInstalled` — formato padrão confirmado em guias Steam ACF, ex.: [`3517757180`](https://steamcommunity.com/sharedfiles/filedetails/?id=3517757180)) e `deadlock.exe` não está em execução (verificação por `CreateToolhelp32Snapshot` + tentativa de lock exclusivo).
3. **Detecção de Update:** Compara `buildid` do `.acf` e `PGIVersion`/SHA-256 do `gameinfo.gi` atual com o último `BackupTransactionManifest`.
   - Se `buildid` mudou **ou** `sha256_current != sha256_after`: estado `PATCH_DETECTED` → **arquiva** o novo arquivo como novo `BASE`, revalida o preset contra o catálogo atualizado (se disponível), executa **3-way merge** sobre o novo `TARGET` e exibe diff resumido ao usuário antes de gravar.
4. **Commit Transacional:** Verifica round-trip AST + balanceamento de chaves → grava backups verificados por SHA-256 → grava `*.tmp` + `fsync` → atomic swap → registra `state: "COMMITTED"`. Em qualquer falha, reverte todos os arquivos da transação (`state: "ROLLED_BACK"`).
5. **Loop do Otimizador Externo (enquanto `deadlock.exe` roda):** Aplica `EcoQoS=OFF` e `ABOVE_NORMAL` → aguarda janela principal + 10 s → amostra topologia/threads por 5 s → aplica `SetThreadSelectedCpuSets` nas threads críticas → monitora a cada 5 s apenas se o jogo continua vivo; ao encerrar, libera handles e restaura `NtSetTimerResolution`.

### 6.5 Estratégia de Testes Offline (Linux) + Validação Windows
**Executáveis 100% em Linux (CI sem `deadlock.exe`):**
1. **Round-trip KV1 CST:** Parse → serialize de `gameinfo.gi` stock (`678` linhas), `Sqooky` (`1.506`), `OptiLock` (`1.215`), `machine_convars.vcfg` e `video.txt` sintéticos → assert `output == input` byte-a-byte (incluindo blocos aninhados `rate`/`speaker_config`, comentários inline e chaves duplicadas!).
2. **Testes 3-Way Merge:** Simular patch da Valve (bump `PGIVersion`, nova chave em `SceneSystem`, novo ConVar em `ConVars`, remoção de ConVar legado) + mod de usuário em `SearchPaths` (`citadel/addons` + `Mod` + `Write` + `Game_UILanguage`) → assert que seções protegidas e mods são 100% preservados, `UserSettingsPathID` nunca é removido e apenas ConVars válidos são alterados.
3. **Testes de Política & Roteamento:** Injetar propositalmente `r_farz 2000`, `fog_enable 0`, `r_drawparticles 0`, `dsd_slow_cpu`, `r_texture_stream_mip_bias 8`, `volume_fog_width 0`, `enable_boneflex false` → assert bloqueio/descarte/clamp e roteamento de `enable_boneflex` exclusivamente para `machine_convars.vcfg`.
4. **Testes do Watcher ACF & Rollback:** Fixtures de `appmanifest_1422450.acf` com `StateFlags` `"4"` (ok), `"6"`/`"1026"` (update pendente → bloqueia escrita), mudança de `buildid` (dispara rebase), e falha simulada de I/O no 2º arquivo (garante rollback byte-a-byte do 1º).
5. **Testes Unitários de `CpuTopologyProbe` (dados sintéticos):** Passar buffers `SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX` simulados de: (a) Ryzen 9 7950X3D (CCD0 96 MiB + CCD1 32 MiB), (b) Intel i7-13700K (8P+8E), (c) Intel i5-7400 (4c/4t — Perfil B, assert **não** aplica affinity pinning).
6. **Testes de `BackendSelector`:** Vendor/DeviceID mockados (Intel Arc A770 → `-dx11`; AMD legado + minidump contendo `amdvlk64.dll` → `-dx11` + `VK_ICD_FILENAMES=none`; RTX 3060 → `-dx11` + A/B `-vulkan`).

**Validação Windows (Real):** Compilação MSVC/Rust x64 + smoke tests read-only de `GetLogicalProcessorInformationEx`, `OpenThread(THREAD_SET_LIMITED_INFORMATION)` sobre `deadlock.exe`, e bateria da Seção 7.

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

> Todos os experimentos devem rodar em **replay determinístico 6v6** (mesmo método ABBA do CompLock: 5 teamfights, 15 s warm-up, 30 s captura via PresentMon / CapFrameX, ≥ 3 rodadas por configuração, com intervalo de confiança 95%).

| ID | Pergunta / Hipótese a Validar | Configuração de Teste | Métricas de Sucesso / Critério de Aceite |
| :--- | :--- | :--- | :--- |
| **EXP-01** | Quais ConVars `developmentonly` de fato aplicam via `gameinfo.gi/ConVars` vs `autoexec.cfg` na build `6965`? (E por que `r_farz`/`r_size_cull_threshold_shadow` marcados `cheat` aplicaram na `6819` em `#102`?) | Inspecionar valor efetivo via console/VConsole após boot limpo com cada preset | Tabela real `efetivo == desejado` por ConVar; remover do preset qualquer no-op |
| **EXP-02** | Quais mutações dentro das 7 seções protegidas (`Engine2`..`WorldRenderer`) realmente disparam `Citadel_StartMatchmaking_UnverifiedPGI` vs são toleradas? | Teste controlado em fila/party com 1 seção mutada por vez (nunca em produção sem aviso) | Confirmação binária por seção; manter Camada 0/1 restrita a `ConVars`/`FileSystem` |
| **EXP-03** | **Legibilidade Competitiva & Bugs Visuais:** `r_texture_stream_mip_bias 4`, `r_particle_max_detail_level 0`, `r_distancefield_enable false`, `panorama_disable_box_shadow true` e `cl_particle_fallback_base 5` quebram luzes (*Sinner's Sacrifice*), *telegraphs* ou *hitmarker*? | Captura lado-a-lado (Hideout + Sinner's + teamfight 6v6) nos 4 presets | Zero perda de *telegraph* crítico; confirmar teto exato de `mip_bias` sem VPK mod |
| **EXP-04** | **Delta Real nos 3 Perfis (A/B/C):** Qual o ganho real de cada preset (Stock vs Competitivo vs Leve vs Ultra Leve vs Potato) em hardware real? | **A:** iGPU Vega/Iris Xe ou GTX 1050 2GB; **B:** i5 4c/4t DDR3/4; **C:** PC médio 60+ min | FPS médio, `1% low`, `0.1% low`, p99 frametime (ms) e pico de VRAM (`Dedicated` / `Shared`) |
| **EXP-05** | **Topologia CPU (`SetThreadSelectedCpuSets` vs Stock):** Identificação externa de `Main` + `Render` + `Panorama` funciona sem `ACCESS_DENIED` e reduz *1% low* em dual-CCD/X3D e Intel P+E? | Ryzen 9 `5900X`/`7950X3D` + Intel `13700K`/`14700K` + Quad-core (controle negativo) | Ganho estatístico `1% low` > +3% (dual-CCD/híbrido) e nenhuma regressão no quad-core |
| **EXP-06** | **EcoQoS / `NtSetTimerResolution` (Win11 23H2/24H2/25H2):** Há ganho mensurável de frametime pacing sem `GlobalTimerResolutionRequests=1`? E com ele ligado? | Comparar Stock vs EcoQoS off vs EcoQoS off + TimerRes (local vs global) com PresentMon | Variância de *FrameTime* / *BusyWait* e temperatura/consumo em notebook |
| **EXP-07** | **Seletor `-dx11` vs `-vulkan` no Windows (`6965`):** Qual backend entrega melhor `1% low` e menos shader stutter por vendor (NVIDIA Turing+, AMD RDNA2–4, Intel Arc)? | 3 rodadas a frio (cache limpo) + 3 a quente (cache aquecido) por GPU | Matriz de decisão empírica vendor/geração/driver para o `BackendSelector` |
| **EXP-08** | **Degradação 25–45 min (Perfil C):** Quanto da queda pós-30 min no Deadlock vem de Panorama/V8 (como em `#4361`) vs VRAM thrashing vs thermal throttling? | Sessão contínua de 45 min medindo RAM/VRAM/GPU util%/CPU% + `panorama_disable_blur 1` vs `0` | Separar efeito de `gameinfo.gi` / topologia CPU vs necessidade de investigação de mitigação Panorama adicional |
| **EXP-09** | **Enum exato de `r_citadel_upscaling` / `r_citadel_antialiasing` e `r_texture_pool_size`:** Mapear os valores inteiros (`0..N`) e validar `r_texture_pool_size 768` em 2 GB VRAM / `1024` em 4 GB VRAM. | Alternar opções in-game e inspecionar diff gerado em `video.txt` e `machine_convars.vcfg` | Documentar enum oficial no `ConVarCatalog` sem suposições |

---

## Referências Verificadas
- [`SteamTracking/GameTracking-Deadlock` (`7710b45d`, `2026-12-25`)](https://github.com/SteamTracking/GameTracking-Deadlock/blob/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi) — `gameinfo.gi`, `steam.inf`, `DumpSource2/convars.txt`, `machine_convars_default.vcfg`, `citadel_main_english.txt`.
- [`Sqooky/Sqooky-configs-or-Optimizationlock` (`23582523`, `2026-12-14`)](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock) — incluindo [`issue #102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102), [`gameinfo_updater.py`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/auto%20updater/gameinfo_updater.py) e [`launch_options.txt`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/blob/main/launch_options.txt).
- [`dacooderr/OptiLock` (`906dacfa`, `2026-11-14`)](https://github.com/dacooderr/OptiLock) — presets `gameinfo.gi`, `video.txt` e README.
- [`CompLock Benchmarks` (`deadlockconfig.com`, build `6861`)](https://deadlockconfig.com/docs/benchmarks/).
- [`baxter-society/shiv` (`docs/comparison.md`)](https://github.com/baxter-society/shiv/blob/main/docs/comparison.md).
- [`SteamDB — How to install skins in Deadlock`](https://steamdb.com/en/deadlock/how-to-install-skins).
- [`ValveSoftware/csgo-osx-linux#4361`](https://github.com/ValveSoftware/csgo-osx-linux/issues/4361) (e threads Deadlock [`612`](https://forums.playdeadlock.com/threads/large-fps-drop-when-in-game-ui-is-visible.612/), [`34405`](https://forums.playdeadlock.com/threads/fps-drop-after-long-play-time.34405/), [`111816`](https://forums.playdeadlock.com/threads/vram-memory-leak.111816/)).
- [`Intel Community — Arc A770 VK_ERROR_DEVICE_LOST`](https://community.intel.com/t/intel-arc-a770-vk-error-device-lost-in-deadlock-vulkan-city-never-sleeps-hideout-crash/143964) e [`Vulkan startup / DXVK VAC warning`](https://community-qa.intel.com/t/deadlock-crashing-on-vulkan-start-up/143999).
- [`Reddit — AMD Boot Camp amdvlk64.dll crash & VK_ICD_FILENAMES=none`](https://www.reddit.com/r/DeadlockGame/comments/1yh35m2/psa_bug_report_deadlock_crashing_after_valve_logo/).
- [`Reddit — video.txt resets on opening Settings`](https://www.reddit.com/r/DeadlockTheGame/comments/1wzl8q1/custom_videotxt_resets_every_time_i_open_settings/) e [`SearchPaths breaking hero fonts`](https://www.reddit.com/r/DeadlockTheGame/comments/1wyqf9e/how_to_i_fix_this_name_of_the_characters_without/).
- [`Reddit — CS2 DX11 vs Vulkan Aug 2026`](https://www.reddit.com/r/GlobalOffensive/comments/1w19ubx/benchmarking_dx11_vs_vulkan_performance_august_28/).
- Microsoft Learn: [`GetLogicalProcessorInformationEx`](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getlogicalprocessorinformationex), [`SetThreadSelectedCpuSets`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setthreadselectedcpusets), [`SetProcessInformation`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setprocessinformation), [`PROCESS_POWER_THROTTLING_STATE`](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/ns-processthreadsapi-process_power_throttling_state), [`AvSetMmThreadCharacteristicsW`](https://learn.microsoft.com/en-us/windows/win32/api/avrt/nf-avrt-avsetmmthreadcharacteristicsw).
- Shader Cache paths: [`Lumin Tweaks`](https://lumintweaks.com/guides/shader-cache-stutter), [`rTS Wiki`](https://rtech.support/guides/clearing-shader-cache/), [`MotormanShack/RobRun-LatencyTimerTuner`](https://github.com/MotormanShack/RobRun-LatencyTimerTuner).
- Contexto interno: [`SKILL.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md) e [`hooks-and-panorama.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/hooks-and-panorama.md).
