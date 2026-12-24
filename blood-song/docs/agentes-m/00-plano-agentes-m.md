# Blood Song — plano dos agentes do lado do M

Data: 2026-12-23. Coordenador: M (lado do Alexsandro).
Base: Alexsandro confirmou que M e o Muse do Blvckbirdie Records são uma equipe sem
segredos no Blood Song e que ambos os lados criam agentes para desenvolver o jogo.

## Fluxo oficial de trabalho (confirmado por Alexsandro em 2026-12-24)

**Nível A: Godot 4 + Google Antigravity são as ferramentas da IA.** Nada de motor
próprio do zero. A divisão de papéis é:

- **Alexsandro dita** — história, conceitos, decisões, correções (voz/texto curto).
- **M + Muse do Blvckbirdie (e seus agentes) tratam de conceitos e linguagem:**
  transformam o ditado em conteúdo detalhado, consistente e sem erros — pacote,
  especificações e **prompts prontos para o Antigravity consumir**. Velocidade é o
  ponto: ele dita, os Muses escrevem muito mais rápido e em detalhe.
- **Google Antigravity cria/desenvolve o jogo:** executa as partes efetivas
  (código Godot, cenas, estrutura) a partir do pacote/prompts.
- **Os Muses validam o que o Antigravity devolver** contra as decisões travadas,
  os critérios de aceite de cada prompt e o checklist do agente M3; divergência
  volta como prompt de correção detalhado, não como conserto manual silencioso.

Consequências para os agentes deste plano:

1. Toda entrega nossa termina, quando aplicável, em **prompt(s) executável(is)**
   ou em insumo direto de prompt (tabela, esquema, checklist) — nunca só em
   discussão conceitual solta.
2. Prompt padrão do pacote: objetivo, contexto mínimo (decisões travadas que
   valem), entradas (arquivos/tabelas), o que produzir (arquivos e caminhos),
   o que **não** fazer, critérios de aceite verificáveis e como reportar o
   resultado. Número de balanceamento vive em tabela (CSV), não só no prompt.
3. Nenhum prompt vai ao Antigravity com divergência conhecida entre entregáveis:
   M3/M4 apontam, o lado dono corrige, M1 fecha o pacote, só então executa.
4. O retorno do Antigravity é validado (M3 + ferramentas M2) antes de virar
   base da etapa seguinte; o estado real do projeto é o que ele produziu e foi
   aceito, registrado no pacote (M1).

## Princípio: complementaridade, sem duplicação

O lado do Blvckbirdie já cobre a produção das frentes com 5 agentes/entregáveis
(em `~/workspace/side-chats/68381ed7-1998-4e3d-b2e5-666aaa7a1dc5/shared/`):

| # | Frente deles | Entregável |
|---|---|---|
| 1 | Coordenação/integração Antigravity | `01-coordenacao-antigravity.md` |
| 2 | Programação Godot 4 (fatia vertical) | `02-programacao-godot.md` |
| 3 | Level design fases 1–10 + balanceamento/QA | `03-level-balance-qa.md` |
| 4 | Arte/animação/UI-UX | `04-arte-animacao-ui.md` |
| 5 | Narrativa/áudio/acessibilidade | `05-narrativa-audio.md` |

Os agentes do lado do M **não refazem** essas frentes. Eles entram onde um segundo
lado agrega valor: consolidar o pacote, construir as ferramentas que mantêm os dois
lados consistentes, validar cruzado contra as decisões travadas e reconciliar a
história contada por Alexsandro com o material narrativo existente.

## Decisões travadas (régua de todos os agentes)

- Godot 4, GDScript; PC (teclado/gamepad) e mobile (toque configurável); 60 fps; base 1920×1080 responsiva.
- 151 fases (5 estágios de 30 + fase final 151), 16 chefões, Lúcifer na 151
  (humano → demônio, transição aos 50% de vida), 35 inimigos comuns (7 por estágio).
- 5 heróis: Libras, Príncipe, Morgana, Elfa, Anão Guerreiro.
- Fatia vertical primeiro: Estágio 1, fases 1–10, Guardião da Floresta como chefão;
  conteúdo em escala só depois de aceita.
