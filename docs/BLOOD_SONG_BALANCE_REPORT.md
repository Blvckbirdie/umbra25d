# Blood Song — Relatório Quantitativo de Balanceamento (Simulação Matemática)

> **Aviso de escopo:** os valores abaixo são derivados **exatamente** dos dados canônicos em `games/blood_song/data/*.json` e das fórmulas reais de `GameWorld.cpp` / `RpgSystems.cpp` / `CanonicalData.hpp`. Trata-se de **balanceamento analítico/simulado** — **não substitui *playtest* humano** em sessão contínua com teclado/controle/toque.

## 1. Kit de Ataques de Alaric (`ataques.json`)

| Golpe | Dano Base | Duração | Cooldown | Custo Aura | Hits | Hitstop | DPS Instantâneo |
|---|---:|---:|---:|---:|---:|---:|---:|
| Neutro 1 | 8.0 | 0.32 s | 0.0 s | 0.0 | 1 | 35 ms | 25.0 |
| Neutro 2 | 8.0 | 0.32 s | 0.0 s | 0.0 | 1 | 35 ms | 25.0 |
| Neutro 3 | 12.0 | 0.45 s | 0.0 s | 0.0 | 1 | 60 ms | 26.7 |
| Frente (Investida) | 12.0 | 0.45 s | 0.0 s | 0.0 | 1 | 60 ms | 26.7 |
| Cima (Lançador) | 10.0 | 0.50 s | 0.0 s | 0.0 | 1 | 60 ms | 20.0 |
| Baixo (Esmagamento) | 18.0 | 0.65 s | 0.0 s | 0.0 | 1 | 90 ms | 27.7 |
| Slot 1 (Corte Giratório) | 16.0 | 0.60 s | 6.0 s | 0.0 | 4 | 90 ms | 26.7 |
| Slot 2 (Investida Aprimorada) | 20.0 | 0.55 s | 8.0 s | 0.0 | 2 | 90 ms | 36.4 |
| Slot 3 (Projétil Vermelho) | 22.0 | 0.55 s | 10.0 s | 15.0 | 1 | 60 ms | 40.0 |
| Slot 4 (Ultimate) | 60.0 | 1.60 s | 0.0 s | 100.0 | 8 | 140 ms | 37.5 |

- **Cadeia neutra completa (N1 → N2 → N3):** `28.0` dano em `1.09 s` → **`25.69 DPS`** base (`18%/18%/35%` de crítico × `1.65` → **`29.91 DPS` EV**).
- **Rotação ativa em janela de `10 s`** (1× Slot 1 + 1× Slot 2 + 1× Slot 3 + cadeia neutra restante, sem runa): **`31.94 DPS` EV**.
  - Com Runa de Ataque Rank 1 (`+8%`): **`34.50 DPS` EV**.
  - Com Runa de Ataque Rank 5 (`+40%`): **`44.72 DPS` EV**.
- **Janela de combo canônica:** `1.6 s`.

## 2. Tempo para Eliminar Inimigos (TTK — Estágio 1, `inimigos.json`)

| Inimigo | Arquétipo | HP | Vel. (m/s) | CD Ataque | Aura | TTK Base (`25.69`) | TTK Crítico EV (`29.91`) |
|---|---|---:|---:|---:|---:|---:|---:|
| `raiz_subterranea` | grabber | 20.0 | 0.0 | 2.0 s | 4.0 | 0.78 s | 0.67 s |
| `sapo_gigante_venenoso` | ranged | 24.0 | 0.0 | 2.2 s | 4.0 | 0.93 s | 0.80 s |
| `nevoa_espectral` | fast | 28.0 | 7.0 | 2.6 s | 5.0 | 1.09 s | 0.94 s |
| `galho_vivo` | melee | 32.0 | 3.4 | 1.4 s | 4.0 | 1.25 s | 1.07 s |
| `inseto_carne` | swarm | 40.0 | 1.8 | 3.5 s | 6.0 | 1.56 s | 1.34 s |
| `espirito_da_arvore_morta` | support | 56.0 | 2.2 | 4.0 s | 8.0 | 2.18 s | 1.87 s |
| `cascudo_apodrecido` | tank | 110.0 | 1.6 | 2.8 s | 8.0 | 4.28 s | 3.68 s |

- Leitura de pacing: inimigos frágeis/rápidos caem em **~1 cadeia neutra** (`0.67–1.34 s`), suporte exige foco rápido (`1.87 s`) e o tanque segura **`~3.7–4.3 s`** de pressão direta.

## 3. Fases do Guardião da Floresta (Fase 10, `chefoes.json`)

- **HP total canônico:** `850` (limiares **`0.65`** e **`0.35`**).
  - **Fase A (100% → 65%):** `297.5 HP` (`~9.3 s` de dano contínuo em rotação sem runa).
  - **Fase B (65% → 35%):** `255.0 HP` (invoca `galho_vivo`, máx. `2` simultâneos / `4` total).
  - **Fase C (35% → 0%):** `297.5 HP` (cooldown reduzido para `0.72×`, dano sobe de `12` para `18`).
- **TTK estimado (sem equipamento extra):**
  - 100% uptime neutro crítico: `28.4 s`
  - 100% uptime rotação 10 s: `26.6 s`
  - **60% uptime realista (desviando/pulando):** **`44.3 s`** (sem runa) · **`41.1 s`** (Runa Atk R1) · **`31.7 s`** (Runa Atk R5)
- **Sobrevivência:** Alaric começa com `100 HP` + `3` poções menores (`max(35 HP, 35% HP)` cada → `205 HP` efetivos), tolerando **~11–17 golpes** distribuídos entre as fases A–C.

## 4. Curva de XP e Nível (`GameWorld::xp_for_next_level`)

Fórmula adotada: `xp_to_next(level) = 100 + (level - 1) * 55` · recompensa `+28 XP` por inimigo comum, `+180 XP` por chefão · bônus por nível: `+8 max_hp` e cura imediata de `+15 HP`.

| Transição | XP Exigido | XP Acumulado | Equivalente (abates comuns) | HP Máx. Base (sem gear) |
|---|---:|---:|---:|---:|
| Lv 1 → 2 | 100 | 100 | 3.6 | 100 |
| Lv 2 → 3 | 155 | 255 | 5.5 | 108 |
| Lv 3 → 4 | 210 | 465 | 7.5 | 116 |
| Lv 4 → 5 | 265 | 730 | 9.5 | 124 |
| Lv 5 → 6 | 320 | 1 050 | 11.4 | 132 |
| Lv 10 → 11 | 595 | 3 475 | 21.3 | 172 |

## 5. Riscos / Ajustes Recomendados para Playtest Humano

1. `raiz_subterranea` (20 HP) e `sapo_gigante_venenoso` (24 HP) caem em menos de `1 s` — validar se conseguem telegrafar o ataque antes do jogador interromper.
2. `Slot 4` (Ultimate, `60` dano, `1.60 s`) tem DPS bruto (`37.5`) próximo de `Slot 3` (`40.0`); considerar bônus de i-frames ou área extra se parecer pouco impactante na mão do jogador.
3. Economia de ouro (`18` comum / `250` chefe) vs custo de upgrade (`100 + 75 * level`): primeiro upgrade `+1` acontece após ~6 abates; progressão até `+10` exige farm intencional ou runa de `Drop`.
4. Não há moeda premium/P2W (`RpgLoadout::kAntiP2WZeroPremiumCurrency == true`).
