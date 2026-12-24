# Blood Song — Prompts para o Google Antigravity sobre o Umbra25D

**Frente:** prompts (reconciliação Godot 4 → Umbra25D) · **Data:** 2026-12-24
**Decisão que origina este arquivo:** Alexsandro, 2026-12-24 — "Blood Song vai
rodar no Umbra25D, reconcilia o pacote para ele". Os prompts Godot da Tarefa
1–12 do entregável 02 (`02-programacao-godot-72eb70ff.md` §9) estão
**superseded** por este arquivo: nenhum prompt daqui pede Godot, GDScript,
`.tscn`, `.tres` ou autoload. Design, números canônicos, ordem de ensino e
escopo da fatia vertical (fases 1–10, Libras, 7 inimigos do Estágio 1,
Guardião da Floresta na fase 10) **não mudam** — muda só o motor alvo.

**Fluxo oficial:** Alexsandro dita → Muses/agentes produzem conceitos,
linguagem, pacote e prompts detalhados sem erros → **Google Antigravity
constrói as partes efetivas** sobre o repositório do Umbra25D → Muses validam
o retorno contra decisões travadas e critérios de aceite. Prompt com
divergência conhecida entre entregáveis não é enviado: corrige-se a fonte
antes (modelo padrão, `agentes-m/05-modelo-prompt-antigravity.md`).

**Como usar:** um prompt por vez, na ordem, sobre a branch `blood-song`
atualizada, só depois que o anterior for aceito pelos Muses. Quem opera o
Antigravity cola o prompt inteiro (do cabeçalho ao "Como reportar") e anexa
os arquivos listados em **Entradas** — os caminhos `shared/…` citados aqui são
do pacote dos Muses, não do repositório; no repositório do motor esses
arquivos só existem se o prompt 00/02 os tiver colocado lá. Commit ao fim de
cada prompt aceito, mensagem `prompt NN: <titulo> (blood song)`.

---

## Regras globais (valem para todos os prompts; cada prompt repete o que o afeta)

1. **Motor real, API confirmada — nunca inventada.** O dossiê técnico
   (`umbra25d_dossie_tecnico.pdf`, v1.1.0, commit `413127e`) nomeia
   subsistemas e arquivos, mas **não** documenta assinaturas. Onde este
   pacote cita um subsistema (ex.: `Combat2D`, `EnemyAI`, `HudRenderer`), o
   Antigravity deve confirmar no código os headers públicos
   (`include/umbra/…`), tipos e funções reais antes de usar, e reportar o que
   encontrou. Se a API necessária não existir, ele **para, reporta o gap e
   propõe** a menor extensão — não inventa API, não finge que existe, não
   contorna em silêncio.
2. **Não quebrar o motor.** Os **7.625 checks** do `umbra_tests` (ctest) e o
   CI 5/5 são o piso: nenhum check preexistente pode ser removido, afrouxado
   ou editado para passar; o total final de cada prompt é reportado e deve
   ser ≥ 7.625, com os checks novos nomeados. Build `release` limpo (0
   warnings novos) em todo prompt; `debug-asan` quando o prompt tocar
   memória/ponteiros/ECS.
3. **Jogo por cima do motor, motor só com justificativa.** Código do Blood
   Song vive numa camada de jogo separada (local exato definido e aceito no
   prompt 00). Alterar `umbra_engine` só quando o inventário provar que não
   há outro caminho — e aí a alteração é mínima, genérica (serve a qualquer
   jogo, sem nome "Blood Song" dentro do motor), com checks novos e reporte
   explícito do porquê.
4. **Número mora em tabela.** Balanceamento vem dos CSV do pacote
   (`herois.csv`, `inimigos.csv`, `chefoes.csv`, `fases.csv`,
   `balanceamento.csv`), nunca só do texto do prompt e nunca hardcoded
   espalhado. Valores citados nos prompts são conferência: se prompt e CSV
   divergirem, o Antigravity para e reporta — não escolhe um dos dois.
5. **Valores canônicos travados** (fonte: entregável 03 reconciliado +
   CSV): janela de combo **1,6 s** (receber dano reduz a janela restante
   pela metade, sem zerar); marcos de combo 10/25/50/100; **Slot 1** recarga
   6 s **sem custo de aura**; **Slot 2** recarga 8 s **sem custo**; **Slot
   3** recarga 10 s **+ 15 de aura**; **Slot 4 (Ultimate)** exige barra
   cheia (**100 de aura**); Guardião da Floresta HP 650, fases **A
   100–65% / B 65–35% / C <35%**, invocação **só na fase B, até 2 Lobos de
   Raízes por vez e 4 no total**, nenhuma invocação nova na fase C (nunca
   Vultos, nunca "acima de 50%"); telegrafia mínima de ataque inimigo
   0,45 s, pesados ≥ 0,75 s.
6. **Ordem de ensino canônica** (fases 1–10): 1 movimento/pulo/esquiva/N-N-N
   + Lobo de Raízes · 2 investida (frente) + Corvo do Pântano · 3 lançador
   (cima) + Vulto da Floresta · 4 esmagamento (baixo) + Sapo Venenoso · 5
   Slot 1 + Espírito da Névoa · 6 Slot 2 + Druida Corrompido · 7 Slot 3 +
   Ogro de Lama · 8 Ultimate (nenhum inimigo novo) · 9 exame completo · 10
   Guardião da Floresta. Nenhum prompt adianta, atrasa ou troca essa ordem.
7. **Tempo em ticks de 120 Hz.** A simulação é determinística a 120 Hz
   (`dt = 8,333 ms`). Todo tempo de gameplay (combo, recargas, telegrafias,
   i-frames) é expresso em ticks inteiros derivados dos segundos canônicos
   (ex.: 1,6 s = 192 ticks; 6/8/10 s = 720/960/1200 ticks; 0,45 s = 54
   ticks). Onde a conversão não é exata (ex.: esquiva 0,28 s), o
   Antigravity reporta a tabela de conversão e o arredondamento adotado —
   não arredonda em silêncio.
8. **Plataformas: Linux/Windows agora; mobile é gap aberto.** O Umbra25D
   v1.1.0 suporta Linux x86_64 e Windows x64 (GLFW3: teclado, gamepad,
   mouse). **Não há** suporte mobile/toque no dossiê. Nenhum prompt desta
   fatia promete build mobile, botões de toque ou 60 fps em celular; a
   entrada é teclado + gamepad, desenhada por ações semânticas para não
   bloquear um futuro port. Fechar o gap mobile é decisão separada do
   Alexsandro/Blvckbirdie — o Antigravity não deve inventar camada de toque
   nem declarar o jogo "pronto para mobile".
9. **Nomenclatura:** pastas/arquivos estruturais em inglês `snake_case`;
   conteúdo do jogo em português sem acentos (`libras`, `lobo_de_raizes`,
   `guardiao_da_floresta`, `fase_001`…`fase_010`); código C++ segue as
   convenções já existentes do repositório (confirmadas no prompt 00 a
   partir de `CONTRIBUTING`/linters/código vizinho), sem impor estilo novo.
10. **Arte/áudio finais não são deste pacote.** Sprites, cenários e trilhas
    entram como placeholders legíveis (`.png` multi-camada ou formas do
    próprio motor) com caminho e nome finais estáveis, para a arte à mão
    substituir sem mudar código. Nenhum prompt gera arte final nem declara
    placeholder como definitivo.
11. **Desvio sem reporte é erro.** Todo retorno lista arquivos
    criados/alterados, como testou (comandos e resultados), o que ficou
    pendente/ambíguo e qualquer desvio do prompt com o motivo (modelo
    padrão §7). Os Muses conferem o aceite item a item; reprovado vira
    prompt de correção no mesmo modelo, citando o item e a evidência.

### Mapa: tarefa Godot antiga → prompt Umbra25D

| Godot (02 §9, superseded) | Prompt aqui | O que muda de verdade |
|---|---|---|
| T1 Projeto e estrutura base | 00 + 01 | Não se cria projeto: clona-se o motor existente, inventaria-se a API real, branch `blood-song`, camada de jogo sobre `umbra_game`/headless |
| T2 Entrada unificada PC/mobile | 01 | GLFW3 teclado/gamepad/mouse; sem toque (gap mobile, regra 8) |
| T3 Componentes de combate | 03 + 04 | `Health/Aura/Hitbox` etc. não se recriam do zero: mapeiam-se sobre `Combat2D` + ECS existentes; só o que faltar nasce na camada de jogo |
| T4 Jogador: movimento | 03 | Física SoTN 120 Hz existente (`Physics2D`, coyote/buffer/backdash) ajustada por tuning aos valores do Libras |
| T5 Combate direcional, combo, Slots | 04 | Sobre o frame data/hitboxes do `Combat2D`; combo de 3 golpes + `AirSlash` existentes ≠ kit direcional + Slots — estender, não duplicar |
| T6 HUD e controles de toque | 05 | `HudRenderer`/`vk_hud` existentes; sem controles de toque |
| T7 Inimigo base e 7 inimigos | 06 | Sobre `EnemyAI` (hoje `ShadowStalker`/`ArmoredWarden` no dossiê): 7 arquétipos novos, sem renomear os existentes |
| T8 Fase base, ondas, checkpoints, save | 07 | `Camera25D`, `WorldMap`/checkpoints e save `.usave` com CRC32 existentes; ondas por dados |
| T9 Fases 1–9 | 08 | Cenas `.uscene` (nativo) e/ou mapas Tiled `.tmj` via `umbra_editor_cli --import-tiled`; sem `.tscn` |
| T10 Guardião da Floresta | 09 | O chefe existente (`Ashen Sovereign`, 2 fases) é referência de mecanismo, não o Guardião (3 fases, 65/35%) |
| T11 Menus e fluxo | 11 | Sobre `GameFlowState`/`WorldMap` se servirem; texto/fonte a confirmar no código |
| T12 Polimento, desempenho, builds | 12 | Presets `release`/`debug-asan`/`profile`, `umbra_bench`, builds Linux/Windows; sem Android/iOS |
| — (novo) | 02 | Dados: CSV do pacote → formato que o motor realmente lê (a confirmar; `.tres` não existe aqui) |
| — (novo) | 10 | Áudio explícito sobre `Audio2D`/`WavLoader`/`BgmStreamer` (`.wav`/`.ogg`) |

