# Blood Song — Agente 05: Narrativa, Áudio e Acessibilidade

> **Fichas do autor (2026-12-23):** heróis Alaric von Kreiger, Roderick Arthurion, Morgana Salem, Calenor Silvanthir e Borin Stonefist; 9 lacaios por estágio (45 no total); Drácula na fase 150 e Lúcifer na 151, ambos com duas formas; 2 cenários por estágio. Nomes provisórios e a lista de 35 inimigos ficam supersedidos; os inimigos das fases 1–10 saem dos 9 lacaios do Estágio 1 das fichas, com remapeamento da ordem de ensino após a leitura integral do documento.

> **Decisão travada (2026-12-23):** o Blood Song roda no **Umbra25D Engine v1.1.0** (C++23 + Vulkan 1.3, ECS, Combat2D, EnemyAI, Camera25D, cenas .uscene, baker 3D→2.5D, hot-reload via C-ABI), supersedendo Godot 4/GDScript. Dados do motor são gerados dos CSV; a lacuna mobile entra no Marco 0 como spike Android. Fluxo oficial: Alexsandro dita, as Muses produzem conceitos/linguagem/prompts/dados e validam, o Google Antigravity constrói sobre o Umbra25D.

> **Versão reconciliada (2026-12-23):** ordem de ensino remapeada para a sequência canônica do level design (fases 1–10) e invocação do Guardião corrigida para lobos na fase B. A história do autor (Drácula, Mary, Salem) aguarda decisão do Alexsandro sobre a fusão e ainda não é cânone neste documento.

Documento de produção para auxiliar a M e os agentes das demais frentes. Tudo aqui respeita as decisões fechadas do projeto: hack and slash 2D gótico para PC e mobile, arte em desenho gótico feito à mão, 5 heróis herdeiros das cinco Auras, 5 estágios e 151 fases, 16 chefões — comandantes humanos ao fim de cada estágio e Lúcifer por último, na fase 151, primeiro em forma humana e depois como demônio.

## Premissa central

A **Blood Song** era a canção que selava o Abismo. Cantada uma única vez, há séculos, ela prendeu nas profundezas aquilo que o mundo não podia enfrentar. Quando a canção foi quebrada, seus fragmentos se espalharam pelos cinco estágios — e cada fragmento corrompe a terra onde caiu.

Os cinco heróis são os herdeiros das cinco Auras, as vozes que um dia sustentaram a canção. Cada um carrega uma nota dela no sangue. Juntos, eles podem reunir os fragmentos e cantar a Blood Song de novo. Separados, são apenas cinco pessoas com motivos diferentes para descer.

O que os heróis não sabem — e o jogador descobre aos poucos — é que o **Drácula**, o regente visível do Abismo, não é o autor da queda da canção. Ele é um instrumento. Quem move os fios, quem quebrou a Blood Song e espalhou os fragmentos como iscas, é **Lúcifer**. Cada comandante humano derrotado revela, sem perceber, um fio dessa trama: todos receberam poder de uma voz que nunca viram.

Regra narrativa de ouro: **Lúcifer nunca aparece antes da fase 151.** Antes disso, ele é apenas uma ausência — uma nota errada na música, um nome que os comandantes evitam pronunciar, uma sombra que não combina com o corpo que a projeta.

## Arco narrativo por estágio

### Estágio 1 — Floresta e Pântano (fases 1–30)

- **Tema:** a terra que adoece. A floresta gótica, antes guardiã, apodrece de dentro para fora; o pântano engole o que a floresta já não consegue proteger.
- **Fragmento:** o primeiro fragmento caiu no coração da floresta e transformou seu guardião em fera.
- **Herói em foco:** Alaric, o protagonista, que sente a primeira nota da canção como um chamado físico — a aura vermelha pulsa no ritmo de algo distante.
- **Chefões:** Guardião da Floresta (fase 10), Corpo Apodrecido do Pântano (fase 20) e o **Senhor da Floresta** (fase 30), comandante humano que fez um pacto para "proteger" a floresta e virou seu carcereiro.
- **Revelação:** ao cair, o Senhor da Floresta diz que não escolheu o pacto — a voz escolheu por ele. Primeira menção indireta a Lúcifer.
- **Tom:** melancolia e ferrugem verde. O jogador aprende que o mundo está doente, não apenas infestado.

