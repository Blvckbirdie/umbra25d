# Blood Song — Validação / QA cruzado (lado do M)

**Agente:** Validação/QA cruzado do lado do M
**Data:** 2026-12-23
**Método:** leitura integral dos 5 entregáveis + `grep` dirigido para conferir números, nomes e afirmações. Nada aqui se baseia só em resumo.
**Arquivos validados** (em `~/workspace/side-chats/68381ed7-1998-4e3d-b2e5-666aaa7a1dc5/shared/`):

| Sigla | Arquivo | Linhas |
|---|---|---:|
| 01 | `01-coordenacao-antigravity.md` | 300 |
| 02 | `02-programacao-godot.md` | 802 |
| 03 | `03-level-balance-qa.md` | 548 |
| 04 | `04-arte-animacao-ui.md` | 330 |
| 05 | `05-narrativa-audio.md` | 309 |

**Régua de validação (contexto travado):** Godot 4 GDScript; 151 fases; 16 chefões, Lúcifer na fase 151 (humano → demônio, transição aos 50%); 5 heróis (Libras, Príncipe, Morgana, Elfa, Anão Guerreiro); 35 inimigos comuns (7 por estágio); fatia vertical fases 1–10 primeiro; pastas estruturais em inglês `snake_case`, conteúdo em português sem acentos; janela de combo **1,6 s**; Guardião da Floresta com limiares **65/35%**, invocação **só na fase B, até 2 Lobos por vez e 4 no total**; ordem canônica de ensino (investida fase 2, lançador 3, esmagamento/Sapo 4, Slot 1/Espírito 5, Slot 2/Druida 6, Slot 3/Ogro 7, Ultimate 8); história de Alexsandro em `historia-blood-song.md` (filho de Drácula e Mary; ritual para trazer Lúcifer; Morgana do reino das bruxas; amigo dos dois machados).

**Veredito em uma frase:** a espinha do projeto (151/16/35/5, Lúcifer 151 aos 50%, fatia 1–10) está conforme nos cinco; o que quebra é o detalhe executável — combo, Guardião, ordem de ensino no 05, pastas/dados entre 01×02×04 — e a história de Alexsandro simplesmente não aparece em nenhum entregável.

---

## 1. Checklist de validação cruzada

Legenda: ✅ conforme · ⚠️ divergente/parcial · ❌ ausente · — fora do escopo do documento (ausência legítima).
Evidência = arquivo + trecho/número encontrado na leitura.

