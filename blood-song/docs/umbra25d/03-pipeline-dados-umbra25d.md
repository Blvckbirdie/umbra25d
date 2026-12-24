# 03 — Pipeline de dados: CSV → Umbra25D

Reconciliação do pacote Blood Song de Godot 4 para o motor próprio
**Umbra25D** (decisão do Alexsandro em 2026-12-24). Frente: pipeline de
dados. Protótipo testado em `ferramentas/csv_para_umbra.py` (resultados
na §9).

**Regra desta frente:** nenhum formato interno do Umbra25D é inventado.
O que o dossiê técnico v1.1.0 (`~/workspace/user/files/umbra25d_dossie_tecnico.pdf`)
não expõe está marcado **[confirmar no repo]** e listado na §8.

---

## 1. O que o dossiê garante (e o que não garante)

Do dossiê v1.1.0 (2026-12-23, 121 arquivos, 7.625 checks):

| Fato do dossiê | Uso neste pipeline |
|---|---|
| `umbra::scene`: `SceneSerializer`, `TiledLoader`, "formato `.uscene` determinístico + JSON + `TuningHotReloader` + importador Tiled `.tmj` com mesclagem gulosa de tiles" | JSON é formato de primeira classe do motor e existe hot-reload de tuning → destino natural dos números de balanceamento |
| `.uscene`: leitura/escrita, "formato nativo de cenas (texto limpo para Git + hot-reload de física SoTN)" | Cenas de fase/chefão/inimigo vivem em `.uscene`; gerá-las a partir do CSV é possível **depois** de conhecer a sintaxe |
| `.tmj`/`.json` (Tiled): leitura, "importação direta de tilemaps e camadas de objetos" | Geometria de arena/tilemap é autorada no Tiled, não no CSV |
| `umbra_editor_cli`: `--interactive`, `--import-tiled`, **validador `.uscene`**, `--overlay` | Gate de CI: toda `.uscene` gerada passa pelo validador do próprio motor |
| `.usave` com CRC32, `.glb/.gltf`, `.png`, `.wav/.ogg` | Save e assets; fora do pipeline de dados, mas as referências de asset do CSV apontam para eles |
| Sem `.tres`, sem `res://`, sem GDScript | Todo o destino Godot morre (§5) |

O dossiê **não** expõe: sintaxe do `.uscene`, nome/caminho/chaves do JSON
que o `TuningHotReloader` observa, convenção de caminhos de asset, nem
se há um loader JSON genérico de dados de gameplay. Portanto a proposta
abaixo tem duas camadas: (a) o que já dá para gerar e testar hoje —
JSON determinístico com os nomes canônicos do CSV; (b) o encaixe final
no motor, pendente das amostras da §8.

## 2. Arquitetura proposta

```
dados/*.csv            FONTE EDITÁVEL ÚNICA (valores canônicos do 03)
  herois, inimigos, ataques, chefoes, fases, fase_ondas
        │
        ▼
validar_pacote.py      gate: nomenclatura, esquemas, referências,
  (reaproveitado, §6)  faixas, decisões travadas — erro ⇒ nada gera
        │
        ▼
csv_para_umbra.py      gerador determinístico (protótipo testado)
        │
        ├──► dados_umbra/*.json     tuning/dados p/ TuningHotReloader
        │      herois.json, inimigos.json, ataques.json,
        │      chefoes.json, fases.json (ondas aninhadas)
        │      + .geracao.json (manifesto sha256 origem→saída)
        │
        ├──► cenas/*.uscene         [confirmar no repo] fases/ondas e
        │      entidades, geradas só com a sintaxe conhecida e
        │      validadas por umbra_editor_cli
        │
        └──► mapas/*.tmj            autorados no Tiled (geometria de
               arena, camadas de objetos/spawn), importados via
               umbra_editor_cli --import-tiled; o CSV só referencia
               a arena pelo id
```

Princípios mantidos do pipeline Godot (eram bons e independem de motor):

1. **CSV é a fonte; gerado nunca se edita à mão.** Manifesto
   `.geracao.json` com sha256 detecta edição manual e recusa
   sobrescrever sem `--forcar`.
