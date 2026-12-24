## Prompt 00 — Bootstrap sobre o repositório existente e inventário de APIs reais


- **ID:** `00-bootstrap_umbra25d` · **Marco:** 0 Fundação · **Dono:** integração (M)
- **Estado:** pronto · **Depende de:** nada (é o primeiro) · **Substitui:** Tarefa 1 Godot (parte "criar projeto")

### 1. Objetivo
Confirmar o estado real do repositório do Umbra25D, provar que ele compila e
passa nos testes na máquina de trabalho, criar a branch `blood-song` e
entregar o inventário de APIs reais × dossiê que todos os prompts seguintes
vão citar — sem escrever gameplay nenhum.

### 2. Contexto mínimo
- Repositório **privado** `github.com/Blvckbirdie/umbra25d`; dossiê de
  referência: v1.1.0 (2026-12-23), `main` no commit `413127e`, C++23 +
  GLSL 4.60/SPIR-V, CMake 3.28+ + Ninja, presets `debug`, `debug-asan`,
  `profile`, `release`; Linux x86_64 e Windows x64; 121 arquivos, 38.204
  linhas; **7.625 checks, 0 falhas**; CI 5/5 (GCC, Clang+libc++, ASan/UBSan
  com `UMBRA_WITH_EDITOR=OFF`, cppcheck, MSVC).
- Executáveis do dossiê: `umbra_game`, `umbra_editor_cli`
  (`--interactive`/`--overlay`/`--import-tiled`), `umbra_baker`,
  `umbra_sandbox`, `umbra_bench`, `umbra_tests`; bibliotecas
  `umbra_engine`, `umbra_editor` (isolada), módulo hot-reload
  `.so`/`.dll`.
- O Blood Song é um jogo **sobre** este motor (fatia vertical fases 1–10);
  este prompt não decide design, só estabelece a base factual.

### 3. Entradas
- Acesso ao repositório privado (credencial de quem opera; se não houver
  acesso, parar e reportar — nunca pedir token dentro do prompt/relatório).
- Dossiê técnico do Umbra25D v1.1.0 (anexado por quem opera).
- Este arquivo de prompts (regras globais acima).

### 4. O que produzir
1. Clone (ou confirmação do clone existente) e relatório de estado:
   branch/commit atuais, tag `v1.1.0` presente?, árvore limpa?, divergência
   em relação ao dossiê (commit diferente de `413127e` deve ser reportado,
   não "corrigido").
2. Build `release` do zero com os comandos do dossiê
   (`cmake --preset release && cmake --build --preset release`) e
   `ctest --preset release --output-on-failure`, com saída resumida:
   compiladores/versões, dependências instaladas, warnings (esperado: 0),
   total de checks (esperado: 7.625, 0 falhas) e tempo de build.
3. Smoke headless do que o dossiê promete, sem janela quando houver modo
   headless: `umbra_game` (headless), `umbra_sandbox`, `umbra_bench`
   (resumo P50/P95/P99), `umbra_editor_cli` validando uma `.uscene` de
   `assets/` e `--import-tiled` sobre o `.tmj` existente,
   `umbra_baker --generate-sample` (ou o equivalente real — confirmar
   `--help`/código). Cada comando: o que rodou, exit code, o que produziu.
4. Branch de trabalho **`blood-song`** criada a partir do estado confirmado
   (sem commit de gameplay; o único commit deste prompt é o inventário do
   item 5, se os Muses autorizarem commitar — caso contrário, entregar o
   arquivo no relatório).