| # | Decisão travada | 01 Coordenação | 02 Programação | 03 Level/QA | 04 Arte/UI | 05 Narrativa/Áudio |
|---|---|---|---|---|---|---|
| 1 | Godot 4 + GDScript | ✅ "Godot 4 com GDScript" (§1) | ✅ tabela §1; esqueletos GDScript §8 | ⚠️ "em Godot 4" (§1); GDScript nunca citado | ⚠️ só "Integração no Godot 4" (§5.1); sem GDScript | ❌ motor nunca citado |
| 2 | PC + mobile, 1920×1080, 60 fps | ✅ §1 | ✅ §1 | ⚠️ PC/mobile ✅; resolução/fps só nos critérios §7 | ✅ abertura | ⚠️ PC/mobile ✅; sem resolução/fps |
| 3 | 151 fases em 5 estágios | ✅ "151 fases em 5 estágios" | ✅ "151 fases" §1; `fase_001…fase_151.tres` | ✅ §1 | ✅ abertura, com temas dos 5 estágios | ✅ "5 estágios e 151 fases"; faixas 1–30/31–60/61–90/91–120/121–151 |
| 4 | 16 chefões | ✅ "16 no total" | ✅ "16 chefões" | ✅ §1 | ✅ abertura | ✅ abertura; lista completa nas fases 10–151 de 10 em 10 |
| 5 | Lúcifer último, fase 151, humano → demônio | ✅ §1 | ✅ "16º chefão, fase 151" | ✅ §1 ("não aparece na fatia vertical") | ✅ abertura; arte das 2 formas §2.3/§3.4 | ✅ abertura + clímax Estágio 5 |
| 6 | Transição de Lúcifer aos 50% | ✅ Marco 5 L-03 e aceite §5 | ✅ §1 e §4.3 "transição cinematográfica aos 50%" | ❌ ausente (só "humana depois demônio") | ❌ ausente (tem "transformação de 40 quadros", sem %) | ✅ "Aos 50% de vida, a cortesia cai" |
| 7 | 5 heróis nomeados | ⚠️ "5 jogáveis" sem nomes (só Libras aparece) | ✅ Libras/Príncipe/Morgana/Elfa/Anão Guerreiro + auras | ⚠️ "cinco heróis"; só Libras nomeado | ✅ os 5 + cores de aura | ✅ os 5 com fichas de voz |
| 8 | 35 inimigos comuns, 7 por estágio | ⚠️ "35 tipos, **no mínimo** 7 por estágio" (§1) — abre brecha p/ >35 | ✅ "35 inimigos comuns (7 por estágio)" | ✅ "35… sendo 7 por estágio" | ⚠️ "**no mínimo** 7 por estágio" (abertura) | ❌ número nunca citado |
| 9 | Fatia vertical 1–10 primeiro, Libras + Guardião | ✅ §1 + Marco 2 + portão de saída | ✅ §1 + Tarefas 1–12 | ✅ missão §1 | ✅ abertura + §3 escopo fechado | ✅ diálogos fases 1–10 |
| 10 | Combate direcional N-N-N/cima/frente/baixo | ✅ §1 | ✅ §1/§4.1 | ✅ §1 | ✅ abertura + animações §2.2 | ⚠️ implícito nos tutoriais/SFX, sem a regra |
| 11 | Slots 1–4, Slot 4 = Ultimate gasta aura | ✅ §1 | ✅ §1/§4.1 (exige barra cheia) | ✅ §1 (consome barra cheia; 100 de aura) | ✅ abertura | ⚠️ Slots citados; regra da barra cheia só no tutorial fase 9 |
| 12 | Janela de combo = 1,6 s | ❌ sem número ("janela de combo") | ❌ **1,2 s** (§4.1, §8.4 `combo_window = 1.2`, Tarefa 5) | ✅ **1,6 s** (§5 "Janela de combo") | ❌ sem número | ❌ sem número (só "janela ajustável" em acessibilidade) |
| 13 | Guardião: limiares 65/35% | ❌ ausente | ❌ genérico **100–67/67–33/33–0%** (§4.3) | ✅ A 100–65 / B 65–35 / C <35 (§2 fase 10 e §5.3) | ❌ ausente | ❌ falas a **50% e 25%** (fase 10) |
| 14 | Guardião: invocação só fase B, ≤2 Lobos, ≤4 total | ❌ ausente | ❌ "invoca **vultos acima de 50%**" (§3 e Tarefa 10: "dois Vultos") | ✅ "até 2 Lobos por vez, limite total de 4… Sem invocações novas" na C | ❌ "invocação de **vultos** (16 quadros)" §3.4 | ❌ "Ao invocar os **vultos (acima de 50%)**" fase 10 |
| 15 | Ordem de ensino canônica (2 investida, 3 lançador, 4 esmagamento/Sapo, 5 Slot1/Espírito, 6 Slot2/Druida, 7 Slot3/Ogro, 8 Ultimate) | ❌ ausente (backlog não detalha fases) | ❌ ausente (Tarefa 9: "introduzidos aos poucos", sem ordem) | ✅ exata, fase a fase + resumo §10 | — (animações sem ordem de ensino) | ❌ **ordem trocada** (ver D-03) |
| 16 | Pastas estruturais em inglês snake_case; conteúdo PT sem acentos | ❌ tudo em português (`dados/`, `cenas/`, `scripts/`, `personagens/`) e ainda com acento (`chefões.csv`, `chefões/`) | ✅ `assets/ data/ scenes/ src/ tests/ tools/` + conteúdo PT sem acento (`lobo_de_raizes`, `anao_guerreiro`); regra explícita §7 | — (não define pastas) | ❌ pastas em português (`herois/ inimigos/ chefoes/ cenarios/ efeitos/ fontes/`) | — |
| 17 | História de Alexsandro (Drácula/Mary/ritual/Morgana bruxas/amigo machados) | ❌ zero menções | ❌ zero menções | ❌ zero menções | ⚠️ só "Príncipe alterna os dois machados" (§2.2) | ❌ zero: premissa é outra (fragmentos/Auras/Soberano) |
| 18 | Arte gótica feita à mão | ✅ §1 | ✅ §1 | ✅ §1 | ✅ guia completo §1 | ✅ abertura |
| 19 | Controles: teclado/gamepad PC; toque configurável + BT mobile | ✅ §1 | ✅ §1 + mapa de entrada §5 | ⚠️ princípio mobile §2; sem mapa | ✅ §4.3 botões de toque | ⚠️ remapeamento em acessibilidade |
| 20 | Números de balanceamento em dados editáveis (não hardcoded) | ⚠️ sim, mas em **CSV** (`dados/*.csv`, F-03) | ✅ sim, em **`.tres`** (`data/**/*.tres`, princípio 1) | ✅ "tabelas de dados editáveis no Godot" §5/§9 (sem formato) | — | — |

**Leitura do checklist:** itens 3, 4, 5, 9, 18 são os únicos conformes nos cinco. Os itens que um programador executaria sem perguntar — 12, 13, 14, 15, 16, 20 — são exatamente os que divergem. Ou seja: os documentos concordam no pôster e discordam na planta.


---

