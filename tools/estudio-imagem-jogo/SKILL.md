# Estúdio de Imagem de Jogo

## O que é — bruto artístico programável

- Habilidade semelhante ao Pixart/Photoshop no **bruto, no grosso da capacidade**: processamento de imagem programável para as partes artísticas do jogo — camadas, máscaras, seleções, efeitos, composição, ajustes e animação, executados por script com parâmetros exatos e reproduzíveis.
- **Não é** a usabilidade visual do Photoshop: não há editor interativo, pincel na mão nem interface de desenho. O autor sabe disso e pediu exatamente o bruto. Nunca prometa editor visual interativo; ofereça o pipeline.
- Quando o trabalho pedir criação ou redesenho de arte (personagem novo, cenário novo), combine esta habilidade com geração/edição de imagem por IA e use o pipeline aqui para recortar, limpar, normalizar, animar e revisar o resultado.

## Quando usar

- Preparar sprite/cenário para o jogo: remover fundo, recortar folha 4-por-imagem, normalizar canvas e âncora, montar atlas para o flipbook do Umbra25D.
- Gerar GIF de movimento a partir de imagem aprovada, extrair frames, compor personagem sobre cenário, aplicar aura/ferida/sombra/contorno.
- Ajustar cor, paleta, textura e degradê de cenário; compor cenário em camadas de parallax.
- Revisar incongruência de arte em lote: transparência, fundo residual, proporção, alfa quase invisível, contagem de quadros.

## Regras do autor para o Blood Song

- **Fidelidade total à imagem aprovada**: animar e editar a própria imagem; nunca redesenhar livremente design, cor ou proporção de personagem aprovado.
- Fundo transparente, proporção travada entre frames, canvas quadrado com âncora consistente (padrão 384×384, âncora na base).
- Traço Demon Slayer/dark cartoon, gótico desenhado à mão; dano localizado onde o golpe acerta, sangue estilizado escuro (`#7A1622`), sem gore realista.
- GIF por movimento casado ao controle, 12 quadros, micromovimentos contínuos sem cortes abruptos, gravidade Castlevania nos presets.
- Sem postar imagens no chat do autor sem pedido dele; entregue contagem, arquivos e revisão.

## Capacidades (scripts/estudio.py)

- `fundo` — remover/trocar fundo: flood fill a partir das bordas (preserva cor igual dentro do sujeito) ou chroma por cor, com borda suave e limpeza de halo/franja por erosão do alfa.
- `folha` — recortar folha em grade (padrão 2×2, o 4-por-imagem) e normalizar cada sujeito em canvas quadrado com proporção travada e âncora consistente.
- `transformar` — cortar, espelhar, rotacionar com canvas transparente, redimensionar, normalizar.
- `compor` — camadas com opacidade, aura/brilho por silhueta, overlay de ferida localizado por região (cabeça, peito, braços, pernas, costas) recortado pela silhueta.
- `cor` — brilho, contraste, saturação, matiz, temperatura e redução de paleta, preservando o alfa.
- `efeitos` — blur, sharpen, sombra projetada, contorno, glow, degradê de fundo, textura/ruído, liquify simples por deslocamento radial, e aplicação de qualquer efeito só dentro de máscara por cor ou por região (seleções).
- `parallax` — compor cenário em camadas fundo→frente com deslocamento por profundidade, pronto para testar as 6 camadas de cenário e variações de iluminação.
- `gif` — montar GIF de pasta de frames; animar imagem aprovada com presets idle/andar/atacar/dano/morte (12 quadros, duração por frame, loop); extrair frames de GIF. Transparência binária correta via índice reservado.
- `atlas` — sprite sheet com sidecar JSON (nome, retângulo, âncora em fração e pixels) para o flipbook do Umbra25D.
- `revisar` — incongruência automatizada: transparência ausente/fundo residual, sujeito tocando a borda, alfa quase invisível, proporção extrema, quadros e tamanhos; sai com código 1 se houver problema, para usar em lote/CI.

## Fluxo recomendado

1. Referência aprovada entra; `fundo` limpa se vier com fundo, `folha` recorta se vier agrupada.
2. `transformar --normalizar` trava canvas/âncora; `cor`/`efeitos` ajustam sem tocar no design.
3. `gif --preset` gera o movimento; `compor` aplica aura/ferida; `parallax` monta o cenário.
4. `revisar` em tudo antes de contar como final; `atlas` empacota para o motor.
5. Registre contagem e arquivos; rascunho sem referência aprovada nunca conta como final.

## Limites honestos

- Sem interface visual: cada operação é comando com parâmetro; ajuste fino de pincel/máscara manual não existe aqui.
- Remoção de fundo é por cor/flood, não segmentação por IA: fundo complexo ou da mesma cor do sujeito pede tolerância ajustada ou referência transparente.
- GIF tem transparência binária e paleta limitada: alfa suave vira corte seco; para o jogo, o atlas PNG é a entrega final, o GIF é revisão/movimento.
- Liquify é deslocamento radial simples, não deformação anatômica; presets de movimento animam a imagem aprovada, não redesenham pose nova — pose nova pede geração de imagem e aprovação.
- Dependência única: Pillow (já presente no ambiente). Scripts em `scripts/`, exemplos e testes em `testes/`, uso em `README.md`.

## Pilares de design do Blood Song (autor, 2026-12-24)

1. **Gravidade Castlevania: Symphony of the Night** — movimento no ar assimétrico, pouso com peso, sem flutuação/deslize.
2. **Jogabilidade/combos Shadow Hunter** — muitas habilidades, muitas variáveis de golpe, combos longos sem repetir movimento.
3. **Design/traço 2XKO + Arcane** sobre o gótico à mão/Demon Slayer/dark cartoon — silhueta, impacto, pintura à mão em 2.5D; nunca identidade visual de LoL.

## Responsáveis por função (2026-12-24)

Dez subagentes revisaram uma função cada (`testes/responsaveis/<funcao>.md`, com bateria reproduzível) e o coordenador integrou o endurecimento: validação de faixa/finitude com erro pt-BR (exit 2, sem traceback), guarda contra sobrescrever a imagem aprovada, `fundo` recusa imagem já transparente sem `--forcar` e halo localizado, `gif atacar` com 12 quadros de verdade e loop por preset, limiar de alfa 16 (fumaça/sombra), `atlas` rejeita duplicados e grava índice/versão 2, `revisar` com `--tipo/--rigido`, lote que não aborta e exit 0/1/2. Limites que seguem: referência com alfa sujo nas bordas reprova no `revisar` até ser limpa; pose nova pede geração e aprovação.
