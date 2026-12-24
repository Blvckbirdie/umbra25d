# Blood Song — Agente M-02: Ferramentas de Produção

> Lado do M. Missão: especificar e prototipar as ferramentas que os dois
> lados (M e Blvckbirdie) usam para não divergir — (a) pipeline de dados
> CSV → `.tres` e (b) validador de pacote/consistência.
>
> **Status: proposta + protótipo funcional testado.** Nada aqui decide
> sozinho a questão aberta "CSV em `dados/` vs `.tres` em `data/` como
> fonte" — a seção 6 lista o que depende do Alexsandro e do outro lado.
> O protótipo assume a sugestão já registrada do M (CSV editável gera
> `.tres`) só para ser testável; se a decisão for outra, o validador
> continua útil e o conversor vira exportador opcional.
>
> Fontes lidas para esta especificação:
> `02-programacao-godot.md` (estrutura, classes de dados §3.6/§8.1,
> convenções §7) e `03-level-balance-qa.md` (fases 1–10, curva §4,
> tabelas de números-base §5), mais a estrutura de pacote e o registro
> de ferramentas de `01-coordenacao-antigravity.md` (§2 e §4.5).
> Decisões travadas respeitadas: 151 fases, 16 chefões com Lúcifer na
> fase 151, 5 heróis (Libras, Príncipe, Morgana, Elfa, Anão Guerreiro),
> fatia vertical fases 1–10 primeiro, pastas estruturais em inglês
> `snake_case`, nomes de conteúdo em português sem acentos.

**Registro da ferramenta** (exigido pelo `01` §4.5): faz validação de
consistência e geração de recursos de dados; vive, por enquanto, em
`files/agentes-m/ferramentas/` e o destino proposto é `tools/` do
projeto Godot (pasta já reservada no `02` §2); usam os dois lados e o
Antigravity; entra no fluxo antes de todo handoff e antes de qualquer
prompt que consuma números de balanceamento.

---

## 1. Divergências encontradas nas fontes (o motivo das ferramentas)

Ler `01`+`02`+`03` lado a lado já mostra por que um validador é
necessário: os documentos divergem entre si em pontos que viram bug se
cada lado implementar o seu. Nenhuma foi "resolvida" aqui — estão
marcadas para decisão (seção 6) e, onde deu, o validador detecta.

| # | Divergência | Fontes |
|---|---|---|
| D-1 | Fonte dos números: CSV em `dados/` (herois, inimigos, chefões, fases, balanceamento) vs `.tres` em `data/` editável no inspetor | `01` §2 vs `02` §1/§3.6 |
| D-2 | Árvore de pastas: pacote em português (`dados/`, `assets/personagens/`, `projeto-godot/cenas|scripts|recursos|testes`) vs projeto em inglês (`data/`, `scenes/`, `src/`, `tests/`, `tools/`) | `01` §2 vs `02` §2 |
| D-3 | `chefões.csv` e `assets/chefões/` com acento, violando a regra "sem acentos" do próprio documento | `01` §2 vs `01` regra 3 do pacote |
| D-4 | Janela de combo: 1,2 s ("sugestão inicial") vs 1,6 s | `02` §4.1/§8.4 vs `03` §5.1 |
| D-5 | Fases do Guardião: limiares genéricos 67%/33% vs 65%/35% específicos | `02` §4.3/§8.1 vs `03` §5.3 |
| D-6 | Invocação do Guardião: "invoca vultos acima de 50% de vida" vs até 2 Lobos por vez, máx. 4, só na fase B (65–35%), nenhuma na C | `02` §3.3/Tarefa 10 vs `03` fase 10/§5.3 |
| D-7 | Teto de ativos simultâneos: princípio diz "no fim da fatia, no máximo 5"; a tabela da curva usa no máximo 4 nas fases 2–9 | `03` princípio 4 vs `03` §4 |
| D-8 | Totais de inimigos por fase não fecham com os trechos descritos: fase 5 soma 5 Espíritos nos trechos, total diz 4; fase 6 soma 4 Druidas, total diz 3; fase 8 soma 9 Lobos contando o tutorial, total diz 7 | `03` §3 vs `03` §4 |
| D-9 | `EnemyData.damage` singular não comporta os golpes múltiplos do `03` (Lobo mordida 8/investida 10; Sapo salto 6/explosão 12/veneno 3/s; Druida raiz 6/cura 18) e faltam campos que o `03` usa: cooldown, aura ao derrotar, telegrafia, peso de pressão (Ogro = 2 vagas) | `02` §8.1 vs `03` §5.2 |
| D-10 | `AttackData` pede janela ativa (`active_start`/`active_duration`), `knockback: Vector2` e `stun_time`; o `03` só dá dano, tempo total, cooldown e custo — janela ativa e knockback não têm valor em nenhuma fonte | `02` §8.1 vs `03` §5.1 |
| D-11 | `LevelData.waves: Array[WaveData]`, mas `WaveData` não existe na lista de classes nem em `src/data/`; checkpoints/objetivo citados no §3.6 somem no esqueleto do §8.1 | `02` §3.6 vs `02` §8.1 |
| D-12 | `HeroData` não tem onde guardar metade dos números do Libras (pulo, esquiva, ganhos de aura, poção, janela de combo) e `base_damage` duplica o dano que já vive por golpe; `aura_color: Color` exige um hexadecimal que nenhuma fonte define (só "vermelha/azul/roxa/verde/amarela") | `02` §8.1 vs `03` §5.1 |
| D-13 | `balanceamento.csv` do `01` duplica dano/HP/cooldown/aura que já estariam em herois/inimigos/chefões — duas fontes para o mesmo número | `01` §2 |
| D-14 | Grafia de estágio: `estagio1` (sem separador) em assets/cenas vs `fase_001` (com separador e zero à esquerda) | `02` §2 |