## 2. Divergências reais entre entregáveis

Severidade: **Crítica** = gera código/conteúdo errado ou retrabalho estrutural · **Alta** = quebra aprendizagem/balanceamento ou exige refazer entrega · **Média** = inconsistência localizada, correção barata · **Baixa** = cosmético/nomenclatura.
Recomendação segue a régua travada; onde a régua não decide, está marcado **[decisão do Alexsandro]** — não inventei decisão criativa nova.

### D-01 · CRÍTICA — Janela de combo: 1,2 s (02) × 1,6 s (03/régua)
- **Evidência:** 02 §4.1 "sugestão inicial: 1,2 s", §8.4 `@export var combo_window: float = 1.2`, Tarefa 5 "janela de combo de 1,2 s". 03 §5: "Janela inicial após cada acerto: **1,6 s**". 01/04/05 não dão número.
- **Impacto:** é o parâmetro que o Antigravity vai codar primeiro (Tarefa 5 do 02). Se entrar 1,2, todo o balanceamento do 03 (tempos de golpe 0,32–0,65 s, marcos 10/25/50/100, "receber dano reduz a janela pela metade" — regra que só existe no 03) fica calibrado para outro jogo.
- **Reconciliação:** travar **1,6 s** como valor inicial no `ComboTracker` e no prompt da Tarefa 5; registrar que ajuste futuro é por playtest, com o número morando num único lugar (dado, não código). A regra "dano reduz janela pela metade" (03) precisa entrar na especificação do 02 ou ser cortada explicitamente.

### D-02 · CRÍTICA — Guardião da Floresta: três lutas diferentes nos documentos
- **Evidência:**
  - 03 (conforme a régua): fases A 100–65 / B 65–35 / C <35; invoca **Lobos**, só na B, ≤2 por vez, ≤4 total, sem invocação na C; HP 650; janelas 1,4 s/1,8 s.
  - 02: máquina genérica de chefão **100–67/67–33/33–0%** (§4.3); Guardião "invoca **vultos acima de 50%**" (§3) e Tarefa 10 "acima de 50% de vida ele invoca **dois Vultos da Floresta**"; ainda adiciona "**Fraqueza a fogo**; raízes podem ser quebradas com golpes pesados" — mecânica que não existe em nenhum outro documento (não há golpe de fogo no kit do Libras do 03; o Slot 3 é "Projétil Vermelho").
  - 04 §3.4: animação de "**invocação de vultos** (16 quadros)" — a arte seria produzida para o lacaio errado.
  - 05 fase 10: fala "Ao invocar os **vultos (acima de 50%)**", falas de limiar a **50% e 25%** — gatilhos que não existem na luta do 03.
- **Impacto:** programação, arte e narrativa implementariam invocação de Vulto (inimigo rápido, HP 28, passagem 9 de dano) em vez de Lobo (HP 32, corpo a corpo), na metade errada da luta e sem teto de 4. É a divergência com maior custo se passar para produção.
- **Reconciliação:** a versão do 03 é a canônica (é a régua). Corrigir 02 (limiares no `BossData` do Guardião = 65/35; invocação de Lobos só na B com tetos; remover ou justificar "fraqueza a fogo"), 04 (renomear animação para invocação de Lobos) e 05 (gatilhos de fala em 65% e 35%, invocação de Lobos). A máquina genérica 67/33 do 02 pode ficar como padrão de outros chefões **se** ficar explícito que o Guardião sobrescreve via dado — hoje não está.

### D-03 · CRÍTICA — Ordem de ensino: 05 ensina outra sequência que a do 03
- **Evidência (fase a fase):**

| Fase | Canônica (03) | 05 Narrativa |
|---|---|---|
| 2 | investida (frente) + Corvo | **lançador (cima)** + Corvo |
| 3 | lançador (cima) + Vulto | **investida (frente)** + Vulto |
| 4 | esmagamento + **Sapo** | esmagamento + **esquiva** (Sapo nunca estreia; "sapos" só como som ambiente do pântano) |
| 5 | Slot 1 + Espírito | **Slots 1–2 juntos**; Espírito só na 6 |
| 6 | Slot 2 + Druida | Espírito estreia ("Névoa baixa") |
| 7 | Slot 3 + Ogro | Slot 3 + Ogro ✅ |
| 8 | **Ultimate** | Druida estreia ("O druida caído") |
| 9 | exame completo | **Ultimate** estreia |

- **Impacto:** diálogos/tutoriais do 05 disparariam na fase errada para 7 das 8 novidades; o Sapo Venenoso (1 dos 7 inimigos) não tem estreia narrativa; Druida e Espírito trocam de lugar, o que quebra também a curva do 03 (suporte antes do tanque).
- **Reconciliação:** reescrever os tutoriais do 05 na ordem do 03 (investida 2, lançador 3, esmagamento/Sapo 4, Slot 1/Espírito 5, Slot 2/Druida 6, Slot 3/Ogro 7, Ultimate 8). As falas em si são reaproveitáveis; muda a fase de cada uma e entra a estreia do Sapo. Esquiva: 03 ensina na fase 1, 05 na 4 — vale a do 03 (fase 1 já tem "movimento, pulo, esquiva").

