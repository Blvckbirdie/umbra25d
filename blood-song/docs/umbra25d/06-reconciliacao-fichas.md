# Blood Song — Reconciliação das fichas do Alexsandro (2026-12-24)

Fonte primária: `fichas-personagens-alexsandro.md` (documento enviado pelo
Alexsandro em 2026-12-24) + `historia-blood-song.md` (história contada por
ele em 2026-12-23). Pacote reconciliado: `files/umbra25d/00–05` e
entregáveis do outro lado em `shared/` (versões vigentes:
`01-coordenacao-antigravity-f11ab04d.md`, `02-programacao-umbra25d.md`,
`03-level-balance-qa-e0b7cf99.md`, `04-arte-animacao-ui-b46b82ea.md`,
`05-narrativa-audio-2ea786a2.md`, mais `herois.csv`, `inimigos.csv`,
`chefoes.csv`, `fases.csv`, `balanceamento.csv`).

**Decisões travadas pelo Alexsandro nesta reconciliação:**

- **Alaric von Kreiger é o filho de Drácula e Mary** (protagonista).
- **Roderick Arthurion é o amigo de infância** que conta a verdade a ele.

Não são perguntas abertas. O que continua aberto está marcado
**[DECISÃO DO ALEXSANDRO]**; o resto é correção de produção da equipe.

Resumo do impacto: as fichas **confirmam** a espinha do pacote (5 heróis
com as mesmas auras/armas, 151 fases, 16 chefões com Drácula na 150 e
Lúcifer na 151, Guardião da Floresta na 10, 10 cenários) e **supersedem**
três coisas: nomes provisórios dos heróis, a contagem de lacaios
(**45, 9 por estágio**, não 35/7) e os nomes/conceitos de 9 chefões e dos
7 lacaios do Estágio 1. Nenhum número canônico (combo 1,6 s; Slots
6 s/0, 8 s/0, 10 s/15, Ultimate 100; Guardião 65/35%) é alterado pelas
fichas.

---

## 1. Mapa de nomes provisórios → nomes reais

### 1.1 Heróis (correspondência inequívoca por aura + arma)

| Provisório | Real | Aura | Arma | ID atual → ID proposto |
|---|---|---|---|---|
| Libras | **Alaric von Kreiger** | vermelha | espada | `libras` → `alaric_von_kreiger` |
| Príncipe | **Roderick Arthurion** | azul | dois machados + magia | `principe` → `roderick_arthurion` |
| Morgana | **Morgana Salem** | roxa densa | espada, magia, chicote | `morgana` → `morgana_salem` |
| Elfa | **Calenor Silvanthir** | verde | espada, arco, magia | `elfa` → `calenor_silvanthir` |
| Anão Guerreiro | **Borin Stonefist** | amarela | machado pesado | `anao_guerreiro` → `borin_stonefist` |

Detalhes novos que entram nas fichas de dados/arte/narrativa: origens
(Londres séc. V; Rússia; Salem, continente americano; continente proibido
— reino élfico; continente proibido — reino dos anões), estilos (Alaric
equilibrado com golpe elemental de grande alcance; Roderick rápido
alternando machados; Morgana alterna alcances; Calenor mistura corpo a
corpo e distância; Borin lento, força bruta altíssima) e personalidades.
Os atributos 0–10 e hex de aura já nos CSVs continuam válidos como
ponto de partida (vieram do PDF/entregável 04, não foram contraditos);
HP/velocidade dos 4 não jogáveis seguem pendentes.

### 1.2 Impacto por frente

- **Dados:** `herois.csv` (id, nome, + colunas origem/estilo/
  personalidade), `balanceamento.csv` (categorias `libras` e
  `golpes_libras` → `alaric_von_kreiger`/`golpes_alaric`; ids
  `libras_*` → `alaric_*`), `fases.csv` e `inimigos.csv`/`chefoes.csv`
  (ver §2–3). Como ainda não há código do jogo no repositório, migrar os
  IDs agora é barato; manter tabela de aliases provisório→real no
  pipeline para o validador apontar referências velhas em vez de
  quebrá-las em silêncio. Regenerar os JSON de exemplo de
  `ferramentas/exemplos-saida-ok/` e rodar o validador (a troca de IDs é
  exatamente o tipo de erro REF que ele já detecta).
