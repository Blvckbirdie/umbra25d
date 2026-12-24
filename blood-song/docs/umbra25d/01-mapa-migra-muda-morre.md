# Blood Song — Mapa MIGRA / MUDA / MORRE: Godot 4 → Umbra25D

Data: 2026-12-24. Decisão de Alexsandro (2026-12-24): **"Blood Song vai rodar no
Umbra25D, reconcilia o pacote para ele"** — o plano Godot 4 está supersedido como
motor-alvo. Este documento é a frente "mapa" da reconciliação: por item/arquivo/frente,
o que **migra como está**, o que **muda (e como)** e o que **morre**.

Fontes lidas para este mapa:

- Dossiê `~/workspace/user/files/umbra25d_dossie_tecnico.pdf` — Umbra25D v1.1.0
  (2026-12-23, commit `413127e`), repo privado `github.com/Blvckbirdie/umbra25d`,
  C++23 + GLSL 4.60/SPIR-V, Vulkan 1.3, CMake 3.28+ + Ninja, Linux x86_64 e
  Windows x64, 121 arquivos / 38.204 linhas, 7.625 checks, CI 5/5 verde.
- Pacote atual do lado do M: `../agentes-m/` (00 a 05 + `ferramentas/`).
- Entregáveis reconciliados do lado Blvckbirdie (versões mais novas, em
  `~/workspace/side-chats/68381ed7-1998-4e3d-b2e5-666aaa7a1dc5/shared/`):
  `01-coordenacao-antigravity-9e5f5443.md`, `02-programacao-godot-72eb70ff.md`,
  `03-level-balance-qa-14f874dc.md`, `04-arte-animacao-ui-6d2f2d6a.md`,
  `05-narrativa-audio-137151cf.md` (+ CSVs `herois/inimigos/chefoes/fases/balanceamento.csv`).
- História canônica: `../historia-blood-song.md`.

**Regra deste mapa:** nada de API inventada. Tudo que o dossiê não afirma sobre o
Umbra25D entra na seção 12 ("confirmar no repositório real"), não como fato.

---

## 1. Resumo executivo

- **O jogo não muda; o motor muda.** Design, números, fases 1–10, arte desenhada à
  mão, narrativa e QA de playtest migram quase intactos. O que morre é a camada
  Godot: GDScript, `.tscn`, `.tres`, Autoloads, `project.godot`, Input Map,
  exports Android/iOS e todo prompt/critério que pressuponha o editor do Godot.
- **O Umbra25D já traz de fábrica** muito do que o entregável 02 mandava construir
  do zero no Godot: ECS, física 2D determinística a 120 Hz, `Combat2D` (combo de
  3 golpes, hitbox/hurtbox, hitstop), `EnemyAI`, `Camera25D`, `SparkParticles`,
  save/load com CRC32, WorldMap, HUD, áudio WAV/Ogg, cenas `.uscene`, importação
  Tiled `.tmj`, baker glTF 3D→2.5D, hot-reload C-ABI (`.so`/`.dll`), editor CLI e
  suíte de 7.625 checks. Boa parte do 02 vira **configuração/integração**, não
  construção — mas só depois de confirmar no repo o que cada subsistema realmente
  expõe (seção 12).
- **Três lacunas estruturais** que a troca cria e que precisam de decisão:
  1. **Mobile morre por enquanto.** O dossiê lista só Linux x86_64 e Windows x64.
     Todo o desenho "PC + mobile (toque configurável)" fica suspenso até existir
     plano de port — não é mais critério de aceite da fatia vertical.
  2. **Animação 2D quadro a quadro (flipbook) não é citada no dossiê.** O pipeline
     descrito é sprites multi-camada 2.5D (`.png`) e personagens 3D articulados
     (`.glb`/`.gltf` + LBS SkinnedAnimator + baker). A arte "desenho gótico feito
     à mão" do 04 pressupõe sprites animados por quadros; confirmar suporte é o
     item nº 1 da seção 12, porque dele depende se a direção de arte migra ou muda.
  3. **Texto/UI de menus, diálogos e localização não são descritos.** Há
     `HudRenderer`/`vk_hud` (HUD estilo SoTN, minimapa), mas fonte/texto,
     navegação de menus, caixa de diálogo e i18n precisam ser confirmados antes
     de prometer as telas do 02 §3.5/§6 e os diálogos do 05.
- **Dados:** CSV continua sendo a fonte editável (decisão do M1/M2 sobrevive);
  morre só o destino `.tres`. O destino novo provável é JSON de tuning (o dossiê
  cita "JSON Tuning Hot-Reloader" no módulo de cenas) e/ou fragmentos `.uscene` —
  formato exato a confirmar no repo antes de reescrever o conversor.

## 2. Decisões travadas que permanecem (régua inalterada)

Estas **não** são afetadas pela troca de motor e continuam valendo para todos os
prompts reconciliados:

