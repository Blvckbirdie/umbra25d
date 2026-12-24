## Prompt 04 — Combate direcional, combo de 1,6 s e Slots 1–4 sobre o Combat2D


- **ID:** `04-combate_combo_slots` · **Marco:** 1 Combate (C-02/C-03/C-04) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 03 aceito · **Substitui:** Tarefas 3 (parte) e 5 Godot

### 1. Objetivo
Libras luta com o kit completo da fatia vertical — N-N-N, lançador (cima),
investida (frente), esmagamento (baixo), Slots 1–4 e Ultimate — sobre o
`Combat2D` do motor, com combo, aura e recargas exatamente nos valores
canônicos, provado em cena de teste com alvos.

### 2. Contexto mínimo
- `Combat2D` do dossiê: frame data a 120 Hz, combo de 3 golpes +
  `AirSlash`, dash-cancel, hitboxes/hurtboxes, Perfect Dodge, hitstop.
  Confirmar no código o que disso é reutilizável e o que é específico do
  jogo de exemplo do motor. O kit do Blood Song **não** é o combo do
  exemplo: estender/mapear, sem duplicar sistema de hitbox paralelo e sem
  apagar o comportamento existente do motor (checks dele continuam verdes).
- Direção lida no instante de `attack`: neutro = próximo corte do N-N-N
  (8/8/12 de dano; 0,32/0,32/0,45 s; terceiro corte com empurrão maior),
  cima = lançador (10; 0,50 s; lança leves/médios e permite continuar no
  ar, incl. Slot 1 aéreo), frente = investida (12; 0,45 s; fecha distância
  e atravessa vão curto), baixo = esmagamento (18; 0,65 s; quebra guarda
  leve, derruba, quebra piso marcado — piso quebrável entra nas cenas do
  prompt 08, aqui basta o golpe e o evento).
- Combo: cada acerto confirmado renova a janela de **1,6 s (192 ticks)**,
  soma o contador e concede aura (+3 golpe básico, +4 direcional);
  receber dano **reduz a janela restante pela metade**, sem zerar; sem
  acerto na janela, zera. Marcos 10/25/50/100 geram evento de feedback,
  sem dano extra.
- Slots (dados do prompt 02): **1** Corte Giratório 16/0,60 s, recarga
  **6 s, sem custo de aura** · **2** Investida Aprimorada 20/0,55 s,
  recarga **8 s, sem custo** · **3** Projétil Vermelho 22/0,55 s, recarga
  **10 s + 15 de aura** · **4** Ultimate 60/1,60 s, **só com barra cheia
  (100)**, área frontal ampla, não interrompido por dano comum. Aura
  0–100; derrotar inimigo e receber dano concedem aura conforme dados
  (ligação com inimigos no prompt 06; aqui alvos de teste já concedem).
- Hitstop, slash ribbons, faíscas (`SparkParticles`) e afterimages do
  motor podem dar o feedback placeholder; nenhum deles muda número/regra.

### 3. Entradas
- Dados de golpes/Slots/aura/combo (02), Libras jogável (03), entrada (01),
  inventário (00: `combat`, `gameplay`/partículas, `art`/ribbons).
- Entregável 03 §5.1 (tabela de golpes e janela de combo) para conferência.

### 4. O que produzir
1. Estado de ataque do Libras integrado aos estados do prompt 03, com os 4
   direcionais e Slots 1–4 dirigidos por dados (dano, tempo total, janela
   ativa, empurrão/atordoamento, custo, recarga — campos que o
   `Combat2D`/frame data real suportar; campo que não existir é gap
   reportado com proposta mínima, não campo inventado em silêncio).
2. Contador de combo + aura na camada de jogo (ou sobre o que o motor já
   tiver, se equivalente — reportar a escolha): janela 192 ticks, redução
   pela metade ao receber dano, marcos, ganho/gasto de aura, eventos para
   o HUD do prompt 05 (`combo`, `aura`, recargas, barra cheia) sem o HUD
   precisar ler o jogador a cada quadro, se o motor tiver mecanismo de
   eventos; senão, interface de leitura declarada e reportada.
3. Projétil do Slot 3 e área do Ultimate com hitboxes reais do
   `Combat2D`; lançador coloca alvo leve/médio no ar e permite acerto
   aéreo adicional; esmagamento derruba/atordoa alvo de teste.
4. Cena de teste de combate: alvos no chão e no ar (com HP visível em
   debug), alvo que revida com dano controlado (para testar redução da
   janela), chão/plataformas do prompt 03. Headless roteirizado incluso.
5. Checks novos cobrindo, no mínimo: direção no instante do golpe escolhe
   o golpe certo; N-N-N completo soma danos dos dados; combo mantém com
   acerto a 1,5 s e zera após 1,6 s sem acerto; dano reduz janela pela
   metade sem zerar; Slot 1/2 disparam com aura 0 e respeitam recarga de
   720/960 ticks; Slot 3 não dispara com aura < 15 nem em recarga (1200
   ticks) e gasta 15 ao disparar; Ultimate não dispara com aura < 100,
   dispara com 100 e zera a barra; aura ganha por acerto básico/direcional
   é +3/+4.

### 5. O que não fazer
- Não mudar valor canônico para caber no frame data do exemplo do motor;
  não transformar Perfect Dodge/dash-cancel em regra do Blood Song sem
  decisão registrada (se o mapeamento os expuser por acidente, reportar).
- Sem inimigo de verdade (06), sem HUD final (05), sem fase (08).
- Não quebrar os checks existentes do `Combat2D`; extensão do motor, se
  inevitável, genérica, mínima, com checks e justificativa (regra 3).

### 6. Critérios de aceite (verificáveis)
- [ ] Cena de teste: os 4 direcionais e Slots 1–4 executam conforme
      direção/dados, em teclado e gamepad; lançador + acerto aéreo e
      esmagamento demonstrados.
- [ ] Checks de combo/Slots/aura do item 4.5 verdes, com os ticks
      canônicos (192; 720/960/1200) evidenciados no relatório.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados;
      `debug-asan` limpo se tocou ECS/hitboxes.
- [ ] Nenhum dano/custo/recarga hardcoded fora dos dados do prompt 02.

### 7. Como reportar o resultado
Mapa "kit Blood Song × Combat2D" (o que reusou, o que estendeu, o que
faltou), arquivos, comandos/resultados de teste, checks novos, gaps e
desvios.

---