- **Prompts Antigravity (`02-prompts-antigravity-umbra25d.md`):** prompts
  03/04 mudam de nome/ID (`03-libras_movimento` →
  `03-alaric_movimento`), seleção de herói do prompt de menus passa a
  listar Alaric liberado e Roderick/Morgana Salem/Calenor/Borin
  bloqueados, e toda menção a Libras/Príncipe/Elfa/Anão Guerreiro vira o
  nome real. Nenhuma mecânica muda.
- **Arte (`04-arte-animacao-ui-b46b82ea.md`):** pastas/arquivos de herói
  renomeados (`assets/heroes/alaric_von_kreiger/…`), concept sheets com
  origem/personalidade como direção de design (ex.: olhar frio e fardo
  silencioso do Alaric; aura roxa **densa** da Morgana — ajustar o hex/
  densidade de VFX se o roxo atual parecer leve). O concept do Alaric +
  Guardião continua travando o padrão visual.
- **Narrativa (`05-narrativa-audio-2ea786a2.md`):** vozes e diálogos das
  fases 1–10 trocam Libras→Alaric; a ficha de voz do "Príncipe" vira
  Roderick (herdeiro que perdeu o pai, raiva contida) etc. A fusão com a
  história do Alexsandro avança muito (§4), mas diálogos que assumem
  "herdeiro da Aura Vermelha recompondo a canção" continuam dependendo da
  decisão sobre fragmentos/auras.

---

## 2. Fatia vertical (fases 1–10) com os 9 lacaios do Estágio 1

**Confirmado pelas fichas:** Estágio 1 é Floresta e Pântano, fases 1–30,
e o **Guardião da Floresta é o chefão da fase 10** — a fatia vertical
está de pé. O que muda é o elenco de lacaios: os 7 inventados no pacote
(Lobo de Raízes, Corvo do Pântano, Vulto da Floresta, Ogro de Lama,
Espírito da Névoa, Sapo Venenoso, Druida Corrompido) **não existem nas
fichas** e são substituídos pelos 9 reais: Galho-Vivo, Raiz-Subterrânea,
Musgo-Corpo, Névoa-Espectral, Sapo-Gigante Venenoso, Inseto-Carne,
Cascudo Apodrecido, Cobra da Floresta, Espírito da Árvore Morta.

### 2.1 Recomendação: preservar a ordem de ensino, 7 estreiam na fatia, 2 nas fases 11–30

A ordem canônica de ensino (fase 1 N-N-N, 2 investida, 3 lançador,
4 esmagamento, 5 Slot 1, 6 Slot 2, 7 Slot 3, 8 Ultimate, 9 exame,
10 Guardião) **não muda**. Cada fase continua apresentando **um** lacaio
novo, escolhido pelo traço da ficha que melhor ensina a mecânica da fase:

| Fase | Ensina | Lacaio novo (ficha) | Papel herdado do pacote | Números de partida* |
|---|---|---|---|---|
| 1 | movimento, pulo, esquiva, N-N-N | **Galho-Vivo** (galhos retorcidos, golpes rápidos de ramo) | corpo a corpo básico (ex-Lobo) | HP 32 (1º com 24, tutorial), dano 8/10 |
| 2 | investida (frente) | **Sapo-Gigante Venenoso** (salta e cospe veneno) | pressão à distância (ex-Corvo) — fechar distância com a investida | HP 24, projétil de veneno 7 |
| 3 | lançador (cima) | **Névoa-Espectral** (quase invisível, ataca de surpresa) | rápido de passagem (ex-Vulto) | HP 28, passagem 9, vulnerável 1,2 s |
| 4 | esmagamento (baixo) | **Raiz-Subterrânea** (surge do solo e agarra os pés) | perigo de área no chão (ex-Sapo explosivo) — esmagar quebra a raiz | HP 20, prisão/dano a definir sobre a base 12 |
| 5 | Slot 1 (área ao redor) | **Inseto-Carne** (enxame que ataca em grupo) | controle de grupo — o Slot 1 giratório limpa o enxame | HP baixo por inseto, dano em grupo a definir |
| 6 | Slot 2 + prioridade de alvo | **Espírito da Árvore Morta** (alma presa na árvore) | suporte/controlador (ex-Druida/Espírito da Névoa) — alvo prioritário | HP 56, efeito de suporte a definir |
| 7 | Slot 3 (projétil) | **Cascudo Apodrecido** (casca grossa, golpe de impacto) | tanque (ex-Ogro) — projétil seguro contra a casca | HP 110, impacto 16, conta 2 vagas |
| 8 | Ultimate | — nenhum novo | exame parcial com os 7 | — |
| 9 | exame completo | — nenhum novo | combinações dos 7 | — |
| 10 | chefão | **Guardião da Floresta** | confirmado; HP 650, limiares 65/35% | invocação na fase B: ver abaixo |

