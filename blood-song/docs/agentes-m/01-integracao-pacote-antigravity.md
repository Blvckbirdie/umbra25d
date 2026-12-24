# Blood Song — Integração e Consolidação do Pacote Antigravity (lado do M)

**Agente:** agentes-m/01 · Integração/Consolidação do Pacote Antigravity
**Lado:** M (conta Alexsandro) · **Contraparte:** agentes 01–05 do Blvckbirdie Records
**Idioma de trabalho:** pt-BR · **Motor:** Godot 4 (GDScript), PC/mobile

Este documento **não** redefine design, backlog nem critérios de aceite. Ele define uma coisa só: como os entregáveis dos dois lados viram **um único pacote executável** no Google Antigravity — onde cada arquivo entra, em que ordem é lido/executado, quem é dono do quê e como uma mudança de um lado propaga para o outro sem gerar versão paralela.

Decisões travadas respeitadas em todo o documento (não alteradas aqui): 151 fases, 16 chefões com Lúcifer na fase 151, 5 heróis (Libras, Príncipe, Morgana, Elfa, Anão Guerreiro), fatia vertical fases 1–10 primeiro, pastas estruturais em inglês `snake_case` e nomes de conteúdo em português sem acentos.

---

## 0. O que já existe (lido, citado, não duplicado)

Do lado do Blvckbirdie Records, em `shared/`:

| Entregável | O que já define | O que este documento faz com ele |
|---|---|---|
| `01-coordenacao-antigravity.md` | §1 fonte única da verdade e decisões travadas; §2 índice inicial do pacote; §3 backlog por dependências (Marcos 0–6, IDs F/C/V/E/P/L/R); §4 protocolo entre agentes (reivindicar tarefa, um dono por frente, formato de handoff, registro de decisões); §5 critérios de aceite por marco; §6 riscos; §7 próximos passos | É a base. Este documento **consolida** o §2 com a estrutura do 02/04, mapeia os IDs do §3 para os prompts executáveis e detalha a propagação de mudanças que o §4.2–4.4 enuncia sem operacionalizar |
| `02-programacao-godot.md` | §2 estrutura de pastas do repositório Godot; §3–8 arquitetura, máquinas de estados, entrada unificada, convenções e esqueletos GDScript; §9 sequência de 12 tarefas da fatia vertical, cada uma com prompt pronto para o Antigravity e critério de aceite; §10 riscos; §11 como cada frente usa o documento | É a especificação técnica executável. Os prompts do §9 são extraídos para `prompts/` sem reescrita (seção 3.3) |
| `03-level-balance-qa.md` | Desenho das fases 1–10, curva de dificuldade, tabela de números-base (§5), roteiro de playtest, critérios de aceite da fatia vertical, notas de implementação (§9) | Fonte dos números que alimentam `data_tables/` e dos critérios de aceite da fatia vertical |
| `04-arte-animacao-ui.md` | Guia de estilo à mão, especificação de sprites/animações, assets da fatia vertical, UI/UX, pipeline e nomenclatura de arquivos de arte (§5.2), otimização | Fonte do pipeline de assets; a nomenclatura do §5.2 é mantida, as pastas são consolidadas na seção 2 |
| `05-narrativa-audio.md` | Premissa e arco por estágio, diálogos das fases 1–10, fichas dos 5 heróis, plano de áudio, acessibilidade e localização | Fonte de narrativa/áudio; exige uma pasta de localização que 01/02 não preveem (divergência D9) |

Do lado do M:

| Entregável | O que define |
|---|---|
| `historia-blood-song.md` | História contada por Alexsandro em 2026-12-23 (Drácula, Mary, o filho metade homem/metade vampiro, o amigo dos dois machados, Morgana, Elfa, Anão) e os pontos em aberto dela |
| `agentes-m/01-integracao-pacote-antigravity.md` (este arquivo) | Consolidação do pacote: estrutura final, índice mestre, handoff entre lados, prontidão e divergências |
| `agentes-m/NN-*.md` (futuros) | Demais agentes do lado do M, registrados antes de produzir (seção 4.1) |

**Regra anti-duplicação:** nenhum conteúdo dos entregáveis acima é copiado para um documento novo dentro do pacote. Os originais entram no pacote como estão (só com nome de arquivo normalizado, seção 2.2) e o README aponta para eles. Documento novo só nasce para o que nenhum entregável cobre: decisões travadas extraídas, registro de decisões, handoffs e relatórios de QA.

---

## 1. Princípios de consolidação

