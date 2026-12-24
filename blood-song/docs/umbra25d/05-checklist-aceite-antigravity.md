# Blood Song no Umbra25D — Checklist de aceite do retorno do Antigravity

**Data:** 2026-12-24 · **Uso:** os Muses conferem cada retorno do Google Antigravity sobre o
motor real com este roteiro, do barato/automático para o caro/manual. Item bloqueante
reprovado = entrega devolvida com o item citado; sem "quase". Complementa o
`03-validacao-qa-cruzado.md` (critérios de gameplay da fatia) e o `04-lacuna-mobile.md`
(preparação mobile) — aqui o foco é **o motor não regredir e a entrega ser verificável**.

**Régua (dossiê Umbra25D v1.1.0, main commit `413127e`):** C++23 estrito + GLSL 4.60/SPIR-V 1.6;
CMake 3.28+ + Ninja, presets `debug`, `debug-asan`, `profile`, `release`; Linux x86_64 e
Windows x64; GCC 13.3 / Clang 18+libc++ / MSVC x64; executáveis `umbra_game`,
`umbra_editor_cli`, `umbra_baker`, `umbra_sandbox`, `umbra_bench`, `umbra_tests`;
**7.625 checks, 0 falhas, 0 warnings**; CI GitHub Actions **5/5 verde**. Nenhuma API além do
dossiê é pressuposta; o que o dossiê não detalha, o reporte do Antigravity tem que mostrar.

---

## 1. Linha de base (antes de qualquer mudança)

Sem linha de base registrada, "não regrediu" é opinião. Na primeira entrega sobre o motor
real — e sempre que a base mudar — exigir e arquivar:

- [ ] Commit de partida identificado (esperado: `413127e` / tag `v1.1.0`, ou divergência
      explicada) e commit/branch de entrega.
- [ ] Saída completa de `cmake --preset release`, `cmake --build --preset release` e
      `ctest --preset release --output-on-failure` **antes** da mudança, com a contagem de
      checks (esperado: 7.625, 0 falhas, 0 warnings).
- [ ] Saída completa do `umbra_bench` antes da mudança (P50/P95/P99/Max por workload +
      `umbra_trace.json`), com máquina, SO, compilador e preset registrados. Benchmark sem
      contexto de máquina não é comparável.
- [ ] Estado do CI (5 jobs) no commit de partida.

## 2. Build — presets e artefatos

Comandos conforme o guia rápido do dossiê (§10); adaptar só o que o reporte justificar.

- [ ] `cmake --preset release && cmake --build --preset release` limpo do zero (build dir
      novo), 0 erros, **0 warnings novos** em relação à base.
- [ ] Os 21 shaders GLSL 4.60 compilam para SPIR-V e passam na validação (`glslangValidator`
      + `spirv-val`, conforme dossiê §6); shader novo entra na contagem e no build, não como
      arquivo solto.
- [ ] Presets `debug`, `debug-asan` e `profile` também configuram e compilam (não só o
      `release` usado na entrega).
- [ ] Todos os executáveis da base continuam sendo produzidos: `umbra_game`,
      `umbra_editor_cli`, `umbra_baker`, `umbra_sandbox`, `umbra_bench`, `umbra_tests`
      (+ bibliotecas `umbra_engine`, `umbra_editor`, módulo dinâmico de hot-reload).
      Executável que some sem decisão registrada = bloqueante.
- [ ] `-DUMBRA_WITH_EDITOR=OFF` compila o runtime sem editor (isolamento que o CI já prova;
      é o caminho do runtime enxuto/mobile futuro).
- [ ] C++23 estrito mantido (`CMAKE_CXX_STANDARD 23`, sem extensões); nenhuma dependência nova
      sem nome, versão, licença e justificativa no reporte. Motor é "zero-deps" em vários
      subsistemas (glTF/PNG/software backend) — dependência nova é decisão, não detalhe.
- [ ] Smoke runs mínimos: `umbra_game` abre (desktop ou headless), `umbra_editor_cli`
      valida uma cena `.uscene` existente, `umbra_baker --generate-sample` gera saída,
      `umbra_sandbox` roda a demonstração determinística. Saída registrada, não "rodei e foi".

