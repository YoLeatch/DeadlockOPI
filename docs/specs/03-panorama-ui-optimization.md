# 03 — Otimização da Panorama UI no Deadlock (`DeadlockOPI.exe`)

> **Escopo:** Especificação técnica e pesquisa de engenharia reversa/evidências (sem código de aplicação)  
> **Alvo:** Deadlock (`citadel`, Source 2 / Windows x64) — `panorama.dll`, `client.dll`, `pak01_dir.vpk`  
> **Referência local base:** `context/deadlock-gsi-dev/SKILL.md` e `context/deadlock-gsi-dev/references/hooks-and-panorama.md`  
> **Data da pesquisa:** Dezembro de 2026  

**Legenda obrigatória de evidências:**
- `[CONFIRMADO EM FONTE]` — fato verificado diretamente em código-fonte, issue, dump ou documentação pública citada com URL exata (ou nos arquivos de contexto locais fornecidos).
- `[HIPÓTESE A VALIDAR IN-GAME]` — inferência técnica, comportamento de runtime, ou ganho de performance que ainda exige medição controlada no Deadlock real em Windows.

**Perfis de hardware de referência (PC fraco):**
- **Perfil A:** iGPU ou GPU dedicada com pouca VRAM (2–4 GB), fortemente limitada por largura de banda de memória, fillrate de pós-processamento/blend e pressão de texture pool.
- **Perfil B:** CPU antiga / poucos núcleos (2c/4t–4c/8t) / cache L3 pequeno / RAM DDR3–DDR4 lenta, limitada por custo single-thread de layout/style invalidation e contenção de cache.
- **Perfil C:** PC médio sofrendo quedas severas de *1% low* / picos de frametime em teamfights 6v6 e degradação progressiva após 25–45 min de sessão contínua.

---

## 1. Resumo Executivo & Hipótese Central

A comunidade de Source 2 (em especial após a issue `ValveSoftware/csgo-osx-linux#4361` no CS2 e relatos nos fóruns do Deadlock) aponta a **Panorama UI** como uma fonte relevante de overhead de renderização e *CPU stalls*. No entanto, **auditar os arquivos reais do Deadlock em `SteamTracking/GameTracking-Deadlock` revela um quadro radicalmente diferente do CS2**:

1. **A maior parte dos defeitos JavaScript/V8 da issue `#4361` (CS2) NÃO se transfere diretamente para o HUD em partida do Deadlock.** Enquanto o CS2 possui dezenas de scripts `.js` ativos em gameplay (ex.: `scoreboard.js`, `hudwinpanel.js`, `mainmenu.js`), a árvore `panorama/scripts/` do Deadlock contém apenas `async.js` e 5 arquivos em `post_game/` (`citadel_db_page_post_game_new.js` e afins), com **0 ocorrências** de `FindChildTraverse` e **1 ocorrência** de `RegisterForUnhandledEvent` (justamente o helper `Async.UnhandledEvent` em `async.js`, que já chama `UnregisterForUnhandledEvent`) `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/tree/master/game/citadel/pak01_dir/panorama/scripts]`. O custo de HUD do Deadlock está concentrado majoritariamente em **C++ nativo + CSS/XML** (287 arquivos `.css` e 309 `.xml` na árvore rastreada) `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/tree/master/game/citadel/pak01_dir/panorama]`.
2. **Os defeitos de CSS e pós-processamento existem, mas sua eficácia real exige validação cética.** O Deadlock **repete literalmente** o padrão `@define` do CS2 em `citadel_base_styles.css`: linha 97 define `@define ingameHudBlur: gaussian(2,2,2);`, enquanto a linha 98 usa `@define menuBlur: mipmapgaussian( 4, 4, 4);` `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/pak01_dir/panorama/styles/citadel_base_styles.css]`. Porém, no próprio debate da issue `#4361`, testadores (`thouravi` e `Angel-foxxo`) e o autor (`Pulcomaru`) reconheceram que trocar `gaussian()` por `mipmapgaussian()` **não trouxe ganho mensurável de FPS no CS2**, e `Angel-foxxo` explicou que o blur é computado em post-processing e amostrado pela Panorama `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4068762770]`.
3. **A verdadeira causa-raiz encontrada pelo autor após abandonar a `#4361` foi a `#4365` (loop infinito de `PanelInvalidation`).** Em vez de vazamentos em JS, `Pulcomaru` instrumentou `panorama.dll` no CS2 e provou que `SetVisible(false)` não removia painéis `ParticleScenePanel` (`startActive="true"`) da fila `CUtlRBTree` de invalidação em `CUIEngine::RunFrame`, elevando `PanelInvalidation` de `0.06 ms/s` para `108.34 ms/s` (posteriormente corrigido pela Valve em abril de 2026) `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4365]`. Se o Deadlock ainda sofre invalidações recursivas ou custo de `world-blur`/`box-shadow`/`opacity-mask`/animações infinitas em teamfights é `[HIPÓTESE A VALIDAR IN-GAME]`.
4. **Descoberta arquitetural crítica para o `DeadlockOPI.exe`:** o Deadlock **NÃO carrega `.css`/`.xml`/`.js` em texto plano** de `citadel/addons/*.vpk` — apenas containers compilados `*_c` (`.vcss_c`, `.vxml_c`, `.vjs_c`) `[CONFIRMADO EM FONTE: https://github.com/rszyma/deadlock-modbox/blob/main/nix-toolchain/README.md]`. Hoje todos os mods usam `resourcecompiler.exe` (via `Reduced_CSDK_12` ~3 GB ou Dota 2 Workshop Tools via `sr2compiler`). **Mas** o código-fonte de `ValveResourceFormat` comprova que `.vcss_c` guarda o texto UTF-8 do CSS diretamente no bloco `DATA` (com `uint32 CRC32` + lista de `ImageEntry`), e `.vjs_c` v4+ é texto plano puro — além de já existir `Panorama.Serialize()` e `Resource.Serialize()` na biblioteca `[CONFIRMADO EM FONTE: https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/ValveResourceFormat/Resource/ResourceTypes/Panorama.cs]`. Isso abre a possibilidade **inédita** de um patcher binário standalone de `.vcss_c` dentro do `DeadlockOPI.exe`, **sem exigir 3 GB de SDK nem Dota 2**, pendente apenas de teste de aceitação em runtime pela `panorama.dll` do Deadlock `[HIPÓTESE A VALIDAR IN-GAME]`.

### Hipótese Central

> **Uma arquitetura Híbrida (Via A estática via patcher offline `.vcss_c` → VPK como base *zero-injection/VAC-safe*, combinada opcionalmente com Via B via `CUIEngine::RunScript` para governança dinâmica em combate e monitoramento de invalidação)** oferece o melhor compromisso entre segurança, manutenção cross-patch e impacto nos Perfis A, B e C — desde que **nenhuma** transformação entre em produção sem passar por benchmark A/B com `PresentMon` / ETW (evitando repetir o otimismo infundado da issue `#4361`).

### Regras de Fair-Play e Segurança (VAC)

- **Proibição estrita:** nenhuma otimização (Via A ou Via B) pode ocultar informações que concedam vantagem injusta ou alterar visibilidade de habilidades/efeitos inimigos (ex.: nunca remover `unit_status_icons`, barras de vida inimigas, timers de objetivos, indicadores de ult ou `opacity` de alertas de combate). Também é estritamente proibida qualquer automação de gameplay, leitura de estado inimigo oculto fora da UI oficial ou envio de comandos automatizados em partida.
- **Assimetria de risco VAC:**
  - **Via A (Offline VPK em `citadel/addons/`):** zero injeção em memória, zero hooks em DLLs. Utiliza o mecanismo padrão de `SearchPaths` em `gameinfo.gi` amplamente usado pela comunidade de mods UI do Deadlock (ex.: `deadlock-modbox`, `GREEB/mods`, `Deadlock-QoL-HUD-Mod`, `Deadlock-mods-collection`) `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection]`. Risco de banimento atualmente considerado baixíssimo pela comunidade, **porém não há garantia oficial da Valve** e servidores competitivos futuros poderiam restringir `SearchPaths`/assinatura VPK (`[HIPÓTESE A VALIDAR IN-GAME]`).
  - **Via B (In-process DLL + `WH_GETMESSAGE` + `CUIEngine::RunScript` + `tier0.dll` listener):** envolve injeção de código em `deadlock.exe`, varredura de padrões em `client.dll`/`panorama.dll` e execução arbitrária de JS na UI thread. Embora não modifique regras do servidor nem automatize gameplay, **qualquer injeção de DLL carrega risco não-nulo perante VAC / anti-cheat futuro**. Deve permanecer estritamente **opt-in**, desligada por padrão e claramente sinalizada ao usuário.

---

## 2. O que já existe hoje (e por que não basta)

### 2.1. Diagnóstico da comunidade: `ValveSoftware/csgo-osx-linux#4361` e o follow-up `#4365`

A issue `#4361` (`[Performance] Progressive GPU utilization collapse caused by Panorama UI`) foi aberta em 2026-03-15 e fechada pelo próprio autor em 2026-03-19 após críticas técnicas `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361]`. Ela se baseou em código CS2 descompilado de `stefanx111/panorama-cs2` — um repositório arquivado, sem push desde `2024-02-19` (`created_at: 2023-06-23`, `pushed_at: 2024-02-19`) `[CONFIRMADO EM FONTE: https://api.github.com/repos/stefanx111/panorama-cs2]` — e o próprio `Pulcomaru` admitiu que o relatório foi gerado por IA sobre esse snapshot antigo `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4088091102]`.

Abaixo, a auditoria objetiva de **todos os 5 defeitos da `#4361`** (mais o achado real da `#4365`) cruzados com o **Deadlock**:

