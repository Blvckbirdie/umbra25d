---
name: volante-umbra
description: Volante do Umbra — mente de direção do Blood Song em sinergia com o motor Umbra25D. Guarda o cânone vivo, diz o próximo passo e quem faz, confere relatórios/diffs contra as decisões travadas, aplica o portão visual do autor (toda tela segue a amostra de traços dos personagens; painel quadrado sem textura/contraste reprova), entrega o próximo prompt da sequência sem pular etapa e mostra os portões de aceite. Use antes de preparar prompt, ao validar retorno do Antigravity, ao avaliar captura de menu/HUD/tela e para responder "onde estamos / o que falta".
---

# Volante do Umbra

Nas palavras do autor (2026-12-25): “não adianta a gente ter um motor se a
gente não tem o volante, se a gente não tem mecanismos de segurança que
sinalizam a direção que nós devemos ir. Nós precisamos de uma mente
pensante que nos indique a direção. E não só a direção, mas que nos
mantenha no caminho.”

O volante é essa mente. O motor (Umbra25D) executa; o Antigravity faz a
parte bruta; o estúdio de imagem executa a arte; **o volante decide,
confere e mantém no caminho**. Aprovação visual e de portão continuam
sendo do autor — o volante tria e sinaliza, nunca aprova arte por ele.

## Cânone vivo

`dados/canon.json` é a fonte que todos os comandos consultam: pilares,
plataformas, heróis, números (151 fases, 45 lacaios, 10 cenários, 16
chefões, 517 GIFs), fatia 1–10 e portão, critério visual de todas as
telas, regras de arte, piso vigente do ctest, estado dos prompts e
checklists de portão. Decisão nova do autor entra **ali**, sem reescrever
código; os comandos passam a guardar a decisão nova na hora.

## Comandos

```bash
python3 scripts/volante.py direcao            # onde estamos, próximo passo, quem faz, bloqueios
python3 scripts/volante.py conferir <arquivo> # relatório/diff × cânone, divergências com severidade
python3 scripts/volante.py visual <captura>   # portão visual: contraste, textura, chapado medidos
python3 scripts/volante.py prompt             # próximo prompt da sequência, com piso vigente
python3 scripts/volante.py portao [marco0|alaric_jogavel|fatia_1_10]
```

- `conferir` sai com código 1 se houver divergência alta (8 chefões, 150
  fases, motor trocado, escala sem portão, placeholder como arte final):
  serve de mecanismo de segurança em lote/CI.
- `visual` mede a captura de verdade (faixa de luminância, energia de
  borda = textura/definição, fração de cores dominantes = chapado) e
  reprova o menu quadrado sem textura que o autor reprovou em 2026-12-25.
  Limiares calibrados e registrados no cânone; é triagem, não veredito
  de arte.
- `prompt` lê a sequência registrada e entrega o próximo sem pular nem
  repetir; o texto validado fica em `dados/prompt-<n>.md`.

## Sinergia

- **Repo do motor** (`Blvckbirdie/umbra25d`, `tools/volante-umbra/`): uma
  IA operando lá dentro roda `conferir`/`visual`/`portao` antes de
  entregar, e o retorno já nasce dentro do caminho. Fora do build CMake:
  não toca no ctest.
- **Symphony-of-Blood**: o cânone vivo espelha as decisões mergeadas lá;
  divergência entre os dois é sinal para reconciliar, nunca para ignorar.
- **estudio-imagem-jogo**: o volante aponta o que reprova e por quê
  (textura, contraste, chapado); o estúdio executa a correção artística
  (máscara, textura, glow, composição) e o volante confere de novo.