### Estágio 2 — Miragem e Deserto (fases 31–60)

- **Tema:** a verdade que se dobra. O calor distorce tudo: distâncias, rostos, memórias. O deserto mostra a cada herói aquilo que ele mais quer ver.
- **Fragmento:** enterrado sob as dunas, o fragmento projeta miragens dos desejos de quem se aproxima.
- **Herói em foco:** Roderick, cuja vingança e honra perdida são a isca perfeita para a miragem. Ele vê o reino restaurado — e precisa escolher não ficar.
- **Chefões:** Duplo da Miragem (fase 40), Serpente das Dunas (fase 50) e o **Sultão das Areias** (fase 60), comandante humano, mestre das ilusões, que vende visões aos viajantes em troca de anos de vida.
- **Revelação:** o Vizir admite que suas ilusões mais fortes não são obra dele: "Há um arquiteto por trás do véu. Eu só cobro a entrada."
- **Tom:** beleza cruel, silêncio e luz demais.

### Estágio 3 — Castelo no Deserto (fases 61–90)

- **Tema:** a ordem que virou túmulo. Um castelo militar abandonado, ainda guardado por soldados que não sabem que a guerra acabou — ou que morreram nela.
- **Fragmento:** cravado na sala do trono, o fragmento mantém a guarnição "viva" em repetição eterna de ordens.
- **Herói em foco:** Borin Stonefist, que reconhece nos sentinelas a teimosia de quem nunca recebeu ordem para parar. É o estágio do respeito pelo inimigo.
- **Chefões:** Gárgula do Castelo (fase 70), Sentinela Enferrujado (fase 80) e o **Senhor do Castelo** (fase 90), comandante humano que sustenta o castelo com areia e vontade, curando-se com a própria muralha.
- **Revelação:** o Castelão guarda uma carta de ordens selada que nunca abriu. O selo é uma nota musical invertida — o mesmo sinal que Alaric viu na floresta.
- **Tom:** solenidade e poeira. Honra sem propósito.

### Estágio 4 — Submundo Vulcânico (fases 91–120)

- **Tema:** a fúria que consome. O caminho desce para dentro da terra; tudo aqui queima, inclusive as certezas dos heróis.
- **Fragmento:** no coração da pira, o fragmento alimenta uma chama que nunca apaga e cobra combustível: memórias.
- **Herói em foco:** Morgana, a mais próxima das trevas do grupo. É aqui que os outros percebem que ela sabe mais sobre o Abismo do que jamais contou — e que parte dela teme o que vai encontrar no fundo.
- **Chefões:** Chefe Imp das Brasas (fase 100), Golem de Lava (fase 110) e o **Senhor do Submundo** (fase 120), comandante humano, cavaleiro de armadura queimada que guarda a entrada do núcleo final por dever, não por maldade.
- **Revelação:** o Senhor do Submundo não tenta impedir os heróis por lealdade ao Soberano. Ele tenta poupá-los: "O que espera lá embaixo não é um rei. Reis podem ser mortos."
- **Tom:** pressão, brasa e confissão.

### Estágio 5 — Núcleo do Abismo (fases 121–151)