Consequência prática: **antes de gerar qualquer `.tres`, as classes de
dados precisam dos campos propostos na seção 3.4** — o Godot descarta
silenciosamente, ao carregar/salvar, propriedade que não existe na
classe do recurso. Gerar `.tres` com campo a mais sem ajustar a classe
é perder número sem erro nenhum.

---

## 2. Princípios das duas ferramentas

1. **Uma fonte, gerados descartáveis.** Se o CSV for a fonte, `.tres`
   nunca se edita à mão; se o `.tres` for a fonte, CSV vira relatório
   gerado. O que não pode é os dois serem editáveis (é o D-13 em escala).
2. **Rodar sem abrir o Godot.** Python 3, só biblioteca padrão, sem
   rede: roda igual nos dois lados, no Antigravity e em CI, e o
   relatório sai em texto colável num handoff.
3. **Erro com endereço.** Todo achado traz código estável, arquivo,
   linha e coluna — quem recebe corrige sem caçar.
4. **Não inventar número.** Campo sem valor na fonte fica vazio,
   `status` marca a linha (`completo|parcial|pendente`) e a ferramenta
   avisa/pula em vez de preencher com chute.
5. **Determinístico e idempotente.** Mesma entrada gera o mesmo arquivo
   byte a byte; rodar de novo não suja o diff do Git.

### Onde roda: Python, não GDScript `@tool` (proposta justificada)

| Critério | Python (proposto) | GDScript `@tool`/plugin do editor |
|---|---|---|
| Quem executa | Qualquer lado, CI, Antigravity, sem projeto aberto | Só com o projeto Godot aberto e classes compilando |
| Validação de pacote (docs, CSV, nomes) | Direta | Fora do alcance natural do editor |
| Risco | Formato `.tres` escrito à mão pode divergir do que o Godot salvaria (uids, ordem) | Zero: usa `ResourceSaver` |
| Mitigação do risco | Gerar só campos escalares/texto/lista + `ext_resource` de cena; quando o projeto existir, teste de fumaça headless abre os `.tres` gerados | — |

Recomendação: núcleo em Python; se um dia quiserem botão no editor, um
dock fino em GDScript chama o mesmo script via `OS.execute`. A lógica
não duplica. (Se a decisão de stack mudar — ver seção 6, item 7 — o
núcleo Python continua servindo como validador do pacote.)

---

## 3. Ferramenta A — pipeline CSV → `.tres`

### 3.1 Fluxo de uso

```text
editar dados/*.csv  →  validar_pacote.py (0 erros)  →  csv_para_tres.py --dry-run
                    →  csv_para_tres.py  →  revisar diff dos .tres  →  commit CSV + .tres juntos
```

- Commitar CSV **e** `.tres` gerados juntos: quem abre o projeto no
  Godot/Antigravity não precisa rodar Python para ter os dados, e o
  diff mostra o efeito do ajuste de número.
