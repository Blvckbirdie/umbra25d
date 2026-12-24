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