- **Tema:** a canção por inteiro. Sem céu, sem chão confiável, apenas almas presas e a nota final esperando para ser cantada — ou silenciada para sempre.
- **Fragmento:** o último fragmento está com o Drácula, que o usa como coroa.
- **Herói em foco:** Calenor, a guardiã, cuja aura verde é a única que o Abismo não consegue imitar. É a voz dela que mantém o grupo inteiro quando as outras falham.
- **Chefões:** Anjo Caído (fase 130), Besta Primordial (fase 140), **Drácula** (fase 150) e **Lúcifer** (fase 151).
- **Clímax:** ao derrotar o Soberano e reunir os fragmentos, os heróis começam a cantar a Blood Song — e a canção responde com uma sexta voz. Lúcifer surge em forma humana, elegante e cortês, agradecendo: ele precisava que os herdeiros reunissem os fragmentos, porque só as cinco Auras juntas podiam abrir a porta por dentro. Aos 50% de vida, a cortesia cai e ele assume a forma de demônio.
- **Desfecho:** os heróis não vencem Lúcifer com força, mas completando a canção sem a sexta voz — cada Aura sustenta sua nota mesmo quando ele tenta desafinar o grupo. O selo se refaz, diferente do original: não é mais uma prisão, é um coro. Última imagem: os cinco saindo do Abismo ao amanhecer, e uma nota distante, paciente, que um dia voltará a procurar ouvidos.
- **Tom:** reverência e terror. Poucas palavras; cada uma pesa.

## Texto de abertura do jogo

Exibido em tela de pergaminho escuro, com a música-tema entrando em camadas. Cada bloco surge com o ritmo da leitura; o jogador pode avançar ou pular (ver acessibilidade).

> Antes de haver reis, havia uma canção.
>
> Ela não foi feita para ser ouvida. Foi feita para ser obedecida — pelo mar, pela pedra e por aquilo que dormia sob o mundo.
>
> Chamaram-na de Blood Song, porque só vozes de sangue podiam cantá-la: cinco Auras, cinco herdeiros, cinco notas sustentando o selo do Abismo.
>
> Então, um dia, a canção quebrou.
>
> Ninguém viu a mão que a partiu. Só se viram os fragmentos caindo — na floresta, no deserto, no castelo, no fogo e no fundo de tudo — e a terra adoecendo onde cada um tocou.
>
> Agora as cinco Auras despertaram outra vez.
>
> Reúna os fragmentos. Desça os cinco estágios. E quando a última nota soar...
>
> ...tenha certeza de quem está cantando com você.

## Diálogos curtos — fatia vertical (fases 1–10)

Regras de escrita para estas falas: no máximo duas linhas por balão, linguagem simples e solene, sem gírias modernas. As falas de tutorial são diegéticas sempre que possível — o mundo ensina, não um manual. Todas as falas têm legenda (ver acessibilidade) e podem ser puladas.

### Fase 1 — A floresta que chamou

- **Alaric (intro, sozinho entre as árvores):** "A floresta está respirando errado. E a minha aura... está respondendo."
- **Tutorial de movimento (placa de pedra antiga):** "Quem caminha pela floresta, caminha no ritmo dela." *(ensina mover e pular)*
- **Primeiro Galho-Vivo surge:**
  - Alaric: "Raízes com dentes. Então é assim que a doença se defende."
- **Tutorial de ataque neutro:** "Três cortes. Sem pressa. A espada lembra o caminho." *(ensina a sequência N-N-N)*
- **Fim da fase:** "Isso é só a borda da mata. O coração dela está batendo mais fundo."

### Fase 2 — Cipós e corvos

- **Sapo-Gigante Venenoso aparece pela primeira vez:**
  - Alaric: "Ele não está caçando. Está avisando alguém."
- **Tutorial de investida (frente):** "Distância é só um problema de decisão." *(ensina → + ataque)*
- **Fim da fase:** "Os corvos voam sempre na mesma direção. Vou seguir o medo deles."

### Fase 3 — A clareira dos espinhos

- **Tutorial de golpe para cima (lançador):** "O que voa, cai. Basta acertar o tempo." *(ensina ↑ + ataque)*
- **Névoa-Espectral surge:**
  - Alaric: "Você já foi alguém. Eu sinto a nota que restou de você."
- **Fim da fase:** "Cada criatura aqui carrega um pedaço da mesma dor."

### Fase 4 — Lama e veneno

- **Tutorial de esmagamento (baixo):** "O chão também é uma arma, se você souber cair." *(ensina ↓ + ataque)*
- **Raiz-Subterrânea surge:**
  - Alaric: "Veneno na lama. A floresta aprendeu a morder de longe."
- **Fim da fase:** "A floresta está tentando me prender aqui. Sinal de que estou perto."

