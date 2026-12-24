# Blood Song — Agente 03: Level Design, Balanceamento e QA

> **Fichas do autor (2026-12-23):** heróis Alaric von Kreiger, Roderick Arthurion, Morgana Salem, Calenor Silvanthir e Borin Stonefist; 9 lacaios por estágio (45 no total); Drácula na fase 150 e Lúcifer na 151, ambos com duas formas; 2 cenários por estágio. Nomes provisórios e a lista de 35 inimigos ficam supersedidos; os inimigos das fases 1–10 saem dos 9 lacaios do Estágio 1 das fichas, com remapeamento da ordem de ensino após a leitura integral do documento.

> **Decisão travada (2026-12-23):** o Blood Song roda no **Umbra25D Engine v1.1.0** (C++23 + Vulkan 1.3, ECS, Combat2D, EnemyAI, Camera25D, cenas .uscene, baker 3D→2.5D, hot-reload via C-ABI), supersedendo Godot 4/GDScript. Dados do motor são gerados dos CSV; a lacuna mobile entra no Marco 0 como spike Android. Fluxo oficial: Alexsandro dita, as Muses produzem conceitos/linguagem/prompts/dados e validam, o Google Antigravity constrói sobre o Umbra25D.

> **Versão reconciliada (2026-12-23):** este documento é a fonte dos valores canônicos da fatia vertical (combo 1,6 s, Guardião 65/35% com Galhos-Vivos na fase B, ordem de ensino das fases 1–10 e custos dos Slots), já refletidos nos demais entregáveis.

## 1. Missão desta frente

Desenhar e balancear a **fatia vertical do Blood Song**: Estágio 1 — Floresta e Pântano, fases 1–10, com **Alaric** jogável, os nove lacaios comuns do estágio e o **Guardião da Floresta** como chefão da fase 10.

Este documento é a especificação de trabalho para os agentes de programação, arte, animação, UI/UX e produção no Google Antigravity. Ele não substitui o espaço “Blood Song no Antigravity”; ele detalha a primeira entrega jogável a partir das decisões já fechadas.

### Decisões inegociáveis

- Hack and slash 2D gótico para **PC e mobile**, em **Umbra25D**.
- Arte de personagens e fases em **desenho gótico feito à mão**.
- Cinco heróis com auras próprias no jogo completo; na fatia vertical, apenas **Alaric** é jogável.
- Combate direcional: neutro **N-N-N**, **cima** como lançador, **frente** como investida e **baixo** como esmagamento.
- Quatro slots customizáveis de especiais; o **Slot 4** é o Ultimate e consome a barra de aura cheia.
- Jogo completo com **151 fases em 5 estágios**, **16 chefões** e **45 lacaios**, sendo 9 por estágio.
- Lúcifer é o último chefão, na fase 151, primeiro em forma humana e depois em forma de demônio. Ele não aparece na fatia vertical.
- Duração alvo de cada fase comum: **3–5 minutos** para um jogador de primeira viagem que não esteja farmando nem explorando todos os segredos.

### Inimigos do Estágio 1

1. **Galho-Vivo** — corpo a corpo terrestre.
2. **Sapo-Gigante Venenoso** — à distância, projéteis.
3. **Névoa-Espectral** — rápido, deslocamento curto e ataques de passagem.
4. **Cascudo Apodrecido** — tanque, golpes lentos e pesados.
5. **Inseto-Carne** — controlador, reduz visão e velocidade em área.
6. **Raiz-Subterrânea** — enterrado, exposto pelo esmagamento.
7. **Inseto-Carne da Árvore Morta** — suporte, cura e fortalece aliados com raízes.

---

## 2. Princípios de level design da fatia vertical

1. **Ensinar jogando.** Cada golpe e cada inimigo entra primeiro em situação segura e legível; só depois aparece combinado com outros.
2. **Um conceito novo por vez.** Nas fases 1–8, cada fase apresenta no máximo um golpe novo e um inimigo novo. A fase 9 combina; a fase 10 examina.
3. **Arenas curtas, respiros claros.** Combate em bolsões de 20–45 segundos, separados por trechos de plataforma, coleta ou leitura visual do cenário.
4. **Limite de pressão simultânea.** No início, no máximo 3 inimigos ativos atacando; no fim da fatia, no máximo 5, e nunca mais de 2 inimigos de controle/suporte ao mesmo tempo.
5. **Leitura antes de punição.** Todo ataque inimigo relevante tem telegrafia visual e sonora mínima de 0,45 s; ataques pesados, de 0,75 s ou mais.
6. **Mobile sem desvantagem estrutural.** Nenhum salto ou combo obrigatório pode exigir precisão de teclado. Plataformas críticas têm largura mínima de 2,2 m no mundo do jogo e bordas generosas de aterrissagem.
7. **Recompensa por domínio, não só por sobrevivência.** Combos longos, fases sem dano e segredos encontrados geram aura, poções, fragmentos ou registros de lore.
8. **Checkpoint justo.** Checkpoint antes de encontros de aprendizagem importantes e sempre antes do chefão. Morrer nunca deve obrigar repetir mais de 90 segundos de conteúdo já dominado.

### Estrutura padrão de fase

Cada fase comum segue, com variações, este ritmo:

- **Entrada e leitura do tema** — 20–40 s.
- **Trecho de plataforma ou travessia** — 30–60 s.
- **Encontro principal** — 60–120 s, em 2–4 ondas.
- **Respiro e recompensa** — 15–30 s.
- **Encontro de fechamento ou saída** — 30–60 s.

### Convenções usadas nas fichas

