# Especificação Técnica 06 — Benchmark Científico, Telemetria Zero-Injection, Auto-Detecção & UX (`DeadlockOPI.exe`)

> **Documento de Pesquisa & Arquitetura (Agent-6: Benchmark, Telemetry & App UX Architect)**
> **Alvo:** `DeadlockOPI.exe` — otimizador standalone para Deadlock (Source 2 / `citadel`, Steam AppID `1422450`)
> **Escopo:** Telemetria externa (Intel PresentMon SDK v2 / ETW), Classificador Automático de Gargalo, Harness de Auto-Tuning por Replay (`.dem`), Auto-Detecção de Hardware & Motor de Recomendação, Arquitetura da Aplicação, Snapshots Transacionais, UX Minimalista e Workflow Linux CI → Windows.
> **Política de Código:** Este documento é exclusivamente especificação técnica e pesquisa — nenhum código de aplicação acompanha esta entrega.

### Convenção de Evidências e Perfis de Hardware

Toda afirmação sobre API, SDK, flag de CLI de Source 2, formato de arquivo Steam ou comportamento do jogo é explicitamente marcada como:

- **`[CONFIRMADO EM FONTE]`** — verificado diretamente em repositório oficial, documentação primária, release note, schema ou issue pública citada por URL exata.
- **`[HIPÓTESE A VALIDAR IN-GAME]`** — inferência arquitetural, limiar heurístico ou comportamento herdado de outros títulos Source 2 que exige medição empírica no Deadlock real em Windows antes de virar comportamento padrão.

**Perfis de Hardware Obrigatórios avaliados em todas as decisões:**

| Perfil | Definição | Sintomas Típicos no Deadlock |
| :--- | :--- | :--- |
| **Perfil A** | iGPU / GPU de entrada com pouca VRAM (**2–4 GB VRAM**) | Saturação de VRAM / *paging* PCIe em texturas e efeitos, `GPUBusy` próximo de `FrameTime`, ganho forte com escala de render/FSR/Vulkan ou DXVK conforme driver. |
| **Perfil B** | CPU antiga / poucos núcleos / cache L3 pequeno / **DDR3–DDR4** (possivelmente *single-channel*) | Saturação de 1–2 núcleos principais, `CPUBusy` domina em laning e lutas, sensibilidade extrema a *draw calls*, partículas, áudio, RAM lenta e *overhead* de ferramentas em segundo plano. |
| **Perfil C** | PC médio com quedas severas de **1% low / frametime** em teamfights 6v6 e **degradação progressiva após 25–45 min** | FPS médio aceitável fora de luta, porém picos de `DisplayedFrameTime` (200 FPS → <30 FPS) em teamfights intensas e piora progressiva após ~25–30 min ou 2–3 partidas seguidas `[CONFIRMADO EM FONTE]` (relatos comunitários). |

---

## 1. Resumo Executivo & Hipótese Central

### Hipótese Central

A maioria dos pacotes de "otimização" para Deadlock falha porque aplica **receitas estáticas e cegas** (`gameinfo.gi` monolítico, launch options copiadas de outros jogos e trocas de API gráfica) sem medir se o gargalo do usuário é GPU, CPU, VRAM, compilação de shaders/PSO, limite de taxa ou degradação temporal de sessão.

A hipótese central de arquitetura do `DeadlockOPI.exe` é:

> **Um otimizador só deve manter ativa uma camada de otimização se ela comprovar ganho estatisticamente acima do ruído entre execuções naquela máquina específica — usando telemetria 100% externa (zero-injection via ETW / Intel PresentMon SDK v2), snapshots transacionais reversíveis em 1 clique e um ciclo automatizado Baseline → Camada 1 → Camada 2 → Camada 3.**

### Decisões Principais Recomendadas

1. **Telemetria Zero-Injection (Fair-Play / VAC-Safe):** Usar o **Intel PresentMon API v2** (`PresentMonAPI2.dll` via `PresentMonSharedService` + `PresentMonAPI2Loader.dll`) e/ou fallback CLI `PresentMon.exe` (licença MIT) para capturar eventos ETW fora do processo `deadlock.exe` `[CONFIRMADO EM FONTE]`. **Diferença crítica frente ao `DeadlockGSI`:** diferentemente do `DeadlockGSI.dll` (que injeta DLL e faz hooks internos em `client.dll`), o `DeadlockOPI.exe` **não injeta nenhuma DLL, não lê memória do jogo e não executa hooks em `deadlock.exe`** para telemetria ou benchmark.
2. **Classificador de Gargalo Baseado em Séries Temporais:** Combinar `PM_METRIC_CPU_BUSY`, `PM_METRIC_GPU_BUSY`, `PM_METRIC_CPU_WAIT`, `PM_METRIC_GPU_WAIT`, `PM_METRIC_DISPLAYED_FRAME_TIME` (média, P99, 1% low e 0.1% low *average* e *integral*), `PM_METRIC_GPU_MEM_USED / PM_METRIC_GPU_MEM_SIZE`, `PM_METRIC_CPU_CORE_UTILITY`, `PM_METRIC_PRESENT_MODE`, `PM_METRIC_PSO_COMPILE_*` (quando D3D12 disponível) e o **delta temporal Min 5 → Min 35** para distinguir *CPU-Bound*, *GPU-Bound*, *VRAM-Bound*, *Stutter/Shader-Bound*, *Display/Cap-Bound* e *Progressive UI-Decay* `[HIPÓTESE A VALIDAR IN-GAME]` para os limiares numéricos.
3. **Auto-Tuning Científico por Replay (`.dem`) com Fallback em 3 Níveis:** Executar ablações controladas (`Baseline → Camada 1 → Camada 2 → Camada 3`) em replay `.dem` canônico (Modo 1 automatizado, Modo 2 semi-assistido e Modo 3 em `citadel_botmatch_6v6_spectator.cfg` / Sandbox / Hideout se o comando CLI de replay falhar ou mudar após patch). Só persistir camadas cujo delta supere o piso de ruído (*run-to-run variance*) com protocolo anti-viés térmico/cache (warm-up + ABBA opcional).
4. **Stack Principal Recomendada:** **C++20 Win32 + WebView2** com separação rígida em `opi_core` (CMake multiplataforma compilável e testável 100% em Linux CI com fixtures sintéticas) e `opi_platform_windows` (MSVC x64, Win32, DXGI, PresentMon C ABI, WebView2), reaproveitando padrões comprovados do `DeadlockGSI-Launcher.exe` (`settings.json`, `VERSIONINFO`, UAC `requireAdministrator`, proibição de expor tokens crus para WebView2 e testes offline sem `deadlock.exe`). **Alternativa B:** **Rust + Tauri v2**, recomendada caso o projeto priorize isolamento total do repositório legado e segurança de memória em parsers VDF/ACF/CFG acima do reuso imediato do Launcher C++.
5. **Snapshots Transacionais & Patch Guard:** Todo write em `gameinfo.gi`, `video.txt`, `autoexec.cfg`, Steam `localconfig.vdf`, `addons/*.vpk`, proxy DLLs (`dxgi.dll`/`d3d11.dll`), chaves de registro de **Vulkan Explicit Layers** e ajustes de afinidade/SO passa por um journal atômico (`PENDING → STAGED → COMMITTED`) com backup SHA-256, detecção de patch via `appmanifest_1422450.acf` (`buildid`, `LastUpdated`), proteção contra perda de alterações no `localconfig.vdf` (encerramento limpo do Steam antes de editar) e preservação de *search paths* de gerenciadores externos como o Deadlock Mod Manager.

---

## 2. O que já existe hoje (e por que não basta)

O ecossistema atual divide-se em dois blocos desconectados: **pacotes comunitários de configuração** (sem medição) e **ferramentas genéricas de telemetria** (sem aplicação segura nem auto-tuning específico do Deadlock).