### Fase 5 — Névoa que respira

- **Som distante, quase uma nota musical. Alaric para:**
  - Alaric: "Ouviu isso? Não é vento. É a canção. Um fragmento dela."
- **Tutorial de aura e Slot 1:** "A aura vermelha não é raiva. É memória. E memória, quando solta, corta."
- **Inseto-Carne surge; a visão encurta:**
  - Alaric: "A névoa não esconde o caminho. Ela esconde o que vem por ele."
- **Fim da fase:** "O fragmento está chamando. E alguma coisa está chamando de volta."

### Fase 6 — O druida corrompido

- **Tutorial de Slot 2 (investida aprimorada):** "A mesma decisão de antes, com a aura empurrando junto."
- **Inseto-Carne da Árvore Morta surge, fortalecendo os outros inimigos:**
  - Alaric: "Você cuidava desta floresta. O que ela fez com você... ou o que fizeram com ela?"
- **Inseto-Carne da Árvore Morta (sussurro, única fala dele):** "Ele prometeu que ela nunca morreria..."
- **Alaric (após a luta):** "Ele. Sempre um 'ele' que ninguém nomeia."

### Fase 7 — O peso da lama

- **Cascudo Apodrecido bloqueia a passagem:**
  - Alaric: "Você é grande, lento e está no meu caminho. Dois desses problemas são seus."
- **Tutorial de Slot 3 (projétil de aura):** "Nem toda luta se vence de perto."
- **Fim da fase:** "A lama guarda pegadas antigas. Alguém passou por aqui antes de mim — e não voltou."

### Fase 8 — A canção vermelha

- **Tutorial de Slot 4 (Ultimate), barra de aura cheia:**
  - Alaric: "Quando as cinco notas se lembram uma da outra, nem a floresta segura."
- **Fim da fase:** "A aura inteira numa nota só. Que o Guardião esteja ouvindo."

### Fase 9 — A prova das raízes

- **Nenhuma mecânica nova; combinações completas.**
- **Fim da fase, diante de uma muralha de raízes vivas:**
  - Alaric: "O Guardião está do outro lado. Consigo ouvir o coração dele — grande, velho e doente."

### Fase 10 — Guardião da Floresta (chefão)

**Antes da luta:**

- *A arena é uma clareira circular. O Guardião se ergue: galhos retorcidos, casca grossa, olhos verde-escuros brilhantes.*
- **Guardião da Floresta (voz grave, lenta, como madeira rangendo):** "PEQUENA NOTA VERMELHA... A FLORESTA NÃO QUER SER CURADA. ELA QUER SER OUVIDA."
- **Alaric:** "Então me escuta, velho guardião. Eu vim buscar o fragmento — e te libertar dele."
- **Guardião:** "LIBERTAR... FOI O QUE ELE DISSE TAMBÉM."

**Durante a luta (falas curtas por gatilho):**

- *Ao invocar os lobos (fase B, 65–35% de vida):* "FILHOS DA MATA, SEGUREM O INTRUSO."
- *Ao usar erupção de raízes:* "A TERRA LEMBRA DE VOCÊ. ELA VAI TE PRENDER."
- *Ao cair para 50% de vida:* "A CANÇÃO... EU OUVIA A CANÇÃO... ANTES DA DOR."
- *Ao cair para 25% de vida:* "NÃO DEIXE ELE CANTAR COM VOCÊ..."

**Depois da luta:**

- *O Guardião desaba em folhas. Um fragmento luminoso flutua do tronco.*
- **Guardião (voz quase humana):** "Obrigado... pequena nota. O Senhor da Floresta... ele fez o pacto para nos salvar. Salve-o também... se ainda houver alguém lá dentro."
- **Alaric (pegando o fragmento):** "Um fragmento. Faltam quatro estágios — e um Senhor para enfrentar na fase 30."
- **Alaric (olhando para o pântano ao longe):** "E seja quem for esse 'ele'... já sabe que eu estou vindo."

## Fichas de voz e personalidade dos 5 heróis