2. **Validação antes de escrever.** Erro de validação ⇒ zero arquivos
   escritos (sem saída parcial).
3. **Determinístico byte a byte** (ordenação estável, `sort_keys`,
   LF, UTF-8): diff de Git limpo, idempotência testável, e casa com o
   ".uscene determinístico / texto limpo para Git" do dossiê.
4. **Linha `status != completo` é pulada e relatada, nunca inventada.**
   Campo vazio é omitido e relatado. Número sem fonte continua vazio.
5. **Só biblioteca padrão do Python 3.10+**, sem rede: roda igual dos
   dois lados e em CI.

## 3. Fonte editável: as 6 tabelas CSV (sem mudança de valores)

Os valores canônicos do `03-level-balance-qa.md` §5 e os esquemas de
`agentes-m/ferramentas/esquemas.py` **não mudam** com a troca de motor:
heróis (5, aura travada), inimigos (35 = 7×5 estágios), ataques,
chefões (16, Lúcifer na 151 aos 50%), fases (151) e fase_ondas.
Convenções idem: UTF-8, `,` oficial (aceita `;` pt-BR na leitura),
decimal com ponto, lista com `|`, id snake_case sem acento,
`status: completo|parcial|pendente`.

### 3.1 Divergência a fechar: dois dialetos de CSV

Existem hoje duas famílias de CSV com esquemas diferentes:

- `agentes-m/ferramentas/exemplos/ok/dados/` — as 6 tabelas no esquema
  de `esquemas.py` (fatia vertical preenchida). **É a canônica deste
  pipeline**, porque é a que o validador e o gerador compartilham.
- `shared/` (pacote do Blvckbirdie) — `herois.csv`, `inimigos.csv`,
  `chefoes.csv`, `fases.csv`, `balanceamento.csv` (69 linhas de
  parâmetros) e `importar_dados.py`, com colunas próprias
  (ex.: `nome,aura,cor_aura_hex,papel,arma,...`).

Campos que só existem no dialeto `shared/` e precisam de destino no
esquema canônico antes de qualquer migração de dados reais:
`cor_aura_hex` (o `esquemas.py` só tem `cor_aura` textual — o hex era
justamente um campo proposto pendente no Godot), atributos 0–10
(`ataque/velocidade/alcance/defesa`), `papel`, `arma`, `dificuldade`, e
os parâmetros de `balanceamento.csv` que não têm coluna nas 6 tabelas.
**Decisão pendente:** fundir no esquema canônico (recomendado: colunas
novas opcionais em `herois.csv` + tabela `balanceamento` como 7ª
tabela gerando `balanceamento.json`) ou aposentar o dialeto `shared/`
após extrair esses campos. Até lá, o protótipo consome só o esquema
canônico; rodar sobre `shared/` reprova na validação (colunas fora do
esquema), o que é o comportamento correto — nada é convertido em
silêncio com perda.

## 4. Destinos consumíveis pelo Umbra25D

### 4.1 JSON de tuning/dados (gerável e testado hoje)

Um arquivo por tabela, envelope versionado:

```json
{
  "schema_version": 1,
  "tabela": "inimigos",
  "registros": [ { "id": "lobo_de_raizes", "hp_max": 32.0, ... } ]
}
```

- Nomes de campo = nomes canônicos do CSV (snake_case pt-BR). Se o
  `TuningHotReloader` esperar chaves próprias **[confirmar no repo]**,
  entra uma tabela de mapeamento CSV→chave do motor no gerador (como o
  `MAPA` do `csv_para_tres.py`, que traduzia para campos GDScript em
  inglês) — mudança localizada, sem tocar no CSV.
- Tipos conforme `esquemas.py`: inteiro/decimal/booleano/`lista_decimal`
  viram tipos JSON nativos (`limiares_fase: [0.65, 0.35]`).
- `knockback_x/y` → `"knockback": {"x": …, "y": …}` (só com os dois).
- `nota` é editorial e **não** entra no JSON.
- `fases.json` aninha `fase_ondas` como `"ondas": [...]` ordenadas por
  `ordem`, preservando `ondas_status` (fase completa com ondas parciais
  entra com as ondas existentes — o buraco fica visível, não maquiado).