\* Números herdados dos arquétipos do `03`/`inimigos.csv` apenas como
ponto de partida de balanceamento — **não são canônicos** até playtest.
Traços novos (prisão da raiz, enxame, suporte do Espírito) precisam de
ficha mecânica própria no `03` antes de virarem dado.

**Estreiam depois da fatia (fases 11–30), sem inchar o tutorial:**

- **Musgo-Corpo** (lento, resistente) — variante resistente, estreia
  sugerida nas fases 11–13, preparando o Corpo Apodrecido do Pântano (20).
- **Cobra da Floresta** (esconde-se entre raízes) — emboscada baixa,
  estreia sugerida nas fases 14–16, preparando o Senhor da Floresta (30).

Alternativa considerada e **não recomendada**: estrear os 9 dentro das
fases 1–10 com duas estreias nas fases 4 e 7. Dilui o ensino (duas
novidades + mecânica nova na mesma fase), aumenta arte/balanceamento da
fatia em ~29% e quebra a regra "um lacaio novo por fase" que sustenta a
curva. Se o Alexsandro preferir os 9 na fatia, é decisão dele
**[DECISÃO DO ALEXSANDRO]** — a recomendação da equipe é 7 + 2.

### 2.2 Consequências diretas na fatia

- **Invocação do Guardião:** o pacote manda invocar Lobos de Raízes
  (fase B, ≤2 ativos, ≤4 total). Lobo não existe nas fichas; a invocação
  passa a ser de **Galho-Vivo** (galhos do próprio Guardião — leitura
  visual imediata), mantendo limites e janelas. Atualizar `03`, `chefoes.csv`,
  prompt 09, checklist de aceite e a animação "invocação de lobos" do `04`.
- **Encontros das fases 1–9** (`fases.csv`, `03` §3, prompt 08): trocar
  composições nome a nome pela tabela acima, mantendo totais, tetos de
  ativos (4; tanque = 2 vagas) e checkpoints. Nomes de fase que citam o
  elenco velho precisam de novo título: "Asas sobre o Brejo" (era o
  Corvo), "O Vulto entre as Árvores", "O Druida Corrompido", "O Peso da
  Lama" (era o Ogro) — títulos novos são trabalho de narrativa, não do
  Alexsandro.
- **Diálogos 1–10** (`05`): falas sobre Lobo/Corvo/Vulto/Druida são
  reescritas para o elenco novo; a ordem de ensino dos diálogos já está
  remapeada e não muda.
- **Arte da fatia** (`04` §3): lista fechada passa a ser Alaric + 7
  lacaios acima + Guardião + kit floresta/pântano. Silhuetas: enxame
  (Inseto-Carne) e raiz que emerge são os dois casos novos de leitura —
  validar em tamanho de gameplay antes de animar.
- **Áudio:** sinais sonoros de telegrafia trocam de dono (rosno do Lobo →
  estalo de galho do Galho-Vivo; inflar do Sapo continua, agora na fase 2;
  feixe de cura do Druida → efeito do Espírito, a definir).

---

## 3. Divergências com o pacote atual e correções por arquivo

### 3.1 Lacaios: 45 (9/estágio), não 35 (7/estágio)

