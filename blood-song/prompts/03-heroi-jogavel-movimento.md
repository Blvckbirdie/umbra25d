## Prompt 03 — Libras jogável: movimento e estados sobre a física do motor


- **ID:** `03-libras_movimento` · **Marco:** 1 Combate (C-01) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 02 aceito · **Substitui:** Tarefas 3 (parte) e 4 Godot

### 1. Objetivo
Libras anda, corre, pula, cai, esquiva, reage a dano e morre numa cena de
teste, usando a física 120 Hz do Umbra25D ajustada aos valores canônicos —
ainda sem ataques.

### 2. Contexto mínimo
- Física do dossiê: `Physics2D` estilo SoTN, determinística a 120 Hz,
  gravidade assimétrica, corte de pulo variável, coyote time 83 ms, jump
  buffer 100 ms, backdash com i-frames 100 ms e afterimages, rampas até
  50°, plataformas one-way, CCD swept AABB, `SpatialHashGrid`. Confirmar
  no inventário/código o que é tuning ajustável (`SoTNTuning`) e o que é
  fixo — **não** reescrever a física.
- Valores do Libras (dados do prompt 02): HP 100, corrida 5,2 m/s, altura
  de pulo 2,4 m, ápice 0,38 s, esquiva 3,2 m em 0,28 s com invulnerável
  0,22 s e recarga 0,65 s. Onde o tuning padrão do motor divergir (ex.:
  i-frames do backdash 100 ms ≠ esquiva canônica 0,22 s), vale o canônico
  via dado/tuning da camada de jogo; divergência impossível de ajustar é
  reportada, não aceita em silêncio.
- Entrada só pelas ações semânticas do prompt 01. Sprite placeholder do
  Libras com aura vermelha (`#E62E3D` nos dados), caminho/nome finais
  estáveis para a arte à mão substituir.

### 3. Entradas
- Dados do Libras (prompt 02), entrada semântica (01), inventário (00:
  `physics`, `ecs`, `art`/afterimage, `platform`).
- Ficha da fase 1 do entregável 03 §3 (o que o movimento precisa permitir:
  tronco com pulo simples, raiz baixa com esquiva/pulo, plataformas de
  galhos) como referência de sensação, não como cena final.

### 4. O que produzir
1. Entidade jogável do Libras na camada de jogo (ECS do motor se for o
   caminho confirmado; senão o mecanismo real equivalente, reportado) com
   estados explícitos: parado, correndo, pulando, caindo, esquiva,
   ferido, morto — transições só pelas regras do design (esquiva a partir
   de chão/ar com recarga; dano interrompe, exceto o que o prompt 04
   definir para o Ultimate; morte emite evento para checkpoint/fluxo).
2. Tuning aplicado a partir dos dados: corrida, pulo (altura/ápice/corte
   variável), coyote/buffer (manter os do motor se não conflitarem;
   reportar valores finais), esquiva (distância/duração/i-frames/recarga
   canônicos), rampas e one-way funcionando na cena de teste.
3. Vida/dano mínimos para testar ferido/morte (fonte de dano de teste,
   ex.: espinho), com invulnerabilidade temporária — sem criar sistema de
   combate paralelo ao `Combat2D` (o combate é o prompt 04; aqui só o
   necessário para os estados, reusando o que o motor já tiver).
4. Cena de teste do jogador: chão, plataformas (incl. one-way e rampa),
   vão, espinho; rodável em janela e headless com entrada roteirizada.
5. Checks novos: esquiva respeita distância/duração/i-frames/recarga em
   ticks; pulo atinge altura/ápice dentro de tolerância declarada; coyote
   e buffer funcionam nos limites; morte emite evento uma única vez;
   determinismo headless (mesma entrada → mesmo estado final).

### 5. O que não fazer
- Sem ataques, sem combo, sem Slots (prompt 04), sem HUD final (05), sem
  inimigo (06).
- Não alterar a física do motor para caber no Libras; ajuste é tuning/dado
  da camada de jogo ou extensão genérica justificada e reportada.
- Não importar mecânica nova do motor como regra do jogo sem decisão
  (ex.: Perfect Dodge do `Combat2D` não vira regra do Blood Song aqui).

### 6. Critérios de aceite (verificáveis)
- [ ] Na cena de teste, Libras anda/pula/cai/esquiva/reage/morre em
      teclado e gamepad; headless roteirizado reproduz o mesmo resultado
      duas vezes.
- [ ] Medições reportadas batem com os dados: corrida, altura/ápice do
      pulo, esquiva (distância, duração, i-frames, recarga) em ticks e
      segundos, com tolerâncias declaradas.
- [ ] Build `release` limpo; ctest verde ≥ 7.625 com checks novos
      nomeados; `debug-asan` limpo se tocou ECS/memória.
- [ ] Nenhum número do Libras hardcoded fora dos dados do prompt 02.

### 7. Como reportar o resultado
Arquivos, tuning final × padrão do motor (tabela), medições, comandos de
teste com resultados, checks novos, gaps e desvios.


---

