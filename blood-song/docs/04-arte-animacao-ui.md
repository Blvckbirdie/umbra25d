# Blood Song — Arte, Animação e UI/UX

> **Fichas do autor (2026-12-23):** heróis Alaric von Kreiger, Roderick Arthurion, Morgana Salem, Calenor Silvanthir e Borin Stonefist; 9 lacaios por estágio (45 no total); Drácula na fase 150 e Lúcifer na 151, ambos com duas formas; 2 cenários por estágio. Nomes provisórios e a lista de 35 inimigos ficam supersedidos; os inimigos das fases 1–10 saem dos 9 lacaios do Estágio 1 das fichas, com remapeamento da ordem de ensino após a leitura integral do documento.

> **Decisão travada (2026-12-23):** o Blood Song roda no **Umbra25D Engine v1.1.0** (C++23 + Vulkan 1.3, ECS, Combat2D, EnemyAI, Camera25D, cenas .uscene, baker 3D→2.5D, hot-reload via C-ABI), supersedendo Godot 4/GDScript. Dados do motor são gerados dos CSV; a lacuna mobile entra no Marco 0 como spike Android. Fluxo oficial: Alexsandro dita, as Muses produzem conceitos/linguagem/prompts/dados e validam, o Google Antigravity constrói sobre o Umbra25D.

> **Versão reconciliada (2026-12-23):** nomenclatura reconciliada — pastas estruturais em inglês snake_case, conteúdo em português sem acentos; animação do Guardião é invocação de lobos na fase B (65–35%).

**Agente:** 04 · Arte, Animação e UI/UX
**Função:** definir e produzir a identidade visual do Blood Song e todas as telas do jogo, em apoio à M e aos demais agentes.
**Primeira entrega:** fatia vertical do Estágio 1, fases 1–10, com o Alaric jogável e o Guardião da Floresta como chefão.

## Decisões inegociáveis

- Hack and slash 2D gótico para **PC e mobile**, resolução base **1920×1080** responsiva, meta de 60 fps.
- Design de personagens e fases em **desenho gótico feito à mão**: traço visível, pintura manual, nada de vetor limpo, 3D ou pixel art.
- **5 heróis**, cada um com cor de aura própria: Alaric (vermelho), Roderick (azul), Morgana (roxo), Calenor (verde) e Borin Stonefist (amarelo).
- **151 fases em 5 estágios**: floresta/pântano, miragem/deserto, castelo no deserto, submundo vulcânico e núcleo do abismo.
- **16 chefões**, com Lúcifer por último, em duas formas: primeiro humana, depois demônio.
- **45 lacaios**, no mínimo 9 por estágio.
- Combate direcional: neutro em sequência de 3 cortes, cima como lançador, frente como investida, baixo como esmagamento, janela de combo e 4 slots customizáveis de especiais (Slot 4 = Ultimate, gasta a barra de aura).

---

## 1. Guia de estilo — desenho gótico feito à mão

### 1.1 Traço e pintura

- **Contorno:** nanquim irregular, espessura variável (grosso nas sombras e na base da silhueta, fino nos detalhes internos). O traço nunca é uma linha perfeita: pequenas tremidas e pontas afiadas fazem parte da identidade.
- **Preenchimento:** aguada e hachura manual. Sombras com hachuras cruzadas densas; luz com veladuras claras, sem degradê digital suave.
- **Textura:** grão de papel sutil sobre personagens e cenários (opacidade baixa, igual em todo o jogo, para unir arte e fundo).
- **Silhueta primeiro:** todo personagem, inimigo e chefão precisa ser reconhecível só pela silhueta preta. Capa, chapéu, chifres, asas, armas grandes e posturas marcadas são obrigatórios; detalhe interno nunca substitui silhueta.
- **Proporções:** heróis com cerca de 6 cabeças de altura, pernas longas e armas exageradas (estilo gótico alongado). O Borin Stonefist é a exceção: baixo, largo e pesado. Chefões humanos com 7 cabeças e presença imponente; Lúcifer demônio rompe a escala (ver seção 3.4).
- **Rostos:** sérios e firmes, olhos marcados, pouca expressão exagerada. Cada herói carrega a personalidade no olhar: Alaric austero, Roderick com raiva contida, Morgana misteriosa, Calenor vigilante, Borin direto.
- **Proibido:** contorno vetorial uniforme, cores chapadas sem textura, brilho plástico, estética anime colorida, pixel art e qualquer elemento que pareça foto ou 3D.