As fichas nomeiam 9 lacaios por estágio × 5 = **45**. O pacote dizia 35
("no mínimo 7 por estágio" no `01` — a redação com "no mínimo" absorve a
mudança sem contradição formal, mas todos os totais e marcos que assumem
7 precisam subir). Só o Estágio 1 tinha lacaios nomeados no pacote (os 7
substituídos no §2); os Estágios 2–5 ganham elenco nomeado pela primeira
vez — não é renomeação, é preenchimento: cada um dos 36 precisa de
arquétipo, ficha mecânica, números e arte. Marcos: P-01 do `01`
("7 inimigos de cada estágio… 28 inimigos") vira 9 por estágio / 36
novos; risco de volume de arte do `01` sobe de 35 para 45 inimigos.

### 3.2 Chefões: estrutura confirmada, 9 renomeados/reconceituados

Confirmados sem mudança: Guardião da Floresta (10), Corpo Apodrecido do
Pântano (20), Senhor da Floresta (30, humano) e **Lúcifer (151, duas
formas)**. O padrão x10/x20/x30 com **comandante humano na fase 30 dos
Estágios 1–4** confirma o desenho do pacote. Mudanças:

| Fase | Pacote atual | Fichas do Alexsandro | Mecânica do pacote aproveita? |
|---|---|---|---|
| 40 | Duplo da Miragem | **Demônio da Miragem** | Sim — cópias/ilusões combinam |
| 50 | Serpente das Dunas | **Serpente do Deserto** | Sim — só renomeia |
| 60 | Sultão… era Vizir do Deserto | **Sultão das Areias** (humano) | Sim — comandante humano, 3 fases |
| 70 | Gárgula do Castelo | **Gárgula Suprema** | Sim — só renomeia/porte |
| 80 | Sentinela Enferrujado | **Cavaleiro Amaldiçoado** | Parcial — escudo/armadura que rompe cabe num cavaleiro; revisar |
| 90 | Castelão das Areias | **Senhor do Castelo** (humano) | Parcial — parede de areia/cura era do conceito "areias"; revisar |
| 100 | Chefe Imp das Brasas | **Guardião da Lava** (rocha derretida gigante) | **Não** — imp ágil que convoca imps ≠ gigante de rocha; refazer ficha |
| 110 | Golem de Lava | **Demônio do Abismo** | **Não** — golem de lava ≠ demônio das profundezas; refazer ficha |
| 120 | Guardião da Pira | **Senhor do Submundo** (humano) | Parcial — comandante humano de espada ígnea cabe; revisar |
| 130 | Sombra do Vazio | **Anjo Caído** | **Não** — sombra/núcleo ≠ anjo corrompido; refazer ficha |
| 140 | Cavaleiro Revenante | **Besta Primordial** | **Não** — cavaleiro espectral ≠ criatura ancestral; refazer ficha |
| 150 | Soberano das Trevas | **Drácula** (duas formas: humana e monstruosa) | Sim — as 2 formas e a transição a 50% encaixam; a fraqueza "cinco auras" depende da decisão de fragmentos |

Ou seja: a fusão proposta antes ("Drácula = Soberano da fase 150") está
**confirmada pelas fichas** — Drácula é o chefão da 150 e Lúcifer o da
151, exatamente como a história pede. Quatro chefões (100, 110, 130, 140)
precisam de ficha mecânica nova; três (80, 90, 120) de revisão; os demais
são renomeação. HP da maioria segue pendente como já estava.

### 3.3 Cenários: 10 confirmados (2 por estágio)

As fichas confirmam o que o pacote já assumia no risco de arte do `01`
("10 cenários"): cada estágio tem dois cenários distintos e as 150 fases
os reutilizam com variações de iluminação e intensidade das trevas.
Falta nomear os pares e registrar em dado. Proposta de trabalho
(nomes de produção, não cânone do Alexsandro):

| Estágio | Cenário A | Cenário B |
|---|---|---|
| 1 Floresta e Pântano | floresta densa | pântano |
| 2 Miragem e Deserto | deserto de miragem | ruínas do deserto |
| 3 Castelo no Deserto | exterior/muralhas | interior do castelo |
| 4 Submundo | campos de lava | cavernas de cinzas |
| 5 Núcleo do Submundo | núcleo externo | trono/abismo (151) |

Correção de dados: `fases.csv` ganha `cenario_id` +
`variante_iluminacao`/`intensidade_trevas`, para a variação ser dado e
não 150 fundos únicos. O kit modular do `04` passa a ser orçado como
10 kits (2 por estágio), não 5 temas genéricos — o `04` já lista paleta
por estágio; falta a segunda paleta/variação de cada um.

