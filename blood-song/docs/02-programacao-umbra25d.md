# Blood Song — Agente 02: Programação e Arquitetura Umbra25D

> **Fichas do autor (2026-12-23):** heróis Alaric von Kreiger, Roderick Arthurion, Morgana Salem, Calenor Silvanthir e Borin Stonefist; 9 lacaios por estágio (45 no total); Drácula na fase 150 e Lúcifer na 151, ambos com duas formas; 2 cenários por estágio. Nomes provisórios e a lista de 35 inimigos ficam supersedidos; os inimigos das fases 1–10 saem dos 9 lacaios do Estágio 1 das fichas, com remapeamento da ordem de ensino após a leitura integral do documento.

> **Decisão travada (2026-12-23):** o Blood Song roda no **Umbra25D Engine v1.1.0** (C++23 + Vulkan 1.3, ECS, Combat2D, EnemyAI, Camera25D, cenas .uscene, baker 3D→2.5D, hot-reload via C-ABI), supersedendo Godot 4/GDScript. Dados do motor são gerados dos CSV; a lacuna mobile entra no Marco 0 como spike Android. Fluxo oficial: Alexsandro dita, as Muses produzem conceitos/linguagem/prompts/dados e validam, o Google Antigravity constrói sobre o Umbra25D.

> **Nota de migração:** os trechos de código deste documento são referência de interface e comportamento. Na execução, o Antigravity os traduz para componentes e sistemas ECS em C++23 do Umbra25D (Combat2D, EnemyAI, Camera25D), com scripting hot-reload via C-ABI onde couber, cenas .uscene e dados do motor gerados dos CSV. Nenhum prompt deve pedir GDScript, .tscn ou .tres.

> **Versão reconciliada (2026-12-23):** valores canônicos aplicados — combo 1,6 s, Guardião 65/35% com invocação de Galhos-Vivos só na fase B, custos de aura dos Slots conforme o balanceamento, pastas estruturais em inglês e conteúdo em português sem acentos.

> Entregável do agente de Programação e Arquitetura Umbra25D, criado para auxiliar a M e os agentes das demais frentes. Este documento é a especificação técnica de referência para implementar o Blood Song no Google Antigravity sem perder fidelidade ao design.

## 1. Missão desta frente

Transformar o design do Blood Song em um projeto Umbra25D organizado, testável e expansível, começando pela **fatia vertical do Estágio 1 (fases 1–10)** e preparando a base para os 5 estágios, as 151 fases, os 5 heróis, os 45 lacaios e os 16 chefões.

### Decisões inegociáveis

| Tema | Decisão |
|---|---|
| Gênero e arte | Hack and slash 2D gótico; personagens e fases em desenho gótico feito à mão |
| Plataformas | PC e mobile |
| Motor | Umbra25D, C++23 (com scripting hot-reload via C-ABI onde couber) |
| Resolução base | 1920×1080, escala responsiva e áreas seguras no mobile |
| Desempenho | Meta de 60 fps no PC e no mobile |
| Controles | Teclado e gamepad no PC; botões de toque configuráveis no mobile; gamepad Bluetooth também no mobile |
| Heróis | 5, cada um com aura própria: Alaric (vermelha), Roderick (azul), Morgana (roxa), Calenor (verde) e Borin Stonefist (amarela) |
| Combate | Direcional: neutro N-N-N, cima lançador, frente investida, baixo esmagamento; janela de combo; Slots 1–4, com o Slot 4 como Ultimate que gasta a barra de aura |
| Conteúdo total | 151 fases, 16 chefões, 45 lacaios (9 por estágio) |
| Chefão final | Lúcifer, 16º chefão, fase 151: forma humana, transição aos 50% de vida e forma demônio |
| Primeira entrega | Fatia vertical: Estágio 1, fases 1–10, Alaric jogável, os 9 lacaios do estágio e o Guardião da Floresta na fase 10 |

### Princípios de arquitetura

1. **Dados separados do código.** Estatísticas de heróis, inimigos, chefões, golpes e fases vivem em `Resource` (`dados do motor`), nunca hardcoded em scripts de cena. Balancear não deve exigir recompilar lógica.
2. **Componentes reutilizáveis.** Vida, dano, aura, hitbox/hurtbox e movimento são componentes compostos nas cenas, não herança profunda. Um inimigo novo é uma cena nova com os mesmos componentes e um recurso de dados novo.
3. **Sinais para cima, chamadas para baixo.** Filhos emitem sinais; pais e gerenciadores escutam. Nenhum script procura nós de outras cenas com caminhos frágeis.
4. **Entrada abstrata.** O jogador nunca lê teclado, gamepad ou toque diretamente: lê ações semânticas de um único serviço de entrada.
5. **Uma cena, uma responsabilidade.** Se um script passa de ~300 linhas, ele provavelmente está fazendo duas coisas.
6. **Tudo testável em cena isolada.** Cada sistema tem uma cena de teste (`tests/`) que roda sem o jogo inteiro.

---

## 2. Estrutura de pastas do repositório