1. **Um pacote = um repositório = um projeto Godot.** A raiz do pacote é a raiz do projeto (`project.godot` na raiz, como no 02 §2), não uma pasta `projeto-godot/` dentro de um pacote maior (como no 01 §2). Motivo operacional: o Antigravity abre um workspace e executa prompts sobre ele; docs, prompts, dados e código precisam estar no mesmo workspace para um prompt referenciar `docs/` e `data_tables/` por caminho relativo e o agente enxergar tudo. Ver divergência D1.
2. **Estrutura em inglês, conteúdo em português.** Pastas estruturais (categorias técnicas) em inglês `snake_case`: `docs/`, `prompts/`, `data/`, `data_tables/`, `assets/heroes/`, `scenes/enemies/`, `src/core/`… Nomes de conteúdo (heróis, inimigos, chefões, fases, estágios) em português sem acentos: `libras`, `principe`, `anao_guerreiro`, `lobo_de_raizes`, `guardiao_da_floresta`, `estagio_1`, `fase_001`. Isso segue a regra travada e o 02 §2/§7; exige atualizar as árvores do 01 §2 e do 04 §5.2 (divergências D2, D7).
3. **Número mora em tabela, prompt manda ler a tabela.** Mantém a regra 2 do 01 §2. A forma canônica (CSV × `.tres`) é resolvida na seção 2.3.
4. **Prompt é arquivo, não trecho solto.** Cada prompt executável vive em `prompts/`, numerado na ordem de execução, com cabeçalho de metadados (seção 3.3). O texto do prompt vem do dono da frente; a integração só extrai, numera e referencia.
5. **Nada de versão paralela.** Correção é edição no arquivo oficial + registro (01 §4.2, regra 4). O sufixo `_vNN` do 04 §5.2 vale só para arquivos de arte-fonte, nunca para documentos nem para o asset que o jogo referencia (seção 4.4).

---

## 2. Estrutura final do pacote

### 2.1 Árvore

```text
blood_song/
├── README.md                        # índice mestre (seção 3) — porta de entrada
├── project.godot                    # Godot 4, GDScript, 1920x1080 responsivo, 60 fps
├── export_presets.cfg               # Windows, Android, iOS
├── .gitignore                       # .godot/, builds/, *.tmp
│
├── docs/
│   ├── 00_decisoes_travadas.md      # extraído do 01 §1 (dono: coordenação Blvckbirdie)
│   ├── specs/
│   │   ├── blvckbirdie/
│   │   │   ├── 01_coordenacao_antigravity.md
│   │   │   ├── 02_programacao_godot.md
│   │   │   ├── 03_level_balance_qa.md
│   │   │   ├── 04_arte_animacao_ui.md
│   │   │   └── 05_narrativa_audio.md
│   │   └── m/
│   │       ├── 01_integracao_pacote_antigravity.md   # este documento
│   │       └── NN_<frente>.md       # futuros agentes-m, um arquivo por frente
│   ├── historia_blood_song.md       # história de Alexsandro (lado do M)
│   ├── registro_decisoes.md         # decisões que afetam +1 frente (seção 4.5)
│   ├── handoffs/                    # um arquivo por handoff: <id>_<slug>.md
│   └── qa/                          # relatórios de playtest e aceite por marco
│
├── prompts/
│   ├── 00_pacote_e_regras.md        # bootstrap do pacote (F-01) — novo, seção 3.3
│   ├── 01_fundacao_projeto.md       # 02 §9 Tarefa 1
│   ├── 02_entrada_unificada.md      # 02 §9 Tarefa 2
│   ├── ...                          # 03–12 = 02 §9 Tarefas 3–12 (tabela na seção 3.2)
│   └── 13_*.md em diante            # um prompt por tarefa dos Marcos 3–6, quando existirem
│
├── data_tables/                     # FONTE editável dos números (CSV)
│   ├── herois.csv
│   ├── inimigos.csv                 # 35 comuns, 7 por estágio
│   ├── chefoes.csv                  # 16 chefões (sem acento — corrige o 01 §2)
│   ├── fases.csv                    # 151 fases
│   └── balanceamento.csv
│
├── data/                            # recursos .tres GERADOS a partir de data_tables/
│   ├── heroes/                      # libras.tres, principe.tres, ...
│   ├── enemies/                     # lobo_de_raizes.tres, ...
│   ├── bosses/                      # guardiao_da_floresta.tres, ..., lucifer.tres
│   ├── attacks/                     # golpes direcionais e Slots 1–4 por herói
│   ├── stages/                      # estagio_1.tres ... estagio_5.tres, fase_final.tres
│   └── levels/                      # fase_001.tres ... fase_151.tres
│
├── assets/                          # arte e áudio finais, sem código (02 §2)
│   ├── heroes/libras/ principe/ morgana/ elfa/ anao_guerreiro/
│   ├── enemies/estagio_1/ ... estagio_5/
│   ├── bosses/                      # incl. lucifer_humano/ e lucifer_demonio/
│   ├── stages/estagio_1/ ... estagio_5/
│   ├── ui/  vfx/  fonts/
│   └── audio/music/ sfx/ ui/
│
├── source_assets/                   # arte-fonte à mão (2x, camadas) — fora do import do Godot
│   └── heroes/ enemies/ bosses/ stages/ ui/   # espelha assets/; contém .gdignore
│
├── localization/
│   ├── pt_br.csv                    # strings do jogo com chaves (05, localização)
│   └── glossario.md                 # nomes próprios e termos oficiais
│
├── scenes/                          # conforme 02 §2 (main, player, enemies, bosses, levels, ui, vfx)
├── src/                             # conforme 02 §2 (autoload, core, player, enemies, bosses, levels, ui, data)
├── tests/                           # cenas de teste isoladas (02 §9)
├── tools/
│   ├── README.md                    # registro de ferramentas (01 §4.5 + 02 §2)
│   └── import_data_tables.*         # CSV -> .tres (seção 2.3; a criar)
└── builds/                          # exportações — ignorado pelo Git
```