| Decisão | Valor |
|---|---|
| Estrutura | 151 fases (5 estágios × 30 + fase final 151), 16 chefões, 35 inimigos comuns (7 por estágio) |
| Chefão final | Lúcifer na fase 151, humano → demônio, transição aos 50% de vida |
| Heróis | 5 — Libras (vermelha), Príncipe (azul), Morgana (roxa), Elfa (verde), Anão Guerreiro (amarela) |
| Fatia vertical | Estágio 1, fases 1–10, Guardião da Floresta como chefão da fase 10; conteúdo em escala só depois de aceita |
| Janela de combo | **1,6 s** após cada acerto (dano recebido reduz a janela restante pela metade; marcos 10/25/50/100) |
| Guardião da Floresta | HP 650; limiares **65% / 35%** (A: 100–65, B: 65–35, C: <35); invocação **só na fase B**, até 2 Lobos de Raízes por vez, máx. 4 na luta; janela 1,8 s após invocação, 1,4 s após pancada |
| Custos/cooldowns dos Slots (Libras) | Slot 1 Corte Giratório: cd 6 s, 0 aura · Slot 2 Investida Aprimorada: cd 8 s, 0 aura · Slot 3 Projétil Vermelho: cd 10 s, **15 de aura** · Slot 4 Ultimate: **100 de aura** (barra cheia) |
| Ordem canônica de ensino | investida (fase 2), lançador (3), esmagamento/Sapo (4), Slot 1/Espírito (5), Slot 2/Druida (6), Slot 3/Ogro (7), Ultimate (8) |
| Números-base da fatia | Tabelas do 03 §5 (Libras HP 100, corrida 5,2 m/s, pulo 2,4 m/0,38 s, esquiva 3,2 m em 0,28 s i-frames 0,22 s cd 0,65 s, aura 0–100 +3/+4/+4/+2, morte volta a 50; 7 inimigos do Estágio 1; telegrafia mínima 0,45 s / pesada 0,75 s; máx. ativos conforme fases) |
| História | Filho de Drácula e Mary; ritual de Drácula para trazer Lúcifer à Terra (`historia-blood-song.md`); mapeamento filho=Libras / amigo dos machados=Príncipe ainda a confirmar |
| Nomenclatura | Pastas estruturais em inglês snake_case; conteúdo em português sem acentos (`chefoes.csv`, nunca `chefões.csv`) |
| Fluxo de trabalho | Alexsandro dita → Muses escrevem pacote/prompts detalhados → Antigravity desenvolve as partes efetivas → Muses validam o retorno. Sem divergência conhecida em prompt enviado |
| PDF original | Divergências históricas (150 fases, 15 chefões, Soberano das Trevas) continuam supersedidas |

**O que sai da régua:** "Godot 4, GDScript; PC e mobile; 60 fps; base 1920×1080
responsiva" vira "Umbra25D (C++23/Vulkan 1.3); Linux/Windows; simulação
determinística a 120 Hz". Resolução-alvo, taxa de renderização e responsividade
precisam ser redefinidas a partir do que o motor faz (confirmar, seção 12) — os
valores de gameplay em segundos/metros **não** mudam por causa disso; são
convertidos para ticks de 120 Hz na implementação, sem arredondar a decisão
(ex.: janela de combo 1,6 s = 192 ticks exatos).

Atenção a valores de fábrica do Umbra25D que **não** sobrescrevem a régua: gravidade
assimétrica (`g_up=-36`, `g_down=-52 m/s²`), coyote time 83 ms, jump buffer 100 ms,
corte de pulo 0,45×, apex hang 0,75×, hitstop 100 ms, backdash com i-frames. São
ponto de partida de game feel a reconciliar com os números do 03 (pulo 2,4 m em
0,38 s até o ápice, esquiva 3,2 m/0,28 s) no playtest — quem manda é a tabela do
03; o motor se ajusta a ela, não o contrário.

## 3. O que o Umbra25D já entrega (dossiê v1.1.0) × o que o pacote mandava construir