```text
blood-song/
├── configuração do projeto Umbra25D
├── README.md                  # como abrir, rodar e exportar; decisões do projeto
├── configuração de builds CMake/Ninja         # Windows, Android, iOS
├── .gitignore                 # build/, builds, *.tmp
│
├── assets/                    # arte e áudio finais (feitos à mão), sem código
│   ├── heroes/
│   │   ├── libras/             # sprites, animações, retrato, ícone de aura
│   │   ├── principe/
│   │   ├── morgana/
│   │   ├── elfa/
│   │   └── anao_guerreiro/
│   ├── enemies/
│   │   ├── estagio1/          # 9 lacaios da Floresta e Pântano
│   │   ├── estagio2/
│   │   ├── estagio3/
│   │   ├── estagio4/
│   │   └── estagio5/
│   ├── bosses/                # 16 chefões; lucifer_humano/ e lucifer_demonio/
│   ├── stages/
│   │   ├── estagio1/          # fundo parallax, tiles, props, primeiro plano
│   │   ├── estagio2/
│   │   ├── estagio3/
│   │   ├── estagio4/
│   │   └── estagio5/
│   ├── ui/                    # HUD, menus, botões de toque, fontes
│   ├── vfx/                   # auras, impactos, projéteis, partículas
│   └── audio/
│       ├── music/
│       ├── sfx/
│       └── ui/
│
├── data/                      # recursos dados do motor: números e definições (balanceamento)
│   ├── heroes/                # librasdados do motor, principedados do motor, ...
│   ├── enemies/               # galho_vivodados do motor, ...
│   ├── bosses/                # guardiao_da_florestadados do motor, ..., luciferdados do motor
│   ├── attacks/               # golpes direcionais e Slots 1–4 por herói
│   ├── stages/                # estagio1dados do motor ... estagio5dados do motor, fase_finaldados do motor
│   └── levels/                # fase_001dados do motor ... fase_151dados do motor (ondas, recompensas)
│
├── scenes/
│   ├── main.uscene              # cena raiz: troca telas e fases
│   ├── serviço do motor/              # (scripts em src/serviço do motor; cenas só se precisarem)
│   ├── player/
│   │   ├── player.uscene        # corpo jogável genérico, recebe dados do herói
│   │   └── heroes/            # variações visuais por herói, se necessário
│   ├── enemies/
│   │   ├── enemy_base.uscene
│   │   └── estagio1/          # galho_vivo.uscene, sapo_gigante_venenoso.uscene, ...
│   ├── bosses/
│   │   ├── boss_base.uscene
│   │   └── guardiao_da_floresta.uscene
│   ├── levels/
│   │   ├── level_base.uscene    # câmera, limites, spawns, checkpoints, saída
│   │   └── estagio1/          # fase_001.uscene ... fase_010.uscene
│   ├── ui/
│   │   ├── hud.uscene
│   │   ├── touch_controls.uscene
│   │   ├── main_menu.uscene
│   │   ├── hero_select.uscene
│   │   ├── stage_map.uscene
│   │   ├── slot_preparation.uscene
│   │   ├── pause_menu.uscene
│   │   └── settings_menu.uscene
│   └── vfx/                   # cenas de efeito reutilizáveis
│
├── src/
│   ├── serviço do motor/              # singletons registrados no configuração do projeto Umbra25D
│   │   ├── game_state.gd      # progresso, herói atual, fase atual
│   │   ├── input_service.gd   # entrada unificada PC/mobile
│   │   ├── save_service.gd    # salvar/carregar, checkpoints
│   │   ├── audio_service.gd   # música e efeitos, volumes
│   │   ├── scene_router.gd    # troca de telas e fases com transição
│   │   └── event_bus.gd       # sinais globais (combo, chefe derrotado, etc.)
│   ├── core/                  # componentes genéricos
│   │   ├── health.gd
│   │   ├── aura.gd
│   │   ├── hitbox.gd
│   │   ├── hurtbox.gd
│   │   ├── damage.gd          # estrutura de um golpe recebido
│   │   └── state_machine.gd   # máquina de estados genérica reutilizável
│   ├── player/
│   │   ├── player.gd
│   │   ├── player_states/     # idle, run, jump, attack, dodge, hurt, dead...
│   │   └── combo_tracker.gd
│   ├── enemies/
│   │   ├── enemy.gd
│   │   ├── enemy_states/      # patrol, chase, attack, stunned, dead...
│   │   └── ai/                # comportamentos por arquétipo
│   ├── bosses/
│   │   ├── boss.gd
│   │   └── boss_states/
│   ├── levels/
│   │   ├── level.gd
│   │   ├── wave_spawner.gd
│   │   ├── checkpoint.gd
│   │   └── level_exit.gd
│   ├── ui/
│   │   ├── hud.gd
│   │   ├── touch_controls.gd
│   │   └── menus/
│   └── data/                  # classes dos recursos (class_name + @export)
│       ├── hero_data.gd
│       ├── enemy_data.gd
│       ├── boss_data.gd
│       ├── attack_data.gd
│       ├── stage_data.gd
│       └── level_data.gd
│
├── tests/                     # cenas de teste isoladas por sistema
│   ├── test_player.uscene
│   ├── test_combat.uscene
│   ├── test_enemy_ai.uscene
│   └── test_boss.uscene
│
└── tools/                     # ferramentas próprias da equipe (se criadas)
    └── README.md              # o que cada ferramenta faz e como usar
```

**Regras da estrutura**

- `assets/` não contém código; `src/` não contém arte; `data/` não contém lógica.
- Nome de arquivo em `snake_case`, sem acentos. Nome de cena igual ao do script principal dela.
- Nada de caminho absoluto no código: referências entre cenas por `@export var cena: PackedScene` ou por recurso de dados.

---

## 3. Cenas e scripts: responsabilidade de cada um

### 3.1 Serviços do motor (singletons)

| Script | Responsabilidade | Não faz |
|---|---|---|
| `game_state.gd` | Progresso da campanha, herói selecionado, slots equipados, fase atual, dificuldade | Não desenha UI, não salva em disco |
| `input_service.gd` | Traduz teclado, gamepad e toque em ações semânticas; detecta o dispositivo ativo; remapeamento | Não move o jogador |
| `save_service.gd` | Escreve/lê o arquivo de save, checkpoints, configurações; versiona o formato | Não decide regras de progresso |
| `audio_service.gd` | Toca música por estágio/chefão e efeitos; controla volumes | Não contém os arquivos de áudio |
| `scene_router.gd` | Troca telas e fases com transição (fade), carrega a fase pedida | Não conhece regras de combate |
| `event_bus.gd` | Sinais globais: `combo_changed`, `boss_defeated`, `level_completed`, `player_died` | Não guarda estado |