### Ordem e dependências

`00 → 01 → 02 → 03 → 04 → 05 → 06 → 07 → 08 → 09 → 10 → 11 → 12`
(10 pode andar em paralelo a 08/09 depois do 07, se os Muses liberarem;
nenhum outro paralelismo sem aceite registrado).

---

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

## Prompt 01 — Camada de jogo do Blood Song, entrada semântica e cena de teste

- **ID:** `01-camada_jogo_entrada` · **Marco:** 0 Fundação / 1 Combate (base) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 00 aceito (local da camada de jogo decidido) · **Substitui:** Tarefas 1 (estrutura) e 2 (entrada) Godot

### 1. Objetivo
Existir a camada de jogo do Blood Song compilando e rodando sobre o
Umbra25D (janela e headless), com entrada por ações semânticas de
teclado/gamepad e uma cena de teste vazia que prova o laço — sem gameplay.

### 2. Contexto mínimo
- Local e forma da camada de jogo: os aceitos no prompt 00 (app, módulo
  hot-reload ou pasta ligada ao `umbra_engine`). Se o aceite do 00 não
  definiu, parar e pedir a decisão — não escolher sozinho.
- Plataforma do motor: GLFW3 (teclado, gamepad, mouse) + `HeadlessWindow`
  determinístico; simulação fixa a 120 Hz. Sem toque/mobile (regra global
  8): nenhuma ação depende de toque, mas nenhuma ação é "tecla X" — tudo é
  ação semântica remapeável.
- Ações semânticas da fatia vertical (herdadas do design, nomes estáveis):
  `move_left`, `move_right`, `aim_up`, `aim_down`, `jump`, `attack`,
  `dodge`, `slot_1`, `slot_2`, `slot_3`, `slot_4`, `pause`, `confirm`,
  `cancel`. Padrões: teclado ←/→ ou A/D, ↑/↓ ou W/S, Espaço, X ou J, Shift
  ou K, 1–4, Esc/P, Enter/Esc; gamepad: analógico esquerdo/direcional,
  botões inferior/esquerdo/direito e superiores/gatilhos para slots,
  Start/Menu para pausa (mapear para os códigos reais do GLFW/módulo de
  plataforma confirmados no 00; divergência de mapeamento é reportada).
- A direção do golpe (neutro/cima/frente/baixo) será lida **no instante** em
  que `attack` é pressionado (prompt 04); a entrada já deve expor eixo de
  movimento, direção de mira e `just_pressed` por tick de simulação, sem
  depender de taxa de renderização.

### 3. Entradas
- Inventário aceito do prompt 00 (APIs de `platform`, `core`, `scripting`,
  convenções e local da camada de jogo).
- Regras globais deste arquivo.

### 4. O que produzir
1. Esqueleto da camada de jogo em `<camada_jogo>`: alvo de build integrado
   ao CMake/presets existentes sem quebrar os alvos atuais; ponto de
   entrada que sobe o laço do motor (janela GLFW e modo headless),
   atualiza a 120 Hz e encerra limpo. Se a forma aceita for módulo
   hot-reload C-ABI, registrar pelo mecanismo real confirmado no 00 e
   provar um reload em execução; se for app/pasta, provar o executável.
2. Módulo de entrada da camada de jogo: traduz teclado/gamepad (e mouse só
   para menus, se o motor expuser) nas ações semânticas acima, com
   `pressed`/`just_pressed` por tick, eixo de movimento, direção de mira,
   detecção do dispositivo ativo, trava de entrada (transições/cutscene) e
   remapeamento persistido pelo mecanismo que o motor já tiver (se não
   tiver, formato mínimo na camada de jogo, reportado — sem inventar API do
   motor).
3. Cena de teste mínima (`.uscene` ou o formato confirmado) com chão
   placeholder e um marcador que responde às ações (move/pula visualmente
   ou registra em log/HUD de debug), rodável em janela e em headless com
   entrada roteirizada/determinística.
4. Checks novos no `umbra_tests` (ou suíte da camada de jogo integrada ao
   ctest, conforme convenção do repo): mapeamento ação↔dispositivo,
   `just_pressed` dura um tick, trava de entrada bloqueia ações, remapeamento
   persiste. Nomes dos checks listados no relatório.
5. README curto da camada de jogo: como compilar, rodar (janela/headless),
   rodar os testes e onde cada prompt seguinte vai colocar código.

### 5. O que não fazer
- Nenhum gameplay: sem Libras, sem combate, sem inimigo, sem HUD final.
- Não alterar `umbra_engine` para "facilitar" a entrada; se faltar API de
  plataforma, reportar o gap e propor a menor extensão genérica antes de
  implementá-la (regra global 3).
- Não criar camada de toque/mobile nem prometer port.
- Não ler teclado/gamepad fora do módulo de entrada da camada de jogo.

### 6. Critérios de aceite (verificáveis)
- [ ] Build `release` limpo; `ctest --preset release` verde com total
      ≥ 7.625 e checks novos nomeados; nenhum check preexistente alterado.
- [ ] Cena de teste roda em janela e em headless; em headless, sequência de
      entrada roteirizada produz o mesmo resultado em duas execuções
      (determinismo reportado com a evidência).
- [ ] Teclado e gamepad disparam as mesmas ações semânticas na cena de
      teste; dispositivo ativo é detectado e reportado; trava de entrada
      funciona.
- [ ] Nenhum arquivo do motor alterado, ou cada alteração listada com
      justificativa genérica e checks que a cobrem.
- [ ] README da camada de jogo permite a outra pessoa compilar e rodar sem
      perguntar.

### 7. Como reportar o resultado
Arquivos criados/alterados, comandos de build/teste/execução com
resultados, checks novos, gaps de API encontrados e desvios com motivo.

---

## Prompt 02 — Dados canônicos: CSV do pacote legíveis pelo jogo

- **ID:** `02-dados_canonicos` · **Marco:** 0 Fundação (F-03) · **Dono:** programação + balanceamento
- **Estado:** pronto · **Depende de:** 01 aceito · **Substitui:** parte de dados das Tarefas 3/5/7/8/9 Godot (`.tres` não existe aqui)

### 1. Objetivo
Os números canônicos da fatia vertical morarem em dados editáveis que o
jogo lê em runtime (ou em build, se for o mecanismo real do motor), com
validação automática — nenhum número de balanceamento hardcoded espalhado
pelo código dos prompts seguintes.

### 2. Contexto mínimo
- Fonte editável: CSV do pacote (`herois.csv`, `inimigos.csv`,
  `chefoes.csv`, `fases.csv`, `balanceamento.csv`), já reconciliados com os
  valores canônicos (combo 1,6 s; Slots 6 s sem custo / 8 s sem custo /
  10 s + 15 aura / barra cheia 100; Guardião 650 HP, 65/35%, Lobos só na
  fase B até 2/4; ordem de ensino fases 1–10).
- O motor tem, pelo dossiê: `.uscene` (texto, hot-reload de tuning),
  `TuningHotReloader`, JSON em `scene`, importador Tiled `.tmj`. **Qual**
  mecanismo serve para dados de balanceamento (herói, golpes, inimigos,
  chefão, ondas) é fato a confirmar no código/inventário do 00 — este
  prompt não pressupõe formato.
- Linhas `PENDENTE` dos CSV (heróis não jogáveis, chefões fora da fatia)
  não são dados da fatia vertical: não inventar valor para preencher.

### 3. Entradas
- Os 5 CSV acima (anexados por quem opera; conferir que são as versões
  reconciliadas — combo 1,6 e Guardião 65/35% presentes).
- Inventário do 00 (mecanismos de dados/tuning reais) e camada de jogo do 01.
- Tabelas do entregável 03 §5 (conferência humana dos mesmos números).

### 4. O que produzir
1. Decisão de formato fundamentada no inventário: usar o mecanismo real do
   motor se ele cobrir os dados da fatia; se não cobrir, o menor carregador
   na camada de jogo (ex.: ler os próprios CSV ou JSON gerado deles),
   reportando por que o mecanismo do motor não serviu. CSV continua sendo
   a fonte editável; qualquer formato gerado é artefato, não se edita à mão.