- **Ativos simultâneos**: inimigos que já entraram na arena e podem atacar. Inimigos aguardando fora de tela não contam.
- **Onda**: grupo que entra junto ou em sequência curta dentro da mesma arena.
- **Checkpoint**: ponto de retorno após morte, com vida restaurada e poções repostas até o mínimo da fase.
- **Recompensa principal**: item ou desbloqueio garantido ao concluir o objetivo.
- **Segredo**: recompensa opcional fora da rota principal.

---

## 3. Desenho detalhado das fases 1–10

## Fase 1 — “O Primeiro Corte”

**Objetivo:** atravessar a entrada da floresta, aprender movimento, pulo, esquiva e o combo neutro N-N-N, e derrotar o primeiro grupo de Galhos-Vivos.  
**Duração alvo:** 3 min.  
**Novidades:** movimento, pulo, esquiva, ataque neutro N-N-N; **Galho-Vivo**.  
**Checkpoint:** início da fase e antes da arena final.  
**Recompensa principal:** poção de cura menor; registro de lore “A Floresta que Escuta”.

### Trechos

1. **Clareira inicial — tutorial de movimento (30 s).** Chão plano, sem inimigos. Placas góticas desenhadas no cenário indicam mover, pular e esquivar. Um tronco caído exige pulo simples; uma raiz baixa exige esquiva ou pulo, sem dano por falha.
2. **Primeiro Galho-Vivo isolado (30 s).** Um Galho-Vivo surge à distância, estala os galhos e avança em linha reta. Tutorial contextual do ataque neutro. Ele tem vida reduzida nesta aparição: 24 HP em vez de 32.
3. **Plataformas de galhos (45 s).** Três plataformas ascendentes e uma descida segura. Coletáveis de aura em arco para ensinar a trajetória do pulo. Nenhum inimigo.
4. **Arena das raízes (60 s).** Onda 1: 2 Galhos-Vivos. Onda 2: 3 Galhos-Vivos, com no máximo 3 ativos. Espaço amplo e sem armadilhas para o jogador testar N-N-N e esquiva.
5. **Saída (30 s).** Checkpoint, poção e portão de raízes que se abre ao derrotar a última onda.

**Total de inimigos:** 6 Galhos-Vivos.  
**Critério de aprendizagem:** o jogador deve conseguir executar N-N-N completo pelo menos uma vez sem instrução adicional na arena final.

---

## Fase 2 — “Asas sobre o Brejo”

**Objetivo:** cruzar passarelas sobre água rasa, aprender a investida para frente e lidar com projéteis do Sapo-Gigante Venenoso.  
**Duração alvo:** 3–4 min.  
**Novidades:** ataque + frente; **Sapo-Gigante Venenoso**.  
**Checkpoints:** início e após a primeira passarela.  
**Recompensa principal:** aumento pequeno da bolsa de poções ou fragmento de aura, conforme o sistema final de progressão.

### Trechos

1. **Passarela quebrada (40 s).** Vão horizontal que pode ser vencido com pulo + investida. Tutorial do ataque + frente em área sem inimigos. Cair na água rasa causa retorno à margem, sem dano.
2. **Primeiro Raiz-Subterrânea-Gigante (40 s).** Um Raiz-Subterrânea-Gigante pousado em galho dispara projéteis lentos e bem telegrafados. O jogador pode avançar com investida entre disparos ou aguardar o corvo descer.
3. **Galhos e projéteis (60 s).** Plataformas em zigue-zague; 2 Raízes-Subterrâneas-Gigantes em alturas diferentes, mas apenas um dispara por vez nos primeiros 20 segundos.
4. **Arena da margem (75 s).** Onda 1: 2 Galhos-Vivos + 1 Raiz-Subterrânea-Gigante. Onda 2: 3 Galhos-Vivos + 1 Raiz-Subterrânea-Gigante. Máximo de 4 ativos, com no máximo 1 Raiz-Subterrânea-Gigante ativo.
5. **Segredo opcional.** Plataforma alta atrás da cachoeira de lama com fragmento de lore e coletável de aura cheia.

**Total de inimigos:** 5 Galhos-Vivos, 4 Raízes-Subterrâneas-Gigantes.  
**Critério de aprendizagem:** usar a investida para fechar distância ou atravessar o vão sem cair mais de duas vezes.

---

## Fase 3 — “O Névoa-Espectral entre as Árvores”

**Objetivo:** subir pela copa retorcida, aprender o lançador para cima e enfrentar inimigos rápidos.  
**Duração alvo:** 3–4 min.  
**Novidades:** ataque + cima; **Névoa-Espectral**.  
**Checkpoints:** base da árvore e plataforma intermediária.  
**Recompensa principal:** poção de purificação menor, apresentada antes de qualquer veneno obrigatório.

### Trechos

1. **Base da árvore (35 s).** Tutorial do lançador contra um boneco de raízes ou Galho-Vivo isolado com vida alta o suficiente para ser lançado. O objetivo é mostrar que o inimigo sobe e fica vulnerável.
2. **Subida de galhos (60 s).** Plataformas verticais, cipós móveis lentos e coletáveis. Sem inimigos nos primeiros dois terços; no topo, 1 Raiz-Subterrânea-Gigante em posição fixa.
3. **Primeiro Névoa-Espectral (45 s).** Arena circular em galho largo. O Névoa-Espectral aparece, marca uma linha de passagem e atravessa a arena. Após cada passagem, fica vulnerável por 1,2 s.
4. **Copa em combate (90 s).** Onda 1: 2 Névoas-Espectrais alternando passagens. Onda 2: 2 Galhos-Vivos + 1 Névoa-Espectral + 1 Raiz-Subterrânea-Gigante. Máximo de 4 ativos; Névoas-Espectrais nunca atacam ao mesmo tempo nesta fase.
5. **Descida e saída (30 s).** Descida por folhas gigantes, recompensa e checkpoint final.