### 3.2 Núcleo de combate (`src/core/`)

| Script | Responsabilidade |
|---|---|
| `health.gd` | Vida atual/máxima, receber dano e cura, invencibilidade temporária, sinal `died` |
| `aura.gd` | Barra de aura: ganho por acerto, gasto nos Slots, sinal de mudança |
| `hitbox.gd` | Área que causa dano durante a janela ativa de um golpe; carrega o `AttackData` |
| `hurtbox.gd` | Área que recebe dano; encaminha para `health.gd` com a origem do golpe |
| `damage.gd` | Estrutura imutável de um golpe: valor, direção, empurrão, atordoamento, elemento/aura |
| `state_machine.gd` | Máquina de estados genérica: registra estados, troca com `enter/exit`, delega `physics_process` |

### 3.3 Jogador, inimigos e chefões

| Cena / script | Responsabilidade |
|---|---|
| `player.uscene` + `player.gd` | Corpo jogável único para os 5 heróis; recebe um `HeroData` e troca sprite, estatísticas e golpes. Contém `Health`, `Aura`, `Hurtbox`, hitboxes de ataque e a máquina de estados |
| `combo_tracker.gd` | Janela de combo: conta acertos encadeados, expira sem acerto, alimenta a aura e o HUD |
| `enemy_base.uscene` + `enemy.gd` | Base de todo inimigo comum: movimento, percepção do jogador, `Health`, `Hurtbox`, máquina de estados; comportamento vem do arquétipo |
| `ai/` (um script por arquétipo) | Corpo a corpo, à distância, rápido/voador, tanque, controlador, explosivo e suporte/invocador — os 7 papéis presentes em cada estágio |
| `boss_base.uscene` + `boss.gd` | Base de chefão: barra de vida própria, fases de vida (limiares %), padrões de ataque por fase, invocação de lacaios, janela de vulnerabilidade |
| `guardiao_da_floresta.uscene` | Primeiro chefão implementado (fase 10): pancada de galho, erupção de raízes, pisada com onda de choque, investida de cipós; limiares 65/35%; na fase B (65–35%) invoca até 2 Galhos-Vivos por vez, limite total de 4 |

### 3.4 Fases

| Cena / script | Responsabilidade |
|---|---|
| `level_base.uscene` + `level.gd` | Esqueleto de toda fase: câmera com limites, ponto de entrada, checkpoints, saída, fundo parallax do estágio |
| `wave_spawner.gd` | Lê o `LevelData` e instancia ondas de inimigos nos pontos marcados, na ordem e quantidade definidas |
| `checkpoint.gd` | Ao tocar, registra o ponto de retorno e pede ao `save_service` para gravar |
| `level_exit.gd` | Encerra a fase quando o objetivo é cumprido; emite `level_completed` |

### 3.5 Interface

| Cena / script | Responsabilidade |
|---|---|
| `hud.uscene` | Vida, barra de aura, contador de combo, Slots 1–4 com recarga, barra do chefão quando houver |
| `touch_controls.uscene` | Botões virtuais do mobile (mover, pular, atacar, esquiva, Slots 1–4); posição e tamanho configuráveis; só aparece com toque ativo |
| `main_menu.uscene` | Continuar, nova campanha, configurações, sair |
| `hero_select.uscene` | Escolha entre os heróis desbloqueados, com aura, atributos e combo característico |
| `stage_map.uscene` | Mapa dos 5 estágios e das fases, com progresso e chefões marcados |
| `slot_preparation.uscene` | Preparação dos 4 slots de especiais antes da fase |
| `pause_menu.uscene` / `settings_menu.uscene` | Pausa, volumes, remapeamento, tamanho dos botões de toque, acessibilidade |

### 3.6 Classes de dados (`src/data/`)

Cada classe é um `Resource` com `class_name` e campos `@export`; os valores concretos ficam em `data/**/*dados do motor`, editáveis no inspetor e versionáveis no Git.

- `HeroData`: nome, cor da aura, vida, velocidade, dano base, cena visual, golpes direcionais, Slots 1–4, combo característico (texto).
- `EnemyData`: nome, estágio, arquétipo, vida, dano, velocidade, alcance de percepção, recompensa, cena.
- `BossData`: nome, fase, vida, limiares de fase de vida, padrões por fase, fraqueza, cena.
- `AttackData`: nome, dano, janela ativa, empurrão, atordoamento, custo de aura, recarga, efeito visual/sonoro.
- `StageData`: nome, intervalo de fases, cenários das duas metades, música, paleta.
- `LevelData`: número da fase, estágio, ondas (inimigo, quantidade, ponto de spawn), checkpoints, objetivo, recompensa.


---

## 4. Máquinas de estados

Uma única `state_machine.gd` genérica serve jogador, inimigos e chefões. Cada estado é um nó filho com `enter()`, `exit()` e `physics_update(delta)`, e pede trocas por sinal — nunca troca o estado de outro diretamente.

### 4.1 Jogador

```text
            ┌────────┐  mover   ┌────────┐
            │  Idle  │ ───────► │  Run   │
            └───┬────┘ ◄─────── └───┬────┘
                │ pular             │ pular
                ▼                   ▼
            ┌────────┐  cair    ┌────────┐
            │  Jump  │ ───────► │  Fall  │
            └───┬────┘          └───┬────┘
                │ atacar (aéreo)    │ tocar o chão
                ▼                   ▼
   ┌─────────────────────────────────────────┐
   │ Attack (neutro/cima/frente/baixo,       │◄── atacar de Idle/Run
   │ Slots 1–4, Ultimate)                    │
   └─────────────────────────────────────────┘
   Dodge  ◄── esquiva de Idle/Run/Jump/Fall (invencível, recarga curta)
   Hurt   ◄── receber dano (interrompe quase tudo, exceto Ultimate)
   Dead   ◄── vida chega a zero → checkpoint / tela de derrota
```

