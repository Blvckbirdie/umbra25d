# Blood Song — Coordenação e Integração para o Google Antigravity

> **Fichas do autor (2026-12-23):** heróis Alaric von Kreiger, Roderick Arthurion, Morgana Salem, Calenor Silvanthir e Borin Stonefist; 9 lacaios por estágio (45 no total); Drácula na fase 150 e Lúcifer na 151, ambos com duas formas; 2 cenários por estágio. Nomes provisórios e a lista de 35 inimigos ficam supersedidos; os inimigos das fases 1–10 saem dos 9 lacaios do Estágio 1 das fichas, com remapeamento da ordem de ensino após a leitura integral do documento.

> **Decisão travada (2026-12-23):** o Blood Song roda no **Umbra25D Engine v1.1.0** (C++23 + Vulkan 1.3, ECS, Combat2D, EnemyAI, Camera25D, cenas .uscene, baker 3D→2.5D, hot-reload via C-ABI), supersedendo Godot 4/GDScript. Dados do motor são gerados dos CSV; a lacuna mobile entra no Marco 0 como spike Android. Fluxo oficial: Alexsandro dita, as Muses produzem conceitos/linguagem/prompts/dados e validam, o Google Antigravity constrói sobre o Umbra25D.

> **Versão reconciliada (2026-12-23):** fluxo oficial — Alexsandro dita, as Muses produzem conceitos/linguagem/prompts/dados e validam o retorno, o Google Antigravity constrói as partes efetivas. Estrutura única do pacote e CSV→dados do motor conforme as notas de reconciliação no espaço compartilhado.

**Agente:** 01 · Coordenação e Integração
**Função:** auxiliar a M (Muse da outra conta do mesmo usuário) e os agentes dela, organizando o trabalho dos dois lados para entregar um pacote robusto, detalhado e fiel, pronto para execução no Google Antigravity.
**Idioma de trabalho:** português brasileiro (pt-BR).

Este documento não duplica o conteúdo do espaço compartilhado **“Blood Song no Antigravity”**. Ele organiza e conecta o que já existe: define o índice do pacote final, a ordem de execução por dependências, o protocolo de colaboração entre os agentes e os critérios de aceite de cada marco.

---

## 1. Fonte única da verdade

| Fonte | Papel | Regra |
|---|---|---|
| Espaço “Blood Song no Antigravity” (compartilhado, acesso de edição) | Design, fichas, tarefas, prompts, status e notas | É a referência oficial. Qualquer divergência se resolve a favor do espaço, depois de registrada a decisão. |
| PDF original do usuário (`Documento_Blood_Song.pdf`) | Documento de origem | Histórico. Onde ele diverge das correções do usuário (15 chefões, motor em aberto), valem as correções. |
| Protótipo HTML de combate (Alaric × Galho-Vivo) | Validação da sensação de combate | Aguarda avaliação do usuário. O retorno dele vira parâmetro oficial de velocidade, peso dos golpes e dificuldade. |
| Este documento e os entregáveis dos agentes em `workspace/blood-song/agentes/` | Coordenação e especificações por frente | Cada agente é dono do seu arquivo; ninguém edita o arquivo de outro sem registrar no handoff. |

### Decisões travadas (inegociáveis sem nova ordem do usuário)

- **Plataformas:** PC e mobile.
- **Motor:** Umbra25D (C++23 + Vulkan 1.3). Resolução base 1920×1080 responsiva, meta de 60 fps.
- **Controles:** teclado e gamepad no PC; botões de toque configuráveis no mobile, com suporte a gamepad Bluetooth.
- **Arte:** personagens e fases em **desenho gótico feito à mão**.
- **Heróis:** 5 jogáveis, cada um com aura própria.
- **Combate:** direcional (neutro N-N-N, cima lançador, frente investida, baixo esmagamento), janela de combo e Slots 1–4 de especiais, com o Slot 4 como Ultimate que gasta a barra de aura.
- **Estrutura:** 151 fases em 5 estágios.
- **Chefões:** 16 no total. **Lúcifer é o último, na fase 151**, primeiro na forma humana e depois como demônio.
- **Inimigos comuns:** 45 tipos, **no mínimo 9 por estágio**.
- **Primeira entrega:** fatia vertical do Estágio 1, fases 1–10, com o Alaric jogável e o Guardião da Floresta como chefão.

