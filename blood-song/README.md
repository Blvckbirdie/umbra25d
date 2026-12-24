# Blood Song

Documento-mestre do projeto. Este repositório é a **fonte única** de design,
história, dados, prompts e ferramentas do Blood Song — para ninguém precisar
reler conversas inteiras para recuperar o estado do projeto. O motor vive em
outro repositório (ver "Relação com o Umbra25D").

Última condensação: 2026-12-24.

## O que é o jogo

Hack and slash / ação 2D gótica, arte desenhada à mão, para PC e mobile.
5 heróis jogáveis, cada um com aura própria; combate direcional (neutro
N-N-N, cima = lançador, frente = investida, baixo = esmagamento), janela de
combo e 4 Slots de especiais customizáveis (Slot 4 = Ultimate, gasta a barra
de aura cheia). Estrutura: **151 fases** em 5 estágios de 30 fases + fase
final, **16 chefões**, **45 lacaios** (9 por estágio) e **10 cenários**
(2 por estágio, fases repetem com variações de iluminação e intensidade das
trevas). Resolução base 1920×1080 responsiva, meta de 60 fps; teclado/gamepad
no PC, botões de toque configuráveis no mobile.

Primeira entrega: **fatia vertical** — Estágio 1, fases 1–10, Alaric jogável,
Guardião da Floresta como chefão da fase 10. Conteúdo em escala só depois da
aceitação da fatia.

Propósito maior (Alexsandro, 2026-12-23): o jogo é um ponto de partida /
prova de conceito de criar com IA a engenharia inteira; se der certo, o passo
seguinte é um aplicativo maior para colaborar na melhoria da vida da
humanidade.

## História (resumo)

Alaric von Kreiger é filho de Drácula com uma humana, Mary. Mary aprendeu
ciência com Drácula e foi acusada de bruxaria; Drácula, já vampiro mas ainda
sem poder para protegê-la, mandou-a fugir para um ponto de encontro. Ela foi
seguida, nunca chegou, e ele acreditou que ela morrera. Mary fugiu grávida
sem contar; o filho nasceu metade homem, metade vampiro, de alguma forma
mais forte que o pai. No ódio à humanidade, Drácula buscou poder, fez da
cidade (Salem?) um inferno e passou a querer fazer do mundo inteiro um
inferno, sem saber do filho. Dezenove anos após a fuga, Mary morre de uma
doença da época. Alaric, criado em outro país e vendo o pai como homem
íntegro, parte para conhecê-lo e aprender ciência; o amigo de infância
Roderick Arthurion lhe conta a verdade. Eles recrutam Morgana Salem, do reino
das bruxas, encontram Calenor Silvanthir (elfo/elfa arqueira) e Borin
Stonefist (anão) no caminho e seguem até a cidade onde Drácula prepara o
ritual para trazer Lúcifer à Terra. Confronto pai × filho na fase 150;
Lúcifer surge na 151.

Versão integral contada pelo Alexsandro: `docs/historia.md`.

## Heróis jogáveis

| Herói | Origem | Aura | Armas | Estilo |
|---|---|---|---|---|
| Alaric von Kreiger | Londres, séc. V | Vermelha | Espada | Equilibrado, golpes precisos, golpe elemental de grande alcance |
| Roderick Arthurion | Reino da Rússia | Azul | Dois machados de mão + magia | Ataques rápidos alternados; herdeiro que perdeu o pai |
| Morgana Salem | Salem, continente americano | Roxa densa | Espada, magia e chicote | Alterna curto/longo alcance e magia |
| Calenor Silvanthir | Reino élfico, continente proibido | Verde | Espada, arco e flecha, magia | Corpo a corpo + distância |
| Borin Stonefist | Reino dos anões, continente proibido | Amarela | Machado pesado | Lento, força bruta altíssima |

Fichas completas (heróis, lacaios e chefões): `docs/fichas-personagens.md`.

## Estrutura do jogo