| Estado | Entra quando | Sai quando | Observações |
|---|---|---|---|
| `Idle` | Sem entrada de movimento, no chão | Mover, pular, atacar, esquivar | Respiração do sprite; vira para a direção do último movimento |
| `Run` | Direção horizontal pressionada | Soltar, pular, atacar, esquivar | Velocidade vem do `HeroData` |
| `Jump` / `Fall` | Pulo / velocidade vertical positiva | Tocar o chão | Controle aéreo parcial; ataque aéreo permitido |
| `Attack` | Botão de ataque ou Slot, com direção lida no instante do golpe | Fim da animação ou janela de cancelamento | Direção define o golpe: neutro = próximo corte do N-N-N; cima = lançador; frente = investida; baixo = esmagamento. Custos canônicos do Alaric (fonte: balanceamento/CSV): Slot 1 recarga 6 s sem custo de aura; Slot 2 recarga 8 s sem custo de aura; Slot 3 recarga 10 s e 15 de aura; Slot 4 Ultimate exige barra cheia (100 de aura) |
| `Dodge` | Botão de esquiva | Fim do deslocamento | Invencibilidade durante o estado; recarga curta para não virar fuga infinita |
| `Hurt` | Dano recebido | Fim da reação | Empurrão e breve invencibilidade; não interrompe o Ultimate |
| `Dead` | Vida = 0 | — | Emite `player_died`; a fase decide checkpoint ou derrota |

**Regras do combo:** cada acerto confirmado renova a janela do `combo_tracker` de 1,6 s (valor canônico do balanceamento; receber dano reduz a janela restante pela metade, sem zerar o contador) e concede aura. Sem acerto dentro da janela, o contador zera. O terceiro corte do N-N-N tem empurrão maior e fecha a sequência neutra; lançar (cima) permite continuar no ar com o Slot 1.

### 4.2 Inimigos comuns

```text
Patrol ──jogador no alcance──► Chase ──no alcance do ataque──► Attack
  ▲                              │                                │
  └──── jogador longe demais ────┘                                ▼
Stunned ◄── golpe pesado/atordoamento                        Recover ──► Chase
Dead    ◄── vida chega a zero (solta recompensa, some com efeito)
```

| Estado | Comportamento |
|---|---|
| `Patrol` | Anda entre pontos ou fica de guarda; percepção por distância e linha de visão |
| `Chase` | Aproxima-se (ou mantém distância, no arquétipo à distância; voa, no voador) |
| `Attack` | Executa o golpe do arquétipo com telegrafia visual antes do dano |
| `Recover` | Janela vulnerável após atacar — é a recompensa do jogador que esquiva |
| `Stunned` | Atordoado por esmagamento, Ultimate ou fraqueza explorada |
| `Dead` | Animação de morte no tema do estágio, recompensa, remoção da cena |

Os 7 arquétipos de cada estágio reutilizam estes estados e mudam parâmetros e o golpe: corpo a corpo, à distância, rápido/voador, tanque, controlador (reduz visão/velocidade), explosivo (detona perto do jogador ou ao morrer) e suporte/invocador (cura, fortalece ou chama aliados — alvo prioritário).

### 4.3 Chefões

```text
Intro ──► Phase1 ──► Phase2 ──► Phase3 ──► Defeated  (limiares vêm do BossData: padrão genérico 67/33%; Guardião da Floresta 65/35%; Lúcifer 50%)
              │  padrões A          │ padrões B          │ padrões C, mais rápido
              └──── invocação de lacaios e janelas de vulnerabilidade ────┘
```

- Limiares e padrões por fase vêm do `BossData`; a troca de fase tem animação própria e breve invencibilidade para leitura do jogador.
- Todo golpe de chefão é telegrafado (marca no chão, gesto ou som) antes de causar dano.
- Chefões humanos (fase 30 de cada estágio) têm três fases; Lúcifer tem duas formas completas com transição cinematográfica aos 50%: a forma demônio é um segundo conjunto de padrões, não só um aumento de números.
- Derrotar o chefão emite `boss_defeated`, destrava o próximo trecho do mapa e grava o progresso.

---

## 5. Sistema de entrada unificado (PC e mobile)

O jogo inteiro lê **ações semânticas**, nunca teclas. O `input_service.gd` é a única peça que conhece teclado, gamepad e toque.

| Ação semântica | Teclado (padrão) | Gamepad (padrão) | Toque |
|---|---|---|---|
| `move_left` / `move_right` | ←/→ ou A/D | Analógico esquerdo / direcional | Botões ◀ ▶ ou joystick virtual |
| `aim_up` / `aim_down` | ↑/↓ ou W/S | Analógico esquerdo (eixo Y) | Botões ▲ ▼ junto ao ataque |
| `jump` | Espaço | Botão inferior (A/Cruz) | Botão de pulo |
| `attack` | X ou J | Botão esquerdo (X/Quadrado) | Botão de ataque |
| `dodge` | Shift ou K | Botão direito (B/Círculo) ou gatilho | Botão de esquiva |
| `slot_1` … `slot_4` | 1, 2, 3, 4 | Gatilhos e botões superiores | Quatro botões de slot |
| `pause` | Esc / P | Start/Menu | Botão de pausa no HUD |
| `confirm` / `cancel` | Enter / Esc | Botão inferior / direito | Toque nos botões da tela |

**Regras**

- Ações registradas no Input Map do `configuração do projeto Umbra25D`; remapeamento salvo nas configurações.
- O serviço expõe `get_move_axis()`, `is_pressed(action)`, `just_pressed(action)` e o sinal `device_changed(device)`; o HUD mostra ícones do dispositivo ativo e os botões de toque só aparecem quando o último dispositivo foi toque.
- A direção do golpe é lida **no instante** em que `attack` é pressionado, combinando `aim_up/aim_down` e o sentido do movimento: é isso que distingue neutro, cima, frente e baixo em todos os dispositivos.
- Botões de toque: tamanho e posição configuráveis, área mínima de toque confortável, respeitando as áreas seguras da tela; nenhum botão essencial fica sob o dedo que move o personagem.
- Entrada durante transições e cutscenes é ignorada por uma trava única no serviço, não por verificações espalhadas.

