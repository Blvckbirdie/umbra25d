# Blood Song — modelo padrão de prompt para o Google Antigravity

Fluxo oficial (Alexsandro, 2026-12-24): Alexsandro dita conceitos/decisões;
M + Muse do Blvckbirdie e seus agentes transformam em conteúdo detalhado e sem
erros; **o Antigravity cria/desenvolve as partes efetivas do jogo** (Godot 4);
os Muses validam o retorno contra decisões travadas e critérios de aceite.
Nível A: Godot/Antigravity como ferramentas da IA, sem motor próprio do zero.

Todo prompt que entra no pacote segue este modelo. Prompt com divergência
conhecida entre entregáveis **não** é enviado: corrige-se a fonte antes.

---

## Cabeçalho

- **ID e título:** `NN-titulo_curto` (numeração do pacote, ver agente M1)
- **Marco/tarefa:** marco do backlog (01 deles) + tarefa correspondente
- **Dono do prompt:** agente/lado responsável por manter este prompt
- **Estado:** rascunho | pronto | enviado | devolvido | aceito | correção pedida

## 1. Objetivo
Uma frase: o que deve existir ao final desta execução.

## 2. Contexto mínimo
Só as decisões travadas que afetam esta tarefa (ex.: Godot 4 GDScript, 60 fps,
base 1920×1080, nomenclatura snake_case/conteúdo em português sem acentos,
números travados relevantes). Nada de despejar o design inteiro.

## 3. Entradas
Arquivos do pacote que o Antigravity deve ler/usar, com caminho exato
(specs, tabelas CSV, assets). Número de balanceamento vem da tabela, nunca
só do texto do prompt.

## 4. O que produzir
Lista fechada de arquivos/cenas/scripts a criar ou alterar, com caminho exato
na árvore do pacote e comportamento esperado de cada um, em detalhe suficiente
para não exigir invenção: estados, valores, referências entre arquivos.

## 5. O que não fazer
Limites explícitos: não alterar decisões travadas, não renomear fora da regra,
não inventar número/nome/personagem, não mexer em arquivos de outra frente,
não adiantar conteúdo de marcos seguintes.

## 6. Critérios de aceite (verificáveis)
Checklist objetivo que os Muses conferem no retorno, item a item. Exemplos de
forma: "projeto abre no Godot 4 sem erro", "validador de pacote exit 0",
"Libras move/pula/esquiva nos dois esquemas de entrada", "nenhum arquivo fora
da árvore definida". Critério subjetivo ("ficar bom") não entra; vira métrica
ou sai.

## 7. Como reportar o resultado
O Antigravity devolve: arquivos criados/alterados, como testou, o que ficou
pendente ou ambíguo e qualquer desvio do prompt com o motivo. Desvio sem
reporte é tratado como erro na validação.

## 8. Validação do retorno (lado dos Muses)
1. Rodar o validador de pacote (agente M2) sobre o retorno.
2. Conferir os critérios de aceite um a um (agente M3) e registrar
   aceito/reprovado por item.
3. Reprovado → prompt de correção no mesmo modelo, citando o item reprovado e
   a evidência; nada de conserto manual silencioso fora do fluxo.
4. Aceito → M1 registra no pacote (estado, versão/tag do marco) e libera o
   próximo prompt da fila.

---

## Exemplo preenchido (esqueleto do prompt 00 — bootstrap do pacote)

- **ID:** `00-bootstrap_pacote` · **Marco:** 0 Fundação · **Dono:** M1 (integração)
- **Objetivo:** criar a árvore do pacote/projeto Godot vazia e conforme a regra
  de nomenclatura, pronta para receber specs, dados e código.
- **Contexto:** Godot 4 GDScript; pastas estruturais em inglês snake_case;
  conteúdo em português sem acentos; estrutura conforme
  `01-integracao-pacote-antigravity.md` (agentes-m).
- **Entradas:** árvore definida no entregável M1; README mestre proposto.
- **Produzir:** pastas e arquivos-placeholder listados no M1, `project.godot`
  mínimo (1920×1080, stretch responsivo), README na raiz.
- **Não fazer:** nenhum gameplay, nenhum asset final, nenhum nome fora da regra.
- **Aceite:** projeto abre sem erro; validador de pacote sem erro de
  nomenclatura/estrutura; árvore idêntica à do M1.
- **Reporte:** lista de arquivos criados + resultado da abertura do projeto.