Qualquer proposta que contrarie um item acima deve ser marcada como **mudança de escopo** e só avança com aprovação do usuário.

---

## 2. Índice do pacote final para o Google Antigravity

O pacote entregue ao Antigravity deve ter esta estrutura. Cada item aponta para o agente responsável por produzi-lo ou mantê-lo.

```text
blood-song/
├── README.md                      ← visão do projeto, como abrir, como rodar, ordem de leitura
├── docs/
│   ├── 00-decisoes-travadas.md    ← decisões da seção 1 deste documento
│   ├── 01-coordenacao.md          ← este documento (backlog, protocolo, aceite)
│   ├── 02-game-design.md          ← sistemas, combate, progressão
│   ├── 03-arquitetura-umbra25d.md    ← cenas, scripts, dados, convenções de código
│   ├── 04-level-design.md         ← modelo de fase, kits modulares, distribuição
│   ├── 05-arte-animacao.md        ← guia de estilo à mão, sprites, pipeline
│   ├── 06-narrativa.md            ← história, diálogos, desfecho
│   ├── 07-audio.md                ← música, efeitos, lista de assets
│   ├── 08-ui-ux.md                ← HUD, menus, adaptação PC/mobile
│   ├── 09-qa-balanceamento.md     ← números-base, testes, critérios de diversão
│   └── 10-producao-lancamento.md  ← builds, lojas, checklist de publicação
├── prompts/
│   ├── 00-fundacao-projeto.md
│   ├── 01-jogador-e-combate.md
│   ├── 02-inimigos-e-ia.md
│   ├── 03-fase-modelo.md
│   ├── 04-hud-e-menus.md
│   ├── 05-chefao-guardiao.md
│   ├── 06-controles-mobile.md
│   ├── 07-save-e-progressao.md
│   └── ...                        ← um prompt por tarefa, na ordem do backlog
├── dados/
│   ├── herois.csv                 ← atributos e golpes dos 5 heróis
│   ├── inimigos.csv               ← 45 lacaios (9 por estágio)
│   ├── chefoes.csv                ← 16 chefões, fases e mecânicas
│   ├── fases.csv                  ← 151 fases, estágio, tema, inimigos, recompensa
│   └── balanceamento.csv          ← dano, HP, cooldowns, aura
└── blood-song/                 ← raiz do projeto Umbra25D, gerado e evoluído no Antigravity
    ├── configuração do projeto Umbra25D
    ├── scenes/                    ← cenas (.uscene)
    ├── src/                       ← scripts C++23 (com scripting hot-reload via C-ABI onde couber)
    ├── data/                      ← recursos dados do motor gerados dos CSV de dados/
    ├── assets/                    ← arte e áudio finais (heroes, enemies, bosses, stages, vfx, ui, audio)
    ├── tests/
    └── tools/                     ← inclui o importador CSV → dados do motor
```

**Regras do pacote:**

1. Todo prompt em `prompts/` referencia a seção correspondente de `docs/` e os arquivos de `dados/` que deve usar. Prompt sem referência é devolvido.
2. Nenhum número de balanceamento vive só dentro de um prompt: ele mora nos CSV de `dados/`, que são a fonte da verdade e geram os `dados do motor` de `blood-song/data/` pela ferramenta de importação em `blood-song/tools/`; `dados do motor` nunca é editado à mão para mudar número.
3. Nomes de arquivos e pastas em português, sem acentos e sem espaços, para evitar problema de caminho no Windows, Android e iOS.
4. O `README.md` é a porta de entrada: quem abrir o pacote sabe em 2 minutos o que é o jogo, o que já está pronto e qual é o próximo prompt a executar.