---

## 6. HUD, menus, save e checkpoints

### 6.1 HUD (`hud.uscene`)

- Canto superior esquerdo: retrato do herói, barra de vida e barra de aura (na cor do herói).
- Slots 1–4 em fila, com ícone, custo e véu de recarga; Slot 4 pulsa quando a aura está cheia.
- Contador de combo aparece ao lado do personagem a partir de 2 acertos e some ao expirar a janela.
- Barra do chefão na parte inferior, só durante lutas de chefão, com nome e marca dos limiares de fase.
- Botão de pausa acessível ao toque; no PC, apenas indicador da tecla.
- O HUD só escuta sinais (`health_changed`, `aura_changed`, `combo_changed`); nunca lê o jogador a cada quadro.

### 6.2 Fluxo de telas

```text
main_menu ──► hero_select ──► stage_map ──► slot_preparation ──► fase
    ▲              │               ▲                │               │
    └──────────────┴───────────────┴──── pause ─────┴─── vitória/derrota
settings acessível do menu principal e da pausa
```

### 6.3 Save e checkpoints

- Um arquivo de save por perfil em `user://save_1.json`, com campo `version` para migração futura.
- Conteúdo: progresso por estágio/fase, heróis desbloqueados, slots equipados por herói, dificuldade, configurações (volumes, remapeamento, botões de toque, acessibilidade).
- Checkpoint dentro da fase guarda apenas o ponto de retorno da sessão; progresso permanente só grava ao concluir a fase ou derrotar um chefão.
- Morrer devolve o jogador ao último checkpoint com vida cheia e os inimigos da onda atual restaurados; desistir volta ao mapa sem perder o progresso já gravado.
- Escrita atômica: gravar em arquivo temporário e renomear, para não corromper o save se o jogo fechar no meio.

---

## 7. Convenções de código e nomenclatura

- **Arquivos e pastas:** `snake_case`, sem acentos (`galho_vivo.uscene`, `combo_tracker.gd`).
- **Classes:** `PascalCase` com `class_name` apenas para tipos reutilizáveis e dados (`HeroData`, `Health`).
- **Variáveis e funções:** `snake_case`; constantes em `SCREAMING_SNAKE_CASE`; sinais no passado (`died`, `combo_changed`).
- **Nós na cena:** `PascalCase` descritivo (`Hurtbox`, `AttackHitbox`, `SpawnPoints`).
- **Tipagem estática sempre** que o tipo for conhecido: `var speed: float`, `func take_damage(damage: Damage) -> void`.
- **Sem números mágicos:** dano, tempos, alcances e custos vêm dos recursos em `data/` ou de constantes nomeadas no topo do script.
- **Comentários em pt-BR**, curtos e só onde o porquê não é óbvio; nomes de código em inglês técnico consagrado (`health`, `state_machine`) com os termos do jogo em português nos dados (`nome`, `estagio` podem ficar em inglês se a equipe preferir — o importante é um padrão só, registrado aqui: **código em inglês, conteúdo em pt-BR**).
- **Git:** commits pequenos por tarefa, mensagem no imperativo em pt-BR (`adiciona máquina de estados do jogador`); cenas e recursos são texto e entram no diff normalmente; builds e `build/` fora do repositório.
- **Desempenho:** nada de `get_node` em laço por quadro (cache em `_ready`), pooling para projéteis e efeitos frequentes, texturas com mipmaps e atlas por estágio para o mobile.


---

## 8. Esqueleto das interfaces principais (C++23 (com scripting hot-reload via C-ABI onde couber))

Assinaturas e sinais de referência. A implementação completa é trabalho das tarefas da seção 9; aqui fica o contrato entre as frentes para ninguém bloquear ninguém.

### 8.1 Dados

```text
# src/data/hero_data.gd
class_name HeroData
extends Resource

@export var display_name: String
@export var aura_color: Color
@export var max_health: float
@export var move_speed: float
@export var base_damage: float
@export var visual_scene: PackedScene
@export var neutral_attacks: Array[AttackData]   # os 3 cortes do N-N-N
@export var up_attack: AttackData                # lançador
@export var forward_attack: AttackData           # investida
@export var down_attack: AttackData              # esmagamento
@export var slots: Array[AttackData]             # Slots 1–4 (4 = Ultimate)
```

```text
# src/data/attack_data.gd
class_name AttackData
extends Resource

@export var display_name: String
@export var damage: float
@export var active_start: float      # início da janela ativa, em segundos
@export var active_duration: float
@export var knockback: Vector2
@export var stun_time: float
@export var aura_cost: float         # 0 nos golpes básicos
@export var cooldown: float
@export var vfx_scene: PackedScene
@export var sfx: AudioStream
```

```text
# src/data/enemy_data.gd / boss_data.gd / level_data.gd (resumo)
class_name EnemyData
extends Resource
@export var display_name: String
@export var stage: int
@export var archetype: StringName    # melee, ranged, fast, tank, controller, explosive, support
@export var max_health: float
@export var damage: float
@export var move_speed: float
@export var perception_range: float
@export var scene: PackedScene

class_name BossData
extends Resource
@export var display_name: String
@export var level_number: int
@export var max_health: float
@export var phase_thresholds: Array[float]  # ex.: [0.67, 0.33]; Lúcifer: [0.5]
@export var weakness: StringName
@export var scene: PackedScene

class_name LevelData
extends Resource
@export var level_number: int
@export var stage: int
@export var waves: Array[WaveData]          # inimigo, quantidade, ponto de spawn
@export var reward: String
```

### 8.2 Componentes de combate