- `--dry-run` lista o que seria gerado/pulado sem escrever.
- Manifesto `data/.geracao.json` guarda o hash de cada `.tres` gerado.
  Se alguém editou um `.tres` à mão, o conversor **recusa sobrescrever**
  (exit 1, `[CONFLITO]`) até rodarem com `--forcar` — edição manual em
  arquivo gerado é exatamente a divergência que queremos impedir.
- Escrita atômica (temporário + rename): interromper no meio não deixa
  `.tres` truncado.
- Linha `status != completo` é pulada e relatada (`[PULADO]`): os 4
  heróis sem números e o Lúcifer não geram recurso com chute.
- Campo vazio em linha completa é omitido do `.tres` e relatado
  (`[AVISO] campos omitidos`), nunca vira zero silencioso.

### 3.2 Convenções do CSV

- UTF-8, cabeçalho na linha 1, separador `,`, decimal com ponto
  (`5.2`). O leitor aceita `;` + vírgula decimal (planilha pt-BR) na
  entrada, mas o arquivo oficial no repositório é `,`/ponto — decidir
  na seção 6, item 3.
- Lista dentro da célula separada por `|` (ex.: `0.65|0.35`).
- `id` em `snake_case` sem acentos é a chave de tudo (arquivo, cena,
  referência entre tabelas); `nome_exibicao` carrega o português com
  acentos ("Lobo de Raízes", "Príncipe").
- `status`: `completo` (números da fonte presentes), `parcial`,
  `pendente` (só identidade). Campo de balanceamento só é obrigatório
  em linha completa.
- `nota` é texto livre para registrar divergência/origem do número —
  é onde o exemplo guarda "janela_combo 1.6 do 03; 02 sugere 1.2".

### 3.3 Esquemas propostos (só o necessário à fatia vertical)

Seis tabelas. Diferenças para o `01` §2: `chefões.csv` → `chefoes.csv`
(D-3); `balanceamento.csv` **sai** (D-13) e entram `ataques.csv` e
`fase_ondas.csv`, porque golpe e onda são relações 1‑para‑muitos que
não cabem numa célula sem virar texto imparseável (D-9/D-11).

**`herois.csv`** — 5 linhas; só o Libras completo na fatia vertical.
Campos: `id, nome_exibicao, cor_aura, status, jogavel_fatia_vertical,
hp_max, velocidade_corrida_ms, altura_pulo_m, tempo_apice_pulo_s,
esquiva_distancia_m, esquiva_duracao_s, esquiva_invulneravel_s,
esquiva_cooldown_s, aura_max, aura_por_golpe_basico,
aura_por_golpe_direcional, aura_ao_receber_dano, aura_ao_morrer,
pocao_cura_menor_hp, janela_combo_s, cena_visual, nota`.
Valores do Libras direto do `03` §5.1: HP 100, corrida 5,2 m/s, pulo
2,4 m/ápice 0,38 s, esquiva 3,2 m em 0,28 s (invulnerável 0,22 s,
cooldown 0,65 s), aura 0–100 (+3 golpe básico, +4 direcional, +2 ao
receber dano, volta a 50 ao morrer), poção menor +35 HP, janela de
combo 1,6 s (com a divergência D-4 anotada na `nota`).

**`inimigos.csv`** — 7 linhas do Estágio 1. Campos: `id,
nome_exibicao, estagio, arquetipo, fase_introducao, status, hp_max,
velocidade_ms, alcance_percepcao_m, cooldown_ataque_s, telegrafia_s,
aura_recompensa, peso_pressao, cena, nota`. `arquetipo` usa os valores
do `02` §8.1 (`melee, ranged, fast, tank, controller, explosive,
support` — um de cada no estágio). Do `03` §5.2: Lobo HP 32/3,4 m/s/
cd 1,4/aura +4; Corvo 24/3,0/2,2/+4; Vulto 28/rajada 7,0/2,6/+5;
Ogro 110/1,6/2,8/+8 e `peso_pressao=2`; Espírito 40/1,8/3,5/+6;
Sapo 20/velocidade **vazia** (fonte diz só "saltos curtos")/2,0/+4;
Druida 56/2,2/4,0 (raiz; cura tem cooldown próprio)/+8.
`alcance_percepcao_m` e `telegrafia_s` ficam vazios nas 7 linhas: o
`02` pede o primeiro e o `03` só fixa o mínimo de telegrafia (0,45 s),
sem valor por inimigo. O validador avisa; ninguém inventa.