### 1.2 Paleta

Base escura e dessaturada; o brilho vem das auras, do fogo e dos olhos.

| Uso | Cor | Hex de referência |
|---|---|---|
| Preto de contorno e sombra profunda | Preto-azulado | `#0D0B12` |
| Fundo escuro padrão | Violeta quase preto | `#17121F` |
| Pedra, couro e tecidos escuros | Cinza-violeta | `#3A3348` |
| Pele pálida e osso | Marfim frio | `#D8CDB8` |
| Prata velha e metal | Cinza-prata | `#9AA0AE` |
| Sangue e detalhes de perigo | Vermelho sangue seco | `#7A1622` |

Paleta por estágio (dominante + acento):

| Estágio | Dominante | Acento |
|---|---|---|
| 1 · Floresta e Pântano | Verde-musgo e marrom-casca | Verde-pútrido e roxo de lama |
| 2 · Miragem e Deserto | Areia clara e ocre | Azul-turquesa de miragem |
| 3 · Castelo no Deserto | Pedra desgastada e areia | Laranja de tocha e sombra fria |
| 4 · Submundo Vulcânico | Preto e vermelho-brasa | Laranja-lava e azul de chama elite |
| 5 · Núcleo do Abismo | Violeta profundo | Brilho de alma branco-violeta |

### 1.3 Luz e sombra

- Uma fonte de luz principal por cena (lua, tocha, lava, cristal), sempre indicada no concept do cenário.
- Personagens recebem **luz de recorte** (rim light) na cor do ambiente ou da própria aura, para nunca sumirem no fundo escuro.
- Sombras projetadas no chão são manchas pintadas, suaves e irregulares — nunca elipses perfeitas.
- Chefões têm iluminação própria de arena: vinheta mais fechada e luz dramática sobre o chefão.

### 1.4 Auras dos heróis

A aura é a assinatura visual de cada herói: aparece no contorno, nos rastros de golpe, nos projéteis, no Ultimate e na interface.

| Herói | Aura | Hex | Comportamento visual |
|---|---|---|---|
| Alaric | Vermelha | `#E62E3D` | Chamas retas e cortes incandescentes |
| Roderick | Azul | `#2E7DE6` | Faíscas e arcos de gelo elétrico |
| Morgana | Roxa | `#8B2EE6` | Névoa densa e tentáculos de sombra |
| Calenor | Verde | `#2EE67A` | Folhas luminosas e raízes de luz |
| Borin Stonefist | Amarela | `#E6B82E` | Brasas, faíscas de forja e ondas de calor |

Regras da aura:

- Contorno luminoso fino e tremulante ao redor do herói, mais forte durante combos longos e no Ultimate.
- Todo golpe deixa **rastro pintado** na cor da aura (mancha de pincel, não linha de neon).
- A barra de aura do HUD usa a cor do herói selecionado.
- Inimigos comuns nunca usam as cinco cores puras das auras; chefões podem usar cores próximas, mas sempre mais escuras e sujas.

---

## 2. Especificação de sprites e animações

### 2.1 Tamanhos e padrão técnico

Referência: tela de 1920×1080, personagem jogável com cerca de **220 px de altura** em jogo.

| Categoria | Altura em jogo | Canvas de desenho | Observação |
|---|---|---|---|
| Herói | 200–240 px | 512×512 px | Borin: 170 px de altura, mais largo |
| Inimigo comum pequeno | 90–140 px | 256×256 px | Raiz-Subterrânea-Gigante, sapo, imp etc. |
| Inimigo comum médio | 170–230 px | 384×384 px | Galho-Vivo, soldado, alma etc. |
| Inimigo tanque/elite | 280–340 px | 512×512 px | Cascudo Apodrecido, colosso, cavaleiro oco |
| Chefão monstro | 380–520 px | 768×768 px | Guardião da Floresta: cerca de 460 px |
| Chefão humano | 260–300 px | 512×512 px | Mais alto que os heróis |
| Lúcifer humano | 300 px | 512×512 px | Postura real, capa longa |
| Lúcifer demônio | 560–640 px | 1024×1024 px | Rompe a escala; asas abertas |