```text
# src/core/damage.gd
class_name Damage
extends RefCounted

var amount: float
var knockback: Vector2
var stun_time: float
var source: Node          # quem causou
var aura_element: StringName
```

```text
# src/core/health.gd
class_name Health
extends Node

signal health_changed(current: float, maximum: float)
signal damaged(damage: Damage)
signal died

@export var max_health: float = 100.0
var current_health: float
var invulnerable: bool = false

func setup(maximum: float) -> void: pass
func take_damage(damage: Damage) -> void: pass
func heal(amount: float) -> void: pass
func is_alive() -> bool: return current_health > 0.0
```

```text
# src/core/aura.gd
class_name Aura
extends Node

signal aura_changed(current: float, maximum: float)
signal aura_full

@export var max_aura: float = 100.0
var current_aura: float = 0.0

func gain(amount: float) -> void: pass
func can_spend(amount: float) -> bool: return current_aura >= amount
func spend(amount: float) -> bool: pass  # false se não houver aura suficiente
```

```text
# src/core/hitbox.gd e hurtbox.gd
class_name Hitbox
extends Area2D
signal hit_confirmed(target: Hurtbox, damage: Damage)
var attack: AttackData
func activate(attack_data: AttackData, facing: int) -> void: pass
func deactivate() -> void: pass

class_name Hurtbox
extends Area2D
signal damage_received(damage: Damage)
@export var health: Health
func receive(damage: Damage) -> void: pass
```

### 8.3 Máquina de estados genérica

```text
# src/core/state_machine.gd
class_name StateMachine
extends Node

signal state_changed(previous: StringName, current: StringName)

var current_state: Node

func change_state(state_name: StringName) -> void: pass
func _physics_process(delta: float) -> void:
    if current_state and current_state.has_method("physics_update"):
        current_state.physics_update(delta)

# Contrato de cada estado (nó filho da máquina):
#   func enter() -> void
#   func exit() -> void
#   func physics_update(delta: float) -> void
#   signal transition_requested(state_name: StringName)
```

### 8.4 Jogador e combo

```text
# src/player/player.gd
class_name Player
extends CharacterBody2D

signal attack_performed(attack: AttackData)
signal slot_used(index: int, attack: AttackData)
signal died

@export var hero_data: HeroData
var facing: int = 1  # 1 direita, -1 esquerda

func setup(data: HeroData) -> void: pass
func perform_directional_attack() -> void: pass  # lê a direção e escolhe o golpe
func perform_slot(index: int) -> void: pass      # valida aura e recarga
func take_damage(damage: Damage) -> void: pass
```

```text
# src/player/combo_tracker.gd
class_name ComboTracker
extends Node

signal combo_changed(hits: int)
signal combo_ended(final_hits: int)

@export var combo_window: float = 1.6
var hits: int = 0

func register_hit() -> void: pass   # renova a janela e concede aura
func reset_combo() -> void: pass
```

### 8.5 Inimigos e chefões

```text
# src/enemies/enemy.gd
class_name Enemy
extends CharacterBody2D

signal defeated(enemy: Enemy)

@export var enemy_data: EnemyData
var target: Node2D  # normalmente o jogador

func setup(data: EnemyData, player: Node2D) -> void: pass
func take_damage(damage: Damage) -> void: pass

# src/bosses/boss.gd
class_name Boss
extends CharacterBody2D

signal phase_changed(phase_index: int)
signal defeated(boss: Boss)

@export var boss_data: BossData
var current_phase: int = 0

func setup(data: BossData, player: Node2D) -> void: pass
func take_damage(damage: Damage) -> void: pass  # verifica limiares e troca de fase
```

### 8.6 Serviços (serviços do motor)

```text
# src/serviço do motor/input_service.gd
extends Node
signal device_changed(device: StringName)  # "keyboard", "gamepad", "touch"
func get_move_axis() -> float: return 0.0
func get_aim_direction() -> Vector2: return Vector2.ZERO
func is_pressed(action: StringName) -> bool: return false
func just_pressed(action: StringName) -> bool: return false
func set_input_locked(locked: bool) -> void: pass

# src/serviço do motor/save_service.gd
extends Node
signal save_completed
signal load_completed
func save_game() -> void: pass
func load_game() -> bool: return false
func save_settings() -> void: pass
func register_checkpoint(level_number: int, position: Vector2) -> void: pass

# src/serviço do motor/scene_router.gd
extends Node
func go_to_main_menu() -> void: pass
func go_to_stage_map() -> void: pass
func start_level(level_number: int) -> void: pass

# src/serviço do motor/event_bus.gd
extends Node
signal combo_changed(hits: int)
signal boss_defeated(boss_name: String)
signal level_completed(level_number: int)
signal player_died
```

### 8.7 Fase e HUD

```text
# src/levels/level.gd
class_name Level
extends Node2D

signal objective_completed

@export var level_data: LevelData
func setup(data: LevelData, hero: HeroData) -> void: pass
func respawn_player_at_checkpoint() -> void: pass

# src/ui/hud.gd — apenas escuta sinais e atualiza a tela
extends CanvasLayer
func bind_player(player: Player) -> void: pass
func show_boss_bar(boss: Boss) -> void: pass
func hide_boss_bar() -> void: pass
```

---

## 9. Sequência de implementação da fatia vertical

Tarefas pequenas, em ordem de dependência. Cada uma traz um **prompt pronto para colar no Google Antigravity** e o **critério de aceite** que a frente de QA usa para aprovar. Trabalhar uma tarefa por vez, commitar ao fim de cada uma e rodar a cena de teste indicada antes de seguir.

### Tarefa 1 — Projeto e estrutura base

**Prompt para o Antigravity:**

