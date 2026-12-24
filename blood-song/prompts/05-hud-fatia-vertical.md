## Prompt 05 — HUD da fatia vertical sobre o HudRenderer/vk_hud


- **ID:** `05-hud` · **Marco:** 1–2 (C-05, parte de V-03) · **Dono:** programação + UI
- **Estado:** pronto · **Depende de:** 04 aceito · **Substitui:** Tarefa 6 Godot (sem controles de toque)

### 1. Objetivo
HUD legível em jogo mostrando vida, aura, Slots 1–4 com recarga, contador
de combo e barra do chefão com marcas de limiar — sobre o sistema de HUD
que o motor já tem, sem cobrir a ação.

### 2. Contexto mínimo
- Motor: `HudRenderer` estilo SoTN + passe `vk_hud` no Vulkan (dossiê).
  Confirmar no código o que ele desenha hoje (barras? texto/fonte?
  minimapa?), em que resolução/escala, e como a camada de jogo alimenta
  valores. Texto/fonte **não** estão documentados no dossiê: se não houver
  renderização de texto, reportar o gap e propor o mínimo (números do HUD
  não podem virar imagem fixa com valor embutido).
- Conteúdo do HUD (design): retrato/identidade do herói, barra de vida,
  barra de aura na cor do herói (Libras vermelha), Slots 1–4 com ícone,
  custo e véu de recarga (Slot 4 pulsa com barra cheia), contador de combo
  a partir de 2 acertos com marcos 10/25/50/100, barra do chefão só em luta
  de chefão com nome e marcas nos limiares (Guardião: 65% e 35%), indicador
  de pausa. Posição do contador de combo: uma só, declarada no relatório
  (não deixar duas fontes divergirem de novo).
- Resolução/escala: usar a real do motor confirmada no 00; HUD não pode
  cortar nem cobrir telegrafias nas resoluções suportadas testadas.
  Sem botões de toque (regra global 8).

### 3. Entradas
- Eventos/valores de vida, aura, combo e recargas (04); inventário (00:
  `rhi`/`HudRenderer`, texto/fonte, resolução).
- Entregável 04 (arte/UI) apenas como referência de intenção visual —
  placeholder legível basta; arte final é outra frente.

### 4. O que produzir
1. HUD da camada de jogo ligado aos valores reais do Libras/combate:
   vida, aura, Slots com recarga/custo, combo, barra de chefão
   (alimentada por uma fonte de teste neste prompt; o Guardião real liga
   no prompt 09), pausa.
2. Estados visuais mínimos: aura cheia (Slot 4 pulsante), Slot em recarga
   vs. pronto vs. sem aura (Slot 3/Ultimate), combo expirando, vida baixa.
   Placeholder com formas/cores do motor ou `.png` de caminho estável.
3. Cena de teste de HUD (reusar a de combate do 04): roteiro que enche/
   gasta aura, usa Slots, sobe combo, toma dano e mostra/esconde a barra
   de chefão com marcas 65/35%; captura ou descrição verificável em janela
   e, se o motor permitir, frame headless/`SoftwareRefBackend`.
4. Checks novos do que for lógica (não pixel): véu de recarga proporcional
   ao tempo restante, Slot 4 só pulsa com aura 100, marcas de limiar nas
   frações certas, combo some ao expirar a janela de 1,6 s.

### 5. O que não fazer
- Sem menus completos (prompt 11), sem controles de toque, sem arte final.
- Não ler o jogador "por fora" se houver mecanismo de eventos; não
  embutir número de balanceamento no desenho (custo/recarga vêm dos dados).
- Não alterar o passe `vk_hud`/shaders do motor sem gap provado e
  proposta genérica reportada antes.

### 6. Critérios de aceite (verificáveis)
- [ ] HUD reflete vida/aura/combo/recargas em tempo real na cena de teste,
      nos estados do item 4.2, sem cobrir personagem/telegrafia de teste.
- [ ] Barra de chefão aparece só quando ativada, com marcas em 65% e 35%.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Resolução/escala testadas e resultado reportados (o que foi medido,
      não prometido); gap de texto/fonte, se houver, reportado com proposta.

### 7. Como reportar o resultado
Arquivos, o que do `HudRenderer` foi reusado × criado, evidência visual ou
headless, comandos/resultados, checks novos, gaps e desvios.

---

