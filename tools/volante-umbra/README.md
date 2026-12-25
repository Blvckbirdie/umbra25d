# Volante do Umbra

A mente de direção do Blood Song: cânone vivo + direção + conferência +
portão visual + próximo prompt + portões de aceite, em sinergia com o
motor Umbra25D. Ver `SKILL.md`.

## Uso rápido

```bash
python3 scripts/volante.py direcao
python3 scripts/volante.py conferir relatorio.md
python3 scripts/volante.py visual captura-menu.png
python3 scripts/volante.py prompt
python3 scripts/volante.py portao
```

Dependência única: Pillow (só para o comando `visual`).

## No dia a dia

1. Antes de preparar qualquer prompt: `direcao` + `prompt` — nunca pular
   etapa nem repetir prompt já validado.
2. Quando o Antigravity devolve: `conferir` no relatório/diff e `visual`
   nas capturas, antes de dizer que aprovou.
3. Decisão nova do autor: atualizar `dados/canon.json` (e o
   Symphony-of-Blood); o volante passa a guardar a decisão nova.
4. Antes de escalar qualquer frente: `portao` — o que só o autor aprova
   está marcado.

## Testes

`testes/` traz o material de calibração: texto com 8 divergências
plantadas (todas detectadas), texto limpo (passa), menu quadrado
sintético (reprovado nos três critérios) e referência real pintada
(passa na triagem).