## 3. Testes — os 7.625 checks e os novos

- [ ] `ctest --preset release --output-on-failure`: **total de checks ≥ 7.625, 0 falhas**.
      Contagem menor que a base = bloqueante, mesmo com "todos passando" (check removido é
      regressão disfarçada). Check removido/alterado exige justificativa item a item.
- [ ] Mesmo resultado nos outros compiladores da matriz quando aplicável (GCC, Clang+libc++,
      MSVC) — via CI (§5), não só na máquina de quem entregou.
- [ ] `debug-asan` (ASan+UBSan): 0 erros de memória/UB, como na base.
- [ ] **Testes novos para tudo que a entrega adiciona**: cada sistema/regra nova do Blood Song
      (entrada semântica, combo 1,6 s, Guardião 65/35% com tetos de invocação, slots/custos
      de aura, save/checkpoint etc.) tem check automatizado correspondente, e o reporte lista
      quantos checks novos entraram e o que cada grupo cobre. Funcionalidade sem teste novo =
      não-bloqueante só se for puramente visual; regra de jogo sem teste = bloqueante.
- [ ] Determinismo preservado: simulação a 120 Hz (`dt = 8,333 ms`) e `HeadlessWindow`
      continuam determinísticos — mesmo input, mesmo resultado, em execuções repetidas.
      Se a entrega mexe em física/combate/IA, o reporte mostra a evidência (teste headless
      repetido), não a afirmação.
- [ ] Formatos continuam íntegros: `.uscene` lê/escreve, `.usave` com CRC32 rejeita save
      corrompido sem travar, `.tmj` importa, PNG/glTF carregam. Save de versão anterior ou
      corrompido/ausente nunca trava o jogo.

## 4. Benchmarks — contra os orçamentos do dossiê

Base medida do dossiê (Release -O3+LTO). Comparar **na mesma máquina e preset** que a linha
de base do §1; número de outra máquina só serve como ordem de grandeza.

| Workload (dossiê §7) | P50 | P95 | P99 | Orçamento/meta |
|---|---:|---:|---:|---|
| Core — 100.000 ECS + 10.000 SpatialHashGrid + 10.000 FrameArena | 2,033 ms | 2,330 ms | 2,774 ms | **≤ 4,000 ms (PASS)** |
| Combate & Gameplay — 1.000 inimigos AI/Combat + 512 faíscas | 0,043 ms | 0,079 ms | 0,159 ms | Zero heap no hot path |
| Animação 3D + LBS Skinning — 20 personagens / 48.400 verts | 0,943 ms | 1,060 ms | 1,268 ms | 72.600 triângulos/frame |
| Baker 3D→2.5D — HeavySlash, 6 frames @112×144, 2×2 SS | 40,97 ms | — | — | 4 mapas PNG/PPM + JSON |
| Render Vulkan 1.3 960×540 — ICD software llvmpipe | 101–150 ms | — | — | 4–5 passes batched (1,5× CPU ref) |

- [ ] `umbra_bench` rodado na entrega, saída completa anexada (P50/P95/P99/Max) +
      `umbra_trace.json` gerado.
- [ ] Nenhum workload estoura o orçamento do dossiê (Core P99 ≤ 4,000 ms é o teto explícito).
- [ ] Regressão relevante vs. linha de base (mesma máquina) explicada ou corrigida; como
      régua prática, piora consistente acima de ~10% em P95/P99 de Core/Combate/Animação
      exige justificativa — não é número do dossiê, é o limiar de investigação dos Muses.
- [ ] "Zero heap no hot path" continua verdade onde o dossiê o afirma (FrameArena/Pool,
      SpatialHashGrid zero-alloc, combate): evidência no reporte (teste/medição), não promessa.
- [ ] Render em llvmpipe **não** é evidência de 60 fps: é ICD por software a 960×540.
      60 fps só se afirma com medição em GPU real, na resolução e cena declaradas (fases 9–10
      são as cenas pesadas da fatia). Reporte que usa o número do llvmpipe como prova de
      performance de jogo = devolvido para correção.
- [ ] Se a entrega adiciona workload novo (ex.: cena da fatia), ele entra no `umbra_bench`
      ou em medição equivalente com orçamento declarado **antes** de ser cobrado.

