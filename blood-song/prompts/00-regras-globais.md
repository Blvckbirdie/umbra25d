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