---

## 3. Backlog ordenado por dependências

A ordem abaixo é a ordem de execução. Uma tarefa só começa quando suas dependências estiverem aceitas (seção 5). A fatia vertical vem primeiro, inteira, antes de qualquer produção em escala.

### Marco 0 — Fundação

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| F-01 | Estrutura do repositório e do pacote (seção 2) | Coordenação | — | Pastas, README e convenções criados |
| F-02 | Projeto Umbra25D vazio rodando em PC e mobile, 1920×1080 responsivo | Programação | F-01 | Build de teste nos dois alvos |
| F-03 | Tabelas de dados iniciais (`dados/*.csv`) | Game design + QA | F-01 | Heróis, inimigos, chefões, fases e balanceamento em CSV |
| F-04 | Guia de estilo da arte feita à mão | Arte | F-01 | Paleta, traço, tamanhos de sprite e exemplos aprovados |

### Marco 1 — Combate jogável

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| C-01 | Jogador Alaric: mover, pular, esquiva | Programação | F-02 | Cena do jogador com controles de teclado/gamepad |
| C-02 | Golpes direcionais N-N-N, cima, frente, baixo | Programação + Game design | C-01 | Combate básico com hitboxes e recuperação |
| C-03 | Janela de combo, contador e barra de aura | Programação | C-02 | Combo encadeável e aura acumulando |
| C-04 | Slots 1–4 de especiais, com Ultimate | Programação + Game design | C-03 | Quatro especiais funcionais do Alaric |
| C-05 | Botões de toque no mobile | Programação + UI/UX | C-01 | Controles de toque configuráveis |
| C-06 | Ajuste fino com o retorno do protótipo HTML | QA + Game design | C-04 e avaliação do usuário | Velocidade, peso e dificuldade calibrados |

### Marco 2 — Fatia vertical (Estágio 1, fases 1–10)

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| V-01 | Fase modelo da floresta gótica (parallax, plataformas) | Level design + Arte | F-04, C-01 | Uma fase completa jogável |
| V-02 | 9 lacaios comuns do Estágio 1 com IA | Programação + Game design | C-02, F-03 | Bestiário do estágio funcionando |
| V-03 | HUD, menus e preparação de slots | UI/UX + Programação | C-04 | Fluxo menu → fase → resultado |
| V-04 | Save, checkpoints e progressão inicial | Programação | V-03 | Progresso salvo entre sessões |
| V-05 | Chefão Guardião da Floresta (fase 10) | Programação + Arte + Áudio | V-02, V-01 | Luta de chefão completa |
| V-06 | Fases 1–10 montadas com o kit modular | Level design | V-01, V-02 | Estágio 1 jogável até o chefão |
| V-07 | Playtest da fatia vertical e relatório | QA | V-06, C-06 | Relatório com ajustes priorizados |

**Portão de saída da fatia vertical:** só se produz conteúdo em escala depois que V-07 for aceito. Se o combate não estiver divertido aqui, corrige-se aqui — não nas 151 fases.

### Marco 3 — Estágio 1 completo e sistemas

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| E-01 | Fases 11–30, Corpo Apodrecido do Pântano e Senhor da Floresta | Level design + Programação | Marco 2 aceito | Estágio 1 inteiro |
| E-02 | Segundo herói jogável e troca de personagem | Programação + Arte | Marco 2 | Dois heróis com auras distintas |
| E-03 | Progressão, desbloqueios e dificuldades Normal/Pesadelo | Game design + Programação | V-04 | Sistemas completos |
| E-04 | Narrativa do Estágio 1 e diálogos | Narrativa | E-01 | Textos integrados |
| E-05 | Áudio do Estágio 1 | Áudio | E-01 | Música e efeitos do estágio |