| Necessidade do Blood Song (origem) | No Umbra25D segundo o dossiê | Leitura para o mapa |
|---|---|---|
| Loop, ECS, alocadores, jobs, profiler (02 §3.2) | `umbra::core/ecs/mem/jobs/prof` — FrameArena, Pool, JobSystem, SparseSet ECS, Chrome Trace | **Morre** construir; **muda** para usar |
| Física 2D, plataformas, rampas, one-way (02, 03) | `umbra::phys` — física SoTN determinística 120 Hz, swept AABB CCD, SpatialHashGrid, rampas até 50°, plataformas one-way | **Muda**: configurar e validar contra o desenho das fases |
| Combate corpo a corpo, hitbox/hurtbox, hitstop (02 §8.2, 03 §5) | `umbra::combat` Combat2D — combo 3 golpes + Air Slash, dash-cancel, hitstop 100 ms | **Muda**: mapear golpes direcionais/Slots/aura por cima; confirmar extensibilidade |
| IA de inimigos (02 §4.2, 03 §5.2) | `umbra::game` EnemyAI (ex.: Shadow Stalker, Armored) | **Muda**: arquétipos do Blood Song como dados/comportamentos novos |
| Chefão em fases (03 §5.3) | Boss de 2 fases ("Ashen Sovereign" fase II) na campanha de exemplo | **Muda**: Guardião tem 3 fases (65/35) + invocação — confirmar se o sistema suporta N fases/invocação ou se é código novo |
| Câmera 2.5D, parallax, shake (02, 04 §3.3) | Camera25D com look-ahead e screen shake; parallax gótico | **Migra** o desenho; **muda** a implementação |
| Partículas/VFX de corte (04 §3.5) | SparkParticles (faíscas HDR), Slash Ribbons, afterimages, Bloom, ACES, Cel-PBR/Fresnel | **Muda**: VFX especificados viram configuração/efeitos do motor; arte de VFX desenhada pode morrer onde o motor já resolve |
| Sprites/texturas (04) | `.png` RGB8/RGBA8, sprites multi-camada 2.5D (Albedo/Normal/DRMO/Emissive), PngCodec próprio | **Migra** o PNG; **muda** o formato de atlas/camadas; flipbook a confirmar |
| Personagens 3D articulados (não estava no pacote) | `.glb`/`.gltf` ao vivo, LBS SkinnedAnimator, `umbra_baker` 3D→atlas 2.5D | **Novo**: opção que o Godot não oferecia neste pacote; só entra se Alexsandro mudar a direção de arte — não é migração automática |
| Fases/cenas (02 §3.4, 03 §3) | `.uscene` (texto, git-friendly), Tiled `.tmj` importável (`--import-tiled`), editor CLI interativo/overlay, undo 128 níveis, picking/snap/validação | **Muda**: fases 1–10 desenhadas no 03 viram `.uscene`/`.tmj`; morre `.tscn` |
| Save/checkpoints/mapa (02 §6.3) | `.usave` com CRC32 IEEE 802.3, WorldMap (campanha de exemplo: 3 salas), portais/checkpoints | **Muda**: modelo de progresso (151 fases, desbloqueios) sobre o save existente; confirmar slots de save |
| HUD (02 §6.1, 04 §4) | HudRenderer/`vk_hud`, HUD estilo SoTN, minimapa | **Migra** o desenho da HUD; **muda** a implementação; menus/texto a confirmar |
| Áudio (05) | `umbra::audio` — mixer SPSC 64 vozes, `.wav` 16/24/32-bit, `.ogg` Vorbis streaming BGM, 5 SFX procedurais, BGM barroca gótica procedural, backends ALSA/WinMM/Null | **Migra** plano de áudio e formatos; SFX/BGM procedurais são placeholder, não substituem a direção do 05 |
| Scripting/lógica de jogo (02 inteiro) | Hot-reload C-ABI (`.so`/`.dll`, arena persistente 64 B — conferir unidade no repo), RoomScriptEngine, módulo de exemplo `umbra_sample_module` | **Muda**: lógica do Blood Song em C++23 (módulo hot-reload e/ou código do jogo); **morre** GDScript |
| Dados/tuning (M2) | "JSON Tuning Hot-Reloader" citado no módulo de cenas; nenhum loader de CSV citado | **Muda** o destino do pipeline (seção 8); confirmar schema |
| Testes/QA (M3, 03 §6–7) | `umbra_tests` 7.625 checks, `umbra_sandbox` (vertical slice determinística de combate), `umbra_bench`, headless, ASan/UBSan, CI 5 jobs | **Muda**: QA ganha testes automatizados/headless; playtest migra |
| Plataformas (01, 02, 03, 04) | Linux x86_64 (`.tar.gz` 1,16 MB), Windows x64 (`.zip` 894 KB); GLFW3 teclado/gamepad/mouse | **Morre** mobile/toque por enquanto; **migra** teclado/gamepad |

## 4. Entregáveis deles (01–05 reconciliados)

### 4.1 `01-coordenacao-antigravity-9e5f5443.md` — coordenação

| Item | Veredito | Como fica |
|---|---|---|
| Fonte única da verdade, decisões travadas (§1) | **MUDA** (1 linha) | Trocar "Godot 4/GDScript/PC+mobile" pela régua nova da seção 2; resto migra |
| Índice do pacote (§2) | **MUDA** | Reapontar para os arquivos reconciliados Umbra25D; versões Godot arquivadas como supersedidas, não apagadas |
| Backlog por marcos 0–6 (§3) | **MUDA** (estrutura migra) | Marco 0 deixa de ser "fundação do projeto Godot" e vira "prova do motor" (seção 11); Marco 6 perde builds Android/iOS e ganha empacotamento Linux/Windows; ordem e dependências migram |
| Protocolo entre agentes, handoff, registro (§4) | **MIGRA** | Independente de motor |
| Critérios de aceite por marco (§5) | **MUDA** | Critérios "abre no Godot", "exporta Android/iOS", "toque" morrem; entram build CMake/Ninja, `ctest`, execução headless/desktop, validador |
| Riscos (§6) | **MUDA** | Saem riscos de export Godot/mobile; entram: lacunas do motor (flipbook, texto/UI, diálogos), repo privado como dependência, C++23 como barreira de iteração, ausência de mobile |
| Menções a `.tres`/CSV (§4.5 ferramentas) | **MUDA** | CSV fonte migra; destino `.tres` morre (seção 8) |

### 4.2 `02-programacao-godot-72eb70ff.md` — programação (o mais atingido)