## 5. CI — matriz 5/5

Os cinco jobs do dossiê (§7), todos verdes no commit de entrega:

- [ ] 1. Linux GCC 13 (Release): 21 SPIR-V + checks + benchmarks no resumo + artefatos.
- [ ] 2. Linux Clang 18 + libc++ + lld (Release): compilação completa + checks.
- [ ] 3. Linux ASan + UBSan + isolamento (`-DUMBRA_WITH_EDITOR=OFF`): 0 erros, runtime
      desacoplado do editor.
- [ ] 4. Análise estática (cppcheck C++23): sem warnings novos não justificados.
- [ ] 5. Windows MSVC x64 (windows-latest + Ninja): compilação + checks + smoke `umbra_game.exe`.
- [ ] Link/identificação da execução do CI no reporte (não só "CI passou"). Job removido,
      desativado ou com `continue-on-error` novo = bloqueante até decisão registrada.
- [ ] Job novo (ex.: futuro build mobile) é bem-vindo como **adição**; nunca substitui um dos
      cinco sem decisão registrada.

## 6. Critérios bloqueantes da fatia vertical (fases 1–10)

Consolida o 03 §3 com a troca de motor. Só se produz conteúdo em escala (fases 11+, outros
heróis/inimigos) depois que todos passarem.

### 6.1 Correção — o jogo é o que foi especificado
- [ ] Janela de combo = **1,6 s** no dado/configuração (conferir no arquivo, não na tela);
      regra de redução ao receber dano conforme decisão registrada (D-01 do 03).
- [ ] Guardião da Floresta: limiares **65/35%**, invocação **só na fase B, Lobos, ≤2 ativos,
      ≤4 no total, nenhuma na fase C**; HP 650 e danos/telegrafias da tabela do 03 §5.3.
- [ ] Ordem de ensino do 03: fase 2 investida/Corvo, 3 lançador/Vulto, 4 esmagamento/Sapo,
      5 Slot 1/Espírito, 6 Slot 2/Druida, 7 Slot 3/Ogro, 8 Ultimate, 9 exame, 10 Guardião.
      Tutoriais/diálogos disparam na fase certa.
- [ ] Slots 1–2 sem custo de aura (cooldown 6 s/8 s); Slot 3 = 15 de aura + 10 s; Ultimate só
      com barra cheia (100).
- [ ] 7 inimigos com HP/dano/cooldown/aura da tabela do 03 §5.2, telegrafia ≥0,45 s
      (pesados ≥0,75 s), limites de ativos por encontro (máx. 3 no início → 5 no fim;
      ≤2 controle/suporte).
- [ ] Números de balanceamento em dados editáveis (formato reconciliado para o Umbra25D —
      cena/tuning/dados do motor), **nenhum valor hardcoded** em código de cena/gameplay;
      verificável por busca no código. Fonte única do número (D-06 do 03): se houver CSV de
      leitura humana, é espelho gerado, nunca segunda fonte editável.
- [ ] Pastas/nomes: estrutural em inglês `snake_case`, conteúdo em português sem acentos;
      nenhum caminho com acento ou espaço (D-05 do 03, adaptado à árvore do Umbra25D).

### 6.2 Jogabilidade, plataformas e preparação mobile
- [ ] Fases 1–10 jogáveis do início ao Guardião sem travar, sem queda infinita, sem
      checkpoint inválido; morrer repete no máximo ~90 s de conteúdo dominado.
- [ ] Libras: mover, pular, esquiva (invulnerável 0,22 s, cooldown 0,65 s), N-N-N, cima,
      frente, baixo, Slots 1–4 — responsivos em teclado e gamepad; toque conforme a decisão
      mobile vigente (ver abaixo).
- [ ] 60 fps em PC modesto **nomeado** (máquina/GPU registradas), nas cenas mais pesadas
      (fase 9 e arena do Guardião), medido em GPU real — não llvmpipe.
