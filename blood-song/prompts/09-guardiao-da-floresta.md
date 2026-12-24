## Prompt 09 — Guardião da Floresta (fase 10)


- **ID:** `09-guardiao_da_floresta` · **Marco:** 2 Fatia vertical (V-05) · **Dono:** programação
- **Estado:** pronto · **Depende de:** 08 aceito · **Substitui:** Tarefa 10 Godot

### 1. Objetivo
A luta completa do Guardião da Floresta na fase 10 — três fases legíveis,
invocação limitada de Lobos só na fase B, janelas de dano claras e vitória
que grava o progresso e conclui a fatia vertical.

### 2. Contexto mínimo
- O motor já tem um chefe de exemplo (`Ashen Sovereign`, 2 fases, em
  `game`/`GameSystems` pelo dossiê): referência de mecanismo (fases por
  limiar, barra, eventos), **não** é o Guardião. Confirmar no código o que
  é reutilizável para um chefe de **3 fases** com invocação limitada; se a
  máquina de chefe for fixa em 2 fases, gap reportado com proposta de
  extensão genérica antes de implementar.
- Guardião canônico (dados do prompt 02; entregável 03 §3 fase 10 e §5.3):
  HP **650**; fase **A 100–65%** (pancada de galho 16, telegrafia 0,80 s,
  janela após pancada 1,4 s; erupção de raízes 12 + prisão 0,7 s, zonas
  marcadas 0,75 s; pisada com onda 14, telegrafia 0,70 s) · fase **B
  65–35%** (acrescenta investida de cipós 12/cipó, telegrafia 0,60 s;
  invoca **até 2 Lobos de Raízes por vez, máximo 4 na luta**, com pausa/
  janela de 1,8 s após invocar) · fase **C <35%** (sequências mais
  rápidas, raízes em padrão duplo, pisada seguida de cipós, **sem
  invocações novas**). Não é lançado (dano + leve recuo visual); sem dano
  de contato passivo alto — perigo vem de ataque telegrafado; sem fraqueza
  elemental a fogo na fatia (raízes quebráveis por golpes pesados/
  esmagamento, se a arena as tiver). Duração esperada da luta: 2–3,5 min
  para quem aprendeu (meta de playtest, não promessa).
- Arena fechada circular de raízes, checkpoint imediatamente antes com
  cura, poções repostas até o mínimo de 2 e preparação de slots; entrada
  curta; derrota do chefe → fragmento/recompensa placeholder, tela de
  resultados da fatia (tempo, mortes, maior combo, dano recebido — dados
  coletados, apresentação final é do prompt 11) e progresso gravado.
  Barra do chefão do HUD (05) ligada, com marcas em 65% e 35%.

### 3. Entradas
- Dados do Guardião e do Lobo (02), inimigos (06), fase base/save (07),
  fases 1–9 (08), HUD (05), inventário (00: chefe/`game`, `EnemyAI`,
  eventos).
- Entregável 03 fase 10 + §5.3 para conferência.

### 4. O que produzir
1. Chefe Guardião na camada de jogo sobre o mecanismo real confirmado:
   estados intro/fase A/B/C/derrotado, troca de fase por limiar dos dados
   (65/35%) com leitura para o jogador, padrões por fase conforme o
   contexto mínimo, telegrafias visuais (e sonoras placeholder, prompt
   10) nos tempos dos dados, janelas vulneráveis 1,4 s/1,8 s.
2. Invocação estritamente limitada: só na fase B, até 2 Lobos ativos, até
   4 no total da luta, nenhum na fase C; Lobos invocados são o
   `lobo_de_raizes` do prompt 06 (mesmos dados), e a pressão total da
   arena respeita o teto da fase (máx. 3 ativos contando o chefe,
   conforme `fases.csv`).
3. Cena da fase 10 (`fase_010`): corredor de entrada, checkpoint,
   preparação de slots, arena fechada, saída/recompensa; vitória emite
   evento, grava progresso no save e libera o retorno ao mapa/fluxo
   (prompt 11); morte volta ao checkpoint pré-arena com poções no mínimo.
4. Cena/recinto de teste do chefe com dano controlado por debug para
   atravessar limiares sem jogar a luta inteira.
5. Checks novos dirigidos, no mínimo: a 66% de HP nada invoca; ao cruzar
   65% entra na fase B e invoca Lobos respeitando ≤2 ativos; forçando
   invocações, o total para em 4; a 34% entra na fase C e nenhuma
   invocação nova ocorre; telegrafias e janelas batem com os ticks dos
   dados; Guardião não é lançado pelo lançador; vitória grava progresso
   e morte retorna ao checkpoint.

### 5. O que não fazer
- Nunca invocar Vulto, nunca invocar "acima de 50%", nunca usar limiar
  genérico 67/33% no Guardião, nunca fraqueza a fogo nesta fatia.
- Não reutilizar o `Ashen Sovereign` renomeado: mecanismo sim, identidade/
  padrões/números não.
- Sem conteúdo além da fase 10 (nada de fase 11+, Lúcifer, outros chefões).

### 6. Critérios de aceite (verificáveis)
- [ ] Luta jogável completa na fase 10: três fases legíveis, telegrafias,
      janelas, invocação limitada e vitória com progresso gravado; morte
      retorna ao checkpoint pré-arena.
- [ ] Checks dirigidos de limiar/invocação do item 4.5 verdes, com
      evidência dos percentuais e tetos.
- [ ] Barra do chefão com marcas 65/35% funcionando durante a luta.
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados;
      `debug-asan` limpo se tocou IA/ECS.

### 7. Como reportar o resultado
Mapa mecanismo de chefe do motor × Guardião (reuso/extensão/gap),
arquivos, evidência dos checks de limiar/invocação, comandos/resultados,
desvios.


---