**`ataques.csv`** — um golpe por linha, de herói, inimigo ou chefão
(27 linhas na fatia). Campos: `id, dono_tipo, dono_id, nome_exibicao,
tipo, status, fase_desbloqueio, dano, tempo_total_s,
inicio_janela_ativa_s, duracao_janela_ativa_s, knockback_x,
knockback_y, atordoamento_s, custo_aura, cooldown_s, telegrafia_s,
pesado, efeito_tipo, efeito_valor, efeito_duracao_s, vfx_cena, sfx,
nota`. Do `03`: Libras neutro 8/8/12, cima 10, frente 12, baixo 18,
Slot 1 dano 16/cd 6, Slot 2 20/cd 8, Slot 3 22/cd 10 + 15 de aura,
Slot 4 60/100 de aura; desbloqueios nas fases 1/2/3/4/5/6/7/8 conforme
o desenho das fases. Inimigos com golpes múltiplos viram linhas
separadas (mordida/investida, projétil/bicada, salto/explosão/veneno
3/s por 4 s, raiz com prisão 0,8 s, cura 18 cd 6). Guardião: pancada
16/telegrafia 0,80, raízes 12/0,75 + prisão 0,7, pisada 14/0,70,
cipós 12/0,60. `inicio/duracao_janela_ativa` e `knockback` vazios em
todas as linhas (D-10) — é o maior buraco de dados da fatia vertical.

**`chefoes.csv`** — Guardião completo + Lúcifer `pendente` (só o que é
travado: fase 151, limiar `0.5`). Campos: `id, nome_exibicao, fase,
estagio, status, hp_max, limiares_fase, fraqueza,
invocacao_inimigo_id, invocacao_max_simultaneos, invocacao_max_total,
janela_pos_invocacao_s, cena, nota`. Guardião do `03` §5.3: HP 650,
limiares `0.65|0.35`, fraqueza fogo (`02` Tarefa 10), invoca
`lobo_de_raizes` até 2 simultâneos/4 no total, janela pós-invocação
1,8 s — com D-5/D-6 anotados na `nota`. Os outros 14 chefões **não**
entram como linha inventada; entram quando tiverem nome/fase definidos.

**`fases.csv`** — 10 linhas. Campos: `numero, id (fase_001…),
nome_exibicao, estagio, status, duracao_alvo_min_s,
duracao_alvo_max_s, max_ativos, inimigos_total_esperado,
novidade_golpe, novidade_inimigo_id, chefao_id, recompensa,
ondas_status, nota`. Duração, `max_ativos` e total vêm da curva do
`03` §4 (fase 1: 180 s/3 ativos/6 inimigos … fase 9: 300 s/4/18;
fase 10: 180–300 s/3/1 + invocados). `ondas_status=parcial` nas fases
2–10 enquanto D-8 não for reconciliado; só a fase 1 está `completo`.

**`fase_ondas.csv`** — composição por arena/onda. Campos:
`fase_numero, ordem, arena, inimigo_id, quantidade, ponto_spawn,
hp_override, nota`. Exemplo real, fase 1 (`03` §3): tutorial 1 Lobo
com `hp_override=24`, onda 1 com 2, onda 2 com 3 — soma 6, fecha com
`inimigos_total_esperado`. `ponto_spawn` fica vazio: ponto de spawn é
decisão de cena, não de tabela; a tabela diz *o quê e quantos*, a cena
diz *onde* (a confirmar, seção 6 item 5).

### 3.4 Formato do `.tres` gerado e campos a acrescentar nas classes

Destino conforme `02` §2: `data/heroes/<id>.tres`,
`data/enemies/<id>.tres`, `data/attacks/<id>.tres`,
`data/bosses/<id>.tres`. Exemplo real gerado pelo protótipo:

```ini
[gd_resource type="Resource" script_class="EnemyData" load_steps=3 format=3]

[ext_resource type="Script" path="res://src/data/enemy_data.gd" id="1"]
[ext_resource type="PackedScene" path="res://scenes/enemies/estagio1/lobo_de_raizes.tscn" id="2"]

[resource]
script = ExtResource("1")
display_name = "Lobo de Raízes"
stage = 1
archetype = &"melee"
introduction_level = 1
max_health = 32
move_speed = 3.4
attack_cooldown = 1.4
aura_reward = 4
pressure_weight = 1
scene = ExtResource("2")
```

Sem `uid`: o Godot 4 aceita e atribui ao abrir/salvar; gerar uid à mão
criaria colisão. Limiares viram `phase_thresholds =
Array[float]([0.65, 0.35])`; cena/áudio viram `ext_resource`;
`knockback` só entra como `Vector2(x, y)` se os dois componentes
existirem no CSV.