- Desenhar sempre em **2× o tamanho final** e reduzir na exportação, para preservar o traço manual.
- **Pivô:** centro da base dos pés (0,5 × 1,0), igual para todos os personagens terrestres; voadores usam o centro do corpo.
- Margem de segurança de 16 px dentro do canvas para rastros de golpe não cortarem; golpes largos usam canvas estendido próprio.
- Personagens olham para a direita por padrão; o jogo espelha para a esquerda. Armas, capas e cabelos devem funcionar espelhados (sem texto ou símbolos assimétricos importantes).
- Formato final: PNG com transparência, agrupado em atlas (ver seção 5).

### 2.2 Animações dos heróis

Quadros desenhados à mão (frame a frame), com poses-chave fortes e intervalos irregulares típicos de animação tradicional. FPS indica a velocidade de reprodução, não desenhos únicos obrigatórios em todos os quadros.

| Ação | Quadros | FPS | Loop | Observações |
|---|---|---|---|---|
| Idle | 8–12 | 8 | Sim | Respiração, capa e aura tremulando |
| Andar | 8 | 10 | Sim | Passos curtos, arma baixa |
| Correr | 8 | 14 | Sim | Inclinação do corpo, capa ao vento |
| Pular (subida/queda) | 4 + 4 | 12 | Não | Pose de subida, ápice e queda separados |
| Esquiva (dodge) | 8 | 18 | Não | Rastro de aura; invencibilidade visual clara |
| Dano (hurt) | 4 | 14 | Não | Recuo e flash branco rápido |
| Morte | 16–20 | 10 | Não | Queda dramática; aura se apaga |
| Neutro 1 (corte) | 6 | 18 | Não | Antecipação curta, impacto forte |
| Neutro 2 (corte inverso) | 6 | 18 | Não | Encadeia sem pausa |
| Neutro 3 (corte final) | 8 | 16 | Não | Maior arco e rastro de aura |
| Cima (lançador) | 8 | 16 | Não | Sobe com o herói; prepara combo aéreo |
| Frente (investida) | 8 | 18 | Não | Deslocamento rápido com rastro |
| Baixo (esmagamento) | 10 | 14 | Não | Peso no impacto; poeira e rachadura no chão |
| Slot 1 (corte giratório) | 12 | 18 | Não | Giro completo, anel de aura |
| Slot 2 (investida aprimorada) | 12 | 18 | Não | Mais distância e rastro denso |
| Slot 3 (golpe elemental) | 12–16 | 16 | Não | Varia por herói; projétil/área na cor da aura |
| Slot 4 (Ultimate) | 24–32 | 14 | Não | Animação exclusiva, tela escurece, aura explode |

Regras de animação de combate:

- Todo golpe tem **antecipação, impacto e recuperação** legíveis; o quadro de impacto é o mais exagerado (smear pintado à mão é bem-vindo).
- O rastro do golpe é desenhado como mancha de pincel na cor da aura, em camada separada, para o agente de programação poder ligar/desligar e ajustar opacidade.
- Hit-stop, tremida de tela e flash de impacto são efeitos de código; a arte entrega as poses e os rastros.
- Cada herói tem silhueta de golpe própria: Alaric corta em arcos longos, Roderick alterna os dois machados, Morgana usa chicote e magia, Calenor alterna espada e arco, Borin esmaga com peso.

### 2.3 Animações de inimigos e chefões

| Categoria | Ações mínimas | Quadros por ação |
|---|---|---|
| Inimigo comum | Idle, mover, atacar, dano, morte | 6–10 |
| Inimigo com ataque especial | + especial e invocação/suporte quando houver | 10–14 |
| Chefão monstro | Idle, 3–4 ataques, invocação, transição de fase, dano, morte | 12–24 |
| Chefão humano | Idle, combo de arma, magia, invocação, Ultimate, dano, morte | 12–28 |
| Lúcifer humano | Idle real, combo de espada, magia negra, teleporte, invocação | 14–24 |
| Transição de Lúcifer | Transformação cinematográfica | 40 |
| Lúcifer demônio | Idle alado, garra, chuva de fogo negro, voo, Ultimate, morte | 16–32 |

---