| # | Defeito reportado em `#4361` (CS2) | Evidência / Crítica em CS2 (`#4361` / `#4365`) | Status verificado no Deadlock (Dez 2026) |
|---|---|---|---|
| **1** | **Full `gaussian()` blur em 24+ elementos HUD** (`@define hudWorldBlur: gaussian(2,2,2);`, 109 `gaussian()` vs 20 `mipmapgaussian()` em CS2 antigo) | Issue `#4026` apenas adicionou `panorama_disable_blur` `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4026]`. Na `#4361`, `thouravi` e `Pulcomaru` testaram `gaussian(3,3,3)` → `mipmapgaussian(3,3,3)` em `hud.css` **sem ganho de FPS**; `Angel-foxxo` explicou que o blur é calculado uma vez em post-processing e amostrado pela Panorama `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4068762770]`. | **Presente no CSS, impacto a validar:** `citadel_base_styles.css:97` define `@define ingameHudBlur: gaussian(2,2,2);` e linha 98 `@define menuBlur: mipmapgaussian( 4, 4, 4);`. Há **14 arquivos `.css`** com `gaussian(` direto e **25 arquivos `.css`** usando `world-blur` `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/pak01_dir/panorama/styles/citadel_base_styles.css]`. Ganho real em FPS/GPU no Deadlock: `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **2** | **DOM traversals / layout thrashing** (`scoreboard.js`: 67 chamadas `FindChildTraverse()` por update, ~1.340 visitas, 3 loops sobre jogadores) | `thouravi` afirmou ter enviado a mesma sugestão à Valve um ano antes sem ganho de FPS relevante `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4068714615]`. | **NÃO confirmado no JS do Deadlock:** `0` ocorrências de `FindChildTraverse` em `panorama/` `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/tree/master/game/citadel/pak01_dir/panorama/scripts]`. O custo de layout/invalidação no Deadlock vem do código C++ nativo da UI (ex.: healthbars, minimapa, unit indicators, shop) e CSS complexo (ver `#4365` e ConVar `panorama_enable_secondary_layout_pass`). `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **3** | **V8 closure & event handler leaks** (`mainmenu.js`: 33 handlers sem unregister e `$.Schedule(1)` criando ~8.100 closures; `hudwinpanel.js`: `_OnHide()` vazio e `$.Schedule` órfãos; `scoreboard.js`: `.bind(undefined)` por clique) | Em `#4365`, `Pulcomaru` verificou via hooks nativos no CS2 que contagem de painéis (`67–68`), filas de eventos (`8–22`), delegates agendados (`2`) e callbacks (`0`) estavam **estáveis** durante o colapso `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4365]`. | **NÃO confirmado nos scripts base do Deadlock:** apenas `async.js` registra `RegisterForUnhandledEvent` (e desregistra ao resolver a Promise); os 5 scripts em `post_game/` são apenas de fim de partida (ex.: `citadel_db_post_game_progress_ranked.js:96` tem um único `$.Schedule(5.0, ...)`). Porém **mods de terceiros** em JS podem introduzir leaks `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/AGENTS.md]`. Leaks internos de V8/C++ no Deadlock após 25–45 min: `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **4** | **Vazamento de texturas UI em VRAM** (`SetImage()` / `PopulateFromSteamID()` 216 chamadas em 75 arquivos sem unload explícito; `non-evictable: 867 MB` citado da `#3294`) | `Angel-foxxo` contestou dizendo que a Panorama libera texturas corretamente `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4068762770]`. Já o comentário de `Pulcomaru` citou threads de fórum do Deadlock sobre vazamento de VRAM (`threads/vram-memory-leak.111816`) e `blocking load` em console `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4067288237]`. | **Não verificável via JS:** `SetImage` em scripts base não pôde ser consultado via `search/code` (rate limit HTTP 403), mas a base `panorama/scripts/` é mínima. Há porém forte pressão de texturas UI em `panorama/images/` (máscaras `paper_tile_1k_01_png.vtex`, retratos, ícones) e ConVars como `panorama_render_target_cache_max_size 31457280` (30 MB) e `panorama_disable_render_target_cache true` no dump Dez/2026 `[CONFIRMADO EM FONTE: https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/master/DumpSource2/convars.txt]`. Vazamento real de VRAM UI no Perfil A: `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **5** | **Ausência de afinidade de threads Render vs Panorama** (AMD dual-CCD 5900X/5950X/7950X3D ~80 ns Infinity Fabric vs 15 ns intra-CCD; Intel P+E hybrid) | Casos comunitários em CS2 com ganho ao fixar CCD/P-cores (`#4361`), mas o próprio relatório reconhece que CPUs single-CCD (ex.: 7800X3D) não são imunes. | **Fora do escopo de CSS/VPK:** relevante apenas para um módulo de scheduler Win32 separado (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`). Para **Perfil B** (CPU antiga single-CCD/2–4 cores), cross-CCD **não se aplica**; o impacto lá é disputa pura de núcleos entre `MainThrd`, `D3D11RenderThread`, `AudioMixer` e Panorama `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **6 (Real, `#4365`)** | **Loop infinito em `PanelInvalidation` (`CUIEngine::RunFrame`)** por `ParticleScenePanel` (`startActive="true"`) não removido da `CUtlRBTree` em `SetVisible(false)` | Medido via detours em `panorama.dll` (CS2): `0.06 ms/s` → `108.34 ms/s` em 2 min; zerar `CUIEngine+0x4E8`/`0x4EC` restaurava FPS imediatamente. Corrigido pela Valve em abril de 2026 `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4365]`. | **Alta prioridade de investigação no Deadlock:** não foi possível contar `ParticleScenePanel` via `search/code` (HTTP 403), portanto verificar se o Deadlock contém esse padrão ou se `SetVisible(false)` / `ShowEscapeMenu` causa crescimento de fila de invalidação é `[HIPÓTESE A VALIDAR IN-GAME]`. |

**Dados adicionais de Deadlock citados na `#4361` (com ressalvas):** o comentário de `Pulcomaru` cita medições comunitárias de `forums.playdeadlock.com/threads/large-fps-drop-when-in-game-ui-is-visible.612/` (RX 6700 XT: 177 → 244 FPS com HUD off; GTX 960: ~12 → 30–80 FPS), degradação após 2–3 partidas (`threads/fps-drop-after-long-play-time.34405/`) e logs de `[ResourceSystem] Failed loading resource` / `[Particles] WARNING: ... Performing blocking load...` (`threads/vram-memory-leak.111816/`) `[CONFIRMADO EM FONTE: https://github.com/ValveSoftware/csgo-osx-linux/issues/4361#issuecomment-4067288237]`. Vale destacar que **desligar o HUD (`cl_drawhud 0` / `citadel_hud_visible false`) é benchmark diagnóstico útil, mas proibido como "otimização" de gameplay** — e a diferença de FPS inclui tanto Panorama quanto chamadas de desenho/bindings C++ do cliente.

### 2.2. Ecossistema existente de configs e mods no Deadlock (e suas lacunas)

| Solução existente | O que faz | Por que não basta para o `DeadlockOPI.exe` |
|---|---|---|
| **ConVars em `gameinfo.gi`** (ex.: `OptimizationLock`, configs `fps/` em `Hantu-Raya/Deadlock-mods-collection`) | Tenta ajustar `panorama_disable_blur`, `panorama_disable_box_shadow`, `panorama_allow_transitions`, `panorama_max_fps`, `r_citadel_enable_pano_world_blur`, etc. `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/fps/2026-05-10-deadlock-optimizationlock-followup.md]`. | **1.** No dump Dez/2026 (`DumpSource2/convars.txt`), **`panorama_max_fps`, `panorama_max_overlay_fps`, `r_citadel_enable_pano_world_blur` e `AllowPanoramaMipGeneration` nem aparecem mais** (podem ter sido removidas/renomeadas ou ocultadas além do dump) `[CONFIRMADO EM FONTE: https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/master/DumpSource2/convars.txt]`. **2.** Quase todas as `panorama_*` restantes são `(developmentonly hidden defensive)` — `gameinfo.gi` é frágil e sujeito a `gameinfo_cannot_override` ou *silent no-ops*. **3.** Não oferece toggle dinâmico em teamfights. |
| **`rszyma/deadlock-modbox`** | Mods compostos por `.patch` (diff unificado) com decompile via `Source2Viewer-CLI` e compilação via `Reduced_CSDK_12` (Linux/Nix + Wine) `[CONFIRMADO EM FONTE: https://github.com/rszyma/deadlock-modbox/blob/main/README.md]`. Inclui `remove-esc-menu-animations.patch` (zera `transition-duration` e `animation-duration` em `hud_escape_menu.css`, `hud_paused.css`, `hud.css`). | **1.** Patches por diff de linha quebram facilmente a cada atualização do Deadlock (`does not apply to game build...; re-derive it`) `[CONFIRMADO EM FONTE: https://github.com/rszyma/deadlock-modbox/blob/main/build/nix/build-phase.sh]`. **2.** Exige ~3 GB de download do `Reduced_CSDK_12` + Wine/Windows. **3.** Cobre apenas menu ESC/pause, não o HUD quente (topbar, quickbuy, minimap, health, shop, damage report). |
| **`mntbliss/Deadlock-QoL-HUD-Mod`** | Patching local de CSS/XML + compilação com `Reduced_CSDK_12` → `game/citadel/addons/pak01_dir.vpk` `[CONFIRMADO EM FONTE: https://github.com/mntbliss/Deadlock-QoL-HUD-Mod/blob/main/README.md]`. | Focado em estética/layout (não performance); ainda exige `Reduced_CSDK_12` e re-decompile manual após patches. |
| **`GREEB/mods`** (`HUD Fit`, `4:3 Video`, `Hero Select Plus`) | Distribui VPKs prontos (`.zip`) para escala/posicionamento de HUD em 4:3, filtros e busca de heróis `[CONFIRMADO EM FONTE: https://github.com/GREEB/mods/blob/main/README.md]`. | Repositório publica apenas pacotes binários/site, sem toolchain de otimização de performance nem adaptação dinâmica em combate; substitui arquivos inteiros (`base_hud`, `hud_escape_menu`), gerando conflitos de `pakNN`. |
| **`Hantu-Raya/Deadlock-mods-collection`** (`sr2compiler`, `fps/`, `hp_colors_rewrite_v3`) | Pipeline maduro com validação de limites da `panorama.dll`, `gameinfo_bench` (Intel PresentMon 2.6.0 + `harness3.py` ABBA) e traços ETW `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/fps/gameinfo_bench/README.md]`. | **1.** `sr2compiler` (`Src2QuickCompiler` / `New folder.exe`) exige **instalação do Dota 2 Workshop Tools** e tem bug de `Console.ReadKey()` `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/sr2compiler/AGENTS.md]`. **2.** Os mods existentes são de customização (HP colors, postgame, ranks), não um otimizador standalone para PC fraco. **3.** Até o teste ETW `N04` (`panorama_enable_secondary_layout_pass "0"`) ficou inconclusivo sem eventos `FrameAccumulateTime` `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/fps/etw_Ndemo_batch_2026-05-14/ndemo-analysis.md]`. |