Campos que o conversor emite e que **precisam ser acrescentados** às
classes do `02` §8.1 antes do consumo (senão são descartados):
`HeroData`: `aura_color_name` (substituindo ou antecedendo
`aura_color: Color` até o hex existir), `jump_height`,
`jump_apex_time`, `dodge_*`, `max_aura`, `aura_per_basic_hit`,
`aura_per_directional_hit`, `aura_on_damage_taken`, `aura_on_death`,
`small_potion_heal`, `combo_window` — e remover `base_damage` (D-12).
`EnemyData`: `introduction_level`, `attack_cooldown`,
`telegraph_time`, `aura_reward`, `pressure_weight` — e remover
`damage` singular (D-9; dano vive em `ataques.csv`/`AttackData`).
`AttackData`: `owner_type`, `owner_id`, `kind`, `total_time`,
`telegraph_time`, `is_heavy`, `effect_type/value/duration`.
`BossData`: `stage`, `summon_enemy_id`, `summon_max_alive`,
`summon_max_total`, `summon_vulnerable_window`.
Falta ainda ligar herói→golpes e chefão→golpes no recurso (hoje
`HeroData.neutral_attacks/slots` são `Array[AttackData]`): proposta é
o conversor preencher essas referências a partir de `ataques.csv`
(`dono_id` + `tipo`) numa segunda passada — não está no protótipo.

**Fases não são convertidas no protótipo**, de propósito:
`LevelData.waves` é array de sub-recursos `WaveData` aninhados e a
classe nem existe (D-11). Especificação para quando existir:
`data/levels/fase_001.tres` com um `[sub_resource]` por linha de
`fase_ondas.csv` (`enemy_id`, `quantity`, `spawn_point`,
`hp_override`), mais `level_number, stage, max_active,
target_duration_min/max, boss_id, reward`. Checkpoint e objetivo
continuam na cena até alguém definir o formato.

### 3.5 Tratamento de erro do conversor

| Situação | Comportamento |
|---|---|
| CSV ausente | `[ERRO] tabela ausente`, exit 1, nada escrito daquela tabela |
| Linha `pendente/parcial` | `[PULADO]` relatado, segue |
| Campo vazio em linha completa | Omitido do `.tres` + `[AVISO]` listando as omissões |
| `.tres` editado à mão | `[CONFLITO]`, exit 1, não sobrescreve sem `--forcar` |
| Valor não numérico em campo numérico | Hoje: exceção do Python. **Antes do uso real**: rodar o validador antes (ele aponta arquivo/linha/coluna) — o fluxo da seção 3.1 já exige isso |
| Referência quebrada (dono/cena) | Quem pega é o validador (`REF-*`); conversor não valida semântica |


---

## 4. Ferramenta B — validador de pacote/consistência

### 4.1 Modos e escopos

```bash
python3 validar_pacote.py <raiz> [--modo dados|pacote|projeto]
                          [--escopo fatia-vertical|completo]
                          [--estrito] [--json]
```

- `--modo dados` (padrão): nomenclatura de tudo sob a raiz + as 6
  tabelas em `dados/`.
- `--modo pacote`: + arquivos obrigatórios do pacote do `01` §2
  (`README.md`, `docs/00-decisoes-travadas.md`, `docs/01-coordenacao.md`,
  as 6 tabelas).
- `--modo projeto`: + obrigatórios do projeto Godot do `02` §2
  (`project.godot`, classes em `src/data/`, `scenes/main.tscn`,
  `tools/README.md`) e existência em disco das cenas referenciadas nos
  CSV (`res://…`).
- `--escopo fatia-vertical` (padrão): exige fases 1–10 contíguas, 7
  inimigos do Estágio 1 (um por arquétipo), Guardião na fase 10,
  Libras completo e jogável.
- `--escopo completo`: exige 151 fases, 16 chefões, 35 inimigos
  comuns, 5 heróis — hoje reprova, como deve ser; é o portão de fim
  de produção, não o do dia a dia.
- `--estrito`: aviso também reprova (para CI quando os buracos de
  dados D-10 forem preenchidos). `--json`: saída para outra ferramenta.

Exit codes: `0` sem erros, `1` com erros (ou avisos em `--estrito`),
`2` uso incorreto. Quando rodar: antes de todo handoff entre lados,
antes de prompt do Antigravity que consuma números, e no commit que
mexe em `dados/` (hook local ou CI — decidir, seção 6 item 6).