**Total de inimigos:** 3 Galhos-Vivos, 2 Raízes-Subterrâneas-Gigantes, 3 Névoas-Espectrais.  
**Critério de aprendizagem:** lançar um inimigo ao ar e acertar pelo menos um golpe adicional antes de ele cair.

---

## Fase 4 — “Lama e Veneno”

**Objetivo:** atravessar a transição da floresta para o pântano, aprender o esmagamento para baixo e reconhecer perigo de área.  
**Duração alvo:** 4 min.  
**Novidades:** ataque + baixo; **Raiz-Subterrânea**.  
**Checkpoints:** entrada do pântano e antes da arena de fechamento.  
**Recompensa principal:** poção de purificação; desbloqueio visual do bestiário do Raiz-Subterrânea.

### Trechos

1. **Raízes quebráveis (40 s).** Tutorial do esmagamento: piso de raízes rachadas só quebra com ataque + baixo. Abaixo há coletáveis e uma rota de retorno.
2. **Primeiro Raiz-Subterrânea (45 s).** Um Raiz-Subterrânea isolado infla, pisca e salta em direção ao jogador. Se for derrotado à distância segura, explode e deixa poça venenosa por 4 s. O tutorial mostra a poça como área proibida.
3. **Ilhas do pântano (75 s).** Plataformas baixas sobre lama que reduz velocidade, mas não causa dano. 2 Raízes-Subterrâneas em ilhas separadas e 1 Raiz-Subterrânea-Gigante ao fundo. O jogador escolhe entre esmagar, investir ou esperar a explosão.
4. **Arena da lama (90 s).** Onda 1: 3 Galhos-Vivos + 1 Raiz-Subterrânea. Onda 2: 2 Névoas-Espectrais + 2 Raízes-Subterrâneas. Máximo de 4 ativos e no máximo 2 poças venenosas simultâneas.
5. **Saída (30 s).** Checkpoint, cura e vista do pântano profundo.

**Total de inimigos:** 3 Galhos-Vivos, 1 Raiz-Subterrânea-Gigante, 2 Névoas-Espectrais, 5 Raízes-Subterrâneas.  
**Critério de aprendizagem:** quebrar o piso com esmagamento e evitar pelo menos uma poça venenosa sem instrução repetida.

---

## Fase 5 — “Névoa que Respira”

**Objetivo:** atravessar uma área de baixa visibilidade, aprender o Slot 1 e priorizar alvos de controle.  
**Duração alvo:** 4 min.  
**Novidades:** **Slot 1 — Corte Giratório**; **Inseto-Carne**.  
**Checkpoints:** antes da névoa e no centro da fase.  
**Recompensa principal:** Slot 1 desbloqueado permanentemente para a fatia vertical.

### Trechos

1. **Pedra de aura (40 s).** Alaric recebe o Slot 1. Tutorial em arena segura contra 3 raízes animadas ou Galhos-Vivos fracos agrupados, mostrando o giro completo ao redor do personagem.
2. **Primeiro Inseto-Carne (50 s).** Um Inseto-Carne surge e cria uma zona que reduz visão e velocidade. Ele não causa dano direto alto; o perigo é ficar preso nela enquanto outros atacam. Nesta aparição, ele está sozinho.
3. **Caminho de lanternas (75 s).** Plataformas guiadas por lanternas góticas. 1 Inseto-Carne + 2 Galhos-Vivos; depois 1 Inseto-Carne + 1 Raiz-Subterrânea-Gigante. A névoa nunca cobre a tela inteira no mobile.
4. **Arena do véu (90 s).** Onda 1: 1 Inseto-Carne + 3 Galhos-Vivos. Onda 2: 1 Inseto-Carne + 2 Névoas-Espectrais + 1 Raiz-Subterrânea. Máximo de 4 ativos e apenas 1 Inseto-Carne por vez.
5. **Clareira de respiro (25 s).** Checkpoint, poção e dissipação visual da névoa.

**Total de inimigos:** 6 Galhos-Vivos, 1 Raiz-Subterrânea-Gigante, 2 Névoas-Espectrais, 1 Raiz-Subterrânea, 4 Insetos-Carne.  
**Critério de aprendizagem:** usar o Slot 1 contra grupo ou após o lançador e sair da zona de névoa antes de ser cercado.

---

## Fase 6 — “O Inseto-Carne da Árvore Morta”

**Objetivo:** invadir um círculo ritualístico, aprender o Slot 2 e entender prioridade de alvo contra suporte.  
**Duração alvo:** 4 min.  
**Novidades:** **Slot 2 — Investida Aprimorada**; **Inseto-Carne da Árvore Morta**.  
**Checkpoints:** entrada do círculo e após a primeira arena ritual.  
**Recompensa principal:** Slot 2 desbloqueado; fragmento de lore sobre a corrupção da floresta.

### Trechos

1. **Corredor de espinhos (40 s).** Tutorial do Slot 2: distância maior que a investida comum, com rastro de aura vermelha, atravessando lacaios pequenos e um vão longo.
2. **Primeiro Espírito da Árvore Morta (60 s).** Um Espírito da Árvore Morta atrás de 2 Galhos-Vivos cria raízes que prendem por 0,8 s e fortalece os aliados. O tutorial destaca visualmente o feixe de raízes para ensinar prioridade.
3. **Círculo externo (75 s).** Plataformas em anel, 1 Espírito da Árvore Morta + 2 Raízes-Subterrâneas-Gigantes em posições opostas. O jogador precisa usar Slot 2 ou investida para alcançar o suporte.
4. **Arena ritual (105 s).** Onda 1: 1 Espírito da Árvore Morta + 3 Galhos-Vivos. Onda 2: 1 Espírito da Árvore Morta + 2 Névoas-Espectrais + 1 Inseto-Carne. Máximo de 4 ativos; o fortalecimento do Espírito da Árvore Morta não pode superar o dano médio do combo básico.
5. **Altar quebrado (30 s).** Recompensa, checkpoint e abertura para a área do Cascudo Apodrecido.