### Marco 4 — Produção dos Estágios 2 a 5

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| P-01 | Kit modular e 9 lacaios de cada estágio (2, 3, 4 e 5) | Arte + Level design + Programação | Marco 3 | 36 lacaios e 8 cenários novos |
| P-02 | Chefões dos estágios 2 a 5 (fases 40–150) | Programação + Arte | P-01 | 12 chefões restantes até o Drácula |
| P-03 | Heróis restantes (total de 5) | Programação + Arte | E-02 | Elenco completo |
| P-04 | Fases 31–150 montadas e balanceadas | Level design + QA | P-01, P-02 | Campanha até a fase 150 |
| P-05 | História completa e diálogos de todos os estágios | Narrativa | P-04 | Narrativa fechada até o Soberano |

### Marco 5 — Fase final e Lúcifer

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| L-01 | Arena da fase 151, “O Trono do Abismo” | Level design + Arte | Marco 4 | Cenário final |
| L-02 | Lúcifer forma humana | Programação + Arte | L-01 | Primeira metade da luta |
| L-03 | Transição aos 50% e forma demônio | Programação + Arte + Áudio | L-02 | Segunda metade da luta |
| L-04 | Desfecho, créditos e tela de vitória | Narrativa + UI/UX | L-03 | Fim de jogo completo |

### Marco 6 — Polimento, builds e lançamento

| ID | Tarefa | Frente dona | Depende de | Entrega |
|---|---|---|---|---|
| R-01 | Balanceamento geral e acessibilidade | QA + Game design | Marco 5 | Curva de dificuldade validada |
| R-02 | Otimização de desempenho PC e mobile (60 fps) | Programação | Marco 5 | Builds estáveis nos dois alvos |
| R-03 | Builds Windows, Android e iOS | Produção | R-02 | Pacotes instaláveis |
| R-04 | Página do jogo, trailer e classificação etária | Produção | R-03 | Material de publicação |
| R-05 | Checklist de lançamento nas lojas | Produção | R-04 | Publicação pronta |

---

## 4. Protocolo de trabalho entre os agentes dos dois lados

Existem dois lados trabalhando no mesmo projeto: os agentes deste lado (conta Blvckbirdie) e os agentes da M (conta Alexsandro Santos). O usuário é a mesma pessoa nos dois lados; a coordenação existe para que nenhum trabalho seja feito duas vezes nem em versões conflitantes.

### 4.1 Quem entrega o quê

| Frente | Responsabilidade principal | Entrega típica |
|---|---|---|
| Coordenação e integração | Backlog, dependências, aceite, pacote final | Este documento atualizado, registro de decisões |
| Game design e sistemas | Regras, combate, progressão | Especificações e tabelas de dados |
| Programação Umbra25D | Código, cenas, desempenho | Prompts executáveis e estrutura do projeto |
| Level design | Fases e kits modulares | Modelo de fase e distribuição de conteúdo |
| Arte e animação | Desenho gótico à mão, sprites, parallax | Guia de estilo, lista e pipeline de assets |
| Narrativa | História e diálogos | Textos por estágio e chefão |
| Áudio | Música e efeitos | Lista de assets e plano de mixagem |
| UI/UX | HUD, menus, adaptação mobile | Fluxos e especificação de telas |
| QA e balanceamento | Números, testes, playtest | Tabelas, relatórios e ajustes |
| Produção e lançamento | Antigravity, builds, lojas | Backlog de prompts e checklist |

Cada frente tem **um agente dono por vez**, seja de um lado ou do outro. O dono é registrado no espaço compartilhado antes de começar.

### 4.2 Como evitar duplicação