5. `docs/blood_song/inventario_api_umbra25d.md` (caminho proposto; se o
   repositório tiver convenção melhor para docs de jogo, propor e
   justificar no relatório em vez de criar pasta nova em silêncio)
   contendo, subsistema a subsistema do dossiê §4 — `math`, `mem`, `jobs`,
   `ecs`, `core` (relógio 120 Hz), `profiler`, `platform` (GLFW/headless),
   `physics` (`Physics2D`/SoTN), `audio`, `combat` (`Combat2D`),
   `gameplay` (`EnemyAI`, `Camera25D`, `SparkParticles`), `game`
   (`WorldMap`, save `.usave`/CRC32, `GameFlowState`, chefe), `scripting`
   (C-ABI hot-reload, `RoomScriptEngine`), `assets` (glTF/PNG), `art`
   (sprites multi-camada, baker, `SlashRibbonTrail`, afterimages), `scene`
   (`.uscene`, Tiled `.tmj`, `TuningHotReloader`), `rhi` (Vulkan 1.3,
   `SoftwareRefBackend`, `HudRenderer`/`vk_hud`), `editor`
   (`EditorDocument`/`EditorOverlay`) — para cada um:
   - header(s) público(s) reais e os tipos/funções principais **como estão
     no código** (assinatura resumida, arquivo:linha);
   - confirma, corrige ou nega o que o dossiê afirma (divergência dossiê ×
     código é achado de primeira classe, listada em seção própria);
   - como o Blood Song usaria isso na fatia vertical e **o que falta**
     (gap) para: entrada por ações semânticas, tuning de física do Libras,
     golpes direcionais + Slots sobre o `Combat2D`, 7 arquétipos sobre o
     `EnemyAI`, chefe de 3 fases com invocação limitada, HUD com
     vida/aura/slots/combo/barra de chefe, texto/fonte em tela, cenas
     `.uscene`/`.tmj` com ondas/checkpoints, save de progresso do Blood
     Song, dados de balanceamento legíveis em runtime, áudio BGM/SFX,
     telemetria local de playtest;
   - convenções do repositório: estilo C++, nomenclatura, onde vive código
     de jogo hoje (`apps/`, `modules/`), como um módulo hot-reload se
     registra, o que o CI exige, regras de `CONTRIBUTING`/linters.
6. Proposta fundamentada (não implementação) de **onde vive a camada de
   jogo do Blood Song** — ex.: novo app, módulo hot-reload, pasta de jogo
   ligada ao `umbra_engine`, ou combinação — com prós/contras, impacto em
   build/CI/testes e como os prompts 01–12 nomeariam arquivos nela. A
   decisão é dos Muses sobre este relatório; os prompts seguintes usam o
   local aceito (citado como `<camada_jogo>` até lá).
7. Lista de riscos/gaps confirmados para a fatia vertical, incluindo
   obrigatoriamente: mobile/toque ausente, resolução/refresh reais do
   `umbra_game` (dossiê cita render 960×540 em llvmpipe; o alvo histórico
   1920×1080/60 fps precisa de medição, não de promessa), e qualquer
   subsistema do dossiê que não exista como descrito.

### 5. O que não fazer
- Não escrever gameplay, não criar personagem/fase/HUD, não alterar
  `umbra_engine`, testes, CI, presets ou shaders.
- Não fazer push, merge, release ou abrir PR sem autorização expressa de
  quem opera; trabalho local na branch `blood-song`.
- Não "atualizar" o repositório para outra versão, não reformatar código,
  não corrigir divergência dossiê × código editando um dos dois — reportar.
- Não inventar API no inventário: símbolo que não foi lido no código não
  entra como fato; entra como "não confirmado".

### 6. Critérios de aceite (verificáveis)
- [ ] Estado do repo reportado com commit/tag/branch e comparado ao dossiê
      (v1.1.0, `413127e`); divergências listadas ou ausência declarada.
- [ ] Build `release` limpo e `ctest --preset release` com **7.625 checks,
      0 falhas** (ou total real reportado com explicação da diferença).
- [ ] Smoke dos executáveis executado e reportado comando a comando, com
      exit codes; o que não rodou tem motivo (ex.: sem GPU/Vulkan na
      máquina) e caminho headless/`SoftwareRefBackend` tentado.
- [ ] Branch `blood-song` existe a partir do estado confirmado; `main`
      intacta (`git status`/`git log` resumidos no relatório).
- [ ] Inventário cobre todos os subsistemas do item 4.5 com
      arquivo:linha, seção de divergências dossiê × código e seção de gaps
      para a fatia vertical; nenhum símbolo inventado.
- [ ] Proposta de camada de jogo com alternativas e recomendação; nenhum
      arquivo de gameplay criado.

### 7. Como reportar o resultado
Relatório com: estado do repo, comandos e resultados de build/testes/smoke,
inventário (arquivo ou anexo), divergências, gaps, proposta de camada de
jogo e a pergunta única que bloqueia o prompt 01, se houver. Desvio sem
reporte é erro.


---