- Referências de cena/asset: `res://scenes/enemies/estagio1/lobo_de_raizes.tscn`
  → referência lógica `enemies/estagio1/lobo_de_raizes` (remove
  `res://`, `scenes/` e extensão). É **proposta** a confirmar contra a
  convenção de assets do repo **[confirmar no repo]**; o CSV continua
  com `res://` até o validador ser atualizado (§6) — trocar os dois
  lados no mesmo commit.
- Fluxo de tuning: editar CSV → validar → gerar JSON → motor recarrega
  via `TuningHotReloader` (caminho observado **[confirmar no repo]**).
  Se o reloader observar um arquivo único de tuning em vez de uma
  pasta, o gerador ganha um modo "arquivo único" sem mudar o resto.

### 4.2 `.uscene` geradas para fases/ondas **[confirmar no repo]**

Destino natural de: composição de fase (arenas, ondas, spawns),
entidades (inimigo/chefão/herói com componentes) e ganchos de
`RoomScriptEngine`. **Não geramos `.uscene` neste protótipo** porque a
sintaxe não está no dossiê e inventá-la criaria um formato paralelo
inútil. Quando houver uma `.uscene` de amostra do repo:

1. `fases.json` (já gerado, com ondas aninhadas) vira a entrada do
   gerador de `.uscene` de fase — ou o gerador emite os dois a partir
   do CSV, com o JSON restrito a tuning numérico.
2. Toda `.uscene` gerada passa pelo validador do `umbra_editor_cli`
   no CI; falha do validador = falha do pipeline.
3. `.uscene` autorada à mão (level design) nunca é sobrescrita:
   mesmo manifesto/hash do JSON separa gerado de autorado. Se a fase
   precisar de edição manual + dados gerados, a composição é
   cena autorada referenciando dados gerados, não o contrário.

### 4.3 `.tmj` (Tiled) onde couber

Geometria não vai para CSV nem para JSON de tuning: tilemap, colisão e
camadas de objetos (pontos de spawn, gatilhos) são autorados no Tiled
e importados com `umbra_editor_cli --import-tiled`. O vínculo com o
pipeline é por **id**: `fase_ondas.arena` e `fase_ondas.ponto_spawn`
referenciam arena/objeto nomeados no `.tmj`. Hoje `ponto_spawn` está
vazio na fonte ("definido na cena"); com o Tiled ele ganha dono claro:
o nome do objeto na camada de objetos do `.tmj` da arena.

## 5. O que morre do pipeline Godot

| Morre | Por quê / substituto |
|---|---|
| `csv_para_tres.py` inteiro (255 linhas): serialização `.tres`, `[gd_resource]`, `ExtResource`, `StringName` (`&"..."`), `Array[float]`, `Vector2` textual, `load_steps` | Formato Godot; substituído por `csv_para_umbra.py` (JSON) |
| `MAPA` tabela→(pasta `data/heroes|enemies|…`, classe `HeroData`…, script `res://src/data/*.gd`, campos em inglês) | Classes GDScript não existem no Umbra25D; nomes canônicos do CSV vão direto ao JSON (mapeamento novo só se o reloader exigir, §4.1) |
| Um arquivo por registro (`<id>.tres`, 36 na fatia) | Um JSON por tabela (5 arquivos); registro é objeto no array. Se o motor preferir por-entidade **[confirmar no repo]**, é flag do gerador |
| `res://`, `.tscn`, `PackedScene`/`AudioStream` como tipos de referência | Referência lógica de asset (§4.1); `.uscene`/`.png`/`.ogg`/`.glb` reais no repo |
| `importar_dados.py` do `shared/` (CSV→`.tres` do outro dialeto) | Mesmo destino; a fusão de dialetos é a §3.1 |
| Modos `--modo projeto` do validador apontando para `project.godot`, `export_presets.cfg`, `src/data/*_data.gd`, `scenes/main.tscn` | Estrutura do repo Umbra25D (§6) |
| A ressalva "campo que não existir na classe GDScript é descartado pelo Godot" | Some o risco; entra o risco análogo: chave que o loader/reloader não conhece — coberto pela regra nova UMB-02 (§6) |
| `LevelData.waves: Array[WaveData]` (sub-recursos aninhados, classe inexistente — era o bloqueio de fases/ondas no Godot) | Ondas aninhadas em JSON hoje; `.uscene` de fase depois (§4.2). O bloqueio some |