### 2.2 Onde entra cada entregável

| Origem | Destino no pacote | Transformação |
|---|---|---|
| Blvckbirdie 01–05 (`shared/*.md`) | `docs/specs/blvckbirdie/NN_<slug>.md` | Só o nome: hífens → `_`. Conteúdo intacto; referências internas a pastas antigas são corrigidas pelo dono de cada arquivo, com handoff (seção 4.3) |
| `historia-blood-song.md` (M) | `docs/historia_blood_song.md` | Só o nome. É documento de origem da narrativa, ao lado do 05 — a reconciliação entre os dois é decisão pendente (D10/A1), não edição silenciosa |
| Este documento (M) | `docs/specs/m/01_integracao_pacote_antigravity.md` | Só o nome |
| Futuros agentes-m | `docs/specs/m/NN_<frente>.md` | Numerados na ordem de criação do lado do M; a numeração é por lado, não global — o prefixo de pasta (`blvckbirdie/` × `m/`) desambigua |
| 01 §1 (decisões travadas) | `docs/00_decisoes_travadas.md` | Extração literal, sem reescrever. É o único trecho duplicado de propósito: é a referência rápida que todo prompt cita. Se o 01 §1 mudar, este arquivo muda no mesmo commit (seção 4.3) |
| 02 §9 (12 prompts) | `prompts/01_*.md` … `prompts/12_*.md` | Extração literal do texto do prompt + cabeçalho de metadados (seção 3.3). O 02 §9 continua sendo a fonte; se o prompt mudar lá, o arquivo em `prompts/` muda no mesmo handoff |
| 03 §5 (números-base) e fichas de fase | `data_tables/*.csv` (linhas da fatia vertical) | Transcrição para tabela pelo dono da frente (03/QA), conferida contra o documento. Números dos estágios 2–5 entram quando existirem — a tabela nasce só com a fatia vertical, sem linhas inventadas |
| 04 §5.2 (nomenclatura de arte) | Vale dentro de `assets/` e `source_assets/` | Padrão `categoria_personagem_acao_vNN.png` mantido para arte-fonte; em `assets/` o nome final não carrega `_vNN` (seção 4.4) |
| 05 (diálogos, textos) | `localization/pt_br.csv` + `docs/specs/blvckbirdie/05_*.md` | O documento guarda intenção e contexto; as strings que o jogo exibe vivem no CSV com chaves, conforme o próprio 05 (nenhum texto fixo em código ou imagem) |
| PDF original (`Documento_Blood_Song.pdf`) | **Não entra** no pacote executável | Histórico, conforme 01 §1. Fica fora do repositório do jogo para o Antigravity não tratá-lo como especificação vigente |

O índice `docs/00`–`10` proposto no 01 §2 (game design, arquitetura, level design, arte, narrativa, áudio, UI/UX, QA, produção como documentos separados) **não** é criado como cópia: ele é substituído pelo mapa de leitura do README (seção 3.1), que aponta cada tema para a seção do entregável dono. Criar os 11 documentos duplicaria os 01–05 e abriria 11 frentes de divergência. Se um tema crescer a ponto de merecer documento próprio (ex.: produção/lançamento, hoje sem dono detalhado), ele nasce como entregável novo de uma frente, registrado — não como cópia. Ver divergência D5.

### 2.3 Dados: CSV é a fonte, `.tres` é gerado

O 01 §2 põe os números em `dados/*.csv`; o 02 §1–2 põe em `data/**/*.tres` e proíbe número hardcoded. Os dois estão certos em camadas diferentes; a consolidação é:

- **`data_tables/*.csv` é a fonte editável** (quem balanceia edita CSV, sem abrir o Godot; diff legível entre os dois lados).
- **`data/**/*.tres` é artefato gerado** por `tools/import_data_tables.*`, que lê o CSV e escreve os recursos com as classes de `src/data/` (02 §3.6). `.tres` gerado não se edita à mão; edição manual em `.tres` é sobrescrita na próxima importação e deve ser tratada como erro de processo.
- Todo prompt que precisa de número referencia a linha/tabela do CSV **e** o `.tres` correspondente; o Antigravity lê o `.tres` em runtime e o CSV como intenção.
- A ferramenta de importação é uma tarefa nova (não existe em nenhum entregável): entra como parte do prompt 00 ou como tarefa F-03b, registrada em `tools/README.md` conforme 01 §4.5. Enquanto ela não existe, os `.tres` da fatia vertical são criados pelo Antigravity a partir do CSV transcrito, e o CSV continua sendo a fonte para conferência.

Esta é uma decisão técnica de integração, proposta aqui para ratificação dos donos das frentes 01/02/03 — não é decisão criativa do Alexsandro. Ver divergência D4.