2. Dados da fatia vertical carregáveis e tipados na camada de jogo:
   Libras (HP 100, corrida 5,2 m/s, pulo 2,4 m/ápice 0,38 s, esquiva
   3,2 m/0,28 s, i-frames 0,22 s, recarga 0,65 s, poções, aura 0–100 e
   ganhos +3/+4/+4/+2, morte volta a 50); golpes (N1 8/0,32 s, N2 8/0,32 s,
   N3 12/0,45 s, cima 10/0,50 s, frente 12/0,45 s, baixo 18/0,65 s, Slot 1
   16/0,60 s recarga 6 s sem custo, Slot 2 20/0,55 s recarga 8 s sem custo,
   Slot 3 22/0,55 s recarga 10 s + 15 aura, Ultimate 60/1,60 s barra
   cheia); janela de combo 1,6 s e marcos 10/25/50/100; 7 inimigos do
   Estágio 1 (HP/dano/velocidade/recarga/aura da tabela do 03 §5.2);
   Guardião (650 HP, limiares 65/35%, danos/telegrafias/janelas 1,4 s e
   1,8 s, invocação 2/4 só na fase B); fases 1–10 (nome, novidade, inimigo
   novo, total, máx. ativos, checkpoints, recompensa — ondas detalhadas
   entram no prompt 08 a partir das fichas do 03 §3).
3. Conversão segundos → ticks de 120 Hz centralizada e testada (regra
   global 7), com tabela de conversão no relatório.
4. Validador executável (check no ctest ou ferramenta da camada de jogo):
   falha se faltar campo obrigatório da fatia, se combo ≠ 1,6 s, se Slot
   1/2 tiver custo de aura, se Slot 3 ≠ 10 s + 15, se Ultimate ≠ barra
   cheia, se Guardião ≠ 65/35% ou invocação ≠ (só B, ≤2, ≤4), se a ordem
   de ensino das fases 1–10 divergir da canônica, ou se houver acento/
   espaço em identificador de conteúdo.
5. Hot-reload de tuning ligado se o mecanismo real permitir (editar dado
   com o jogo rodando reflete sem recompilar); se não permitir, reportar.

### 5. O que não fazer
- Não alterar número canônico, não preencher `PENDENTE` com invenção, não
  criar dados dos estágios 2–5/heróis não jogáveis além do que os CSV já
  trazem.
- Não espalhar constante de balanceamento pelo código: quem consome lê
  daqui (prompts 03–09 serão cobrados nisso).
- Não editar os CSV para "fazer o validador passar": divergência é
  reportada aos Muses.

### 6. Critérios de aceite (verificáveis)
- [ ] Jogo/cena de teste carrega os dados da fatia e imprime/expõe os
      valores-chave; conferência campo a campo contra CSV/03 §5 no
      relatório (amostra completa de Libras, Slots, Guardião e 7 inimigos).
- [ ] Validador roda no ctest e falha nos casos negativos listados
      (evidência: pelo menos combo, custo de Slot e limiar do Guardião
      adulterados em teste são rejeitados).
- [ ] Build `release` limpo; ctest verde, total ≥ 7.625, checks novos
      nomeados.
- [ ] Busca no código da camada de jogo não encontra os números canônicos
      hardcoded fora da camada de dados/testes (comando e resultado no
      relatório).

### 7. Como reportar o resultado
Formato escolhido e por quê, arquivos criados/alterados, tabela de
conversão para ticks, resultado do validador (positivo e negativos),
checks novos e desvios.

---

## Prompt 03 — Libras jogável: movimento e estados sobre a física do motor

- **ID:** `03-libras_movimento` · **Marco:** 1 Combate (C-01) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 02 aceito · **Substitui:** Tarefas 3 (parte) e 4 Godot

### 1. Objetivo
Libras anda, corre, pula, cai, esquiva, reage a dano e morre numa cena de
teste, usando a física 120 Hz do Umbra25D ajustada aos valores canônicos —
ainda sem ataques.

### 2. Contexto mínimo
- Física do dossiê: `Physics2D` estilo SoTN, determinística a 120 Hz,
  gravidade assimétrica, corte de pulo variável, coyote time 83 ms, jump
  buffer 100 ms, backdash com i-frames 100 ms e afterimages, rampas até
  50°, plataformas one-way, CCD swept AABB, `SpatialHashGrid`. Confirmar
  no inventário/código o que é tuning ajustável (`SoTNTuning`) e o que é
  fixo — **não** reescrever a física.
- Valores do Libras (dados do prompt 02): HP 100, corrida 5,2 m/s, altura
  de pulo 2,4 m, ápice 0,38 s, esquiva 3,2 m em 0,28 s com invulnerável
  0,22 s e recarga 0,65 s. Onde o tuning padrão do motor divergir (ex.:
  i-frames do backdash 100 ms ≠ esquiva canônica 0,22 s), vale o canônico
  via dado/tuning da camada de jogo; divergência impossível de ajustar é
  reportada, não aceita em silêncio.
- Entrada só pelas ações semânticas do prompt 01. Sprite placeholder do
  Libras com aura vermelha (`#E62E3D` nos dados), caminho/nome finais
  estáveis para a arte à mão substituir.

### 3. Entradas
- Dados do Libras (prompt 02), entrada semântica (01), inventário (00:
  `physics`, `ecs`, `art`/afterimage, `platform`).
- Ficha da fase 1 do entregável 03 §3 (o que o movimento precisa permitir:
  tronco com pulo simples, raiz baixa com esquiva/pulo, plataformas de
  galhos) como referência de sensação, não como cena final.

### 4. O que produzir
1. Entidade jogável do Libras na camada de jogo (ECS do motor se for o
   caminho confirmado; senão o mecanismo real equivalente, reportado) com
   estados explícitos: parado, correndo, pulando, caindo, esquiva,
   ferido, morto — transições só pelas regras do design (esquiva a partir
   de chão/ar com recarga; dano interrompe, exceto o que o prompt 04
   definir para o Ultimate; morte emite evento para checkpoint/fluxo).
2. Tuning aplicado a partir dos dados: corrida, pulo (altura/ápice/corte
   variável), coyote/buffer (manter os do motor se não conflitarem;
   reportar valores finais), esquiva (distância/duração/i-frames/recarga
   canônicos), rampas e one-way funcionando na cena de teste.
3. Vida/dano mínimos para testar ferido/morte (fonte de dano de teste,
   ex.: espinho), com invulnerabilidade temporária — sem criar sistema de
   combate paralelo ao `Combat2D` (o combate é o prompt 04; aqui só o
   necessário para os estados, reusando o que o motor já tiver).
4. Cena de teste do jogador: chão, plataformas (incl. one-way e rampa),
   vão, espinho; rodável em janela e headless com entrada roteirizada.
5. Checks novos: esquiva respeita distância/duração/i-frames/recarga em
   ticks; pulo atinge altura/ápice dentro de tolerância declarada; coyote
   e buffer funcionam nos limites; morte emite evento uma única vez;
   determinismo headless (mesma entrada → mesmo estado final).

### 5. O que não fazer
- Sem ataques, sem combo, sem Slots (prompt 04), sem HUD final (05), sem
  inimigo (06).
- Não alterar a física do motor para caber no Libras; ajuste é tuning/dado
  da camada de jogo ou extensão genérica justificada e reportada.
- Não importar mecânica nova do motor como regra do jogo sem decisão
  (ex.: Perfect Dodge do `Combat2D` não vira regra do Blood Song aqui).

### 6. Critérios de aceite (verificáveis)
- [ ] Na cena de teste, Libras anda/pula/cai/esquiva/reage/morre em
      teclado e gamepad; headless roteirizado reproduz o mesmo resultado
      duas vezes.
- [ ] Medições reportadas batem com os dados: corrida, altura/ápice do
      pulo, esquiva (distância, duração, i-frames, recarga) em ticks e
      segundos, com tolerâncias declaradas.
- [ ] Build `release` limpo; ctest verde ≥ 7.625 com checks novos
      nomeados; `debug-asan` limpo se tocou ECS/memória.
- [ ] Nenhum número do Libras hardcoded fora dos dados do prompt 02.

### 7. Como reportar o resultado
Arquivos, tuning final × padrão do motor (tabela), medições, comandos de
teste com resultados, checks novos, gaps e desvios.


---

## Prompt 04 — Combate direcional, combo de 1,6 s e Slots 1–4 sobre o Combat2D

- **ID:** `04-combate_combo_slots` · **Marco:** 1 Combate (C-02/C-03/C-04) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 03 aceito · **Substitui:** Tarefas 3 (parte) e 5 Godot

### 1. Objetivo
Libras luta com o kit completo da fatia vertical — N-N-N, lançador (cima),
investida (frente), esmagamento (baixo), Slots 1–4 e Ultimate — sobre o
`Combat2D` do motor, com combo, aura e recargas exatamente nos valores
canônicos, provado em cena de teste com alvos.

### 2. Contexto mínimo
- `Combat2D` do dossiê: frame data a 120 Hz, combo de 3 golpes +
  `AirSlash`, dash-cancel, hitboxes/hurtboxes, Perfect Dodge, hitstop.
  Confirmar no código o que disso é reutilizável e o que é específico do
  jogo de exemplo do motor. O kit do Blood Song **não** é o combo do
  exemplo: estender/mapear, sem duplicar sistema de hitbox paralelo e sem
  apagar o comportamento existente do motor (checks dele continuam verdes).
- Direção lida no instante de `attack`: neutro = próximo corte do N-N-N
  (8/8/12 de dano; 0,32/0,32/0,45 s; terceiro corte com empurrão maior),
  cima = lançador (10; 0,50 s; lança leves/médios e permite continuar no
  ar, incl. Slot 1 aéreo), frente = investida (12; 0,45 s; fecha distância
  e atravessa vão curto), baixo = esmagamento (18; 0,65 s; quebra guarda
  leve, derruba, quebra piso marcado — piso quebrável entra nas cenas do
  prompt 08, aqui basta o golpe e o evento).