**Sobrevive intacto:** `esquemas.py` (esquemas + constantes travadas),
o núcleo do `validar_pacote.py`, os exemplos `ok/`/`quebrado/`, e as
regras de segurança do gerador (valida antes, pula pendente, omite
vazio relatando, manifesto anti-edição-manual, escrita atômica,
determinismo).

## 6. Validação: mantida, adaptada, nova

### Mantida sem mudança (modo `dados`, já reaproveitada pelo protótipo)
NOM-01/02/03 (snake_case sem acento — `chefões.csv` continua erro),
CSV-01…08 (colunas, obrigatórios por status, tipos, duplicados),
NUM-01…10 (faixas, telegrafia mínima 0,45 s / pesada 0,75 s,
`max_ativos` ≤ 5, introdução de inimigo, soma de ondas = total da
fase), REF-01…04 (dono de ataque, invocação, novidades, ondas),
TRAV-01…05 (5 heróis e cores, Ultimate = 100 de aura, Lúcifer 151/50%,
totais 151/16/35, escopo fatia vertical). Nada disso é específico de
Godot — é regra do jogo.

### Adaptada (troca de motor)
- **REF-05**: `caminho deve começar com res://` → referência lógica
  válida (snake_case, sem extensão de motor) quando o CSV migrar de
  `res://…tscn` para a convenção do repo. Até lá, REF-05 fica como
  está e o gerador traduz (§4.1).
- **REF-06 / `--modo projeto`**: existência das cenas referenciadas →
  existência dos assets referenciados no repo Umbra25D
  (`.uscene`/`.tmj`/`.png`/`.ogg`/`.glb`), e obrigatórios do projeto =
  estrutura real do repo **[confirmar no repo]** (não `project.godot`).
- **OBRIGATORIOS pacote**: `dados/*.csv` continua; entra
  `dados_umbra/*.json` + `.geracao.json` como artefato gerado esperado.

### Nova (proposta, códigos UMB-*)
- **UMB-01 — gerado em dia:** regenerar em pasta temporária e comparar
  hashes com o manifesto; divergência (CSV mudou sem gerar, ou JSON
  editado à mão) reprova no CI. É a idempotência virando gate.
- **UMB-02 — chave conhecida:** toda chave do JSON gerado existe no
  conjunto que o loader/`TuningHotReloader` consome **[confirmar no
  repo]**; chave desconhecida é erro, não descarte silencioso.
- **UMB-03 — arena/spawn existem:** `fase_ondas.arena` tem `.tmj`
  correspondente e `ponto_spawn` (quando preenchido) é objeto nomeado
  na camada de objetos desse `.tmj`.
- **UMB-04 — `.uscene` válida:** toda `.uscene` gerada passa no
  validador do `umbra_editor_cli` (quando §4.2 existir).
- **UMB-05 — `schema_version`:** JSON gerado declara versão; loader
  recusa versão maior que a conhecida em vez de ler errado.
- **UMB-06 — sem órfão:** arquivo em `dados_umbra/` que não consta no
  manifesto (gerado de tabela/linha removida) é erro até ser apagado
  conscientemente — o `.tres` órfão era o furo análogo no Godot.

## 7. Fluxo de trabalho (quem faz o quê)

1. Balanceamento/level: edita `dados/*.csv` (planilha ou texto).
2. `python3 validar_pacote.py <raiz>` — 0 erros para prosseguir
   (avisos CSV-05 são campos sem fonte ainda, conhecidos).
3. `python3 csv_para_umbra.py dados/ dados_umbra/` — valida de novo
   internamente e gera; commit de CSV + JSON gerado juntos.
4. Geometria: Tiled → `.tmj` → `umbra_editor_cli --import-tiled`.
5. CI: validador (modo dados + projeto Umbra), UMB-01 (regenerar e
   comparar), validador `.uscene` do editor CLI, suíte do motor.
6. Tuning ao vivo: com o jogo aberto, repetir 1–3 e observar o
   `TuningHotReloader` aplicar **[confirmar no repo: caminho/chaves]**.