**Total de inimigos:** 5 Galhos-Vivos, 2 Raízes-Subterrâneas-Gigantes, 2 Névoas-Espectrais, 1 Inseto-Carne, 3 Espíritos da Árvore Morta.  
**Critério de aprendizagem:** interromper ou derrotar o Espírito da Árvore Morta antes que ele cure duas vezes na mesma arena.

---

## Fase 7 — “O Peso da Lama”

**Objetivo:** enfrentar o primeiro tanque, aprender o Slot 3 e usar distância, postura e janelas de vulnerabilidade.  
**Duração alvo:** 4–5 min.  
**Novidades:** **Slot 3 — Projétil Elemental Vermelho**; **Cascudo Apodrecido**.  
**Checkpoints:** antes da ponte e antes da arena do Cascudo Apodrecido.  
**Recompensa principal:** Slot 3 desbloqueado; poção de cura maior.

### Trechos

1. **Alvos de pedra (40 s).** Tutorial do Slot 3 contra alvos distantes e um alvo protegido por barreira baixa, mostrando alcance médio e custo de aura.
2. **Ponte de troncos (60 s).** Travessia com 2 Raízes-Subterrâneas-Gigantes e 1 Névoa-Espectral. A ponte tem trechos seguros marcados para o jogador não ser empurrado sem leitura.
3. **Primeiro Cascudo Apodrecido (90 s).** Arena ampla. O Cascudo Apodrecido usa pancada frontal lenta e onda de lama no chão. Após a pancada, fica com a guarda aberta por 1,5 s. Sem outros inimigos nos primeiros 45 s; depois entram 2 Galhos-Vivos, um de cada vez.
4. **Pântano profundo (90 s).** Onda 1: 1 Cascudo Apodrecido + 1 Espírito da Árvore Morta, com o Espírito da Árvore Morta vulnerável e sem cura infinita. Onda 2: 2 Raízes-Subterrâneas + 2 Névoas-Espectrais + 1 Inseto-Carne. Máximo de 4 ativos; Cascudo Apodrecido conta como 2 vagas de pressão.
5. **Saída (30 s).** Checkpoint, cura e vista da árvore ancestral do Guardião.

**Total de inimigos:** 2 Galhos-Vivos, 2 Raízes-Subterrâneas-Gigantes, 3 Névoas-Espectrais, 2 Raízes-Subterrâneas, 1 Inseto-Carne, 1 Espírito da Árvore Morta, 2 Cascudos Apodrecidos.  
**Critério de aprendizagem:** reconhecer a janela após a pancada do Cascudo Apodrecido e usar Slot 3 sem desperdiçar toda a aura antes da arena final.

---

## Fase 8 — “A Canção Vermelha”

**Objetivo:** dominar a barra de aura e o Ultimate, combinando todos os golpes em encontros de média complexidade.  
**Duração alvo:** 4–5 min.  
**Novidades:** **Slot 4 — Ultimate de Aura Vermelha**. Nenhum inimigo novo.  
**Checkpoints:** início, meio e antes da arena final.  
**Recompensa principal:** Slot 4 desbloqueado; registro de lore sobre as cinco Auras.

### Trechos

1. **Santuario da aura (45 s).** Tutorial do Ultimate contra grupo controlado de 4 Galhos-Vivos fracos. A barra começa cheia apenas neste tutorial para o jogador ver o efeito completo.
2. **Floresta em chamas frias (75 s).** Plataformas e combate misturados: 2 Névoas-Espectrais, 2 Raízes-Subterrâneas-Gigantes e 1 Inseto-Carne em encontros separados. Coletáveis de aura recompensam combos sem dano.
3. **Arena da canção (105 s).** Onda 1: 1 Cascudo Apodrecido + 2 Galhos-Vivos. Onda 2: 1 Espírito da Árvore Morta + 2 Raízes-Subterrâneas + 1 Névoa-Espectral. Onda 3: 1 Inseto-Carne + 3 Galhos-Vivos. Máximo de 4 ativos; Ultimate deve ser uma opção forte, não uma obrigação.
4. **Rota de domínio opcional (45 s).** Desafio de plataformas com recompensa de aura cheia e poção, sem bloquear o caminho principal.
5. **Portão ancestral (30 s).** Checkpoint e preparação para a fase 9.

**Total de inimigos:** 7 Galhos-Vivos, 2 Raízes-Subterrâneas-Gigantes, 3 Névoas-Espectrais, 2 Raízes-Subterrâneas, 2 Insetos-Carne, 1 Espírito da Árvore Morta, 1 Cascudo Apodrecido.  
**Critério de aprendizagem:** encher a barra por combate e decidir conscientemente entre guardar o Ultimate ou usá-lo para controlar uma onda.

---

## Fase 9 — “A Prova das Raízes”

**Objetivo:** fase de exame da fatia vertical: plataformas, todos os inimigos do estágio e combinações que antecipam o chefão, sem introduzir regra nova.  
**Duração alvo:** 5 min.  
**Novidades:** nenhuma mecânica nova; combinações completas.  
**Checkpoints:** início, após a segunda arena e antes do trecho final.  
**Recompensa principal:** poção maior, aura cheia opcional por segredo e acesso à arena do Guardião.