- [ ] **Mobile:** enquanto a decisão do `04-lacuna-mobile.md` não for tomada, vale o mínimo:
      os itens de preparação do 04 §7 (entrada semântica, layout de toque em dados, HUD
      ancorado/áreas seguras, orçamentos de atlas/partículas, save portável, pausa por perda
      de foco) são bloqueantes. Se o Alexsandro decidir mobile já na fatia, voltam os
      critérios do 03 §3.2: 60 fps em aparelho intermediário **real e nomeado**, botões
      ≥64 px configuráveis sem cobrir telegrafias, 1920×1080 responsivo com áreas seguras,
      retrato pede paisagem.
- [ ] Save/checkpoint: progresso persiste entre sessões; morte volta ao checkpoint com vida
      cheia e aura em 50 (regra do 03); save corrompido/ausente não trava.
- [ ] HUD legível: vida, aura, Slots com recarga, combo (marcos 10/25/50/100), barra do
      chefão com marcas de limiar — sem cobrir a ação.

### 6.3 Motor não regrediu (resumo dos §2–§5)
- [ ] Build limpo nos presets, 0 warnings novos; executáveis da base presentes;
      `UMBRA_WITH_EDITOR=OFF` compila.
- [ ] ctest ≥ 7.625 checks, 0 falhas; ASan/UBSan limpos; testes novos cobrem as regras novas.
- [ ] Benchmarks dentro dos orçamentos do dossiê, sem regressão inexplicada vs. base.
- [ ] CI 5/5 verde no commit de entrega, com link da execução.

### 6.4 Aprendizagem e sensação (playtest do 03 §6)
- [ ] Playtest 5–8 jogadores por plataforma em escopo, perfil misto (≥2 sem familiaridade
      com hack and slash), sem explicação prévia dos golpes.
- [ ] Maioria conclui fases 1–3 sem ajuda; nenhum golpe direcional fica não descoberto pela
      maioria; tempo médio por fase comum 3–5 min (>6 min = investigar).
- [ ] Direcionais e slots em uso natural; se só N-N-N é usado, o balanceamento reprovou.
- [ ] Guardião: mortes diminuem após aprender padrões; jogador sabe dizer o que o atingiu;
      luta de 2–3,5 min para quem aprendeu.
- [ ] Relatório de playtest com ajustes priorizados e decisão registrada: escalar ou corrigir.

## 7. Não-bloqueantes (registrados, não travam a fatia)

- [ ] Arte final à mão pode entrar depois do placeholder, se silhueta/telegrafia já forem
      legíveis no placeholder.
- [ ] Áudio final pode ser kit mínimo (tema Estágio 1, tema Guardião, SFX do Libras);
      mixagem conferida em alto-falante e fone.
- [ ] Acessibilidade avançada pode esperar; a básica nasce agora (legendas ligadas por
      padrão, remapeamento, redução de flashes/tremor, strings com chaves — nada de texto de
      jogador hardcoded).
- [ ] Otimizações além dos orçamentos do dossiê, refatorações cosméticas e warnings
      pré-existentes da base (desde que listados e não aumentados).
- [ ] Port mobile em si (Android/iOS), se a decisão vigente for adiar — o que não pode adiar
      é a preparação do 04 §7.

Não-bloqueante não é "esquecido": cada item reprovado vira pendência registrada com dono e
marco, ou é cortado explicitamente.

## 8. Roteiro passo a passo de conferência (Muses)

Ordem importa: do barato/automático para o caro/manual. Parar no primeiro bloqueante
reprovado e devolver com o item citado, em vez de conferir tudo sobre uma base quebrada.

1. **Inventário e diff:** commit de partida × entrega; lista de arquivos alterados/criados;
   árvore de pastas contra a convenção (inglês estrutural, conteúdo PT sem acentos, sem
   acento/espaço em caminho); dependências novas declaradas? Algo fora do escopo do prompt?
2. **Reporte completo?** Conferir §9. Reporte sem evidência exigida é devolvido antes de
   qualquer teste manual — quem entrega prova, quem confere verifica.
3. **Build do zero:** `release` limpo, 0 warnings novos; conferir artefatos (§2) e
   `UMBRA_WITH_EDITOR=OFF`.
4. **ctest:** total ≥ 7.625 e 0 falhas; `debug-asan` limpo; checks novos listados batem com
   o que a entrega diz ter adicionado.
5. **CI:** abrir a execução dos 5 jobs no commit de entrega; todos verdes, nenhum job
   removido/enfraquecido.