### D-04 · CRÍTICA — História de Alexsandro ausente; 05 conta outra premissa
- **Evidência:** `grep` por Drácula/Mary/Salem/ritual/filho nos cinco: **zero ocorrências** da história. O 05 constrói premissa própria: Blood Song selava o Abismo, fragmentos corrompem os 5 estágios, heróis são herdeiros das cinco Auras, Soberano das Trevas é instrumento de Lúcifer, que quebrou a canção para usar os heróis como chave. Na história de Alexsandro: protagonista é filho de Drácula e Mary, Drácula faz ritual para **trazer** Lúcifer à Terra por ódio à humanidade, Morgana vem de um reino de bruxas, o amigo dos dois machados revela a verdade, Elfa e Anão são recrutados no caminho.
- **Pontos de atrito concreto:** (a) quem é o antagonista ativo — Drácula (história) não existe no 05; o Soberano ocupa o lugar; (b) Lúcifer: no 05 ele já está "atrás do véu" manipulando; na história ele ainda **não chegou** — o ritual é o relógio da trama; (c) Morgana: "reino das bruxas" × 05 "bruxa de alcance que sabe demais do Abismo"; (d) Príncipe: amigo de infância dos machados × 05 "vingança e honra perdida, reino restaurado" (04 confirma os dois machados, mas ninguém confirma que Príncipe = amigo); (e) Libras = filho de Drácula? Nenhum documento afirma; o mapeamento segue em aberto no próprio `historia-blood-song.md`.
- **Reconciliação: [decisão do Alexsandro]** — fundir (fragmentos/Auras como camada sobre a história dele), substituir a premissa do 05 pela dele, ou manter a do 05 e descartar a dele. Sem essa decisão, qualquer diálogo além da fatia vertical nasce sobre areia. Recomendação operacional: decidir **antes** de escrever fases 11–30; a fatia 1–10 sobrevive às três opções com ajustes de fala.

### D-05 · ALTA — Estrutura de pastas: três árvores incompatíveis (01 × 02 × 04)
- **Evidência:**
  - 01 §2: pacote com `docs/ prompts/ dados/ assets/{personagens,inimigos,chefões,cenarios,ui,audio} projeto-godot/{cenas,scripts,recursos,testes}` — tudo em português, e `chefões` **com acento**, violando a própria regra 3 do 01 ("sem acentos").
  - 02 §2: projeto na raiz, inglês estrutural: `assets/{heroes,enemies,bosses,stages,ui,vfx,audio}`, `data/`, `scenes/`, `src/`, `tests/`, `tools/`; conteúdo PT sem acento (`anao_guerreiro/`).
  - 04 §5.2: `assets/{herois/{libras,principe,morgana,elfa,anao},inimigos,chefoes,cenarios,efeitos,ui,fontes}` — português sem acento, mas `anao/` ≠ `anao_guerreiro/`, `chefoes/` ≠ `bosses/`, `efeitos/` ≠ `vfx/`, e `fontes/` não existe no 02.
- **Impacto:** o Antigravity receberia três mapas; arte entrega em `herois/`, código procura em `heroes/`. Retrabalho garantido na integração.
- **Reconciliação:** vale a régua — **estrutural em inglês snake_case, conteúdo PT sem acentos** = árvore do 02. 01 e 04 devem ser corrigidos para apontar para ela (01 pode manter `docs/` e `prompts/` como pastas do pacote, fora do projeto Godot, desde que isso fique explícito; hoje `projeto-godot/` aninhado × raiz do 02 também diverge).

### D-06 · ALTA — Fonte dos números: CSV (01) × .tres (02)
- **Evidência:** 01: `dados/{herois,inimigos,chefões,fases,balanceamento}.csv`, tarefa F-03 "em CSV", regra "número mora em `dados/`". 02: princípio 1 "vivem em `Resource` (`.tres`), nunca hardcoded", `data/**/*.tres` editáveis no inspetor. 03 §5/§9: "tabelas de dados editáveis"/"recursos de dados", sem formato — compatível com os dois, decide nenhum.
- **Impacto:** duas fontes da verdade para o mesmo número (HP do Lobo = 32 no 03; iria para `inimigos.csv` **e** `lobo_de_raizes.tres`). Divergência futura é questão de tempo.
- **Reconciliação:** uma fonte só. Tecnicamente, `.tres` é o caminho natural no Godot (02 está certo no mecanismo); CSV pode existir como **exportação/espelho** para leitura humana, gerado a partir dos `.tres`, nunca editado à mão. Se a coordenação preferir CSV como fonte com importador, isso é **[decisão do Alexsandro/coordenação]** — mas precisa ser uma só, registrada, antes do Marco 0.