### Trechos

1. **Subida das raízes (60 s).** Plataformas verticais com 2 Raízes-Subterrâneas-Gigantes e 1 Névoa-Espectral. Quedas retornam à plataforma anterior com dano pequeno ou nenhum, conforme a dificuldade.
2. **Arena da matilha (75 s).** Onda 1: 3 Galhos-Vivos + 1 Raiz-Subterrânea. Onda 2: 2 Névoas-Espectrais + 1 Inseto-Carne. Testa controle de grupo e saída da névoa.
3. **Arena do ritual (90 s).** Onda 1: 1 Espírito da Árvore Morta + 2 Galhos-Vivos + 1 Raiz-Subterrânea-Gigante. Onda 2: 1 Espírito da Árvore Morta + 1 Cascudo Apodrecido. Testa prioridade de alvo e janela do tanque.
4. **Travessia final (60 s).** Vãos longos, piso quebrável, zona de névoa curta e 2 Raízes-Subterrâneas em ilhas. Todos os golpes direcionais têm uso natural, mas nenhum é obrigatório de forma punitiva.
5. **Antecâmara do Guardião (45 s).** Checkpoint, cura, bancada de preparação de slots e vista da arena da fase 10.

**Total de inimigos:** 5 Galhos-Vivos, 3 Raízes-Subterrâneas-Gigantes, 3 Névoas-Espectrais, 3 Raízes-Subterrâneas, 1 Inseto-Carne, 2 Espíritos da Árvore Morta, 1 Cascudo Apodrecido.  
**Critério de aprendizagem:** concluir sem depender de Ultimate em todas as arenas e chegar à antecâmara com pelo menos uma poção ou com recursos recuperáveis no checkpoint.

---

## Fase 10 — “Guardião da Floresta”

**Objetivo:** derrotar o Guardião da Floresta em arena fechada, aplicando lançador, investida, esmagamento, slots, esquiva e leitura de telegrafias.  
**Duração alvo:** 3–5 min, incluindo entrada curta.  
**Novidades:** chefão; invocação limitada de lacaios; raízes que prendem.  
**Checkpoint:** imediatamente antes da arena, com cura e preparação de slots.  
**Recompensa principal:** conclusão da fatia vertical, fragmento da Blood Song do Estágio 1 e tela de resultados da demo.

### Estrutura

1. **Entrada (30 s).** Corredor curto, checkpoint, poções repostas até o mínimo de 2 e vista da arena circular de raízes.
2. **Fase A do chefão — 100% a 65% de HP.** Guardião usa pancada de galho, erupção de raízes em zonas marcadas e pisada com onda no chão. Ritmo lento e legível.
3. **Fase B — 65% a 35% de HP.** Acrescenta investida de cipós laterais e invoca até 2 Galhos-Vivos por vez, com limite total de 4 invocações nesta fase. O chefão pausa brevemente após invocar, criando janela de dano.
4. **Fase C — abaixo de 35% de HP.** Sequências um pouco mais rápidas, raízes em padrão duplo e pisada seguida de cipós. Sem invocações novas para evitar caos no fim.
5. **Derrota e recompensa (30 s).** Animação de desintegração em folhas, fragmento da Blood Song, resultados de tempo, mortes, maior combo e dano recebido.

**Total de inimigos:** Guardião da Floresta + até 4 Galhos-Vivos invocados.  
**Critério de aprendizagem:** o jogador deve reconhecer as zonas de raiz, pular ou esquivar da onda da pisada e atacar nas janelas após pancada e invocação.

---

## 4. Curva de dificuldade da fatia vertical

| Fase | Foco | Inimigos totais | Máx. ativos | Pressão esperada | Mortes aceitáveis em primeira passagem* |
|---:|---|---:|---:|---|---:|
| 1 | Movimento e N-N-N | 6 | 3 | Muito baixa | 0–1 |
| 2 | Investida e projéteis | 9 | 4 | Baixa | 0–1 |
| 3 | Lançador e velocidade | 8 | 4 | Baixa | 0–2 |
| 4 | Esmagamento e veneno | 11 | 4 | Baixa–média | 0–2 |
| 5 | Slot 1 e controle | 14 | 4 | Média | 1–2 |
| 6 | Slot 2 e suporte | 13 | 4 | Média | 1–2 |
| 7 | Slot 3 e tanque | 13 | 4 | Média | 1–3 |
| 8 | Ultimate e combinações | 18 | 4 | Média–alta | 1–3 |
| 9 | Exame geral | 18 | 4 | Alta para a fatia | 1–3 |
| 10 | Chefão | 1 + até 4 invocados | 3 | Alta, mas legível | 1–4 |

\* Faixa de referência para playtest com jogadores familiarizados com jogos de ação 2D. Não é meta de punição; serve para detectar picos anormais.

### Regras da curva

- A dificuldade sobe por **combinação e leitura**, não por inflar HP dos inimigos comuns.
- Inimigos antigos continuam relevantes porque mudam de companhia e de terreno, não porque ganham dano desproporcional.
- Nenhuma fase comum deve exigir Ultimate para ser concluída.
- O primeiro Cascudo Apodrecido e o Guardião são picos de aprendizagem; a fase seguinte a um pico deve ter respiro inicial.
- No modo Normal, o jogador deve conseguir terminar a fatia vertical em uma sessão de teste sem farmar recursos.
- No modo Pesadelo, aumentar agressividade, simultaneidade e dano moderado; não apenas multiplicar HP.

---

## 5. Tabela de números-base

Estes valores são o ponto de partida para implementação e playtest. Devem ficar em tabelas de dados editáveis no Umbra25D, não espalhados pelo código.

### 5.1 Alaric

