# 04 — Smart VPK Asset Pipeline (`DeadlockOPI.exe`)

> **Escopo:** Especificação técnica e pesquisa de viabilidade para compilação e patch **local** de assets Source 2 (`pak01_dir.vpk` do próprio usuário) sem redistribuição de conteúdo da Valve, visando redução de VRAM, largura de banda de memória, draw/overdraw cost e picos de frametime (1% low) no **Deadlock** (Steam AppID `1422450`).
>
> **Status:** Pesquisa técnica concluída com inspeção direta de código-fonte real (`ValveResourceFormat`, `ValvePak`, `GameTracking-Deadlock`, `vpkmerge`) e dumps binários de fixtures compiladas. **Nenhuma implementação de aplicação foi escrita.**

### Legenda de Evidências
- `[CONFIRMADO EM FONTE]` — Verificado diretamente em código-fonte, schema, `convars.txt`, documentação oficial ou fixture binária real (com URL exata e commit SHA).
- `[HIPÓTESE A VALIDAR IN-GAME]` — Comportamento de runtime do executável `deadlock.exe` ainda não medido/testado dentro de partida real no Windows.

### Commits de Referência Auditados
| Repositório | Commit SHA | Uso na Especificação |
| :--- | :--- | :--- |
| `ValveResourceFormat/ValveResourceFormat` | `afc26b9e3a930fcc58da19726c3484a424e6a983` | Headers/readers/serializers de `Resource`, `Texture`, `Model`, `ModelLodInfo`, `Mesh`, `VBIB`, `Material`, `ParticleSystem`, `BinaryKV3` e fixtures binárias |
| `ValveResourceFormat/ValvePak` | `c3add494825b3f9076ebf44550eb1e9b16b3c534` | Leitura e escrita VPK v1/v2, `CRC32`, split de chunks, `MD5` e `OnlyFileChecksum` |
| `SteamTracking/GameTracking-Deadlock` | `7710b45d095368535a94595755d14ae212893aba` | `gameinfo.gi`, `DumpSource2/convars.txt`, schemas (`PermModelData_t`, `MaterialResourceData_t`, `CParticleSystemDefinition`, `C_OP_RenderDeferredLight`), `abilities.vdata`, `heroes.vdata`, `npc_units.vdata` |
| `Slush97/vpkmerge` | `2b36a19382ce36f18867a4b69b5c09722e9054c4` | Evidência independente in-game de carregamento de KV3 v4 descomprimido no Deadlock mantendo `RED2` intacto |

---

## 1. Resumo Executivo & Hipótese Central

### Hipótese Central
Mesmo quando todas as configurações de vídeo in-game e ConVars públicos são reduzidos ao mínimo, o **Deadlock** continua alocando mipmaps de alta resolução em texturas sem streaming (ou acima do piso de ConVars), renderizando meshes de `LOD0` além do necessário e simulando/iluminando centenas de sistemas de partículas decorativas e luzes deferidas em teamfights 6v6. A hipótese central é que um **pipeline determinístico e local de reescrita binária de VPK** — operando sobre o `pak01_dir.vpk` do próprio usuário e montado via `citadel/addons/` — consegue eliminar esse desperdício **sem `resourcecompiler.exe`, sem injeção de código em `deadlock.exe`, sem redistribuir assets da Valve e preservando 100% da integridade competitiva** (silhuetas de heróis, hitboxes, projetéis, AoEs, telegraphs de stun/ultimate e indicadores de parry).

### Veredito Técnico Rápido (Resumo das 4 Técnicas)
| Técnica | Viabilidade Real (Código Auditado) | Requer Re-encode / `resourcecompiler.exe`? | Impacto Principal por Perfil |
| :--- | :--- | :--- | :--- |
| **1. Binary Mip-Stripping em `.vtex_c`** | **ALTA (Descoberta Chave)** — Mips ficam **do menor para o maior** no fim do arquivo, após `DATA.Offset + DATA.Size`. Truncar 1–2 mips finais corta **75% a 93,75%** da VRAM por textura BCn **sem re-encodar BC7/DXT**. VRF não tem `Texture.Serialize()`, então exigirá patcher binário cirúrgico (~150 linhas). | **Não** | **Perfil A** (crítico), **Perfil C** (pressão VRAM/paging após 25–45 min), **Perfil B** (banda PCIe/UMA em iGPU DDR3/DDR4) |
| **2. Binary LOD-Shifting em `.vmdl_c`** | **ALTA via `DATA` KV3 / BAIXA via `meshoptimizer`** — `m_lodGroupSwitchDistances` e `m_refLODGroupMasks` residem no bloco `DATA` (KV3 serializável pelo VRF!). Alterá-los preserva 100% de rigging, animações, `PHYS` e `m_hitboxsets`. Já decimação offline com `meshoptimizer` esbarra em `MVTX`/`MIDX`/`MSLT` sem serializer aberto. | **Não** (LOD-Shifting) / **Sim — Encoder `MVTX`/`MIDX` próprio** (`meshoptimizer`) | **Perfil B** (vertex shading/CPU culling), **Perfil C** (1% low em 6v6), **Perfil A** (fill/geometry cost) |
| **3. Pruning Semântico de Partículas (`.vpcf_c`)** | **ALTA (Descoberta Chave)** — O VRF **já implementa `BinaryKV3.Serialize()` para KV3 v4 e v5 (Uncompressed, LZ4 e Zstd)**! E `Slush97/vpkmerge` confirmou in-game que o Deadlock aceita KV3 v4 descomprimido com `RED2` preservado verbatim. Cruzamento com `abilities.vdata`, `heroes.vdata` e `npc_units.vdata` (1.842 `.vpcf` únicos referenciados) viabiliza whitelist automática. | **Não** | **Perfil C** (1% low e stutters em 6v6), **Perfil B** (simulação CPU de partículas), **Perfil A** (overdraw + `C_OP_RenderDeferredLight`) |
| **4. Simplificação de Materiais (`.vmat_c`)** | **MÉDIA / RESTRITA** — O bloco `DATA` (KV3) é editável, mas remover flags `F_*` **sem os combos correspondentes pré-compilados no `.vcs`** pode causar shader error (magenta/fallback) ou quebrar `INSG` (input signature). Modificações seguras restringem-se a parâmetros float/int/textura ou redirecionar textura de detalhe/roughness para stub leve. | **Parcial** (reuso de combos `.vcs` existentes a validar in-game) | **Perfil A** (fillrate/bandwidth), **Perfil C** (custo de pixel shader em teamfights) |