---

## 3. Índice mestre (README) proposto

O `README.md` da raiz é a porta de entrada (01 §2, regra 4: entender o jogo, o que está pronto e o próximo prompt em 2 minutos). Estrutura proposta, nesta ordem:

### 3.1 Conteúdo do README

1. **O que é** — Blood Song, hack and slash 2D gótico, desenho à mão, PC/mobile, Godot 4/GDScript, 1920×1080 responsivo, 60 fps. Uma frase por decisão travada, com link para `docs/00_decisoes_travadas.md`.
2. **Estado atual** — marco corrente, último prompt executado e aceito, próximo prompt. Atualizado a cada handoff aceito; é a única parte do README que muda com frequência.
3. **Como abrir e rodar** — versão do Godot 4, como abrir o projeto, cena principal, como rodar os testes de `tests/`, como exportar (Windows/Android/iOS) — conteúdo do 02, referenciado, não copiado.
4. **Ordem de leitura** (mapa tema → fonte):
   - Decisões e regras do pacote → `docs/00_decisoes_travadas.md` + este documento
   - Backlog, marcos, aceite → `docs/specs/blvckbirdie/01_coordenacao_antigravity.md` §3/§5
   - Arquitetura e código → `02_programacao_godot.md`
   - Fases 1–10, números, playtest → `03_level_balance_qa.md`
   - Arte, animação, UI → `04_arte_animacao_ui.md`
   - Narrativa, áudio, acessibilidade → `05_narrativa_audio.md` + `docs/historia_blood_song.md`
5. **Ordem de execução no Antigravity** — tabela da seção 3.2, com a regra: um prompt por vez, sobre o repositório atualizado, commit ao fim de cada prompt aceito (02 §9), nunca pular dependência.
6. **Regras que o Antigravity não pode quebrar** — resumo executável: nomenclatura (seção 1.2), número só via `data_tables/`→`data/`, nada de texto fixo em código/imagem, Lúcifer só na fase 151, mudança em decisão travada = parar e escalar. Cada regra com link para a fonte.
7. **Quem é dono do quê** — tabela resumida da seção 4.1 + onde registrar handoff e decisão.

### 3.2 Marcos × prompts (ordem de execução)

Os IDs de backlog são do 01 §3; os prompts executáveis da fatia vertical são as 12 tarefas do 02 §9. O mapa entre eles — que nenhum dos dois documentos faz — é:

| Prompt | Origem | Cobre no backlog (01 §3) | Marco |
|---|---|---|---|
| `00_pacote_e_regras` | novo (integração) | F-01 (estrutura do pacote) + extração de docs/prompts/CSV iniciais | 0 |
| `01_fundacao_projeto` | 02 Tarefa 1 | F-02 (projeto Godot rodando PC/mobile) | 0 |
| `02_entrada_unificada` | 02 Tarefa 2 | base de C-01/C-05 | 1 |
| `03_componentes_combate` | 02 Tarefa 3 | base de C-02 | 1 |
| `04_jogador_movimento` | 02 Tarefa 4 | C-01 | 1 |
| `05_combate_direcional_slots` | 02 Tarefa 5 | C-02, C-03, C-04 | 1 |
| `06_hud_controles_toque` | 02 Tarefa 6 | C-05 + parte de V-03 | 1–2 |
| `07_inimigos_estagio_1` | 02 Tarefa 7 | V-02 | 2 |
| `08_fase_base_save` | 02 Tarefa 8 | V-01 (base), V-04 | 2 |
| `09_fases_1_a_9` | 02 Tarefa 9 | V-06 (fases 1–9) | 2 |
| `10_chefao_guardiao` | 02 Tarefa 10 | V-05 | 2 |
| `11_menus_fluxo` | 02 Tarefa 11 | V-03 (completo) | 2 |
| `12_polimento_builds` | 02 Tarefa 12 | parte de V-07 (builds de teste) | 2 |

Lacunas que o mapa expõe (não são prompts novos inventados; são tarefas do backlog sem prompt correspondente, a criar pelo dono da frente quando chegarem):

- **F-03** (tabelas de dados) e **F-04** (guia de estilo aprovado) são pré-condições do Marco 0 no 01, mas não têm prompt no 02 §9. Na prática: F-03 é a transcrição do 03 §5 para `data_tables/` (feita por agente, antes do prompt 05, que consome `data/attacks/` e `data/heroes/libras.tres`); F-04 é aprovação humana do guia do 04 (antes de arte final entrar em `assets/`; sprites provisórios não esperam por ela).
- **C-06** (ajuste fino com o retorno do protótipo HTML) depende da avaliação do Alexsandro e não tem prompt: quando o retorno existir, vira prompt próprio entre o 05 e o 07, ou ajuste registrado nos números de `data_tables/`. Ver A2.
- **V-07** (playtest e relatório) é trabalho de QA humano/agente, não prompt de código: o relatório entra em `docs/qa/` e o portão de saída da fatia vertical (01 §3, Marco 2) só abre com ele aceito.
- Marcos 3–6 (E/P/L/R) ainda não têm prompts: cada tarefa vira um arquivo `prompts/NN_*.md` na ordem de execução, criado pelo dono da frente a partir do backlog do 01 §3, seguindo o cabeçalho da seção 3.3.