- Combo: cada acerto confirmado renova a janela de **1,6 s (192 ticks)**,
  soma o contador e concede aura (+3 golpe básico, +4 direcional);
  receber dano **reduz a janela restante pela metade**, sem zerar; sem
  acerto na janela, zera. Marcos 10/25/50/100 geram evento de feedback,
  sem dano extra.
- Slots (dados do prompt 02): **1** Corte Giratório 16/0,60 s, recarga
  **6 s, sem custo de aura** · **2** Investida Aprimorada 20/0,55 s,
  recarga **8 s, sem custo** · **3** Projétil Vermelho 22/0,55 s, recarga
  **10 s + 15 de aura** · **4** Ultimate 60/1,60 s, **só com barra cheia
  (100)**, área frontal ampla, não interrompido por dano comum. Aura
  0–100; derrotar inimigo e receber dano concedem aura conforme dados
  (ligação com inimigos no prompt 06; aqui alvos de teste já concedem).
- Hitstop, slash ribbons, faíscas (`SparkParticles`) e afterimages do
  motor podem dar o feedback placeholder; nenhum deles muda número/regra.

### 3. Entradas
- Dados de golpes/Slots/aura/combo (02), Libras jogável (03), entrada (01),
  inventário (00: `combat`, `gameplay`/partículas, `art`/ribbons).
- Entregável 03 §5.1 (tabela de golpes e janela de combo) para conferência.

### 4. O que produzir
1. Estado de ataque do Libras integrado aos estados do prompt 03, com os 4
   direcionais e Slots 1–4 dirigidos por dados (dano, tempo total, janela
   ativa, empurrão/atordoamento, custo, recarga — campos que o
   `Combat2D`/frame data real suportar; campo que não existir é gap
   reportado com proposta mínima, não campo inventado em silêncio).
2. Contador de combo + aura na camada de jogo (ou sobre o que o motor já
   tiver, se equivalente — reportar a escolha): janela 192 ticks, redução
   pela metade ao receber dano, marcos, ganho/gasto de aura, eventos para
   o HUD do prompt 05 (`combo`, `aura`, recargas, barra cheia) sem o HUD
   precisar ler o jogador a cada quadro, se o motor tiver mecanismo de
   eventos; senão, interface de leitura declarada e reportada.
3. Projétil do Slot 3 e área do Ultimate com hitboxes reais do
   `Combat2D`; lançador coloca alvo leve/médio no ar e permite acerto
   aéreo adicional; esmagamento derruba/atordoa alvo de teste.
4. Cena de teste de combate: alvos no chão e no ar (com HP visível em
   debug), alvo que revida com dano controlado (para testar redução da
   janela), chão/plataformas do prompt 03. Headless roteirizado incluso.
5. Checks novos cobrindo, no mínimo: direção no instante do golpe escolhe
   o golpe certo; N-N-N completo soma danos dos dados; combo mantém com
   acerto a 1,5 s e zera após 1,6 s sem acerto; dano reduz janela pela
   metade sem zerar; Slot 1/2 disparam com aura 0 e respeitam recarga de
   720/960 ticks; Slot 3 não dispara com aura < 15 nem em recarga (1200
   ticks) e gasta 15 ao disparar; Ultimate não dispara com aura < 100,
   dispara com 100 e zera a barra; aura ganha por acerto básico/direcional
   é +3/+4.

### 5. O que não fazer
- Não mudar valor canônico para caber no frame data do exemplo do motor;
  não transformar Perfect Dodge/dash-cancel em regra do Blood Song sem
  decisão registrada (se o mapeamento os expuser por acidente, reportar).
- Sem inimigo de verdade (06), sem HUD final (05), sem fase (08).
- Não quebrar os checks existentes do `Combat2D`; extensão do motor, se
  inevitável, genérica, mínima, com checks e justificativa (regra 3).

### 6. Critérios de aceite (verificáveis)
- [ ] Cena de teste: os 4 direcionais e Slots 1–4 executam conforme
      direção/dados, em teclado e gamepad; lançador + acerto aéreo e
      esmagamento demonstrados.
- [ ] Checks de combo/Slots/aura do item 4.5 verdes, com os ticks
      canônicos (192; 720/960/1200) evidenciados no relatório.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados;
      `debug-asan` limpo se tocou ECS/hitboxes.
- [ ] Nenhum dano/custo/recarga hardcoded fora dos dados do prompt 02.

### 7. Como reportar o resultado
Mapa "kit Blood Song × Combat2D" (o que reusou, o que estendeu, o que
faltou), arquivos, comandos/resultados de teste, checks novos, gaps e
desvios.

---

## Prompt 05 — HUD da fatia vertical sobre o HudRenderer/vk_hud

- **ID:** `05-hud` · **Marco:** 1–2 (C-05, parte de V-03) · **Dono:** programação + UI
- **Estado:** pronto · **Depende de:** 04 aceito · **Substitui:** Tarefa 6 Godot (sem controles de toque)

### 1. Objetivo
HUD legível em jogo mostrando vida, aura, Slots 1–4 com recarga, contador
de combo e barra do chefão com marcas de limiar — sobre o sistema de HUD
que o motor já tem, sem cobrir a ação.

### 2. Contexto mínimo
- Motor: `HudRenderer` estilo SoTN + passe `vk_hud` no Vulkan (dossiê).
  Confirmar no código o que ele desenha hoje (barras? texto/fonte?
  minimapa?), em que resolução/escala, e como a camada de jogo alimenta
  valores. Texto/fonte **não** estão documentados no dossiê: se não houver
  renderização de texto, reportar o gap e propor o mínimo (números do HUD
  não podem virar imagem fixa com valor embutido).
- Conteúdo do HUD (design): retrato/identidade do herói, barra de vida,
  barra de aura na cor do herói (Libras vermelha), Slots 1–4 com ícone,
  custo e véu de recarga (Slot 4 pulsa com barra cheia), contador de combo
  a partir de 2 acertos com marcos 10/25/50/100, barra do chefão só em luta
  de chefão com nome e marcas nos limiares (Guardião: 65% e 35%), indicador
  de pausa. Posição do contador de combo: uma só, declarada no relatório
  (não deixar duas fontes divergirem de novo).
- Resolução/escala: usar a real do motor confirmada no 00; HUD não pode
  cortar nem cobrir telegrafias nas resoluções suportadas testadas.
  Sem botões de toque (regra global 8).

### 3. Entradas
- Eventos/valores de vida, aura, combo e recargas (04); inventário (00:
  `rhi`/`HudRenderer`, texto/fonte, resolução).
- Entregável 04 (arte/UI) apenas como referência de intenção visual —
  placeholder legível basta; arte final é outra frente.

### 4. O que produzir
1. HUD da camada de jogo ligado aos valores reais do Libras/combate:
   vida, aura, Slots com recarga/custo, combo, barra de chefão
   (alimentada por uma fonte de teste neste prompt; o Guardião real liga
   no prompt 09), pausa.
2. Estados visuais mínimos: aura cheia (Slot 4 pulsante), Slot em recarga
   vs. pronto vs. sem aura (Slot 3/Ultimate), combo expirando, vida baixa.
   Placeholder com formas/cores do motor ou `.png` de caminho estável.
3. Cena de teste de HUD (reusar a de combate do 04): roteiro que enche/
   gasta aura, usa Slots, sobe combo, toma dano e mostra/esconde a barra
   de chefão com marcas 65/35%; captura ou descrição verificável em janela
   e, se o motor permitir, frame headless/`SoftwareRefBackend`.
4. Checks novos do que for lógica (não pixel): véu de recarga proporcional
   ao tempo restante, Slot 4 só pulsa com aura 100, marcas de limiar nas
   frações certas, combo some ao expirar a janela de 1,6 s.

### 5. O que não fazer
- Sem menus completos (prompt 11), sem controles de toque, sem arte final.
- Não ler o jogador "por fora" se houver mecanismo de eventos; não
  embutir número de balanceamento no desenho (custo/recarga vêm dos dados).
- Não alterar o passe `vk_hud`/shaders do motor sem gap provado e
  proposta genérica reportada antes.

### 6. Critérios de aceite (verificáveis)
- [ ] HUD reflete vida/aura/combo/recargas em tempo real na cena de teste,
      nos estados do item 4.2, sem cobrir personagem/telegrafia de teste.
- [ ] Barra de chefão aparece só quando ativada, com marcas em 65% e 35%.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Resolução/escala testadas e resultado reportados (o que foi medido,
      não prometido); gap de texto/fonte, se houver, reportado com proposta.

### 7. Como reportar o resultado
Arquivos, o que do `HudRenderer` foi reusado × criado, evidência visual ou
headless, comandos/resultados, checks novos, gaps e desvios.

---

## Prompt 06 — Os 7 inimigos do Estágio 1 sobre o EnemyAI

- **ID:** `06-inimigos_estagio_1` · **Marco:** 2 Fatia vertical (V-02) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 05 aceito · **Substitui:** Tarefa 7 Godot

### 1. Objetivo
Os 7 inimigos comuns do Estágio 1 (Floresta e Pântano) existirem, lutarem
com telegrafia e janela vulnerável, e morrerem soltando recompensa — sobre
o `EnemyAI` do motor, com números dos dados canônicos.