| Parâmetro | Valor-base | Observação |
|---|---:|---|
| HP máximo | 100 | Fatia vertical sem equipamentos |
| Velocidade de corrida | 5,2 m/s | Responsiva, sem sensação de patinação |
| Altura de pulo | 2,4 m | Alcança plataformas de tutorial com margem |
| Tempo até ápice do pulo | 0,38 s | Pulo ágil, mas controlável no mobile |
| Esquiva | 3,2 m em 0,28 s | Invulnerável por 0,22 s |
| Cooldown da esquiva | 0,65 s | Evita spam defensivo |
| Poção de cura menor | +35 HP | Uso em 0,7 s, interrompível por dano pesado |
| Poção de purificação | Remove veneno/lentidão | Não cura HP |
| Barra de aura | 0–100 | Ultimate exige 100 |
| Aura por golpe básico acertado | +3 | N-N-N completo gera +9 se todos acertarem |
| Aura por golpe direcional acertado | +4 | Lançador, investida ou esmagamento |
| Aura ao derrotar inimigo comum | +4 | Cascudo Apodrecido e Espírito da Árvore Morta geram +8 |
| Aura ao receber dano | +2 | Pequena compensação, sem incentivar apanhar |
| Perda de aura ao morrer | Volta a 50 | Evita frustração total no checkpoint |

### Golpes do Alaric

| Golpe | Dano | Tempo total | Cooldown/custo | Função |
|---|---:|---:|---|---|
| Neutro 1 | 8 | 0,32 s | — | Início do combo |
| Neutro 2 | 8 | 0,32 s | — | Continuação |
| Neutro 3 | 12 | 0,45 s | — | Finalização com empurrão leve |
| Cima — lançador | 10 | 0,50 s | — | Lança inimigos leves/médios |
| Frente — investida | 12 | 0,45 s | — | Fecha distância e atravessa espaço curto |
| Baixo — esmagamento | 18 | 0,65 s | — | Quebra guarda leve, derruba e quebra pisos marcados |
| Slot 1 — Corte Giratório | 16 | 0,60 s | Cooldown 6 s, sem custo de aura | Controle ao redor e continuação aérea |
| Slot 2 — Investida Aprimorada | 20 | 0,55 s | Cooldown 8 s, sem custo de aura | Travessia longa e dano em linha |
| Slot 3 — Projétil Vermelho | 22 | 0,55 s | Cooldown 10 s e 15 de aura | Alcance médio e pressão segura |
| Slot 4 — Ultimate | 60 | 1,60 s | 100 de aura | Dano alto em área frontal ampla |

### Janela de combo

- Janela inicial após cada acerto: **1,6 s** sem acertar para manter o contador.
- Receber dano não zera imediatamente o contador, mas reduz a janela restante pela metade.
- Marcos de combo para feedback e recompensa: 10, 25, 50 e 100 acertos.
- O contador não deve conceder dano extra na fatia vertical; ele recompensa aura, pontuação e sensação de domínio.

### 5.2 Inimigos comuns do Estágio 1

| Inimigo | HP | Dano principal | Velocidade/ritmo | Cooldown do ataque | Aura ao derrotar | Papel e leitura |
|---|---:|---:|---|---:|---:|---|
| Galho-Vivo | 32 | Golpe de galho 8; investida 10 | 3,4 m/s | 1,4 s | +4 | Corpo a corpo básico; estala antes de investir |
| Sapo-Gigante Venenoso | 24 | Projétil 7; bicada 6 | Voo curto 3,0 m/s | 2,2 s | +4 | Pressão à distância; projétil lento e visível |
| Névoa-Espectral | 28 | Passagem 9 | Rajada 7,0 m/s | 2,6 s | +5 | Rápido; marca a linha antes de atravessar |
| Cascudo Apodrecido | 110 | Pancada 16; onda 12 | 1,6 m/s | 2,8 s | +8 | Tanque; janela longa após pancada |
| Inseto-Carne | 40 | Pulso 5; lentidão de 30% | Flutua 1,8 m/s | 3,5 s | +6 | Controlador; zona de névoa visível e evitável |
| Raiz-Subterrânea | 20 | Salto 6; explosão 12; veneno 3/s por 4 s | Saltos curtos | 2,0 s | +4 | Explosivo; infla e pisca antes de explodir |
| Inseto-Carne da Árvore Morta | 56 | Raiz 6 e prisão 0,8 s; cura aliada 18 | 2,2 m/s | Cura 6 s; raiz 4 s | +8 | Suporte; feixe de raízes bem visível |

### Regras de comportamento

- Inimigos comuns não devem atacar fora da tela.
- No máximo dois inimigos corpo a corpo atacam no mesmo instante nas fases 1–6; no máximo três nas fases 7–9.
- Projéteis inimigos têm velocidade inicial de 6 m/s e podem ser evitados por pulo, esquiva ou mudança de altura.
- A cura do Espírito da Árvore Morta tem alcance máximo, linha de visão e pode ser interrompida por dano pesado, lançador ou esmagamento.
- A zona do Inseto-Carne dura 5 s, tem borda visível e nunca reduz a velocidade do jogador abaixo de 65% do normal.
- A poça do Raiz-Subterrânea dura 4 s, causa dano apenas se o jogador permanecer nela e nunca surge embaixo de checkpoint ou plataforma obrigatória sem rota alternativa.

### 5.3 Guardião da Floresta