| Item | Veredito | Como fica |
|---|---|---|
| Missão, decisões inegociáveis, princípios de arquitetura (§1) | **MUDA** | Princípios (dados fora do código, componentes pequenos, sinais/eventos) migram como intenção; a forma (nós, cenas, Autoloads) morre |
| Estrutura de pastas do repo Godot (§2) | **MORRE** | Substituída pela árvore do Umbra25D + onde o Blood Song vive nela (seção 10) |
| Autoloads/singletons (§3.1) | **MORRE** como mecanismo | Serviços equivalentes (entrada, save, roteamento, eventos) viram sistemas/módulos C++ — desenho de responsabilidades migra, implementação não |
| Núcleo de combate `src/core/` (§3.2) | **MUDA** | Combat2D/ECS/física do motor assumem a base; dano/aura/combo/Slots do Blood Song são camada de jogo a especificar sobre o motor |
| Jogador/inimigos/chefões (§3.3), máquinas de estados (§4) | **MIGRA** o desenho | Estados, transições e contratos migram como especificação; código GDScript morre; implementação em C++ sobre ECS/EnemyAI |
| Fases (§3.4) | **MUDA** | `.tscn` → `.uscene` (e/ou Tiled `.tmj`); ondas/checkpoints/arenas do desenho migram |
| Interface (§3.5), HUD/menus/save (§6) | **MUDA** | Telas e fluxo migram como especificação; `hud.tscn` e cenas de menu morrem; implementação via HudRenderer + o que o repo confirmar para texto/menus |
| Classes de dados `Resource` (§3.6, §8.1) | **MORRE** | `class_name`/`@export`/`.tres` morrem; campos e tipos migram para os esquemas CSV e para o formato de tuning do motor |
| Entrada unificada PC/mobile (§5) | **MUDA/MORRE** | Teclado/gamepad/mouse migram (GLFW3); toque, botões virtuais e Input Map do `project.godot` morrem por enquanto |
| Convenções de código/nomenclatura (§7) | **MUDA** | snake_case sem acentos migra; convenções GDScript morrem; entram convenções C++23 do repo (confirmar no código: namespaces `umbra::`, headers em `include/umbra/`) |
| Esqueletos GDScript (§8) | **MORRE** como código | Servem como especificação de interfaces até serem reescritos em C++ — não traduzir linha a linha sem confirmar as APIs do motor |
| Sequência da fatia vertical, tarefas 1–12 (§9) | **MUDA** | A ordem lógica (entrada → combate → jogador → Slots → HUD → inimigos → fases → Guardião → menus → polimento) migra; cada tarefa é reescrita contra o motor; tarefa 1 "criar projeto" morre (o repo já existe) e vira integração |
| Riscos (§10), uso pelas outras frentes (§11) | **MUDA** | Reescrever riscos; §11 migra com novos nomes de arquivo |

### 4.3 `03-level-balance-qa-14f874dc.md` — level design, balanceamento, QA

| Item | Veredito | Como fica |
|---|---|---|
| Decisões inegociáveis, inimigos do Estágio 1 (§1) | **MIGRA** | Régua da seção 2 |
| Princípios de level design, estrutura padrão de fase (§2) | **MIGRA** | Independente de motor; conferir limites físicos (pulo 2,4 m, rampas até 50°, one-way) contra a física do motor no Marco 0 |
| Desenho das fases 1–10 (§3) | **MIGRA** | Trechos, arenas, ondas, tutoriais e recompensas migram; a materialização muda para `.uscene`/`.tmj` |
| Curva de dificuldade (§4) | **MIGRA** | Integral |
| Tabela de números-base (§5) | **MIGRA** | É a fonte canônica (combo 1,6 s, Guardião 65/35 Lobos fase B, custos dos Slots); só muda a frase "tabelas editáveis no Godot" → CSV fonte + tuning do motor |
| Roteiro de playtest (§6) | **MUDA** (leve) | Migra método/métricas/perguntas; morrem tarefas de toque/mobile e "aparelho real"; entram teclado/gamepad Linux/Windows |
| Critérios de aceite (§7) | **MUDA** | Jogabilidade/fases/arte migram; bloco "Plataformas" reescrito (Linux/Windows, sem mobile); produção ganha build/testes do motor |
| Riscos de balanceamento (§8) | **MIGRA** | Integral |
| Notas de implementação para Godot (§9) | **MORRE** | Reescrever como notas para Umbra25D depois da confirmação no repo |

### 4.4 `04-arte-animacao-ui-6d2f2d6a.md` — arte, animação, UI/UX