### 2. Contexto mínimo
- `EnemyAI` do dossiê traz `ShadowStalker` e `ArmoredWarden` (exemplos do
  motor). Confirmar no código como um comportamento novo se registra e o
  que é parametrizável. Os 7 do Blood Song são arquétipos novos da camada
  de jogo; não renomear/apagar os exemplos do motor nem quebrar os checks
  deles.
- Estados esperados por inimigo: patrulha/guarda, perseguição (ou manter
  distância/voar, conforme arquétipo), ataque com telegrafia, recuperação
  vulnerável, atordoado, morto. Telegrafia ≥ 0,45 s (pesados ≥ 0,75 s);
  inimigo não ataca fora de tela; no máximo 2 corpo a corpo atacam ao
  mesmo tempo nas fases 1–6 e 3 nas 7–9 (regra de encontro, aplicada nas
  cenas do prompt 08 — aqui a base precisa suportá-la).
- Os 7 (dados do prompt 02; HP/dano/recarga/aura da tabela do 03 §5.2):
  1. **Lobo de Raízes** (`lobo_de_raizes`, HP 32) corpo a corpo terrestre,
     mordida 8, investida 10, rosna antes de investir, 3,4 m/s, recarga
     1,4 s, aura +4.
  2. **Corvo do Pântano** (`corvo_do_pantano`, HP 24) distância, projétil 7
     lento e visível (projéteis inimigos a 6 m/s, evitáveis por
     pulo/esquiva/altura), bicada 6, voo curto 3,0 m/s, recarga 2,2 s, +4.
  3. **Vulto da Floresta** (`vulto_da_floresta`, HP 28) rápido, marca a
     linha antes da passagem de 9, rajada 7,0 m/s, vulnerável 1,2 s após
     passar, recarga 2,6 s, +5. (Passagem marcada, não teleporte invisível.)
  4. **Ogro de Lama** (`ogro_de_lama`, HP 110) tanque, pancada 16, onda de
     lama 12, guarda aberta 1,5 s após a pancada, 1,6 m/s, recarga 2,8 s,
     +8, conta como 2 vagas de pressão.
  5. **Espírito da Névoa** (`espirito_da_nevoa`, HP 40) controlador, pulso
     5, zona de névoa de 5 s com borda visível que reduz velocidade em 30%
     e **nunca** abaixo de 65% do normal, flutua 1,8 m/s, recarga 3,5 s, +6.
  6. **Sapo Venenoso** (`sapo_venenoso`, HP 20) explosivo, infla e pisca
     antes, salto 6, explosão 12, poça venenosa 3/s por 4 s com borda
     clara (dano só se permanecer; nunca sob checkpoint/rota obrigatória
     sem alternativa — regra de cena do prompt 08), recarga 2,0 s, +4.
  7. **Druida Corrompido** (`druida_corrompido`, HP 56) suporte, raiz 6 com
     prisão 0,8 s (recarga 4 s), cura aliada 18 a cada 6 s com feixe bem
     visível, alcance máximo e linha de visão, interrompível por dano
     pesado/lançador/esmagamento, 2,2 m/s, +8.
- Interações com o kit do Libras: lançador levanta leves/médios (Ogro e
  chefão não), esmagamento/Ultimate atordoam conforme dados, aura ao
  derrotar conforme tabela. Sprites placeholder distinguíveis por
  silhueta/cor, caminho/nome finais estáveis.

### 3. Entradas
- Dados dos 7 inimigos (02), combate do Libras (04), HUD (05), inventário
  (00: `gameplay`/`EnemyAI`, `combat`, projéteis/partículas).
- Entregável 03 §5.2 e fichas de estreia nas fases 1–7 (§3) para leitura
  de cada arquétipo.

### 4. O que produzir
1. Base comum de inimigo na camada de jogo sobre o `EnemyAI` (percepção,
   estados, vida/hurtbox via `Combat2D`, telegrafia, recuperação,
   atordoamento, morte com recompensa de aura e evento), parametrizada
   pelos dados — inimigo novo dos estágios 2–5 deve ser dado + arquétipo,
   não cópia de código.
2. Os 7 arquétipos implementados conforme o contexto mínimo, incluindo
   projétil do Corvo, linha marcada do Vulto, onda do Ogro, zona do
   Espírito, explosão/poça do Sapo e cura/raiz do Druida.
3. Cena de teste de IA: um recinto por inimigo (ou seletor), mais um
   encontro misto pequeno (ex.: Druida + 2 Lobos) para provar cura
   interrompível e prioridade de alvo; headless roteirizado incluso.
4. Checks novos, no mínimo: cada inimigo percebe/ataca com telegrafia nos
   ticks dos dados/fica vulnerável/morre com a aura certa; Vulto marca
   antes e fica vulnerável 1,2 s; zona do Espírito dura 5 s e respeita o
   piso de 65% de velocidade; poça do Sapo dura 4 s e só fere quem
   permanece; cura do Druida é 18/6 s, tem alcance/linha de visão e é
   interrompida por lançador/esmagamento; Ogro não é lançado e abre guarda
   1,5 s após a pancada.

### 5. O que não fazer
- Sem fases/ondas finais (08), sem Guardião (09), sem inimigo de outro
  estágio, sem oitavo inimigo "de brinde".
- Não mudar HP/dano/recarga/aura para "ficar melhor" — balanceamento é
  dado e decisão dos Muses/playtest.
- Não apagar/renomear `ShadowStalker`/`ArmoredWarden` nem quebrar checks
  do motor.

### 6. Critérios de aceite (verificáveis)
- [ ] Cada um dos 7 é enfrentável na cena de teste: percebe, persegue/
      mantém distância, telegrafa, ataca, fica vulnerável, atordoa quando
      aplicável e morre soltando a aura dos dados.
- [ ] Checks do item 4.4 verdes; build `release` limpo; ctest ≥ 7.625 com
      checks novos nomeados; `debug-asan` limpo se tocou ECS/IA.
- [ ] Nenhum número de inimigo hardcoded fora dos dados do prompt 02.

### 7. Como reportar o resultado
Mapa arquétipo × EnemyAI (reuso/extensão/gap), arquivos, comandos e
resultados, checks novos, desvios.


---

## Prompt 07 — Fase base, ondas, checkpoints, câmera e save .usave

- **ID:** `07-fase_base_save` · **Marco:** 2 Fatia vertical (V-01 base, V-04) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 06 aceito · **Substitui:** Tarefa 8 Godot

### 1. Objetivo
Existir o esqueleto reutilizável de fase do Blood Song — entrada, câmera
com limites, ondas por dados, checkpoints, saída/objetivo, morte e retorno
— com progresso persistido no save do motor, provado numa fase de teste.

### 2. Contexto mínimo
- Motor: `Camera25D` (look-ahead, trauma shake), `WorldMap` (campanha de 3
  salas no exemplo), portais, checkpoints, save/load `.usave` com CRC32
  IEEE, `GameFlowState`, cenas `.uscene` e Tiled `.tmj` (dossiê).
  Confirmar no código o que é genérico e o que é da campanha de exemplo:
  a fatia tem **10 fases** e o jogo completo 151 — se `WorldMap`/save
  forem fixos em 3 salas, isso é gap a reportar com proposta de extensão
  genérica, não limite a aceitar em silêncio nem a contornar com save
  paralelo sem decisão.
- Regras de fase (design): encontro em ondas com limite de ativos
  simultâneos (início máx. 3, fim da fatia máx. 5; nunca mais de 2 de
  controle/suporte; Ogro conta 2 vagas); checkpoint antes de aprendizagem
  importante e sempre antes do chefão; morrer volta ao último checkpoint
  com vida cheia, aura em 50 e onda atual restaurada, repetindo no máximo
  ~90 s de conteúdo dominado; concluir fase grava progresso; poções
  repostas até o mínimo da fase no checkpoint.
- Save do Blood Song (conteúdo mínimo da fatia): fases concluídas/
  desbloqueadas do Estágio 1, Slots desbloqueados/equipados do Libras,
  dificuldade, configurações (volumes, remapeamento, acessibilidade
  básica). Formato/versionamento: o do `.usave` real se ele comportar;
  escrita segura contra corrupção (o CRC32 detecta; o comportamento com
  save corrompido/ausente é não travar e reportar).

### 3. Entradas
- Dados de fases (02), inimigos (06), Libras/combate (03/04), inventário
  (00: `game`/`WorldMap`/save, `gameplay`/`Camera25D`, `scene`).
- Entregável 03 §2 (princípios e estrutura padrão de fase) e §3 (fichas
  1–10) como referência do que a base precisa suportar.

### 4. O que produzir
1. Fase base na camada de jogo: carregamento de cena (`.uscene` e/ou
   `.tmj` conforme o caminho confirmado — a escolha e o porquê vão no
   relatório e valem para o prompt 08), ponto de entrada, limites de
   câmera com `Camera25D`, fundo/parallax placeholder do Estágio 1,
   checkpoints, saída/objetivo e eventos de fase
   (`level_started/completed`, `player_died`, `checkpoint_reached` ou os
   equivalentes reais).
2. Sistema de ondas por dados: cada arena declara ondas (inimigo,
   quantidade, ponto de spawn), limite de ativos e regra de pressão
   (incl. Ogro = 2 vagas, teto de controle/suporte, teto de corpo a corpo
   atacando ao mesmo tempo); ajustar quantidade não exige recompilar
   lógica.
3. Checkpoint/morte/retorno conforme o contexto mínimo, incluindo aura
   em 50 e poções até o mínimo da fase.