**Observação importante do profiling ETW real (`N00demo`, 176.61s):** em uma demo com config otimizada do `Deadlock-mods-collection`, `panorama.dll` registrou **79.58 samples/s** — atrás de `particles` (208.83), `client` (172.03), `amdxx64` (154.59), `rendersystemdx11` (121.80), `scenesystem` (121.29) e `soundsystem` (103.34), mas **acima** de `materialsystem2` (49.46) e `vphysics2` (40.70) `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/fps/etw_Ndemo_batch_2026-05-14/ndemo-module-rates.csv]`. Isso prova que a Panorama é uma fatia **significativa, porém não única** (~7–8% das amostras de módulos relevantes nesse trace específico, sem `FrameAccumulateTime`), reforçando que o otimizador não deve prometer milagres sem medir antes/depois!

---

## 3. Alternativas Técnicas Exploradas

### 3.1. Conservadora / Zero-Injection — ConVars Panorama Seguras (via `gameinfo.gi` / `autoexec`)
- **Abordagem:** Aplicar apenas ConVars confirmadas no dump Dez/2026 sem tocar em VPK nem injetar DLL:
  - `panorama_disable_blur true` (global blur disable)
  - `panorama_disable_box_shadow true` (remove sombras em box)
  - `panorama_disable_draw_text_shadow true` (remove sombras em texto — cuidado com legibilidade em fundo claro!)
  - `panorama_allow_transitions false` / `panorama_transition_time_factor 10`
  - `panorama_suspend_animation true` *(alto risco visual — pode congelar timers/feedback de cooldown!)*
  - `panorama_worldpanel_update_culling true` + ajuste de `panorama_worldpanel_update_cull_distance` (atualmente `false` por padrão no dump Dez/2026 `[CONFIRMADO EM FONTE: https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/master/DumpSource2/convars.txt]`)
  - `panorama_disable_render_target_cache` (padrão já é `true` em Dez/2026 — testar `false` com `panorama_render_target_cache_max_size` em Perfil B vs Perfil A!)
  - `citadel_portrait_world_renderer_off true` (desliga renderização 3D de retratos — FAQ do `OptimizationLock` avisa que pode esconder heróis na loja/pós-jogo `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/fps/2026-05-10-deadlock-optimizationlock-followup.md]`).
- **Limitação fatal:** Todas as `panorama_*` listadas acima são marcadas `(developmentonly hidden defensive)` ou `(developmentonly clientdll)`. A eficácia via `gameinfo.gi` em build de produção (sem `cvar_unhide`) é `[HIPÓTESE A VALIDAR IN-GAME]` — e não há controle granular por painel (desligar `text-shadow` global pode prejudicar leitura de números de dano e timers).
- **Risco VAC:** Nulo (exceto eventual restrição futura a `gameinfo.gi`).

### 3.2. Balanceada — Via A: Patcher Offline de Panorama via VPK (`addons/pakNN_dir.vpk`, Zero-Injection / VAC-Safe)
- **Abordagem:** Ler os arquivos `.vcss_c` (e opcionalmente `.vjs_c` / `.vxml_c` / texturas `.vtex_c` não críticas) diretamente do `pak01_dir.vpk` **do próprio usuário**, aplicar transformações **semânticas (parser/AST de CSS e regex estrutural patch-resilient)** — nunca `git apply` frágil por número de linha —, validar contra os limites reais da `panorama.dll` e gerar um addon `game/citadel/addons/pak95_opi_panorama_dir.vpk` (número alto ou selecionado automaticamente para evitar colisão com `pak01`–`pak11` / `pak80`–`pak99` documentados no ecossistema `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/AGENTS.md]`).
- **Transformações CSS patch-resilient (ordenadas por segurança e impacto potencial):**
  1. **Blur global e direto:**
     - Em `panorama/styles/citadel_base_styles.css`: `@define ingameHudBlur: gaussian(2,2,2);` → `mipmapgaussian(2,2,2);` (perfil *Balanced*) ou `none;` (perfil *Ultra-Low / Perfil A*).
     - Nos 14 arquivos `.css` com `blur: gaussian(...)` / `world-blur: gaussian(...)` diretos (ex.: `dashboard.css`, `citadel_hud_pregame_simple.css`, `citadel_hud_ranked_player_summary.css`, `xmas_2026_snow.css`, `popups/popup_settings.css`, `popups/citadel_popup_roster_select.css`, `post_game/*`) → `mipmapgaussian(...)` ou `none`.
  2. **Remoção de `box-shadow` (98 arquivos `.css` afetados) e `opacity-mask` decorativos (83 arquivos `.css`):**
     - **Atenção à regra da engine descoberta em `hp_colors_rewrite_v3/AGENTS.md`:** **NUNCA emitir `opacity-mask: none;`!** A declaração deve ser **removida** do bloco CSS `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/AGENTS.md]`.
     - Remover `box-shadow` de **glow animado** (ex.: `hud_quickbuy.css` `@keyframes 'quickbuy_pulse'` que anima `box-shadow` entre `10px` e `30px`, `hud_escape_menu.css` `inset ... 800px`, `hud_minimap.css` `inset ... 60px`, `citadel_hud_top_bar.css`, `citadel_hud_hero_shop.css`, `hud_damage_report.css`, `hud_modifiers.css`).
     - **Preservar** `opacity-mask` estrutural quando recorta forma de gameplay (ex.: `healthbar_backer_mask.vsvg` em `hud_health.css` e `healthbar_mask_png.vtex` em `hud_objective_health.css`), removendo apenas máscaras puramente texturais/decorativas (ex.: `text_speckle_mask_main_psd.vtex` em botões/menu ESC/KOTH/ranked summary)!
  3. **Colapso de `transition-*` e animações CSS infinitas não-essenciais:**
     - Em painéis quentes (`citadel_hud_top_bar.css`, `hud_minimap.css`, `hud_health.css`, `hud_quickbuy.css`, `citadel_hud_hero_shop.css`, `hud_damage_impact.css`, `hud_unit_indicators_v2.css`, `hud_objective_health.css`, `hud_escape_menu.css`, `hud_paused.css`, `xmas_2026_snow.css`): zerar `transition-duration` para `0s` (ou manter apenas `opacity` no preset *Balanced*), e neutralizar `@keyframes` puramente decorativos / `animation-iteration-count: infinite` não-informativos (como queda de neve em `xmas_2026_snow.css`, pulsos de `box-shadow`, `brightness` de botões), mantendo **feedback crítico** (ex.: dano, stun, low HP, countdowns de pausa/rejuv).
     - **Nota sobre `hud.css`:** o próprio `remove-esc-menu-animations.patch` mostra que `hud.css` tem `.HudCore`, `.RadialsRoot`, `.HudTakeovers`, `#EscapeMenu` com `transition-duration: 0.2s` → `0s` `[CONFIRMADO EM FONTE: https://github.com/rszyma/deadlock-modbox/blob/main/mods/remove-esc-menu-animations.patch]`.
  4. **Patches JS defensivos (aplicáveis apenas se existirem scripts `.vjs_c` customizados/mods de usuário ou futuros scripts da Valve):**
     - Verificar `$.Schedule(...)` sem `CancelScheduled` e `$.RegisterForUnhandledEvent(...)` sem `$.UnregisterForUnhandledEvent(...)` no cleanup.
     - No Deadlock vanilla atual (`async.js` + `post_game/*.js`), **não há alvos críticos de leak de gameplay**, logo este passo funciona como *lint/guardrail* para mods coexistentes e patches futuros do jogo `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/tree/master/game/citadel/pak01_dir/panorama/scripts]`.
  5. **Downscale opcional de texturas UI decorativas (`.vtex_c`) — Perfil A (2–4 GB VRAM):**
     - Candidatas: texturas de fundo/ruído de alta resolução não críticas à legibilidade de combate (ex.: `paper_tile_1k_01_png.vtex` referenciada em `citadel_base_styles.css:2656,2853`, fundos de menu/dashboard, `text_speckle_mask_main_psd.vtex`).
     - **Restrição:** `.vtex_c` é mais complexo que `.vcss_c` (headers mipmap/DXT/BC7/ZSTD), exigindo parser/re-encoder próprio ou descarte seguro via `ValveResourceFormat`/VPK; classificado como **Fase 2 opcional** `[HIPÓTESE A VALIDAR IN-GAME]`.
- **Risco crítico de patcher semântica (evitar regressão fatal!):**
  - Deve respeitar os limites confirmados da `panorama.dll` (via desmontagem em `hp_colors_rewrite_v3/tools/lib/engine-facts.json`): `selectorListBytes <= 2047`, `selectorChars <= 256`, `propertyValueBytes <= 4095`, `defineBytes <= 1023`, at-rules apenas `@define`, `@keyframes`, `@import`, sem combinadores `+`/`~` `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/tools/lib/engine-facts.json]`.
  - Nunca reordenar, renomear ou apagar IDs XML — um único ID removido gera `FATAL ERROR: Unable to find child` ao iniciar ou abrir painéis `[CONFIRMADO EM FONTE: https://www.windowsdigitals.com/deadlock-fatal-error-unable-to-find-child/]`.
- **Reversibilidade:** instantânea ao remover o `pak95_opi_panorama_dir.vpk` (e restaurar `gameinfo.gi` caso tenha sido editado pelo instalador).