### 3.3 Formato de cada arquivo de prompt

```text
# Prompt NN — <nome>
- Backlog: <IDs do 01 §3> · Marco: <0–6>
- Dono: <frente e lado> · Depende de: <prompts aceitos>
- Ler antes: <docs e seções exatas>
- Dados: <tabelas de data_tables/ e .tres envolvidos>
- Saída esperada: <caminhos criados/alterados>
- Aceite: <critério verificável, copiado do dono da frente>
- Não fazer: <limites do escopo deste prompt>

## Prompt para o Antigravity
<texto literal do dono da frente>
```

O prompt 00 (bootstrap) é o único texto novo proposto por esta integração, e seu conteúdo é mecânico: criar a árvore da seção 2.1, copiar os entregáveis para `docs/specs/`, extrair `docs/00_decisoes_travadas.md` do 01 §1, criar `data_tables/` com as linhas da fatia vertical transcritas do 03 §5, criar `README.md` conforme a seção 3.1 e registrar tudo em `docs/registro_decisoes.md`. Sem gameplay.

---

## 4. Protocolo de handoff entre os dois lados

Complementa o 01 §4 (reivindicar antes de produzir, um dono por tarefa, formato de handoff, registro no espaço compartilhado). Aqui entra o que o 01 não operacionaliza: dono por artefato do pacote, propagação de mudança e versionamento.

### 4.1 Quem é dono do quê

| Artefato | Dono | Outro lado |
|---|---|---|
| `docs/specs/blvckbirdie/01–05` | Agente autor de cada arquivo (lado Blvckbirdie) | M revisa; não edita direto |
| `docs/specs/m/*`, `docs/historia_blood_song.md` | Lado do M | Blvckbirdie revisa; não edita direto |
| `docs/00_decisoes_travadas.md` | Coordenação (Blvckbirdie 01), a partir de decisão do Alexsandro | M confere a extração |
| `README.md` (estado atual e índice) | Integração (M), com aceite da coordenação | Ambos atualizam via handoff, nunca os dois ao mesmo tempo |
| `prompts/NN_*.md` | Frente dona da tarefa (texto) + integração (numeração/cabeçalho) | — |
| `data_tables/*.csv` | QA/balanceamento (03) para números; level design para `fases.csv` | Programação consome, não edita número |
| `data/**/*.tres` | Gerado por ferramenta; ninguém é dono manual | — |
| `src/`, `scenes/`, `tests/` | Programação (02), via prompts executados no Antigravity | QA valida pelo aceite |
| `assets/`, `source_assets/` | Arte (04); áudio (05) para `assets/audio/` | Programação referencia por caminho estável |
| `localization/` | Narrativa (05) | — |
| `docs/registro_decisoes.md`, `docs/handoffs/`, `docs/qa/` | Quem entrega escreve; coordenação confere | Leitura dos dois lados |

Frente nova de qualquer lado só produz depois de registrada (nome, dono, lado, arquivo) no espaço compartilhado e na tabela acima via handoff — é a aplicação do 01 §4.1/§4.2 ao pacote.

### 4.2 Reivindicação e execução

Mantém o 01 §4.2: registrar ID, frente, lado e status “em andamento” no espaço compartilhado antes de produzir; um dono por tarefa; o outro lado entra como revisor. Acrescenta-se, para o pacote:

- Prompt só é executado no Antigravity com as dependências aceitas e o repositório atualizado dos dois lados (sem alteração local não registrada).
- Ao fim de cada prompt: rodar a cena de teste indicada, conferir o aceite, commit com mensagem `prompt NN: <nome> (backlog <IDs>)` e handoff no formato do 01 §4.3, arquivado em `docs/handoffs/`.
- Prompt que falhar no aceite não gera prompt corretivo numerado novo: corrige-se no mesmo prompt/arquivos e registra-se no handoff o que mudou e por quê.

### 4.3 Como uma mudança propaga

Toda mudança é classificada antes de ser feita; a classe define o que mais precisa mudar **no mesmo handoff/commit**:

| Classe | Exemplo | Propaga para |
|---|---|---|
| Editorial | Correção de texto num spec | Só o arquivo do dono |
| Especificação | Regra de combate muda no 02/03 | Spec dono → prompts afetados (cabeçalho e texto) → `README` se mudar ordem/estado → registro de decisões |
| Número | HP/dano/cooldown muda | `data_tables/*.csv` → regenerar `data/*.tres` → spec que cita o número (03 §5) atualizado ou marcado como histórico → registro com motivo e resultado de playtest (03 §9) |
| Estrutural | Pasta/arquivo renomeado, caminho muda | Árvore (este documento §2.1) → todos os specs/prompts que citam o caminho (busca textual obrigatória nos dois lados) → código/cenas que referenciam → registro |
| Decisão travada | Qualquer item do 01 §1 | **Para.** Só com aprovação do Alexsandro; depois: `docs/00_decisoes_travadas.md` + 01 §1 + todos os specs afetados, no mesmo movimento |

