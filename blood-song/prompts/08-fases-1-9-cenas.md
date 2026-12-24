## Prompt 08 — Fases 1–9 do Estágio 1 em cenas .uscene/.tmj


- **ID:** `08-fases_1_a_9` · **Marco:** 2 Fatia vertical (V-06) · **Dono:** level design + programação
- **Estado:** pronto · **Depende de:** 07 aceito · **Substitui:** Tarefa 9 Godot

### 1. Objetivo
As fases 1–9 da fatia vertical jogáveis do início ao fim, ensinando na
ordem canônica, com ondas/checkpoints/recompensas das fichas de design —
cenário placeholder legível, sem chefão.

### 2. Contexto mínimo
- Ordem de ensino canônica (regra global 6) e fichas fase a fase do
  entregável 03 §3: nome, objetivo, duração alvo 3–5 min (fase 9: 5 min),
  trechos, totais de inimigos, máx. ativos, checkpoints e recompensa.
  Resumo de conferência: 1 "O Primeiro Corte" (6 Lobos, máx. 3, primeiro
  Lobo com 24 HP de tutorial) · 2 "Asas sobre o Brejo" (5 Lobos, 4 Corvos,
  máx. 4, no máx. 1 Corvo ativo na arena final) · 3 "O Vulto entre as
  Árvores" (3 Lobos, 2 Corvos, 3 Vultos, máx. 4, Vultos nunca atacam
  juntos) · 4 "Lama e Veneno" (3 Lobos, 1 Corvo, 2 Vultos, 5 Sapos, máx.
  4, no máx. 2 poças) · 5 "Névoa que Respira" (6 Lobos, 1 Corvo, 2 Vultos,
  1 Sapo, 4 Espíritos, máx. 4, 1 Espírito por vez; Slot 1 desbloqueia) ·
  6 "O Druida Corrompido" (5 Lobos, 2 Corvos, 2 Vultos, 1 Espírito, 3
  Druidas, máx. 4; Slot 2) · 7 "O Peso da Lama" (2 Lobos, 2 Corvos, 3
  Vultos, 2 Sapos, 1 Espírito, 1 Druida, 2 Ogros, máx. 4; Slot 3) · 8 "A
  Canção Vermelha" (7 Lobos, 2 Corvos, 3 Vultos, 2 Sapos, 2 Espíritos, 1
  Druida, 1 Ogro, máx. 4; Ultimate, barra cheia só no tutorial inicial) ·
  9 "A Prova das Raízes" (5 Lobos, 3 Corvos, 3 Vultos, 3 Sapos, 1
  Espírito, 2 Druidas, 1 Ogro, máx. 4; nenhuma regra nova; antecâmara do
  Guardião com checkpoint/cura/preparação de slots).
- Formato de cena: o decidido no prompt 07 (`.uscene` nativo e/ou Tiled
  `.tmj` importado com `umbra_editor_cli --import-tiled`; edição/validação
  com `--interactive`/`--overlay` quando útil). Identificadores
  `fase_001`…`fase_009`, conteúdo em português sem acentos.
- Tutoriais contextuais por fase/golpe (placas/marcadores placeholder com
  chave de texto, sem texto final embutido em imagem); nenhum golpe é
  exigido antes da fase que o ensina; nenhuma fase comum exige Ultimate,
  farm ou conhecimento externo; plataformas críticas largas e com borda
  generosa (mín. 2,2 m no mundo, referência do design).

### 3. Entradas
- Fichas completas das fases 1–9 (entregável 03 §3) e `fases.csv` (02);
  fase base/ondas/save (07); inimigos (06); Libras/combate/HUD (03–05);
  inventário (00: `scene`, editor CLI, `Camera25D`).

### 4. O que produzir
1. Nove cenas de fase (`fase_001`…`fase_009`) no formato decidido, com
   geometria placeholder do tema floresta → pântano, trechos na ordem das
   fichas (entrada/leitura, plataforma, encontro principal em ondas,
   respiro/recompensa, fechamento/saída), checkpoints e recompensas das
   fichas, segredos opcionais onde a ficha prevê.
2. Ondas declaradas por dados batendo com os totais/máx. ativos do
   contexto mínimo; desbloqueio de Slot 1 na fase 5, Slot 2 na 6, Slot 3
   na 7 e Ultimate na 8 persistido no save (antes do desbloqueio, o slot
   não dispara nem aparece como disponível).
3. Tutoriais contextuais nomeados por fase/golpe, desligáveis para teste
   de QA, disparando só na fase certa.
4. Validação de cada cena com a ferramenta real do motor (editor CLI
   validador de `.uscene` e/ou importação `.tmj`), saída no relatório;
   percurso headless roteirizado ou assistido por debug atravessando cada
   fase (sem travar, sem queda infinita, sem checkpoint inválido).
5. Checks novos do que for regra: totais/máx. ativos por fase conferem
   com os dados; slot bloqueado não dispara antes da fase de desbloqueio;
   ordem de estreia de golpe/inimigo por fase é a canônica (nenhum inimigo
   aparece antes da sua fase de estreia).

### 5. O que não fazer
- Sem Guardião/fase 10 (09), sem arte final, sem diálogo final (texto é
  chave/placeholder; narrativa reconciliada é outra frente), sem mudar
  total de inimigos, ordem de ensino ou recompensa por conta própria.
- Não repetir a mesma onda disfarçada: combinação muda por fase conforme
  as fichas.
- Não declarar duração de 3–5 min como fato sem medir: reportar tempo de
  percurso de referência e deixar a duração real para o playtest.

### 6. Critérios de aceite (verificáveis)
- [ ] Fases 1–9 jogáveis do início ao fim em janela; percurso de cada uma
      evidenciado (headless/debug) sem bloqueio de progresso.
- [ ] Totais, máx. ativos, checkpoints, recompensas e desbloqueios
      conferem com fichas/`fases.csv` (tabela de conferência no relatório).
- [ ] Estreias na ordem canônica provadas por check; tutoriais só na fase
      certa.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados;
      cenas validadas pela ferramenta do motor sem erro.

### 7. Como reportar o resultado
Arquivos de cena/dados criados, tabela fase × ficha, validação das cenas,
tempos de percurso de referência, comandos/resultados, checks novos,
desvios.

---