6. **Benchmarks:** comparar `umbra_bench` da entrega com a linha de base (mesma máquina) e
   com os orçamentos do §4; `umbra_trace.json` presente.
7. **Busca por números proibidos:** procurar no código/dados por janela de combo ≠1,6 s,
   invocação do Guardião fora da fase B ou de Vultos em vez de Lobos, limiares ≠65/35,
   HP/dano hardcoded em código de cena, texto de jogador hardcoded, leitura direta de
   GLFW/tecla/mouse em gameplay. Achou = reprovado até justificar.
8. **Conferência de dados:** abrir os dados do Libras, dos 7 inimigos e do Guardião e bater
   campo a campo com as tabelas do 03 §5.1–§5.3 (HP, dano, cooldown, aura, limiares, tetos).
9. **Smoke jogável:** jogar fases 1, 5, 8 e 10 inteiras em PC/teclado; repetir fase 10 em
   gamepad (e em aparelho mobile real, se mobile estiver em escopo). Cronometrar fases e a
   luta do Guardião; registrar fps mínimo e máquina/aparelho.
10. **Testes dirigidos:** Guardião a 66% (nada invoca), 64% (invoca Lobos, máx. 2 ativos),
    até o teto de 4, a 34% (nenhuma invocação nova). Combo: acertar, esperar 1,5 s, acertar
    (mantém); esperar 1,7 s (zera). Slot 1/2 sem aura disparam; Slot 3 sem 15 de aura não;
    Ultimate sem barra cheia não.
11. **Save/checkpoint e robustez:** morrer antes/depois do checkpoint; fechar e reabrir;
    progresso e slots persistem; save corrompido/ausente não trava; perder foco pausa.
12. **Geometria/HUD:** redimensionar para 16:9, ~19,5:9 e proporção estreita; HUD ancorado,
    margens/áreas seguras, texto legível, botões de toque (ou sua simulação) sem cobrir
    telegrafias.
13. **Regressão de especificação:** reler critérios de aceite do prompt entregue e do marco,
    marcando um a um com evidência (arquivo, dado, saída de comando ou observação de jogo).
    Handoff sem "como verificar" é devolvido.
14. **Veredito registrado:** aprovado / aprovado com pendências não-bloqueantes listadas /
    devolvido com itens bloqueantes citados. Sem veredito escrito, a entrega não conta como
    conferida.

## 9. Evidências exigidas no reporte do Antigravity

Reporte sem estes itens volta sem conferência manual:

1. **Identificação:** prompt/tarefa executada, commit de partida, commit/branch de entrega,
   lista de arquivos criados/alterados/removidos.
2. **Build:** comandos executados (presets), SO/compilador/versões, resultado e contagem de
   warnings antes × depois; artefatos produzidos.
3. **Testes:** saída do `ctest` com total de checks antes × depois (base 7.625), falhas (0
   esperado), checks novos e o que cobrem; resultado ASan/UBSan.
4. **Benchmarks:** saída completa do `umbra_bench` (P50/P95/P99/Max), máquina/preset,
   comparação com a linha de base e com os orçamentos do dossiê; `umbra_trace.json` anexado
   ou caminho para ele.
5. **CI:** link/identificação da execução com os 5 jobs e o estado de cada um.
6. **Como verificar:** passo a passo reproduzível por outra pessoa (comandos, cena/fase,
   o que observar) para cada critério de aceite do prompt — incluindo como exercitar os
   testes dirigidos do §8.10, se aplicável.
7. **Decisões e desvios:** qualquer divergência do pacote/dossiê (número, formato, estrutura,
   dependência nova), com justificativa; o que ficou de fora e por quê; riscos conhecidos.
8. **Medições de jogo, quando afirmadas:** fps com máquina/GPU ou aparelho nomeados, cena e
   resolução; tempos de fase/luta; nada de número sem contexto.
9. **Capturas/vídeo** das cenas entregues quando a mudança é visual (HUD, arte, telegrafia) —
   imagem do que roda, não mockup.

Regra de ouro, herdada do pacote: **afirmação sem evidência não é aceite**. "Passou nos
testes", "roda a 60 fps" e "não regrediu" só valem com a saída, a medição e o contexto acima.