| Item | Veredito | Como fica |
|---|---|---|
| Guia de estilo gótico desenhado à mão, paleta, luz/sombra, auras (§1) | **MIGRA** | Direção de arte não muda por troca de motor; Bloom/ACES/Cel-PBR do motor são ferramentas a calibrar para não trair o traço |
| Especificação de sprites e animações (§2) | **MUDA** | Tamanhos, listas de animações e nomes migram; formato de entrega muda conforme o pipeline confirmado (atlas `.png` multi-camada e/ou baker); flipbook a confirmar |
| Assets da fatia vertical (§3): Libras, 7 inimigos, parallax floresta, Guardião, VFX | **MIGRA** a lista | Produção muda de formato; VFX que o motor já faz (faíscas, slash ribbons, afterimages) deixam de ser asset desenhado e viram parâmetro — revisar item a item |
| UI/UX: princípios, telas, responsivo (§4.1, §4.2, §4.4) | **MUDA** | Telas migram como especificação; responsivo redefinido para janela desktop; implementação depende de texto/menus do motor |
| Botões de toque mobile (§4.3) | **MORRE** (por enquanto) | Arquivar com o plano mobile; não apagar a especificação |
| Pipeline de produção e otimização (§5) | **MUDA** | Etapas e nomenclatura migram; otimização PC/mobile morre e vira orçamento de textura/atlas e passes Vulkan; critérios de aceite de arte migram |
| Opção nova: personagens `.glb` + baker 3D→2.5D | **NOVO — decisão do Alexsandro** | Não substitui o desenho à mão sem ordem dele; se um dia entrar, é frente nova, não migração |

### 4.5 `05-narrativa-audio-137151cf.md` — narrativa, áudio, acessibilidade

| Item | Veredito | Como fica |
|---|---|---|
| Premissa e arco por estágio (§1–2) | **MIGRA** (com a reconciliação M4) | A troca de motor não resolve as divergências narrativas já apontadas (Drácula/Mary ausentes etc.); M4 continua valendo |
| Texto de abertura, diálogos 1–10, fichas de voz (§3–5) | **MIGRA** o texto | **MUDA** a entrega: precisam de formato de dados de diálogo e renderização de texto no motor — ambos a confirmar |
| Plano de áudio: direção, temas, SFX, mixagem (§6) | **MIGRA** | Formatos `.wav`/`.ogg` são nativos do motor; mixagem ganha o mixer de 64 vozes; SFX/BGM procedurais do motor são placeholder até os assets finais |
| Acessibilidade (§7) | **MUDA** | Intenções migram; cada item (remapeamento, tamanho de fonte/botões, contraste, redução de shake/flash) precisa de suporte confirmado no motor; itens de toque morrem por enquanto |
| Localização (§7) | **MUDA** | Estratégia de chaves de texto migra; mecanismo no motor a confirmar (nenhum citado no dossiê) |
| Próximos passos (§8) | **MUDA** | Reordenar depois do Marco 0 |

## 5. Arquivos do lado do M (`agentes-m/00` a `05`)

| Arquivo | Veredito | Como fica |
|---|---|---|
| `00-plano-agentes-m.md` | **MUDA** | Fluxo Alexsandro→Muses→Antigravity migra; "Nível A: Godot 4 + Antigravity, nada de motor próprio" morre e vira "Umbra25D (motor próprio já existente) + Antigravity"; régua atualizada (seção 2); missões M1–M4 migram com alvos novos |
| `01-integracao-pacote-antigravity.md` (M1) | **MUDA** (forte) | Princípios de consolidação, protocolo de handoff, versionamento e registro de decisões migram; árvore do pacote, "CSV fonte / `.tres` gerado", índice/README, marcos×prompts e checklist de prontidão são reescritos para a árvore Umbra25D; divergências listadas (§6) continuam válidas onde não são de motor |
| `02-ferramentas-producao.md` (M2) | **MUDA** (forte) | Princípios e esquemas migram; ferramenta A muda de destino (seção 8); catálogo de regras do validador muda nos itens Godot (seção 9); justificativa "Python, não GDScript `@tool`" morre — Python continua, agora porque é externo ao motor C++ |
| `03-validacao-qa-cruzado.md` (M3) | **MUDA** (leve) | Checklist cruzado, divergências D-01…D-13 e critérios de aceite migram no conteúdo; itens de plataforma/mobile/Godot são reescritos; roteiro de verificação do retorno (§3.5) passa a incluir build CMake, `ctest`, headless e validador |
| `04-reconciliacao-narrativa.md` (M4) | **MIGRA** | Praticamente intacto: história × 05 não depende de motor; só referências a Godot/mobile, se houver, são limpas |
| `05-modelo-prompt-antigravity.md` | **MUDA** | Estrutura do modelo (objetivo, contexto, entradas, produzir, não fazer, aceite, reporte, validação) migra integral; bloco de contexto e exemplos mudam (seção 7); exemplo "prompt 00 bootstrap" morre e é substituído |

## 6. História (`historia-blood-song.md`)

**MIGRA integral.** É fonte canônica narrativa e não menciona motor. As perguntas
abertas (filho = Libras?, amigo = Príncipe?, Salem?, por que mais forte?, relação
com Auras/fragmentos) continuam abertas e independentes desta reconciliação.

## 7. Prompts para o Antigravity

