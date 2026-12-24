## Prompt 02 — Dados canônicos: CSV do pacote legíveis pelo jogo


- **ID:** `02-dados_canonicos` · **Marco:** 0 Fundação (F-03) · **Dono:** programação + balanceamento
- **Estado:** pronto · **Depende de:** 01 aceito · **Substitui:** parte de dados das Tarefas 3/5/7/8/9 Godot (`.tres` não existe aqui)

### 1. Objetivo
Os números canônicos da fatia vertical morarem em dados editáveis que o
jogo lê em runtime (ou em build, se for o mecanismo real do motor), com
validação automática — nenhum número de balanceamento hardcoded espalhado
pelo código dos prompts seguintes.

### 2. Contexto mínimo
- Fonte editável: CSV do pacote (`herois.csv`, `inimigos.csv`,
  `chefoes.csv`, `fases.csv`, `balanceamento.csv`), já reconciliados com os
  valores canônicos (combo 1,6 s; Slots 6 s sem custo / 8 s sem custo /
  10 s + 15 aura / barra cheia 100; Guardião 650 HP, 65/35%, Lobos só na
  fase B até 2/4; ordem de ensino fases 1–10).
- O motor tem, pelo dossiê: `.uscene` (texto, hot-reload de tuning),
  `TuningHotReloader`, JSON em `scene`, importador Tiled `.tmj`. **Qual**
  mecanismo serve para dados de balanceamento (herói, golpes, inimigos,
  chefão, ondas) é fato a confirmar no código/inventário do 00 — este
  prompt não pressupõe formato.
- Linhas `PENDENTE` dos CSV (heróis não jogáveis, chefões fora da fatia)
  não são dados da fatia vertical: não inventar valor para preencher.

### 3. Entradas
- Os 5 CSV acima (anexados por quem opera; conferir que são as versões
  reconciliadas — combo 1,6 e Guardião 65/35% presentes).
- Inventário do 00 (mecanismos de dados/tuning reais) e camada de jogo do 01.
- Tabelas do entregável 03 §5 (conferência humana dos mesmos números).

### 4. O que produzir
1. Decisão de formato fundamentada no inventário: usar o mecanismo real do
   motor se ele cobrir os dados da fatia; se não cobrir, o menor carregador
   na camada de jogo (ex.: ler os próprios CSV ou JSON gerado deles),
   reportando por que o mecanismo do motor não serviu. CSV continua sendo
   a fonte editável; qualquer formato gerado é artefato, não se edita à mão.
2. Dados da fatia vertical carregáveis e tipados na camada de jogo:
   Libras (HP 100, corrida 5,2 m/s, pulo 2,4 m/ápice 0,38 s, esquiva
   3,2 m/0,28 s, i-frames 0,22 s, recarga 0,65 s, poções, aura 0–100 e
   ganhos +3/+4/+4/+2, morte volta a 50); golpes (N1 8/0,32 s, N2 8/0,32 s,
   N3 12/0,45 s, cima 10/0,50 s, frente 12/0,45 s, baixo 18/0,65 s, Slot 1
   16/0,60 s recarga 6 s sem custo, Slot 2 20/0,55 s recarga 8 s sem custo,
   Slot 3 22/0,55 s recarga 10 s + 15 aura, Ultimate 60/1,60 s barra
   cheia); janela de combo 1,6 s e marcos 10/25/50/100; 7 inimigos do
   Estágio 1 (HP/dano/velocidade/recarga/aura da tabela do 03 §5.2);
   Guardião (650 HP, limiares 65/35%, danos/telegrafias/janelas 1,4 s e
   1,8 s, invocação 2/4 só na fase B); fases 1–10 (nome, novidade, inimigo
   novo, total, máx. ativos, checkpoints, recompensa — ondas detalhadas
   entram no prompt 08 a partir das fichas do 03 §3).
3. Conversão segundos → ticks de 120 Hz centralizada e testada (regra
   global 7), com tabela de conversão no relatório.
4. Validador executável (check no ctest ou ferramenta da camada de jogo):
   falha se faltar campo obrigatório da fatia, se combo ≠ 1,6 s, se Slot
   1/2 tiver custo de aura, se Slot 3 ≠ 10 s + 15, se Ultimate ≠ barra
   cheia, se Guardião ≠ 65/35% ou invocação ≠ (só B, ≤2, ≤4), se a ordem
   de ensino das fases 1–10 divergir da canônica, ou se houver acento/
   espaço em identificador de conteúdo.
5. Hot-reload de tuning ligado se o mecanismo real permitir (editar dado
   com o jogo rodando reflete sem recompilar); se não permitir, reportar.

### 5. O que não fazer
- Não alterar número canônico, não preencher `PENDENTE` com invenção, não
  criar dados dos estágios 2–5/heróis não jogáveis além do que os CSV já
  trazem.
- Não espalhar constante de balanceamento pelo código: quem consome lê
  daqui (prompts 03–09 serão cobrados nisso).
- Não editar os CSV para "fazer o validador passar": divergência é
  reportada aos Muses.

### 6. Critérios de aceite (verificáveis)
- [ ] Jogo/cena de teste carrega os dados da fatia e imprime/expõe os
      valores-chave; conferência campo a campo contra CSV/03 §5 no
      relatório (amostra completa de Libras, Slots, Guardião e 7 inimigos).
- [ ] Validador roda no ctest e falha nos casos negativos listados
      (evidência: pelo menos combo, custo de Slot e limiar do Guardião
      adulterados em teste são rejeitados).
- [ ] Build `release` limpo; ctest verde, total ≥ 7.625, checks novos
      nomeados.
- [ ] Busca no código da camada de jogo não encontra os números canônicos
      hardcoded fora da camada de dados/testes (comando e resultado no
      relatório).

### 7. Como reportar o resultado
Formato escolhido e por quê, arquivos criados/alterados, tabela de
conversão para ticks, resultado do validador (positivo e negativos),
checks novos e desvios.

---