Regras de propagação:

1. Quem muda é quem propaga. Handoff que deixa referência quebrada para o outro lado “arrumar depois” é devolvido (extensão do 01 §4.3: handoff sem “como verificar” é devolvido).
2. Busca antes de concluir: ao renomear qualquer coisa, buscar o nome antigo em `docs/`, `prompts/`, `data_tables/`, `src/` e `scenes/` e zerar as ocorrências ou justificá-las no handoff.
3. Conflito entre lados segue o 01 §4.2, regra 5: coordenação decide pela fonte única da verdade, registra, e o lado vencido atualiza seu material. Enquanto o conflito está aberto, nenhum dos dois executa prompt que dependa do ponto em disputa.

### 4.4 Versionamento e nomeação de arquivos

- **Documentos e prompts:** sem sufixo de versão (`_v2`, `-final`, `-novo` proibidos). Histórico é do Git; o estado vigente é sempre o arquivo oficial. Mudança relevante ganha linha no `docs/registro_decisoes.md`.
- **Arte-fonte** (`source_assets/`): sufixo `_vNN` do 04 §5.2 é permitido e esperado (`heroi_libras_idle_v03.png`), porque desenho à mão itera. A versão aprovada é copiada para `assets/` **sem** `_vNN` (`heroi_libras_idle.png`): o jogo referencia sempre o mesmo caminho, e trocar a arte não quebra cena nem código. Qual `_vNN` está aprovado fica registrado no handoff de entrega do asset.
- **Pacote:** marcos do 01 §3 viram tags do repositório ao serem aceitos (`marco-0`, `marco-1`, `marco-2-fatia-vertical`, …). “Qual versão do pacote o Antigravity executou” se responde pela tag + último prompt aceito no README.
- **Nomeação geral:** `snake_case`, sem acentos, sem espaços, minúsculas — pastas estruturais em inglês, conteúdo em português (seção 1.2). Exceções únicas: `README.md` e arquivos exigidos pelo Godot (`project.godot`, `export_presets.cfg`). Numerais de fase sempre com 3 dígitos (`fase_001`…`fase_151`) para ordenar igual em qualquer sistema; estágio como `estagio_1`…`estagio_5` (não `estagio1`).

### 4.5 Registro de decisões

- `docs/registro_decisoes.md` é o registro dentro do pacote; o espaço compartilhado continua sendo o quadro de status (01 §4.4). Decisão que afeta mais de uma frente entra nos dois: nota curta no espaço + linha no registro com data, quem decidiu, o quê, porquê e arquivos afetados.
- Decisão do Alexsandro entra com a citação dele (data e frase), para nenhum lado reinterpretar depois.
- Divergência encontrada e não resolvida entra no registro como **aberta**, com dono e o que ela bloqueia — divergência aberta não bloqueia o que não depende dela.

---

## 5. Checklist de prontidão para a fatia vertical

Objetivo: o Antigravity conseguir executar o **prompt 00** e, na sequência, o **prompt 01** (02 Tarefa 1) sem precisar inventar estrutura, nome ou número.

### 5.1 Já existe (verificado nos entregáveis)

- [x] Decisões travadas e backlog por dependências com aceite por marco (01 §1/§3/§5)
- [x] Arquitetura Godot, convenções e 12 prompts executáveis com aceite (02 §2–§9)
- [x] Fases 1–10 desenhadas, números-base e roteiro de playtest (03)
- [x] Guia de estilo, especificação de sprites/UI e nomenclatura de arte (04)
- [x] Diálogos das fases 1–10, plano de áudio, acessibilidade/localização (05)
- [x] História de Alexsandro registrada (lado do M)
- [x] Estrutura final do pacote, mapa marco×prompt e protocolo entre lados (este documento)

### 5.2 Falta para executar o prompt 00/01 (bloqueia)

- [ ] **Repositório criado e acessível aos dois lados e ao Antigravity** — onde mora (local, GitHub, outro), quem tem acesso e quem opera o Antigravity. Depende do Alexsandro (A3).
- [ ] **Ratificação da estrutura consolidada** (seção 2) pelos donos do 01/02/04, atualizando as árvores divergentes nos arquivos deles (D1, D2, D7). Sem isso, o prompt 00 cria pastas que os specs não citam.
- [ ] **Versão exata do Godot 4** fixada no README (ex.: 4.x.y) e templates de exportação instalados — “Godot 4” genérico gera diferença de formato de cena entre máquinas.
- [ ] **Arquivos extraídos**: `docs/00_decisoes_travadas.md`, specs copiados para `docs/specs/`, prompts 01–12 extraídos do 02 §9 com cabeçalho, README conforme seção 3.1. É o trabalho do prompt 00 — pode ser feito por agente antes de abrir o Antigravity, mas precisa estar feito e conferido.
- [ ] **`data_tables/` inicial** com as linhas da fatia vertical transcritas do 03 §5 (Libras, 7 inimigos, Guardião, fases 1–10) e conferidas por quem não transcreveu. Bloqueia o prompt 05; não bloqueia o 00/01, mas nasce junto no 00 para não virar dívida.
- [ ] **Dono registrado por frente dos dois lados** no espaço compartilhado (01 §7, passo 1 — ainda pendente segundo o próprio 01).