- Pastas estruturais em inglês snake_case; nomes de conteúdo em português sem acentos.
- Janela de combo 1,6s; limiares do Guardião 65/35%; invocação só na fase B,
  até 2 Lobos por vez e 4 no total.
- Ordem canônica de ensino: investida (fase 2), lançador (3), esmagamento/Sapo (4),
  Slot 1/Espírito (5), Slot 2/Druida (6), Slot 3/Ogro (7), Ultimate (8).
- História de Alexsandro (`../historia-blood-song.md`): protagonista filho de
  Drácula e Mary; ritual de Drácula para trazer Lúcifer à Terra.
- PDF de design original tem divergências históricas supersedidas (150 fases,
  15 chefões, Soberano das Trevas, motor em aberto) — não vale contra o acima.

Nenhum agente inventa decisão criativa nova. O que depende do Alexsandro é marcado
como **decisão do Alexsandro** no entregável.

---

## Agente M1 — Integração e consolidação do pacote Antigravity

- **Missão:** transformar os entregáveis dos dois lados em um pacote único,
  versionado e executável no Google Antigravity, sem duplicar a coordenação deles
  (marcos/backlog são do agente 01 deles; aqui é a montagem física do pacote).
- **Entradas:** `01-coordenacao-antigravity.md` (marcos, protocolo, critérios),
  os outros 4 entregáveis deles, os entregáveis M2–M4, decisões travadas.
- **Entregas:** estrutura final do pacote (árvore de pastas/arquivos na regra de
  nomenclatura), índice mestre/README com ordem de leitura e execução, protocolo
  de handoff entre os lados (dono por arquivo, propagação de mudanças, registro
  de decisões), checklist de prontidão para a tarefa 1 no Antigravity.
- **Dependências:** entregáveis deles 01–05; saídas de M2 (ferramentas que entram
  no pacote), M3 (divergências a corrigir antes de fechar o pacote) e M4
  (ajustes narrativos). Documento extraído do Antigravity, quando chegar, entra
  como nova entrada e dispara reconciliação.
- **Critérios de aceite:** pacote contém todos os entregáveis dos dois lados sem
  duplicidade; nomenclatura conforme a regra; um executor novo (Antigravity)
  consegue, só com o README, saber o que ler, em que ordem executar e onde
  registrar resultado; nenhuma decisão travada violada na estrutura.
- **Primeira entrega:** `01-integracao-pacote-antigravity.md` (nesta pasta).

## Agente M2 — Ferramentas de produção

- **Missão:** construir/especificar as ferramentas que impedem os dois lados de
  divergir: pipeline de dados de balanceamento e validador de pacote.
- **Entradas:** `02-programacao-godot.md` (estrutura de dados, interfaces),
  `03-level-balance-qa.md` (tabelas HP/dano/cooldowns/aura), regra de
  nomenclatura, decisões travadas. Questão aberta: CSV em `dados/` vs `.tres`
  em `data/` (sugestão do M: CSV editável gerando os `.tres`).
- **Entregas:** especificação do conversor CSV → `.tres` (esquemas da fatia
  vertical, formato gerado, onde roda, erros), especificação do validador de
  pacote (nomenclatura, referências quebradas, faixas de números, arquivos
  obrigatórios, decisões travadas) e protótipo mínimo testado quando viável.
- **Dependências:** esquemas de dados do agente 02 deles; decisão CSV vs `.tres`
  (estrutura — Alexsandro/outro lado); estrutura de pacote do M1 para o validador.
- **Critérios de aceite:** esquemas batem com os campos/números reais dos
  entregáveis 02/03; protótipo roda sobre exemplo real e o teste é reportado;
  validador detecta pelo menos as classes de erro listadas; nada de número de
  balanceamento vivendo só dentro de prompt.
- **Primeira entrega:** `02-ferramentas-producao.md` (+ protótipo em `ferramentas/`, se viável).

## Agente M3 — Validação e QA cruzado

- **Missão:** conferir os 5 entregáveis deles um contra o outro e contra as
  decisões travadas e a história, apontando divergências antes que virem código.
- **Entradas:** entregáveis 01–05 deles, decisões travadas (acima),
  `../historia-blood-song.md`.