### 4.2 Catálogo de regras

Severidade: **ERRO** = quebra decisão travada, referência ou formato;
**AVISO** = fora da faixa observada na fonte ou buraco conhecido —
humano confirma, ferramenta não bloqueia.

| Código | Regra | Sev. |
|---|---|---|
| `NOM-01` | Nome de arquivo/pasta em `snake_case` sem acentos/espaços, com sugestão de correção (`chefões.csv` → `chefoes.csv`). Exceções: `README.md`, `project.godot`, `export_presets.cfg`, `.gitignore`, documentos numerados `NN-nome-com-hifen.md` | ERRO |
| `NOM-02` | Todo `id` e toda referência a id em `snake_case` sem acentos | ERRO |
| `NOM-03` | `fases.id` = `fase_NNN` com zero à esquerda coerente com `numero` | ERRO |
| `CSV-01/02` | Coluna obrigatória ausente / coluna fora do esquema | ERRO/AVISO |
| `CSV-03/06` | Células a mais que o cabeçalho / valor inválido para o tipo (inteiro, decimal, booleano, lista) | ERRO |
| `CSV-04` | Campo obrigatório vazio (`sempre`, ou de balanceamento em linha `completo`) | ERRO |
| `CSV-05` | Campo recomendado vazio em linha completa, agrupado por coluna (é o relatório dos buracos D-10) | AVISO |
| `CSV-07/08` | `status` fora de `completo\|parcial\|pendente` / id ou número duplicado | ERRO |
| `REF-01` | `ataques.dono_id` existe na tabela do `dono_tipo` | ERRO |
| `REF-02` | `chefoes.invocacao_inimigo_id` existe em `inimigos` | ERRO |
| `REF-03` | `fases.novidade_inimigo_id`/`chefao_id` existem; e o chefão está na mesma fase em `chefoes.csv` e em `fases.csv` | ERRO |
| `REF-04` | `fase_ondas` referencia fase e inimigo existentes | ERRO |
| `REF-05/06` | Caminho de cena começa com `res://` / cena existe no projeto (modo projeto) | ERRO |
| `NUM-01` | Faixa dura: HP ≥ 1, estágio 1–5, fase 1–151, dano/custo/cooldown ≥ 0, aura 0–100, `max_ativos` 1–5, quantidade ≥ 1 | ERRO |
| `NUM-02` | Faixa observada na fonte: HP de inimigo comum > 300, velocidade > 7,0 (rajada do Vulto é o teto do `03`), cooldown > 30, dano > 60 (Ultimate), HP de chefão fora de 100–5000 | AVISO |
| `NUM-03` | `arquetipo` dentro dos 7 valores do `02` | ERRO |
| `NUM-04` | Telegrafia ≥ 0,45 s; golpe `pesado` ≥ 0,75 s (`03` princípio 5) | ERRO |
| `NUM-05` | Cura de suporte maior que o combo neutro completo do herói (28) = risco de luta infinita (`03` fase 6); a do Druida é 18, passa | AVISO |
| `NUM-06` | `limiares_fase` decrescentes entre 0 e 1; invocação simultânea ≤ total | ERRO |
| `NUM-07` | Duração alvo da fase dentro de 3–5 min e min ≤ max | AVISO/ERRO |
| `NUM-08` | Inimigo não aparece em onda antes da `fase_introducao` (introdução gradual do `03`) | ERRO |
| `NUM-09` | Pressão da onda (Σ quantidade × `peso_pressao`) ≤ `max_ativos` da fase; controle+suporte simultâneos ≤ 2 (`03` princípio 4) | ERRO |
| `NUM-10` | Com `ondas_status=completo`, Σ quantidades = `inimigos_total_esperado` (é a regra que expõe D-8 quando as ondas forem preenchidas) | ERRO |
| `TRAV-01` | Herói dentro dos 5 travados e cor de aura exata (Libras vermelha, Príncipe azul, Morgana roxa, Elfa verde, Anão Guerreiro amarela) | ERRO |
| `TRAV-02` | Slot 4 (Ultimate) custa exatamente `aura_max` do herói | ERRO |
| `TRAV-03` | Lúcifer na fase 151 com limiares `[0.5]` | ERRO |
| `TRAV-04` | Escopo fatia vertical: fases 1–10, 7 inimigos/arquétipos do Estágio 1, Guardião na 10, Libras completo jogável | ERRO/AVISO |
| `TRAV-05` | Escopo completo: 151 fases, 16 chefões, 35 inimigos, 5 heróis | ERRO |
| `PAC-01/02` | Arquivo obrigatório do modo ausente / tabela ausente | ERRO |