Guia para todas as falas futuras: cada herói tem ritmo, vocabulário e silêncios próprios. Se uma fala pode ser dita por qualquer um, ela está errada.

### Alaric — aura vermelha, protagonista

- **Personalidade:** sério, calmo, inabalável. Eixo do grupo; fala pouco e cada frase é uma decisão.
- **Voz:** frases curtas, imagens de ritmo, música e espada. Nunca grita; a intensidade vem da pausa antes de falar.
- **Evita:** piadas, explicações longas, demonstrar medo em voz alta (ele o reconhece em silêncio).
- **Exemplo:** "Não preciso vencer rápido. Preciso não desafinar."
- **Relação com a canção:** ouve os fragmentos como chamado físico; é quem mais teme a sexta voz.

### Roderick — aura azul, ofensivo físico

- **Personalidade:** firme e orgulhoso, raiva contida, movido por vingança e honra perdida.
- **Voz:** formal sem ser arcaica, frases de comando, vocabulário de corte e de guerra. Ironia seca quando ferido no orgulho.
- **Evita:** pedir ajuda diretamente; admitir saudade do reino (ele a disfarça de dever).
- **Exemplo:** "Um príncipe sem reino ainda é um príncipe. Um covarde, não."
- **Relação com a canção:** a nota dele é a mais instável; a miragem do Estágio 2 quase o prende.

### Morgana — aura roxa, bruxa de alcance

- **Personalidade:** misteriosa e calculista, olhar penetrante, fala pouco e controla o espaço — inclusive o das conversas.
- **Voz:** frases precisas, quase clínicas, com imagens de véu, fio e sombra. Responde perguntas com perguntas quando quer esconder algo.
- **Evita:** revelar o que sabe sobre o Abismo; sentimentalismo; pressa.
- **Exemplo:** "Você pergunta o que há no fundo. Pergunte antes se quer continuar sendo quem pergunta."
- **Relação com a canção:** conhece a sexta voz melhor do que admite; o Estágio 4 é o acerto de contas dela.

### Calenor — aura verde, guardiã mística

- **Personalidade:** calma, alerta, protetora. A mais antiga em espírito; trata os outros como um bosque trata as árvores jovens.
- **Voz:** serena, imagens da natureza sem cair no clichê, frases que soam como conselho e aviso ao mesmo tempo.
- **Evita:** levantar a voz; julgar depressa; falar do próprio passado.
- **Exemplo:** "A floresta não odeia você, Alaric. Ela só esqueceu como se ama."
- **Relação com a canção:** a nota dela é a que o Abismo não imita; no Estágio 5, é ela quem mantém o coro inteiro.

### Borin Stonefist — aura amarela, tanque

- **Personalidade:** teimoso, resistente, direto. Poucas palavras, todas com peso de martelo.
- **Voz:** frases curtas e concretas, vocabulário de pedra, forja e cerveja (com moderação). Humor seco e raro — quando aparece, é para aliviar o grupo, não a si mesmo.
- **Evita:** discursos, metáforas elaboradas, recuar de uma posição que assumiu.
- **Exemplo:** "Pode vir. Eu sou a parede que aprendeu a andar."
- **Relação com a canção:** sente a nota no peito como um tambor; desconfia de qualquer coisa que não possa ser segurada com as mãos.

## Plano de áudio

### Direção musical geral

- **Identidade:** a Blood Song é o tema central e aparece em fragmentos. Cada estágio usa um instrumento ou timbre "doente" da mesma melodia; conforme os fragmentos são reunidos, o tema ganha camadas e fica mais inteiro. Na fase 151, o tema toca completo — com uma sexta voz dissonante por baixo.
- **Formato:** loops perfeitos por área, com camadas que entram em combate (sistema de intensidade em 3 níveis: exploração, combate, chefão). Transições suaves, sem corte seco.
- **Referência de timbre:** cordas graves, coro sussurrado, percussão de madeira e pedra, sinos desafinados. Nada de orquestra heroica limpa: é gótico feito à mão também no som.

### Temas por estágio