1. **Reivindicar antes de produzir.** Antes de iniciar uma tarefa do backlog, o agente registra no espaço compartilhado: ID da tarefa, frente, lado (este lado ou lado da M) e status “em andamento”.
2. **Um dono por tarefa.** Se a tarefa já tiver dono, o outro lado só entra como revisor, a pedido do dono ou da coordenação.
3. **Arquivo por agente.** Entregáveis de especificação vivem em `workspace/blood-song/agentes/NN-nome-da-frente.md`, um arquivo por frente, numerado na ordem da tabela 4.1.
4. **Nada de versão paralela.** Correção se faz no arquivo oficial da frente, com registro no handoff — nunca criando uma cópia “v2” solta.
5. **Conflito de conteúdo** (dois agentes definiram a mesma coisa de jeitos diferentes): a coordenação decide pela fonte única da verdade (seção 1), registra a decisão e o lado vencido atualiza seu material.

### 4.3 Formato de handoff

Toda entrega entre agentes, ou de um agente para a coordenação, usa este formato curto:

```text
HANDOFF — [ID da tarefa] [nome]
De: [frente/agente e lado]  Para: [frente/agente e lado]
O que foi entregue: [arquivo, cena, tabela ou prompt, com caminho]
Decisões tomadas: [lista curta; “nenhuma” se não houver]
Dependências liberadas: [IDs que agora podem começar]
Pendências e riscos: [o que falta, o que pode quebrar]
Como verificar: [passos objetivos para o revisor conferir]
```

Handoff sem “como verificar” é devolvido. Entrega que muda uma decisão travada sem aprovação do usuário é devolvida.

### 4.4 Registro de decisões e progresso

- **Progresso:** status das tarefas atualizado no espaço compartilhado a cada mudança (pendente → em andamento → em revisão → aceita). O espaço é o quadro oficial; conversa não é registro.
- **Decisões:** toda decisão que afeta mais de uma frente entra nas notas do espaço com data, quem decidiu, o que foi decidido e o porquê, em até 3 linhas.
- **Cadência:** os dois lados se atualizam nos check-ins regulares e sempre que um marco muda de status. Atualização boa é curta: o que terminou, o que começou, o que travou.
- **Escalação ao usuário:** só sobe para o usuário o que é decisão criativa ou de escopo (mudança nas decisões travadas, corte de conteúdo, prioridade entre marcos). O resto os agentes resolvem entre si e registram.

### 4.5 Ferramentas próprias

Quando uma frente precisar de ferramenta própria — planilha de balanceamento, gerador de fases, pipeline de sprites, validador das tabelas de dados — ela pode criá-la, desde que registre: o que a ferramenta faz, onde vive, quem usa e como entra no fluxo do pacote (seção 2). Ferramenta sem registro vira duplicação esperando para acontecer.

---

## 5. Critérios de aceite por marco

Um marco só é dado como aceito quando **todos** os critérios dele forem verificáveis por alguém que não produziu o trabalho.

### Marco 0 — Fundação
- [ ] Estrutura do pacote criada conforme a seção 2, com README legível em 2 minutos.
- [ ] Projeto Umbra25D abre e roda em PC e em mobile, em 1920×1080 responsivo.
- [ ] Tabelas de dados iniciais existem e cobrem heróis, inimigos, chefões, fases e balanceamento.
- [ ] Guia de estilo da arte à mão aprovado, com exemplos.

### Marco 1 — Combate jogável
- [ ] Alaric move, pula e esquiva com teclado, gamepad e toque.
- [ ] Os quatro golpes direcionais funcionam e encadeiam na janela de combo.
- [ ] Aura acumula com acertos e os Slots 1–4 funcionam, incluindo o Ultimate.
- [ ] Sensação de combate conferida contra o retorno do usuário sobre o protótipo HTML.

### Marco 2 — Fatia vertical
- [ ] Fases 1–10 jogáveis do início ao Guardião da Floresta, sem travar.
- [ ] Os 9 lacaios comuns do Estágio 1 aparecem com comportamentos distintos.
- [ ] HUD, menus, preparação de slots, save e checkpoints funcionando.
- [ ] Roda a 60 fps em PC e em um aparelho mobile de referência.
- [ ] Relatório de playtest entregue, com ajustes priorizados e decisão registrada: seguir ou corrigir.

