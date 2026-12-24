## Prompt 07 — Fase base, ondas, checkpoints, câmera e save .usave


- **ID:** `07-fase_base_save` · **Marco:** 2 Fatia vertical (V-01 base, V-04) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 06 aceito · **Substitui:** Tarefa 8 Godot

### 1. Objetivo
Existir o esqueleto reutilizável de fase do Blood Song — entrada, câmera
com limites, ondas por dados, checkpoints, saída/objetivo, morte e retorno
— com progresso persistido no save do motor, provado numa fase de teste.

### 2. Contexto mínimo
- Motor: `Camera25D` (look-ahead, trauma shake), `WorldMap` (campanha de 3
  salas no exemplo), portais, checkpoints, save/load `.usave` com CRC32
  IEEE, `GameFlowState`, cenas `.uscene` e Tiled `.tmj` (dossiê).
  Confirmar no código o que é genérico e o que é da campanha de exemplo:
  a fatia tem **10 fases** e o jogo completo 151 — se `WorldMap`/save
  forem fixos em 3 salas, isso é gap a reportar com proposta de extensão
  genérica, não limite a aceitar em silêncio nem a contornar com save
  paralelo sem decisão.
- Regras de fase (design): encontro em ondas com limite de ativos
  simultâneos (início máx. 3, fim da fatia máx. 5; nunca mais de 2 de
  controle/suporte; Ogro conta 2 vagas); checkpoint antes de aprendizagem
  importante e sempre antes do chefão; morrer volta ao último checkpoint
  com vida cheia, aura em 50 e onda atual restaurada, repetindo no máximo
  ~90 s de conteúdo dominado; concluir fase grava progresso; poções
  repostas até o mínimo da fase no checkpoint.
- Save do Blood Song (conteúdo mínimo da fatia): fases concluídas/
  desbloqueadas do Estágio 1, Slots desbloqueados/equipados do Libras,
  dificuldade, configurações (volumes, remapeamento, acessibilidade
  básica). Formato/versionamento: o do `.usave` real se ele comportar;
  escrita segura contra corrupção (o CRC32 detecta; o comportamento com
  save corrompido/ausente é não travar e reportar).

### 3. Entradas
- Dados de fases (02), inimigos (06), Libras/combate (03/04), inventário
  (00: `game`/`WorldMap`/save, `gameplay`/`Camera25D`, `scene`).
- Entregável 03 §2 (princípios e estrutura padrão de fase) e §3 (fichas
  1–10) como referência do que a base precisa suportar.

### 4. O que produzir
1. Fase base na camada de jogo: carregamento de cena (`.uscene` e/ou
   `.tmj` conforme o caminho confirmado — a escolha e o porquê vão no
   relatório e valem para o prompt 08), ponto de entrada, limites de
   câmera com `Camera25D`, fundo/parallax placeholder do Estágio 1,
   checkpoints, saída/objetivo e eventos de fase
   (`level_started/completed`, `player_died`, `checkpoint_reached` ou os
   equivalentes reais).
2. Sistema de ondas por dados: cada arena declara ondas (inimigo,
   quantidade, ponto de spawn), limite de ativos e regra de pressão
   (incl. Ogro = 2 vagas, teto de controle/suporte, teto de corpo a corpo
   atacando ao mesmo tempo); ajustar quantidade não exige recompilar
   lógica.
3. Checkpoint/morte/retorno conforme o contexto mínimo, incluindo aura
   em 50 e poções até o mínimo da fase.
4. Save/load do progresso da fatia sobre o `.usave`/CRC32 real (ou
   extensão genérica justificada), com versão de formato e comportamento
   definido para save ausente/corrompido.
5. Fase de teste com duas ondas e checkpoint no meio, rodável em janela e
   headless roteirizado (entrar, lutar, morrer, voltar, concluir, fechar,
   reabrir, progresso presente).
6. Checks novos: ondas respeitam ordem/limites de ativos; checkpoint
   registra retorno e morte restaura vida/aura 50/onda; save grava e lê
   de volta idêntico; save corrompido (bit adulterado) é detectado pelo
   CRC e não trava; câmera respeita limites da fase.

### 5. O que não fazer
- Sem montar as fases 1–9 finais (08) nem a arena do Guardião (09); fase
  de teste é instrumento, não conteúdo.
- Não criar formato de save paralelo sem provar que o `.usave` não serve e
  sem decisão dos Muses sobre o relatório do gap.
- Não gravar progresso permanente no meio da fase além do checkpoint de
  sessão definido; não perder progresso já gravado ao desistir.

### 6. Critérios de aceite (verificáveis)
- [ ] Fase de teste jogável de ponta a ponta; ondas, checkpoint, morte/
      retorno e conclusão funcionam conforme as regras, em janela e
      headless determinístico.
- [ ] Fechar e reabrir mantém progresso e configurações; save corrompido
      não trava o jogo (evidência no relatório).
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Limites de ativos/pressão provados por check, não só por observação.

### 7. Como reportar o resultado
Escolha `.uscene` × `.tmj` e save (reuso/extensão/gap), arquivos,
comandos/resultados, checks novos, desvios.

---