| Estágio | Tema | Instrumentação e clima |
|---|---|---|
| 1 — Floresta e Pântano | "A Mata que Respira" | Violoncelo solo sobre madeira rangendo, gotas, coro distante e desafinado. Lento, úmido, melancólico. |
| 2 — Miragem e Deserto | "O Véu do Meio-Dia" | Alaúde e flauta com eco longo, percussão de areia, notas que parecem vir de dois lugares ao mesmo tempo. |
| 3 — Castelo no Deserto | "Ordens Antigas" | Tambores militares abafados, metais gastos, um sino que marca um compasso que ninguém mais segue. |
| 4 — Submundo Vulcânico | "A Pira" | Percussão pesada, cordas em tremolo, respiração de fole e coro grave. Pressão constante, sem descanso. |
| 5 — Núcleo do Abismo | "A Sexta Voz" | O tema da Blood Song quase completo, mas com uma voz a mais cantando um semitom fora. Silêncios longos entre as frases. |

### Temas de chefões

- **Chefões monstros (fases 10, 20, 40, 50, 70, 80, 100, 110, 130, 140):** variação agressiva do tema do estágio, com o timbre característico da criatura (madeira quebrando para o Guardião, vidro de areia para o Duplo da Miragem, metal enferrujado para o Sentinela etc.).
- **Comandantes humanos (fases 30, 60, 90, 120, 150):** tema próprio de cada um, mais melódico e trágico — são pessoas, não monstros. Um instrumento solo carrega a melodia de cada comandante (espada e cordas para o Senhor da Floresta, cajado e sinos para o Vizir, tambor e metais para o Castelão, órgão de fole para o Senhor do Submundo, coro completo para o Soberano).
- **Lúcifer, forma humana (fase 151, primeira metade):** silêncio quase total. Um piano ou cravo elegante tocando a Blood Song "correta demais" — perfeita, sem alma. É o som mais assustador do jogo.
- **Lúcifer, forma demônio (fase 151, segunda metade):** o tema completo com a sexta voz dominando, coro em massa e percussão de guerra. Quando os heróis retomam o coro no desfecho, a sexta voz é expulsa da mixagem em tempo real.

### Lista de efeitos sonoros

**Combate — heróis:**

- Cortes neutros 1, 2 e 3 (cada um mais agudo, para o jogador ouvir o combo subindo)
- Lançador (↑): corte ascendente com sopro de aura
- Investida (→): deslocamento de ar + impacto
- Esmagamento (↓): impacto grave no chão, com eco curto
- Esquiva: tecido e vento, sem som de "teleporte"
- Slots 1–4 por herói, com a cor da aura no timbre (vermelho grave e quente, azul cristalino, roxo denso e sussurrado, verde orgânico, amarelo metálico e pesado)
- Ultimate (Slot 4): impacto maior + uma nota da Blood Song na voz do herói
- Dano recebido, morte do herói, coleta de fragmento (nota pura da canção)

**Combate — inimigos e chefões:**

- Grunhidos e ataques por arquétipo (corpo a corpo, distância, voador, tanque, controlador, explosivo, suporte), reutilizáveis com variação de pitch por estágio
- Telegrafias sonoras dos chefões: cada ataque grande tem um som de aviso distinto, para o jogador reagir também pelo ouvido
- Morte de inimigo comum, morte de chefão, transição de fase de vida de chefão

**Interface:**

- Navegação de menu, confirmar, cancelar, selecionar herói (nota da aura do herói)
- Início e fim de combo, contador de acertos subindo de tom
- Barra de aura cheia (sino curto), poção usada, checkpoint ativado, fase concluída, fragmento obtido

**Ambiente (loops por estágio):**

- Floresta: vento nas copas, madeira rangendo, pássaros distantes que calam quando há inimigos perto
- Pântano: bolhas, água parada, insetos, sapos ao longe
- Deserto: vento com areia, silêncio entre rajadas
- Castelo: pedra, correntes, vento em corredores, bandeiras batendo
- Vulcânico: lava borbulhando, rocha estalando, fumaça
- Abismo: quase nada — sussurros muito baixos e uma nota sustentada que muda conforme a fase

### Direção de mixagem

