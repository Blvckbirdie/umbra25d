## Prompt 12 — Polimento, desempenho, builds Linux/Windows e fechamento da fatia


- **ID:** `12-polimento_builds` · **Marco:** 2 Fatia vertical (V-07, parte de builds) · **Dono:** programação + QA
- **Estado:** pronto · **Depende de:** 11 aceito · **Substitui:** Tarefa 12 Godot (sem Android/iOS)

### 1. Objetivo
A fatia vertical pronta para playtest: desempenho medido nas cenas mais
pesadas, builds reproduzíveis de Linux e Windows, telemetria local mínima
e relatório honesto do que está pronto, do que é placeholder e do que
ficou de fora (incl. mobile).

### 2. Contexto mínimo
- Presets reais: `debug`, `debug-asan`, `profile`, `release`; CI 5/5
  (GCC, Clang+libc++, ASan/UBSan com editor desligado, cppcheck, MSVC);
  `umbra_bench` com P50/P95/P99 e trace; profiler com exportação Chrome
  Trace (dossiê). Meta histórica de 60 fps e base 1920×1080 são **alvos a
  medir** na resolução/refresh reais do motor — relatório traz número
  medido por cena/máquina, não promessa.
- Cenas mais pesadas da fatia: fase 9 (exame) e arena do Guardião (fase
  10). Orçamento de partículas do design (referência do entregável 04:
  ambiente e por golpe) só vale se o `SparkParticles` real o suportar —
  medir e reportar, não forçar número de outro motor.
- Telemetria local de playtest (sem dados pessoais, sem conta): eventos
  mínimos do entregável 03 §6.6 (`level_started/completed`, `player_died`,
  `checkpoint_reached`, `attack_used`, `combo_ended`, `damage_taken`,
  `enemy_defeated`, `slot_used`, `ultimate_used`, `potion_used`,
  `boss_phase_changed`, `boss_defeated`) em arquivo local ou painel de
  debug de build de teste.

### 3. Entradas
- Fatia completa (01–11), inventário (00: presets, CI, profiler/bench),
  critérios de aceite da fatia (entregável 03 §7 e QA cruzado agentes-m/03
  §3, adaptados: sem item mobile/toque, que é gap aberto).
- Máquinas de teste disponíveis (declarar CPU/GPU/SO de cada medição).

### 4. O que produzir
1. Passada de desempenho: perfil das fases 9 e 10 (e de uma fase comum),
   gargalos encontrados e correções aplicadas na camada de jogo (pooling
   de projéteis/efeitos se o motor expuser o mecanismo; zero alocação no
   caminho quente onde o motor já garante), sem mudar regra/número.
2. Builds de teste reproduzíveis: Linux x86_64 e Windows x64 a partir dos
   presets, com README da camada de jogo atualizado (dependências,
   comandos, como rodar, como gerar cada build) e smoke de cada build
   gerada na plataforma disponível (a que não puder ser executada é
   declarada como não executada, com o CI como evidência parcial).
3. Telemetria local mínima ligada em build de teste e desligável, com
   exemplo de arquivo gerado numa sessão curta.
4. Relatório de fechamento da fatia: aceite item a item contra os
   critérios dos prompts 00–11, lista de placeholders (arte, áudio, texto)
   × final, gaps abertos (mobile/toque em primeiro lugar), riscos para
   escalar às 151 fases e o que **não** foi testado.
5. Suíte completa: `release` + ctest, `debug-asan` + ctest, e o que do CI
   for reproduzível localmente; total de checks final reportado.

### 5. O que não fazer
- Não gerar build Android/iOS nem declarar suporte mobile; não otimizar
  mudando balanceamento, telegrafia ou limite de ativos.
- Não esconder queda de desempenho: cena/máquina que não sustenta o alvo é
  reportada com medição e causa provável.
- Não produzir conteúdo dos estágios 2–5: o portão da fatia (playtest
  aceito) vem antes de escalar.

### 6. Critérios de aceite (verificáveis)
- [ ] Builds Linux/Windows geradas pelos comandos documentados; smoke
      executado onde houver plataforma, ausência declarada onde não houver.
- [ ] Medições de desempenho das fases 9/10 (e uma comum) com
      máquina/resolução declaradas; correções listadas ou ausência de
      gargalo evidenciada.
- [ ] `release` e `debug-asan` limpos; ctest verde nas duas, total final
      ≥ 7.625 com checks da fatia nomeados; nenhum check preexistente
      removido/afrouxado em toda a fila 00–12 (diff de testes resumido).
- [ ] Telemetria local gera os eventos mínimos numa sessão de teste, sem
      dados pessoais.
- [ ] Relatório de fechamento com placeholders, gaps (mobile incluso) e
      itens não testados — nada declarado pronto sem evidência.

### 7. Como reportar o resultado
Relatório de fechamento completo (item 4.4) + arquivos alterados,
comandos de build/teste/medição com resultados e desvios. Este relatório
é a entrada da validação dos Muses e do playtest; produção em escala só
depois do aceite dele.

---

## Validação do retorno (lado dos Muses, todos os prompts)

1. Conferir o relatório contra o aceite do prompt, item a item, com
   evidência (comando, check nomeado, medição) — "funciona" sem evidência
   é devolvido.
2. Busca de regressão de especificação no retorno: combo `1.2` em contexto
   de janela, invocação do Guardião com Vulto ou limiar 50%/67/33%, Slot
   1/2 com custo de aura, inimigo/golpe fora da ordem de ensino, número
   canônico hardcoded fora dos dados, acento/espaço em identificador,
   promessa de mobile/toque. Achou = reprovado até justificar.
3. Confirmar o piso do motor: build `release` limpo, ctest verde com total
   ≥ 7.625, nenhum check preexistente removido/afrouxado, `main` intacta e
   trabalho na branch `blood-song`.
4. Reprovado → prompt de correção no mesmo modelo, citando item e
   evidência; aceito → registrar estado/versão e liberar o próximo prompt
   da fila. Nada de conserto manual silencioso fora do fluxo.

## Pendências que este arquivo não decide

- **Mobile/toque:** o Umbra25D v1.1.0 é Linux/Windows. Se o Blood Song
  continua PC+mobile, falta uma frente de port (plataforma, entrada de
  toque, desempenho em aparelho real) com decisão do Alexsandro/
  Blvckbirdie; até lá, nenhum prompt promete mobile.
- **Local da camada de jogo e formato de dados:** decididos sobre o
  inventário do prompt 00/02, não neste arquivo.
- **Arte, áudio e texto finais:** placeholders com caminho estável; as
  frentes de arte/narrativa entregam o final sem mudar código.
- **História × premissa e nomes de fase:** reconciliação narrativa segue
  aberta (agentes-m/01 D10, agentes-m/03 D-04/D-09); os prompts usam os
  nomes/ordem do entregável 03 e texto por chave, para a decisão não
  quebrar código.