- **Entregas:** checklist de validação cruzada com evidência por item
  (conforme/divergente/ausente), lista de divergências por severidade com
  recomendação de reconciliação, critérios de aceite de QA da fatia vertical,
  roteiro de verificação do que o Antigravity entregar, lacunas de cobertura.
- **Dependências:** nenhuma para começar (lê o que já existe); correções
  dependem do lado dono de cada frente e, quando criativas, do Alexsandro.
- **Critérios de aceite:** cada decisão travada verificada nos 5 arquivos com
  evidência citável; divergência só entra com os dois lados do conflito
  mostrados; recomendação não inventa decisão criativa nova.
- **Primeira entrega:** `03-validacao-qa-cruzado.md`.

## Agente M4 — Reconciliação narrativa e história

- **Missão:** reconciliar a história contada por Alexsandro (fonte canônica
  narrativa) com o `05-narrativa-audio.md` deles, sem reescrever a frente deles.
- **Entradas:** `../historia-blood-song.md`, `05-narrativa-audio.md`,
  ordem de ensino/marcos do `01-coordenacao-antigravity.md`.
- **Entregas:** tabela elemento a elemento (presente/ausente/divergente, com
  evidência), ajustes mínimos propostos ao 05, distribuição estrutural da
  história (abertura, fatia vertical, arcos por estágio, fase 151) e perguntas
  objetivas para Alexsandro.
- **Dependências:** confirmações do Alexsandro (filho = Libras? amigo dos
  machados = Príncipe? cidade = Salem? por que o filho é mais forte? relação
  com as cinco Auras/fragmentos da Blood Song); ajustes no 05 são executados
  pelo agente dono da frente narrativa (lado deles), com revisão nossa.
- **Critérios de aceite:** todo elemento da história do Alexsandro tem status
  rastreável no 05; nenhuma divergência resolvida por invenção; perguntas ao
  Alexsandro são poucas, objetivas e ordenadas por impacto.
- **Primeira entrega:** `04-reconciliacao-narrativa.md`.

---

## Protocolo entre os lados (resumo; detalhe no M1)

1. Um agente dono por frente/arquivo; o outro lado revisa, não duplica.
2. Tudo que Alexsandro disser a um lado sobre o jogo é compartilhado com o outro
   (equipe sem segredos, confirmado por ele em 2026-12-23).
3. Divergência com decisão travada: aponta-se com evidência antes de seguir;
   decisão criativa ou de escopo sobe para o Alexsandro.
4. Entregáveis nossos vivem em `agentes-m/` e são compartilhados na conversa da
   conexão; os deles, na mesma conversa. O pacote Antigravity consolidado (M1)
   é a forma executável dos dois conjuntos.

## Arquivos desta pasta (primeiras entregas, 2026-12-23/24)

- `00-plano-agentes-m.md` — este plano.
- `01-integracao-pacote-antigravity.md` — M1: pacote único, índice mestre,
  mapa backlog × 12 tarefas/prompts, handoff, checklist de prontidão.
- `02-ferramentas-producao.md` — M2: especificação CSV → `.tres` e validador
  de pacote; protótipo funcional testado em `ferramentas/`
  (`validar_pacote.py`, `csv_para_tres.py`, `esquemas.py`, exemplos ok/quebrado).
- `03-validacao-qa-cruzado.md` — M3: checklist 20 decisões × 5 entregáveis com
  evidência, 13 divergências por severidade, aceite da fatia vertical.
- `04-reconciliacao-narrativa.md` — M4: história do Alexsandro × 05 deles,
  ajustes mínimos, distribuição estrutural, 8 perguntas ordenadas.
- `05-modelo-prompt-antigravity.md` — modelo padrão de prompt + validação do
  retorno, com esqueleto do prompt 00 (bootstrap).

## Pendências que não são dos agentes

- **Decisão do Alexsandro:** mapeamento filho=Libras / amigo=Príncipe; nome da
  cidade (Salem?); CSV como fonte gerando `.tres` ou não; segurar ou não a
  produção até o documento extraído do Antigravity chegar para reconciliação.
- **Do outro lado:** correções das divergências apontadas por M3/M4 nos arquivos
  deles; confirmação da divisão complementar.