### 3.4 Correções por arquivo (checklist da equipe)

- **`01-coordenacao-antigravity-f11ab04d.md`:** 35→45 lacaios (9/estágio);
  Libras→Alaric; marco P-01 (36 inimigos novos, 8 cenários novos — os 2
  do Estágio 1 já nascem na fatia/Estágio 1); critério de aceite "35
  inimigos, 7 por estágio" → 45/9; risco de arte 35→45; nomes de chefões
  da tabela de marcos.
- **`02-programacao-umbra25d.md` + `02-prompts-antigravity-umbra25d.md`:**
  IDs/nomes de heróis e lacaios do Estágio 1; prompt 06 passa a listar os
  7 da fatia com os papéis do §2.1; prompt 08 com encontros renomeados;
  prompt 09 invocação de Galho-Vivo; seleção de herói com nomes reais.
  Nenhuma mudança de subsistema do motor.
- **`03-level-balance-qa-e0b7cf99.md`:** elenco e fichas do §2.1 (incl.
  mecânicas novas de Raiz/Inseto/Espírito), encontros 1–9, títulos de
  fase, tabela de números renomeada, aceite "sete inimigos" → "sete da
  fatia, de nove do estágio"; fichas novas dos chefões 100/110/130/140 e
  revisão de 80/90/120; recomendação final "sete papéis por estágio" →
  nove lacaios com papéis próprios.
- **`04-arte-animacao-ui-b46b82ea.md`:** 35→45; lista fechada da fatia
  (§2.2); pastas/IDs novos; 10 kits de cenário com pares nomeados;
  concept sheets dos 5 heróis com origem/personalidade; plano de imagens
  4-por-imagem (§5).
- **`05-narrativa-audio-2ea786a2.md`:** nomes/vozes dos heróis; diálogos
  1–10 com elenco novo; Drácula confirmado na 150 (substituir Soberano
  das Trevas); comandantes humanos 30/60/90/120 ganham nome das fichas;
  pendências narrativas do §4 marcadas, sem reescrever o cânone de
  fragmentos antes da decisão.
- **CSVs:** `herois.csv` (IDs, nomes, origem/estilo/personalidade),
  `inimigos.csv` (7 linhas do Estágio 1 substituídas + 2 novas marcadas
  estreia 11–30; 36 linhas novas dos Estágios 2–5 como `pendente` até
  terem números), `chefoes.csv` (renomeações da tabela §3.2, mecânicas
  revistas), `fases.csv` (encontros, títulos, `cenario_id`/variações),
  `balanceamento.csv` (categorias/ids `libras_*` → `alaric_*`).
- **`umbra25d/00–05`:** registrar esta reconciliação no índice (00),
  atualizar contagens/nomes no mapa (01), prompts (02), exemplos do
  pipeline (03) e checklist (05: ordem de ensino com elenco novo,
  invocação de Galho-Vivo). O plano mobile (04) não é afetado.

---

## 4. Leitura narrativa: fichas × história

**Travado pelo Alexsandro:** Alaric é o filho de Drácula e Mary;
Roderick é o amigo de infância que lhe conta a verdade. Com isso, o
elenco fecha com a jornada contada: Alaric (filho) + Roderick (amigo dos
dois machados) recrutam Morgana e encontram Calenor (elfo/elfa arqueiro)
e Borin (anão) no caminho até Drácula (150) e Lúcifer (151). Os
comandantes humanos das fases 30/60/90/120 passam a ser, na leitura
natural, tenentes do regime de Drácula — mas isso é inferência da
equipe, não palavra do Alexsandro.

Tensões que as fichas criam com a história — **só o Alexsandro decide**,
a equipe não decide por ele:

1. **Geografia e época do Alaric.** A ficha diz "Londres, século V"; a
   história diz que o filho foi criado "em outro país", longe de Salem,
   e parte em busca do pai 19 anos depois da fuga. Londres como país do
   exílio encaixa — mas século V é muito antes de Salem (cidade americana
   dos julgamentos de bruxas, séc. XVII) e da Morgana "Salem, continente
   americano". É um mundo próprio sem compromisso com a nossa cronologia,
   ou as origens são de épocas diferentes porque os heróis vêm de tempos/
   lugares distintos e se encontram fora do tempo comum?
   **[DECISÃO DO ALEXSANDRO]**