### 3.3. Agressiva — Via B: Governador Dinâmico de Panorama em Runtime via `CUIEngine::RunScript` (Toggleável / Opt-in)
- **Abordagem:** Reutilizar a arquitetura já provada no projeto `GSI-DEADLOCK` (`src/HudTopBar.cpp`, documentada em `context/deadlock-gsi-dev/references/hooks-and-panorama.md`) `[CONFIRMADO EM FONTE: local hooks-and-panorama.md]`:
  - Descoberta via pattern scan em `client.dll` (`g_hudGlobal` fallback RVA `0x3D00158`, `g_uiEngineGlobal`) e `panorama.dll` (`CUIEngine::RunScript`).
  - Execução **exclusivamente na thread de UI do jogo** via `SetWindowsHookExW(WH_GETMESSAGE, ...)` + `PostThreadMessageW(g_gameThread, WM_NULL, 0, 0)`, tudo dentro de `__try/__except` (SEH).
  - Canal de telemetria sem I/O em disco via `tier0.dll` (`LoggingSystem_RegisterLoggingListener` interceptando `$.Msg('[DeadlockOPI:UI] ' + JSON.stringify(...))`).
  - **Restauração garantida (`kRestoreScript`)** ao desligar o toggle ou em `hud::Shutdown()` (aguarda até 2s para remover classes, cancelar timers e restaurar `visible`/`style` originais).
- **Mecanismos exclusivos da Via B (impossíveis só com VPK estático):**
  1. **Injeção de classe CSS raiz dinâmica (`.OpiCombatLowFx`):** em conjunto com regras opcionais pré-embutidas (Via A) ou inline `style` via JS, adiciona `.OpiCombatLowFx` no painel raiz `#Hud` (`CitadelHud`) **apenas quando o frametime piora** (ex.: EMA de `dt > 16.6ms` ou *spike* `> 28ms` típico de teamfight 6v6, com histerese de entrada `300ms` e saída `3000ms` para evitar *thrashing* de invalidação CSS!).
  2. **Modo "Combat Minimal HUD" dinâmico (fair-play!):** baseado em IDs reais confirmados em `hooks-and-panorama.md` e em `GameTracking-Deadlock`:
     - Em combate intenso (e **apenas** para elementos decorativos ou não-críticos configurados pelo usuário):
       - Colapsar temporariamente decorativos em `topBar` (`#GradientBacker` em `citadel_hud_top_bar.xml`, mantendo `#GameTime`, `#TeamScoreFriendly`, `#TeamScoreEnemy`, `#TeamsContainer`, `#RejuvenatorTimer`, `#RejuvenatorCharges` **sempre visíveis**!).
       - Ocultar opcionalmente `#CitadelHudQuickbuy` (quando o usuário não está na loja / em combate) ou `#hudPlayerStats` secundários (mantendo vida, habilidades, itens e munição intactos).
       - **Jamais** ocultar `hud_minimap`, `#MidbossTimerLabel`, `#RejuvenatorTimer`, barras de vida ou indicadores de status/CC (preservação estrita de *fair-play*).
       - Em modo espectador (`hud_spectate_bar.xml`): colapsar controles redundantes de `#camera_section` / `#SpectateTopBar` quando ocioso.
  3. **Injeção cirúrgica de `style` inline apenas em mudança de estado (nunca em loop por frame!):**
     - Ao entrar em `.OpiCombatLowFx`: limpar efeitos pesados (`el.style.blur = 'none'`, `el.style.boxShadow = 'none'`, ou alternar `visibility: collapse` nos alvos opcionais). Usar `null` (nunca `""`) para restaurar o estilo de origem — regra confirmada em `hp_colors_rewrite_v3/AGENTS.md` (`Clear with null, never ""; clear alias styles through the base property`) `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/AGENTS.md]`.
     - **ARMADILHA IMPORTANTE:** nunca disparar `SetHasClass('OpiCombatLowFx', ...)` em alta frequência! Como `panorama_style_flag_force_invalidate` e re-avaliação de seletores descendentes percorrem a subárvore do painel raiz `#Hud`, alternar classes no `#Hud` a cada frame **pioraria** o frametime (criando *style invalidation storms*)! Usar histerese >= 3s e cooldown mínimo de 5s `[HIPÓTESE A VALIDAR IN-GAME]`.
  4. **Mitigação de timers / GC / diagnósticos de invalidação em runtime:**
     - **Telemetria de saúde da Panorama:** periodicamente (ex.: a cada 5s, nunca 500ms em modo low-end!) contar profundidade/filhos de painéis dinâmicos suspeitos (`#Hud`, `topBar`, `hud_minimap`) e reportar via `tier0.dll` para detectar crescimento anômalo após 25–45 min (Perfil C).
     - **Atenção sobre GC em V8:** Panorama não expõe `window.gc()` no contexto padrão de produção `[HIPÓTESE A VALIDAR IN-GAME]` (não inventar API inexistente!). Se confirmada acumulação real de memória após 25–45 min, o governador só pode agir sobre caches/painéis que ele mesmo controla ou alertar o usuário entre partidas.
- **Risco VAC:** Moderado / Não-nulo (DLL injetada + `WH_GETMESSAGE` + pattern scan em `client.dll`/`panorama.dll` + `tier0.dll` listener).

### 3.4. Inédita — O que ainda não existe

Duas oportunidades verdadeiramente inéditas descobertas nesta pesquisa:

1. **Inédita #1 — Patcher Binário Standalone `.vcss_c` Sem Valve Workshop Tools (Zero-CSDK / Zero-Dota2):**
   - Hoje, **nenhum** mod manager ou otimizador do Deadlock gera `.vcss_c` sem baixar ~3 GB do `Reduced_CSDK_12` ou ter Dota 2 instalado (`sr2compiler`).
   - Combinando a descoberta de que `.vcss_c` armazena **UTF-8 CSS plano** dentro do bloco `DATA` com header mínimo `[uint32 CRC32][uint16 imageCount][ImageEntry[]]` e a implementação de `Resource.Serialize()` em `ValveResourceFormat`, o `DeadlockOPI.exe` pode aplicar otimizações CSS **diretamente na máquina do usuário, em < 2 segundos, sem SDK de 3 GB, com 100% de tolerância a patches** (re-executa automaticamente quando `pak01_dir.vpk` muda SHA-256!) `[HIPÓTESE A VALIDAR IN-GAME]`.
2. **Inédita #2 — Detector/Mitigador de "Invalidation Storm" Estilo `#4365` para Deadlock (Somente Diagnóstico na Via A / Governança na Via B):**
   - Nenhum otimizador público para Deadlock monitora se painéis ocultos (`visibility: collapse` após abrir/fechar ESC, loja ou scoreboard/TAB) permanecem presos na fila de invalidação (`CUtlRBTree`) de `CUIEngine`, nem aplica regras CSS automáticas `.OpiCombatLowFx` disparadas por *frametime hysteresis* em teamfights 6v6.
   - Nota de segurança: **não** zerar diretamente `CUIEngine+0x4E8`/`0x4EC` em runtime sem engenharia reversa exata e prova de thread-safety no Deadlock (um *race* na `CUtlRBTree` causa crash imediato e escrita direta em `CUIEngine` aumenta risco de detecção/instabilidade). Primeiro **medir** via VProf/ETW/hook apenas em build `-insecure` offline!

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1. Pergunta Técnica Crítica: Como o Deadlock carrega overrides de Panorama em `citadel/addons/*.vpk`?

#### Resposta 1 — Texto plano (`.css`/`.xml`/`.js`) vs Compilados (`.vcss_c`/`.vxml_c`/`.vjs_c`)
**[CONFIRMADO EM FONTE]** — O Deadlock **NÃO carrega** arquivos Panorama em texto plano (`.css`, `.xml`, `.js`) de `citadel/addons/*.vpk`. **Apenas arquivos compilados com sufixo `_c` são carregados pelo jogo** (`.vcss_c`, `.vxml_c`, `.vjs_c`), além de arquivos raw como `panorama/citadel_keybinds.cfg`. Além disso, `game/citadel/gameinfo.gi` precisa listar `Game citadel/addons` **acima** de `Game citadel` dentro de `SearchPaths`.
- Fonte 1: `rszyma/deadlock-modbox` — `nix-toolchain/README.md` (*"Only `_c` files load in game - raw sources never do"*): https://github.com/rszyma/deadlock-modbox/blob/main/nix-toolchain/README.md
- Fonte 2: `rszyma/deadlock-modbox` — `build/nix/build-phase.sh` (mapeamento `*.css|*.xml|*.js → *.vcss_c|*.vxml_c|*.vjs_c`; raw apenas `*.cfg`): https://github.com/rszyma/deadlock-modbox/blob/main/build/nix/build-phase.sh
- Fonte 3: `Hantu-Raya/Deadlock-mods-collection` — `README.md` e `AGENTS.md`: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/README.md
- Fonte 4: `mntbliss/Deadlock-QoL-HUD-Mod` — `README.md`: https://github.com/mntbliss/Deadlock-QoL-HUD-Mod/blob/main/README.md

*(Nota: em `build/pack-vpk.py` do `deadlock-modbox`, o empacotamento VPK usa a biblioteca Python `vpk` com árvore ordenada para gerar bytes determinísticos — zero necessidade de Valve Tools para empacotar o VPK! `[CONFIRMADO EM FONTE: https://github.com/rszyma/deadlock-modbox/blob/main/build/pack-vpk.py]`)*

#### Resposta 2 — É possível patchar ou compilar `.vcss_c` / `.vjs_c` / `.vxml_c` SEM o Workshop Tools / `resourcecompiler.exe` da Valve?

Inspecionando diretamente o código-fonte de `ValveResourceFormat/ValveResourceFormat`:

| Tipo | Blocos no container Source 2 (`HeaderVersion = 12`) | Formato do conteúdo interno (`DATA` e extras) | Suporte atual de escrita em `ValveResourceFormat` | Veredito: patchável sem `resourcecompiler.exe`? |
|---|---|---|---|---|
| **`.vcss_c`** (`PanoramaStyle`) | `DATA` (obrigatório) + `REDI` (deps) + opcional `SrMa` (`BinaryKV3` SourceMap com `DBITSLC`) | `DATA`: `[uint32 CRC32][uint16 imageCount][ImageEntry[]][UTF-8 CSS text]`. `ImageEntry`: `Name` (null-term UTF-8) + `Width` (`u16`) + `Height` (`u16`) + `CRC32` (`u32`, se `Resource.Version >= 3`). **Não é bytecode!** | `Panorama(byte[] data, List<ImageEntry> images)` recalcula `CRC32` (`Crc32.HashToUInt32(data)`); `Panorama.Serialize()` grava header + `Data`; `Resource.Serialize()` reescreve offsets/tamanhos; teste `SerializePanoramaStyleVersion2` passa. | **SIM (Alta viabilidade técnica)**, **com ressalva:** `Resource.Serialize()` avisa `NOT PRODUCTION READY!`. Falta validar no `deadlock.exe` real se `panorama.dll` ignora/aceita ausência do bloco `SrMa` (ou `SrMa` original desalinhado) e se `REDI.FileCRC` é checado em runtime. **`[HIPÓTESE A VALIDAR IN-GAME]`** |
| **`.vjs_c`** (`PanoramaScript`) / **`.vts_c`** (`PanoramaTypescript`) | `DATA` + `REDI` (em v4+ / v2+) | Em `PanoramaScript` `Version >= 4` e `PanoramaTypescript` `Version >= 2`, `IsPlaintext()` retorna **`true`**: `DATA` são **bytes UTF-8 crus sem header nenhum** (`stream.Write(Data)`). Em versões `< 4`, mesmo header de `Panorama`. | `Panorama.Serialize()` suporta ambos os caminhos (`IsPlaintext()` e com header). | **SIM (Viabilidade muito alta)** para `.vjs_c` v4+ — basta substituir UTF-8 no bloco `DATA` e atualizar `fileSize`/offsets do container. Validar `REDI`/`panorama.dll` in-game. **`[HIPÓTESE A VALIDAR IN-GAME]`** |
| **`.vxml_c`** (`PanoramaLayout`) | `DATA` + `REDI` + `RERL` + **`LaCo` (`BinaryKV3` AST compilado)** | `DATA` guarda header + XML UTF-8, **mas** `LaCo` guarda a árvore AST compilada (`m_AST.m_pRoot`, nós `ROOT`, `STYLES`, `INCLUDE`, `PANEL`, `PANEL_ATTRIBUTE`, `REFERENCE_COMPILED`, `SCRIPT_BODY`, `SNIPPET`). `PanoramaLayout.WriteText()` prefere `LaCo` quando presente. | `Panorama.Serialize()` e `BinaryKV3.Serialize()` existem (com compressão LZ4 frame `16384`), teste `SerializePanoramaLayout` testa apenas o bloco `DATA`. **Não existe compilador XML → `LaCo` pronto em VRF.** | **Parcial / Média dificuldade:** para modificar XML sem `resourcecompiler.exe`, é preciso (a) manipular diretamente o `BinaryKV3` `m_AST.m_pRoot` e reserializar `LaCo` + `DATA`, OU (b) testar se `panorama.dll` cai para `DATA` XML quando `LaCo` é omitido. **Para Via A, evitar tocar em `.vxml_c` no MVP** — CSS (`.vcss_c`) já entrega quase todo o ganho estático sem risco de `Unable to find child`! **`[HIPÓTESE A VALIDAR IN-GAME]`** |

Fontes primárias exatas verificadas:
- `Panorama.cs`: https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/ValveResourceFormat/Resource/ResourceTypes/Panorama.cs `[CONFIRMADO EM FONTE]`
- `PanoramaStyle.cs`: https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/ValveResourceFormat/Resource/ResourceTypes/PanoramaStyle.cs `[CONFIRMADO EM FONTE]`
- `PanoramaLayout.cs`: https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/ValveResourceFormat/Resource/ResourceTypes/PanoramaLayout.cs `[CONFIRMADO EM FONTE]`
- `Resource.cs` (`KnownHeaderVersion = 12`, `BlockType.SrMa`, `BlockType.LaCo`, `Serialize()`): https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/ValveResourceFormat/Resource/Resource.cs `[CONFIRMADO EM FONTE]`
- `BinaryKV3.Serialization.cs`: https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/ValveResourceFormat/Resource/ResourceTypes/BinaryKV3.Serialization.cs `[CONFIRMADO EM FONTE]`
- `ResourceWriteTest.cs`: https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/Tests/Resources/ResourceWriteTest.cs `[CONFIRMADO EM FONTE]`

### 4.2. Como o ecossistema atual resolve a compilação (fallback garantido)

Caso o patcher binário `.vcss_c` encontre bloqueio em alguma verificação interna da `panorama.dll` (ou para compilar novos `.vxml_c`/`.vjs_c`), existem duas rotas **comprovadas em produção**:
1. **`Reduced_CSDK_12`** (~3 GB, `deadlock-resourcecompiler` / `resourcecompiler.exe`) — usado por `rszyma/deadlock-modbox` e `mntbliss/Deadlock-QoL-HUD-Mod`. Requer `game/core/panorama/panorama_config.txt` copiado do próprio CSDK e `CSDK_BIN=bin_cs2` (único flavor que passa na checagem de schema segundo `nix-toolchain/README.md`) `[CONFIRMADO EM FONTE: https://github.com/rszyma/deadlock-modbox/blob/main/nix-toolchain/README.md]`.
2. **Dota 2 Workshop Tools via `sr2compiler` (`Src2QuickCompiler` / `New folder.exe`)** — usado por `Hantu-Raya/Deadlock-mods-collection`, exigindo Dota 2 instalado e tratamento do crash `Console.ReadKey()` quando `stdin` não é interativo `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/sr2compiler/AGENTS.md]`.

**Conclusão prática:** para o produto final `DeadlockOPI.exe` em PC fraco (onde muitos usuários não têm espaço nem banda para 3 GB de SDK ou Dota 2), **testar e adotar o patcher direto `.vcss_c` (se validado in-game) é prioridade absoluta**, mantendo o modo `Reduced_CSDK_12` apenas como fallback para *power users* / CI de geração de pacotes pré-compilados opcionais.

### 4.3. Evidências Reais nos Arquivos Panorama do Deadlock (`SteamTracking/GameTracking-Deadlock`)

Mapeamento direto obtido via `gh api` (287 arquivos `.css`, 309 `.xml`, 6 `.js`) `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/tree/master/game/citadel/pak01_dir/panorama]`:

| Métrica / Propriedade | Quantidade de arquivos | Exemplos reais verificados (arquivo:linha) |
|---|---|---|
| `@define` blur global | 1 (`citadel_base_styles.css`) | Linha 97: `ingameHudBlur: gaussian(2,2,2);` vs Linha 98: `menuBlur: mipmapgaussian( 4, 4, 4);` |
| `gaussian(` direto | **14 arquivos `.css`** | `dashboard.css:24,57` (`gaussian(5)`, `world-blur: gaussian(.4,.4,1)`), `citadel_hud_pregame_simple.css:57`, `citadel_hud_ranked_player_summary.css:38`, `xmas_2026_snow.css:396`, `popups/popup_settings.css:102`, `popups/citadel_popup_hero_debut.css:25`, `popups/citadel_popup_roster_select.css:23`, `citadel_db_page_play.css:16`, `citadel_db_page_ranked_season.css:16`, `post_game/*` (3 arquivos), `inworld/broadway_test.css:66,83,92,101,110` |
| `mipmapgaussian(` | **1 arquivo `.css`** | `citadel_base_styles.css:98` (`menuBlur`) |
| `world-blur:` | **25 arquivos `.css`** | `citadel_hud_top_bar.css:96,556`, `hud_quickbuy.css:426,541,1037`, `citadel_hud_hero_shop.css:12`, `hud_damage_report.css:239`, `hud_escape_menu.css:68,594`, `hud_paused.css:53`, `objectives_map.css:37`, `hud.css`, `dashboard.css` |
| `box-shadow:` | **98 arquivos `.css`** | `hud_quickbuy.css:12,20,28,38,44,50` (glow animado em `@keyframes 'quickbuy_pulse'` até `30px`!), `hud_escape_menu.css:34,39` (`inset ... 800px`), `hud_minimap.css:1073,1104,1295,1306` (`inset ... 60px`), `citadel_hud_top_bar.css:1121,1491`, `citadel_hud_hero_shop.css:1010,1415,2325`, `hud_damage_report.css:500`, `hud_modifiers.css:210,220`, `hud_objective_health.css:451` |
| `opacity-mask:` | **83 arquivos `.css`** | Decorativas: `citadel_base_styles.css:548`, `hud_escape_menu.css:98,203,452`, `citadel_hud_koth.css:14`, `citadel_hud_ranked_player_summary.css:74` (`text_speckle_mask_main_psd.vtex`). **Estruturais (preservar!):** `hud_health.css:163,461,479,497,515,590`, `hud_damage_impact.css:78`, `hud_objective_health.css:370,479,838`, `citadel_hud_top_bar.css:602,933,941` |
| `transition-property:` | **177 arquivos `.css`** | Praticamente todo o HUD quente (`citadel_hud_top_bar.css`, `hud_minimap.css`, `hud_health.css`, `hud_quickbuy.css`, `citadel_hud_hero_shop.css`, `hud_damage_impact.css`, `hud_damage_report.css`, `hud_unit_indicators_v2.css`) |
| `animation-iteration-count:` | **176 arquivos `.css`** (incluindo `infinite`) | `citadel_hud_top_bar.css` (6+ `infinite`), `hud_minimap.css` (8+ `infinite`), `hud_health.css` (6+ `infinite`), `hud_quickbuy.css` (4+ `infinite`), `citadel_hud_hero_shop.css` (4+ `infinite`), `citadel_hud_koth.css` (7+ `infinite`), `hud_objective_health.css` (7+ `infinite`), `xmas_2026_snow.css` (neve contínua 10s–43s) |
| `FindChildTraverse` (JS) | **0 arquivos** | Inexistente na árvore `panorama/scripts/` vanilla |
| `RegisterForUnhandledEvent` (JS) | **1 arquivo** | `panorama/scripts/async.js` (emparelhado com `UnregisterForUnhandledEvent`) |