Destino proposto no repo do jogo: CSVs em `dados/`, gerados em
`dados_umbra/` (ou a pasta que o reloader observar), ferramentas em
`tools/` — nomes finais **[confirmar no repo]** contra a estrutura
existente do Umbra25D.

## 8. Confirmar no repo (bloqueios reais, em ordem)

1. **Amostra de `.uscene`** (uma cena de sala/chefão do sample) e a
   sintaxe de componentes/entidades → destrava §4.2.
2. **`TuningHotReloader`**: arquivo(s) observado(s), caminho, formato
   e chaves esperadas; recarrega o quê exatamente (só física SoTN,
   como diz a linha do `.uscene`, ou tuning de gameplay também?).
3. **Loader JSON de dados**: existe um genérico em `umbra::scene` ou o
   jogo (Blood Song sobre o motor) escreve o seu? Define se o envelope
   `{schema_version, tabela, registros}` fica ou vira o formato dele.
4. **Convenção de assets/caminhos** do repo (onde vivem cenas, mapas,
   sprites, áudio) → fecha a referência lógica da §4.1 e o REF-06 novo.
5. **CLI exata** do `umbra_editor_cli` para validar `.uscene` e
   `--import-tiled` (flags, exit codes) → gate de CI UMB-04.
6. **Estrutura do repo do jogo** sobre o motor (pastas `dados/`,
   `tools/`, onde o jogo lê dados em runtime; mobile fora do dossiê
   não afeta este pipeline).
7. Decisão da §3.1 (fusão dos dialetos de CSV / destino de
   `balanceamento.csv` e `cor_aura_hex`) — decisão do time, não do repo.

## 9. Protótipo: `ferramentas/csv_para_umbra.py` — testes reais

Implementado reusando `esquemas.py` e `validar_pacote.py` de
`agentes-m/ferramentas/` (importa `ler_csv`/`converter`/`Relatorio` e
executa o validador como gate; `--ferramentas-legado` aponta a pasta).
Saída de exemplo preservada em `ferramentas/exemplos-saida-ok/`.

**Exemplo `ok`** (`exemplos/ok/dados` → pasta temporária), exit 0:

- Validação: 0 erros, 5 avisos CSV-05 (os mesmos do pipeline Godot).
- Gerados: `herois.json` (722 B, 1 registro — Libras),
  `inimigos.json` (2.693 B, 7), `ataques.json` (9.720 B, 27),
  `chefoes.json` (542 B, 1 — Guardião, `limiares_fase: [0.65, 0.35]`,
  `cena: "bosses/guardiao_da_floresta"`), `fases.json` (4.859 B, 10
  fases, fase 1 com 3 ondas aninhadas incl. `hp_override: 24.0` do
  Lobo tutorial) + `.geracao.json`.
- Pulados e relatados: 5 linhas `pendente` (Príncipe, Morgana, Elfa,
  Anão Guerreiro, Lúcifer). 45 registros com omissões relatadas
  (campos vazios sem fonte: janela ativa, alcance de percepção etc.).

**Idempotência:** segunda geração em pasta separada produziu saída
**idêntica byte a byte** (`diff -r` limpo, sha256 iguais); regenerar
sobre a mesma pasta também exit 0 sem conflito.

**Exemplo `quebrado`**, exit 1: o validador apontou os **9 erros
plantados** (NOM-01 `chefões.csv`, NOM-02 `corvo_do_pântano`, NUM-01
`hp_max=-5`, TRAV-02 Ultimate a 80, REF-01 ×2, REF-03, NUM-08 Ogro na
fase 1, NUM-10 soma de ondas 7≠6) e o gerador **não escreveu arquivo
algum** (pasta de saída nem foi criada).

**Edição manual:** após adulterar `herois.json` gerado, regenerar
exit 1 com `[CONFLITO] herois.json: editado a mao desde a ultima
geracao` e o arquivo adulterado foi preservado (sem `--forcar`).

Limites honestos do protótipo: não gera `.uscene` (sintaxe
desconhecida, §4.2), não lê o dialeto `shared/` (§3.1), e o envelope
JSON é proposta até o item 3 da §8 ser confirmado.