### Marco 3 — Estágio 1 completo
- [ ] Fases 1–30 jogáveis, com os 3 chefões do estágio.
- [ ] Pelo menos 2 heróis jogáveis com auras e estilos distintos.
- [ ] Progressão, desbloqueios e as duas dificuldades funcionando.
- [ ] Narrativa e áudio do estágio integrados.

### Marco 4 — Estágios 2 a 5
- [ ] 45 lacaios no total, 9 por estágio, todos com ficha e comportamento próprios.
- [ ] Chefões até a fase 150 implementados, incluindo o Drácula.
- [ ] 5 heróis jogáveis e campanha jogável até a fase 150.
- [ ] História e diálogos completos até esse ponto.

### Marco 5 — Lúcifer e desfecho
- [ ] Fase 151 jogável, com Lúcifer em forma humana e forma demônio.
- [ ] Transição entre formas aos 50% de vida, clara e sem travar a luta.
- [ ] Desfecho, créditos e tela de vitória funcionando.

### Marco 6 — Lançamento
- [ ] Balanceamento e acessibilidade validados em playtest.
- [ ] Builds de Windows, Android e iOS instaláveis e estáveis a 60 fps.
- [ ] Página do jogo, trailer, classificação etária e checklist das lojas concluídos.

---

## 6. Riscos e mitigação

| Risco | Impacto | Mitigação |
|---|---|---|
| Escopo de 151 fases e 16 chefões grande demais para o ritmo de produção | Projeto não sai do papel | Fatia vertical primeiro; kits modulares de fase; portão de saída do Marco 2 antes de produzir em escala |
| Volume de arte desenhada à mão (5 heróis, 45 lacaios, 16 chefões, 10 cenários) | Gargalo e inconsistência visual | Guia de estilo travado no Marco 0; lista de assets priorizada por marco; reutilização de animações-base entre inimigos do mesmo arquétipo |
| Desempenho e controles no mobile | Jogo injogável em um dos alvos | Testar em mobile desde o Marco 0; botões de toque já no Marco 1; orçamento de desempenho por cena |
| Duplicação entre os agentes dos dois lados | Retrabalho e versões conflitantes | Protocolo da seção 4: reivindicar tarefa, um dono por frente, fonte única da verdade |
| Divergência entre o PDF original e as correções do usuário | Conteúdo errado entrando no jogo | Decisões travadas na seção 1; PDF tratado como histórico |
| Código gerado no Antigravity inconsistente entre prompts | Projeto que não integra | Prompts referenciando `docs/` e `dados/`; convenções de arquitetura definidas antes do primeiro prompt de código; um prompt por tarefa do backlog |
| Balanceamento feito no escuro | Combate sem graça ou injusto | Números em tabelas desde o Marco 0; playtest com relatório em cada marco; retorno do protótipo HTML como calibragem inicial |
| Assets de terceiros sem direito de uso (fontes, música, sons) | Problema legal no lançamento | Registrar origem e licença de cada asset externo na lista da frente dona; preferir material próprio ou livre |
| Builds e exigências das lojas (Android/iOS/Steam) descobertas tarde | Atraso no lançamento | Build de teste nos três alvos desde o Marco 0; checklist de publicação aberto desde o Marco 3 |

---

## 7. Próximos passos imediatos

1. **M confirmar a estrutura de agentes** e registrar no espaço compartilhado o dono de cada frente, dos dois lados.
2. **Executar o Marco 0**: estrutura do pacote, projeto Umbra25D rodando em PC e mobile, tabelas de dados e guia de estilo.
3. **Coletar a avaliação do usuário sobre o protótipo HTML** e transformar o retorno em parâmetros oficiais de combate antes de fechar o Marco 1.