| Parâmetro | Valor-base |
|---|---:|
| HP total | 650 |
| Fase A | 100%–65% HP |
| Fase B | 65%–35% HP, com invocações limitadas |
| Fase C | Abaixo de 35% HP, padrões mais rápidos |
| Pancada de galho | 16 de dano, telegrafia de 0,80 s |
| Erupção de raízes | 12 de dano e prisão de 0,7 s, zonas marcadas por 0,75 s |
| Pisada com onda no chão | 14 de dano, telegrafia de 0,70 s |
| Investida de cipós | 12 de dano por cipó, telegrafia de 0,60 s |
| Invocação | Até 2 Galhos-Vivos por vez, máximo de 4 na luta |
| Janela após pancada | 1,4 s |
| Janela após invocação | 1,8 s |
| Resistência a lançamento | Não é lançado; recebe dano e leve recuo visual |
| Duração esperada da luta | 2–3,5 min para jogador que já aprendeu os golpes |

O Guardião não deve ter dano de contato passivo alto. O perigo deve vir dos ataques telegrafados, não de encostar no modelo do chefão.

---

## 6. Roteiro de playtest

### 6.1 Objetivo do teste

Responder a três perguntas:

1. O combate do Alaric é **divertido, responsivo e legível** no PC e no mobile?
2. O jogador aprende golpes e inimigos **sem depender de texto longo**?
3. A fatia vertical tem **ritmo e dificuldade** adequados para virar a base das 151 fases?

### 6.2 Participantes e formato

- Rodada inicial: **5–8 jogadores** por plataforma, se possível.
- Perfil misto: jogadores de ação 2D, jogadores casuais de mobile e pelo menos 2 pessoas sem familiaridade com hack and slash.
- Sessão de **35–50 minutos**: fases 1–10, com pausas apenas entre fases.
- Testar PC com teclado e, se houver, gamepad. Testar mobile em aparelho real, não só emulador.
- Não explicar golpes antes da fase correspondente; observar se o tutorial dentro do jogo funciona.

### 6.3 Tarefas observadas

Durante a sessão, registrar sem interromper:

- Tempo por fase, mortes, dano recebido e poções usadas.
- Uso de cada golpe: N-N-N, cima, frente, baixo, Slots 1–4 e esquiva.
- Maior combo, tempo médio de combo e frequência de quebra do contador.
- Inimigo que mais causou dano e inimigo que mais demorou a ser entendido.
- Quedas de plataforma e pontos de confusão de rota.
- No mobile: toques errados, botões acionados sem intenção e momentos em que o dedo cobre inimigos ou telegrafias.
- No Guardião: mortes por ataque, tempo de luta e se o jogador percebeu as janelas de dano.

### 6.4 Perguntas após cada bloco

**Após a fase 3**

1. Qual golpe você entendeu mais rápido? Qual demorou mais?
2. O lançador para cima pareceu útil ou apenas bonito?
3. Algum inimigo pareceu injusto? Por quê?

**Após a fase 6**

1. Você percebeu quando devia atacar o Espírito da Árvore Morta antes dos outros?
2. A névoa atrapalhou a leitura ou criou tensão boa?
3. Os Slots 1 e 2 parecem diferentes o bastante da investida e do combo básico?

**Após a fase 10**

1. Em uma escala de 1 a 5, como foi a sensação de acertar golpes?
2. Em uma escala de 1 a 5, como foi a velocidade do Alaric?
3. Em uma escala de 1 a 5, como foi o peso dos golpes?
4. O Guardião pareceu difícil, justo ou confuso?
5. Qual fase você jogaria de novo agora? Qual você pularia?
6. No mobile, algum botão ficou no lugar errado ou pequeno demais?
7. Você entendeu para que serve a barra de aura sem alguém explicar?

### 6.5 Métricas e sinais de alerta

| Métrica | Sinal saudável | Sinal de alerta |
|---|---|---|
| Conclusão das fases 1–3 | Maioria conclui sem ajuda externa | Jogador não descobre golpe direcional |
| Tempo por fase comum | 3–5 min | Acima de 6 min por confusão ou HP excessivo |
| Mortes até a fase 5 | 0–3 no total para perfil médio | Mortes repetidas no mesmo encontro |
| Uso de golpes | Todos os direcionais aparecem naturalmente | Jogador usa só N-N-N porque o resto não compensa |
| Ultimate | Usado por escolha em momentos de pressão | Guardado para sempre ou gasto sem entender |
| Dano por inimigo | Distribuído entre tipos | Um inimigo responde por dano desproporcional |
| Mobile | Erros de toque raros e recuperáveis | Esquiva/ataque trocados com frequência |
| Guardião | Mortes diminuem após aprender padrões | Mortes sem o jogador saber o que o atingiu |

### 6.6 Eventos mínimos de telemetria local

Para builds de teste, registrar em arquivo local ou painel de debug:

- `level_started`, `level_completed`, `player_died`, `checkpoint_reached`
- `attack_used` com tipo de golpe e acerto/erro
- `combo_ended` com maior combo e motivo da quebra
- `damage_taken` com fonte do dano
- `enemy_defeated` com tipo de inimigo
- `slot_used`, `ultimate_used`, `potion_used`
- `boss_phase_changed`, `boss_defeated`

A telemetria da fatia vertical é para balanceamento. Não deve coletar dados pessoais nem exigir conta.

---

## 7. Critérios de aceite da fatia vertical

A fatia vertical só está pronta para virar base de produção quando todos os itens abaixo forem verdadeiros:

### Jogabilidade

- [ ] Alaric executa movimento, pulo, esquiva, N-N-N, cima, frente, baixo e Slots 1–4 com resposta imediata no PC e no mobile.
- [ ] Cada golpe tem função clara e pelo menos um momento natural de uso nas fases 1–10.
- [ ] Combo, aura, HP, poções e cooldowns são legíveis no HUD sem cobrir a ação.
- [ ] Nenhuma fase comum exige Ultimate, farm ou conhecimento prévio externo.