### D-07 · ALTA — Custo de aura dos Slots: 02 genérico × 03 específico
- **Evidência:** 02: "Slots têm custo/recarga próprios" (§4.1), Tarefa 5 "custo de aura e recarga vindos de AttackData", aceite "slots sem aura… não disparam" — implica que **todos** os slots custam aura. 03 §5: Slot 1 = só cooldown 6 s, Slot 2 = só cooldown 8 s, Slot 3 = cooldown 10 s **+ 15 de aura**, Ultimate = 100. 04 preparação de slots mostra "custo de aura" para todos os golpes.
- **Impacto:** se o código exigir aura nos Slots 1–2, a economia do 03 (aura +3/+4 por acerto, Ultimate a 100) muda e os tutoriais das fases 5–6 (usar Slot 1/2 livremente) quebram.
- **Reconciliação:** vale a tabela do 03; 02 deve registrar custo 0 nos Slots 1–2 como dado válido, e o aceite da Tarefa 5 deve testar "Slot 1/2 disparam sem aura, respeitando cooldown".

### D-08 · MÉDIA — "No mínimo 7 por estágio" (01, 04) × 35 exatos (02, 03, régua)
- **Evidência:** 01 §1 e 04 abertura: "no mínimo 7 por estágio". 02/03: 7 por estágio, 35 total.
- **Impacto:** "no mínimo" autoriza escopo crescer sem decisão; orçamento de arte do 01 já é apertado (ver D-12).
- **Reconciliação:** trocar para "7 por estágio, 35 no total" nos dois. Qualquer inimigo extra vira mudança de escopo aprovada.

### D-09 · MÉDIA — Nomes das fases 1–10: 03 × 05 não coincidem em nenhuma
- **Evidência:** 03: "O Primeiro Corte", "Asas sobre o Brejo", "O Vulto entre as Árvores", "Lama e Veneno", "Névoa que Respira", "O Druida Corrompido", "O Peso da Lama", "A Canção Vermelha", "A Prova das Raízes", (10 sem título além de chefão). 05: "A floresta que chamou", "Cipós e corvos", "A clareira dos espinhos", "Raízes profundas", "O primeiro eco", "Névoa baixa", "Ogro de Lama", "O druida caído", "A porta de raízes", "Guardião da Floresta".
- **Impacto:** mapa de fases (04), dados de fase (02 `LevelData`) e diálogos (05) referenciariam nomes diferentes para a mesma fase.
- **Reconciliação: [decisão do Alexsandro]** qual conjunto vale (ou fusão); depois, nome mora num lugar só (dado da fase) e os documentos referenciam.