**Observação crucial sobre `panorama.dll` CSS Engine Limits** (extraído de `hp_colors_rewrite_v3/tools/lib/engine-facts.json` via desmontagem de `panorama.dll` `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/tools/lib/engine-facts.json]`):
- `selectorListBytes`: máx **2.047 bytes** antes de `{` (buffer `0x800` → `"Failed to parse selector"`).
- `selectorChars`: máx **256 bytes** por seletor separado por vírgula (`0x100` → `"Selector exceeds temp buffer size"`).
- `propertyNameBytes` / `propertyValueBytes`: máx **4.095 bytes** (`0x1000`).
- `defineBytes` / `keyframeNameBytes` / `keyframeSelectorBytes` / `importBytes`: máx **1.023 bytes** (`0x400`).
- At-rules suportadas: **apenas** `@define`, `@keyframes`, `@import`.
- Combinadores proibidos: `+` e `~` (suporta apenas descendente e `>`).
- Propriedades CSS registradas: **140**; métodos `$`: **28**; métodos de painel: **114**.
- **Escopo de stylesheet:** um painel recebe regras **apenas** das folhas incluídas pelo seu próprio layout (ex.: `citadel_base_styles.vcss` é amplamente incluído, mas uma regra customizada em `hud.css` não atinge sub-layouts isolados como `citadel_status_effect.xml` sem estar incluída neles!) `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/docs/ENGINE.md]`.
- **Nunca usar `opacity-mask: none;`:** remover a declaração inteira `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/AGENTS.md]`.
- **Regra `pre-transform-scale2d` vs `ui-scale`:** `pre-transform-scale2d` rasteriza e estica (borrado/custo de textura em escala), `overflow: noclip` não desenha filhos totalmente fora da caixa pai `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/docs/ENGINE.md]`.

### 4.4. Validação dos IDs reais de painéis para a Via B

Comparando `context/deadlock-gsi-dev/references/hooks-and-panorama.md` com os XMLs reais em `GameTracking-Deadlock` `[CONFIRMADO EM FONTE: https://github.com/SteamTracking/GameTracking-Deadlock/tree/master/game/citadel/pak01_dir/panorama/layout]`:
- `base_hud.xml`: `<CitadelHud id="Hud" hittest="false" />` — raiz ideal para `.OpiCombatLowFx` *(com cuidado de custo de invalidação da subárvore!)*.
- `citadel_hud_top_bar.xml`: `#GradientBacker`, `#GameTime` (pai `gameClock`, avô `topBar` conforme `hooks-and-panorama.md`), `#TeamScoreFriendly`, `#TeamScoreEnemy`, `#TeamsContainer` (`#TeamFriendly`, `#TeamEnemy`), `#ObjectivesMap`, `#RejuvenatorCharges`, `#RejuvenatorTimer`.
- `hud_spectate_bar.xml`: `#spectate_target`, `#camera_section`, `#fow_view_section`.
- `citadel_hud_player_stats.xml`: `#HudStatBlock` (`#CoreStats`, `#SubStats`).
- `hud.xml` (referenciado em `hooks-and-panorama.md`): `#hudPlayerStats`, `#gold_and_ap_container`, `#ModsContainer`, `#CitadelHudQuickbuy`.
- `hud_minimap.xml`: `#MainImage`, `#BossHealthBG`, `#BossHealth`, `map_button` (`capture_point`, `mid_boss`, `midboss_timer`).

### 4.5. Comparativo Direto: Via A vs Via B vs Híbrida

| Critério | Via A (VPK Offline `.vcss_c`) | Via B (`CUIEngine::RunScript` Runtime) | **Híbrida (Recomendada: Via A base + Via B opt-in)** |
|---|---|---|---|
| **Risco VAC / Anti-cheat** | **Baixo / Zero-injection** (usa `addons/*.vpk` oficial via `gameinfo.gi`) | **Moderado / Não-nulo** (injeção DLL + `WH_GETMESSAGE` + `tier0.dll`) | Usuário escolhe: **padrão = Via A apenas**; Via B desativada por padrão (opt-in explícito) |
| **Dependência de Valve Tools / SDK** | Zero se patcher direto `.vcss_c` passar no teste (`[HIPÓTESE A VALIDAR IN-GAME]`); senão `Reduced_CSDK_12` (~3 GB) | Nenhuma (apenas `DeadlockOPI.dll`) | Via A direta sem SDK; Via B sem SDK |
| **Fragilidade a patches do Deadlock** | Baixa com AST/regex semântico + hash check de `pak01_dir.vpk` (auto-rebuild) | Média–Alta (`g_hudGlobal`, `g_uiEngineGlobal`, `CUIEngine::RunScript` pattern scan + IDs XML) | Via A continua funcionando mesmo se um pattern da Via B quebrar |
| **Elimina `gaussian()`, `box-shadow`, `opacity-mask`, animações infinitas** | **Sim, estaticamente e sem custo de CPU em runtime!** | Parcial (inline `style` via JS exige percorrer DOM e custa CPU) | **Sim (Via A)** — custo zero de JS para estilos estáticos |
| **Adaptação dinâmica a teamfights 6v6 (frametime spikes)** | Não (estático para a partida inteira) | **Sim** (`.OpiCombatLowFx` com histerese + colapso opcional de painéis não-essenciais) | **Sim** (quando Via B ativada) |
| **Detecção de degradação 25–45 min / painel leak** | Não | **Sim** (probe esparso via `tier0.dll` listener) | **Sim** (Via B opcional como modo diagnóstico) |
| **Risco de bug visual / crash** | Baixo (com validador `engine-facts` + rollback removendo 1 VPK) | Médio (crash se `RunScript` em thread errada ou offset inválido; mitigado por SEH + `kRestoreScript`) | Baixo no padrão (Via A); isolado e reversível no modo opt-in |

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

| Técnica / Módulo | Perfil A (iGPU / 2–4 GB VRAM) | Perfil B (CPU antiga / DDR3–DDR4 / poucos cores) | Perfil C (PC médio / 1% low 6v6 & 25–45 min) | Risco Visual / Fair-Play / Estabilidade | Confiança |
|---|---|---|---|---|---|
| **A1. `gaussian()` → `mipmapgaussian()` / `none` (`citadel_base_styles.css` + 14 `.css`)** | **Médio–Alto potencial** (menos fillrate/largura de banda de amostragem se `none`, menos passes se blur suprimido) | Baixo (gargalo de GPU, exceto se iGPU compartilha RAM DDR3/DDR4!) | Baixo–Médio (contra-evidência em CS2 `#4361` para `mipmapgaussian`, mas `none` pode ajudar em overlays) | Baixo (perda apenas de desfoque estético atrás da topbar/shop/ESC) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **A2. Remoção de `box-shadow` (glows animados e `inset 800px`)** | **Alto potencial** (elimina quadros/blur extra de composição e *overdraw* em quickbuy/minimap/ESC/shop) | Baixo–Médio (menos composição e invalidação de dirty-rects em `@keyframes 'quickbuy_pulse'`) | Médio (evita picos ao abrir loja/ESC ou durante alertas em 6v6) | Baixo (interface mais plana; checar contraste de bordas) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **A3. Remoção de `opacity-mask` decorativas (ex.: `text_speckle_mask_main_psd.vtex`)** | **Médio potencial** (economiza *texture fetch* + alpha masking + possível VRAM da máscara) | Baixo | Baixo | Muito baixo (mantém máscaras estruturais de vida/objetivos!) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **A4. Colapso de `transition-duration` e `@keyframes` infinitos decorativos** | Baixo–Médio (menos redraws de camadas compostas por frame) | **Médio–Alto potencial** (reduz trabalho contínuo de interpolação/style recalc na UI thread!) | **Médio–Alto potencial** (elimina micro-spikes ao abrir shop/ESC/damage report no meio de 6v6) | Baixo (zero perda de info; **preservar** timers críticos e avisos de CC) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **A5. Downscale de texturas UI não-críticas (ex.: `paper_tile_1k_01_png.vtex`)** | **Médio–Alto potencial** (alivia VRAM 2–4 GB e reduz pressão de *texture pool* / evicção) | Baixo (só ajuda se streaming/RAM compartilhada) | Baixo–Médio (previne *blocking load* em sessões longas se VRAM perto do limite) | Baixo (fundo texturizado menos nítido; **nunca** reduzir ícones de herói/habilidade/item) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **A6. Guardrails JS (`.vjs_c` `$.Schedule` / `UnregisterForUnhandledEvent`)** | Nulo no vanilla (HUD quase sem JS) | Nulo no vanilla (útil apenas contra mods de terceiros com leak) | Nulo no vanilla (ver `#4365` — causa real pode ser C++ `PanelInvalidation`) | Muito baixo (apenas se modificar scripts de mods) | `[CONFIRMADO EM FONTE]` (ausência no vanilla) |
| **B1. `.OpiCombatLowFx` dinâmico via `CUIEngine::RunScript`** | Baixo–Médio (se remover blur/shadows residuais em combate) | **Risco de overhead líquido** se alternar classe no `#Hud` com frequência! Exige histerese longa | Médio (alivia custo apenas em picos 6v6, se Via A não estiver já aplicada) | **Moderado** (risco VAC não-nulo; risco de *invalidation storm* ao alternar classe no `#Hud`) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **B2. Combat Minimal HUD (colapsa `#GradientBacker`, `#CitadelHudQuickbuy` opcional)** | Baixo–Médio (menos *overdraw*) | Médio (menos painéis avaliados/pintados em 6v6) | Médio | **Moderado** (risco VAC não-nulo; exige cuidado para não esconder info útil/fair-play) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **B3. Probe `tier0.dll` para monitorar saúde da UI após 25–45 min** | Nulo (diagnóstico) | Muito baixo (amostrar a cada 5s, não 500ms) | **Alto valor diagnóstico** (identifica se crescimento de painéis/invalidação explica a queda) | Moderado (VAC por injeção DLL; zero efeito de gameplay) | `[HIPÓTESE A VALIDAR IN-GAME]` |
| **C0. ConVars Panorama em `gameinfo.gi` (`panorama_disable_blur`, etc.)** | Alto potencial *se respeitadas pelo engine em release* | Médio (`panorama_worldpanel_update_culling`, `panorama_enable_secondary_layout_pass`) | Baixo–Médio | Baixo–Alto (pode quebrar contraste de texto ou ser *silent no-op* por flag `developmentonly hidden`) | `[HIPÓTESE A VALIDAR IN-GAME]` |