| Item | Veredito | Como fica |
|---|---|---|
| Modelo de prompt (M `05`) | **MIGRA** a estrutura | Cabeçalho, 8 seções e regra "número vive em tabela, não no prompt" intactos |
| Bloco de contexto padrão | **MUDA** | Sai "Godot 4 GDScript, 60 fps, 1920×1080"; entra "Umbra25D v1.1.0, C++23, CMake+Ninja, Vulkan 1.3, Linux/Windows, simulação 120 Hz" + decisões travadas pertinentes |
| Entradas citadas nos prompts | **MUDA** | Caminhos novos do pacote reconciliado; CSVs como fonte de números; referências a `.tscn`/`.tres`/`project.godot` morrem |
| "O que produzir" | **MUDA** | Arquivos C++/headers, `.uscene`, `.tmj`, assets `.png`/`.wav`/`.ogg`, dados de tuning — sempre com caminho exato na árvore nova |
| "O que não fazer" | **MUDA** (acréscimos) | Mantém os limites atuais e ganha: não inventar API do Umbra25D além do confirmado no repo; não alterar o motor sem prompt próprio; não reintroduzir Godot/GDScript/mobile |
| Critérios de aceite verificáveis | **MUDA** | Exemplos novos: `cmake --preset release` compila sem warning novo; `ctest --preset release` verde (7.625 checks + os do jogo); `umbra_game` headless/desktop roda a fatia; validador exit 0; nenhum arquivo fora da árvore |
| Prompt 00 bootstrap (exemplo do M `05`) | **MORRE** | O repo já existe; o novo prompt 00 é o Marco 0 de prova/integração (seção 11) |
| Prompts derivados das tarefas 1–12 do 02 §9 | **MUDA** | Mesma ordem lógica, reescritos contra o motor; nenhum prompt Godot já redigido é reaproveitado sem revisão |
| Validação do retorno (Muses) | **MIGRA** + acréscimo | Validador + checklist M3 + build/testes do motor antes de aceitar |

## 8. Dados e ferramentas CSV → `.tres`

### 8.1 CSVs

| Item | Veredito | Como fica |
|---|---|---|
| CSV como fonte editável dos números (M1 §2.3, M2) | **MIGRA** | Continua sendo a decisão que impede divergência entre lados; planilha pt-BR (`;`, vírgula decimal) continua aceita na leitura |
| Tabelas deles: `herois.csv`, `inimigos.csv`, `chefoes.csv`, `fases.csv`, `balanceamento.csv` | **MUDA** | Conteúdo migra; esquemas precisam convergir com os do M2 (hoje são conjuntos diferentes: o deles tem `balanceamento.csv` genérico e 16 chefões/10 fases; o do M2 tem 6 tabelas tipadas). A reconciliação de esquema é trabalho que já existia e continua |
| Tabelas do M2: `herois/inimigos/ataques/chefoes/fases/fase_ondas.csv` (`ferramentas/exemplos/ok/dados/`) | **MIGRA** o conteúdo | Números reais do 03 §5 já preenchidos; campos `cena`/`cena_visual`/`vfx_cena` com `res://...tscn` **mudam** para caminhos de asset do Umbra25D (`.uscene`, `.glb`, `.png` — formato final a confirmar); `sfx` idem (`.wav`/`.ogg`) |
| `esquemas.py` (tipos, obrigatoriedade, constantes travadas) | **MUDA** (leve) | Tipos e constantes (151, 16, 35, 7/estágio, Lúcifer 151/0,5, telegrafias, tetos) migram; tipo `caminho_res` morre e vira caminho de asset validado contra a árvore nova |
| Exemplos `ok/` e `quebrado/` | **MUDA** (leve) | Continuam sendo o teste das ferramentas; erros plantados de caminho `.tscn`/`chefões.csv` são atualizados para os equivalentes novos |

### 8.2 Ferramentas (`agentes-m/ferramentas/`)

| Arquivo | Veredito | Como fica |
|---|---|---|
| `csv_para_tres.py` | **MORRE** como está; **nasce** o sucessor | A lógica de leitura/validação/manifesto (`.geracao.json`, recusar sobrescrever edição manual, `--dry-run`, `--forcar`) migra para um `csv_para_umbra.py` (nome a fechar) que gera o formato de tuning do motor — **só depois** de confirmar no repo o schema do JSON de tuning e/ou o que `.uscene` aceita. Não gerar formato inventado |
| `validar_pacote.py` | **MUDA** | Núcleo migra: nomenclatura, esquemas, referências entre tabelas, faixas, decisões travadas, relatório e exit codes. Mudam as regras de caminho/extensão (`.tscn`/`.tres`/`res://` → `.uscene`/`.tmj`/`.glb`/`.png`/`.wav`/`.ogg`), os modos `--modo pacote/projeto` (projeto = repo Umbra25D) e as checagens de plataforma |
| `esquemas.py` | **MUDA** (leve) | Ver 8.1 |
| `ferramentas/README.md` | **MUDA** | Comandos e destino (`tools/` do projeto Godot) reescritos; destino provável: `tools/` do repo do jogo ou do pacote — a fechar com a árvore da seção 10 |
| Requisito "Python 3.10+, só stdlib, sem rede" | **MIGRA** | Continua rodando igual nos dois lados e em CI |

## 9. QA e testes