## 3. Assets da fatia vertical (Estágio 1, fases 1–10)

Escopo fechado: floresta densa gótica, Alaric jogável, os 9 lacaios comuns do Estágio 1 e o Guardião da Floresta. Nada além disso entra na primeira entrega.

### 3.1 Alaric (herói jogável)

- Concept sheet final: frente, perfil, costas, detalhes da espada longa, capa preta, túnica escura e cabelo branco longo.
- Todas as animações da tabela 2.2, com rastro vermelho em camada separada.
- Retrato para HUD e seleção de herói (busto pintado, fundo transparente).
- Ícone da aura vermelha e moldura de retrato.

### 3.2 Inimigos comuns do Estágio 1 (7 tipos)

| Inimigo | Papel | Altura | Animações |
|---|---|---|---|
| Galho-Vivo | Corpo a corpo | 170 px | Idle, correr, mordida, salto, dano, morte em folhas |
| Sapo-Gigante Venenoso | À distância | 110 px | Voo, mergulho, cuspe venenoso, dano, morte |
| Névoa-Espectral | Rápido | 200 px | Idle tremulante, avanço rápido, garra, teleporte curto, dano, morte em fumaça |
| Cascudo Apodrecido | Tanque | 320 px | Idle pesado, andar, pancada, arremesso de lama, dano, morte derretendo |
| Inseto-Carne | Controlador | 210 px | Flutuar, névoa que reduz visão/velocidade, toque gelado, dano, dissipar |
| Raiz-Subterrânea | Explosivo | 120 px | Saltos, inflar, explosão de veneno, dano, morte |
| Inseto-Carne da Árvore Morta | Suporte | 220 px | Idle ritual, cura de aliados, raízes que prendem, dano, morte |

Cada inimigo entrega: concept aprovado, sprite sheet completa, retrato pequeno para bestiário e efeitos próprios (veneno, névoa, raízes, lama) em camadas separadas.

### 3.3 Cenários em parallax — floresta densa

Camadas pintadas à mão, do fundo para a frente:

1. **Céu e lua** — céu violeta escuro, lua cheia com halo pintado, nuvens rasgadas.
2. **Montanhas e copas distantes** — silhuetas azuladas, névoa entre camadas.
3. **Floresta média** — troncos retorcidos, galhos como garras, vitrais naturais de luz.
4. **Plano de jogo** — chão de terra e raízes, plataformas de galhos e pedra, troncos jogáveis.
5. **Primeiro plano** — galhos, folhas e cipós desfocados nas bordas, passando rápido.
6. **Atmosfera** — névoa baixa animada, partículas de pólen/folhas, raios de lua.

Peças modulares reutilizáveis (kit da floresta): 6 troncos, 4 plataformas de galho, 3 pedras/ruínas, 4 arbustos, 3 cipós, 2 pontes de raiz, portão de saída da fase, checkpoint (lanterna de pedra), arena do chefão com clareira e raízes gigantes.

Variações por fase: as fases 1–10 reutilizam o kit mudando paleta de luz (entardecer, noite, lua de sangue na fase 10), densidade de névoa e elementos de primeiro plano. Nenhuma fase exige cenário único desenhado do zero.

### 3.4 Chefão da fatia vertical e referência futura

**Guardião da Floresta (fase 10):** corpo de galhos retorcidos e casca grossa, olhos verde-escuros brilhantes, cerca de 460 px. Animações: idle balançando com o vento (12 quadros), pancada de galho (12), erupção de raízes (18, com marcação no chão), pisada com onda de choque (16), investida de cipós (14), invocação de lobos (16), dano (6) e morte em desintegração de folhas (30). Efeitos separados: raízes, onda de choque, folhas e marcações de perigo no chão.

**Referência para o futuro (fora da fatia vertical):** os demais 15 chefões seguem a tabela 2.3; Lúcifer tem arte própria nas duas formas — humano elegante de capa e espada, demônio alado gigante — com a transformação de 40 quadros como peça cinematográfica central do fim do jogo.

### 3.5 Efeitos (VFX) da fatia vertical