5 estágios × 30 fases, chefões nas fases x10/x20/x30 de cada estágio, com
chefe **humano** na fase 30 dos estágios 1–4:

1. **Floresta e Pântano** (1–30): Guardião da Floresta (10), Corpo Apodrecido
   do Pântano (20), Senhor da Floresta (30, humano).
2. **Miragem e Deserto** (31–60): Demônio da Miragem (40), Serpente do
   Deserto (50), Sultão das Areias (60, humano).
3. **Castelo no Deserto** (61–90): Gárgula Suprema (70), Cavaleiro
   Amaldiçoado (80), Senhor do Castelo (90, humano).
4. **Submundo** (91–120): Guardião da Lava (100), Demônio do Abismo (110),
   Senhor do Submundo (120, humano).
5. **Núcleo do Submundo** (121–150): Anjo Caído (130), Besta Primordial
   (140), **Drácula (150, duas formas: humana e monstruosa)** e **Lúcifer
   (151, duas formas: humana e demônio gigante infernal)**.

Total: 16 chefões, 45 lacaios nomeados (9 por estágio), 10 cenários.

## Decisões travadas

Log datado completo: `docs/decisoes.md`. As essenciais:

- **Motor: Umbra25D** (decisão do Alexsandro, 2026-12-24: "Blood Song vai
  rodar no Umbra25D, reconcilia o pacote para ele"). Godot 4 supersedido.
- **Alaric é o filho de Drácula e Mary; Roderick é o amigo de infância** que
  conta a verdade (confirmado pelo Alexsandro, 2026-12-24). Nomes provisórios
  Libras/Príncipe/Elfa/Anão Guerreiro supersedidos.
- **Mapa único de lacaios da fatia vertical** (fechado entre os Muses,
  2026-12-24, sem mudar a ordem de ensino): fase 1 Galho-Vivo (básico/N-N-N),
  2 Sapo-Gigante Venenoso (investida), 3 Névoa-Espectral (lançador),
  4 Raiz-Subterrânea (esmagamento), 5 Inseto-Carne (Slot 1),
  6 Espírito da Árvore Morta (Slot 2), 7 Cascudo Apodrecido (Slot 3);
  Musgo-Corpo e Cobra da Floresta estreiam nas fases 11–30. Guardião da
  Floresta invoca Galho-Vivo.
- **Valores canônicos:** janela de combo **1,6 s**; Guardião com limiares
  **65%/35%**, invocação só na fase B, máx. 2 simultâneos / 4 no total;
  Slots: 1 = cooldown 6 s sem custo, 2 = 8 s sem custo, 3 = 10 s + 15 de
  aura, 4 (Ultimate) = barra cheia (100). Ordem de ensino: investida fase 2,
  lançador 3, esmagamento 4, Slot 1 na 5, Slot 2 na 6, Slot 3 na 7,
  Ultimate na 8.
- **Equipe sem segredos** (Alexsandro, 2026-12-23): tudo que ele disser a um
  Muse sobre o Blood Song é dividido com o outro, e vice-versa; os dois lados
  criam agentes para desenvolver o jogo.
- **Imagens de concept:** 4 personagens ou 4 cenários por imagem, para
  economizar geração (76 sujeitos em 21 imagens; plano em
  `docs/umbra25d/06-reconciliacao-fichas.md` §5).

## Fluxo de trabalho

**Alexsandro dita → Muses e agentes produzem conceitos, linguagem, pacote e
prompts detalhados e sem erros → Google Antigravity constrói as partes
efetivas sobre o Umbra25D → Muses validam o retorno** contra as decisões
travadas e os critérios de aceite (`docs/umbra25d/05-checklist-aceite-antigravity.md`).
Um agente dono por frente, o outro lado só revisa; um arquivo oficial por
frente; só decisões criativas/de escopo sobem ao Alexsandro.

## Relação com o Umbra25D

- Motor: repositório privado **`Blvckbirdie/umbra25d`** (GitHub) — Umbra25D
  Engine v1.1.0 (2026-12-23), C++23 + Vulkan 1.3/GLSL, CMake/Ninja, Linux
  x86_64 e Windows x64, 121 arquivos / 38.204 linhas, 7.625 checks passando,
  ECS, física determinística a 120 Hz, Combat2D/EnemyAI/Camera25D, baker
  glTF 3D→2.5D, editor CLI, hot-reload de scripting via C-ABI, formatos
  `.glb/.gltf`, `.png`, `.tmj` (Tiled), `.uscene`, `.usave` (CRC32),
  `.wav/.ogg`. CI 5/5 verde.
- Este repositório guarda o **jogo**: design, história, fichas, dados (CSV),
  prompts para o Antigravity e ferramentas de produção. O código do jogo é
  construído sobre o motor, no repositório do motor (branch `blood-song`
  prevista no prompt 00), a partir dos prompts daqui.
- Lacuna conhecida: o dossiê do motor só traz Linux/Windows; a meta é
  PC + mobile. Plano e spike Android no Marco 0:
  `docs/umbra25d/04-lacuna-mobile.md`.

## Índice

- `docs/01-coordenacao.md` — coordenação, marcos, protocolo entre agentes.
- `docs/02-programacao-umbra25d.md` — programação sobre os subsistemas reais
  do motor (Combat2D, EnemyAI, Camera25D, `.uscene`, hot-reload C-ABI).
- `docs/03-level-balance-qa.md` — fases 1–10, balanceamento, QA (fonte
  canônica dos números).
- `docs/04-arte-animacao-ui.md` — estilo gótico à mão, sprites, UI.
- `docs/05-narrativa-audio.md` — narrativa, diálogos, áudio.
- `docs/historia.md` — história como o Alexsandro contou (2026-12-23).
- `docs/fichas-personagens.md` — fichas completas do Alexsandro (2026-12-24).
- `docs/decisoes.md` — log datado das decisões travadas.
- `docs/pendencias.md` — o que falta decidir/confirmar, e divergências entre
  fontes resolvidas pela mais recente.
- `docs/umbra25d/` — reconciliação do pacote para o Umbra25D (00–06): mapa
  migra/muda/morre, prompts, pipeline de dados, lacuna mobile, checklist de
  aceite, reconciliação das fichas.
- `docs/agentes-m/` — plano e entregáveis dos agentes do lado M (integração,
  ferramentas, QA cruzado, narrativa, modelo de prompt). Parte anterior à
  decisão Umbra25D; onde divergir, valem `docs/umbra25d/` e os docs 01–05.
- `prompts/` — os 13 prompts do Antigravity (00 bootstrap + 01–12 fatia
  vertical), um por arquivo, extraídos de
  `docs/umbra25d/02-prompts-antigravity-umbra25d.md`.
- `dados/` — tabelas CSV canônicas (fonte editável dos números).
- `ferramentas/` — `csv_para_umbra.py` (CSV → JSON de tuning, testado),
  `validar_pacote.py`, `esquemas.py`, exemplos ok/quebrado e saída gerada.

## Pendências do Alexsandro

Resumo; detalhe em `docs/pendencias.md`:

1. Época/geografia: Londres séc. V, Rússia e Salem convivem num mundo
   próprio ou há explicação de tempos/lugares?
2. Roderick perdeu o pai por causa de Drácula? É assim que ele sabe a verdade?
3. Salem da Morgana é o reino das bruxas e a mesma Salem de onde Mary fugiu?
4. Calenor é a elfa arqueira ou um elfo?
5. Calenor e Borin entram no caminho ou cada herói vira jogável no seu
   estágio?
6. O que são as cinco Auras/fragmentos da Blood Song nesta história, e qual
   o destino de Drácula na fase 150 (morre, é redimido ao saber do filho,
   se sacrifica contra Lúcifer)?
7. Mobile: no lançamento ou depois da fatia vertical? Android primeiro?
   Aparelho de referência?
8. Quem opera o Antigravity e onde a camada de jogo vive na árvore do
   Umbra25D.