```text
Crie um projeto Umbra25D em C++23 (com scripting hot-reload via C-ABI onde couber) chamado Blood Song, hack and slash 2D gótico para PC e mobile. Configure resolução base 1920x1080 com escala responsiva, meta de 60 fps e a estrutura de pastas: assets/, data/, scenes/, src/ (serviço do motor, core, player, enemies, bosses, levels, ui, data), tests/ e tools/. Registre os serviços do motor GameState, InputService, SaveService, AudioService, SceneRouter e EventBus como scripts vazios com as assinaturas combinadas. Crie um README com como abrir, rodar e exportar para Windows, Android e iOS. Não implemente gameplay ainda.
```

**Critério de aceite:** projeto abre sem erros; pastas e serviços do motor existem; uma cena vazia roda a 60 fps no PC e em emulador mobile.

### Tarefa 2 — Entrada unificada PC/mobile

**Prompt para o Antigravity:**

```text
No projeto Blood Song (Umbra25D), registre no Input Map as ações move_left, move_right, aim_up, aim_down, jump, attack, dodge, slot_1, slot_2, slot_3, slot_4, pause, confirm e cancel, com padrões de teclado e gamepad. Implemente src/serviço do motor/input_service.gd com get_move_axis(), get_aim_direction(), is_pressed(action), just_pressed(action), set_input_locked(locked) e o sinal device_changed detectando teclado, gamepad ou toque. Nenhum outro script pode ler Input diretamente. Crie tests/test_input.uscene mostrando na tela a ação ativa e o dispositivo detectado.
```

**Critério de aceite:** na cena de teste, teclado, gamepad e toque alternam o dispositivo detectado e disparam as mesmas ações semânticas.

### Tarefa 3 — Componentes de combate

**Prompt para o Antigravity:**

```text
Implemente em src/core/ os componentes Health, Aura, Hitbox, Hurtbox, Damage e StateMachine do Blood Song, seguindo as assinaturas e sinais do documento de arquitetura. Health controla vida, invencibilidade temporária e emite died. Aura ganha por acerto, gasta nos slots e emite aura_full. Hitbox ativa com um AttackData e emite hit_confirmed; Hurtbox recebe e encaminha para Health. StateMachine troca estados filhos com enter/exit/physics_update e o sinal transition_requested. Crie tests/test_combat.uscene com um alvo que perde vida, acumula aura e morre.
```

**Critério de aceite:** na cena de teste, golpes reduzem a vida, a aura enche e pode ser gasta, a invencibilidade bloqueia dano repetido e `died` dispara uma única vez.

### Tarefa 4 — Jogador: movimento e máquina de estados

**Prompt para o Antigravity:**

```text
Crie scenes/player/player.uscene (CharacterBody2D) com os componentes Health, Aura, Hurtbox e StateMachine, e os estados Idle, Run, Jump, Fall, Dodge, Hurt e Dead em src/player/player_states/. O movimento lê apenas o InputService. Use um sprite provisório do Alaric com aura vermelha. Crie tests/test_player.uscene com chão, plataformas e um espinho que causa dano. Ainda sem ataques.
```

**Critério de aceite:** o Alaric anda, pula, cai, esquiva com invencibilidade, reage a dano e morre, no teclado, no gamepad e pelos botões de toque provisórios.

### Tarefa 5 — Combate direcional, combo e Slots 1–4

**Prompt para o Antigravity:**

```text
Adicione ao jogador do Blood Song o estado Attack e o ComboTracker. Ao pressionar attack, leia a direção no instante do golpe: neutro executa a sequência N-N-N de três cortes, cima executa o lançador que joga o inimigo ao ar, frente executa a investida com deslocamento e baixo executa o esmagamento com atordoamento. Cada acerto confirmado renova a janela de combo de 1,6 s, soma o contador e concede aura. Implemente os Slots 1–4 com custo de aura e recarga vindos de AttackData gerado dos CSV (Slot 1: 6 s, sem custo; Slot 2: 8 s, sem custo; Slot 3: 10 s e 15 de aura; Slot 4 Ultimate: barra cheia, 100 de aura). Crie os recursos do Alaric em data/heroes/librasdados do motor e data/attacks/. Teste em tests/test_combat.uscene com alvos no chão e no ar.
```

**Critério de aceite:** os quatro golpes direcionais saem conforme a direção; o combo conta, expira e alimenta a aura; slots sem aura ou em recarga não disparam; o Ultimate só sai com a barra cheia.

### Tarefa 6 — HUD e controles de toque

**Prompt para o Antigravity:**

```text
Crie scenes/ui/hud.uscene e scenes/ui/touch_controls.uscene do Blood Song. O HUD mostra retrato, vida, barra de aura na cor do herói, Slots 1–4 com véu de recarga, contador de combo e barra de chefão oculta por padrão, tudo apenas escutando sinais. Os controles de toque têm mover, mirar cima/baixo, pular, atacar, esquiva e Slots 1–4, com tamanho e posição configuráveis e respeito às áreas seguras; eles só aparecem quando o dispositivo ativo é toque. Integre ao tests/test_player.uscene.
```

**Critério de aceite:** HUD reflete vida, aura, combo e recargas em tempo real; no mobile os botões respondem sem cobrir o personagem; no PC eles somem.

### Tarefa 7 — Inimigo base e os 9 lacaios do Estágio 1

**Prompt para o Antigravity:**

```text
Crie scenes/enemies/enemy_base.uscene com Health, Hurtbox, Hitbox e StateMachine nos estados Patrol, Chase, Attack, Recover, Stunned e Dead. Implemente os arquétipos em src/enemies/ai/: corpo a corpo, à distância, rápido/voador, tanque, controlador, explosivo e suporte/invocador, todos com telegrafia antes do dano e janela de recuperação vulnerável. Crie os dados e cenas dos 9 lacaios do Estágio 1 em data/enemies/ e scenes/enemies/estagio1/: Galho-Vivo, Sapo-Gigante Venenoso, Névoa-Espectral, Cascudo Apodrecido, Inseto-Carne, Raiz-Subterrânea e Inseto-Carne da Árvore Morta, com sprites provisórios no tema floresta/pântano. Teste cada um em tests/test_enemy_ai.uscene.
```