| Solução Existente | Tipo | O que entrega hoje | Por que não basta para o `DeadlockOPI.exe` |
| :--- | :--- | :--- | :--- |
| **[Sqooky / Optimizationlock](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock)** (`682` stars, ativo dez/2026) e **[Deadlock-Optimization-Resources](https://github.com/Sqooky/Deadlock-Optimization-Resources)** | Configs `gameinfo.gi` / guias | Perfis comunitários de FPS e comparação qualitativa entre `-dx11`, `-vulkan` (FSR3) e DXVK no Windows `[CONFIRMADO EM FONTE]`. | Substituição manual sem *A/B test* quantitativo por máquina; não diagnostica se o PC é CPU/GPU/VRAM-bound; não faz rollback transacional nem reconciliação automática após patches. |
| **[dacooderr / OptiLock](https://github.com/dacooderr/OptiLock)** (`107` stars, ativo nov/2026) | Configs competitivas | Instruções para substituir `gameinfo.gi` inteiro visando sistemas fracos/médios `[CONFIRMADO EM FONTE]`. | Mesmo problema: troca monolítica sem prova estatística local e risco de conflito com outros mods ou patches. |
| **[deadlock-mod-manager](https://github.com/deadlock-mod-manager/deadlock-mod-manager)** (TypeScript, GPL-3.0, `698` stars) | Gerenciador de mods | Gerencia mods e permite selecionar configs públicas de performance, porém apresenta incidentes reais de conflito em `gameinfo.gi` — ex.: [Issue #875](https://github.com/deadlock-mod-manager/deadlock-mod-manager/issues/875), onde configs FPS/FOV foram sobrescritas ou falharam no parse em ~20 relatos após atualização de 13/10/2026 `[CONFIRMADO EM FONTE]`. | Não oferece benchmark PresentMon/ETW, nem classificador de gargalo, nem ablação automática por camada; além disso, mostra que qualquer ferramenta que edite `gameinfo.gi` precisa de *3-way merge* ou preservação de *search paths*. |
| **Guias Steam / `video.txt` + `autoexec.cfg`** (ex.: [Steam Guide 3330901415](https://steamcommunity.com/sharedfiles/filedetails/?id=3330901415)) | Guias manuais | Documentam o caminho `\game\citadel\cfg\`, necessidade de preservar `VendorID` e `DeviceID` no `video.txt` e uso de launch options como `-console` e `+exec autoexec.cfg` `[CONFIRMADO EM FONTE]`. | Muitos guias misturam flags legadas/placebo (ex.: flags herdadas de CS/Apex, `-preload`, `-dev`, `-high` sem prova no Deadlock) e exigem "não tocar no menu in-game senão perde tudo". |
| **[Intel PresentMon](https://github.com/GameTechDev/PresentMon)** (`v2.6.1`, MIT, API `3.5`) | Telemetria ETW + Serviço | Coleta ETW multi-vendor (Intel/AMD/NVIDIA), métricas `CPUBusy`/`GPUBusy`/`PresentMode`/`VRAM`/PSO D3D12 e serviço IPC `[CONFIRMADO EM FONTE]`. | É um motor de medição, não um otimizador: não entende `gameinfo.gi`, `localconfig.vdf`, `appmanifest_1422450.acf`, replays `.dem` nem executa rollback ou recomendação de camadas. |
| **[CapFrameX](https://www.capframex.com/blog/post/Explanation%20of%20different%20performance%20metrics)** (baseado em PresentMon) e **NVIDIA FrameView** ([guia XMG](https://help.xmg.gg/hc/en-gb/articles/37688069358365-Analysing-frametime-consistency-and-1-Low-FPS-using-NVIDIA-FrameView)) | Análise de frametime | Excelentes para captura manual e métricas avançadas (`1% low average` vs `1% low integral`, P95/P99) `[CONFIRMADO EM FONTE]`. | Exigem captura manual, interpretação humana de gráficos e não orquestram testes automatizados de configuração nem tratam degradação específica após 25–45 min. |
| **[deadlock-dolly](https://github.com/cravvnn/deadlock-dolly)** (`0.9.32-beta`, MIT) | Ferramenta de cinemática | Prova técnica de que Deadlock carrega `.dem` locais e modos *Stage* (`Hideout`, `Midtown`), mas injeta DLL helper local e exige **`-insecure`** `[CONFIRMADO EM FONTE]`. | Voltado a vídeo/animação, não a benchmark competitivo; exigir DLL injetada e `-insecure` vai contra o princípio zero-injection de uso diário. |

### Lacunas Críticas nos 3 Perfis

- **Perfil A (iGPU / 2–4 GB VRAM):** Guias genéricos frequentemente não detectam orçamento local de VRAM (`Budget`) via DXGI nem comparam de forma controlada `-dx11` vs `-vulkan` vs DXVK na mesma cena.
- **Perfil B (CPU antiga / cache pequeno / DDR3–DDR4):** Overlays pesados (ex.: apps Electron com 200–500 MB de RAM e múltiplas threads) ou coleta ETW excessiva competem diretamente pela CPU que o jogo precisa! (O PresentMon v2.6.0 atacou explicitamente o overhead de CPU do monitoramento `[CONFIRMADO EM FONTE]`.)
- **Perfil C (Quedas 6v6 e degradação 25–45 min):** Benchmarks curtos de 30 s no Hideout não detectam degradação progressiva pós-25–30 min nem picos de frametime de lutas 6v6. Relatos na comunidade em `r/DeadlockTheGame` ([25–30 min FPS drop](https://www.reddit.com/r/DeadlockTheGame/comments/1n4i3ra/massive_fps_drops_after_2530_minutes_not_tied_to/) e [stutters após 1–2 partidas](https://www.reddit.com/r/DeadlockTheGame/comments/1wz5hyu/im_getting_bad_frame_stutters_every_match/)) mostram que esse padrão exige monitoramento de **tendência longitudinal** durante partidas reais `[CONFIRMADO EM FONTE]`.

---

## 3. Alternativas Técnicas Exploradas

### 3.1 Conservadora / Zero-Injection

- **Telemetria:** Exclusivamente `PresentMonAPI2` / `PresentMon.exe` CLI (ETW externo) + APIs read-only Win32/DXGI (`GetLogicalProcessorInformationEx`, `IDXGIAdapter3::QueryVideoMemoryInfo`, `GlobalMemoryStatusEx`, `IOCTL_STORAGE_QUERY_PROPERTY`).
- **Otimizações aplicadas:** Apenas arquivos oficiais/nativos suportados pelo engine (`video.txt`, `autoexec.cfg`, `LaunchOptions` no `localconfig.vdf` com backup) + alertas de hardware/SO (ex.: single-channel RAM, HDD, Steam Game Recording ligado `[CONFIRMADO EM FONTE]` como causa de queda em alguns relatos).
- **Benchmark:** Captura passiva de sessões reais ou modo semi-assistido (usuário abre replay/Sandbox manualmente, app mede via ETW).
- **Vantagens:** Risco zero de conflito com anti-cheat (`VAC`/anti-cheat próprio do Deadlock em evolução), zero DLL proxy, zero alteração de registro do sistema.
- **Limitações:** Não aplica camadas agressivas (`gameinfo.gi` reduzido, VPKs de textura/partícula ou DXVK); automação de replay depende de ação humana no Modo 2.
- **Aderência por perfil:** Excelente para **Perfil B** (overhead mínimo) e ótima linha de base segura para **A e C**.

### 3.2 Balanceada *(Recomendada como Padrão)*

- **Telemetria:** `PresentMonAPI2` (com fallback automático para `PresentMon.exe` CLI se `PresentMonSharedService` não estiver instalado) + coleta longitudinal leve em sessão real (1 Hz agregado + ring-buffer de frames críticos para detectar degradação Min 5 → Min 35).
- **Otimizações em camadas opt-in:**
  - Camada 0 (Zero-Injection): `video.txt`, `autoexec.cfg`, `LaunchOptions` (`-dx11` / `-vulkan`), avisos de SO (Steam Recording, VRR/FSE vs Borderless, driver).
  - Camada 1 (Config Engine): Edição cirúrgica e *3-way merge* de `gameinfo.gi` (respeitando *search paths* de mods existentes!).
  - Camada 2 (Experimental / Assets): VPKs em `citadel/addons/` (quarentena reversível, badge `Mod Config`).
  - Camada 3 (Experimental / Backend): DXVK-Windows (`d3d11.dll`/`dxgi.dll`) ou ajustes de Vulkan Explicit Layer — **desativada por padrão**, exigindo confirmação explícita e badge `Experimental / Proxy DLL`.
- **Benchmark:** Harness **Baseline → Camada 1 → Camada 2 → Camada 3** com `.dem` automatizado (se CLI validada) ou fallback Sandbox/botmatch.
- **Vantagens:** Combina segurança máxima por padrão com ganho mensurável real para quem precisa de intervenções mais profundas.
- **Aderência por perfil:** Equilíbrio ideal para **Perfis A, B e C**.

### 3.3 Agressiva

- **Telemetria + Controle Ativo:** Incluir monitoramento de processos em segundo plano, *affinity pinning* forçado (ex.: travar `deadlock.exe` em P-cores ou CCD específico via `SetProcessAffinityMask`), alteração de plano de energia Windows, HAGS (`HwSchMode`), prioridade `HIGH_PRIORITY_CLASS`, proxy DLLs (DXVK/ReShade/upscalers), modificação de registro `HKLM\SOFTWARE\Khronos\Vulkan\ExplicitLayers` e automação de memória/trimming em runtime.
- **Descartado / Não recomendado como padrão:**
  - Injeção de DLL em `deadlock.exe` (como `DeadlockGSI.dll` ou `deadlock-dolly`) para coletar FPS ou comandos Panorama **é explicitamente rejeitada** no `DeadlockOPI.exe`, pois viola o requisito zero-injection e amplia superfície de risco de anti-cheat `[CONFIRMADO EM FONTE]` (o próprio `deadlock-dolly` instrui uso exclusivo com `-insecure` e "at your own risk").
  - "Memory cleaners" periódicos e `HIGH_PRIORITY_CLASS` cego em CPUs de poucos núcleos (**Perfil B**) podem causar *starvation* de threads de áudio, DWM e driver de GPU, piorando 0.1% low `[HIPÓTESE A VALIDAR IN-GAME]`.
- **Uso aceitável:** Apenas toggles isolados com badge `Requer Admin / Experimental`, sujeitos ao mesmo gate estatístico de aprovação (só permanece se melhorar 1% low acima do ruído).

### 3.4 Inédita — O que ainda não existe

1. **Auto-Tuning Científico por Replay (`.dem`) com Gate Estatístico e Ablação:** Hoje, nenhum otimizador de Deadlock (OptiLock, Optimizationlock, Deadlock Mod Manager) executa automaticamente uma bateria controlada sobre um replay 6v6 local, mede `CPUBusy`, `GPUBusy`, P99, `1% low` (*average* e *integral*), `0.1% low` e VRAM via ETW externo, descarta ruído térmico/shader cache e **auto-reverte qualquer camada que não provou ganho real naquele PC**.
2. **Classificador de "Progressive UI-Decay / Session Decay" (Min 5 vs Min 35):** Ferramentas como CapFrameX/PresentMon analisam uma captura curta de 20–120 s como uma série estacionária. O `DeadlockOPI.exe` introduz um **monitor de deriva intra-sessão** (comparando janelas equivalentes de carga entre o minuto 5 e o minuto 35, mais comparação partida 1 vs partida 2), quantificando a degradação sem injetar nada no jogo — e, opcionalmente, correlacionando com `match_time` **somente** se o usuário optar por integrar externamente com uma fonte local de estado (nunca obrigatória).
3. **Scorecard Privado & Diff Transacional Patch-Aware:** Unificação de *patch detection* (`appmanifest_1422450.acf`), *3-way merge* de `gameinfo.gi` (coexistência pacífica com Deadlock Mod Manager) e exportação **anônima por construção** (preview do JSON sanitizado antes de salvar) para permitir comparar configs reais entre usuários com hardware parecido sem qualquer telemetria em nuvem invasiva.

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1 Telemetria Externa via Intel PresentMon SDK v2 / ETW

**Fatos confirmados diretamente no repositório `GameTechDev/PresentMon` (`v2.6.1`, publicada em 2026-12-04, `PM_API_VERSION` `3.5`, licença MIT):**

- **Licença e arquitetura de serviço:** MIT (`Copyright (C) 2017-2024 Intel Corporation`) `[CONFIRMADO EM FONTE]` ([PresentMonAPI.h](https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2/PresentMonAPI.h)). A partir da versão 2.3.1, o instalador do PresentMon Service implanta `PresentMonAPI2.dll` junto ao serviço `PresentMonSharedService`. A documentação oficial **proíbe explicitamente** que clientes distribuam uma cópia privada de `PresentMonAPI2.dll` (sem garantia de compatibilidade binária com o serviço); deve-se incluir `PresentMonAPI.h`, linkar `PresentMonAPI2Loader.lib` e distribuir apenas `PresentMonAPI2Loader.dll` ao lado do executável `[CONFIRMADO EM FONTE]` ([README-Service.md](https://github.com/GameTechDev/PresentMon/blob/main/README-Service.md)).
  - **Consequência de distribuição:** O `DeadlockOPI.exe` deve adotar **estratégia dupla**: (1) consumir `PresentMonAPI2` se `PresentMonSharedService` estiver presente (ou oferecer instalação guiada do MSI oficial do PresentMon verificando hash SHA-256); (2) fallback transparente para `PresentMon.exe` console CLI (ou CSV `--output_stdout --v2_metrics`) `[CONFIRMADO EM FONTE]` ([README-ConsoleApplication.md](https://github.com/GameTechDev/PresentMon/blob/main/README-ConsoleApplication.md)).
- **Descoberta do serviço e recuperação:** `PresentMonAPI2Loader` localiza o caminho da middleware DLL via registro `HKEY_LOCAL_MACHINE` (`Registry.h` / `pmLoaderSetPathToMiddlewareDll_`) `[CONFIRMADO EM FONTE]` ([Registry.h](https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2Loader/Registry.h), [Loader.h](https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2Loader/Loader.h)). Se o serviço reiniciar via SCM (`sc.exe start PresentMonSharedService --recovery-fail-count %1%`, até 4 tentativas com backoff de 2 s, 15 s, 60 s e 5 min, resetando após 30 min sem falha), sessões abertas **não reconectam automaticamente**: a próxima chamada retorna `PM_STATUS_SESSION_NOT_OPEN`, exigindo que o cliente reabra a sessão `[CONFIRMADO EM FONTE]` ([README-Service.md](https://github.com/GameTechDev/PresentMon/blob/main/README-Service.md)).
- **Métricas reais disponíveis em `PresentMonAPI.h` v3.5 & `metrics.csv`:** `[CONFIRMADO EM FONTE]` ([PresentMonAPI.h](https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2/PresentMonAPI.h), [metrics.csv](https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/metrics.csv))

| Conceito de Diagnóstico | Enum Real (`PresentMonAPI.h` v3.5) | Tipo / Observações Verificadas |
| :--- | :--- | :--- |
| Frametime (CPU / Display / Present) | `PM_METRIC_CPU_FRAME_TIME`, `PM_METRIC_DISPLAYED_FRAME_TIME`, `PM_METRIC_PRESENTED_FRAME_TIME`, `PM_METRIC_BETWEEN_PRESENTS` | `CPU_FRAME_TIME` (início frame N → N+1); `DISPLAYED_FRAME_TIME` mede intervalo real exibido; `BETWEEN_PRESENTS` mede intervalo entre chamadas `Present()`. |
| Início do frame | `PM_METRIC_CPU_START_TIME`, `PM_METRIC_CPU_START_QPC` | Timestamp em segundos ou QPC. |
| CPU Busy / Wait | `PM_METRIC_CPU_BUSY`, `PM_METRIC_CPU_WAIT` | Tempo de CPU trabalhando antes de apresentar vs esperando antes do próximo frame. |
| GPU Busy / Wait / Time | `PM_METRIC_GPU_BUSY`, `PM_METRIC_GPU_WAIT`, `PM_METRIC_GPU_TIME` | `GPU_BUSY`: tempo em que ao menos uma engine GPU executa trabalho do processo-alvo. |
| Latências | `PM_METRIC_GPU_LATENCY`, `PM_METRIC_DISPLAY_LATENCY`, `PM_METRIC_CLICK_TO_PHOTON_LATENCY`, `PM_METRIC_ALL_INPUT_TO_PHOTON_LATENCY`, `PM_METRIC_PC_LATENCY`, `PM_METRIC_RENDER_PRESENT_LATENCY` | Disponibilidade de `PC_LATENCY` depende de instrumentação da aplicação. |
| Modo & Runtime de Apresentação | `PM_METRIC_PRESENT_MODE`, `PM_METRIC_PRESENT_RUNTIME`, `PM_METRIC_SYNC_INTERVAL`, `PM_METRIC_ALLOWS_TEARING`, `PM_METRIC_DROPPED_FRAMES` | Enum `PM_PRESENT_MODE` inclui `HARDWARE_LEGACY_FLIP`, `HARDWARE_INDEPENDENT_FLIP`, `COMPOSED_FLIP`, `COMPOSED_COPY_WITH_GPU_GDI`, `HARDWARE_COMPOSED_INDEPENDENT_FLIP` (`=8`). `PM_GRAPHICS_RUNTIME`: `UNKNOWN`, `DXGI`, `D3D9`. |
| Memória / VRAM (via NVAPI/ADL/IGCL/WMI) | `PM_METRIC_GPU_MEM_SIZE`, `PM_METRIC_GPU_MEM_USED`, `PM_METRIC_GPU_MEM_UTILIZATION`, `PM_METRIC_GPU_MEM_READ_BANDWIDTH`, `PM_METRIC_GPU_MEM_WRITE_BANDWIDTH` | Em `v2.6.0`, VRAM dedicada AMD via ADL foi validada contra valores reportados pelo Windows `[CONFIRMADO EM FONTE]` ([v2.6.0](https://github.com/GameTechDev/PresentMon/releases/tag/v2.6.0)). Nem todo sensor existe em toda GPU — checar `pmGetIntrospectionRoot`. |
| CPU por núcleo & Throttling | `PM_METRIC_CPU_UTILIZATION`, `PM_METRIC_CPU_CORE_UTILITY`, `PM_METRIC_CPU_FREQUENCY`, `PM_METRIC_CPU_TEMPERATURE`, `PM_METRIC_GPU_POWER_LIMITED`, `PM_METRIC_GPU_TEMPERATURE_LIMITED`, `PM_METRIC_GPU_UTILIZATION_LIMITED` | Permite detectar **single-core pinning** (Perfil B) e **thermal throttling** (invalidando benchmark!). |
| Compilação de Shaders / PSO | `PM_METRIC_PSO_COMPILE_COUNT`, `PM_METRIC_PSO_COMPILE_TIME`, `PM_METRIC_PSO_COMPILE_BUSY_PERCENT` | **Atenção:** A release note `v2.6.0` confirma explicitamente rastreamento via ETW para **D3D12** `[CONFIRMADO EM FONTE]` ([v2.6.0](https://github.com/GameTechDev/PresentMon/releases/tag/v2.6.0)). Suporte a DX11/Vulkan no Deadlock deve ser tratado como **`[HIPÓTESE A VALIDAR IN-GAME]`** (verificar `PM_METRIC_AVAILABILITY`). |
| Simulação & Frame Generation | `PM_METRIC_SIMULATION_FPS`, `PM_METRIC_SIMULATION_FRAME_TIME`, `PM_METRIC_FRAME_TYPE` | `PM_FRAME_TYPE` detecta `INTEL_XEFG (50)`, `AMD_AFMF (100)`, `AMD_FSR_FG (101)`. |
| Estatísticas nativas (Dynamic Query) | `PM_STAT_AVG`, `PM_STAT_PERCENTILE_99`, `PM_STAT_PERCENTILE_95`, `PM_STAT_PERCENTILE_90`, `PM_STAT_PERCENTILE_01`, `PM_STAT_PERCENTILE_05`, `PM_STAT_PERCENTILE_10`, `PM_STAT_MAX`, `PM_STAT_MIN` | Suporta janela deslizante `windowSizeMs` via `pmRegisterDynamicQuery`, além da fila bruta por frame `pmRegisterFrameQuery` + `pmConsumeFrames`. |
| Controle de Polling / Overhead | `pmSetTelemetryPollingPeriod` (`50–5000 ms`), `pmSetEtwFlushPeriod` (`8–1000 ms`) | Permite reduzir drasticamente overhead em **Perfil B** (ex.: `telemetry=500 ms`, `etwFlush=250 ms` em sessão longa). Além disso, `v2.6.1` fez threads do serviço dormirem em eventos em vez de polling 100–250 ms em idle `[CONFIRMADO EM FONTE]` ([v2.6.1](https://github.com/GameTechDev/PresentMon/releases/tag/v2.6.1)). |

> **Nota sobre nomes de métricas:** Os nomes conceituais citados em literatura de benchmark (`FrameTime`, `CPUStartTime`, `CPUBusy`, `GPUWait`, `ClickToPhoton`, etc.) mapeiam diretamente para os enumeradores `PM_METRIC_*` listados acima. Para `PM_METRIC_GPU_MEM_USED` indisponível (ex.: iGPUs antigas onde o vendor provider retorna `NOT_SUPPORTED_BY_DEVICE`), o `DeadlockOPI.exe` recorre ao adaptador nativo `IDXGIAdapter3::QueryVideoMemoryInfo` (local/non-local budget) e, opcionalmente, PDH Windows (`GPU Adapter Memory`). `[CONFIRMADO EM FONTE]` ([IDXGIAdapter3::QueryVideoMemoryInfo](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo)).

- **Requisitos de Permissão (ETW):** O `README.md` e a [Issue #96](https://github.com/GameTechDev/PresentMon/issues/96) confirmam que o PresentMon exige **privilégio de Administrador** ou conta membro do grupo **`Performance Log Users`**; sem isso, retorna `failed to start trace session (access denied)`. Além disso, **sem admin**, processos de outros usuários ou vida curta aparecem como `<unknown>` e não podem ser filtrados por `--process_name` `[CONFIRMADO EM FONTE]` ([README.md](https://github.com/GameTechDev/PresentMon/blob/main/README.md)).
  - **Sinergia com `DeadlockGSI-Launcher.exe`:** Como o Launcher legado já opera com manifesto UAC `requireAdministrator` (`payload-assets-pipeline.md`), executar o `DeadlockOPI.exe` (ou um worker helper elevado apenas durante captura) garante resolução confiável de `deadlock.exe` por PID e nome. Uma alternativa futura sem UAC contínuo é adicionar o usuário ao grupo `Performance Log Users` no instalador (requer logoff/reboot), filtrando estritamente por PID via `pmStartTrackingProcess`.
- **Caveats Técnicos Críticos do PresentMon:**
  1. **Vulkan / OpenGL (`Runtime = "Other"`):** O `README.md` alerta que aplicações não-DXGI têm menos instrumentação de apresentação (`CPUFramePacingStall` = 0; `CPUFrameTime` e latências derivadas podem ser menos precisas) `[CONFIRMADO EM FONTE]` ([README.md](https://github.com/GameTechDev/PresentMon/blob/main/README.md)). Em GPUs NVIDIA, o modo *"Prefer layered on DXGI Swapchain"* pode fazer Vulkan aparecer como DXGI (`Hardware Composed: Independent Flip`), **porém** existem bugs documentados de driver/OS em cenários específicos — ex.: queda de ~50% de FPS reportada em [xemu #2845](https://github.com/xemu-project/xemu/issues/2845) e vazamento de memória / ~3 FPS em captura Discord com 2 monitores estendidos em Windows 11 24H2+ em [Windows-Dev-Performance #139](https://github.com/microsoft/Windows-Dev-Performance/issues/139) `[CONFIRMADO EM FONTE]`. **Portanto, nunca forçar esse toggle automaticamente!**
  2. **HAGS (Hardware-Accelerated GPU Scheduling):** O `README.md` avisa que com HWS/HAGS habilitado, métricas como `msUntilRenderStart`, `msUntilRenderComplete` e `msGPUActive` (`PM_METRIC_GPU_BUSY`) podem reportar ~0.5 ms a mais/mais tarde `[CONFIRMADO EM FONTE]`. O classificador deve ler o estado de HAGS e usar margem de histerese (+0.75 ms) ou preferir deltas relativos (`Baseline` vs `Camada N` no mesmo estado de SO).
  3. **Introspecção obrigatória:** Nunca assumir que toda métrica existe. Sempre chamar `pmGetIntrospectionRoot` e checar `PM_METRIC_AVAILABILITY_AVAILABLE` antes de alimentar o classificador (`NOT_SUPPORTED_BY_DEVICE` vs `NOT_EXPORTED_BY_SOURCE` vs `NOT_IMPLEMENTED_BY_PRESENTMON`) `[CONFIRMADO EM FONTE]` ([PresentMonAPI.h](https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2/PresentMonAPI.h)).
  4. **Overhead reportado em `v2.6.0`:** Notícia técnica sobre a release `v2.6.0` cita redução de 78% no overhead de CPU de monitoramento (set/2026) `[CONFIRMADO EM FONTE]` ([WindowsForum](https://windowsforum.com/news/intel-presentmon-2-6-0-cuts-cpu-monitoring-overhead-78-and-adds-game-experience-overlay.446125/)), reforçando a escolha de `PresentMon >= 2.6.1` para proteger o **Perfil B**.

### 4.2 Classificador Automático de Gargalo (Design Determinístico)

O classificador opera sobre janelas de frames **exclusivamente em foreground** (descartando Alt-Tab, telas de loading e janelas de *pause*). Limiares exatos abaixo são **`[HIPÓTESE A VALIDAR IN-GAME]`** e serão calibrados no Experimento E2 (Seção 7):

| Classe de Gargalo | Assinatura Temporal (sobre janela estacionária de combate / replay) | Causa Provável / Ação Sugerida |
| :--- | :--- | :--- |
| **`GPU-Bound`** | `median(GPUBusy / CPUFrameTime) >= 0.85` E `GPUBusy > CPUBusy * 1.15` E `GPUWait / CPUFrameTime <= 0.15` (GPU ocupada quase o quadro inteiro, sem bolhas). | Escala de render / FSR2 (DX11) / FSR3 (Vulkan), sombras, pós-processamento, resolução interna (**Perfil A**). |
| **`VRAM-Bound`** | `GPUMemUsed / Budget >= 0.90` (DXGI `IDXGIAdapter3`) OU `PM_METRIC_GPU_MEM_UTILIZATION >= 92%` acompanhado de `GPULatency`/frametime spikes e `NonLocalUsage` crescente em dGPU. | Reduzir qualidade de textura/streaming/cache; em **Perfil A (2–4 GB)**, priorizar texturas baixas e fechamento de abas/overlays que disputam VRAM. |
| **`CPU-Bound`** | `median(CPUBusy / CPUFrameTime) >= 0.80` E `GPUWait / CPUFrameTime >= 0.25` E (`CPUBusy > GPUBusy * 1.15` OU `max(CPU_CORE_UTILITY[]) >= 90%` mesmo com CPU total < 50%). | Reduzir draw calls/partículas/física/áudio, avaliar `-vulkan` ou DXVK conforme CPU/GPU, checar RAM single-channel e apps de fundo (**Perfil B** e teamfights **Perfil C**). |
| **`Stutter / Shader-Bound`** | Média de FPS aceitável, porém `P99 / median(DisplayedFrameTime) >= 2.5` OU `(AvgFPS - 1%LowAvg) / AvgFPS >= 0.45`, com picos isolados > 33–50 ms que **diminuem** numa segunda passada da mesma cena (ou `PSO_COMPILE_COUNT > 0` quando D3D12). | Warm-up de shader cache, pré-aquecimento pós-patch, avaliar DXVK async/GPL (quando aplicável e seguro) ou HDD → SSD se picos coincidirem com I/O. |
| **`Display / Cap-Bound`** | `SyncInterval >= 1` OU `CV(DisplayedFrameTime) < 0.04` com `CPUBusy` e `GPUBusy` ambos muito abaixo de `CPUFrameTime` (ex.: `max(CPUBusy, GPUBusy) < 0.70 * CPUFrameTime`) OU `PresentMode` em `COMPOSED_*` travado na taxa do monitor. | Revisar `fps_max`, VSync, modo Fullscreen vs Borderless (Flip Model), e confirmar se o limite é intencional (VRR / economia térmica). |
| **`Progressive UI-Decay`** | Comparando duas janelas de carga equivalente (`W_early`: min 3–8 vs `W_late`: min 25–40): `median(FrameTime_late) / median(FrameTime_early) >= 1.25` OU `1%Low_late / 1%Low_early <= 0.75`, **sem** aumento proporcional de `GPU_TEMPERATURE_LIMITED` / queda de clock GPU/CPU (`<= 5%`), ou piora clara entre Partida 1 e Partida 2. | Alerta de degradação progressiva (**Perfil C**): recomendar restart do jogo entre partidas, checar vazamento de memória do processo (`WorkingSet`/`PrivateBytes`), testar textura baixa e monitorar captura Discord/Steam Recording (`[CONFIRMADO EM FONTE]` relato comunitário de redução/fix em casos de captura e textura). |
| **`Thermal / Power-Limited`** *(rótulo modificador)* | `PM_METRIC_GPU_TEMPERATURE_LIMITED == true` / `GPU_POWER_LIMITED == true` ou queda > 12% na frequência média GPU/CPU durante o benchmark. | **Invalida** automaticamente comparações A/B até esfriamento ou aviso de throttling ao usuário (evita falsos negativos/positivos em notebooks e iGPUs!). |

### 4.3 Automação de Replay (`.dem`) no Deadlock / Source 2

O que está **confirmado** vs **hipótese** para automação de benchmark por `.dem`:

- **`[CONFIRMADO EM FONTE]`** — O Deadlock utiliza formato de demo **`PBDEMS2`** (verificado em análise estática de `CDemoFile` em `cravvnn/deadlock-dolly`: [LOCAL_REPLAY_SERVER_PHASE0.md](https://github.com/cravvnn/deadlock-dolly/blob/main/docs/internal/LOCAL_REPLAY_SERVER_PHASE0.md)), possui `CDemoPlayer` com campo interno de limite de tick estilo `timedemo_end` (`[player+0x224]`), e suporta abertura de replays `.dem` locais via comando de console `playdemo`, além de `demo_pause` e `demo_timescale` ([STAGE2_TESTING.md](https://github.com/cravvnn/deadlock-dolly/blob/main/docs/internal/STAGE2_TESTING.md), [LOCAL_REPLAY_SERVER_PHASE0.md](https://github.com/cravvnn/deadlock-dolly/blob/main/docs/internal/LOCAL_REPLAY_SERVER_PHASE0.md)).
- **`[CONFIRMADO EM FONTE]`** — O `deadlock-dolly` inicia o Deadlock com `-dev -insecure -console` para seu fluxo de edição e carrega `.dem` locais após o *preload* de mapa e shaders ([GETTING_STARTED.md](https://github.com/cravvnn/deadlock-dolly/blob/main/docs/GETTING_STARTED.md)).
- **`[CONFIRMADO EM FONTE]`** — O repositório `SteamTracking/GameTracking-Deadlock` contém os scripts oficiais em `game/citadel/cfg/`:
  - `citadel_botmatch_6v6_spectator.cfg`: define `citadel_solo_bot_match 1`, `citadel_spawn_practice_bots 1`, `citadel_spawn_practice_bots_count 6`, `citadel_bot_attack_enemies 1`, `host_timescale 1` ([link](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/cfg/citadel_botmatch_6v6_spectator.cfg)).
  - `citadel_sandbox_match.cfg`: define `sv_cheats 1`, `citadel_coop_sandbox 1`, `citadel_allow_duplicate_heroes 1`, `host_timescale 1` ([link](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/cfg/citadel_sandbox_match.cfg)).
  - `citadel_hideout.cfg`: define `sv_temp_baseline_string_table_buffer_size 1048576` ([link](https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/cfg/citadel_hideout.cfg)).
- **`[CONFIRMADO EM FONTE]`** — Em outros títulos Source/Source 2 (CS2 / Valve Developer Wiki), existem os comandos `timedemo` ("Play a demo and report performance info"), `timedemoquit` ("Play a demo, report performance info, and then exit") e `demo_gototick` ([Valve Wiki](https://developer.valvesoftware.com/wiki/Console_Command_List/T), [CS2 Demo Commands](https://csbepro.com/cs2-console-commands/demo/)).
- **`[HIPÓTESE A VALIDAR IN-GAME]`** — **Não está confirmado** se Deadlock aceita de forma confiável, **sem `-insecure` e sem DLL injetada**:
  1. Launch options `+playdemo <nome_sem_extensao>` / `+timedemo <nome>` / `+demo_gototick <tick>` diretamente na linha de comando do `deadlock.exe` (via Steam ou subprocesso).
  2. Se `+playdemo` dispara antes ou depois do *hideout intro* / *shader preload* (o `deadlock-dolly` precisa esperar explicitamente o *preload* terminar antes de abrir a demo!).
  3. Se `timedemoquit` existe e funciona sem travar em `citadel` ou se é melhor usar `playdemo` em velocidade `1x` + PresentMon `--timed` (porque `timedemo` clássico roda o mais rápido possível fora de *real-time* e pode distorcer *audio/frame pacing* e comportamento de VSync/PresentMon!).
  4. Se `demo_gototick` exige saltar apenas para *full packets* (`DEM_FullPacket`), como observado em `tv_record` no `deadlock-dolly` (`STAGE2_TESTING.md`).

**Conclusão prática de viabilidade:** Automação `.dem` 100% *hands-free* é **média-alta em potencial, mas condicionada a validação no Windows real**. Por isso, a arquitetura **DEVE** embutir os 3 modos de execução (Modo 1 `.dem` CLI automatizado, Modo 2 `.dem` semi-assistido com comando copiado em 1 clique + detecção automática de estabilidade, e Modo 3 `citadel_botmatch_6v6_spectator.cfg` / Sandbox / Hideout).

> **Observação crucial sobre `timedemo` vs `playdemo 1x`:** Para avaliar *1% low*, *0.1% low*, *DisplayLatency* e *frame pacing* reais (especialmente em **Perfil C**), o benchmark **deve rodar em `demo_timescale 1` (`1x` tempo real)** com PresentMon — **não** em modo *uncapped fast-forward* de `timedemo`, embora `timedemo` possa servir como *sanity check* secundário caso exista no Deadlock `[HIPÓTESE A VALIDAR IN-GAME]`.

### 4.4 Auto-Detecção de Hardware (APIs Win32 / DXGI Reais)

| Subsistema | API / Estrutura Windows Verificada | Dados Extraídos | Evidência / Limitações |
| :--- | :--- | :--- | :--- |
| **CPU (Topologia P/E, Cache, NUMA)** | `GetLogicalProcessorInformationEx` + `PROCESSOR_RELATIONSHIP` (`EfficiencyClass` em `RelationProcessorCore`), `RelationCache` (L3), `__cpuid` | Vendor, núcleos físicos/lógicos, classes heterogêneas P-core vs E-core (Windows 10+), tamanho de cache L3 (pista para X3D vs cache pequeno / **Perfil B**). | `[CONFIRMADO EM FONTE]` ([PROCESSOR_RELATIONSHIP](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-processor_relationship)). Detecção de CCD/X3D exato combina L3 por grupo de núcleos + tabela local de IDs de modelo `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **GPU & VRAM (Local vs Shared)** | DXGI `IDXGIFactory` / `DXGI_ADAPTER_DESC1` (`VendorId`, `DeviceId`, `DedicatedVideoMemory`, `SharedSystemMemory`) + `IDXGIAdapter3::QueryVideoMemoryInfo` (`DXGI_MEMORY_SEGMENT_GROUP_LOCAL` / `_NON_LOCAL`) | GPU vendor/modelo, iGPU vs dGPU (VRAM dedicada baixa + alta memória compartilhada), orçamento real de VRAM (`Budget`) e uso atual (`CurrentUsage`). Complementado por `PM_INTROSPECTION_DEVICE` do PresentMon. | `[CONFIRMADO EM FONTE]` ([IDXGIAdapter3::QueryVideoMemoryInfo](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo)). Em iGPUs, distinguir VRAM reservada na BIOS (ex.: 512 MB–2 GB) de memória compartilhada evita falso positivo de "GPU de 1 GB". |
| **RAM (Total, Velocidade, Canais)** | `GlobalMemoryStatusEx` (`ullTotalPhys`, `ullAvailPhys`), `GetPhysicallyInstalledSystemMemory` e `GetSystemFirmwareTable('RSMB', 0, ...)` (SMBIOS Type 17 *Memory Device*) | RAM disponível pro SO, RAM física instalada, número de pentes populados, velocidade configurada (MT/s) e pista de tipo (DDR3/DDR4/DDR5) / *single-channel* vs *dual-channel*. | `[CONFIRMADO EM FONTE]` ([GlobalMemoryStatusEx](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-globalmemorystatusex), [GetPhysicallyInstalledSystemMemory](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getphysicallyinstalledsystemmemory), [GetSystemFirmwareTable](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getsystemfirmwaretable)). **Caveat:** Alguns OEMs/notebooks com RAM soldada preenchem SMBIOS Type 17 de forma incompleta — marcar confiança como `LOW` se incompleto `[HIPÓTESE A VALIDAR IN-GAME]`. |
| **Disco (SSD/NVMe vs HDD no caminho do Deadlock)** | `GetVolumePathNameW` → `GetVolumeNameForVolumeMountPointW` → `IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS` → `IOCTL_STORAGE_QUERY_PROPERTY` (`StorageDeviceSeekPenaltyProperty`, `StorageDeviceTrimProperty`, `StorageDeviceProperty`) | `IncursSeekPenalty` (`FALSE` ≈ SSD/NVMe), `TrimEnabled`, `BusTypeNvme`. | `[CONFIRMADO EM FONTE]` ([Microsoft Q&A Win32](https://learn.microsoft.com/en-us/questions/6003831/how-detect-disk-drive-media-type-in-win32), [Old New Thing](https://devblogs.microsoft.com/oldnewthing/20201023-00/?p=104395/)). Em RAID/discos virtualizados pode retornar `unknown`. |
| **Monitor** | `EnumDisplaySettingsW` / `QueryDisplayConfig` | Resolução nativa e refresh rate (Hz) do monitor primário / monitor do jogo. | `[HIPÓTESE A VALIDAR IN-GAME]` (validar mapeamento multi-monitor em sistemas com taxa mista 60 Hz + 144 Hz). |

### 4.5 Formatos Steam & Registro Vulkan (Snapshots Transacionais)

- **`steamapps/libraryfolders.vdf` e `steamapps/appmanifest_1422450.acf`:** Formato KeyValues (VDF texto) localizado em cada biblioteca Steam. Contém `AppState` → `appid`, `name`, `StateFlags`, `installdir`, `LastUpdated`, `UpdateResult`, `buildid` `[CONFIRMADO EM FONTE]` ([NPBruce/valkyrie #1056](https://github.com/NPBruce/valkyrie/issues/1056)). É o sinal ideal e zero-network para detectar patches do Deadlock.
- **`userdata/<account_id>/config/localconfig.vdf`:** Caminho VDF `UserLocalConfigStore.Software.Valve.Steam.apps.1422450.LaunchOptions`. **Armadilha crítica confirmada:** o Steam **sobrescreve** `localconfig.vdf` ao sair e não relê edições feitas com o cliente aberto `[CONFIRMADO EM FONTE]` ([steam-for-linux #6443](https://github.com/ValveSoftware/steam-for-linux/issues/6443), [Zendorea/steam-launch-options](https://github.com/Zendorea/steam-launch-options), [capie bootstrap README](https://github.com/capie-mods/capie/blob/main/tools/bootstrap/README.md)). O padrão seguro comprovado é: rodar `steam.exe -shutdown` (com consentimento do usuário), aguardar até 60 s pelo encerramento gracioso de `steam.exe` e todos os `steamwebhelper.exe` (**nunca** `TerminateProcess`/kill forçado!), gravar atomicamente com backup e opcionalmente reiniciar o Steam.
- **Vulkan Explicit Layers (Registro Windows):** Chaves `HKEY_LOCAL_MACHINE\SOFTWARE\Khronos\Vulkan\ExplicitLayers` e `HKEY_CURRENT_USER\SOFTWARE\Khronos\Vulkan\ExplicitLayers` (e `WOW6432Node` apenas para 32-bit, irrelevante para `deadlock.exe` x64), onde cada valor `REG_DWORD = 0` aponta para o manifesto JSON da camada `[CONFIRMADO EM FONTE]` ([Khronos Vulkan-Loader Docs](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md)). **Armadilha confirmada:** atualizações de driver de GPU podem limpar `HKLM\...\ExplicitLayers` ([Khronos Vulkan-Ecosystem #38](https://github.com/KhronosGroupArchives/Vulkan-Ecosystem/issues/38)) — portanto, o motor de drift deve monitorar essa chave caso camadas Vulkan sejam usadas.
- **Coexistência de `gameinfo.gi`:** Como visto em `deadlock-mod-manager #875` (`[CONFIRMADO EM FONTE]`), apagar ou resetar `gameinfo.gi` inteiro destrói configurações/mods de usuários. O parser precisa operar em modo **patch estrutural / 3-way merge** preservando blocos `SearchPaths` alheios.

### 4.6 Comparação Técnica de Stacks para `DeadlockOPI.exe`

| Critério | **1. C++20 Win32 + WebView2** | **2. Rust + Tauri v2** | **3. C# / .NET Native AOT** |
| :--- | :--- | :--- | :--- |
| **Tamanho do binário** | Mínimo (ex.: ~1–4 MB com `/MT` + loader estático WebView2, sem bundled Chromium). | ~5–15 MB típico (apps simples < 3–5 MB usando WebView2/WebKit do SO) `[CONFIRMADO EM FONTE]` ([Tauri docs](https://v2.tauri.app/reference/webview-versions/)). | Comunidade relata ~4–11 MB em Native AOT + WebView2 (com UPX/trimming; apps reais com deps crescem). |
| **Consumo de RAM / CPU (Perfil B)** | **Mínimo** (zero GC, zero runtime gerenciado; apenas HWND + WebView2 enquanto janela estiver aberta, fechável em modo tray/headless durante benchmark). | **Excelente** (zero GC, footprint similar ao C++). | Bom, porém GC gerenciado e overhead maior se usar frameworks pesados. |
| **Reaproveitamento do `DeadlockGSI-Launcher.exe`** | **Direto** (mesmo `/std:c++20 /EHsc /O2 /W4 /utf-8 /MT`, mesmo loader WebView2, `EmbeddedLauncherAssets`, `settings.json`, `VERSIONINFO`, UAC `requireAdministrator`). | Zero reuso direto de C++ (apenas assets HTML/CSS/JS da UI e conceitos). | Zero reuso direto de C++. |
| **Interop com PresentMon API v2 (`PresentMonAPI.h`)** | **Nativo 1:1** (header C oficial, zero FFI/marshaling). | Requer bindings `bindgen`/`unsafe` FFI para C ABI. | Requer P/Invoke / `LibraryImport` (cuidado com structs e ponteiros de introspecção). |
| **Uso de `ValveResourceFormat` / `ValvePak` C#** | Via subprocesso `Source2Viewer-CLI` (mesmo padrão comprovado do `AssetSync` do GSI!). | Via subprocesso `Source2Viewer-CLI` ou reimplementação Rust de VPK/KV. | **Vantagem única:** uso in-process de `ValveResourceFormat`/`ValvePak` — porém `VRF AGENTS.md` exige flag `-p:CheckAot=true` por riscos de reflexão/serialização em Native AOT `[CONFIRMADO EM FONTE]` ([VRF AGENTS.md](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/AGENTS.md), [ValvePak](https://github.com/ValveResourceFormat/ValvePak)). |
| **Workflow Linux CI → Windows** | **Excelente para `opi_core`**: compila com GCC/Clang + CMake + `ctest` em Linux em segundos; adapter Win32 compila em MSVC Windows CI. | **Excelente para core** (`cargo test` Linux + UI preview WebKitGTK); porém **docs oficiais do Tauri v2 desaconselham cross-compile NSIS em Linux** e recomendam Windows VM/GitHub Actions para target MSVC oficial `[CONFIRMADO EM FONTE]` ([Tauri Windows Installer](https://v2.tauri.app/distribute/windows-installer/)). | `dotnet test` roda em Linux para o core, porém publish Native AOT Windows exige linker MSVC (runner Windows CI). |
| **Segurança de memória (parsers VDF/ACF/CFG)** | Exige disciplina (`std::string_view`, fuzzing, ASan/UBSan em Linux CI!). | **Melhor nativa** (borrow checker + fuzzing `cargo-fuzz`). | Boa (bounds-checked managed memory). |
| **Veredito** | **RECOMENDADA (Opção Principal)** — menor risco de entrega, reuso direto do Launcher C++ existente, ABI C nativa pro PresentMon e testes offline Linux via `opi_core` + ASan/UBSan. | **Alternativa B forte** — escolher somente se o `DeadlockOPI.exe` for um produto totalmente desacoplado do repo GSI e a equipe preferir Rust + capabilities IPC. | **Não recomendada** — só compensaria se o otimizador precisasse decompilar/reescrever recursos Source 2 compilados em memória (o que foge do escopo Zero-Injection/config; CLI basta). |

> **Observação de arquitetura para WebView2 em Perfil B:** Mesmo em C++20/Tauri, o WebView2 (Edge/Chromium) consome memória e GPU quando aberto. Durante um **benchmark ativo**, o `DeadlockOPI.exe` deve **destruir ou suspender/ocultar o controller WebView2** (ou pausar animações/canvas e reduzir `Suspend`/memória via `ICoreWebView2_3::TrySuspend`, validado no Windows) para que a própria UI do otimizador não contamine os `1% low` de máquinas fracas! `[HIPÓTESE A VALIDAR IN-GAME]`

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

| Risco / Trade-off | Severidade | Mitigação Obrigatória | Impacto Perfil A (iGPU/2–4 GB VRAM) | Impacto Perfil B (CPU antiga/DDR3-4) | Impacto Perfil C (Quedas 6v6 / 25–45 min) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Overhead do próprio `DeadlockOPI.exe` / WebView2 / ETW** | Alta | Suspender UI WebView2 durante benchmark/jogo; `pmSetTelemetryPollingPeriod(500)` + `pmSetEtwFlushPeriod(250)` em sessão longa; PresentMon >= v2.6.1. | Moderado (WebView2 disputa VRAM compartilhada se ativo!). | **Crítico** (CPU com poucos núcleos sente qualquer polling/UI ativa). | Baixo-Moderado (pode amplificar picos em 6v6 se não suspenso). |
| **Falta de `PresentMonSharedService` ou erro `access denied`** | Alta | Checar serviço + privilégio no startup; fallback para `PresentMon.exe` CLI; guiar instalação oficial do serviço ou grupo `Performance Log Users`. | Bloqueia telemetria sem fallback. | Bloqueia telemetria sem fallback. | Bloqueia monitoramento 25–45 min. |
| **Corrupção ou sobrescrita de `localconfig.vdf` pelo Steam aberto** | Crítica | Detectar `steam.exe`/`steamwebhelper.exe`; executar `steam.exe -shutdown` + espera graciosa (60 s); backup + rename atômico; suportar múltiplas contas `userdata/<id>`. | Alto (perda de launch options `-vulkan`/`-dx11`). | Alto (perda de flags de desempenho). | Moderado. |
| **Patch do Deadlock quebra `gameinfo.gi` ou VPKs em `addons/`** | Crítica | Monitorar `appmanifest_1422450.acf` (`buildid`, `LastUpdated`); quarentena automática de mods/overrides em patch detectado + *3-way merge* (evita falha tipo DMM #875). | Alto (pode impedir boot ou regredir FPS). | Alto (pode reabilitar efeitos pesados). | Alto (pode alterar comportamento de shader/UI). |
| **Conflito de proxy DLL (`dxgi.dll`/`d3d11.dll` DXVK) com Anti-Cheat / VAC** | Crítica | **Desativado por padrão**; exigir badge `Experimental / Proxy DLL`, termo explícito de risco e rollback em 1 clique; nunca misturar com injeção (`DeadlockGSI.dll`). | Alto se usuário ativar sem saber (testar Vulkan nativo antes!). | Moderado (DXVK pode gerar stutter de shader compile no início). | Alto risco de conta se política Valve endurecer. |
| **Imprecisão de `GPUBusy` / `PresentMode` com Vulkan ou HAGS** | Média | Ler `PM_METRIC_PRESENT_RUNTIME` + estado HAGS; usar comparações *delta* relativas e fallback `IDXGIAdapter3` para VRAM; não forçar "DXGI Swapchain" automático (risco xemu #2845 / Win11 24H2 #139). | Moderado (Vulkan com FSR3 pode reportar menos métricas de pacing). | Baixo-Moderado. | Moderado (pode dificultar separar CPU vs DWM stutter). |
| **Viés de shader cache / thermal throttling no Auto-Tuning** | Alta | Descartar *warm-up run* 1; abortar/sinalizar se `GPU_TEMPERATURE_LIMITED` ou queda de clock > 12%; oferecer reteste **ABBA** antes de promover camada vencedora. | **Crítico** (iGPUs de notebook sofrem *power/thermal throttling* rápido!). | Baixo (desktop antigo) / Alto (notebook antigo). | Moderado (confunde stutter de 1ª compilação com ganho real de config). |
| **Vazamento de PII/tokens em export de JSON ou UI WebView2** | Alta | Sanitizador *allowlist* obrigatório (zero `steam_id`, zero username, zero hostname, zero path absoluto, zero token/cookie — seguindo regra do `DeadlockGSI-Launcher.exe`). | Nulo em FPS, crítico em segurança. | Nulo em FPS, crítico em segurança. | Nulo em FPS, crítico em segurança. |
| **CLI `+playdemo` / `+demo_gototick` não funcionar no Deadlock** | Média | Arquitetura em 3 modos com fallback para Modo 2 (semi-assistido) e Modo 3 (`citadel_botmatch_6v6_spectator.cfg` / Sandbox / Hideout). | Baixo (fallback preserva avaliação de VRAM/GPU). | Baixo (botmatch 6v6 stressa CPU razoavelmente, embora menos determinístico). | Moderado (botmatch reproduz menos fielmente picos 6v6 humanos que `.dem`). |
| **Remoção de `HKLM\...\ExplicitLayers` após update de driver** | Baixa-Média | Drift detector audita chave a cada boot; evitar depender de Vulkan Explicit Layers nas camadas padrão. | Baixo (relevante só se camada experimental ativa). | Baixo. | Baixo. |

---

## 6. Especificação de Implementação

### 6.1 Arquitetura de Módulos e Fronteira Linux ↔ Windows

A base de código é dividida em **3 camadas estritas**, garantindo que 100% da lógica científica, parsing, merge, recomendação e transações sejam compiladas e testadas em **Linux CI sem Windows e sem `deadlock.exe`** (replicando a regra #8 do `deadlock-gsi-dev/SKILL.md`):

```text
deadlock-opi/
├── opi_core/                         # C++20 puro (STL apenas — ZERO <windows.h>, ZERO WebView2)
│   ├── telemetry_model.*             # Parse CSV/ring-buffer PresentMon v2, percentis, 1%/0.1% low avg & integral
│   ├── bottleneck_classifier.*       # Classificador determinístico + Progressive UI-Decay (Min 5 vs Min 35)
│   ├── hw_recommender.*              # Regras determinísticas HardwareProfile -> Preset + Camadas + Backend
│   ├── benchmark_harness.*           # Máquina de estados Baseline -> L1 -> L2 -> L3, ABBA, scorecard estatístico
│   ├── parsers/
│   │   ├── vdf_acf_parser.*          # VDF/ACF (libraryfolders.vdf, appmanifest_1422450.acf, localconfig.vdf, video.txt)
│   │   └── gameinfo_merger.*         # Parser estrutural + 3-way merge preservando SearchPaths de mods externos
│   ├── snapshot_tx.*                 # Journal WAL transacional (PENDING->STAGED->COMMITTED), SHA-256, drift/patch
│   ├── privacy_sanitizer.*           # Export anônimo por allowlist (remove PII/paths/IDs)
│   └── interfaces/                   # Portas abstratas (ITelemetryProvider, IHardwareProbe, IFileSystemTx, ISteamControl, IRegistryStore)
├── opi_platform_windows/             # MSVC x64 /MT — Adapter nativo Windows
│   ├── presentmon_api2_adapter.*     # Carrega PresentMonAPI2Loader.dll, introspecção, dynamic/frame queries, reconexão SCM
│   ├── presentmon_cli_fallback.*     # Fallback PresentMon.exe --output_stdout --v2_metrics --timed
│   ├── win_hardware_probe.*          # GetLogicalProcessorInformationEx, DXGI/IDXGIAdapter3, SMBIOS RSMB, IOCTL storage
│   ├── win_steam_control.*           # Detecção steam.exe/steamwebhelper, steam.exe -shutdown gracioso (60s)
│   ├── win_fs_tx_and_reg.*           # FlushFileBuffers + MoveFileExW atomic, HKLM/HKCU Vulkan ExplicitLayers
│   ├── win_launcher_shell.*          # Win32 + WebView2 static loader, Embedded assets, UAC requireAdministrator, TrySuspend
│   └── settings_store.*              # settings.json (hot-reload ~500 ms + env overrides, padrão GSI)
├── opi_platform_mock/                # Fixtures sintéticas para Linux CI & testes determinísticos offline
└── tests/                            # ctest / unit tests (Linux GCC/Clang ASan+UBSan e Windows MSVC)
```

### 6.2 Diagrama de Arquitetura (Mermaid)

```mermaid
flowchart TD
    UI["UI WebView2 (5 Views minimalistas)<br/>Suspensa durante Benchmark/Jogo"]
    IPC["Bridge IPC JSON Tipada<br/>(Sem tokens crus; uint64 como string)"]

    subgraph CORE["opi_core (C++20 puro — Build & Test 100% Linux CI)"]
        HWREC["Hardware Recommender<br/>(Regras -> Preset/Camadas)"]
        BENCH["Benchmark Harness<br/>(Baseline -> L1 -> L2 -> L3 + ABBA)"]
        CLASS["Bottleneck Classifier<br/>(CPU/GPU/VRAM/Shader/Cap/UI-Decay)"]
        TX["Snapshot & Transaction Engine<br/>(WAL + SHA-256 + Patch Guard)"]
        PARSERS["VDF/ACF & gameinfo.gi<br/>3-Way Merger"]
        PRIV["Privacy Sanitizer<br/>(Allowlist Anônimo)"]
    end

    subgraph WIN["opi_platform_windows (MSVC x64 / Win32)"]
        PM2["PresentMonAPI2 Adapter<br/>(Loader + SharedService ETW)"]
        PMCLI["Fallback: PresentMon.exe CLI<br/>(MIT CSV stdout)"]
        HWAPI["Win32/DXGI/SMBIOS/IOCTL<br/>Hardware Probe"]
        STEAM["Steam Control<br/>(steam.exe -shutdown)"]
        FSREG["Atomic FS & Registry<br/>(Vulkan ExplicitLayers)"]
    end

    GAME["deadlock.exe (AppID 1422450)<br/>ZERO-INJECTION (Sem DLL/Hooks)"]
    FILES["Arquivos Gerenciados:<br/>gameinfo.gi, video.txt, autoexec.cfg,<br/>localconfig.vdf, addons/*.vpk,<br/>dxgi.dll/d3d11.dll (opcional)"]

    UI <--> IPC
    IPC <--> HWREC
    IPC <--> BENCH
    IPC <--> CLASS
    IPC <--> TX
    IPC <--> PRIV

    BENCH --> CLASS
    BENCH --> TX
    TX --> PARSERS
    TX --> FSREG
    TX --> STEAM
    HWREC --> HWAPI
    CLASS --> PM2
    PM2 -. "Fallback se serviço ausente" .-> PMCLI

    PM2 -. "ETW kernel externo (Read-Only)" .-> GAME
    PMCLI -. "ETW kernel externo (Read-Only)" .-> GAME
    FSREG <--> FILES
```

### 6.3 Estruturas de Dados e Schemas (JSON Contracts)

> Todos os identificadores `uint64` (ex.: IDs Steam ou hashes grandes quando numéricos) devem ser serializados como **string JSON** (convenção obrigatória herdada do `deadlock-gsi-dev/SKILL.md`, evitando perda de precisão IEEE-754 em JS acima de `2^53 - 1`). Segredos/tokens jamais entram no JSON enviado ao WebView2.

#### A. Perfil de Hardware (`hardware_profile.json`, 100% local)

```json
{
  "schema_version": 1,
  "captured_at_utc": "2026-12-27T08:00:00Z",
  "cpu": {
    "vendor": "GenuineIntel",
    "brand_redacted_class": "4c8t_legacy_small_l3",
    "physical_cores": 4,
    "logical_processors": 8,
    "has_hybrid_pe": false,
    "p_core_count": 4,
    "e_core_count": 0,
    "l3_cache_kb": 6144,
    "suspected_x3d": false
  },
  "gpu": {
    "vendor": "AMD",
    "vendor_id": "0x1002",
    "device_id": "0x15D8",
    "is_igpu": true,
    "dedicated_vram_mb": 2048,
    "dxgi_budget_mb": 3200,
    "driver_version": "24.9.1",
    "hags_enabled": false,
    "presentmon_gpu_telemetry_available": true
  },
  "memory": {
    "total_phys_mb": 8192,
    "available_phys_mb": 5120,
    "populated_dimms": 1,
    "configured_mt_s": 2666,
    "memory_type": "DDR4",
    "channel_topology": "single_channel_suspected",
    "smbios_confidence": "high"
  },
  "storage": {
    "deadlock_drive_type": "hdd",
    "incurs_seek_penalty": true,
    "nvme_bus": false,
    "trim_enabled": false
  },
  "display": {
    "width": 1920,
    "height": 1080,
    "refresh_hz": 60,
    "monitor_count": 1,
    "mixed_refresh_rates": false
  },
  "classified_profile": "A_AND_B",
  "recommended_preset": "potato_igpu",
  "recommended_backend": "-vulkan"
}
```

#### B. Resultado de Benchmark & Scorecard Estatístico (`benchmark_scorecard.json`)

```json
{
  "schema_version": 1,
  "run_id": "2026-12-27_l1_vs_baseline",
  "deadlock_buildid": "16543210",
  "benchmark_mode": "replay_dem_semi_assisted",
  "scenario_id": "teamfight_6v6_mid_v1",
  "warmup_discarded": true,
  "abba_verified": true,
  "thermal_invalidated": false,
  "present_runtime": "DXGI",
  "present_mode_dominant": "HARDWARE_INDEPENDENT_FLIP",
  "layers_tested": ["layer_0_video_autoexec", "layer_1_gameinfo_trim"],
  "baseline": {
    "sample_frames": 4820,
    "duration_sec": 90.2,
    "fps_avg": 53.4,
    "fps_1pct_low_avg": 26.8,
    "fps_1pct_low_integral": 31.2,
    "fps_01pct_low_avg": 17.5,
    "frametime_p99_ms": 38.9,
    "cpu_busy_median_ms": 11.4,
    "gpu_busy_median_ms": 17.1,
    "vram_peak_mb": 2140,
    "pso_compile_count": null,
    "ui_decay_ratio_min35_over_min5": null
  },
  "candidate": {
    "sample_frames": 5994,
    "duration_sec": 90.1,
    "fps_avg": 66.5,
    "fps_1pct_low_avg": 38.4,
    "fps_1pct_low_integral": 42.1,
    "fps_01pct_low_avg": 24.0,
    "frametime_p99_ms": 27.6,
    "cpu_busy_median_ms": 10.6,
    "gpu_busy_median_ms": 13.8,
    "vram_peak_mb": 1680,
    "pso_compile_count": null,
    "ui_decay_ratio_min35_over_min5": null
  },
  "delta": {
    "fps_avg_pct": 24.5,
    "fps_1pct_low_avg_pct": 43.3,
    "fps_1pct_low_integral_pct": 34.9,
    "fps_01pct_low_avg_pct": 37.1,
    "frametime_p99_ms_diff": -11.3,
    "vram_peak_mb_diff": -460,
    "noise_floor_1pct_low_pct": 4.2,
    "effect_size_cohens_d": 1.62
  },
  "bottleneck_before": "GPU_AND_VRAM_BOUND",
  "bottleneck_after": "CPU_BOUND_TEAMFIGHT",
  "decision": "KEEP",
  "decision_reason": "1% low avg (+43.3%) e P99 (-11.3 ms) superaram o limiar mínimo de 2x o ruído (8.4%) sem throttling térmico."
}
```

#### C. Snapshot Transacional (`snapshot_manifest.json`)

```json
{
  "schema_version": 1,
  "snapshot_id": "snap_20261227T081500Z_pre_layer1",
  "label": "Vanilla antes de Camada 1",
  "tx_state": "COMMITTED",
  "created_at_utc": "2026-12-27T08:15:00Z",
  "steam_buildid": "16543210",
  "steam_last_updated": "1766700000",
  "entries": [
    {
      "target_kind": "gameinfo_gi",
      "rel_path": "game/citadel/gameinfo.gi",
      "sha256_before": "e3b0...",
      "sha256_after": "8a1c...",
      "backup_blob": "blobs/e3b0...bin",
      "merge_mode": "three_way_preserve_search_paths",
      "existed_before": true
    },
    {
      "target_kind": "steam_localconfig_vdf",
      "account_slot": "acct_01",
      "vdf_key_path": "UserLocalConfigStore.Software.Valve.Steam.apps.1422450.LaunchOptions",
      "value_before": "-console",
      "value_after": "-console -vulkan",
      "sha256_before": "44fa...",
      "sha256_after": "90cd..."
    },
    {
      "target_kind": "vulkan_explicit_layer_reg",
      "reg_hive": "HKCU",
      "reg_path": "SOFTWARE\\Khronos\\Vulkan\\ExplicitLayers",
      "value_name": "<path_to_manifest.json>",
      "existed_before": false,
      "dword_before": null,
      "dword_after": 0
    },
    {
      "target_kind": "proxy_dll",
      "rel_path": "game/bin/win64/dxgi.dll",
      "quarantine_blob": null,
      "existed_before": false,
      "badge": "experimental_proxy_dll"
    }
  ]
}
```

#### D. Configuração Local do App (`opi_settings.json`, hot-reload ~500 ms estilo GSI)

```json
{
  "schema_version": 1,
  "ui_suspend_during_game": true,
  "etw_polling_ms_session": 500,
  "etw_flush_ms_session": 250,
  "etw_flush_ms_benchmark": 32,
  "telemetry_backend": "auto",
  "benchmark_fallback_mode": "replay_auto_then_semi_then_botmatch",
  "enable_experimental_layers": false,
  "auto_quarantine_on_steam_patch": true,
  "privacy_export_strip_all_ids": true,
  "active_snapshot_id": "snap_20261227T081500Z_pre_layer1"
}
```

### 6.4 Motor Determinístico de Recomendação (Hardware → Preset Inicial)

```text
Regra 1 (Potato / iGPU — Perfil A extremo):
  SE is_igpu == true OU dedicated_vram_mb <= 2500:
    preset = "potato_igpu"
    backend = testar("-vulkan" vs "-dx11")  # Vulkan habilita FSR3 segundo fontes comunitárias
    habilitar_default = [Camada 0: escala/FSR, texturas baixas, sombras mínimas]
    avisos += ["Fechar navegadores/overlays pesados para poupar VRAM compartilhada"]

Regra 2 (Ultra Leve — Perfil A + B ou CPU muito limitada):
  SENÃO SE dedicated_vram_mb <= 4096 OU (physical_cores <= 4 E l3_cache_kb <= 8192):
    preset = "ultra_leve"
    backend = testar("-dx11" vs "-vulkan"; oferecer DXVK apenas como Camada 3 opt-in)
    habilitar_default = [Camada 0]
    sugerir_teste_replay = [Camada 1: gameinfo.gi 3-way trim]

Regra 3 (Leve — CPU antiga com GPU decente ou RAM single-channel):
  SENÃO SE physical_cores <= 6 OU channel_topology == "single_channel_suspected" OU total_phys_mb <= 8192:
    preset = "leve"
    backend = testar("-dx11" vs "-vulkan")
    avisos += (se single_channel) ["RAM em canal único detectada: provável impacto direto em 1% low"]
    avisos += (se HDD) ["Deadlock instalado em HDD: risco de stutter de streaming"]

Regra 4 (Competitivo — PC médio / Perfil C):
  SENÃO:
    preset = "competitivo"
    backend = manter atual ou testar "-vulkan" vs "-dx11"
    habilitar_monitoramento_decay = true   # Foco em 6v6 teamfight 1% low e Min 5 -> Min 35
    avisos += ["Ativar monitor leve de deriva para detectar queda pós-25–45 min"]
```

*(Todos os pontos de corte exatos de VRAM, L3 e núcleos são **`[HIPÓTESE A VALIDAR IN-GAME]`** e podem ser ajustados via arquivo de catálogo JSON sem recompilar o executável.)*

### 6.5 Fluxo do Harness "Auto-Tuning Científico por Replay (`.dem`)"

```mermaid
flowchart TD
    S["Início: Wizard Auto-Tuning"] --> PRE["Pre-flight Check:<br/>Snapshot Vanilla + Checar ETW/Admin +<br/>Detectar HAGS + Fechar/alertar Steam Recording"]
    PRE --> MODE{"Modo de Execução"}
    MODE -- "Modo 1: CLI validada" --> M1["Launch deadlock.exe com .dem<br/>(tempo real 1x, -console, preload)"]
    MODE -- "Modo 2: Semi-assistido" --> M2["Usuário abre replay e copia comando 1-clique;<br/>ETW detecta estabilização de FPS"]
    MODE -- "Modo 3: Fallback" --> M3["citadel_botmatch_6v6_spectator.cfg<br/>ou Hideout/Sandbox controlado"]

    M1 --> WARM["Warm-up Pass (DESCARTADO)<br/>Aquecer shader cache & GPU clock"]
    M2 --> WARM
    M3 --> WARM

    WARM --> BASE["Executar BASELINE (60–90 s)<br/>Coleta PresentMon FrameQuery + Hardware"]
    BASE --> TH1{"Thermal/Power<br/>Limited ou Alt-Tab?"}
    TH1 -- "Sim" --> INV["Abortar / Pedir Esfriamento<br/>(run marcada invalid)"]
    TH1 -- "Não" --> LOOP["Para cada Camada k ∈ {L0, L1, L2, L3}:<br/>1. Aplicar via Snapshot TX (se L requer restart, reinicia)<br/>2. Warm-up curto (15–30 s descartado)<br/>3. Medir 60–90 s (mesmo trecho/duração)"]

    LOOP --> STAT["Calcular Scorecard:<br/>Δ Avg, Δ 1% low (avg & integral), Δ 0.1% low,<br/>Δ P99 ms, Δ VRAM, Δ CPU/GPU Busy, Cohen's d"]
    STAT --> GATE{"Supera Gate Estatístico?<br/>(ex.: Δ 1% low >= max(5%, 2×ruído)<br/>E sem regressão > 5% em P99/Avg)"}
    GATE -- "Não" --> REV["Auto-Rollback da Camada k<br/>(Marcar DISCARDED)"]
    GATE -- "Sim" --> ABBA{"Camada crítica ou<br/>margem estreita?"}
    ABBA -- "Sim" --> RETEST["Confirmar com ordem inversa<br/>(A→B→B→A) contra drift térmico"]
    ABBA -- "Não" --> KEEP["Manter Camada k (KEEP)"]
    RETEST --> GATE2{"Confirmado?"}
    GATE2 -- "Sim" --> KEEP
    GATE2 -- "Não" --> REV
    KEEP --> NEXT{"Próxima camada?"}
    REV --> NEXT
    NEXT -- "Sim" --> LOOP
    NEXT -- "Não" --> DONE["Relatório Final Antes/Depois<br/>+ Snapshot 'Otimizado Validado'"]
```

**Tratamento Estatístico Rigoroso (evitando falsos positivos):**
- **Duas definições de `1% low` / `0.1% low`:** Assim como o CapFrameX v1.7+ `[CONFIRMADO EM FONTE]` ([CapFrameX](https://www.capframex.com/blog/post/Explanation%20of%20different%20performance%20metrics)), reportar tanto **`x% low average`** (sensível a picos isolados extremos) quanto **`x% low integral`** (tempo total em que o usuário permaneceu abaixo daquele FPS — mais robusto para janelas curtas).
- **Outliers:** **Nunca** remover *frame spikes* legítimos de shader compile ou teamfight; descartar apenas janelas com `Alt-Tab` (foco perdido via `GetForegroundWindow()`), carregamento inicial (primeiros `N` segundos após troca de cena) ou transições de menu (`FrameTime > 500 ms` isolado durante troca de estado, logado explicitamente em `excluded_events_count`).
- **Critério de aprovação (`KEEP`):** `[HIPÓTESE A VALIDAR IN-GAME]` calibrar `noise_floor_1pct_low_pct` com 3 execuções seguidas do Baseline (CV típico 2–5%). Uma camada só passa se `Δ 1% low avg >= max(5%, 2 * noise_floor)` **ou** `Δ P99 ms <= -max(2.0 ms, 2 * noise_floor_p99)`, sem regressão relevante em `fps_avg` (`>= -3%`) nem saturação adicional de VRAM acima de 95% do `Budget`.

### 6.6 Máquina de Estados dos Snapshots Transacionais & Patch Guard

```mermaid
stateDiagram-v2
    [*] --> CLEAN
    CLEAN --> PENDING: Usuário aplica camada / preset
    PENDING --> STAGED: Steam fechado (se localconfig.vdf)<br/>+ Backup SHA-256 gravado em blobs/
    PENDING --> FAILED_SAFE: Steam recusou fechar (60s) ou sem permissão
    STAGED --> COMMITTED: Escrita .tmp + fsync/FlushFileBuffers<br/>+ Rename atômico + Verificação SHA-256
    STAGED --> ROLLED_BACK: Erro de I/O / Hash inválido (restauração automática)
    COMMITTED --> PATCH_DETECTED: appmanifest_1422450.acf mudou buildid/LastUpdated
    COMMITTED --> USER_DRIFT: SHA-256 de arquivo gerenciado mudou externamente
    COMMITTED --> DMM_CONFLICT: gameinfo.gi alterado por Mod Manager
    PATCH_DETECTED --> QUARANTINED: Rebase 3-way (gameinfo.gi) ou<br/>pausa segura de addons/DXVK
    USER_DRIFT --> CLEAN: Usuário aceita drift / cria novo snapshot
    DMM_CONFLICT --> CLEAN: Merge preservando SearchPaths externos
    COMMITTED --> ROLLED_BACK: 1-Click Restore Vanilla
    QUARANTINED --> ROLLED_BACK: 1-Click Restore Vanilla
    FAILED_SAFE --> CLEAN
    ROLLED_BACK --> CLEAN
```

**Regras inegociáveis do `SnapshotEngine`:**
1. **Escrita atômica e WAL:** Nunca editar arquivo alvo *in-place*. Sempre gravar `<alvo>.opi.tmp`, executar `FlushFileBuffers` (Windows) / `fsync` (Linux), validar parse (ex.: `gameinfo.gi` / `localconfig.vdf` re-parseiam sem erro!) e só então renomear atomicamente (`MoveFileExW` com `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH`).
2. **Protocolo Steam para `localconfig.vdf`:** Detectar `steam.exe` / `steamwebhelper.exe` → pedir confirmação → enviar `steam.exe -shutdown` → aguardar saída limpa até 60 s (nunca matar o processo!) → aplicar patch preservando comentários/chaves alheias → opcionalmente reabrir Steam. Em instalações multi-conta (`userdata/*/`), permitir escolher explicitamente qual(is) conta(s) editar (ou apenas exibir o nome mascarado da conta local sem enviar para UI remota/exports).
3. **Coexistência `gameinfo.gi` (Anti-DMM #875):** Nunca substituir `gameinfo.gi` inteiro por um template fixo. O `gameinfo_merger` identifica a seção `SearchPaths` e apenas insere/remove blocos marcados com delimitadores reversíveis `// BEGIN DeadlockOPI` e `// END DeadlockOPI`, preservando entradas de terceiros.
4. **Auto-recovery na inicialização:** Se o app reabrir e encontrar um registro `PENDING` ou `STAGED` no `journal.json` (crash ou queda de energia no meio da transação), restaura automaticamente ou bloqueia novas mudanças até o usuário confirmar recuperação.

### 6.7 UX Minimalista (5 Views / Zero Poluição)

Inspirada na leveza do `DeadlockGSI-Launcher.exe`, com dark mode discreto, zero propaganda e linguagem clara em pt-BR:

| View | Elementos Essenciais | Regra de Clareza / Segurança |
| :--- | :--- | :--- |
| **1. Dashboard Diagnóstico** | Card compacto de Hardware (CPU/GPU/VRAM/RAM/Disco/Hz) + badge do **Gargalo Detectado** + mini sparkline **Min 5 vs Min 35 (UI-Decay)** + botão único **"Diagnosticar (Sessão ou Replay)"**. | Nunca exibir 50 métricas cruas por padrão; detalhes técnicos (`PM_METRIC_*`, `PresentMode`, HAGS) ficam atrás de acordeão "Ver dados técnicos". |
| **2. Presets & Camadas** | Seletor de 4 presets (`Competitivo`, `Leve`, `Ultra Leve`, `Potato/iGPU`) com o recomendado destacado + lista de **toggles independentes por camada**. | **Badges obrigatórios por toggle:** `VAC-Safe / Zero-Injection` (verde), `Mod Config` (azul), `Experimental / Proxy DLL` (âmbar com modal de risco), `Requer Admin / Reboot` (cinza). |
| **3. Benchmark Antes / Depois** | Botão **Auto-Tuning Wizard** (Baseline → L1 → L2 → L3) + tabela comparativa `Δ Avg`, `Δ 1% low avg/integral`, `Δ 0.1% low`, `Δ P99 ms`, `Δ VRAM` + gráfico de distribuição frametime + banner **`MANTER` / `DESCARTADO (ruído)`**. | Exibe claramente o modo usado (`.dem auto`, `.dem assistido` ou `botmatch`), se houve descarte térmico e o tamanho do ruído entre execuções. |
| **4. Snapshots & Restaurar** | Linha do tempo de snapshots + **diff visual** dos arquivos alterados + botão vermelho seguro **"1-Click Restaurar Vanilla"** + assistente de fechamento limpo do Steam. | Mostra lista exata de artefatos no rollback (`gameinfo.gi`, `video.txt`, `autoexec.cfg`, `localconfig.vdf`, `addons/*.vpk`, `dxgi.dll`, `HKCU/HKLM ExplicitLayers`). |
| **5. Log de Patch & Privacidade** | Histórico de `buildid` / `LastUpdated` do `appmanifest_1422450.acf`, alertas de drift/DMM e botão **"Exportar Benchmark Anônimo (JSON)"**. | Abre **preview literal do JSON sanitizado** antes de salvar no disco, garantindo transparência total (sem `steam_id`, sem username, sem hostname, sem caminhos absolutos, sem tokens). |

**Regra de concorrência herdada do `DeadlockGSI`:** Nunca invocar callbacks de UI/log dentro de `std::mutex` não-recursivo (armadilha documentada em `TunnelManager::ReaderLoop` no `payload-assets-pipeline.md`): sempre bufferizar eventos sob lock e disparar emissão fora do escopo do mutex.

### 6.8 Estratégia de Testes Offline em Linux CI + Validação Windows

**O que é 100% buildável e testável em Linux CI (`CMake + GCC/Clang + ASan/UBSan + ctest`) sem `deadlock.exe` e sem Windows:**

| Suíte de Teste (`tests/`) | Escopo / Fixtures Sintéticas |
| :--- | :--- |
| `telemetry_model_test` | Parse de CSVs reais/sintéticos no formato PresentMon v2 (`--v2_metrics`), cálculo exato de `1% low avg`, `1% low integral`, `0.1% low`, P95/P99, exclusão de eventos Alt-Tab e tolerância a colunas ausentes. |
| `bottleneck_classifier_test` | 7 conjuntos de séries sintéticas representando exatamente `GPU-Bound`, `VRAM-Bound`, `CPU-Bound` (single-core pinning!), `Stutter/Shader-Bound`, `Display/Cap-Bound`, `Progressive UI-Decay (Min 5 vs Min 35)` e `Thermal-Limited` (+ caso de fronteira com HAGS ligado). |
| `hw_recommender_test` | Matriz determinística cobrindo Perfis A, B, C, iGPU com SMBIOS incompleto, laptop híbrido P/E e desktop X3D. |
| `benchmark_harness_test` | Máquina de estados completa usando `opi_platform_mock`: descarte de warm-up, gate `2×noise_floor`, rejeição de falso positivo térmico, confirmação `ABBA` e fallback Modo 1 → Modo 2 → Modo 3. |
| `vdf_acf_parser_test` | Round-trip de `libraryfolders.vdf`, `appmanifest_1422450.acf`, `localconfig.vdf` (preservando chaves não relacionadas, unicode e escaping de aspas) e `video.txt` (preservando `VendorID`/`DeviceID`). |
| `gameinfo_merger_test` | *3-way merge* simulando configs de `Optimizationlock`, `OptiLock` e entradas `SearchPaths` do Deadlock Mod Manager (regressão explícita para [DMM #875](https://github.com/deadlock-mod-manager/deadlock-mod-manager/issues/875)). |
| `snapshot_tx_test` | Injeção de falhas (disco cheio, hash corrompido, crash entre `STAGED` e `COMMITTED`), recovery automático do `journal.json`, detecção de `PATCH_DETECTED` e `USER_DRIFT`. |
| `privacy_sanitizer_test` | Garante que strings sensíveis (`C:\Users\Joao`, `76561198...`, tokens `Bearer`, `tunnel_token`) **nunca** sobrevivam no JSON exportado (allowlist estrita). |

**Validação Windows (CI + Smoke Test Real):**
- Build MSVC x64 (`/std:c++20 /EHsc /O2 /W4 /utf-8 /MT`) em runner GitHub Actions Windows gerando `DeadlockOPI.exe` + `opi_tests.exe`.
- Smoke test com `PresentMonAPI2Loader.dll` contra app DX11/Vulkan sintético (ou `PresentMon.exe --etl_file` replayando um `.etl` gravado previamente!) validando `pmGetIntrospectionRoot` e recuperação de `PM_STATUS_SESSION_NOT_OPEN`.
- Nota: UI WebView2 (HTML/CSS/JS) pode ter testes lógicos em `node --test` (Linux e Windows), espelhando o padrão do `DeadlockGSI` (`tests/overlay_assets_test.js`, guardando `location.protocol === 'file:'`).

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

Como o desenvolvimento inicial do `opi_core` ocorrerá offline em Linux, os seguintes experimentos no Windows real com Deadlock (`AppID 1422450`) são obrigatórios antes de congelar limiares ou ativar camadas por padrão:

| ID | Experimento / Hipótese | Método de Execução (Zero-Injection) | Critério de Sucesso / Decisão | Perfis Alvo |
| :--- | :--- | :--- | :--- | :--- |
| **E1** | **Automação CLI de `.dem` no Deadlock** (`+playdemo`, `+demo_gototick`, `timedemo`/`timedemoquit` sem `-insecure`) | Testar `deadlock.exe` via Steam/CLI com `-console` + `.dem` local em build atual; registrar se aceita `+playdemo` após *preload*, se `demo_gototick` salta sem erro e se `demo_timescale 1` funciona sem travar. | Se estável ≥ 9/10 execuções → promover **Modo 1** como padrão; senão → adotar **Modo 2** (assistido) + **Modo 3** (`citadel_botmatch_6v6_spectator.cfg`). | A, B, C |
| **E2** | **Calibração do Classificador & Disponibilidade `PM_METRIC_*` em `-dx11` vs `-vulkan`** | Executar `pmGetIntrospectionRoot` (e `presentmon-cli dump-caps`) em PCs reais NVIDIA, AMD e Intel (iGPU e dGPU), com e sem HAGS, nos backends `-dx11` e `-vulkan`; capturar 3× baseline + 60 s teamfight real + 3× `botmatch_6v6`. | Documentar quais métricas retornam `AVAILABLE` (especialmente `GPU_BUSY`, `GPU_MEM_USED`, `PSO_COMPILE_*`) e ajustar limiares de `GPU/CPU/VRAM-Bound` e `noise_floor`. | A, B, C |
| **E3** | **Medição do `Progressive UI-Decay` (Min 5 vs Min 35 e Partida 1 vs Partida 2)** | Captura longitudinal passiva em partidas reais de 35–45 min (500 ms telemetry / 250 ms ETW flush) correlacionando `DisplayedFrameTime` P99/1% low, `PrivateBytes`/`WorkingSet` de `deadlock.exe`, clock/temp GPU e estado de Steam Recording / Discord capture. | Confirmar se a razão `min35 / min5 >= 1.25` discrimina degradação real sem falsos positivos de lutas de base (end-game naturalmente mais pesadas!). | **Perfil C** |
| **E4** | **Overhead real do `DeadlockOPI.exe` + PresentMon v2.6.1 em hardware fraco** | Rodar mesmo `.dem` / `botmatch` 5× sem `DeadlockOPI` (usando `.etl`/segunda captura leve) vs com `DeadlockOPI` aberto vs com WebView2 suspenso (`TrySuspend`). | Perda máxima aceitável em **Perfil B**: **≤ 1.5%** em FPS médio e **≤ 2.0%** em 1% low com UI suspensa em sessão longa. | **Perfil B**, A |
| **E5** | **Protocolo Transacional `localconfig.vdf` + `steam.exe -shutdown` + DMM Coexistência** | Testar em Steam Windows multi-conta com Deadlock Mod Manager instalado: fechar Steam graciosamente, aplicar `LaunchOptions` + `gameinfo.gi` 3-way merge, reabrir Steam, simular mudança em `appmanifest_1422450.acf` (`buildid`). | Zero perda de chaves no `localconfig.vdf`, zero erro de parse no DMM e rollback `1-Click Restore` restaura SHA-256 idêntico em 100% dos casos. | A, B, C |
| **E6** | **Avaliação `DX11` vs `Vulkan` vs `DXVK` (e risco de "DXGI Swapchain" em NVIDIA)** | Rodar o harness **Baseline → Vulkan → DXVK** com `ABBA` em pelo menos 1 PC de cada perfil (A: iGPU 2–4 GB; B: CPU antiga DDR3/4; C: PC médio). Incluir teste com Discord screen share em 2 monitores (checagem de regressão Win11 24H2 #139). | Confirmar em quais combinações de vendor/driver Vulkan nativo supera DX11 e se DXVK justifica existir sequer como Camada 3 opt-in. | A, B, C |
| **E7** | **Confiabilidade da Auto-Detecção SMBIOS Type 17 / L3 / SeekPenalty** | Coletar `hardware_profile.json` em notebooks OEM (RAM soldada), desktops DDR3/DDR4 *single-channel* e *dual-channel*, SSD SATA/NVMe e HDD + virtual/RAID. | Taxa de acerto ≥ 90% na classificação de Perfil A/B/C; rebaixar `smbios_confidence` para `low` sempre que tabela Type 17 vier zerada/truncada. | A, B, C |

---

## Referências Verificadas (`[CONFIRMADO EM FONTE]`)

1. Intel PresentMon Repositório / README / Licença MIT — https://github.com/GameTechDev/PresentMon e https://github.com/GameTechDev/PresentMon/blob/main/README.md
2. Intel PresentMon v2.6.0 & v2.6.1 Releases — https://github.com/GameTechDev/PresentMon/releases/tag/v2.6.0 e https://github.com/GameTechDev/PresentMon/releases/tag/v2.6.1
3. PresentMon API v2 Header (`PM_API_VERSION 3.5`), `metrics.csv`, Service README, Console README, Loader — https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2/PresentMonAPI.h, https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/metrics.csv, https://github.com/GameTechDev/PresentMon/blob/main/README-Service.md, https://github.com/GameTechDev/PresentMon/blob/main/README-ConsoleApplication.md, https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2Loader/Registry.h, https://github.com/GameTechDev/PresentMon/blob/main/IntelPresentMon/PresentMonAPI2Loader/Loader.h
4. PresentMon Issue #96 (`Performance Log Users` / ETW) — https://github.com/GameTechDev/PresentMon/issues/96
5. PresentMon 2.6.0 overhead coverage — https://windowsforum.com/news/intel-presentmon-2-6-0-cuts-cpu-monitoring-overhead-78-and-adds-game-experience-overlay.446125/
6. CapFrameX métricas `1% low average` vs `integral` — https://www.capframex.com/blog/post/Explanation%20of%20different%20performance%20metrics
7. NVIDIA FrameView interpretação de 1% / 0.1% low — https://help.xmg.gg/hc/en-gb/articles/37688069358365-Analysing-frametime-consistency-and-1-Low-FPS-using-NVIDIA-FrameView
8. Deadlock Dolly (`PBDEMS2`, `CDemoPlayer`, `-insecure`, `playdemo`, `demo_pause`, `demo_timescale`) — https://github.com/cravvnn/deadlock-dolly/blob/main/docs/GETTING_STARTED.md, https://github.com/cravvnn/deadlock-dolly/blob/main/docs/internal/STAGE2_TESTING.md, https://github.com/cravvnn/deadlock-dolly/blob/main/docs/internal/LOCAL_REPLAY_SERVER_PHASE0.md
9. `SteamTracking/GameTracking-Deadlock` configs oficiais — https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/cfg/citadel_botmatch_6v6_spectator.cfg, https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/cfg/citadel_sandbox_match.cfg, https://github.com/SteamTracking/GameTracking-Deadlock/blob/master/game/citadel/cfg/citadel_hideout.cfg
10. Valve Developer Wiki (`timedemo`, `timedemoquit`) e CS2 demo commands — https://developer.valvesoftware.com/wiki/Console_Command_List/T, https://csbepro.com/cs2-console-commands/demo/
11. Ecossistema Deadlock existente (`Optimizationlock`, `Deadlock-Optimization-Resources`, `OptiLock`, `deadlock-mod-manager` #875, guia Steam) — https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock, https://github.com/Sqooky/Deadlock-Optimization-Resources, https://github.com/dacooderr/OptiLock, https://github.com/deadlock-mod-manager/deadlock-mod-manager, https://github.com/deadlock-mod-manager/deadlock-mod-manager/issues/875, https://steamcommunity.com/sharedfiles/filedetails/?id=3330901415
12. Relatos comunitários de degradação 25–30 min / stutters — https://www.reddit.com/r/DeadlockTheGame/comments/1n4i3ra/massive_fps_drops_after_2530_minutes_not_tied_to/, https://www.reddit.com/r/DeadlockTheGame/comments/1wz5hyu/im_getting_bad_frame_stutters_every_match/
13. Steam `appmanifest_*.acf` / `libraryfolders.vdf` / `localconfig.vdf` overwrite — https://github.com/NPBruce/valkyrie/issues/1056, https://github.com/ValveSoftware/steam-for-linux/issues/6443, https://github.com/Zendorea/steam-launch-options, https://github.com/capie-mods/capie/blob/main/tools/bootstrap/README.md
14. Khronos Vulkan Explicit Layers & caveats DXGI Swapchain — https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md, https://github.com/KhronosGroupArchives/Vulkan-Ecosystem/issues/38, https://github.com/xemu-project/xemu/issues/2845, https://github.com/microsoft/Windows-Dev-Performance/issues/139
15. APIs Win32 / DXGI de hardware — https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo, https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-processor_relationship, https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getsystemfirmwaretable, https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-globalmemorystatusex, https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getphysicallyinstalledsystemmemory, https://learn.microsoft.com/en-us/questions/6003831/how-detect-disk-drive-media-type-in-win32
16. Comparação de stacks (Tauri v2 & ValveResourceFormat/ValvePak) — https://v2.tauri.app/reference/webview-versions/, https://v2.tauri.app/distribute/windows-installer/, https://github.com/ValveResourceFormat/ValveResourceFormat/blob/master/AGENTS.md, https://github.com/ValveResourceFormat/ValvePak
17. Contexto local do projeto (`DeadlockGSI-Launcher.exe`) — `/home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md` e `/home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/payload-assets-pipeline.md`.