4. Save/load do progresso da fatia sobre o `.usave`/CRC32 real (ou
   extensão genérica justificada), com versão de formato e comportamento
   definido para save ausente/corrompido.
5. Fase de teste com duas ondas e checkpoint no meio, rodável em janela e
   headless roteirizado (entrar, lutar, morrer, voltar, concluir, fechar,
   reabrir, progresso presente).
6. Checks novos: ondas respeitam ordem/limites de ativos; checkpoint
   registra retorno e morte restaura vida/aura 50/onda; save grava e lê
   de volta idêntico; save corrompido (bit adulterado) é detectado pelo
   CRC e não trava; câmera respeita limites da fase.

### 5. O que não fazer
- Sem montar as fases 1–9 finais (08) nem a arena do Guardião (09); fase
  de teste é instrumento, não conteúdo.
- Não criar formato de save paralelo sem provar que o `.usave` não serve e
  sem decisão dos Muses sobre o relatório do gap.
- Não gravar progresso permanente no meio da fase além do checkpoint de
  sessão definido; não perder progresso já gravado ao desistir.

### 6. Critérios de aceite (verificáveis)
- [ ] Fase de teste jogável de ponta a ponta; ondas, checkpoint, morte/
      retorno e conclusão funcionam conforme as regras, em janela e
      headless determinístico.
- [ ] Fechar e reabrir mantém progresso e configurações; save corrompido
      não trava o jogo (evidência no relatório).
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Limites de ativos/pressão provados por check, não só por observação.

### 7. Como reportar o resultado
Escolha `.uscene` × `.tmj` e save (reuso/extensão/gap), arquivos,
comandos/resultados, checks novos, desvios.

---

## Prompt 08 — Fases 1–9 do Estágio 1 em cenas .uscene/.tmj

- **ID:** `08-fases_1_a_9` · **Marco:** 2 Fatia vertical (V-06) · **Dono:** level design + programação
- **Estado:** pronto · **Depende de:** 07 aceito · **Substitui:** Tarefa 9 Godot

### 1. Objetivo
As fases 1–9 da fatia vertical jogáveis do início ao fim, ensinando na
ordem canônica, com ondas/checkpoints/recompensas das fichas de design —
cenário placeholder legível, sem chefão.

### 2. Contexto mínimo
- Ordem de ensino canônica (regra global 6) e fichas fase a fase do
  entregável 03 §3: nome, objetivo, duração alvo 3–5 min (fase 9: 5 min),
  trechos, totais de inimigos, máx. ativos, checkpoints e recompensa.
  Resumo de conferência: 1 "O Primeiro Corte" (6 Lobos, máx. 3, primeiro
  Lobo com 24 HP de tutorial) · 2 "Asas sobre o Brejo" (5 Lobos, 4 Corvos,
  máx. 4, no máx. 1 Corvo ativo na arena final) · 3 "O Vulto entre as
  Árvores" (3 Lobos, 2 Corvos, 3 Vultos, máx. 4, Vultos nunca atacam
  juntos) · 4 "Lama e Veneno" (3 Lobos, 1 Corvo, 2 Vultos, 5 Sapos, máx.
  4, no máx. 2 poças) · 5 "Névoa que Respira" (6 Lobos, 1 Corvo, 2 Vultos,
  1 Sapo, 4 Espíritos, máx. 4, 1 Espírito por vez; Slot 1 desbloqueia) ·
  6 "O Druida Corrompido" (5 Lobos, 2 Corvos, 2 Vultos, 1 Espírito, 3
  Druidas, máx. 4; Slot 2) · 7 "O Peso da Lama" (2 Lobos, 2 Corvos, 3
  Vultos, 2 Sapos, 1 Espírito, 1 Druida, 2 Ogros, máx. 4; Slot 3) · 8 "A
  Canção Vermelha" (7 Lobos, 2 Corvos, 3 Vultos, 2 Sapos, 2 Espíritos, 1
  Druida, 1 Ogro, máx. 4; Ultimate, barra cheia só no tutorial inicial) ·
  9 "A Prova das Raízes" (5 Lobos, 3 Corvos, 3 Vultos, 3 Sapos, 1
  Espírito, 2 Druidas, 1 Ogro, máx. 4; nenhuma regra nova; antecâmara do
  Guardião com checkpoint/cura/preparação de slots).
- Formato de cena: o decidido no prompt 07 (`.uscene` nativo e/ou Tiled
  `.tmj` importado com `umbra_editor_cli --import-tiled`; edição/validação
  com `--interactive`/`--overlay` quando útil). Identificadores
  `fase_001`…`fase_009`, conteúdo em português sem acentos.
- Tutoriais contextuais por fase/golpe (placas/marcadores placeholder com
  chave de texto, sem texto final embutido em imagem); nenhum golpe é
  exigido antes da fase que o ensina; nenhuma fase comum exige Ultimate,
  farm ou conhecimento externo; plataformas críticas largas e com borda
  generosa (mín. 2,2 m no mundo, referência do design).

### 3. Entradas
- Fichas completas das fases 1–9 (entregável 03 §3) e `fases.csv` (02);
  fase base/ondas/save (07); inimigos (06); Libras/combate/HUD (03–05);
  inventário (00: `scene`, editor CLI, `Camera25D`).

### 4. O que produzir
1. Nove cenas de fase (`fase_001`…`fase_009`) no formato decidido, com
   geometria placeholder do tema floresta → pântano, trechos na ordem das
   fichas (entrada/leitura, plataforma, encontro principal em ondas,
   respiro/recompensa, fechamento/saída), checkpoints e recompensas das
   fichas, segredos opcionais onde a ficha prevê.
2. Ondas declaradas por dados batendo com os totais/máx. ativos do
   contexto mínimo; desbloqueio de Slot 1 na fase 5, Slot 2 na 6, Slot 3
   na 7 e Ultimate na 8 persistido no save (antes do desbloqueio, o slot
   não dispara nem aparece como disponível).
3. Tutoriais contextuais nomeados por fase/golpe, desligáveis para teste
   de QA, disparando só na fase certa.
4. Validação de cada cena com a ferramenta real do motor (editor CLI
   validador de `.uscene` e/ou importação `.tmj`), saída no relatório;
   percurso headless roteirizado ou assistido por debug atravessando cada
   fase (sem travar, sem queda infinita, sem checkpoint inválido).
5. Checks novos do que for regra: totais/máx. ativos por fase conferem
   com os dados; slot bloqueado não dispara antes da fase de desbloqueio;
   ordem de estreia de golpe/inimigo por fase é a canônica (nenhum inimigo
   aparece antes da sua fase de estreia).

### 5. O que não fazer
- Sem Guardião/fase 10 (09), sem arte final, sem diálogo final (texto é
  chave/placeholder; narrativa reconciliada é outra frente), sem mudar
  total de inimigos, ordem de ensino ou recompensa por conta própria.
- Não repetir a mesma onda disfarçada: combinação muda por fase conforme
  as fichas.
- Não declarar duração de 3–5 min como fato sem medir: reportar tempo de
  percurso de referência e deixar a duração real para o playtest.

### 6. Critérios de aceite (verificáveis)
- [ ] Fases 1–9 jogáveis do início ao fim em janela; percurso de cada uma
      evidenciado (headless/debug) sem bloqueio de progresso.
- [ ] Totais, máx. ativos, checkpoints, recompensas e desbloqueios
      conferem com fichas/`fases.csv` (tabela de conferência no relatório).
- [ ] Estreias na ordem canônica provadas por check; tutoriais só na fase
      certa.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados;
      cenas validadas pela ferramenta do motor sem erro.

### 7. Como reportar o resultado
Arquivos de cena/dados criados, tabela fase × ficha, validação das cenas,
tempos de percurso de referência, comandos/resultados, checks novos,
desvios.

---

## Prompt 09 — Guardião da Floresta (fase 10)

- **ID:** `09-guardiao_da_floresta` · **Marco:** 2 Fatia vertical (V-05) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 08 aceito · **Substitui:** Tarefa 10 Godot

### 1. Objetivo
A luta completa do Guardião da Floresta na fase 10 — três fases legíveis,
invocação limitada de Lobos só na fase B, janelas de dano claras e vitória
que grava o progresso e conclui a fatia vertical.

### 2. Contexto mínimo
- O motor já tem um chefe de exemplo (`Ashen Sovereign`, 2 fases, em
  `game`/`GameSystems` pelo dossiê): referência de mecanismo (fases por
  limiar, barra, eventos), **não** é o Guardião. Confirmar no código o que
  é reutilizável para um chefe de **3 fases** com invocação limitada; se a
  máquina de chefe for fixa em 2 fases, gap reportado com proposta de
  extensão genérica antes de implementar.
- Guardião canônico (dados do prompt 02; entregável 03 §3 fase 10 e §5.3):
  HP **650**; fase **A 100–65%** (pancada de galho 16, telegrafia 0,80 s,
  janela após pancada 1,4 s; erupção de raízes 12 + prisão 0,7 s, zonas
  marcadas 0,75 s; pisada com onda 14, telegrafia 0,70 s) · fase **B
  65–35%** (acrescenta investida de cipós 12/cipó, telegrafia 0,60 s;
  invoca **até 2 Lobos de Raízes por vez, máximo 4 na luta**, com pausa/
  janela de 1,8 s após invocar) · fase **C <35%** (sequências mais
  rápidas, raízes em padrão duplo, pisada seguida de cipós, **sem
  invocações novas**). Não é lançado (dano + leve recuo visual); sem dano
  de contato passivo alto — perigo vem de ataque telegrafado; sem fraqueza
  elemental a fogo na fatia (raízes quebráveis por golpes pesados/
  esmagamento, se a arena as tiver). Duração esperada da luta: 2–3,5 min
  para quem aprendeu (meta de playtest, não promessa).
