# Estúdio de Imagem de Jogo — ferramenta de produção artística

Pipeline programável (bruto tipo Pixart/Photoshop, sem editor visual) para uma IA operando dentro deste repositório cuidar da produção artística do Blood Song por comandos. Dependência única: Python 3 + Pillow (`pip install Pillow`). Não toca no motor: é ferramenta ao lado, fora do build CMake; `ctest` não muda por causa dela.

## Como invocar

```bash
python3 tools/estudio-imagem-jogo/estudio.py <comando> ...
python3 tools/estudio-imagem-jogo/estudio.py <comando> --help
```

| Comando | Entrada → saída |
|---|---|
| `fundo` | imagem com fundo → PNG transparente (recusa já-transparente sem `--forcar`) |
| `folha` | folha 4-por-imagem → sujeitos normalizados 384×384, âncora na base |
| `transformar` | cortar/espelhar/rotacionar/normalizar com proporção travada |
| `compor` | base + camada/aura/ferida localizada (sangue `#7A1622`) |
| `cor` | brilho/contraste/saturação/matiz/temperatura/paleta, alfa preservado |
| `efeitos` | blur/sharpen/sombra/contorno/glow/degradê/ruído/liquify, com máscara |
| `parallax` | camadas de cenário fundo→frente → compósito com deslocamento |
| `gif` | imagem aprovada → GIF 12 quadros (idle/andar/atacar/dano/morte); pasta de frames → GIF; `--extrair` |
| `atlas` | sprites → folha PNG + sidecar JSON (índice, retângulo, âncora) p/ flipbook |
| `revisar` | lote → exit 0 limpo / 1 problema / 2 ilegível (`--tipo sprite|cenario|atlas|folha`, `--rigido`) |

## Fluxo para a IA no repo

1. Referência aprovada entra (nunca redesenhar design/cor/proporção aprovados).
2. `fundo`/`folha` limpam e recortam; `transformar --normalizar 384` trava canvas/âncora.
3. `gif --preset` gera o movimento; `compor` aplica aura/ferida; `parallax` monta cenário.
4. `revisar` em tudo antes de contar como final; `atlas` empacota PNG+JSON para o flipbook do motor (GIF é revisão; atlas PNG é a entrega).
5. Registrar contagem e arquivos; rascunho sem referência aprovada nunca conta como final.

## Regras do autor embutidas

Fidelidade total à imagem aprovada; fundo transparente; proporção travada; 12 quadros; dano localizado; pilares: gravidade Symphony of the Night, combos Shadow Hunter, traço 2XKO+Arcane sobre gótico à mão/Demon Slayer (sem identidade LoL). Detalhe em `SKILL.md` ao lado.