Fora do alcance (continua sendo playtest/QA humano): sensação de
combate, justiça de telegrafia em tela, duração real da fase, arte.
O validador garante que os números *declarados* são coerentes; não que
são divertidos.

### 4.3 Saída do relatório

Texto, um achado por linha, resumo no fim — colável direto no handoff
do `01` §4.3, no campo "como verificar":

```text
[ERRO] NOM-01 dados/chefões.csv - nome fora de snake_case sem acentos: 'chefões.csv' (sugestao: 'chefoes.csv')
[ERRO] NUM-08 fase_ondas.csv:5 [inimigo_id] - ogro_de_lama so e introduzido na fase 7, mas aparece na 1
[ERRO] TRAV-02 ataques.csv:11 [custo_aura] - Ultimate (slot_4) deve custar a barra cheia (100.0), custa 80.0
[AVISO] CSV-05 ataques.csv [inicio_janela_ativa_s] - campo recomendado vazio em 27 linha(s) completa(s) ...

Resumo: 9 erro(s), 5 aviso(s) (modo=dados, escopo=fatia-vertical)
```

`--json` emite `{erros, avisos, achados:[{nivel, codigo, arquivo,
linha, coluna, mensagem}]}` para CI ou para o outro lado consumir sem
parsear texto. Mensagens sem acento de propósito: terminal do Windows
e log de CI não quebram encoding.

---

## 5. Protótipo entregue e testes realizados

Em `ferramentas/` (ao lado deste documento): `validar_pacote.py`
(548 linhas), `csv_para_tres.py` (255), `esquemas.py` (173, esquemas +
constantes travadas compartilhados), `README.md` e `exemplos/` com as
6 tabelas da fatia vertical preenchidas com os números reais do `03`
(`exemplos/ok/`) e a mesma base com erros plantados
(`exemplos/quebrado/`). Python 3.12, só biblioteca padrão.

Testes executados nesta entrega, com resultado:

| Teste | Resultado |
|---|---|
| Validador em `exemplos/ok` (fatia vertical) | **0 erros, 5 avisos, exit 0.** Os 5 avisos são os buracos reais da fonte: `alcance_percepcao_m` e `telegrafia_s` vazios nos 7 inimigos, `velocidade_ms` do Sapo, janela ativa vazia nos 27 ataques |
| Validador em `exemplos/quebrado` | **9 erros, exit 1** — pegou todos os plantados: `chefões.csv` com acento (NOM-01), id `corvo_do_pântano` (NOM-02) e as 3 referências que quebraram com ele (REF-01×2, REF-03), HP −5 (NUM-01), Ultimate a 80 (TRAV-02), Ogro em onda da fase 1 (NUM-08) e total da fase estourado (NUM-10) |
| Conversor em `exemplos/ok/dados` | **36 `.tres` gerados** (1 herói, 7 inimigos, 27 ataques, 1 chefão), **5 pulados** (4 heróis pendentes + Lúcifer), omissões relatadas por arquivo |
| Conversor `--dry-run` | Lista os 36 sem escrever nada |
| Idempotência | Segunda execução: mesmos 36 arquivos, 0 conflitos |
| `.tres` editado à mão | `[CONFLITO]`, exit 1, não sobrescreve; `--forcar` sobrescreve |
| `--escopo completo` nos dados da fatia | Reprova com 3× TRAV-05 (10/151 fases, 2/16 chefões, 7/35 inimigos) — esperado |
| `--modo pacote` sem `docs/` | 3× PAC-01 — esperado |
| `--estrito` em `exemplos/ok` | Exit 1 pelos 5 avisos — esperado |
| Sintaxe | `py_compile` nos 3 scripts: OK |

Não testado (não há como ainda): abrir os `.tres` gerados num projeto
Godot real — não existe projeto. É o primeiro teste a rodar quando a
Tarefa 1 do `02` §9 existir, idealmente headless em CI. Também foi o
validador que pegou um erro real meu durante a montagem do exemplo
(fase 9 com uma coluna faltando, deslocando `chefao_id`) — evidência
de que a regra `CSV-04`/`REF-03` funciona em dado não plantado.

---

## 6. O que depende de decisão (não decidido aqui)

