## Prompt 06 — Os 7 inimigos do Estágio 1 sobre o EnemyAI


- **ID:** `06-inimigos_estagio_1` · **Marco:** 2 Fatia vertical (V-02) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 05 aceito · **Substitui:** Tarefa 7 Godot

### 1. Objetivo
Os 7 inimigos comuns do Estágio 1 (Floresta e Pântano) existirem, lutarem
com telegrafia e janela vulnerável, e morrerem soltando recompensa — sobre
o `EnemyAI` do motor, com números dos dados canônicos.

### 2. Contexto mínimo
- `EnemyAI` do dossiê traz `ShadowStalker` e `ArmoredWarden` (exemplos do
  motor). Confirmar no código como um comportamento novo se registra e o
  que é parametrizável. Os 7 do Blood Song são arquétipos novos da camada
  de jogo; não renomear/apagar os exemplos do motor nem quebrar os checks
  deles.
- Estados esperados por inimigo: patrulha/guarda, perseguição (ou manter
  distância/voar, conforme arquétipo), ataque com telegrafia, recuperação
  vulnerável, atordoado, morto. Telegrafia ≥ 0,45 s (pesados ≥ 0,75 s);
  inimigo não ataca fora de tela; no máximo 2 corpo a corpo atacam ao
  mesmo tempo nas fases 1–6 e 3 nas 7–9 (regra de encontro, aplicada nas
  cenas do prompt 08 — aqui a base precisa suportá-la).
- Os 7 (dados do prompt 02; HP/dano/recarga/aura da tabela do 03 §5.2):
  1. **Lobo de Raízes** (`lobo_de_raizes`, HP 32) corpo a corpo terrestre,
     mordida 8, investida 10, rosna antes de investir, 3,4 m/s, recarga
     1,4 s, aura +4.
  2. **Corvo do Pântano** (`corvo_do_pantano`, HP 24) distância, projétil 7
     lento e visível (projéteis inimigos a 6 m/s, evitáveis por
     pulo/esquiva/altura), bicada 6, voo curto 3,0 m/s, recarga 2,2 s, +4.
  3. **Vulto da Floresta** (`vulto_da_floresta`, HP 28) rápido, marca a
     linha antes da passagem de 9, rajada 7,0 m/s, vulnerável 1,2 s após
     passar, recarga 2,6 s, +5. (Passagem marcada, não teleporte invisível.)
  4. **Ogro de Lama** (`ogro_de_lama`, HP 110) tanque, pancada 16, onda de
     lama 12, guarda aberta 1,5 s após a pancada, 1,6 m/s, recarga 2,8 s,
     +8, conta como 2 vagas de pressão.
  5. **Espírito da Névoa** (`espirito_da_nevoa`, HP 40) controlador, pulso
     5, zona de névoa de 5 s com borda visível que reduz velocidade em 30%
     e **nunca** abaixo de 65% do normal, flutua 1,8 m/s, recarga 3,5 s, +6.
  6. **Sapo Venenoso** (`sapo_venenoso`, HP 20) explosivo, infla e pisca
     antes, salto 6, explosão 12, poça venenosa 3/s por 4 s com borda
     clara (dano só se permanecer; nunca sob checkpoint/rota obrigatória
     sem alternativa — regra de cena do prompt 08), recarga 2,0 s, +4.
  7. **Druida Corrompido** (`druida_corrompido`, HP 56) suporte, raiz 6 com
     prisão 0,8 s (recarga 4 s), cura aliada 18 a cada 6 s com feixe bem
     visível, alcance máximo e linha de visão, interrompível por dano
     pesado/lançador/esmagamento, 2,2 m/s, +8.
- Interações com o kit do Libras: lançador levanta leves/médios (Ogro e
  chefão não), esmagamento/Ultimate atordoam conforme dados, aura ao
  derrotar conforme tabela. Sprites placeholder distinguíveis por
  silhueta/cor, caminho/nome finais estáveis.

### 3. Entradas
- Dados dos 7 inimigos (02), combate do Libras (04), HUD (05), inventário
  (00: `gameplay`/`EnemyAI`, `combat`, projéteis/partículas).
- Entregável 03 §5.2 e fichas de estreia nas fases 1–7 (§3) para leitura
  de cada arquétipo.

### 4. O que produzir
1. Base comum de inimigo na camada de jogo sobre o `EnemyAI` (percepção,
   estados, vida/hurtbox via `Combat2D`, telegrafia, recuperação,
   atordoamento, morte com recompensa de aura e evento), parametrizada
   pelos dados — inimigo novo dos estágios 2–5 deve ser dado + arquétipo,
   não cópia de código.
2. Os 7 arquétipos implementados conforme o contexto mínimo, incluindo
   projétil do Corvo, linha marcada do Vulto, onda do Ogro, zona do
   Espírito, explosão/poça do Sapo e cura/raiz do Druida.
3. Cena de teste de IA: um recinto por inimigo (ou seletor), mais um
   encontro misto pequeno (ex.: Druida + 2 Lobos) para provar cura
   interrompível e prioridade de alvo; headless roteirizado incluso.
4. Checks novos, no mínimo: cada inimigo percebe/ataca com telegrafia nos
   ticks dos dados/fica vulnerável/morre com a aura certa; Vulto marca
   antes e fica vulnerável 1,2 s; zona do Espírito dura 5 s e respeita o
   piso de 65% de velocidade; poça do Sapo dura 4 s e só fere quem
   permanece; cura do Druida é 18/6 s, tem alcance/linha de visão e é
   interrompida por lançador/esmagamento; Ogro não é lançado e abre guarda
   1,5 s após a pancada.

### 5. O que não fazer
- Sem fases/ondas finais (08), sem Guardião (09), sem inimigo de outro
  estágio, sem oitavo inimigo "de brinde".
- Não mudar HP/dano/recarga/aura para "ficar melhor" — balanceamento é
  dado e decisão dos Muses/playtest.
- Não apagar/renomear `ShadowStalker`/`ArmoredWarden` nem quebrar checks
  do motor.

### 6. Critérios de aceite (verificáveis)
- [ ] Cada um dos 7 é enfrentável na cena de teste: percebe, persegue/
      mantém distância, telegrafa, ataca, fica vulnerável, atordoa quando
      aplicável e morre soltando a aura dos dados.
- [ ] Checks do item 4.4 verdes; build `release` limpo; ctest ≥ 7.625 com
      checks novos nomeados; `debug-asan` limpo se tocou ECS/IA.
- [ ] Nenhum número de inimigo hardcoded fora dos dados do prompt 02.

### 7. Como reportar o resultado
Mapa arquétipo × EnemyAI (reuso/extensão/gap), arquivos, comandos e
resultados, checks novos, desvios.


---