- Arena fechada circular de raízes, checkpoint imediatamente antes com
  cura, poções repostas até o mínimo de 2 e preparação de slots; entrada
  curta; derrota do chefe → fragmento/recompensa placeholder, tela de
  resultados da fatia (tempo, mortes, maior combo, dano recebido — dados
  coletados, apresentação final é do prompt 11) e progresso gravado.
  Barra do chefão do HUD (05) ligada, com marcas em 65% e 35%.

### 3. Entradas
- Dados do Guardião e do Lobo (02), inimigos (06), fase base/save (07),
  fases 1–9 (08), HUD (05), inventário (00: chefe/`game`, `EnemyAI`,
  eventos).
- Entregável 03 fase 10 + §5.3 para conferência.

### 4. O que produzir
1. Chefe Guardião na camada de jogo sobre o mecanismo real confirmado:
   estados intro/fase A/B/C/derrotado, troca de fase por limiar dos dados
   (65/35%) com leitura para o jogador, padrões por fase conforme o
   contexto mínimo, telegrafias visuais (e sonoras placeholder, prompt
   10) nos tempos dos dados, janelas vulneráveis 1,4 s/1,8 s.
2. Invocação estritamente limitada: só na fase B, até 2 Lobos ativos, até
   4 no total da luta, nenhum na fase C; Lobos invocados são o
   `lobo_de_raizes` do prompt 06 (mesmos dados), e a pressão total da
   arena respeita o teto da fase (máx. 3 ativos contando o chefe,
   conforme `fases.csv`).
3. Cena da fase 10 (`fase_010`): corredor de entrada, checkpoint,
   preparação de slots, arena fechada, saída/recompensa; vitória emite
   evento, grava progresso no save e libera o retorno ao mapa/fluxo
   (prompt 11); morte volta ao checkpoint pré-arena com poções no mínimo.
4. Cena/recinto de teste do chefe com dano controlado por debug para
   atravessar limiares sem jogar a luta inteira.
5. Checks novos dirigidos, no mínimo: a 66% de HP nada invoca; ao cruzar
   65% entra na fase B e invoca Lobos respeitando ≤2 ativos; forçando
   invocações, o total para em 4; a 34% entra na fase C e nenhuma
   invocação nova ocorre; telegrafias e janelas batem com os ticks dos
   dados; Guardião não é lançado pelo lançador; vitória grava progresso
   e morte retorna ao checkpoint.

### 5. O que não fazer
- Nunca invocar Vulto, nunca invocar "acima de 50%", nunca usar limiar
  genérico 67/33% no Guardião, nunca fraqueza a fogo nesta fatia.
- Não reutilizar o `Ashen Sovereign` renomeado: mecanismo sim, identidade/
  padrões/números não.
- Sem conteúdo além da fase 10 (nada de fase 11+, Lúcifer, outros chefões).

### 6. Critérios de aceite (verificáveis)
- [ ] Luta jogável completa na fase 10: três fases legíveis, telegrafias,
      janelas, invocação limitada e vitória com progresso gravado; morte
      retorna ao checkpoint pré-arena.
- [ ] Checks dirigidos de limiar/invocação do item 4.5 verdes, com
      evidência dos percentuais e tetos.
- [ ] Barra do chefão com marcas 65/35% funcionando durante a luta.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados;
      `debug-asan` limpo se tocou IA/ECS.

### 7. Como reportar o resultado
Mapa mecanismo de chefe do motor × Guardião (reuso/extensão/gap),
arquivos, evidência dos checks de limiar/invocação, comandos/resultados,
desvios.


---

## Prompt 10 — Áudio da fatia vertical sobre o Audio2D

- **ID:** `10-audio` · **Marco:** 2 Fatia vertical · **Dono:** programação + áudio
- **Estado:** pronto · **Depende de:** 07 aceito (pode rodar após 08/09, na ordem da fila) · **Substitui:** parte de áudio dispersa nas Tarefas Godot

### 1. Objetivo
A fatia vertical soar de forma funcional e legível — BGM por contexto e
SFX de combate/telegrafia — sobre o sistema de áudio real do motor, com
volumes configuráveis e placeholders claramente marcados.

### 2. Contexto mínimo
- Motor (dossiê): `Audio2D` com fila SPSC lock-free de 64 vozes, WAV
  16/24/32-bit, 5 SFX procedurais, `BgmStreamer` com Ogg Vorbis
  (`UMBRA_HAS_OGG=1`) e BGM barroca gótica procedural, backends ALSA
  (Linux), WinMM (Windows) e `NullCapture`. Confirmar no código: como a
  camada de jogo dispara SFX/BGM, limites de vozes, formatos aceitos,
  comportamento sem dispositivo de áudio (headless/CI não pode travar).
- A BGM procedural e os SFX procedurais do motor são **placeholder de
  engenharia**, não a trilha/identidade sonora aprovada do Blood Song:
  podem ser usados como provisório identificado, nunca declarados como
  áudio final. Arquivos finais entram depois como `.wav` (SFX) e `.ogg`
  (BGM) de caminho/nome estáveis, sem mudar código.
- Legibilidade manda: telegrafia sonora acompanha a visual (mín. 0,45 s;
  pesados ≥ 0,75 s), feixe de cura do Druida, inflar do Sapo, rosno do
  Lobo, marca do Vulto e invocação do Guardião precisam de sinal sonoro
  distinguível; mixagem não pode mascarar telegrafia.

### 3. Entradas
- Inventário (00: `audio`), eventos de combate/inimigos/chefe (04/06/09),
  configurações/save (07).
- Entregável 05 (narrativa/áudio) apenas como intenção; nenhum arquivo de
  áudio final é pressuposto neste prompt.

### 4. O que produzir
1. Serviço de áudio da camada de jogo sobre o `Audio2D` real: tocar SFX
   por evento (golpes do Libras, acerto, esquiva, Slots, Ultimate, dano,
   morte, checkpoint, coleta), SFX de inimigos/chefe com telegrafia,
   BGM por contexto (menu, Estágio 1, Guardião) com transição sem corte
   seco audível, volumes separados música/SFX/UI persistidos nas
   configurações do save.
2. Kit placeholder identificado: SFX/BGM procedurais do motor ou `.wav`/
   `.ogg` provisórios gerados, em pastas de conteúdo em português sem
   acentos (`assets/audio/…` ou o caminho confirmado), com lista
   placeholder × final esperado no relatório.
3. Comportamento seguro sem áudio: headless, CI e máquina sem dispositivo
   rodam sem travar e sem erro fatal (backend nulo/`NullCapture` se for o
   caminho real).
4. Checks novos do que for lógica: disparo de SFX não estoura o limite de
   vozes sob rajada de eventos, troca de BGM por contexto, volume 0
   silencia o barramento certo, ausência de dispositivo não derruba o
   laço. (Qualidade sonora não é check: é playtest.)

### 5. O que não fazer
- Não declarar placeholder como trilha/SFX final, não embutir arquivo de
  áudio de terceiro sem licença registrada, não mudar telegrafia visual
  para caber no som.
- Não criar sistema de áudio paralelo ao do motor; gap de API é reportado
  com proposta mínima antes de estender.

### 6. Critérios de aceite (verificáveis)
- [ ] Jogando fases de teste/1/10, BGM troca por contexto e SFX de
      combate e telegrafias disparam nos eventos certos; volumes
      configuráveis persistem entre sessões.
- [ ] Headless/CI sem dispositivo de áudio roda sem travar (evidência).
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Lista placeholder × final entregue; nenhum áudio final prometido.

### 7. Como reportar o resultado
Mapa eventos × sons, arquivos, backend testado em cada plataforma
disponível, comandos/resultados, checks novos, gaps e desvios.

---

## Prompt 11 — Menus e fluxo completo da fatia vertical

- **ID:** `11-menus_fluxo` · **Marco:** 2 Fatia vertical (V-03) · **Dono:** programação + UI
- **Estado:** pronto · **Depende de:** 09 e 10 aceitos · **Substitui:** Tarefa 11 Godot

### 1. Objetivo
Sair do menu, jogar a fatia vertical inteira e voltar ao mapa com
progresso — menu principal, seleção de herói, mapa do Estágio 1,
preparação de slots, pausa, configurações, vitória/derrota e resultados —
navegável por teclado e gamepad.

### 2. Contexto mínimo
- Motor: `GameFlowState` e `WorldMap` existem no exemplo (dossiê);
  confirmar no código se servem ao fluxo do Blood Song ou se o fluxo vive
  na camada de jogo. Texto/fonte: o que o prompt 05 confirmou — nenhuma
  tela pode depender de texto embutido em imagem; strings por chave
  (localização nasce estruturada, conteúdo final é outra frente).
- Fluxo da fatia: menu principal (continuar, nova campanha,
  configurações, sair) → seleção de herói (Libras liberado; Príncipe,
  Morgana, Elfa e Anão Guerreiro bloqueados com silhueta — sem inventar
  condição de desbloqueio) → mapa do Estágio 1 (fases 1–10 com progresso e
  chefão marcado) → preparação dos Slots 1–4 (só slots desbloqueados;
  na fatia, o kit do Libras é fixo por fase conforme desbloqueio) → fase
  → pausa (continuar, configurações, desistir para o mapa sem perder
  progresso gravado) → vitória/derrota → resultados da fase 10 (tempo,
  mortes, maior combo, dano recebido) → mapa.