| Item | Veredito | Como fica |
|---|---|---|
| Playtest da fatia (03 §6), critérios de aprendizagem/sensação | **MIGRA** | Método, tarefas, métricas e perguntas intactos; plataforma vira PC Linux/Windows, teclado/gamepad |
| Critérios de aceite de QA (M3 §3, 03 §7) | **MUDA** | Bloqueantes de correção/jogabilidade migram; bloqueantes de plataforma reescritos; somam-se build limpa, `ctest` verde, execução headless |
| Checklist cruzado e divergências D-01…D-13 (M3) | **MIGRA** | Continuam sendo a lista de correções pré-Marco 0; D-05 (árvores de pastas) e D-06 (CSV × `.tres`) são resolvidas por esta reconciliação — D-06 morre como disputa (CSV fonte, destino novo), D-05 vira a árvore única da seção 10 |
| Testes automatizados do jogo | **NOVO** | O pacote Godot não previa suíte própria; o Umbra25D traz `umbra_tests` (7.625 checks), CTest, ASan/UBSan, cppcheck e CI 5 jobs. Checks do Blood Song (valores canônicos, limiares do Guardião, custos de Slot) entram como testes, não só como validador de CSV |
| Determinismo 120 Hz | **NOVO** | Abre QA por replay/simulação headless repetível (ex.: `umbra_sandbox`); confirmar no repo o que já existe antes de prometer |
| Benchmarks/orçamento de performance | **MUDA** | `umbra_bench` (P50/P95/P99, Chrome Trace) substitui metas genéricas de "60 fps"; orçamento da fatia é definido a partir das medições do dossiê e do Marco 0 |
| Testes de export Android/iOS, toque, emulador | **MORRE** | Arquivados com o plano mobile |
| Validador de pacote como gate de handoff | **MIGRA** | Continua obrigatório antes de todo handoff/prompt |

## 10. Estrutura de pastas

| Item | Veredito | Como fica |
|---|---|---|
| Árvores Godot dos entregáveis 01/02/04 e do M1 (D-05: três árvores incompatíveis) | **MORRE** | Todas; a disputa acaba porque o motor impõe a árvore |
| Árvore do Umbra25D (dossiê) | **MIGRA** (é a base) | `include/umbra/`, `src/`, `apps/` (game/editor_cli/baker/sandbox), `tests/`, `shaders/`, `assets/` (`.uscene`, `.tmj`), `modules/` (hot-reload), `benchmarks/`, `cmake/`, `.github/` |
| Onde o Blood Song vive nessa árvore | **A DECIDIR/CONFIRMAR** | Opções a fechar com o repo real e com Alexsandro/Blvckbirdie: (a) conteúdo + módulo de jogo dentro do repo `umbra25d`; (b) repo do jogo separado consumindo `umbra_engine` como biblioteca; (c) fork. O dossiê mostra `umbra_engine` como biblioteca estática desacoplada do editor e módulo hot-reload de exemplo, o que sugere (a) ou (b) — não decidir neste mapa |
| Campanha de exemplo do motor (3 salas + catedral, Ashen Sovereign) | **MUDA** | É material de referência/demo do motor, não conteúdo do Blood Song; não vira fase do jogo sem decisão explícita |
| Pacote de documentos/prompts (lado dos Muses) | **MUDA** | Ganha a pasta `umbra25d/` desta reconciliação; documentos Godot ficam arquivados como supersedidos com ponteiro para os novos |
| Regra de nomenclatura | **MIGRA** | snake_case sem acentos, conteúdo em português sem acentos |

## 11. Marcos e ordem de execução (proposta de reconciliação)

A estrutura de marcos do 01 migra; o conteúdo muda assim:

| Marco | Antes (Godot) | Depois (Umbra25D) |
|---|---|---|
| 0 — Fundação | Criar projeto Godot, árvore, `project.godot` | **Prova do motor**: clonar/buildar o repo, rodar `ctest` e `umbra_game`, e responder com evidência os itens bloqueantes da seção 12 (flipbook, texto/menus/diálogos, tuning JSON, boss N fases, save) com um protótipo mínimo descartável |
| 1 — Combate jogável | Construir combate em GDScript | Integrar Combat2D/física aos números do 03 (combo 1,6 s, direcionais, Slots, aura) e provar game feel |
| 2 — Fatia vertical 1–10 | Fases `.tscn` | Fases `.uscene`/`.tmj`, 7 inimigos, Guardião 65/35 com Lobos na fase B, HUD, diálogos, save/checkpoint |
| 3 — Estágio 1 completo e sistemas | Idem | Idem, sobre o motor |
| 4 — Estágios 2–5 | Produção de conteúdo | Idem |
| 5 — Fase 151 e Lúcifer | Idem | Idem (transição aos 50%) |
| 6 — Polimento, builds, lançamento | Builds PC + Android/iOS | Pacotes Linux `.tar.gz` e Windows `.zip`; mobile só se houver plano de port aprovado |

Nenhum prompt de produção (Marco 1 em diante) deve ser enviado antes do Marco 0
responder a seção 12 — é a aplicação da regra já existente: prompt com divergência
ou premissa não confirmada não vai ao Antigravity.

## 12. Confirmar no repositório real (não inventar além do dossiê)

O dossiê é a única fonte sobre o motor neste mapa. Antes de reescrever prompts,
ferramentas e especificações, confirmar no repo `github.com/Blvckbirdie/umbra25d`
(privado — acesso é pré-requisito) ou com quem mantém o motor:

**Bloqueantes para a fatia vertical**

1. **Animação 2D por quadros (flipbook):** existe suporte a sprites animados por
   frames/atlas, ou só sprites multi-camada estáticos e personagens 3D LBS?
   Formato de atlas, pivô, eventos de animação (janela ativa de golpe) e troca de
   animação por estado.
2. **Texto e UI:** renderização de fonte (bitmap/TTF, acentos pt-BR), caixa de
   diálogo, menus navegáveis por teclado/gamepad, botões/foco, telas de
   pausa/configurações/mapa de estágios/preparação de Slots.
3. **Dados de tuning:** schema do JSON de tuning e do hot-reloader; o que é
   editável sem recompilar; onde vivem números de herói/inimigo/ataque/chefão.
4. **Combate extensível:** golpes direcionais (cima/frente/baixo), Slots 1–4 com
   cooldown/custo de aura, barra de aura, contador de combo com janela de 1,6 s,
   projéteis, veneno/lentidão/prisão, cura de suporte — o que Combat2D já cobre e
   o que é código de jogo novo; onde esse código vive (módulo hot-reload C-ABI
   tem limites? RoomScriptEngine serve para quê exatamente?).
5. **Chefão:** sistema de boss suporta 3 fases por limiar (65/35), invocação de
   lacaios com teto simultâneo/total e janelas pós-ataque, ou é comportamento novo?
6. **Save/progresso:** `.usave` suporta múltiplos slots, progresso de 151 fases,
   desbloqueios (Slots, heróis), configurações e remapeamento? Versionamento do save.
7. **Cenas/fases:** formato `.uscene` completo (o que expressa: tilemap, objetos,
   spawns, triggers, checkpoints, parallax, iluminação); importação `.tmj` cobre
   camadas de objetos? Editor CLI é suficiente para montar as fases 1–10 ou o
   fluxo é editar texto/Tiled?
8. **Entrada:** remapeamento teclado/gamepad persistido; combinações direcionais
   (cima+ataque etc.); dead zones; mouse é usado em menus?

**Importantes, não bloqueantes do Marco 0**

9. **Resolução/renderização:** resolução interna, escalonamento de janela,
   letterbox, taxa de renderização vs. simulação 120 Hz, VSync.
10. **Áudio:** disparo de SFX por evento, ducking/mixagem por categoria, loop de
    BGM `.ogg`, volume por categoria nas configurações.
11. **Localização:** existe mecanismo de chaves de texto ou é camada do jogo?
12. **Acessibilidade:** redução de screen shake/flash, contraste, tamanho de fonte.
13. **Estrutura do jogo no repo:** módulo em `modules/`, app em `apps/` ou repo
    separado sobre `umbra_engine`; convenções C++23 e de nomes do projeto;
    como os checks do jogo entram em `umbra_tests`/CI.
14. **Arena persistente do hot-reload:** o dossiê diz "64 B" — confirmar unidade e
    limites reais do estado que sobrevive ao reload.
15. **Mobile:** existe qualquer plano/branch de port (Android/iOS, toque) ou o
    alvo é desktop em definitivo? Decisão do Alexsandro/Blvckbirdie, registrada.
16. **Licença/uso:** MIT segundo o dossiê — confirmar se o Blood Song pode
    distribuir builds com o motor e em que termos o conteúdo do jogo fica.

## 13. O que morre — lista fechada (para não ressuscitar em prompt)

- Godot 4 e GDScript como alvo; editor do Godot como ferramenta de produção.
- `.tscn`, `.tres`, `project.godot`, Input Map, Autoloads, `Resource`/`class_name`/`@export`, caminhos `res://`.
- `csv_para_tres.py` como destino de dados (a lógica migra para o sucessor).
- Exports Android/iOS, controles de toque, botões virtuais e critérios de aceite mobile — suspensos até plano de port aprovado (especificações arquivadas, não apagadas).
- Prompt 00 de bootstrap de projeto vazio; tarefa 1 do 02 §9 ("criar projeto").
- Metas "60 fps / 1920×1080 responsivo" como régua (substituídas após o Marco 0).
- Disputa D-06 (CSV × `.tres`) e as três árvores de pastas de D-05.
- SFX/BGM procedurais do motor como áudio final (são placeholder).
- Campanha de exemplo do motor (3 salas, Ashen Sovereign) como conteúdo do Blood Song.

## 14. Próximos passos sugeridos (nesta ordem)

1. Garantir acesso ao repo privado e executar o **Marco 0 — prova do motor**,
   respondendo a seção 12 com evidência (build, `ctest`, protótipo mínimo).
2. Decidir onde o Blood Song vive na árvore (seção 10) e o destino mobile (item 15).
3. Reescrever, nesta ordem: régua no `00` do M e no `01` deles → modelo de prompt
   (M `05`) → especificação de programação (sucessor do `02` deles) → M1 (árvore e
   índice do pacote) → M2 + ferramentas (novo conversor, validador atualizado).
4. Limpar referências a Godot/mobile no `03`, `04`, `05` deles e no M3, sem tocar
   nos números nem no desenho.
5. Só então liberar prompts do Marco 1 em diante ao Antigravity.
