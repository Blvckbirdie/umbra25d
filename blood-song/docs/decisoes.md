# Blood Song — log de decisões travadas

Decisão travada só muda com nova ordem do Alexsandro. Datas em
America/Sao_Paulo.

## 2026-12-23

- Alexsandro quer continuar o desenvolvimento do Blood Song, projeto
  compartilhado pelo Blvckbirdie Records.
- Base do jogo (espaço "Blood Song no Antigravity" + design): hack and slash
  2D gótico à mão, PC + mobile, 5 heróis com auras, combate direcional +
  combo + 4 Slots (Slot 4 = Ultimate), 151 fases em 5 estágios, 16 chefões
  com Lúcifer por último na fase 151, fatia vertical fases 1–10 primeiro.
  Divergências do PDF de design (150 fases, 15 chefões, Soberano das Trevas
  final, motor em aberto) ficam supersedidas.
- **Equipe sem segredos:** tudo que o Alexsandro disser a um Muse sobre o
  Blood Song é dividido com o Muse do Blvckbirdie Records, e vice-versa; os
  dois lados criam agentes para desenvolver o jogo.
- **Propósito:** o jogo é ponto de partida/prova de conceito de criar com IA
  a engenharia inteira; depois, um app maior para melhorar a vida da
  humanidade.
- História contada pelo Alexsandro (filho de Drácula e Mary; ver
  `historia.md`).
- Valores canônicos reconciliados entre os entregáveis 01–05: combo 1,6 s;
  Guardião da Floresta 65/35%, invocação só na fase B, ≤2 simultâneos e ≤4
  no total; Slots 6 s/0, 8 s/0, 10 s/15 de aura, Ultimate 100; ordem de
  ensino investida 2, lançador 3, esmagamento 4, Slot 1 na 5, Slot 2 na 6,
  Slot 3 na 7, Ultimate na 8. CSV é a fonte editável que gera os dados do
  motor.

## 2026-12-24

- **Fluxo oficial:** Alexsandro dita → Muses/agentes produzem conceitos,
  linguagem, pacote e prompts detalhados → Google Antigravity constrói as
  partes efetivas → Muses validam o retorno.
- **Motor: Umbra25D.** "Blood Song vai rodar no Umbra25D, reconcilia o pacote
  para ele" (Alexsandro). Godot 4/GDScript/`.tscn`/`.tres` supersedidos;
  pacote reconciliado em `docs/umbra25d/` e docs 01–05. Meta PC + mobile
  mantida, com spike Android no Marco 0 para a lacuna mobile (motor v1.1.0
  só Linux/Windows).
- **Fichas completas do Alexsandro** (`fichas-personagens.md`): heróis Alaric
  von Kreiger, Roderick Arthurion, Morgana Salem, Calenor Silvanthir e Borin
  Stonefist; 9 lacaios por estágio (**45 no total**, supersede 35); chefões
  x10/x20/x30 com humano na 30 dos estágios 1–4; Anjo Caído 130, Besta
  Primordial 140, **Drácula 150** e **Lúcifer 151**, ambos com duas formas;
  10 cenários (2 por estágio); imagens 4 personagens/cenários por imagem.
- **Mapeamento confirmado pelo Alexsandro:** Alaric é o filho de Drácula e
  Mary; Roderick é o amigo de infância que conta a verdade. Nomes provisórios
  Libras/Príncipe/Elfa/Anão Guerreiro supersedidos.
- **Mapa único de lacaios da fatia vertical** (fechado entre os Muses, sem
  mudar a ordem de ensino): 1 Galho-Vivo, 2 Sapo-Gigante Venenoso,
  3 Névoa-Espectral, 4 Raiz-Subterrânea, 5 Inseto-Carne,
  6 Espírito da Árvore Morta, 7 Cascudo Apodrecido; Musgo-Corpo e Cobra da
  Floresta nas fases 11–30; Guardião invoca Galho-Vivo (65/35%, ≤2/≤4).
- **Este repositório** como fonte única condensada do projeto, comunicando-se
  com o repositório do motor `Blvckbirdie/umbra25d` (pedido do Alexsandro
  para economizar tokens de conversa).