- Rastros de golpe do Alaric (vermelho) para neutro, cima, frente, baixo e Slots 1–4.
- Projétil vermelho do Slot 3 e explosão do Ultimate.
- Impactos: faíscas pintadas, respingo de seiva/sangue estilizado, poeira e folhas.
- Marcações de perigo no chão (raízes do Guardião, explosão do sapo) em vermelho translúcido com borda tremulante.
- Poções de cura e purificação (ícone e brilho), coleta de aura (orbes vermelhos), checkpoint acendendo.
- Transições: tela escurecendo no Ultimate, vinheta de dano do jogador, flash de morte de inimigo.

---

## 4. UI/UX — telas e comportamento responsivo

### 4.1 Princípios

- Interface desenhada à mão como o resto do jogo: molduras de ferro retorcido, pergaminho escuro, ícones pintados. Nada de retângulos limpos de aplicativo.
- Fonte principal gótica legível (títulos) e fonte simples de alta leitura (números e textos longos), com contorno escuro em todo texto sobre o jogo.
- Cor de destaque da interface = cor da aura do herói selecionado.
- Tudo funciona com teclado/gamepad no PC e toque no mobile, com foco de navegação sempre visível.

### 4.2 Telas especificadas

**HUD de combate**
- Canto superior esquerdo: retrato do herói, barra de vida (vermelho sangue) e barra de aura (cor do herói), com moldura gótica.
- Contador de combo à direita, grande e pintado, que pulsa a cada marco (10, 25, 50 acertos) e some após a janela de combo.
- Ícones dos Slots 1–4 no canto inferior direito (PC) mostrando recarga com véu escuro descendo; no mobile, esses ícones são os próprios botões de toque.
- Barra de vida do chefão na parte inferior central, com nome em fonte gótica e marcas das fases de vida.
- Indicador de poções junto ao retrato, com quantidade.

**Seleção de herói**
- Cinco heróis em arco sobre fundo de catedral escura, cada um com sua aura acendendo ao ser focado.
- Painel lateral com atributos (ataque, velocidade, alcance, defesa), arma, magia e combo característico.
- Herói bloqueado aparece como silhueta com cadeado de ferro e a condição de desbloqueio.

**Mapa de fases**
- Cinco estágios como regiões pintadas de um mapa antigo; fases como pontos de luz ligados por caminhos.
- Fase concluída: chama acesa; fase de chefão: caveira; fase atual: pulso de aura; fase bloqueada: névoa.
- Ao focar uma fase: nome, chefão (se houver), melhor combo e recompensas.

**Preparação de slots**
- Quatro molduras grandes (Slots 1–4) e grade de golpes desbloqueados do herói, cada um com ícone pintado, nome, custo de aura e descrição curta.
- Arrastar e soltar no mobile; selecionar e confirmar no PC/gamepad.
- Prévia animada do golpe ao focar o ícone.

**Menus**
- Menu principal: logo Blood Song pintado, opções em pergaminho (Continuar, Novo Jogo, Seleção de Herói, Mapa, Opções, Sair).
- Pausa: retomar, preparação de slots, opções, voltar ao mapa.
- Opções: volume, tamanho dos botões de toque, remapear controles, redução de flashes, vibração, idioma.
- Morte: tela escura com a aura se apagando, opções de voltar ao checkpoint ou ao mapa.
- Vitória de fase: recompensas, combo máximo, tempo e próximo passo.

### 4.3 Botões de toque (mobile)

- Lado esquerdo: direcional virtual (mover, cima, baixo) em cruz pintada, semitransparente.
- Lado direito: botão grande de ataque, pulo, esquiva e os Slots 1–4 em arco ao redor do ataque.
- Tamanho mínimo de toque: 64×64 px em tela de 1080p, com área de toque maior que o desenho.
- Botões configuráveis: tamanho (pequeno/médio/grande), opacidade e posição espelhada para canhotos.
- Botões só aparecem no mobile ou quando o toque é usado; no PC com teclado/gamepad, o HUD mostra apenas os ícones de recarga.

### 4.4 Comportamento responsivo

- Base de desenho 1920×1080; a interface escala proporcionalmente e respeita as **áreas seguras** (notch, bordas arredondadas) com margem mínima de 48 px.
- Em telas mais largas que 16:9, o cenário preenche as laterais e o HUD permanece ancorado nos cantos seguros.
- Em telas mais estreitas (mobile em retrato não é suportado; o jogo pede paisagem com tela de aviso pintada), o HUD reduz retrato e contador, mas nunca abaixo do tamanho mínimo de leitura: texto mínimo de 20 px em 1080p.
- Nenhum elemento importante fica a menos de 48 px das bordas; barras e botões nunca sobrepõem a área central de combate.