Para o Alexsandro, com recomendação do M quando há uma:

1. **Fonte dos números: CSV gera `.tres`, ou `.tres` é a fonte?**
   (D-1, a questão aberta registrada.) Recomendação: CSV em `dados/`
   como fonte editável dos dois lados (diff legível, edição em
   planilha, validação sem Godot) gerando `data/**/*.tres` versionados.
   Se a escolha for `.tres` no inspetor, o validador precisa de um
   leitor de `.tres` e o conversor inverte o sentido.
2. **Uma árvore ou duas?** Pacote em português (`01`) + projeto em
   inglês (`02`) como pastas irmãs, ou repositório único com pastas
   estruturais em inglês e conteúdo em português sem acentos (contexto
   travado)? Recomendação: repositório único — `dados/` vira a única
   pasta de conteúdo em português ao lado de `data/`, `scenes/`,
   `src/`, `tools/`; some a duplicação `assets/personagens` vs
   `assets/heroes`. `chefões` → `chefoes` em qualquer cenário (D-3).
3. **Separador do CSV oficial**: `,` + decimal com ponto (padrão de
   programação) ou `;` + vírgula decimal (padrão da planilha pt-BR)?
   O leitor aceita os dois; o arquivo no Git deve ser um só.
4. **Divergências de número D-4 a D-8** (janela de combo 1,2 vs 1,6;
   limiares do Guardião; quem ele invoca e quando; teto de ativos 4
   ou 5; totais de inimigos das fases 5/6/8). São decisões de game
   design/QA do outro lado com o Alexsandro; o exemplo usa os valores
   do `03` e anota a divergência na coluna `nota`. Sem reconciliar
   D-8, `fase_ondas.csv` das fases 2–9 não fecha.
5. **Quem é dono do quê na fase**: tabela declara ondas/quantidades e
   cena declara spawn/checkpoint/geometria (proposta da seção 3.3), ou
   a tabela tenta declarar tudo? Recomendação: a proposta — é o que
   permite reutilizar o sistema nas 151 fases.
6. **Onde o validador roda por obrigação**: só manual antes do
   handoff, hook de pré-commit, ou CI? Recomendação: manual já,
   CI quando houver repositório; `--estrito` só depois de preencher
   janela ativa/knockback (D-10).
7. **Stack** (registrado, não é decisão aberta): Godot 4 com o Google
   Antigravity como a IA que constrói as partes efetivas do jogo, e os
   dois Muses produzindo conceitos e conteúdo detalhado para ele. As
   ferramentas servem exatamente a esse fluxo: o validador garante que
   o pacote que chega ao Antigravity está coerente, e o conversor
   entrega os números já no formato que o projeto consome.

Para o outro lado (Blvckbirdie), sem precisar do Alexsandro:

8. Confirmar os campos novos nas classes de dados (seção 3.4) e a
   remoção de `EnemyData.damage`/`HeroData.base_damage`, ou propor
   alternativa — sem isso o `.tres` gerado perde campo em silêncio.
9. Definir `WaveData` e o formato de checkpoint/objetivo (D-11) para
   o conversor passar a gerar `data/levels/fase_NNN.tres`.
10. Preencher ou agendar os buracos de dados: janela ativa e knockback
    dos 27 ataques, `alcance_percepcao_m` e telegrafia por inimigo,
    velocidade do Sapo, hexadecimal das 5 auras.
11. Grafia `estagio1` vs `estagio_1` (D-14) antes de a primeira cena
    ser criada — renomear depois quebra referência em `.tres`.

## 7. Próximos passos sugeridos (nesta ordem)

1. Alexsandro decide os itens 1–3 da seção 6; outro lado responde 8–11.
2. Reconciliar D-4 a D-8 numa passada só de game design/QA e atualizar
   os CSV de exemplo até `ondas_status=completo` nas 10 fases — o
   validador com `NUM-10` é o critério de fechamento.
3. Criar o repositório com a árvore decidida, mover `ferramentas/`
   para `tools/`, tabelas para `dados/`, e rodar
   `validar_pacote.py --modo pacote` como primeiro aceite.
4. Na Tarefa 1–3 do `02` §9, já criar as classes de dados com os
   campos da seção 3.4 e rodar o teste de fumaça: gerar os `.tres`,
   abrir o projeto headless, confirmar que nenhum campo foi descartado.
5. Segunda passada do conversor: ligar herói/chefão → ataques e gerar
   `data/levels/` quando `WaveData` existir.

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