**Critério de aceite:** cada inimigo percebe, persegue, ataca com aviso, fica vulnerável após atacar, pode ser atordoado e morre soltando recompensa; o Espírito da Árvore Morta fortalece aliados e o Raiz-Subterrânea explode em veneno.

### Tarefa 8 — Fase base, ondas, checkpoints e save

**Prompt para o Antigravity:**

```text
Crie scenes/levels/level_base.uscene com câmera com limites, ponto de entrada, fundo parallax do estágio, checkpoints e saída, mais src/levels/level.gd, wave_spawner.gd, checkpoint.gd e level_exit.gd. As ondas vêm de LevelData em data/levels/. Implemente o SaveService com arquivo versionado em user://, escrita atômica, progresso, heróis desbloqueados, slots equipados e configurações. Morrer devolve o jogador ao último checkpoint com vida cheia; concluir a fase grava o progresso. Monte uma fase de teste com duas ondas e um checkpoint no meio.
```

**Critério de aceite:** ondas surgem na ordem definida; checkpoint registra retorno; fechar e reabrir o jogo mantém progresso e configurações.

### Tarefa 9 — Fases 1–9 do Estágio 1

**Prompt para o Antigravity:**

```text
Monte as fases 1 a 9 do Estágio 1 do Blood Song (floresta densa nas fases 1–9, avançando ao pântano), cada uma de 3 a 5 minutos com trecho de plataformas, ondas dos 9 lacaios do estágio introduzidos aos poucos e objetivo curto com recompensa. Use kits modulares de cenário em assets/stages/estagio1/ e dados em data/levels/fase_001dados do motor até fase_009dados do motor. Dificuldade crescente, sem chefão nestas fases. Garanta 60 fps no PC e no mobile.
```

**Critério de aceite:** as 9 fases são jogáveis do início ao fim, introduzem os inimigos sem repetir a mesma onda e mantêm 60 fps.

### Tarefa 10 — Chefão Guardião da Floresta (fase 10)

**Prompt para o Antigravity:**

```text
Crie scenes/bosses/boss_base.uscene com barra de vida, fases de vida por limiares do BossData, padrões por fase e janela de vulnerabilidade. Implemente o Guardião da Floresta na fase 10: pancada de galho telegrafada, erupção de raízes com zonas marcadas no chão, pisada com onda de choque e investida de cipós; na fase B (65–35% de vida) ele invoca até 2 Galhos-Vivos por vez, com limite total de 4 invocações e pausa após invocar; sem invocações novas abaixo de 35%. Limiares do Guardião: 65% e 35%. Sem fraqueza elemental a fogo na fatia vertical: raízes podem ser quebradas com golpes pesados e esmagamento. Ao derrotar, emitir boss_defeated, gravar progresso e liberar o mapa. Teste em tests/test_boss.uscene.
```

**Critério de aceite:** a luta tem leitura clara dos golpes, a invocação acontece, a barra e as fases funcionam e a vitória grava o progresso.

### Tarefa 11 — Menus e fluxo completo da fatia vertical

**Prompt para o Antigravity:**

```text
Crie main_menu, hero_select, stage_map, slot_preparation, pause_menu e settings_menu do Blood Song e ligue o fluxo: menu principal, seleção de herói (Alaric liberado, demais bloqueados com silhueta), mapa do Estágio 1 com fases 1–10, preparação dos Slots 1–4, fase, pausa, vitória e derrota. Configurações incluem volumes, remapeamento, tamanho dos botões de toque e acessibilidade (redução de flashes). Tudo navegável por teclado, gamepad e toque.
```

**Critério de aceite:** dá para sair do menu, jogar a fase 1, pausar, concluir, voltar ao mapa e ver o progresso, nos três dispositivos.

### Tarefa 12 — Polimento, desempenho e builds

**Prompt para o Antigravity:**

```text
Faça a passada final da fatia vertical do Blood Song: pooling de projéteis e efeitos, atlas de texturas do Estágio 1, revisão de alocações por quadro e perfil de desempenho mirando 60 fps estáveis no PC e em um celular intermediário. Gere builds de teste para Windows e Android com os presets de exportação e documente no README como gerar cada uma. Liste qualquer queda de fps encontrada e a correção aplicada.
```

**Critério de aceite:** builds abrem e jogam a fatia vertical inteira; fps estável nas fases 1–10; README permite a outra pessoa repetir as builds.

---

## 10. Riscos e cuidados desta frente

- **Escopo:** 151 fases e 16 chefões só são viáveis se a fatia vertical provar os sistemas e os kits modulares. Nada de produzir conteúdo em massa antes do aceite da Tarefa 10.
- **Mobile:** testar toque e desempenho desde a Tarefa 4, não no fim. Botão mal posicionado e queda de fps são os defeitos mais caros de corrigir tarde.
- **Balanceamento:** todos os números em `data/`; a frente de QA ajusta sem tocar em código.
- **Arte feita à mão:** sprites finais substituem provisórios sem mudar cenas, desde que tamanho, pivô e nomes de animação sigam o pipeline da frente de arte.
- **Lúcifer:** a forma demônio deve ser tratada como segundo conjunto de padrões desde o `BossData`, para a fase 151 não exigir refatoração do sistema de chefões.

## 11. Como as outras frentes usam este documento

- **M / coordenação:** usa a seção 9 como backlog técnico e os critérios de aceite como definição de pronto.
- **Game design:** entrega números e regras que viram campos dos recursos em `data/`.
- **Arte e animação:** entrega sprites nos tamanhos e nomes de animação combinados; código não muda.
- **Level design:** entrega `LevelData` (ondas, checkpoints, recompensas) por fase.
- **QA:** valida cada tarefa pelo critério de aceite e registra ajustes de número, não de código.
- **Antigravity:** executa os prompts da seção 9 um por vez, sempre sobre o repositório atualizado.