### D-10 · MÉDIA — Marcos de combo e detalhes de inimigo desencontrados (03 × 04)
- **Evidência:** marcos de combo 10/25/50/**100** (03) × 10/25/50 (04 HUD). Corvo: "projétil 7; bicada 6" (03) × "mergulho, cuspe venenoso" (04). Ogro: "pancada 16; onda 12" (03) × "pancada, arremesso de lama" (04). Vulto: "passagem" com linha marcada (03) × "teleporte curto" (04). Espírito: zona de névoa 5 s, lentidão máx. 35% (03) × "névoa que reduz visão/velocidade, toque gelado" (04, sem números).
- **Impacto:** animação produzida para golpe que o balanceamento não tem (arremesso, cuspe, teleporte) ou falta animação para o que tem (onda de lama, bicada).
- **Reconciliação:** lista de golpes por inimigo é a do 03; 04 ajusta a tabela §3.2. Marcos de combo: 10/25/50/100.

### D-11 · MÉDIA — Chefões humanos "na fase 30 de cada estágio" (02) e contagem do Marco 4 (01)
- **Evidência:** 02 §4.3: "Chefões humanos (fase 30 de cada estágio)" — na lista do 05 eles estão nas fases 30, 60, 90, 120 e 150. 01 P-02: "12 chefões restantes até o Soberano" (fases 40–150) — a conta fecha (16 − 3 do Estágio 1 − Lúcifer = 12), mas o Marco 3 do 01 (E-01) já entrega Corpo Apodrecido e Senhor da Floresta sem que isso apareça na conta do Marco 4; quem lê rápido soma 3+12+1=16 certo, quem lê o Marco 4 isolado acha que faltam chefões.
- **Reconciliação:** corrigir a frase do 02 para "fases 30/60/90/120/150"; no 01, anotar a conta explicitamente. Baixo custo, evita erro de planejamento.

### D-12 · MÉDIA — Cenários: 8 novos (01 P-01) × 10 cenários (01 riscos) × kits por estágio (04)
- **Evidência:** 01 P-01 promete "28 inimigos e **8 cenários novos**" para 4 estágios; 01 §6 fala em "**10 cenários**" no volume de arte; 04 define 1 kit modular por estágio (5 kits) com 6 camadas de parallax. Ninguém define o que é "um cenário" (kit? fundo? arena?).
- **Reconciliação:** definir a unidade (recomendado: 1 kit modular por estágio = 5 kits; arenas de chefão contam à parte) e corrigir os dois números do 01.

### D-13 · BAIXA — Nomenclatura e detalhes menores
- `anao/` (04) × `anao_guerreiro/` (02); `efeitos/` (04) × `vfx/` (02); `chefao_e1_guardiao_floresta_raizes_v01.png` (04) usa `e1` enquanto as pastas usam `estagio1` (02/04) — padrão de arquivo do 04 é bom, mas precisa casar com as pastas do 02.
- 01 localiza entregáveis em `workspace/blood-song/agentes/`; 02–05 não confirmam caminho. Um caminho só, registrado.
- 03: duração de fase 3–5 min e sessão de playtest 35–50 min para 10 fases — 10 × 3–5 = 30–50 min só de gameplay, sem pausas/questionários; sessão real estoura. Ajustar para 50–70 min ou dividir em dois blocos.
- 05: "comandantes humanos ao fim de cada estágio" — no Estágio 5 o comandante (Soberano, fase 150) não é o fim; Lúcifer (151) é. Frase precisa da exceção.
- 04: contador de combo "à direita" × 02 "ao lado do personagem" — posição do HUD diverge; decidir uma. **[decisão do Alexsandro]** se houver preferência; tecnicamente tanto faz, mas tem que ser uma.


---

## 3. Critérios de aceite de QA da fatia vertical

Consolidação do que já existe (01 Marco 2, 02 Tarefas 1–12, 03 §6–§7, 04 §5.4) + os pontos que a validação cruzada mostrou faltar. **Regra do portão:** só se produz conteúdo em escala (fases 11+, outros heróis/inimigos) depois que todos os itens **bloqueantes** passarem. Item bloqueante reprovado = corrige na fatia, não "na fase 40".

### 3.1 Bloqueantes — correção (o jogo é o que foi especificado)
- [ ] Janela de combo = **1,6 s** no dado do `ComboTracker` (conferir no arquivo, não na tela); regra de redução ao receber dano conforme decisão registrada (D-01).
- [ ] Guardião: limiares **65/35%**, invocação **só na fase B, Lobos, ≤2 ativos, ≤4 no total, nenhuma na fase C**; HP 650 e danos/telegrafias da tabela do 03 §5.3.
- [ ] Ordem de ensino executada como no 03: fase 2 investida/Corvo, 3 lançador/Vulto, 4 esmagamento/Sapo, 5 Slot 1/Espírito, 6 Slot 2/Druida, 7 Slot 3/Ogro, 8 Ultimate, 9 exame, 10 Guardião. Tutoriais e diálogos disparam na fase certa (D-03 corrigido).
- [ ] Slots 1–2 sem custo de aura (só cooldown 6 s/8 s); Slot 3 = 15 de aura + 10 s; Ultimate só com barra cheia (100).
- [ ] Os 7 inimigos com HP/dano/cooldown/aura da tabela do 03 §5.2, telegrafia ≥0,45 s (pesados ≥0,75 s), limites de ativos por encontro respeitados (máx. 3 no início → 5 no fim; ≤2 controle/suporte).
- [ ] Números moram em dados editáveis (`.tres`, conforme D-06), nenhum valor de balanceamento hardcoded em script de cena — verificável por busca no código.
- [ ] Pastas conforme árvore única (D-05): estrutural em inglês `snake_case`, conteúdo PT sem acentos; nenhum caminho com acento ou espaço.

### 3.2 Bloqueantes — jogabilidade e plataformas
- [ ] Fases 1–10 jogáveis do início ao Guardião sem travar, sem queda infinita, sem checkpoint inválido; morrer repete no máximo ~90 s de conteúdo dominado.
- [ ] Libras: mover, pular, esquiva (invulnerável 0,22 s, cooldown 0,65 s), N-N-N, cima, frente, baixo, Slots 1–4 — responsivos em teclado, gamepad e toque.
- [ ] 60 fps em PC modesto **e** em aparelho mobile intermediário real (não só emulador), nas cenas mais pesadas (fase 9 e arena do Guardião). Registrar modelo do aparelho e fps mínimo observado.
- [ ] 1920×1080 responsivo sem cortar HUD/arena; áreas seguras respeitadas; botões de toque ≥64 px, configuráveis, sem cobrir telegrafias; retrato pede paisagem.
- [ ] Save/checkpoint: progresso persiste entre sessões; morte volta ao checkpoint com vida cheia e aura em 50 (regra do 03).
- [ ] HUD legível: vida, aura, Slots com recarga, combo (marcos 10/25/50/100), barra do chefão com marcas de limiar — sem cobrir a ação.

### 3.3 Bloqueantes — aprendizagem e sensação (playtest do 03 §6)
- [ ] Playtest com 5–8 jogadores por plataforma, perfil misto (incl. ≥2 sem familiaridade com hack and slash), **sem explicação prévia** dos golpes.
- [ ] Maioria conclui fases 1–3 sem ajuda externa; nenhum golpe direcional fica não descoberto pela maioria.
- [ ] Tempo médio por fase comum entre 3–5 min; acima de 6 min = investigar (confusão ou HP).
- [ ] Todos os direcionais e slots aparecem em uso natural (telemetria `attack_used`/`slot_used`); se só N-N-N é usado, o balanceamento reprovou.
- [ ] Guardião: mortes diminuem após aprender padrões; jogador sabe dizer o que o atingiu; duração da luta 2–3,5 min para quem aprendeu.
- [ ] Sensação de combate conferida contra o retorno do Alexsandro sobre o protótipo HTML (pendência do 01 — sem esse retorno, Marco 1 não fecha de verdade).
- [ ] Relatório de playtest entregue com ajustes priorizados e decisão registrada: seguir para escala ou corrigir (portão do 01, V-07).

### 3.4 Não-bloqueantes para a fatia (mas registrados)
- [ ] Arte final à mão pode entrar depois do placeholder, desde que silhueta/telegrafia já sejam legíveis no placeholder.
- [ ] Áudio final pode ser kit mínimo (tema Estágio 1, tema Guardião, SFX do Libras); mixagem testada em alto-falante de celular e fone.
- [ ] Acessibilidade básica presente: legendas ligadas por padrão, remapeamento, redução de flashes/tremor. Itens avançados podem esperar, mas a estrutura (strings com chaves) nasce agora.

### 3.5 Roteiro mínimo de verificação quando o Antigravity entregar código
Ordem importa: do barato/automático para o caro/manual. Qualquer passo reprovado devolve a entrega com o item citado — sem "quase".

1. **Inventário:** listar árvore de pastas e comparar com a árvore única (D-05); buscar acentos/espaços em caminhos; conferir que `project.godot` abre sem erro e a versão do Godot é a registrada (ver lacuna L-01).
2. **Busca por números proibidos:** `grep` no projeto por `1.2` em contexto de combo, `50%`/`0.5` em invocação do Guardião, `vulto` em cena/dado do Guardião, valores de HP/dano dentro de `.gd` de cena. Achou = reprovado até justificar.
3. **Conferência de dados:** abrir os `.tres` do Libras, dos 7 inimigos e do Guardião e bater campo a campo com as tabelas do 03 §5.1–§5.3 (HP, dano, cooldown, aura, limiares 65/35, tetos de invocação).
4. **Cenas de teste isoladas:** rodar `tests/test_player`, `test_combat`, `test_enemy_ai`, `test_boss` (02) — cada sistema funciona sozinho antes de testar o jogo inteiro.
5. **Smoke test jogável:** jogar fases 1, 5, 8 e 10 inteiras (estreia, meio, Ultimate, chefão) em PC/teclado; repetir fase 10 em mobile real. Cronometrar fases e luta do Guardião.
6. **Teste dirigido do Guardião:** com debug/dano controlado, levar o HP a 66% (nada invoca), 64% (invoca Lobos, máx. 2 ativos), forçar invocações até o teto de 4, levar a 34% (nenhuma invocação nova). Registrar.
7. **Teste dirigido de combo/slots:** acertar, esperar 1,5 s, acertar (contador mantém); esperar 1,7 s (zera). Slot 1/2 sem aura disparam; Slot 3 sem 15 de aura não dispara; Ultimate sem barra cheia não dispara.
8. **Save/checkpoint:** morrer antes e depois de checkpoint; fechar e reabrir o jogo; progresso e slots equipados persistem; save corrompido/ausente não trava o jogo.
9. **Desempenho:** fps mínimo nas fases 9–10 em PC e mobile de referência; contagem de partículas dentro do orçamento do 04 (≤150 ambiente, ≤40 por golpe no mobile).
10. **Regressão de especificação:** reler os critérios de aceite da tarefa entregue (02) e do marco (01) marcando um a um com evidência (arquivo, dado ou observação de jogo). Handoff sem "como verificar" é devolvido (regra do próprio 01 §4.3).

---

## 4. Lacunas — o que nenhum entregável cobre

| # | Lacuna | Por que importa | Quem deveria cobrir |
|---|---|---|---|
| L-01 | **Versão exata do Godot 4** (4.2? 4.3? 4.x mais recente?) e política de atualização | Antigravity pode gerar projeto numa versão e a equipe abrir em outra; export mobile muda entre versões | 02 (uma linha + registro no README) |
| L-02 | **Reconciliação da história** (D-04): Drácula/Mary/ritual × fragmentos/Auras/Soberano; mapeamento Libras=filho, Príncipe=amigo | Sem isso, narrativa dos estágios 2–5 e desfecho nascem errados | **[decisão do Alexsandro]**, depois 05 reescreve |
| L-03 | **Os 28 inimigos dos estágios 2–5 não têm nome nem ficha** (só os 7 arquétipos) | Marco 4 do 01 pressupõe produzi-los; arte/balanceamento não têm o que produzir | Game design + 03 (fichas por estágio) |
| L-04 | **Golpes/Slots dos outros 4 heróis** (só Libras detalhado; 04 dá silhueta, 05 dá voz) | Segundo herói entra no Marco 3 sem especificação de combate | Game design + 02/03 |
| L-05 | **Ordem e condição de desbloqueio dos heróis** (01: "segundo herói" sem dizer qual; 05 sugere foco por estágio, sem regra) | Afeta narrativa, arte e save | **[decisão do Alexsandro]** + 01 registra |
| L-06 | **Progressão/economia**: XP/nível? equipamentos? moeda? poções compráveis ou só drops? fragmentos são colecionável ou chave? | 03 dá recompensas por fase sem sistema que as consuma; risco de inventar sistema no meio da produção | Game design |
| L-07 | **Escala de balanceamento além da fatia**: como HP/dano crescem nas 151 fases e nos 16 chefões; diferenças Normal × Pesadelo em números | 03 cobre 1–10; 01/05 citam dificuldades sem valores | 03 (curva) antes do Marco 3 |
| L-08 | **Troca de herói**: pode trocar no meio da fase? Só no mapa/preparação? Coop/multiplayer existe? | Muda arquitetura (02), UI (04) e level design (03); ninguém afirma nem nega | **[decisão do Alexsandro]** |
| L-09 | **Aparelho mobile de referência nomeado** e PC mínimo | "60 fps em mobile intermediário" não é verificável sem modelo | 02/QA |
| L-10 | **Versionamento**: onde vive o repositório, Git LFS para arte/áudio, quem integra o que o Antigravity gera | Arte à mão em PNG 2× + atlas estoura repositório comum rápido | 01/02 |
| L-11 | **Licenças**: fontes góticas, música/SFX de terceiros, registro de origem (01 cita o risco, ninguém entrega o registro) | Problema legal só aparece no lançamento | 04/05 (lista com licença por asset) |
| L-12 | **Classificação etária, preço/monetização, lojas-alvo concretas** | 01 Marco 6 lista tarefas sem nenhuma decisão prévia; afeta conteúdo (sangue) desde já | **[decisão do Alexsandro]** |
| L-13 | **Testes automatizados/CI**: 02 prevê cenas de teste manuais; nenhum teste que rode sozinho a cada entrega | Verificação vira só manual e não escala para 151 fases | 02 |
| L-14 | **Protótipo HTML sem avaliação registrada** (01: "aguarda avaliação do usuário") | É a calibragem oficial de velocidade/peso/dificuldade do Marco 1; sem ela, números do 03 são chute bem-intencionado | Alexsandro joga e retorna |
| L-15 | **Acessibilidade × balanceamento**: janela de combo ajustável (05) muda o 1,6 s travado — quais são os limites do ajuste? | Sem limites, QA não sabe o que testar | 03 + 05 juntos |
| L-16 | **Localização**: chaves de string e glossário citados (05), mas nenhum arquivo/glossário entregue; nomes de fase divergentes (D-09) agravam | Retrabalho se texto nascer hardcoded | 05 entrega glossário na fatia |
| L-17 | **Orçamento total de arte**: quadros por personagem existem (04), mas ninguém soma o total (5 heróis + 35 inimigos + 16 chefões + 5 kits) nem estima prazo/custo | É o gargalo nº 1 do projeto (01 §6) sem número | 04 + 01 |

---

## 5. Ordem sugerida de correção (antes do Marco 0 fechar)

1. **Decisões do Alexsandro:** história (D-04/L-02), nomes de fase (D-09), desbloqueio de heróis (L-05), troca de herói/coop (L-08). Sem a primeira, o resto anda; sem ela, narrativa trava.
2. **Correções de documento (baratas, fazer já):** combo 1,6 no 02 (D-01); Guardião Lobos/65-35 no 02/04/05 (D-02); ordem de ensino no 05 (D-03); árvore de pastas única (D-05); fonte de dados única (D-06); custo de aura no 02 (D-07); "no mínimo" → exato (D-08); golpes de inimigo no 04 (D-10).
3. **Só então** gerar prompts do Antigravity — prompt gerado a partir de documento divergente produz código divergente com aparência de certo.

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