2. **Roderick, herdeiro da Rússia que perdeu o pai.** Como um herdeiro do
   trono russo é amigo de infância do Alaric criado em Londres — e como
   ele conhece a verdade sobre Drácula e Mary? (A corte dele investigou?
   O pai dele morreu por causa de Drácula — o que daria ao Roderick
   motivo próprio de vingança e explicaria a "raiva contida"?) A ficha
   sugere, mas não afirma. **[DECISÃO DO ALEXSANDRO]**
3. **Morgana Salem × reino das bruxas × cidade de Salem.** Na história,
   Morgana vem de "outro reino, um reino de bruxas"; na ficha, é de
   "Salem, continente americano" e carrega Salem no nome. Salem é o reino
   das bruxas? É a mesma Salem de onde Mary fugiu — e Morgana sabe
   segredos ("conhece segredos que ninguém mais sabe") justamente sobre
   Mary/Drácula? **[DECISÃO DO ALEXSANDRO]**
4. **Calenor Silvanthir — gênero e papel.** A história fala "a Elfa
   arqueira"; a ficha traz Calenor com personalidade "**Serena**, mas
   alerta" (adjetivo no feminino). Calenor é a elfa arqueira (nome
   élfico, gênero feminino), ou um elfo, e a história se ajusta? Isso
   muda arte, voz e diálogos. **[DECISÃO DO ALEXSANDRO]**
5. **Borin Stonefist** encaixa sem tensão (anão, machado pesado, força
   bruta, veterano). Só falta onde ele e Calenor entram na jornada —
   "no caminho", como na história, ou cada um no seu estágio (continente
   proibido sugere encontro tardio)? Isso afeta quando cada herói vira
   jogável. **[DECISÃO DO ALEXSANDRO]**
6. **Auras e fragmentos da Blood Song.** As fichas confirmam as cinco
   auras e cores, mas não dizem o que elas são na história do filho de
   Drácula: herança de sangue? A "canção" é o ritual, a chave do ritual
   ou o selo contra Lúcifer? Sem isso, abertura e diálogos do `05`
   continuam provisórios. **[DECISÃO DO ALEXSANDRO]** (já estava aberta
   desde a fusão proposta; as fichas não a fecham.)
7. **Destino de Drácula na 150** — morre, é redimido ao saber do filho,
   se sacrifica contra Lúcifer na 151? As fichas só confirmam as duas
   formas. **[DECISÃO DO ALEXSANDRO]** (também já estava aberta.)
8. **Por que Alaric é mais forte que o pai** (sangue de vampiro + ciência
   da mãe?) e o nome Mary/Salem definitivos — seguem abertos como na
   história. **[DECISÃO DO ALEXSANDRO]**

O que **não** precisa esperar essas respostas: renomeações, dados,
prompts, fatia vertical e plano de imagens andam já; só abertura,
diálogos de recrutamento e desfecho ficam marcados como provisórios.

---

## 5. Plano de imagens 4-por-imagem (observação do Alexsandro)

Regra dele: economizar geração com **4 personagens por imagem** (2 em
cima, 2 embaixo) e **4 cenários por imagem**. Inventário completo:
5 heróis + 45 lacaios + 16 chefões (18 formas: Drácula ×2, Lúcifer ×2)
+ 10 cenários = **76 sujeitos**.

### 5.1 Agrupamento recomendado: por estágio (fecha exato)

Por estágio são 9 lacaios + 3 chefões = 12 sujeitos = **3 imagens de 4**
sem sobra. O Estágio 5 tem 9 + 6 formas (Anjo Caído, Besta Primordial,
Drácula humana/monstruosa, Lúcifer humano/demônio) = 15 → 4 imagens
(4+4+4+3, completando com Alaric em escala de referência na última —
útil para comparar porte do Lúcifer gigante).