### Fases e inimigos

- [ ] As fases 1–9 duram, em média, 3–5 minutos para jogador de primeira viagem.
- [ ] Os nove lacaios do Estágio 1 aparecem com introdução gradual e função distinta.
- [ ] Nenhum encontro ultrapassa o limite de pressão simultânea definido nesta especificação.
- [ ] Checkpoints evitam repetição longa após morte.
- [ ] O Guardião da Floresta tem três fases legíveis, invocação limitada e janelas claras de dano.

### Plataformas

- [ ] PC: teclado e gamepad funcionam sem remapeamento obrigatório.
- [ ] Mobile: botões de toque são grandes, configuráveis e não escondem telegrafias críticas.
- [ ] Resolução base 1920×1080 escala sem cortar HUD nem arena em telas comuns de PC e celular.
- [ ] Desempenho alvo de 60 fps nas cenas da fatia vertical em aparelho mobile intermediário de teste.

### Arte e leitura

- [ ] Personagens, inimigos e cenários seguem desenho gótico feito à mão.
- [ ] Silhuetas dos nove lacaios são distinguíveis em tamanho de gameplay.
- [ ] Telegrafias de ataque, zonas de perigo e feixe de raízes do Espírito da Árvore Morta são visíveis sobre o fundo.
- [ ] Aura vermelha do Alaric se destaca sem apagar inimigos ou plataformas.

### Produção

- [ ] Números de HP, dano, cooldown e aura estão em dados editáveis, não fixos no código.
- [ ] Encontros são montados por dados ou cenas reutilizáveis, permitindo ajustar quantidades sem reprogramar a fase.
- [ ] Bugs de bloqueio de progresso, queda infinita e checkpoint inválido estão zerados na build de aceite.
- [ ] O pacote para o Google Antigravity contém backlog, prompts, especificações e critérios de aceite coerentes com este documento.

---

## 8. Riscos de balanceamento e mitigação

| Risco | Sintoma no playtest | Mitigação inicial |
|---|---|---|
| N-N-N domina tudo | Jogador ignora direcionais e slots | Dar funções exclusivas: lançar, fechar distância, quebrar guarda/piso e controlar grupo |
| Ultimate forte demais | Chefão perde fases inteiras sem luta | Manter dano em 60, exigir barra cheia e evitar ganho de aura excessivo em lacaios invocados |
| Ultimate fraco ou esquecido | Barra cheia por longos períodos | Feedback visual/sonoro quando cheia e encontros que recompensam uso, sem obrigar |
| Espírito da Árvore Morta cria luta infinita | HP dos aliados sobe mais rápido que o dano do jogador | Cura de 18 a cada 6 s, interrompível e com alcance/linha de visão |
| Névoa frustra no mobile | Jogador não vê telegrafias ou plataformas | Borda visível, duração curta, nunca cobrir a tela inteira e reduzir lentidão máxima |
| Raiz-Subterrânea pune sem leitura | Explosão parece instantânea | Inflar e piscar antes, som crescente e poça com borda clara |
| Cascudo Apodrecido vira esponja de HP | Luta longa e repetitiva | HP de 110, janelas generosas e dano do jogador concentrado após a pancada |
| Guardião invoca demais | Arena vira caos e o chefão some no meio dos lacaios | Máximo de 2 Galhos-Vivos ativos e 4 invocações totais, sem invocação na fase final |
| Plataforma mobile injusta | Quedas repetidas no mesmo salto | Plataformas largas, bordas generosas e retorno rápido sem dano alto |
| Dificuldade sobe por HP | Fases finais só demoram mais | Subir por combinação, terreno e simultaneidade controlada, não por inflação de HP |
| Aura escassa demais | Slot 3 e Ultimate quase nunca aparecem | Garantir ganho por acerto, derrota de inimigo e coletáveis de rota |
| Aura abundante demais | Especiais substituem o combate básico | Cooldowns firmes, custo no Slot 3 e Ultimate apenas com barra cheia |

---

## 9. Notas de implementação para Umbra25D e Antigravity

- Criar recursos de dados para herói, golpes, inimigos, encontros e chefão, com os números desta especificação como valores iniciais.
- Separar **encontro** de **fase**: cada arena declara ondas, limites de ativos, checkpoints e recompensas, permitindo reutilizar o sistema nas 151 fases.
- Nomear eventos de tutorial por fase e golpe, para que QA consiga desligar ou repetir tutoriais em testes.
- Manter um modo debug de balanceamento com HP, dano, cooldowns, aura e contagem de inimigos ativos visíveis apenas em build de teste.
- Registrar cada ajuste de número com motivo e resultado de playtest; não alterar HP, dano e simultaneidade ao mesmo tempo sem isolar a causa.
- Ao expandir para os outros estágios, preservar os sete papéis de inimigo por estágio e variar comportamento, terreno e combinações antes de criar exceções.

---

## 10. Resumo da entrega

A fatia vertical ensina o combate em camadas: **N-N-N e Galho-Vivo** na fase 1; **investida e Raiz-Subterrânea-Gigante** na 2; **lançador e Névoa-Espectral** na 3; **esmagamento e Raiz-Subterrânea** na 4; **Slot 1 e Inseto-Carne** na 5; **Slot 2 e Espírito da Árvore Morta** na 6; **Slot 3 e Cascudo Apodrecido** na 7; **Ultimate** na 8; exame completo na 9; e **Guardião da Floresta** na 10. Os números-base mantêm o Alaric ágil, os inimigos legíveis e o chefão desafiador sem depender de inflação de HP. O playtest deve validar sensação, aprendizagem e justiça antes de a produção escalar para os cinco estágios.