- **Prioridade:** telegrafias de chefão e feedback de combate acima de tudo; música nunca mascara um aviso sonoro de ataque.
- **Ducking:** a música abaixa automaticamente durante diálogos e durante o Ultimate.
- **Espacialização:** sons posicionados em estéreo conforme a posição na tela (importante no mobile com fones e no PC).
- **Faixa dinâmica:** cuidado com picos no mobile (alto-falante pequeno) — testar a mixagem em alto-falante de celular, fone e caixa de som de PC.
- **Volumes separados:** música, efeitos, vozes/ambiente e interface com controles independentes nas opções, salvos por perfil.

## Acessibilidade e localização

### Acessibilidade

- **Legendas sempre disponíveis:** todos os diálogos e falas de chefões com legenda ligada por padrão, nome de quem fala e cor associada à aura do herói. Sons importantes de gameplay (telegrafia de chefão, fragmento próximo) podem ter indicação visual opcional na tela.
- **Tamanho de texto:** três tamanhos de legenda e de interface (padrão, grande, extragrande), testados em tela de celular pequena e em TV/monitor. Nenhum texto essencial apenas em imagem.
- **Redução de flashes e movimento:** opção para reduzir ou desligar flashes de tela, tremor de câmera, efeitos de véu/escuridão dos chefões e partículas intensas. Essencial para os golpes de aura e para a fase 151.
- **Remapeamento completo:** teclado, gamepad e botões de toque do mobile remapeáveis, com tamanho e posição dos botões de toque ajustáveis e opção para canhotos.
- **Assistências de gameplay:** janela de combo ajustável, opção de ataque contínuo ao segurar o botão, mira assistida leve para projéteis (Slot 3) no mobile e níveis de dificuldade Normal e Pesadelo já previstos, sem travar conteúdo narrativo atrás da dificuldade.
- **Contraste e cor:** nenhuma informação transmitida só por cor — as auras também têm forma, ícone e som próprios. Modo de alto contraste para HUD e indicadores de perigo no chão.
- **Pausar e pular:** diálogos e cenas pausáveis e puláveis, com resumo do que foi pulado disponível no diário de história do menu.

### Localização

- **Idioma inicial:** português brasileiro (pt-BR), com todos os textos escritos originalmente nele — diálogos, interface, descrições de itens e nomes de fases.
- **Preparação técnica desde já:** nenhum texto fixo em código ou em imagem; todas as strings em arquivos de localização com chaves, suporte a acentos e a textos até 40% mais longos sem quebrar o layout (importante para alemão e russo no futuro) e fontes com cobertura latina completa.
- **Nomes próprios:** nomes de heróis, chefões e lugares mantidos sem tradução na maioria dos idiomas, com glossário oficial para os tradutores (ex.: "Blood Song" não se traduz; "Guardião da Floresta" se traduz).
- **Ordem sugerida de idiomas futuros:** inglês, espanhol, depois os demais conforme a recepção. Dublagem, se um dia houver, começa por pt-BR e inglês; até lá, o jogo funciona com texto e sons de voz curtos (grunhidos, esforço, risos) que não precisam de tradução.
- **Cuidados culturais:** Lúcifer e o imaginário gótico são tratados como fantasia sombria, sem referência a religiões reais; manter essa linha nas traduções e na classificação etária de cada região.

## Próximos passos mais importantes

1. **Validar os diálogos das fases 1–10 no protótipo jogável** — ritmo de leitura, tamanho dos balões no mobile e se as falas de tutorial ensinam sem interromper o combate; ajustar antes de escrever as fases 11–30.
2. **Produzir a identidade sonora da fatia vertical** — tema do Estágio 1, tema do Guardião da Floresta e o kit de efeitos de combate do Alaric, já com mixagem testada em celular e PC, pois é esse som que vai guiar todos os outros estágios.
3. **Fechar o glossário e o arquivo de strings em pt-BR desde a fatia vertical** — diálogos, interface e nomes em chaves de localização, com legendas e tamanhos de texto funcionando, para que acessibilidade e tradução futura não virem retrabalho.