### 5.3 Falta, mas não bloqueia o prompt 00/01 (bloqueia etapas seguintes)

- [ ] Avaliação do Alexsandro sobre o protótipo HTML de combate → calibra C-06 e os números do 03 (bloqueia fechar o Marco 1, não começar). A2.
- [ ] Concept sheet aprovado de Libras e Guardião da Floresta (04 §6, passo 1) → trava arte final; sprites provisórios dos prompts 04/07/10 não esperam.
- [ ] Ferramenta `tools/import_data_tables.*` (CSV → `.tres`) → até lá, `.tres` criados a partir do CSV com conferência manual.
- [ ] Aparelho mobile de referência definido para o teste de 60 fps e toque (01 §5, Marco 2) → necessário do prompt 06 em diante. A4.
- [ ] Reconciliação história × narrativa do 05 (D10/A1) → bloqueia integrar diálogos finais e fichas de herói, não bloqueia fundação/combate com textos provisórios marcados.
- [ ] Contas/assinaturas de loja e builds iOS/Android (01 §6) → Marco 6; só o preset de exportação entra agora.

**Critério de “pronto para a tarefa 1”:** itens da seção 5.2 fechados e registrados. Com isso, o prompt 01 executa exatamente como escrito no 02 §9, sem decisão estrutural em aberto.

---

## 6. Divergências e lacunas encontradas

Divergências são entre os entregáveis quanto a estrutura de pacote (e uma de narrativa que afeta o pacote). Cada uma traz a consolidação proposta neste documento e quem decide. **Nada abaixo foi decidido pelo Alexsandro**; o que depende dele está marcado com **[ALEXSANDRO]**.

| ID | Divergência | Consolidação proposta | Decide |
|---|---|---|---|
| D1 | Raiz do projeto: 01 §2 põe o Godot em `projeto-godot/` dentro do pacote; 02 §2 põe `project.godot` na raiz do repositório | Raiz única (seção 1.1): pacote = repositório = projeto | Donos 01/02 ratificam |
| D2 | Idioma das pastas: 01 §2 regra 3 manda nomes em português (`dados/`, `assets/personagens/`, `cenas/`, `scripts/`); 04 §5.2 usa `herois/`, `inimigos/`, `chefoes/`, `cenarios/`, `efeitos/`, `fontes/`; 02 usa inglês estrutural. A regra travada atual é inglês estrutural + conteúdo em português | Árvore da seção 2.1; 01 e 04 atualizam suas árvores/referências | Donos 01/04 atualizam (regra já travada) |
| D3 | `chefões.csv` e `assets/chefões/` no 01 §2 têm acento, contra a própria regra 3 do 01 §2 (sem acentos) | `chefoes.csv`, `assets/bosses/` | Correção direta do dono do 01 |
| D4 | Números: 01 §2 em CSV (`dados/`); 02 §1–2 em `.tres` (`data/`), sem pipeline entre os dois; 03 §9 pede “recursos de dados” sem formato | CSV fonte → `.tres` gerado (seção 2.3) + ferramenta nova registrada | Donos 01/02/03 ratificam |
| D5 | 01 §2 prevê `docs/00`–`10` como documentos temáticos; os entregáveis reais são 01–05 por frente. Criar os dois conjuntos duplica conteúdo | Mapa de leitura no README substitui `docs/00`–`10`; só `00_decisoes_travadas.md` nasce como extração | Coordenação (01) ratifica |
| D6 | Numeração de prompts: 01 §2 lista `prompts/00-fundacao`…`07-save` (8 prompts); 02 §9 tem 12 tarefas com prompts embutidos; nenhum mapa entre backlog (F/C/V) e tarefas | Prompts 00–12 na ordem do 02 §9 + mapa da seção 3.2; lista do 01 §2 é substituída | Donos 01/02 ratificam |
| D7 | Nomes de conteúdo inconsistentes: `anao` (04) × `anao_guerreiro` (02); `estagio1` (02/04) × forma com separador; `assets/stages/estagio1` (02) × `cenarios/estagio1` (04) | `anao_guerreiro`, `estagio_1`…`estagio_5`, `assets/stages/estagio_N/` (seção 4.4) | Donos 02/04 atualizam referências |
| D8 | Versão em nome de arquivo: 04 §5.2 usa `_vNN` em todo asset; 01 §4.2 proíbe cópia “v2” solta | `_vNN` só em `source_assets/`; `assets/` sem sufixo, caminho estável (seção 4.4) | Dono do 04 ratifica |
| D9 | Localização: 05 exige strings em arquivos com chaves e glossário; nenhuma árvore (01/02/04) prevê onde isso mora. Idem arte-fonte 2× do 04 §5.1/§5.3, sem pasta prevista | Novas pastas `localization/` e `source_assets/` (seção 2.1) | Donos 04/05 ratificam |
| D10 | Narrativa: a história de Alexsandro (Drácula/Mary/filho, amigo dos dois machados) não aparece na premissa do 05 (cinco Auras, fragmentos da Blood Song, Soberano das Trevas); o mapeamento filho=Libras e amigo=Príncipe está “a confirmar” no documento do M, e a relação com Auras/fragmentos está em aberto | Os dois documentos entram no pacote lado a lado (`docs/historia_blood_song.md` + 05) **sem fusão silenciosa**; diálogos das fases 1–10 do 05 são tratados como provisórios até a reconciliação | **[ALEXSANDRO]** A1 |
| D11 | Portão da fatia vertical: 01 §3 exige V-07 (playtest aceito) antes de produzir em escala; 02 §10 diz “nada de conteúdo em massa antes do aceite da Tarefa 10” (chefão), que é anterior a menus/polimento/playtest | Vale o portão mais completo: Marco 2 aceito conforme 01 §5 (inclui playtest) | Donos 01/02 ratificam |
| D12 | Fonte da verdade após o pacote existir: 01 §1 põe o espaço compartilhado como referência oficial e os entregáveis em `workspace/blood-song/agentes/`; com o repositório criado, specs passam a viver em `docs/specs/` | Proposta: repositório vira a verdade executável (specs, prompts, dados, código); espaço compartilhado continua quadro de status e discussão; divergência entre os dois se resolve a favor do repositório depois de registrada | Coordenação + M ratificam; **[ALEXSANDRO]** se ele preferir o espaço como oficial (A5) |
| D13 | Lacunas de dono/prompt: F-03, F-04, C-06 e V-07 sem prompt; Marcos 3–6 sem prompts; produção/lançamento (01 §2 `10-producao-lancamento`) sem entregável detalhado | Tratadas na seção 3.2 como tarefas a criar pelo dono da frente, sem inventar conteúdo aqui | Donos das frentes, no seu marco |