- Configurações mínimas: volumes (10), remapeamento de teclado/gamepad
  (01), acessibilidade básica (redução de flashes/tremor de câmera,
  legendas ligadas por padrão se houver texto de tutorial/diálogo
  placeholder). Tudo persistido no save do prompt 07.

### 3. Entradas
- Fases 1–10 e save (07–09), HUD (05), áudio (10), entrada (01),
  inventário (00: `game`/`GameFlowState`, texto/fonte).
- Entregável 04 (UI/UX) como intenção visual; placeholder legível basta.

### 4. O que produzir
1. Telas do fluxo acima na camada de jogo, com navegação completa por
   teclado e gamepad (foco visível, confirmar/cancelar consistentes),
   usando o mecanismo de fluxo confirmado e os eventos reais de fase/
   chefe.
2. Integração com save: continuar retoma progresso, nova campanha pede
   confirmação antes de apagar, mapa reflete fases concluídas/desbloqueadas
   e Slots desbloqueados, desistir não perde progresso gravado.
3. Pausa que congela a simulação de verdade (ticks param; combo/recargas
   não expiram durante a pausa) e configurações aplicadas e persistidas.
4. Percurso de teste roteirizado/headless do fluxo (menu → fase 1 →
   pausa → concluir/desistir → mapa → fase 10 → resultados) e checks
   novos de lógica: pausa congela ticks, herói bloqueado não é
   selecionável, slot bloqueado não é equipável, nova campanha sem
   confirmação não apaga save, configurações persistem.

### 5. O que não fazer
- Sem herói jogável além do Libras, sem mapa dos estágios 2–5 jogável,
  sem loja/economia/progressão nova, sem diálogo final.
- Sem navegação só por mouse: teclado e gamepad completos são requisito.
- Não declarar texto placeholder como localização final.

### 6. Critérios de aceite (verificáveis)
- [ ] Percurso completo menu → mapa → fase → pausa → vitória/derrota →
      mapa funciona em teclado e gamepad; progresso aparece no mapa e
      sobrevive a fechar/reabrir.
- [ ] Checks de pausa/bloqueios/save/configurações verdes.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Nenhuma tela exige mouse ou texto embutido em imagem.

### 7. Como reportar o resultado
Mapa de telas e transições, arquivos, percurso de teste com resultados,
checks novos, gaps (texto/fonte/fluxo) e desvios.

---

## Prompt 12 — Polimento, desempenho, builds Linux/Windows e fechamento da fatia

- **ID:** `12-polimento_builds` · **Marco:** 2 Fatia vertical (V-07, parte de builds) · **Dono:** programação + QA
- **Estado:** pronto · **Depende de:** 11 aceito · **Substitui:** Tarefa 12 Godot (sem Android/iOS)

### 1. Objetivo
A fatia vertical pronta para playtest: desempenho medido nas cenas mais
pesadas, builds reproduzíveis de Linux e Windows, telemetria local mínima
e relatório honesto do que está pronto, do que é placeholder e do que
ficou de fora (incl. mobile).

### 2. Contexto mínimo
- Presets reais: `debug`, `debug-asan`, `profile`, `release`; CI 5/5
  (GCC, Clang+libc++, ASan/UBSan com editor desligado, cppcheck, MSVC);
  `umbra_bench` com P50/P95/P99 e trace; profiler com exportação Chrome
  Trace (dossiê). Meta histórica de 60 fps e base 1920×1080 são **alvos a
  medir** na resolução/refresh reais do motor — relatório traz número
  medido por cena/máquina, não promessa.
- Cenas mais pesadas da fatia: fase 9 (exame) e arena do Guardião (fase
  10). Orçamento de partículas do design (referência do entregável 04:
  ambiente e por golpe) só vale se o `SparkParticles` real o suportar —
  medir e reportar, não forçar número de outro motor.
- Telemetria local de playtest (sem dados pessoais, sem conta): eventos
  mínimos do entregável 03 §6.6 (`level_started/completed`, `player_died`,
  `checkpoint_reached`, `attack_used`, `combo_ended`, `damage_taken`,
  `enemy_defeated`, `slot_used`, `ultimate_used`, `potion_used`,
  `boss_phase_changed`, `boss_defeated`) em arquivo local ou painel de
  debug de build de teste.

### 3. Entradas
- Fatia completa (01–11), inventário (00: presets, CI, profiler/bench),
  critérios de aceite da fatia (entregável 03 §7 e QA cruzado agentes-m/03
  §3, adaptados: sem item mobile/toque, que é gap aberto).
- Máquinas de teste disponíveis (declarar CPU/GPU/SO de cada medição).

### 4. O que produzir
1. Passada de desempenho: perfil das fases 9 e 10 (e de uma fase comum),
   gargalos encontrados e correções aplicadas na camada de jogo (pooling
   de projéteis/efeitos se o motor expuser o mecanismo; zero alocação no
   caminho quente onde o motor já garante), sem mudar regra/número.
2. Builds de teste reproduzíveis: Linux x86_64 e Windows x64 a partir dos
   presets, com README da camada de jogo atualizado (dependências,
   comandos, como rodar, como gerar cada build) e smoke de cada build
   gerada na plataforma disponível (a que não puder ser executada é
   declarada como não executada, com o CI como evidência parcial).
3. Telemetria local mínima ligada em build de teste e desligável, com
   exemplo de arquivo gerado numa sessão curta.
4. Relatório de fechamento da fatia: aceite item a item contra os
   critérios dos prompts 00–11, lista de placeholders (arte, áudio, texto)
   × final, gaps abertos (mobile/toque em primeiro lugar), riscos para
   escalar às 151 fases e o que **não** foi testado.
5. Suíte completa: `release` + ctest, `debug-asan` + ctest, e o que do CI
   for reproduzível localmente; total de checks final reportado.

### 5. O que não fazer
- Não gerar build Android/iOS nem declarar suporte mobile; não otimizar
  mudando balanceamento, telegrafia ou limite de ativos.
- Não esconder queda de desempenho: cena/máquina que não sustenta o alvo é
  reportada com medição e causa provável.
- Não produzir conteúdo dos estágios 2–5: o portão da fatia (playtest
  aceito) vem antes de escalar.

### 6. Critérios de aceite (verificáveis)
- [ ] Builds Linux/Windows geradas pelos comandos documentados; smoke
      executado onde houver plataforma, ausência declarada onde não houver.
- [ ] Medições de desempenho das fases 9/10 (e uma comum) com
      máquina/resolução declaradas; correções listadas ou ausência de
      gargalo evidenciada.
- [ ] `release` e `debug-asan` limpos; ctest verde nas duas, total final
      ≥ 7.625 com checks da fatia nomeados; nenhum check preexistente
      removido/afrouxado em toda a fila 00–12 (diff de testes resumido).
- [ ] Telemetria local gera os eventos mínimos numa sessão de teste, sem
      dados pessoais.
- [ ] Relatório de fechamento com placeholders, gaps (mobile incluso) e
      itens não testados — nada declarado pronto sem evidência.

### 7. Como reportar o resultado
Relatório de fechamento completo (item 4.4) + arquivos alterados,
comandos de build/teste/medição com resultados e desvios. Este relatório
é a entrada da validação dos Muses e do playtest; produção em escala só
depois do aceite dele.

---

## Validação do retorno (lado dos Muses, todos os prompts)

1. Conferir o relatório contra o aceite do prompt, item a item, com
   evidência (comando, check nomeado, medição) — "funciona" sem evidência
   é devolvido.
2. Busca de regressão de especificação no retorno: combo `1.2` em contexto
   de janela, invocação do Guardião com Vulto ou limiar 50%/67/33%, Slot
   1/2 com custo de aura, inimigo/golpe fora da ordem de ensino, número
   canônico hardcoded fora dos dados, acento/espaço em identificador,
   promessa de mobile/toque. Achou = reprovado até justificar.
3. Confirmar o piso do motor: build `release` limpo, ctest verde com total
   ≥ 7.625, nenhum check preexistente removido/afrouxado, `main` intacta e
   trabalho na branch `blood-song`.
4. Reprovado → prompt de correção no mesmo modelo, citando item e
   evidência; aceito → registrar estado/versão e liberar o próximo prompt
   da fila. Nada de conserto manual silencioso fora do fluxo.

## Pendências que este arquivo não decide

- **Mobile/toque:** o Umbra25D v1.1.0 é Linux/Windows. Se o Blood Song
  continua PC+mobile, falta uma frente de port (plataforma, entrada de
  toque, desempenho em aparelho real) com decisão do Alexsandro/
  Blvckbirdie; até lá, nenhum prompt promete mobile.
- **Local da camada de jogo e formato de dados:** decididos sobre o
  inventário do prompt 00/02, não neste arquivo.
- **Arte, áudio e texto finais:** placeholders com caminho estável; as
  frentes de arte/narrativa entregam o final sem mudar código.
- **História × premissa e nomes de fase:** reconciliação narrativa segue
  aberta (agentes-m/01 D10, agentes-m/03 D-04/D-09); os prompts usam os
  nomes/ordem do entregável 03 e texto por chave, para a decisão não
  quebrar código.