### Linha Vermelha: Fair-Play, Integridade Competitiva & Legalidade
1. **Zero redistribuição:** O `DeadlockOPI.exe` **nunca** baixa, empacota ou distribui arquivos `.vtex_c`, `.vmdl_c`, `.vpcf_c`, `.vmat_c` ou `.vpk` derivados da Valve. Todo output é gerado 100% localmente a partir de `<deadlockDir>/game/citadel/pak01_dir.vpk` (Steam AppID `1422450`) do próprio usuário, de forma análoga ao `AssetSync` descrito no contexto local `deadlock-gsi-dev` ([`payload-assets-pipeline.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/payload-assets-pipeline.md)).
2. **Whitelist competitiva rígida (fail-closed):** Na dúvida semântica (asset não classificado), o pipeline **preserva o asset intacto**. Heróis, silhuetas, hitboxes, projetéis, AoEs, telegraphs de stun/ultimate, status effects (`C_OP_RenderStatusEffectCitadel`), cues sonoros (`C_OP_RenderSound`) e indicadores de parry (`m_ActiveParryParticle`, `m_SuccessfulParryParticle`, `m_ParryActivateParticle`, `m_SuccessfulAbilityParryParticle`) **nunca** podem ser ocultados, encolhidos geometricamente ou removidos.
3. **Respeito ao `gameinfo.gi` e ao bloqueio de matchmaking:** A Valve verifica alterações não suportadas em seções específicas de `gameinfo.gi` (`Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer`) — `[CONFIRMADO EM FONTE]` via [`Sqooky-configs-or-Optimizationlock#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102). O pipeline **nunca** substitui o `gameinfo.gi` inteiro nem altera essas seções; injeta apenas a entrada de `SearchPaths` em `FileSystem` preservando o `PGIVersion` original.

---

## 2. O que já existe hoje (e por que não basta)

### 2.1 ConVars e `gameinfo.gi` Otimizados (ex.: Sqooky / Kaizuchaneru)
Os configs comunitários tentam reduzir carga via bloco `ConVars` no `gameinfo.gi` ou `machine_convars.vcfg`. Porém, o dump real de `DumpSource2/convars.txt` (`[CONFIRMADO EM FONTE]`: [`convars.txt`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/DumpSource2/convars.txt)) expõe limites estruturais severos:

| ConVar Real (Deadlock) | Valor Default | Flags Confirmadas | Por que não basta |
| :--- | :--- | :--- | :--- |
| `r_texture_lod_scale` | `1` | `cheat gameinfo_cannot_override` | Bloqueado para usuários comuns; impede reduzir mip globalmente. |
| `r_fallback_texture_lod_scale` | `2` | `cheat gameinfo_cannot_override` | Bloqueado; não pode ser sobrescrito via `gameinfo.gi`. |
| `r_texture_stream_max_resolution` | `2147483647` | `min: 512, developmentonly defensive` | Piso rígido de **512 px** — não limita texturas de cenário a 256/128 px em iGPU 2 GB. |
| `r_texture_nonstreaming_load` | `true` | `developmentonly defensive` | Texturas fora do pool de streaming carregam em resolução cheia. |
| `r_texture_pool_size` | `1600` | `developmentonly defensive` | Reduzir o pool apenas acelera eviction/thrashing (stutters em **Perfil A** e **Perfil C** após 25–45 min) se os mips base continuarem gigantes. |
| `sc_force_lod_level` | `-1` | `cheat gameinfo_cannot_override` | Impossível forçar LOD1/LOD2 global via ConVar sem `sv_cheats`. |
| `sc_instanced_mesh_lod_bias` | `1.25` | `developmentonly defensive` | Afeta apenas instanced meshes; não diferencia heróis de props estáticos. |
| `r_particle_max_detail_level` | `3` | `min: 0, max: 3, developmentonly defensive` | Controle global grosseiro; não corta `C_OP_RenderDeferredLight` nem fumaça decorativa preservando telegraphs críticos. |
| `cl_particle_max_count` | `0` | `developmentonly defensive` | Sem semântica de habilidade; um cap global baixo pode cortar projetéis/AoEs em teamfight 6v6. |
| `r_particle_max_draw_distance` | `1000000` | `cheat` | Bloqueado para uso competitivo. |
| `r_farz` | `-1` | `clientdll cheat` | Embora mencionado em issues antigas como funcional em build anterior, aparece marcado `cheat` no dump atual — e reduzir far plane corta visibilidade competitiva. |

Além disso, dois problemas crônicos afetam configs manuais (`[CONFIRMADO EM FONTE]` via [`Sqooky#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102)):
- **ConVars com flag `archive`** (ex.: `cl_ragdoll_limit`, `enable_boneflex`, `func_break_max_pieces`) são sobrescritos por `machine_convars.vcfg` no `userdata` da Steam, tornando edits em `gameinfo.gi` ineficazes para jogadores existentes.
- **Drift de `PGIVersion` e render paths:** Substituir `gameinfo.gi` completo após um patch da Valve reverte mudanças de shader/iluminação (`BakePrecomputedShadows`, `directional_irradiance_sh2_lum`), causa crashes ou bloqueio de matchmaking.

### 2.2 Mods Manuais de Textura / Partícula ("No-Particles", "Low-Poly" no GameBanana)
- **Distribuição frágil e legalmente problemática:** Redistribuem assets compilados derivados de `pak01_dir.vpk` da Valve; quebram a cada patch semanal de balanceamento ou atualização de mapa do Deadlock (`"FATAL ERROR: Unable to find child"` — `[CONFIRMADO EM FONTE]` via [`WindowsDigitals`](https://www.windowsdigitals.com/deadlock-fatal-error-unable-to-find-child/) e [`ExitLag`](https://www.exitlag.com/blog/deadlock-fatal-error-unable-to-find-child/)).
- **Risco competitivo:** Packs comunitários "FPS boost" frequentemente removem partículas de forma cega (fumaça de AoE, rastros, telegraphs) sem whitelist semântica derivada de VData.
- **Conflito com `addons/`:** Exigem renomeação manual (`pak01_dir.vpk` … `pak99_dir.vpk`) e edição manual de `gameinfo.gi`, quebrando sempre que a Steam verifica integridade ou atualiza o jogo.

### 2.3 Ferramentas Existentes (`Source2Viewer-CLI`, `ValvePak`, `vpkmerge`, Deadlock Mod Manager)
- **`Source2Viewer-CLI` / `ValveResourceFormat` (`VRF`)** e **`ValvePak`**: excelentes blocos de construção (MIT), já utilizados no pipeline de `deadlock-gsi-dev` ([`SKILL.md`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/SKILL.md#L36-L40)), porém não possuem pipeline automático de mip-stripping, LOD-shifting ou classificação semântica de partículas para otimização.
- **`vpkmerge` / Deadlock Mod Manager / DeadLocky**: ótimos para gerenciar mods de terceiros e resolver conflitos (inclusive com `DeadLockyAddons` separado de `addons` — `[CONFIRMADO EM FONTE]` via [`F3T1W/DeadLocky`](https://github.com/F3T1W/DeadLocky)), mas não geram localmente versões otimizadas de assets de desempenho a partir do VPK base.

---

## 3. Alternativas Técnicas Exploradas

### 3.1 Conservadora / Zero-Injection (Recomendada para MVP)
- **Estratégia:** Operar 100% offline sobre `pak01_dir.vpk` (sem tocar em memória de `deadlock.exe`, sem DLL, sem `resourcecompiler.exe`), gerando um único VPK otimizado local em `<deadlockDir>/game/citadel/opi_addons/pak01_dir.vpk` (ou `citadel/addons/pak99_dir.vpk` como fallback compatível com mods cosméticos).
- **Transforms incluídos:**
  1. **Binary Mip-Stripping conservador** (1 mip em texturas de cenário/props `>= 1024 px`; 0 mip em heróis, UI, Panorama, cubemaps, LUTs e normal maps).
  2. **LOD-Shifting via `m_lodGroupSwitchDistances`** em props de cenário (excluindo modelos de heróis, troopers, torres, MidBoss e objetivos).
  3. **Pruning de partículas `AMBIENT`** + desabilitação de `C_OP_RenderDeferredLight` / `C_OP_RenderOmni2Light` apenas em partículas `AMBIENT` e `SECONDARY` (preservando `CRITICAL` 100% intactas).
- **Patching seguro de `gameinfo.gi`:** Edição cirúrgica somente dentro de `FileSystem -> SearchPaths` (com backup + restauração em 1 clique + detecção de mudança de `PGIVersion`).
- **Avaliação nos perfis:** Excelente relação risco/retorno nos **Perfis A, B e C**; zero risco de alteração de hitbox/silhueta e zero dependência de offsets de memória.

### 3.2 Balanceada (Pós-MVP / Perfil "Competitive Low")
- **Estratégia:** Expande a Conservadora com maior cobertura mantendo a linha vermelha competitiva intacta:
  1. **Mip-Stripping agressivo seletivo**: 2 mips em albedo/roughness/AO de cenário (`2048→512`, `1024→256`, piso 256 px) e 1 mip em normal maps de cenário (`>= 1024 px`) e texturas de heróis `>= 2048 px` (ex.: `2048→1024`). Texturas de partículas `SHEET` permanecem com piso 512 px para evitar bleeding de UV.
  2. **LOD-Shifting por `m_refLODGroupMasks` + `m_lodGroupSwitchDistances`** em props estáticos e cenário (promovendo `LOD1`/`LOD2` para bit `0` com validação in-game), mantendo heróis no máximo com bias suave em longa distância.
  3. **Pruning de `SECONDARY` com cap dinâmico de `m_nMaxParticles`** (ex.: 25%–50%, piso mínimo seguro `>= 4` quando necessário para indicadores) + `m_bDisableChild = true` (quando `m_nBehaviorVersion >= 5`) para sub-emissores puramente decorativos (faíscas/fumaça secundária) + desligamento de `C_OP_RenderVolumetricEmitter` e luzes dinâmicas secundárias.
  4. **Simplificação restrita de `.vmat_c`:** Substituição de texturas auxiliares pesadas (ex.: `g_tDetail`, `g_tAmbientOcclusion`, `g_tHeight`) por textura stub `4×4` existente no jogo, sem desligar flags `F_*` que possam quebrar combos `.vcs` (sujeito a validação).
- **Avaliação nos perfis:** Ganho expressivo no **Perfil A** (2–4 GB VRAM) e **Perfil C** (cortando picos de overdraw/iluminação deferida em 6v6 e estabilizando o pool de VRAM após 30+ min). Ganho moderado no **Perfil B** (menos partículas simuladas na CPU).

### 3.3 Agressiva (Alto Risco / Pesquisa Futura)
- **Estratégia:**
  1. **Decimação offline de geometria com `meshoptimizer` (`zeux/meshoptimizer`, MIT):** Reconstruir buffers de vértice/índice reduzidos para props estáticos sem skinning, sem hitbox e sem meshlets.
  2. **Alteração de `F_*` shader features em `.vmat_c`:** Desabilitar features caras (`parallax`, `refraction`, `detail`, `ambient occlusion`) trocando o shader ou flags — exige mapear com precisão quais combos `.vcs` já existem compilados em `pak01_dir.vpk`.
  3. **Stripping até `128×128` / `64×64` em mundo + simplificação de normal maps para stub plano `4×4`:** Pode desfigurar a leitura visual de profundidade/paredes e prejudicar discernimento competitivo.
- **Por que NÃO recomendar para v1:**
  - `VRF` **não** implementa serialização de `VBIB`/`MBUF`, `MVTX`, `MIDX` nem `MSLT` (`VBIB.cs:1048` lança `NotImplementedException`).
  - Editar `F_*` sem compilar shader `.vcs` arrisca **shader error** (magenta/invisível) e stalls de compilação PSO.
  - Quebra fácil entre patches da Valve e aumenta drasticamente o custo de manutenção.

### 3.4 Inédita — O que ainda não existe
Nenhuma ferramenta pública de Deadlock combina estas **3 ideias inéditas em conjunto**:
1. **Compilador Local Patch-Proof Semântico (VData → VPK Optimizer):** Reaproveita o mesmo grafo de VData já sincronizado pelo ecossistema `deadlock-gsi-dev` (`abilities.vdata`, `heroes.vdata`, `npc_units.vdata`) para **classificar automaticamente** cada um dos milhares de `.vpcf_c` do jogo (e seus filhos recursivos `m_Children`!) em `CRITICAL`, `SECONDARY` ou `AMBIENT`, reconstruindo o VPK localmente em segundos apenas para os arquivos cujo hash mudou após um patch da Valve.
2. **Mip-Stripping Cirúrgico guiado por Telemetria de VRAM / Perfil (Zero Re-encode):** Em vez de um mod estático único, o usuário escolhe o orçamento-alvo (ex.: *"2 GB iGPU"*, *"4 GB GPU"*, *"6v6 Anti-Spike"*), e o pipeline calcula um corte ótimo de mips baseado no tamanho real (`mip0` bytes) **priorizando cortar primeiro as texturas maiores de cenário/props** — economizando centenas de MB de VRAM sem degradar uma única textura de herói ou UI.
3. **Orçamento Combinado (Asset Pipeline + ConVar/Launcher Tuning + Diff de Patch):** Se uma atualização da Valve alterar `pak01_dir.vpk` ou `PGIVersion`, o otimizador detecta automaticamente via Steam `appmanifest_1422450.acf` (`buildid`) + SHA/CRC32 das entradas, realiza **rebuild incremental** usando cache de classificação e reaplica apenas o `SearchPaths` no novo `gameinfo.gi` — nunca deixando o jogo com VPK ou `gameinfo.gi` defasado.

---

## 4. Análise de Viabilidade Técnica (Evidências Reais)

### 4.1 Binary Mip-Stripping em `.vtex_c` (SEM `resourcecompiler.exe`)

#### Layout Binário Confirmado
1. **Envelope Source 2 (`Resource`)** — `[CONFIRMADO EM FONTE]`: [`Resource.cs#L34-L286`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Resource.cs#L34-L286)
   - `0x00` `uint32 FileSize` — **Atenção:** em `.vtex_c`, `FileSize` cobre **apenas** o cabeçalho e os blocos (`REDI`/`RED2` + `DATA`), **excluindo os bytes de pixel dos mipmaps** anexados ao final do arquivo! Confirmado em [`Resource.cs#L120-L136`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Resource.cs#L120-L136) e validado nos dumps binários abaixo:
     - `BC7_testgrid_color_tga_2d6cc34.vtex_c` (512×512 BC7, 8 mips, sem compressão): `hdrFileSize = 1.860 B`, `disk = 351.380 B`, `trailing_mip_bytes = 349.520 B` (exatamente `262144+65536+16384+4096+1024+256+64+16`).
     - `ATI2N_hotel_tarp_001_freedom_psd_993397bd.vtex_c` (512×512 BC5/ATI2N, 8 mips, LZ4): `hdrFileSize = 1.948 B`, `disk = 153.573 B`, `trailing_mip_bytes = 151.625 B` (exatamente a soma de `CompressedMips`).
   - `0x04` `uint16 HeaderVersion` = `12` (`KnownHeaderVersion`).
   - `0x06` `uint16 Version` (ex.: `1`; legado = `0`).
   - `0x08` `uint32 blockOffset` (relativo à posição `0x08`; tipicamente `8`, logo tabela começa em `0x10`).
   - `0x0C` `uint32 blockCount`.
   - Entradas da tabela (stride 12 B): `uint32 blockType` (FourCC), `uint32 relOffset` (relativo à posição do próprio campo `relOffset`), `uint32 size`.

2. **Bloco `DATA` v1 do `.vtex_c` (40 B de header fixo)** — `[CONFIRMADO EM FONTE]`: [`Texture.cs#L515-L621`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L515-L621)
   - `+0x00` `uint16 Version` = `1`
   - `+0x02` `uint16 Flags` (`VTexFlags`, [`VTexFlags.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Enums/VTexFlags.cs)):
     `SUGGEST_CLAMPS (1<<0)`, `SUGGEST_CLAMPT (1<<1)`, `SUGGEST_CLAMPU (1<<2)`, `NO_LOD (1<<3)`, `CUBE_TEXTURE (1<<4)`, `VOLUME_TEXTURE (1<<5)`, `TEXTURE_ARRAY (1<<6)`, `PANORAMA_DILATE_COLOR (1<<7)`, `PANORAMA_CONVERT_TO_YCOCG_DXT5 (1<<8)`, `CREATE_LINEAR_API_TEXTURE (1<<9)`, `VIRTUAL_TEXTURE (1<<10)`.
   - `+0x04` `float[4]` `Reflectivity` (RGBA, 16 B)
   - `+0x14` `uint16 Width`
   - `+0x16` `uint16 Height`
   - `+0x18` `uint16 Depth`
   - `+0x1A` `uint8 Format` (`VTexFormat`, [`VTexFormat.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Enums/VTexFormat.cs)) — ex.: `DXT1=1`, `DXT5=2`, `RGBA8888=4`, `BC6H=19`, `BC7=20`, `ATI2N=21`, `ATI1N=27`.
   - `+0x1B` `uint8 NumMipLevels`
   - `+0x1C` `uint32 Picmip0Res` (não usado, `0` em arquivos modernos)
   - `+0x20` `uint32 extraDataOffset` (relativo a `+0x20`, típico `8`)
   - `+0x24` `uint32 extraDataCount`
   - Diretório `ExtraData` (stride 12 B): `uint32 type` (`VTexExtraData`, [`VTexExtraData.cs`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Enums/VTexExtraData.cs)), `uint32 relOffset` (relativo ao próprio campo `relOffset`), `uint32 size`.

3. **Sub-blocos `VTexExtraData` Confirmados:**
   - `FALLBACK_BITS (1)` — `[CONFIRMADO EM FONTE]` que existe (1.024 B em `bc7_test.vtex_c`, `ati2n.vtex_c` e `hemioct.vtex_c`), porém o VRF **não faz parse interno** desse bloco. Sua estrutura interna e eventual checagem de consistência pelo engine ficam marcadas como `[HIPÓTESE A VALIDAR IN-GAME]` (estratégia segura: preservar bytes verbatim).
   - `SHEET (2)` — Sequências de spritesheet/atlas com UVs normalizados `[0..1]` (`CroppedMin/Max`, `UncroppedMin/Max`). `[CONFIRMADO EM FONTE]`: [`Texture.cs#L659-L753`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L659-L753).
   - `METADATA (3)` — 128 B fixos: `+0x00` `uint16` zero, `+0x02` `uint16 DisplayRectWidth`, `+0x04` `uint16 DisplayRectHeight`, `+0x06` `int16 MotionVectorsMaxDistance`, `+0x08` `float[4] RangeMin`, `+0x18` `float[4] RangeMax`, +88 B padding. `[CONFIRMADO EM FONTE]`: [`Texture.cs#L558-L588`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L558-L588).
   - `COMPRESSED_MIP_SIZE (4)` — Cabeçalho de `size = 12` B (`uint32 compressionMethod` onde `0=None, 1=LZ4, 2=Zstd`; `uint32 mipsOffset` relativo ao próprio campo, típico `8`; `uint32 mips = NumMipLevels`), seguido **fora dos 12 B de `size`, mas dentro de `DATA.Size`**, por `int32 CompressedMips[mips]`. `[CONFIRMADO EM FONTE]`: [`Texture.cs#L589-L606`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L589-L606) e confirmado byte a byte em `ati2n.vtex_c` (`Extra[1] abs_in_data=1088, size=12, cm=1, mo=8, mc=8`, array em `1100..1132`, `DATA.Size=1132`).
   - `CUBEMAP_RADIANCE_SH (5)` — Harmônicos esféricos L2 (27 floats por cubemap). `[CONFIRMADO EM FONTE]`: [`Texture.cs#L607-L616`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L607-L616).

#### Ordem Exata dos Mipmaps e Compressão LZ4/Zstd (A Descoberta Decisiva!)
- **Ordem no disco:** **DO MENOR (`NumMipLevels - 1`, ex. 4×4) PARA O MAIOR (`mipLevel = 0`, ex. 2048×2048)!**
  `[CONFIRMADO EM FONTE]` em [`Texture.cs#L1151-L1176`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L1151-L1176) (`SkipMipmaps`), [`Texture.cs#L1229-L1271`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L1229-L1271) (`GetEveryMipLevelTexture`) e nos dumps reais:
  - Em `ATI2N_hotel_tarp_001_freedom_psd_993397bd.vtex_c`: `CompressedMips = [107657, 31406, 9135, 2491, 677, 187, 56, 16]` — ou seja, `CompressedMips` é indexado `0 = maior mip (512×512)` … `7 = menor mip (4×4)`, **mas o payload em `DataOffset` é gravado invertido: `[16, 56, 187, 677, 2491, 9135, 31406, 107657]`**!
- **Cada mip é comprimido independentemente** (bloco LZ4 raw via `LZ4Codec.Decode` ou Zstd via `ZstandardDecoder.TryDecompress`, **não** há frame encadeado entre mips!). `[CONFIRMADO EM FONTE]`: [`Texture.cs#L1178-L1206`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L1178-L1206) e [`BinaryKV3.cs#L265-L298`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/BinaryKV3.cs#L265-L298).
- **Armadilha crítica de mip não-comprimido:** Se `CompressedMips[j] >= CalculateBufferSizeForMipLevel(j)`, aquele mip específico está armazenado **cru (sem compressão)** e o tamanho real no arquivo é `min(uncompressedSize, CompressedMips[j])`! `[CONFIRMADO EM FONTE]`: [`Texture.cs#L1164-L1194`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L1164-L1194).
- **Algoritmo Exato de Truncamento (remover `K` maiores mips, `0..K-1`, sem re-encode!):**
  1. Validar elegibilidade (rejeitar `Version != 1`, `IsRawAnyImage`, `CUBE_TEXTURE`, `VOLUME_TEXTURE`, `TEXTURE_ARRAY`, `NO_LOD`, `VIRTUAL_TEXTURE`, `PANORAMA_*`, `NumMipLevels <= K`, `max(Width>>K, Height>>K) < minDimension`, ou `IsBlockCompressed` onde `(Width>>K) < 4 || (Height>>K) < 4`).
  2. Calcular `bytesToKeep`:
     $$\text{bytesToKeep} = \sum_{j = K}^{\text{NumMipLevels} - 1} \text{onDiskSize}(j)$$
     onde $\text{onDiskSize}(j) = \min(\text{uncomp}(j), \text{CompressedMips}[j])$ se `COMPRESSED_MIP_SIZE` existir, ou $\text{uncomp}(j)$ caso contrário (com alinhamento mínimo 4×4 em formatos BCn conforme `Texture.cs#L1098-L1139`).
  3. Atualizar header `DATA`: `Width >>= K`, `Height >>= K`, `NumMipLevels -= K`. (Se `DisplayRectWidth/Height > 0` em `METADATA`, escalar para `max(1, val >> K)` — se `DisplayRectWidth` virar `1` e `Width != 4`, atenção ao quirk em `Texture.cs#L487`!).
  4. Se houver `COMPRESSED_MIP_SIZE`: substituir `mips` por `NumMipLevels - K`, gravar apenas `CompressedMips[K .. oldMips-1]` (4×`K` bytes a menos) e **reconstruir o container** (atualizar `DATA.Size` e `Resource.FileSize`, ou garantir que `DATA` seja o último bloco antes do pixel data, eliminando os 4×`K` bytes sobressalentes para que `DataOffset = DATA.Offset + DATA.Size` continue apontando exatamente para o primeiro byte do menor mip!).
  5. Copiar literalmente `file[oldDataOffset .. oldDataOffset + bytesToKeep]` logo após `DATA` — **zero descompressão, zero re-compressão LZ4/Zstd, zero re-encode BC7/DXT**!
- **Nota sobre `STREAMING_MIP`:** Nenhuma flag chamada `STREAMING_MIP` existe em `VTexFlags.cs` do VRF; a paginação de streaming no Source 2 controla o upload da pirâmide armazenada via `r_texture_stream_*` e possivelmente `VIRTUAL_TEXTURE (1<<10)`. O efeito de `FALLBACK_BITS` e `r_texture_pool_size` sobre `.vtex_c` truncados é `[HIPÓTESE A VALIDAR IN-GAME]`.
- **Matemática Exata de Economia (verificada em `BC7_testgrid` 512×512 e `ATI2N` 512×512):**
  - 2048×2048 BC7 (10 mips, 5.592.400 B ≈ 5,33 MiB VRAM): remover `K=1` (→1024²) reduz para 1.398.096 B (**-75,00%** VRAM); remover `K=2` (→512²) reduz para 349.520 B (**-93,75%** VRAM).
  - `BC7_testgrid` 512×512 real: `mip0 = 262.144 / 349.520 = 75,00%`; `mip0+mip1 = 327.680 / 349.520 = 93,75%`.
  - `ATI2N` 512×512 LZ4 real: `mip0 = 107.657 / 151.625 = 71,00%` no disco; `mip0+mip1 = 139.063 / 151.625 = 91,72%` no disco (economia de VRAM descomprimida continua ~75% / ~93,75%).
- **Bloqueio VRF encontrado:** `Texture.Serialize()` lança `NotImplementedException` (`[CONFIRMADO EM FONTE]`: [`Texture.cs#L1550-L1553`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Texture.cs#L1550-L1553)) — o patcher cirúrgico de `.vtex_c` precisa ser escrito no próprio `DeadlockOPI`, copiando os demais blocos (`REDI`/`RED2`) verbatim.
- **Regras de Exclusão (`.vtex_c`):**
  - **Nunca tocar:** `panorama/**`, `materials/ui/**`, `materials/hud/**`, `materials/minimap*`, `materials/colorcorrection*`, `*_lut*`, `*_cubemap*`, `*_envmap*`, `*_font*`, `materials/models/crosshair*`, `IsRawAnyImage`, `NO_LOD`, `CUBE_TEXTURE`, `VOLUME_TEXTURE`, `TEXTURE_ARRAY`, `VIRTUAL_TEXTURE`, `PANORAMA_*`, `CUBEMAP_RADIANCE_SH`, e texturas com `Width <= 256 && Height <= 256`.
  - **Restringir (Conservador = 0 mip, Balanceado = máx 1 mip e piso ≥ 512):** `materials/models/heroes/**`, `materials/particle/**` com `SHEET`, normal maps (`ATI2N`, `DXT5nm`, `HemiOctNormal` em `REDI`/`RED2`).

---

### 4.2 Binary LOD-Shifting em `.vmdl_c` vs `meshoptimizer`

#### Estrutura Real de LOD Confirmada
- **`PermModelData_t` (bloco `DATA`, KV3)** — `[CONFIRMADO EM FONTE]`: [`PermModelData_t.h`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/DumpSource2/schemas/modellib/PermModelData_t.h), [`Model.cs#L413-L539`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Model.cs#L413-L539) e [`ModelLodInfo.cs#L13-L168`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/ModelData/ModelLodInfo.cs#L13-L168):
  - `m_refMeshes`: lista de meshes referenciados (externos `.vmesh_c` ou slots vazios preenchidos por embedded meshes em `CTRL.embedded_meshes`).
  - `m_refLODGroupMasks` (`CUtlVector<uint8>`): bit `N` setado ⇒ mesh pertence ao LOD `N`.
  - `m_lodGroupSwitchDistances` (`CUtlVector<float32>`): métrica de tamanho em tela **`100 / on-screen size of a unit sphere`** (`[CONFIRMADO EM FONTE]`: [`ModelLodInfo.cs#L18-L21`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/ModelData/ModelLodInfo.cs#L18-L21)). Quanto **mais distante** o objeto, menor ele está na tela, logo **maior** é a métrica e maior é o índice LOD escolhido (`SwitchDistances[level] <= metric` em `ModelLodInfo.cs#L122`).
  - **Hitboxes, attachments, física e skeleton** ficam em `m_hitboxsets` / `m_attachments` (em `MDAT`/mesh ou `DATA`), `m_modelSkeleton`, `m_remappingTable` / `m_remappingTableStarts` e bloco `PHYS` (`CTRL.embedded_physics`) — totalmente **desacoplados** dos pesos de seleção de LOD!
- **Inspeção real de `lod_test.vmdl_c`** (`[CONFIRMADO EM FONTE]` via fixture VRF):
  - 19 blocos: **5 pares/trios de `MVTX` + `MIDX` + `MDAT`** (formato moderno sem `VBIB`!), seguidos de `CTRL` (KV3 v5 LZ4), `RERL`, `RED2` (KV3 v5 LZ4) e `DATA` (KV3 v5 LZ4, 911 B).
  - Ou seja, modelos modernos Source 2 / Deadlock substituíram o antigo bloco `VBIB` por `MVTX` (`MeshVertexBuffer.cs`) + `MIDX` (`MeshIndexBuffer.cs`) + `MDAT` (KV3 v5), eventualmente com `MSLT` (`MeshletBuffer.cs`) e `MESH_DRAW_FLAGS_USE_COMPRESSED_NORMAL_TANGENT` (`Mesh.cs#L203`).

#### Duas Armadilhas Críticas Encontradas
1. **Armadilha da máscara `0` em `m_refLODGroupMasks`:** Em [`ModelLodInfo.cs#L97-L101`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/ModelData/ModelLodInfo.cs#L97-L101) e `#L164-L167`, uma máscara `0` (ou ausente) significa **"não gerenciado por LOD — SEMPRE visível em todos os níveis"**. Portanto, zerar a máscara do `LOD0` para escondê-lo teria o **efeito oposto**! A troca correta é:
   - **Switch-Distance Shift (mais seguro):** reduzir `m_lodGroupSwitchDistances` (ex.: `[0.0, 0.001, 0.01]`, mantendo ordem monotônica crescente) para que o engine escolha `LOD1`/`LOD2` quase imediatamente.
   - **Mask-Swap (a validar in-game):** limpar o bit `0` dos meshes exclusivos do `LOD0` (`mask & ~1L`) mantendo outro bit alto (ex.: só se `mask != 0` e **apenas** quando o `targetLod` tiver ao menos 1 mesh presente — nunca deixar `LOD0` vazio!) e ativar o bit `0` nos meshes do `targetLod` (`mask | 1L`). **Nunca** remover elementos de `m_refMeshes` (isso deslocaria índices de `m_refMeshGroupMasks`, `BoneRemapTable` e `CTRL.embedded_meshes[i].mesh_index`).
2. **Inviabilidade prática de `meshoptimizer` no MVP:** `zeux/meshoptimizer` (MIT, e port Rust `meshoptimizer-rs` — `[CONFIRMADO EM FONTE]` via [`zeux/meshoptimizer`](https://github.com/zeux/meshoptimizer)) é ideal para simplificação de triângulos em props estáticos, **mas**:
   - `VRF` **não** serializa `VBIB`, `MBUF`, `MVTX`, `MIDX` ou `MSLT` (`VBIB.cs:1048` lança `NotImplementedException`).
   - Re-serializar um `.vmdl_c` decimado exigiria re-encodar `MVTX` (incluindo tangentes/normais comprimidas), `MIDX`, regenerar `MSLT` (meshlets, se presentes) e atualizar `MDAT` (`m_nIndexCount`, `m_nVertexCount`, `m_nStartIndexOffset`).
   - Conclusão: usar **Binary LOD-Shifting em `DATA` (KV3)** para v1/v2 e deixar `meshoptimizer` apenas para um eventual spike futuro em props estáticos simples sem skinning.

---

### 4.3 Estado Real da Re-serialização de KV3 Binário (`.vpcf_c`, `.vmat_c`, `.vmdl_c`)

Existe uma confusão comum no ecossistema que esta pesquisa esclareceu diretamente no código-fonte:
- **`ValveResourceFormat/ValveKeyValue`** suporta **apenas KV3 texto**, não binário (`[CONFIRMADO EM FONTE]` via [`README/docs`](https://github.com/ValveResourceFormat/ValveKeyValue)).
- **`ValveResourceFormat/ValveResourceFormat`** (o próprio repo do VRF!) **já implementa `BinaryKV3.Serialize(Stream)`** completo para **KV3 v4 (`0x4B563304`) e KV3 v5 (`0x4B563305`)**, com `Uncompressed (0)`, `Lz4 (1)` (frames encadeados de 16.384 B via `LZ4FastChainEncoder` nos blobs binários) e `Zstd (2)`! Somente `Z3 (4)` não é suportado nem para leitura nem para escrita. `[CONFIRMADO EM FONTE]`: [`BinaryKV3.cs#L22-L125`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/BinaryKV3.cs#L22-L125) e [`BinaryKV3.Serialization.cs#L89-L393`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/BinaryKV3.Serialization.cs#L89-L393).
- **`ResourceWriteTest.ResourceModification`** já testa modificar `m_refMeshGroupMasks` e `m_name` em um `.vmdl_c` e re-serializar! `[CONFIRMADO EM FONTE]`: [`ResourceWriteTest.cs#L41-L71`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/Tests/Resources/ResourceWriteTest.cs#L41-L71).
- **Evidência independente in-game no Deadlock:** O projeto Rust `Slush97/vpkmerge` (`morphic::kv3`) portou `BinaryKV3.Serialization.cs` para emitir **KV3 v4 descomprimido**, manteve `RED2` verbatim e **validou dentro do Deadlock real** que o engine carrega `.vsndevts_c` re-serializado e honra os parâmetros editados! `[CONFIRMADO EM FONTE]`: [`spike-vsndevts-kv3.md`](https://github.com/Slush97/vpkmerge/blob/2b36a19382ce36f18867a4b69b5c09722e9054c4/docs/spike-vsndevts-kv3.md).
- **Armadilha crítica do `Resource.Serialize()`:** O próprio código avisa `NOT PRODUCTION READY! Not all blocks support serialization and will throw` (`[CONFIRMADO EM FONTE]`: [`Resource.cs#L403`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/Resource.cs#L403)). Ao editar o bloco `DATA` de `.vmdl_c`, `.vpcf_c` ou `.vmat_c`, **todos os outros blocos (`MVTX`, `MIDX`, `MDAT`, `CTRL`, `RERL`, `RED2`, `INSG`, `PHYS`, `ANIM`, `MRPH`, `SNAP`) devem ser copiados como bytes crus verbatim**, regravando apenas `DATA` + cabeçalho/tabela de blocos com offsets relativos recalculados!
- **Restrição de `KV3` versão/flag a preservar:** No `BinaryKV3.Serialization.cs#L543-L554`, `KVFlag` (ex.: `resource_name:`, `panorama`, etc.) é preservado via bit `0x80` + byte de flag. É **essencial** preservar `value.Flag` e `Data.Header.Format` GUID ao mutar `KVObject`. Além disso, confirmar se algum `.vpcf_c` do Deadlock usa compressão `Z3` ou dicionário Zstd (`compressionDictionaryId != 0`, que `WriteHeader` sempre zera na linha 134!) — se encontrar qualquer um dos dois, **abortar edição desse arquivo e mantê-lo intacto**.

---

### 4.4 Pruning Semântico de Partículas (`.vpcf_c`) com Whitelist Competitiva

#### Estrutura Confirmada de `.vpcf_c`
- Fixture real `flame_dash_light.vpcf_c` (Deadlock/VRF) confirmou 2 blocos: `RED2` (KV3 v4 LZ4, 671 B) e `DATA` (KV3 v4 LZ4, 775 B, format GUID `39d3ce1d-9442-4407-...`).
- Schema real do Deadlock (`[CONFIRMADO EM FONTE]`: [`CParticleSystemDefinition.h`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/DumpSource2/schemas/particles/CParticleSystemDefinition.h), [`ParticleChildrenInfo_t.h`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/DumpSource2/schemas/particles/ParticleChildrenInfo_t.h), [`CParticleFunction.h`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/DumpSource2/schemas/particles/CParticleFunction.h)):
  - Campos raiz: `m_nBehaviorVersion` (`int32`), `m_nInitialParticles` (`int32`), `m_nMaxParticles` (`int32`, default `1000`), `m_hFallback`, `m_nFallbackMaxCount`, `m_flMaxDrawDistance`, `m_Emitters[]`, `m_Operators[]`, `m_Renderers[]`, `m_Children[]`.
  - Cada função (`m_Emitters`, `m_Operators`, `m_Renderers`) herda `CParticleFunction` com **`bool m_bDisableOperator`** — permitindo desabilitar um renderer caro **sem remover seu índice do array**.
  - Cada entrada de `m_Children` (`ParticleChildrenInfo_t`) possui `m_ChildRef`, `m_flDelay`, `m_bEndCap`, **`m_bDisableChild`** e **`m_nDetailLevel`**.
  - **Armadilha crítica de versão (`m_nBehaviorVersion`):** Em [`ParticleSystem.cs#L130-L141`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/ParticleSystem.cs#L130-L141), `m_bDisableChild` **só surte efeito quando `m_nBehaviorVersion >= 5`**. Em definições legadas (`< 5`), é necessário usar outra estratégia (ou não modificar / ajustar `m_nDetailLevel`).
  - **Renderers confirmados no Deadlock** (`DumpSource2/schemas/particles/`):
    - **Alvos de poda em `SECONDARY`/`AMBIENT`:** `C_OP_RenderDeferredLight`, `C_OP_RenderOmni2Light`, `C_OP_RenderStandardLight`, `C_OP_RenderVolumetricEmitter`, `C_OP_RenderPostProcessing`, `C_OP_RenderTreeShake`, `C_OP_RenderFlattenGrass`.
    - **Reduzir cap / manter com cuidado:** `C_OP_RenderSprites`, `C_OP_RenderTrails`, `C_OP_RenderRopes`, `C_OP_RenderProjected`, `C_OP_RenderModels`, `C_OP_RenderAsModels`, `C_OP_RenderSimpleModelCollection`.
    - **NUNCA desabilitar (Fair-Play / Feedback Crítico):** `C_OP_RenderSound` (cues de áudio!), `C_OP_RenderStatusEffectCitadel` (estado de buff/debuff/parry em heróis!), `C_OP_RenderStatusEffect`, `C_OP_RenderLightBeam` quando pertencente a `CRITICAL`.

#### Cruzamento Semântico Real com VData do Deadlock
Análise direta executada sobre os 3 arquivos VData do `SteamTracking/GameTracking-Deadlock` (os mesmos usados pelo `deadlock-gsi-dev`, [`payload-assets-pipeline.md#L44-L47`](file:///home/antigravity/deadlock-opi-research/context/deadlock-gsi-dev/references/payload-assets-pipeline.md#L44-L47)):
- **`abilities.vdata`** (339.023 linhas): **4.876 referências** `resource_name:"particles/*.vpcf"` (**1.727 `.vpcf` únicos!**). Principais chaves: `m_strParticle` (748), `m_PreviewPathParticle` (674), `m_strParticleEffect` (424), `m_skillshotMissParticle` (329), `m_szBulletTravelTracerParticle` (188), `m_MeleeSwingParticle` (135), `m_MeleeImpactParticle` (135), `m_MeleeAttackParticle` (132), `m_particle` (122), `m_strWeaponImpactEffect` (112), `m_szMuzzleFlashEffectName` (99), `m_previewParticle` (99), `m_strParticleStatusEffect` (98), **`m_SuccessfulParryParticle` (67)**, `m_HoldBeginEffect` (67). Também confirmados: `m_ActiveParryParticle`, `m_ParryActivateParticle`, `m_SuccessfulAbilityParryParticle`.
- **`heroes.vdata`** (75.345 linhas): **7 `.vpcf` únicos** (`m_hDamageTakenParticle`, `m_hGroundDamageTakenParticle`, `m_hDeathParticle`, `m_hLowHealthParticle`, `m_hRespawnParticle`, `m_hVisibilityParticle`, `m_hAmbientParticle`).
- **`npc_units.vdata`** (15.354 linhas): **121 `.vpcf` únicos** (`m_strParticle`, `m_szMuzzleFlashEffectName`, `m_szBulletTravelTracerParticle`, `m_strWeaponImpactEffect`, `m_DeathParticle`, `m_RaysParticle`, `m_ShieldActiveParticle`, `m_ShieldImpactParticle`, `m_MeleeSwingParticle`, `m_MeleeActivateParticle`).
- **Total combinado (união sem duplicatas):** **1.842 `.vpcf` únicos** ligados diretamente a gameplay no VData!
- **Propagação em grafo (`m_Children` + `m_hFallback`):** A classificação **deve** propagar via BFS a partir desses 1.842 roots: se `ability_foo.vpcf` for `CRITICAL` e referenciar `child_ring_aoe.vpcf`, o filho herda pelo menos `CRITICAL` (ou `SECONDARY` apenas para filhos explicitamente classificados por heurística de nome/renderer como `_smoke`, `_sparks`, `_embers`, `_debris`, `_light`, **nunca** removendo o nó pai!).
- **Nota de sintaxe:** No VData texto do Deadlock a sintaxe é `resource_name:"particles/...vpcf"` (`[CONFIRMADO EM FONTE]`), **não** `resource:"..."`.

---

### 4.5 Simplificação de Materiais (`.vmat_c`)
- **Estrutura confirmada (`[CONFIRMADO EM FONTE]`):** [`Material.cs#L125-L231`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/Material.cs#L125-L231) e [`MaterialResourceData_t.h`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/DumpSource2/schemas/materialsystem2/MaterialResourceData_t.h):
  - Bloco `DATA` (KV3 v5 LZ4 em `player_start_kv3_v5.vmat_c`): `m_materialName`, `m_shaderName`, `m_intParams[]` (`{m_name, m_nValue}` — inclui todas as features `F_*`, filtradas em `GetShaderArguments()` linha 224), `m_floatParams[]`, `m_vectorParams[]`, `m_textureParams[]`, `m_dynamicParams[]`, `m_dynamicTextureParams[]`, atributos e `m_renderAttributesUsed[]`.
  - Blocos irmãos: `RERL`, `RED2`, `INSG` (vertex shader input signature — **deve ser preservado intacto!**).
- **Limitação crucial:** `player_start_kv3_v5.vmat_c` é comprimido em LZ4 e os nomes exatos das flags `F_*` caras dos shaders do Deadlock (ex.: `citadel_*.vfx`) dependem dos arquivos `.vcs` locais do jogo (`[HIPÓTESE A VALIDAR IN-GAME]`). Além disso, alterar `F_*` muda a chave de seleção do *static combo* no `.vcs` — se o combo resultante não estiver compilado no `.vcs` shipado pela Valve, o material vira **shader de erro**.
- **Estratégia segura:** Na fase Balanceada, **não mutar `F_*` cegamente**; priorizar simplificação de `m_textureParams` (substituir mapas secundários opcionais de cenário como `detail`/AO por textura `4×4` existente) e reservar mutação de `F_*` apenas para combos **confirmadamente presentes** nos `.vcs` do `pak01_dir.vpk` do usuário (ou validados no Experiment Plan da Seção 7).

---

### 4.6 Arquitetura do Local Patch-Proof VPK Builder (`ValvePak` / VPK v2)
- **`gameinfo.gi` e prioridade de montagem** — `[CONFIRMADO EM FONTE]`:
  - O `gameinfo.gi` stock ([`gameinfo.gi`](https://raw.githubusercontent.com/SteamTracking/GameTracking-Deadlock/7710b45d095368535a94595755d14ae212893aba/game/citadel/gameinfo.gi)) tem apenas `Game_UILanguage citadel_*LANGUAGE*`, `Game_LowViolence citadel_lv`, `Game citadel` e `Game core` — **não monta `citadel/addons` por padrão**.
  - Quando `Game citadel/addons` é inserido acima de `Game citadel`, o Deadlock carrega `pak01_dir.vpk` … `pak99_dir.vpk`, onde **números menores têm maior prioridade** ([`ExitLag`](https://www.exitlag.com/blog/deadlock-fatal-error-unable-to-find-child/)).
  - **Recomendação de isolamento:** Usar diretório próprio `citadel/opi_addons/pak01_dir.vpk` (como faz `F3T1W/DeadLocky` com `DeadLockyAddons`) adicionado logo antes de `Game citadel` — ou modo compatibilidade em `citadel/addons/pak99_dir.vpk` caso o usuário queira que skins cosméticas (`pak01..pak98`) vençam sobre o otimizador!
- **Formato VPK v2 e Writer pronto (`ValvePak` 7.2.0.221, .NET 10, MIT)** — `[CONFIRMADO EM FONTE]`: [`Package.Save.cs#L1158-L1319`](https://github.com/ValveResourceFormat/ValvePak/blob/c3add494825b3f9076ebf44550eb1e9b16b3c534/ValvePak/ValvePak/Package.Save.cs#L1158-L1319):
  - Header de 28 B: `MAGIC = 0x55AA1234`, `Version = 2`, `TreeSize`, `FileDataSectionSize`, `ArchiveMD5SectionSize`, `OtherMD5SectionSize = 48`, `SignatureSectionSize = 20`.
  - Cada entrada: `FileName\0`, `uint32 CRC32`, `ushort PreloadBytes`, `ushort ArchiveIndex` (`0x7FFF` se embutido), `uint32 EntryOffset`, `uint32 EntryLength`, `ushort 0xFFFF`, `SmallData`.
  - Checksums finais: `ArchiveMD5` por chunk, `MD5(treeData)`, `MD5(archiveMd5Section)`, `MD5(fullFile)` e `SignatureSection` com `ESignatureType.OnlyFileChecksum`.
  - Suporta split automático de chunks (`WriteChunkSize = 100 MiB`, gerando `pak01_dir.vpk` + `pak01_000.vpk`, ultrapassando o limite de 2 GiB de arquivo único!).
- **Rebuilding Incremental:** Chave de cache por entrada = `(vpk_path, entry_crc32_original, entry_size_original, profile_hash, pipeline_version)`. Como um patch típico da Valve altera apenas uma fração de `pak01_dir.vpk`, apenas entradas com `CRC32` diferente são reprocessadas; as demais são copiadas diretamente do cache local (ou reutilizadas de chunks já prontos), reduzindo o rebuild pós-patch para poucos segundos.
- **Execução e Teste 100% em Linux:** A VM/ambiente Linux já possui **.NET SDK 8.0.134 e 10.0.115**, **Cargo/Rust**, **CMake/G++**, **Python 3.12** e **Node 22**. Tanto `ValveResourceFormat`, `ValvePak` e `Source2Viewer-CLI` quanto o próprio `vpkmerge` (Rust) rodam nativamente em Linux! Assim, todo o parser/stripper/LOD-shifter/pruner/VPK-builder pode ser testado e verificado byte-a-byte com `Source2Viewer-CLI` e `ResourceRoundtrip` **no Linux, sem precisar do Windows**.

---

## 5. Matriz de Riscos & Impacto por Perfil de Hardware

### 5.1 Impacto Esperado por Perfil de Hardware
*(Estimativas qualitativas e matemáticas — medições reais em FPS/frametime/VRAM ficam para a Seção 7.)*

| Técnica | Perfil A (iGPU / 2–4 GB VRAM) | Perfil B (CPU antiga / DDR3-4) | Perfil C (PC médio, spikes 6v6 & degradação 25–45 min) |
| :--- | :--- | :--- | :--- |
| **Mip-Stripping `.vtex_c` (1–2 mips)** | **Altíssimo** — Redução teórica de 75%–93,75% na VRAM de texturas elegíveis; elimina thrashing/eviction e overflow para RAM via PCIe. | **Moderado** — Reduz banda de memória compartilhada (UMA em APU) e I/O de disco no carregamento de partida. | **Alto** — Reduz pressão acumulada no pool de texturas (`r_texture_pool_size`) após 25–45 min de mapa carregado + skins de 12 jogadores. |
| **LOD-Shifting `.vmdl_c` (via `DATA` KV3)** | **Médio** — Menos triângulos/vertex fetch em props distantes e sombras. | **Alto** — Menor custo de submissão/vertex shading e cache footprint em CPUs/GPUs antigas. | **Médio-Alto** — Alivia micro-picos de cena quando a câmera vira bruscamente no mid-boss/lanes em 6v6. |
| **Pruning Semântico `.vpcf_c` (`AMBIENT`/`SECONDARY`)** | **Alto** — Desligar `C_OP_RenderDeferredLight` / `Omni2Light` / `VolumetricEmitter` corta fillrate caro em iGPU. | **Alto** — Reduz trabalho de simulação CPU de partículas (`m_nMaxParticles`, `m_Operators`, `m_Emitters`). | **Altíssimo** — Ataca diretamente o principal vilão de quedas de **1% low** em teamfights 6v6 (empilhamento de overdraw + luzes deferidas + sub-sistemas). |
| **Simplificação `.vmat_c` (stubs de texturas aux.)** | **Médio** — Menos texture fetches e ocupação de VRAM (AO/detail). | **Baixo** — Pouco impacto em CPU. | **Baixo-Médio** — Menor custo de pixel shader em superfícies de cenário sobrepostas. |

### 5.2 Matriz de Riscos & Mitigações
| Risco | Severidade | Evidência / Origem | Mitigação Obrigatória |
| :--- | :--- | :--- | :--- |
| **Vantagem injusta / telegraph invisível** | **Crítica** | Fair-play / Termos Valve | Whitelist **fail-closed** baseada em `abilities.vdata`/`heroes.vdata`/`npc_units.vdata` + BFS em `m_Children`; bloquear remoção de `C_OP_RenderSound` e `C_OP_RenderStatusEffectCitadel`. |
| **Crash ou rejeição de `.vtex_c` pelo `FALLBACK_BITS`** | **Alta** | `FALLBACK_BITS` (1.024 B) não é parseado pelo VRF (`[HIPÓTESE A VALIDAR IN-GAME]`) | Manter `FALLBACK_BITS` verbatim no MVP; se falhar in-game, adicionar fallback de desabilitar stripping em texturas com essa flag ou testar re-geração. |
| **Rejeição de `KV3 v4/v5` ou `RED2` desatualizado** | **Alta** | `vpkmerge` validou v4 descomprimido em `.vsndevts_c`; `.vpcf_c`/`.vmdl_c`/`.vmat_c` são `[HIPÓTESE A VALIDAR IN-GAME]` | Preservar `RED2`/`RERL`/`INSG` verbatim; usar `v4 Uncompressed` (comprovado em `vpkmerge`) ou preservar versão/compressão original (`v5 LZ4/Zstd`) via `BinaryKV3.Serialize`. Feature flag por tipo de asset. |
| **Rejeição de `gameinfo.gi` em matchmaking** | **Crítica** | Mensagem confirmada da Valve em [`Sqooky#102`](https://github.com/Sqooky/Sqooky-configs-or-Optimizationlock/issues/102) | Editar **somente** `FileSystem -> SearchPaths`; nunca tocar em `Engine2`, `MaterialSystem2`, `NetworkSystem`, `Particles`, `RenderSystem`, `SceneSystem`, `WorldRenderer` ou `PGIVersion`. |
| **Efeito inverso no LOD (`mask = 0`)** | **Média** | [`ModelLodInfo.cs#L164`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/ModelData/ModelLodInfo.cs#L164) | Preferir `m_lodGroupSwitchDistances` primeiro; ao mexer em `m_refLODGroupMasks`, nunca zerar máscara para esconder mesh nem deixar `LOD0` vazio. |
| **Rejeição por `m_bDisableChild` em `.vpcf_c` antigo** | **Média** | [`ParticleSystem.cs#L135-L141`](https://github.com/ValveResourceFormat/ValveResourceFormat/blob/afc26b9e3a930fcc58da19726c3484a424e6a983/ValveResourceFormat/Resource/ResourceTypes/ParticleSystem.cs#L135-L141) | Verificar `m_nBehaviorVersion >= 5` antes de usar `m_bDisableChild`. |
| **Shader error (magenta) ao editar `F_*` em `.vmat_c`** | **Alta** | Combos `.vcs` pré-compilados no `pak01_dir.vpk` | Não mutar `F_*` no MVP; restringir a swaps de textura auxiliar ou combos verificados no `.vcs`. |
| **Stale VPK após patch semanal da Valve** | **Média** | `"FATAL ERROR: Unable to find child"` ([`WindowsDigitals`](https://www.windowsdigitals.com/deadlock-fatal-error-unable-to-find-child/)) | Monitorar `appmanifest_1422450.acf` (`buildid`) e `mtime`/hash de `gameinfo.gi` e `pak01_dir.vpk`; desativar VPK antigo automaticamente até rebuild incremental concluir. |
| **Risco de Anti-Cheat (VAC / relatórios)** | **Média-Alta** | Valve opera anti-cheat no Deadlock; mods visuais locais via `addons/` são amplamente usados, mas políticas podem mudar (`[HIPÓTESE A VALIDAR IN-GAME]`) | Zero DLL injection neste módulo; transparência total com o usuário (opt-in explícito, botão *"Voltar ao Vanilla em 1 clique"* restaurando `gameinfo.gi` e removendo `opi_addons/`). |
| **Espaço em disco / RAM durante build** | **Baixa** | `pak01_dir.vpk` tem vários GB | Streaming por entrada + cache incremental + `ValvePak.WriteChunkSize = 100 MiB` (sem carregar o VPK inteiro na RAM). |
| **KV3 comprimido com `Z3` ou dicionário Zstd** | **Baixa** | `BinaryKV3.cs:33` e `Serialization.cs:101,134` | Detectar `compressionMethod == 4` ou `compressionDictionaryId != 0` e pular o arquivo (pass-through seguro). |

---

## 6. Especificação de Implementação

### 6.1 Stack Recomendada
- **Worker CLI standalone (`DeadlockOPI.AssetPipeline`):** **.NET 10 (C#)** — aproveita diretamente `ValveResourceFormat` e `ValvePak` 7.2.x (ambos MIT, .NET 10 nativo, zero reimplementação de KV3/LZ4/Zstd/VPK v2, execução idêntica em **Windows x64** e **Linux x64** para CI/testes!). Pode ser publicado como self-contained AOT/single-file junto ao `DeadlockOPI.exe` ou invocado via subprocesso com progresso JSONL em stdout.
- **Fallback opcional em Rust:** Caso se prefira binário mínimo sem runtime .NET, `Slush97/vpkmerge` demonstra que `valve_pak` + `morphic::kv3` funcionam bem em Rust, porém exigiria portar o parser de `DATA` de `.vtex_c` (`COMPRESSED_MIP_SIZE`/Zstd) e `ModelLodInfo` manualmente.

### 6.2 Diagrama de Arquitetura (Pipeline Local Patch-Proof)

```mermaid
flowchart TD
    A["Steam Install: game/citadel/pak01_dir.vpk + appmanifest_1422450.acf"] --> B["PatchDetector (buildid + mtime + gameinfo PGIVersion)"]
    V["VData Local (extraído de pak01_dir.vpk): abilities/heroes/npc_units.vdata"] --> C["SemanticClassifier (Whitelist Fail-Closed + BFS m_Children)"]
    B --> D["IncrementalCache (entry CRC32 + profile_hash + pipeline_ver)"]
    C --> D
    A --> E["AssetScanner (ValvePak reader, lazy stream)"]
    E --> D
    D -->|"Cache miss"| F1["VtexMipStripper (raw surgical patcher, zero re-encode)"]
    D -->|"Cache miss"| F2["VmdlLodShifter (DATA KV3 via VRF + raw copy MVTX/MIDX/RED2)"]
    D -->|"Cache miss"| F3["VpcfSemanticPruner (DATA KV3 via VRF BinaryKV3.Serialize)"]
    D -->|"Cache miss"| F4["VmatSimplifier (opcional v2: tex aux stub)"]
    F1 --> G["OutputValidator (re-parse VRF + regras fair-play + CRC32)"]
    F2 --> G
    F3 --> G
    F4 --> G
    D -->|"Cache hit"| H["VpkBuilder (ValvePak v2, WriteChunkSize 100 MiB)"]
    G --> H
    H --> I["citadel/opi_addons/pak01_dir.vpk (+ chunks _000.vpk)"]
    B --> J["GameInfoPatcher (apenas SearchPaths, backup .bak, preserva PGIVersion)"]
    I --> K["Dry-Run / Restore Vanilla em 1 clique"]
    J --> K
```

### 6.3 Módulos e Responsabilidades
| Módulo | Entrada | Saída | Regras Críticas |
| :--- | :--- | :--- | :--- |
| `PatchDetector` | `appmanifest_1422450.acf`, `gameinfo.gi`, `pak01_dir.vpk` | `BuildFingerprint` | Se `buildid` ou `PGIVersion` mudou desde o último build, marca `opi_addons/` como pendente e dispara rebuild incremental. |
| `SemanticClassifier` | `scripts/abilities.vdata`, `heroes.vdata`, `npc_units.vdata` (do próprio `pak01_dir.vpk`!) + grafo `m_Children` | `AssetPolicyMap` (`CRITICAL` / `SECONDARY` / `AMBIENT` / `PROTECTED`) | Extrai todos os `resource_name:"particles/*.vpcf"`; resolve `CRITICAL` por chave VData (`*Parry*`, `*Ult*`, `*Stun*`, `m_PreviewPathParticle`, `m_strParticle*`, etc.) + propaga em BFS. **Fail-closed:** desconhecido = `PROTECTED`. |
| `VtexMipStripper` | Bytes crus `.vtex_c` + `VtexRule` | Bytes `.vtex_c` truncados | Não descomprime BCn; verifica flags de exclusão; recalcula `Width/Height/NumMipLevels`, `DisplayRect*` (se `METADATA`), fatia `CompressedMips[K..]`, ajusta `DATA.Size` e `Resource.FileSize`, copia prefixo `bytesToKeep`. |
| `VmdlLodShifter` | Bytes crus `.vmdl_c` + `VmdlRule` | Bytes `.vmdl_c` com `DATA` re-serializado | Modifica **somente** `m_lodGroupSwitchDistances` (e opcionalmente `m_refLODGroupMasks` validado); preserva `MVTX`, `MIDX`, `MDAT`, `CTRL`, `RERL`, `RED2`, `PHYS`, `ANIM` byte-a-byte. |
| `VpcfSemanticPruner` | Bytes crus `.vpcf_c` + `ParticleTier` | Bytes `.vpcf_c` com `DATA` re-serializado | Em `CRITICAL`: intocável (ou só desabilita `DeferredLight` em modo extremo opt-in). Em `SECONDARY`: `m_bDisableOperator = true` em renderers de luz/volumetric + cap `m_nMaxParticles`. Em `AMBIENT`: reduz `m_nMaxParticles`, `m_bDisableChild = true` (se `m_nBehaviorVersion >= 5`), desabilita luzes. **Nunca** toca em `C_OP_RenderSound` ou `C_OP_RenderStatusEffectCitadel`. |
| `VmatSimplifier` *(v2)* | Bytes crus `.vmat_c` + `VmatRule` | Bytes `.vmat_c` | Somente troca `m_textureParams` secundários opcionais em materiais de cenário por textura stub `4×4` existente; preserva `INSG` e `F_*` (até validar combos `.vcs`). |
| `VpkContainerRebuilder` | Resource original + novo `DATA` + `trailingBytes` | Resource `_c` válido | Reempacota cabeçalho Source 2 (`HeaderVersion=12`, alinhamento 16 B, offsets relativos corretos, `FileSize` excluindo trailing pixels em `.vtex_c`). Não usa `Resource.Serialize()` para evitar `NotImplementedException` em blocos binários. |
| `OutputValidator` | Bytes transformados + path | `Pass` / `SkipFallback` | Re-abre com `ValveResourceFormat.Resource.Read()`; em `.vtex_c`, verifica `CalculateTextureDataSize() == trailingBytes` e decodifica o mip 0 com `GenerateBitmap` (amostragem ou CI) sem exceção. Qualquer falha = **pass-through** (não inclui no VPK override). |
| `VpkBuilder` | Entradas validadas | `pak01_dir.vpk` + `_000.vpk` | Usa `ValvePak.Package` (`Version=2`, `WriteChunkSize=100*1024*1024`, `multiChunk=true`). Grava em diretório staging `.tmp/` e faz rename atômico. |
| `GameInfoPatcher` | `gameinfo.gi` atual | `gameinfo.gi` patchado + `gameinfo.gi.opi.bak` | Parser conservador de KV1; insere **apenas** `Game citadel/opi_addons` (ou modo compatibilidade) em `SearchPaths` antes de `Game citadel`. Mantém 100% do resto do arquivo byte-a-byte (incluindo comentários e `PGIVersion`). |

### 6.4 Estruturas de Dados / Schemas (JSON)

#### Perfil de Otimização (`optimizer-profile.json`)
```json
{
  "schema_version": 1,
  "profile_id": "perfil_a_igpu_2gb",
  "mount_mode": "isolated_opi_addons",
  "kv3_output_encoding": "v4_uncompressed",
  "textures": {
    "enabled": true,
    "world_drop_mips": 2,
    "world_min_dimension": 256,
    "normal_map_drop_mips": 1,
    "normal_map_min_dimension": 512,
    "hero_drop_mips": 1,
    "hero_min_dimension": 1024,
    "particle_sheet_min_dimension": 512,
    "exclude_globs": [
      "panorama/**",
      "materials/ui/**",
      "materials/hud/**",
      "materials/minimap*",
      "materials/colorcorrection*",
      "*_lut*",
      "*_cubemap*",
      "*_envmap*",
      "*_font*"
    ]
  },
  "models": {
    "enabled": true,
    "strategy": "switch_distance_only",
    "distance_multiplier": 0.15,
    "force_min_lod_props": 1,
    "exclude_globs": [
      "models/heroes/**",
      "models/npc/**",
      "models/props_gameplay/**",
      "models/objectives/**"
    ]
  },
  "particles": {
    "enabled": true,
    "disable_deferred_lights_on_secondary": true,
    "disable_deferred_lights_on_ambient": true,
    "disable_volumetric_on_non_critical": true,
    "secondary_max_particles_scale": 0.5,
    "secondary_min_particles_floor": 8,
    "ambient_max_particles_scale": 0.25,
    "ambient_disable_non_essential_children": true,
    "protected_renderers": [
      "C_OP_RenderSound",
      "C_OP_RenderStatusEffectCitadel",
      "C_OP_RenderStatusEffect"
    ],
    "critical_vdata_keys": [
      "m_ActiveParryParticle",
      "m_SuccessfulParryParticle",
      "m_ParryActivateParticle",
      "m_SuccessfulAbilityParryParticle",
      "m_PreviewPathParticle",
      "m_previewParticle",
      "m_strParticleStatusEffect",
      "m_MeleeAttackParticle",
      "m_MeleeSwingParticle",
      "m_MeleeImpactParticle",
      "m_szBulletTravelTracerParticle"
    ]
  },
  "materials": {
    "enabled": false,
    "allow_f_flag_mutation": false,
    "replace_world_aux_textures": false
  }
}
```

#### Manifesto de Build & Cache Incremental (`opi-manifest.json`)
```json
{
  "pipeline_version": "0.1.0",
  "steam_app_id": 1422450,
  "steam_build_id": "26147187",
  "gameinfo_pgi_version": "48C04ECAFC6448F8D3F41F0AA3A15D065501751CF45FBE32DF6CB951BC4F7F6E",
  "source_vpk_size": 0,
  "profile_sha256": "<hex>",
  "stats": {
    "vtex_stripped": 0,
    "vtex_vram_saved_bytes_est": 0,
    "vmdl_lod_shifted": 0,
    "vpcf_pruned": 0,
    "skipped_fail_closed": 0,
    "build_duration_ms": 0
  },
  "entries": {
    "materials/concrete/wall_01_color_psd_1234.vtex_c": {
      "src_crc32": 305419896,
      "src_len": 5594200,
      "action": "mip_strip_k2",
      "out_crc32": 19088743,
      "out_len": 351320,
      "tier": "WORLD"
    }
  }
}
```

### 6.5 Estratégia de Testes Offline em Linux (Sem `deadlock.exe`)
1. **Fixtures reais (já disponíveis em `ValveResourceFormat/Tests/Files/`):**
   - `.vtex_c` sem compressão (`BC7_testgrid_color_tga_2d6cc34.vtex_c`), com LZ4 (`ATI2N_hotel_tarp_001_freedom_psd_993397bd.vtex_c`), com 1 mip (`HemiOct_dark_grey_bk_tnormal.vtex_c`, deve ser **rejeitada**), com `SHEET` (`DXT5_lava_drops_sheet.vtex_c`), cubemap (`DXT1_dota_default_cube_tga_c95513b9.vtex_c`, deve ser **rejeitada**), raw PNG/JPEG (`PNG_DXT5_*`, `JPEG_DXT5_*`, devem ser **rejeitadas**).
   - `.vmdl_c` com múltiplos LODs e `MVTX`/`MIDX`/`MDAT` (`lod_test.vmdl_c`), `.vpcf_c` do Deadlock (`flame_dash_light.vpcf_c`), `.vmat_c` KV3 v5 (`player_start_kv3_v5.vmat_c`).
2. **Testes de invariante binário (xUnit/TUnit + .NET 10 no Linux):**
   - **Mip-Stripper bit-exact:** Para cada fixture elegível, rodar `Strip(K=1)` e `Strip(K=2)`, reabrir no `VRF` e comparar **pixel-a-pixel** `stripped.GenerateBitmap(mipLevel=0)` contra `original.GenerateBitmap(mipLevel=K)` — deve dar diff **0**!
   - **Roundtrip `VpkContainerRebuilder`:** Verificar que blocos não editados (`RED2`, `RERL`, `MVTX`, `MIDX`, `MDAT`, `CTRL`, `INSG`) mantêm **SHA-256 idêntico** ao original após reempacotamento.
   - **Testes de `SemanticClassifier`:** Rodar contra `abilities.vdata`/`heroes.vdata`/`npc_units.vdata` do `GameTracking-Deadlock` garantindo que **100%** dos `*Parry*`, `m_h*` de heróis e `m_PreviewPathParticle` sejam classificados como `CRITICAL`/`PROTECTED` e que `m_bDisableChild` nunca seja aplicado com `m_nBehaviorVersion < 5`.
   - **Testes de `VpkBuilder` + `Source2Viewer-CLI`:** Empacotar em `pak01_dir.vpk` v2, rodar `Source2Viewer-CLI -i pak01_dir.vpk --vpk_verify` (ou `Package.VerifyHashes()` do `ValvePak`) confirmando CRC32/MD5 válidos, e re-extrair garantindo integridade.
   - **Testes de `GameInfoPatcher`:** Testar contra cópia real de `gameinfo.gi` verificando idempotência (aplicar 2× = mesmo arquivo), preservação de `PGIVersion` e das 7 seções protegidas, e restauração byte-a-byte.
3. **Execução CI-friendly no Linux:** `dotnet test` executa toda a suíte em segundos usando os SDKs .NET 8/10 já presentes em `/usr/lib/dotnet/sdk`.

---

## 7. Experimentos de Validação Pendentes (Windows / Deadlock Real)

Como não há `deadlock.exe` nem GPU Windows neste ambiente Linux, os pontos abaixo permanecem `[HIPÓTESE A VALIDAR IN-GAME]` e devem ser executados em ordem (do menor risco para o maior) usando **Hideout / Bot Match / Replay de teamfight 6v6** com logs do console e métricas do **PresentMon / CapFrameX** (média, 1% low, 0.1% low, VRAM dedicada, committed memory e temperatura):

| ID | Experimento | Hipótese Testada | Critério de Sucesso / Abort |
| :--- | :--- | :--- | :--- |
| **EXP-01** | **Montagem isolada `citadel/opi_addons/pak01_dir.vpk`** com 1 `.vtex_c` truncado (`K=2`) + apenas `SearchPaths` modificado em `gameinfo.gi` | Deadlock carrega `.vtex_c` truncado com e sem `COMPRESSED_MIP_SIZE` (LZ4 e Zstd) e **aceita `FALLBACK_BITS` original verbatim** sem crash nem fallback borrado/preto. | Sem erro no console, textura renderiza nítida em mip `K=2`, matchmaking **não** exibe aviso de `gameinfo.gi` alterado. (Se falhar por `FALLBACK_BITS`, testar limpar/zerar a entrada `FALLBACK_BITS`.) |
| **EXP-02** | **`.vpcf_c` re-serializado (v4 Uncompressed vs v5 LZ4)** — desligar `C_OP_RenderDeferredLight` em 1 partícula de teste (`flame_dash_light.vpcf_c` ou similar) | Engine aceita `.vpcf_c` re-serializado pelo `BinaryKV3.Serialize` com `RED2` verbatim e honra `m_bDisableOperator = true` em renderers e `m_bDisableChild = true` (`m_nBehaviorVersion >= 5`). | Comparar v4 Uncompressed vs v5 LZ4: medir tempo de load e confirmar que a luz some sem sumir a partícula principal e sem warnings de schema. |
| **EXP-03** | **`.vmdl_c` LOD-Shifting** (`m_lodGroupSwitchDistances` vs `m_refLODGroupMasks` bit-swap) em 10 props de cenário do mapa | Props renderizam em `LOD1`/`LOD2` de perto sem flicker, sem quebrar colisão/luz assada (lightmap UVs) nem sombras. | Confirmar visualmente redução de polígonos no Hideout/mapa e comparar estabilidade vs `sc_force_lod_level`. |
| **EXP-04** | **Benchmark completo Perfil A (iGPU / 2–4 GB VRAM)** — Mip-Stripping `K=1` e `K=2` + Pruning `AMBIENT` | Medir queda real de VRAM dedicada/compartilhada, FPS médio e ausência de stutters de swap/eviction. | Meta: redução mensurável de ≥ 400–900 MB no pico de VRAM de cenário e melhora clara de 1% low. |
| **EXP-05** | **Benchmark completo Perfil B e C (Replay 6v6 + sessão de 35–45 min)** | Comparar baseline vanilla vs Conservador vs Balanceado em replay fixo de teamfight 6v6 **e** após 35 min contínuos. | Meta: redução mensurável de picos de frametime (ms) em 6v6 (especialmente `C_OP_RenderDeferredLight` + `SECONDARY`) e menor degradação entre min 5 e min 40. |
| **EXP-06** | **Auditoria Visual de Fair-Play (Blind A/B)** | Validar com jogador experiente que **100%** dos stuns, ultimates, AoEs, projetéis, status effects e parries permanecem instantaneamente legíveis no caos de 6v6. | Zero regressão de legibilidade em qualquer herói. Qualquer efeito duvidoso é promovido imediatamente para `CRITICAL`/`PROTECTED`. |
| **EXP-07** | **Teste de Atualização Simulada (Patch-Proof) + Matchmaking** | Alterar um byte/buildid e confirmar detecção automática, rebuild incremental cronometrado (< 15 s) e rollback vanilla limpo em 1 clique. | Confirmar ausência de bloqueios de matchmaking com `opi_addons/` e zero erro de integridade pós-restore. |
| **EXP-08** *(Opcional v2)* | **`.vmat_c` texture-param swap + inspeção de `.vcs` combos** | Confirmar se trocar `g_tDetail`/`g_tAmbientOcclusion` por stub `4×4` funciona sem tocar em `F_*` e levantar quais flags `F_*` possuem combos pré-compilados seguros. | Zero shader error (magenta) e ganho líquido > 3% de frame time GPU em Perfil A. |
