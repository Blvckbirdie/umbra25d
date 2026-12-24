## Prompt 11 — Menus e fluxo completo da fatia vertical


- **ID:** `11-menus_fluxo` · **Marco:** 2 Fatia vertical (V-03) · **Dono:** programação + UI
- **Estado:** pronto · **Depende de:** 09 e 10 aceitos · **Substitui:** Tarefa 11 Godot

### 1. Objetivo
Sair do menu, jogar a fatia vertical inteira e voltar ao mapa com
progresso — menu principal, seleção de herói, mapa do Estágio 1,
preparação de slots, pausa, configurações, vitória/derrota e resultados —
navegável por teclado e gamepad.

### 2. Contexto mínimo
- Motor: `GameFlowState` e `WorldMap` existem no exemplo (dossiê);
  confirmar no código se servem ao fluxo do Blood Song ou se o fluxo vive
  na camada de jogo. Texto/fonte: o que o prompt 05 confirmou — nenhuma
  tela pode depender de texto embutido em imagem; strings por chave
  (localização nasce estruturada, conteúdo final é outra frente).
- Fluxo da fatia: menu principal (continuar, nova campanha,
  configurações, sair) → seleção de herói (Libras liberado; Príncipe,
  Morgana, Elfa e Anão Guerreiro bloqueados com silhueta — sem inventar
  condição de desbloqueio) → mapa do Estágio 1 (fases 1–10 com progresso e
  chefão marcado) → preparação dos Slots 1–4 (só slots desbloqueados;
  na fatia, o kit do Libras é fixo por fase conforme desbloqueio) → fase
  → pausa (continuar, configurações, desistir para o mapa sem perder
  progresso gravado) → vitória/derrota → resultados da fase 10 (tempo,
  mortes, maior combo, dano recebido) → mapa.
- Configurações mínimas: volumes (10), remapeamento de teclado/gamepad
  (01), acessibilidade básica (redução de flashes/tremor de câmera,
  legendas ligadas por padrão se houver texto de tutorial/diálogo
  placeholder). Tudo persistido no save do prompt 07.

### 3. Entradas
- Fases 1–10 e save (07–09), HUD (05), áudio (10), entrada (01),
  inventário (00: `game`/`GameFlowState`, texto/fonte).
- Entregável 04 (UI/UX) como intenção visual; placeholder legível basta.

### 4. O que produzir
1. Telas do fluxo acima na camada de jogo, com navegação completa por
   teclado e gamepad (foco visível, confirmar/cancelar consistentes),
   usando o mecanismo de fluxo confirmado e os eventos reais de fase/
   chefe.
2. Integração com save: continuar retoma progresso, nova campanha pede
   confirmação antes de apagar, mapa reflete fases concluídas/desbloqueadas
   e Slots desbloqueados, desistir não perde progresso gravado.
3. Pausa que congela a simulação de verdade (ticks param; combo/recargas
   não expiram durante a pausa) e configurações aplicadas e persistidas.
4. Percurso de teste roteirizado/headless do fluxo (menu → fase 1 →
   pausa → concluir/desistir → mapa → fase 10 → resultados) e checks
   novos de lógica: pausa congela ticks, herói bloqueado não é
   selecionável, slot bloqueado não é equipável, nova campanha sem
   confirmação não apaga save, configurações persistem.

### 5. O que não fazer
- Sem herói jogável além do Libras, sem mapa dos estágios 2–5 jogável,
  sem loja/economia/progressão nova, sem diálogo final.
- Sem navegação só por mouse: teclado e gamepad completos são requisito.
- Não declarar texto placeholder como localização final.

### 6. Critérios de aceite (verificáveis)
- [ ] Percurso completo menu → mapa → fase → pausa → vitória/derrota →
      mapa funciona em teclado e gamepad; progresso aparece no mapa e
      sobrevive a fechar/reabrir.
- [ ] Checks de pausa/bloqueios/save/configurações verdes.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Nenhuma tela exige mouse ou texto embutido em imagem.

### 7. Como reportar o resultado
Mapa de telas e transições, arquivos, percurso de teste com resultados,
checks novos, gaps (texto/fonte/fluxo) e desvios.

---