**Riscos sistêmicos adicionais e mitigações obrigatórias:**
- **Conflito de slots `pakNN_dir.vpk`:** mods populares ocupam `pak01`–`pak11`, `pak45`, `pak80`–`pak99` (`Hantu-Raya/Deadlock-mods-collection/AGENTS.md`). Se `DeadlockOPI` gravar `pak95_opi_panorama_dir.vpk`, deve checar e reportar conflitos com VPKs que sobrescrevem os mesmos `.vcss_c` (como `citadel_base_styles.vcss_c`, `citadel_hud_top_bar.vcss_c`, `hud_health.vcss_c`, `hud_escape_menu.vcss_c`).
- **Atualização do Deadlock (patch quebra offsets/IDs):** Via A compara SHA-256 de `pak01_dir.vpk` (ou `steam.inf`) antes de iniciar o jogo e **re-aplica automaticamente** ou desativa com aviso em caso de mudança de esquema; Via B usa pattern scan + fallback e **auto-desabilita** se qualquer assinatura falhar (nunca injeta cego).
- **Edição de `gameinfo.gi`:** criar backup `.bak` verificado por SHA-256 antes de inserir `Game citadel/addons` em `SearchPaths`; Steam "Verify integrity" reverte automaticamente `gameinfo.gi`.

---

## 6. Especificação de Implementação

### 6.1. Arquitetura de Módulos

```mermaid
flowchart TD
    UI["DeadlockOPI.exe (Orquestrador / GUI + CLI)"] --> CFG["OpiPanoramaProfile (JSON / Preset: Safe, Balanced, UltraLow)"]
    UI --> DET["PatchDetector (SHA-256 pak01_dir.vpk + steam.inf + Conflitos pakNN)"]

    subgraph ViaA ["Via A — Patcher Offline VPK (Padrao / Zero-Injection)"]
        VPKR["VpkReader (Extrai *.vcss_c / *.vjs_c do pak01_dir.vpk)"]
        DEC["Source2ContainerCodec (.vcss_c / .vjs_c DATA + CRC32 + SrMa policy)"]
        AST["SemanticCssPatcher (Parser/AST + Allowlist/Blocklist por arquivo)"]
        VAL["EngineLimitsValidator (Regras engine-facts.json da panorama.dll)"]
        PACK["DeterministicVpkPacker (Ordenado -> addons/pakNN_opi_panorama_dir.vpk)"]
        GI["GameInfoManager (Backup SHA-256 + SearchPaths Game citadel/addons)"]
    end

    subgraph Fallback ["Fallback Opcional (Dev/CI)"]
        CSDK["ExternalCompilerAdapter (Reduced_CSDK_12 resourcecompiler.exe)"]
    end

    subgraph ViaB ["Via B — Governador Runtime (Opt-in / Risco VAC nao-nulo)"]
        HOOK["GameThreadBridge (WH_GETMESSAGE + PostThreadMessageW + SEH)"]
        GOV["CombatHudGovernor (EMA frametime + histerese 300ms/3000ms)"]
        JS["PanoramaScriptEmitter (IIFE + .OpiCombatLowFx + kRestoreScript)"]
        PROBE["Tier0LogProbe (ILoggingListener -> telemetria UI 5s)"]
    end

    CFG --> AST
    DET --> VPKR
    VPKR --> DEC
    DEC --> AST
    AST --> VAL
    VAL --> DEC
    DEC --> PACK
    PACK --> GI
    AST -. "Se .vxml_c ou patcher direto falhar" .-> CSDK
    CSDK -.-> PACK

    CFG -. "Opt-in explicito" .-> GOV
    GOV --> JS
    JS --> HOOK
    HOOK --> PROBE
    PROBE --> GOV
```

### 6.2. Estruturas de Dados / Schemas

#### A. Perfil de Otimização (`OpiPanoramaProfile` — JSON)
```json
{
  "schema_version": "1.0",
  "preset": "balanced",
  "mode": "via_a_only",
  "target_hardware_profile": "A",
  "via_a": {
    "enabled": true,
    "compiler_backend": "direct_vcss_patcher",
    "fallback_csdk_path": null,
    "output_pak_name": "pak95_opi_panorama_dir.vpk",
    "strip_source_map_srma": true,
    "transforms": {
      "blur_policy": "mipmapgaussian",
      "remove_box_shadow_in_keyframes": true,
      "remove_box_shadow_selectors": "all_non_focus",
      "remove_decorative_opacity_masks": [
        "text_speckle_mask_main_psd.vtex"
      ],
      "preserve_structural_masks": [
        "healthbar_backer_mask.vsvg",
        "healthbar_backer_horiz_mask.vsvg",
        "healthbar_backer_vert_mask.vsvg",
        "healthbar_mask_png.vtex",
        "hero_image_mask_psd.vtex"
      ],
      "zero_transition_duration_files": "hot_hud_and_menus",
      "disable_decorative_infinite_animations": true,
      "preserve_critical_animation_names": [
        "health_pulse",
        "health_pulse_text",
        "low_health",
        "stun",
        "silence"
      ],
      "downscale_ui_textures": false
    }
  },
  "via_b_runtime": {
    "enabled": false,
    "user_acknowledged_vac_risk": false,
    "spike_enter_ms": 28.0,
    "spike_enter_hold_ms": 300,
    "spike_exit_ms": 18.0,
    "spike_exit_hold_ms": 3000,
    "min_toggle_cooldown_ms": 5000,
    "root_class": "OpiCombatLowFx",
    "combat_minimal_hud": {
      "hide_topbar_gradient_backer": true,
      "hide_quickbuy_in_combat": false,
      "hide_player_substats_in_combat": false
    },
    "telemetry_probe_interval_ms": 5000
  }
}
```

#### B. Manifesto de Rastreamento & Rollback (`opi_panorama_manifest.json`)
```json
{
  "game_pak_sha256": "<sha256_pak01_dir_vpk>",
  "steam_inf_version": "<ClientVersion>",
  "generated_at_utc": "2026-12-27T08:00:00Z",
  "output_pak_path": "game/citadel/addons/pak95_opi_panorama_dir.vpk",
  "output_pak_sha256": "<sha256>",
  "gameinfo_modified_by_opi": true,
  "gameinfo_backup_sha256": "<sha256_original>",
  "patched_entries": [
    {
      "vpk_path": "panorama/styles/citadel_base_styles.vcss_c",
      "source_crc32": "0x00000000",
      "patched_crc32": "0x00000000",
      "resource_version": 3,
      "srma_action": "stripped",
      "transforms_applied": ["define_blur:ingameHudBlur->mipmapgaussian(2,2,2)", "drop_mask:text_speckle_mask_main_psd.vtex"],
      "bytes_before": 0,
      "bytes_after": 0
    }
  ],
  "conflicts_detected": []
}
```

#### C. Regras de Parser / Transformação Semântica de CSS (Via A)
Operar em **tokens/blocos AST** (preservando strings, comentários, `@keyframes`, blocos aninhados e ordem das regras — **sem** diff por linha):
1. `@define` blur: `^(\s*gaussian\s*\([^)]+\))` → `mipmapgaussian(...)` (preset *Balanced*) ou `none` (preset *UltraLow*).
2. Declarações `blur:` e `world-blur:`: se valor for chamada direta `gaussian(...)`, reescrever conforme `blur_policy`; se referenciar `ingameHudBlur`, já é coberto pelo `@define` em `citadel_base_styles.css`.
3. Declarações `box-shadow:`: remover ou substituir por `none` **exceto** seletores `:focus`/`:keyboardfocus` (acessibilidade). Dentro de `@keyframes`, sempre remover `box-shadow` quando `remove_box_shadow_in_keyframes == true` (elimina `quickbuy_pulse` e `hud_escape_menu`).
4. Declarações `opacity-mask:`: se a URL contiver item de `remove_decorative_opacity_masks` (e **não** estiver em `preserve_structural_masks`), **apagar a declaração inteira** (e também `opacity-mask-scale` / `opacity-mask-position` irmãs no mesmo bloco). **Nunca emitir `opacity-mask: none;`!**
5. `transition-duration:`: em arquivos na allowlist de HUD quente/menus, reescrever para `0s` (no preset *Balanced*, preservar apenas se `transition-property` for exclusivamente `opacity` em tooltips/fades de leitura).
6. `animation-iteration-count:`: reescrever `infinite` → `1` (ou `animation-name: none; animation-duration: 0s;`) **apenas** se `animation-name` não estiver em `preserve_critical_animation_names` (ou se for arquivo explicitamente decorativo como `xmas_2026_snow.css`).
7. **Gate obrigatório `EngineLimitsValidator`:** antes de reserializar qualquer `.vcss_c`, verificar `selectorListBytes <= 2047`, `selectorChars <= 256`, `propertyValueBytes <= 4095`, `defineBytes <= 1023`, propriedades presentes na lista de 140 propriedades da `panorama.dll`, apenas `@define`/`@keyframes`/`@import`, sem `+`/`~`, e ausência de `opacity-mask: none` (baseado em `hp_colors_rewrite_v3/tools/lib/stylesheets.js` `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/hp_colors_rewrite_v3/tools/lib/stylesheets.js]`).

### 6.3. Fluxo de Execução

**Fluxo Via A (Aplicação e Auto-Update):**
1. Verificar se `deadlock.exe` está fechado (recusar modificação com jogo aberto).
2. Calcular hash de `game/citadel/pak01_dir.vpk` e `steam.inf`. Se igual ao `opi_panorama_manifest.json` e o preset não mudou, não fazer nada (idempotente).
3. Escanear `game/citadel/addons/*.vpk` existentes; alertar sobre qualquer colisão em `.vcss_c` alvo.
4. Extrair apenas os `.vcss_c` alvo do `pak01_dir.vpk` (nunca copiar o VPK inteiro!).
5. Parsear `Resource` (`HeaderVersion == 12`) → bloco `DATA` (`CRC32`, `ImageEntry[]`, CSS UTF-8) → `SemanticCssPatcher` → `EngineLimitsValidator`.
6. Reserializar `.vcss_c` (recalculando `CRC32` do bloco `DATA`, tratando `SrMa` conforme política validada no Experimento 1), empacotar VPK com árvore ordenada (`pak95_opi_panorama_dir.vpk`).
7. Garantir `Game citadel/addons` em `gameinfo.gi` (com backup SHA-256) e gravar `opi_panorama_manifest.json`.
8. **Rollback (1 clique):** remover `pak95_opi_panorama_dir.vpk` e, se `gameinfo_modified_by_opi == true` e nenhum outro mod estiver em `addons/`, restaurar `gameinfo.gi` a partir do backup.