### Decisões que dependem do Alexsandro (não decididas aqui)

- **A1 — Reconciliação da história:** como a história dele (Drácula, Mary, filho, amigo dos dois machados, Salem) se encaixa na premissa do 05 (Auras, fragmentos, Soberano, Lúcifer por trás); confirmação de filho = Libras e amigo = Príncipe; nomes definitivos (filho, amigo, cidade). Bloqueia narrativa final, não a fundação.
- **A2 — Protótipo HTML de combate:** avaliação dele (velocidade, peso dos golpes, dificuldade) para calibrar C-06 e os números-base.
- **A3 — Repositório e operação do Antigravity:** onde o pacote/repositório mora, quem tem acesso e quem executa os prompts no Antigravity (ele, um dos lados, ou alternando).
- **A4 — Aparelho mobile de referência** para validar 60 fps e controles de toque da fatia vertical.
- **A5 — Fonte oficial** (se D12 não for resolvido entre os agentes): espaço compartilhado ou repositório do pacote como referência que vence em divergência.
- **A6 — Propósito "somente IA" × stack atual:** Alexsandro declarou (2026-12-23) que o Blood Song é prova de conceito de criar o jogo só com IA — motores, estrutura e engenharia criados pela IA, sem aplicativos/tecnologias externas — mirando depois um projeto maior. Isso tensiona com o plano vigente Godot 4 + Google Antigravity, que este documento mantém por ser o contexto travado. Se a stack ainda conta como prova válida ou precisa mudar, é decisão dele; se mudar, D1–D13 e a árvore da seção 2 precisam ser revistos antes do prompt 00.

---

## 7. Próximo passo imediato proposto

1. Donos do 01/02/04/05 ratificam D1–D9, D11 (atualizando os arquivos deles) e a seção 2.3; M registra no `registro_decisoes` quando o repositório existir.
2. Alexsandro decide A3 (repositório/Antigravity) — é o único item que bloqueia fisicamente o prompt 00; A1/A2/A4/A5 podem andar em paralelo.
3. Executar o prompt 00 (bootstrap do pacote) e conferir contra a seção 5.2; em seguida, prompt 01 exatamente como escrito no 02 §9.

---

## Ajuste de fluxo (Alexsandro, 2026-12-24)

Fluxo oficial: Alexsandro dita; M + Muse do Blvckbirdie e seus agentes tratam
de conceitos e linguagem, produzindo pacote/prompts detalhados e sem erros; o
**Google Antigravity cria/desenvolve as partes efetivas do jogo** (Godot 4,
nível A — ferramentas da IA, sem motor próprio do zero); os Muses validam o
retorno contra decisões travadas e critérios de aceite. Este entregável deve
ser lido nesse papel: insumo direto de prompt/pacote ou de validação do que o
Antigravity devolver, seguindo o modelo em `05-modelo-prompt-antigravity.md`.
A tensão antes registrada entre "somente IA" e a stack Godot/Antigravity está
resolvida por essa confirmação; não é mais pendência.