---

## 5. Pipeline de produção e otimização

### 5.1 Etapas de produção de cada asset

1. **Concept** — desenho à mão aprovado pela silhueta e pela paleta do estágio.
2. **Folha de modelo** — frente/perfil/costas, proporções, cores finais e detalhes que não podem mudar.
3. **Poses-chave** — as poses extremas de cada animação, revisadas antes de intercalar.
4. **Animação** — quadros intermediários desenhados à mão, teste em loop a 60 fps do jogo.
5. **Limpeza e cor** — contorno final, pintura, luz de recorte e aura em camada separada.
6. **Exportação** — PNG transparente em 2×, redução para o tamanho de jogo, entrada no atlas.
7. **Integração no Umbra25D** — importação, pivô conferido, animação montada e testada na fase.
8. **Revisão em jogo** — legibilidade contra o fundo, tamanho real na tela do PC e do celular, ajuste de contraste se preciso.

### 5.2 Nomenclatura de arquivos

Padrão: `categoria_personagem_acao_versao.png`, tudo em minúsculas, sem acentos.

Exemplos:

- `heroi_libras_idle_v01.png`
- `heroi_libras_neutro3_v02.png`
- `heroi_libras_ultimate_v01.png`
- `inimigo_e1_lobo_raizes_mordida_v01.png`
- `chefao_e1_guardiao_floresta_raizes_v01.png`
- `cenario_e1_floresta_camada3_troncos_v01.png`
- `efeito_aura_vermelha_projetil_v01.png`
- `ui_hud_barra_vida_v01.png`
- `ui_botao_toque_ataque_v01.png`

Pastas do projeto:

```text
blood-song/assets/
  heroes/libras/  principe/  morgana/  elfa/  anao_guerreiro/
  enemies/estagio1/ ... estagio5/
  bosses/  (inclui lucifer_humano/ e lucifer_demonio/)
  stages/estagio1/ ... estagio5/
  vfx/auras/  impactos/  ambiente/
  ui/hud/  menus/  icones/  retratos/  fonts/
  audio/music/  sfx/  ui/
```

### 5.3 Otimização para PC e mobile

- **Atlas de textura** por grupo (herói, inimigos do estágio, chefão, cenário, UI), no máximo 2048×2048 px por atlas para compatibilidade mobile.
- Sprites exportados no tamanho de jogo (a versão 2× fica só no arquivo-fonte); PC usa a mesma arte com filtro de qualidade maior.
- Orçamento por fase: até 6 camadas de parallax, partículas de ambiente limitadas a 150 simultâneas no mobile, efeitos de aura com no máximo 40 partículas por golpe.
- Cenários em peças modulares reutilizadas; nada de fundo único gigante por fase.
- Compressão de textura sem perda visível do traço (testar sempre o contorno de nanquim após comprimir).
- Meta: 60 fps em celular intermediário e em PC modesto, com a mesma arte nos dois.

### 5.4 Critérios de aceite da arte

- Silhueta reconhecível em preto puro, em tamanho real de jogo.
- Herói sempre legível contra qualquer fundo do estágio (luz de recorte funcionando).
- Animações de golpe com antecipação, impacto e recuperação claros a 60 fps.
- Aura na cor certa, rastro pintado e Ultimate visualmente maior que qualquer outro golpe.
- UI legível em 1080p e em celular, botões de toque com pelo menos 64 px e áreas seguras respeitadas.
- Arquivos nomeados no padrão, nos atlas corretos e sem margem cortando rastros.

---

## 6. Próximos passos

1. Aprovar o concept sheet final do Alaric e do Guardião da Floresta neste guia de estilo, pois eles travam o padrão de todos os outros personagens.
2. Produzir o pacote mínimo jogável: animações completas do Alaric, Galho-Vivo, kit modular da floresta e HUD — o suficiente para testar o combate da fatia vertical.
3. Com o combate validado, completar os outros 8 lacaios do Estágio 1, a arena do Guardião e as telas de seleção, mapa e preparação de slots.