**Fluxo Via B (Runtime Governador — somente se opt-in):**
1. Validar assinaturas `g_hudGlobal`, `g_uiEngineGlobal`, `CUIEngine::RunScript` (`panorama.dll`) e exports `tier0.dll` (`LoggingSystem_RegisterLoggingListener` / `LoggingSystem_UnregisterLoggingListener`). Em qualquer mismatch: abortar silenciosamente Via B e registrar log.
2. Instalar hook `WH_GETMESSAGE` na thread da janela do jogo (mesma filtragem de janelas próprias de `HudTopBar.cpp`).
3. Monitorar frametime (amostrado via `Present` / loop de frame). Aplicar filtro EMA + histerese (`spike_enter_ms` por `300ms` → entra; `< spike_exit_ms` por `3000ms` → sai; cooldown mínimo `5000ms`).
4. Enfileirar IIFE segura (guardando `$.GetContextPanel()` e `el.IsValid()`, usando `JsonString()` para strings dinâmicas, **sem** `FindChildTraverse` repetido — cachear referências no objeto global `globalThis.__OpiState`).
5. Para cada propriedade alterada dinamicamente, salvar o estado original (ou usar `null` para limpar `style.*`).
6. Probe esparso (`5000ms`): emitir `$.Msg('[DeadlockOPI:UI] ' + JSON.stringify({ts, panels_top, panels_minimap, hud_class}))` capturado em memória pelo listener `tier0.dll` (zero disk I/O).
7. No `Shutdown()` (unload ou desativação do toggle): executar `kRestoreScript` (timeout 2s), desregistrar `ILoggingListener`, chamar `UnhookWindowsHookEx`.

### 6.4. Estratégia de Testes Offline (Linux) + Validação Windows

1. **Testes offline em Linux (sem `deadlock.exe`):**
   - **Unit tests do `SemanticCssPatcher` + `EngineLimitsValidator`:** rodar contra os 287 arquivos `.css` reais de `SteamTracking/GameTracking-Deadlock` (zero `opacity-mask: none`, zero violação de `2047`/`256`/`4095`/`1023` bytes, preservação de máscaras estruturais e animações críticas, idempotência: `patch(patch(css)) == patch(css)`).
   - **Round-trip binário `.vcss_c`:** testar leitura → modificação → reserialização → releitura com `ValveResourceFormat` (espelhando `ResourceWriteTest.cs`, incluindo casos `Version >= 3` com `CRC32` por imagem e `Version == 2` sem CRC, e casos com/sem `SrMa`).
   - **Empacotamento determinístico VPK:** verificar que duas execuções consecutivas produzem o mesmo SHA-256 e que o `Source2Viewer-CLI --vpk_verify` valida checksums e assinatura estrutural do VPK gerado.
   - **Unit tests offline da Via B (emulação JS + C++):** adaptar o padrão VM (`hp-colors-panorama-test-adapter.js`) para validar que as IIFEs emitidas não lançam exceções com painéis ausentes (`IsValid() == false`), não acumulam `$.Schedule`, cacheiam referências e **restauram 100%** das propriedades e classes no `kRestoreScript`. Testar máquina de estados da histerese (sem *flapping* em frametimes oscilantes).
2. **Validação em Windows (Deadlock real):**
   - Executar com `-dev -tools` (VConsole F8 + Panorama Debugger F7) em modo `-insecure` / partida de bots ou replay fixo (como no harness `gameinfo_bench/harness3.py` `[CONFIRMADO EM FONTE: https://github.com/Hantu-Raya/Deadlock-mods-collection/blob/master/fps/gameinfo_bench/README.md]`).
   - Critério de aprovação funcional: **zero** erros `FATAL ERROR: Unable to find child`, `Failed to parse selector`, `Invalid property name`, `Selector exceeds temp buffer size` no `console.log` após percorrer menu ESC, loja, scoreboard, sandbox 6v6 e tela pós-jogo.
   - Critério de aprovação de performance: protocolo ABBA (mínimo 2 pares, ideal 5 pares) com **Intel PresentMon** (`pm_fps`, `pm_low1_fps` P99, `pm_low01_fps` P99.9, `pm_display_latency_avg_ms`, `pm_dropped_pct`) + ETW com `FrameAccumulateTime` habilitado. **Manter apenas transformações cujo ganho supere o ruído estatístico (~3% em ABBA, ~1–2% em 5+ pares segundo `gameinfo_bench/README.md`).**

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

> Todos os itens abaixo são `[HIPÓTESE A VALIDAR IN-GAME]` e devem ser executados em Windows antes de promover qualquer otimização para *default* no `DeadlockOPI.exe`.

| ID | Experimento | Perfil alvo | Procedimento / Métrica de sucesso | Decisão guiada pelo resultado |
|---|---|---|---|---|
| **EXP-01** *(Prioridade máxima)* | **Aceitação de `.vcss_c` reserializado sem `resourcecompiler.exe`** | Todos | Extrair `citadel_base_styles.vcss_c` e `hud_quickbuy.vcss_c` do `pak01_dir.vpk`, patchar `DATA` + recalcular `CRC32` via `ValveResourceFormat` (`Resource.Serialize()`), testar 3 variantes em `addons/pak95_dir.vpk`: (a) `SrMa` original mantido, (b) `SrMa` removido, (c) `SrMa` recomputado. Abrir Deadlock com `-vconsole` e verificar carregamento visual + ausência de erros/crashes. | Se (a) ou (b) carregar limpo: **Zero-CSDK confirmado!** Se falhar: investigar `REDI.FileCRC` / versão ou cair para `Reduced_CSDK_12`. |
| **EXP-02** | **Aceitação de `.vxml_c` sem `LaCo` (fallback para `DATA`)** | Todos | Remover bloco `LaCo` de um `.vxml_c` simples (ex.: `hud_paused.vxml_c`) mantendo `DATA` atualizado. Verificar se `panorama.dll` carrega ou recusa. | Define se futuros patches de XML (se necessários) exigem serializador `LaCo` BinaryKV3 ou `resourcecompiler.exe`. |
| **EXP-03** | **Baseline isolado de blur: `gaussian` vs `mipmapgaussian` vs `none`** | A, C | A/B/C/A em replay fixo de 5–8 min (1600×900 ou 1280×720 em iGPU/VRAM 2–4 GB): (A) stock `gaussian(2,2,2)`, (B) `mipmapgaussian(2,2,2)`, (C) `none` + remoção dos 14 `gaussian()` diretos. Medir `PresentMon` avg/1%/0.1% low e uso de GPU/VRAM. | Resolve o debate de `#4361` no contexto real do Deadlock (evita shipped *placebo*). |
| **EXP-04** | **Isolamento de `box-shadow`, `opacity-mask` decorativas e animações infinitas (Via A)** | A, B, C | ABBA em replay fixo separando: **Arm 1:** só `box-shadow` removido; **Arm 2:** só `opacity-mask` decorativas removidas; **Arm 3:** só `transition-duration: 0s` + `@keyframes` infinitos decorativos desligados; **Arm 4:** combinado. Medir `PresentMon` + tempo de CPU de `panorama.dll` no ETW com `FrameAccumulateTime`. | Define quais transforms entram nos presets *Safe*, *Balanced* e *UltraLow*. |
| **EXP-05** | **Status real das ConVars Panorama (`developmentonly hidden`) em build release** | A, B | Testar em VConsole e `gameinfo.gi` (sem `cvar_unhide`): `panorama_disable_blur`, `panorama_disable_box_shadow`, `panorama_disable_draw_text_shadow`, `panorama_allow_transitions`, `panorama_worldpanel_update_culling`, `panorama_disable_render_target_cache` (comparar `true` default vs `false` + `31457280`), `panorama_enable_secondary_layout_pass`, `citadel_portrait_world_renderer_off`, e confirmar se `panorama_max_fps` / `r_citadel_enable_pano_world_blur` existem mesmo ou foram removidas em Dez/2026. | Separa ConVars realmente efetivas de *dead/no-op configs*. |
| **EXP-06** | **Reprodução de `#4365` (`PanelInvalidation` loop) no Deadlock** | B, C | Varrer todos os 309 `.xml` locais do `pak01_dir.vpk` em busca de `ParticleScenePanel` (`startActive="true"`). Em partida de 30–45 min (testando abrir/fechar ESC, loja e TAB rapidamente < 0.5s), coletar ETW/VProf e checar se CPU de `panorama.dll` cresce monotonicamente com o tempo ou se segurar ESC/TAB 3s restaura FPS. | Se reproduzir: justifica priorizar patch/correção específica em painéis `ParticleScenePanel` (via Via A ou Via B). |
| **EXP-07** | **Custo de `SetHasClass('OpiCombatLowFx')` no `#Hud` vs `.vcss_c` estático (Via B)** | B, C | Em build `-insecure` com `DeadlockOPI.dll`, medir spike de frametime causado pela própria chamada `CUIEngine::RunScript` + toggle da classe no `#Hud` (isolado) versus ganho real em teamfight 6v6 usando **PresentMon**. Testar também estabilidade de `kRestoreScript` após 50 toggles seguidos e unload. | Decide se Via B `.OpiCombatLowFx` traz ganho líquido real ou apenas overhead vs Via A. |
| **EXP-08** | **Pressão de VRAM / *texture pool* UI após 45 min (Perfil A)** | A, C | Sessão contínua de 2–3 partidas (~60 min) em GPU 2–4 GB VRAM registrando `r_texture_pool_size`, uso de VRAM dedicada/compartilhada, warnings `[ResourceSystem]`/`TEXTURESTREAMING` e `blocking load` em console, comparando stock vs Via A + downscale de `paper_tile_1k_01_png.vtex`. | Valida se o Defeito 4 de `#4361` ocorre de forma mensurável no Deadlock e se downscale UI compensa o esforço de codec `.vtex_c`. |