| Lote | Conteúdo | Imagens |
|---|---|---|
| Heróis | 5 heróis (4 + 1; a 2ª imagem repete Alaric como escala ao lado de Borin/Calenor) | 2 |
| Estágio 1 | 9 lacaios + Guardião, Corpo Apodrecido, Senhor da Floresta | 3 |
| Estágio 2 | 9 lacaios + Demônio da Miragem, Serpente do Deserto, Sultão das Areias | 3 |
| Estágio 3 | 9 lacaios + Gárgula Suprema, Cavaleiro Amaldiçoado, Senhor do Castelo | 3 |
| Estágio 4 | 9 lacaios + Guardião da Lava, Demônio do Abismo, Senhor do Submundo | 3 |
| Estágio 5 | 9 lacaios + Anjo Caído, Besta Primordial, Drácula ×2, Lúcifer ×2 | 4 |
| Cenários | 10 cenários (4 + 4 + 2; pares do mesmo estágio na mesma imagem quando possível) | 3 |
| **Total** | | **21 imagens** |

Contra 76 gerações individuais: economia de ~72%, como ele pediu.

### 5.2 Ordem de produção (não gerar tudo de uma vez)

1. **Trava de estilo (2 imagens):** heróis (imagem 1: Alaric, Roderick,
   Morgana, Calenor) + Estágio 1 imagem 1 (Galho-Vivo, Sapo-Gigante,
   Névoa-Espectral, Raiz-Subterrânea). Aprovação do Alexsandro aqui trava
   traço, paleta e leitura de aura para todo o resto.
2. **Fatia vertical (3 imagens):** resto do Estágio 1 (Inseto-Carne,
   Espírito da Árvore Morta, Cascudo, Musgo-Corpo / Cobra, Guardião,
   Corpo Apodrecido, Senhor da Floresta) + cenários floresta/pântano
   (1 imagem com os 2 + 2 variações de trevas).
3. **Restante por estágio** (Estágios 2–5 + cenários), só depois da fatia
   aprovada — mesmo princípio de "conteúdo em escala só após aceite".

### 5.3 Especificação de cada imagem (para recorte e consistência)

- Grade 2×2 com quadrantes separados e fundo neutro uniforme; um
  personagem por quadrante, corpo inteiro, sem sobreposição nem corte.
- Mesma direção de luz, mesmo traço gótico desenhado à mão e mesma
  escala relativa dentro da imagem (chefões visivelmente maiores que
  lacaios; Borin mais baixo e largo que Alaric).
- Aura na cor da ficha como halo/contorno (vermelha, azul, roxa densa,
  verde, amarela) só nos heróis; lacaios/chefões sem aura de herói.
- Sem texto dentro da imagem (nomes vão no nome do arquivo e numa folha
  de índice); pose neutra de concept, arma visível.
- Cenários: 4 painéis largos (2×2), sem personagens, com primeiro plano/
  fundo legíveis para virar parallax; indicar no pedido a variação de
  iluminação/trevas de cada painel.
- Arquivos: `concept_e1_img01_galho_vivo__sapo_gigante__nevoa_espectral__raiz_subterranea_v01.png`
  + recortes por quadrante em `assets/concepts/recortes/` com o ID do
  personagem. Cada recorte é referência de design, **não** sprite final:
  animação flipbook continua sendo produção separada (e a lacuna de
  animação 2D no dossiê do Umbra25D segue aberta).

---

## Perguntas restantes para o Alexsandro

1. Os 9 lacaios do Estágio 1: 7 estreiam na fatia vertical e 2 (Musgo-Corpo,
   Cobra da Floresta) nas fases 11–30, como recomendado — ou os 9 dentro
   das fases 1–10?
2. Época/geografia: Londres séc. V (Alaric), Rússia (Roderick) e Salem no
   continente americano (Morgana) convivem num mundo próprio sem
   cronologia real, ou há uma explicação de tempos/lugares diferentes?
3. Roderick perdeu o pai por causa de Drácula? É assim que ele conhece a
   verdade que conta ao Alaric?
4. Salem da Morgana é o reino das bruxas? É a mesma Salem de onde Mary
   fugiu?
5. Calenor Silvanthir é a elfa arqueira da história ("serena") ou um elfo?
6. Calenor e Borin entram na jornada no caminho (como na história) ou cada
   herói vira jogável no seu estágio?
7. O que são as cinco Auras e os fragmentos da Blood Song na história do
   filho de Drácula — e qual é o destino de Drácula na fase 150?
