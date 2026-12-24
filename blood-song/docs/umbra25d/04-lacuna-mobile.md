# Blood Song no Umbra25D — Lacuna mobile: opções, impacto e recomendação

**Data:** 2026-12-24 · **Decisão de base (Alexsandro, 2026-12-24):** Blood Song roda no
Umbra25D; o pacote Godot 4 é reconciliado para ele. Este documento trata só da lacuna
mobile. **Não decide pelo Alexsandro** — recomenda, com fundamento, e lista as perguntas
que são dele (§7).

**Fontes:** dossiê técnico do Umbra25D v1.1.0 (`~/workspace/user/files/umbra25d_dossie_tecnico.pdf`,
main commit `413127e`); pacote atual em `agentes-m/` (sobretudo `03-validacao-qa-cruzado.md`);
entregáveis compartilhados 01–05 (entrada semântica no 02 §5, botões de toque/responsivo/orçamentos
no 04 §4–§5). Nenhuma API do motor além do dossiê é assumida aqui; onde o dossiê não diz,
está marcado **[verificar no repo]**.

---

## 1. O fato e a meta

| | Umbra25D v1.1.0 (dossiê) | Meta do Blood Song (pacote) |
|---|---|---|
| Plataformas | Linux x86_64 (`.tar.gz` 1,16 MB) e Windows x64 (`.zip` 894 KB). Nada além disso | PC **+ mobile** |
| Janela/entrada | GLFW3: teclado, gamepad, mouse, Ctrl+S, `VkSurfaceKHR`; `HeadlessWindow` determinístico | Teclado/gamepad no PC; **botões de toque configuráveis** no mobile; gamepad Bluetooth citado no pacote |
| Render | Vulkan 1.3 (Dynamic Rendering, swapchain, 5 passes SPIR-V incl. `vk_hud`, 21 shaders GLSL 4.60) + `SoftwareRefBackend` | Base 1920×1080 responsiva, áreas seguras, 60 fps |
| Áudio | Backends ALSA (Linux), WinMM (Windows), NullCapture; WAV/Ogg | Som no aparelho, mixagem em alto-falante de celular e fone (03 §3.4) |
| Build | CMake 3.28+ + Ninja, presets `debug`, `debug-asan`, `profile`, `release`; GCC 13.3 / Clang 18+libc++ / MSVC x64 | Builds instaláveis e publicáveis em lojas mobile |
| Ferramentas | `umbra_game`, `umbra_editor_cli`, `umbra_baker`, `umbra_sandbox`, `umbra_bench`, `umbra_tests`; hot-reload `.so`/`.dll` (C-ABI) | Fatia vertical fases 1–10 primeiro |
| Testes | 7.625 checks via ctest, 0 falhas/warnings; CI GitHub Actions 5/5 | Aceite da fatia com aparelho mobile real (03 §3.2) — **conflita com o estado atual do motor** |

**Leitura:** a lacuna não é "exportar para celular". É uma camada de plataforma inteira que
hoje não existe: janela/ciclo de vida mobile, toque multitouch, superfície de render mobile,
backend de áudio mobile, caminhos de save/config no aparelho, empacotamento/assinatura de
loja. O núcleo (ECS, física 120 Hz determinística, combate, cena `.uscene`, save `.usave`
CRC32, assets PNG/glTF/Tiled) é C++23 portável em princípio — mas "em princípio" só vira
fato com um build mobile rodando. Até lá, qualquer promessa de mobile é hipótese.

O que joga a favor: o motor já separa `umbra::platform` (Window/Headless), `umbra::rhi`
(Vulkan + backend de referência por software) e `umbra::audio` (backends por SO) — ou seja,
já existem costuras onde um backend mobile entraria sem reescrever gameplay. O editor é
biblioteca isolada (`UMBRA_WITH_EDITOR=OFF` compila runtime sem editor, provado no CI), o que
permite um runtime mobile enxuto. Isso reduz o custo do port; não o elimina.

## 2. O que falta, item a item

1. **Camada de plataforma mobile** — criação de janela/superfície, orientação (paisagem
   forçada + tela de aviso em retrato, 04 §4.4), suspender/retomar (ligação, notificação,
   troca de app), perda e recriação de superfície de render, redimensionamento.
   GLFW3 desktop não cobre isso; é código novo atrás da costura `umbra::platform`.
2. **Entrada por toque** — multitouch simultâneo (mover + atacar + pular ao mesmo tempo é o
   caso normal num hack and slash), identificação/rastreio de cada dedo, botões virtuais
   configuráveis (tamanho pequeno/médio/grande, opacidade, espelhado p/ canhotos — 04 §4.3),
   área de toque maior que o desenho, mínimo 64×64 px em 1080p. Hoje a entrada é
   teclado/gamepad/mouse; toque não existe nem como evento.
3. **Render mobile** — Vulkan existe no Android, mas versão/recursos variam por aparelho/GPU;
   o motor pede Vulkan 1.3 com Dynamic Rendering e SPIR-V 1.6 **[verificar no repo quais
   recursos são obrigatórios vs. opcionais]**. No iOS não há Vulkan nativo: o caminho é
   Metal direto ou camada de tradução (MoltenVK). GPUs mobile são tile-based e sensíveis a
   overdraw/passes — os 5 passes + Bloom + HDR precisam de orçamento próprio no aparelho,
   não extrapolação do desktop. O benchmark de render do dossiê é 960×540 em llvmpipe
   (software, 101–150 ms): **não diz nada sobre GPU real, desktop ou mobile**.
4. **Áudio mobile** — ALSA/WinMM não existem no celular; precisa backend novo atrás de
   `umbra::audio`, mais comportamento em interrupção (chamada/pausa) e rota (alto-falante/fone).
5. **Arquivos e save** — onde `.usave`, configurações (remapeamento, botões de toque,
   acessibilidade) e assets vivem no aparelho; escrita atômica; o que sobrevive a
   atualização do app. O formato `.usave` com CRC32 é portável; o caminho, não.
6. **Performance sustentada** — 60 fps no PC não implica 60 fps por 10 minutos num celular
   intermediário (térmica, bateria, largura de banda de memória). Os orçamentos do pacote
   (atlas ≤2048×2048, ≤150 partículas de ambiente e ≤40 por golpe no mobile, 6 camadas de
   parallax — 04 §5.3) nasceram para isso e continuam válidos.
7. **Empacotamento e lojas** — pacote instalável, assinatura, ícones/splash, permissões,
   classificação etária, contas de desenvolvedor, processo de revisão. Nada disso existe
   hoje; é trabalho de release, não de motor, mas entra no caminho crítico do lançamento.
8. **Gamepad Bluetooth no mobile** — citado no pacote; depende da camada de plataforma de
   cada SO. Se for requisito de lançamento, entra no escopo do port; se for "depois", sai.
   **[decisão do Alexsandro]**
9. **Hot-reload e ferramentas** — `.so`/`.dll` recarregável e `umbra_editor_cli`/`umbra_baker`
   são ferramentas de desktop e devem continuar lá. No mobile, o jogo roda sem editor e sem
   hot-reload (runtime isolado já suportado). Nenhuma decisão de gameplay pode depender de
   hot-reload em tempo de execução no aparelho.

## 3. Impacto no desenho atual

### 3.1 Entrada
O desenho do pacote já está certo e sobrevive à troca de motor: **ações semânticas**
(`move_left/right`, `aim_up/down`, `jump`, `attack`, `dodge`, `slot_1…4`, `pause`,
`confirm/cancel` — 02 §5), direção do golpe lida no instante do `attack`, dispositivo ativo
detectado (teclado/gamepad/toque) controlando o que o HUD mostra. No Umbra25D isso vira:
gameplay lê ações, nunca teclas/dedos; teclado, gamepad e toque são três produtores da mesma
ação. Se a fatia vertical nascer lendo GLFW direto no gameplay, o port mobile vira cirurgia;
se nascer semântica, vira um produtor novo. **Este é o item mais barato agora e mais caro depois.**
Detalhe de sensação: toque tem latência e oclusão (o dedo cobre o botão); jump buffer
(100 ms) e coyote time (83 ms) do motor ajudam, mas só playtest em aparelho valida.

### 3.2 Resolução e HUD
Base 1920×1080 responsiva, margem mínima de 48 px, áreas seguras (notch/bordas), texto
mínimo 20 px em 1080p, retrato pede paisagem (04 §4.4). Celulares são mais largos que 16:9
(≈19,5:9 e além): o cenário preenche as laterais e o HUD ancora nos cantos seguros — já é a
regra do 04. O que muda no Umbra25D: quem calcula escala/âncora/área segura é o `HudRenderer`
e a camada de plataforma, não cada tela. Testar em 16:9, ~19,5:9 e uma proporção estreita
desde a fatia, mesmo só no PC (janela redimensionável simula a geometria; não simula o dedo
nem a área segura real).

### 3.3 Performance
A simulação é determinística a 120 Hz e desacoplada do render — bom para mobile (lógica
estável mesmo se o render oscilar). Os benchmarks do dossiê (Release -O3+LTO) mostram folga
de CPU no desktop: Core 100 mil ECS+hash+arena P99 2,774 ms (orçamento ≤4,000 ms), combate
1.000 inimigos+512 faíscas P99 0,159 ms sem heap no hot path, skinning 20 personagens
P99 1,268 ms. Isso sugere que CPU de gameplay não é o gargalo provável; **GPU mobile
(passes, Bloom, overdraw de parallax/sprites grandes) e térmica são**. Sem aparelho de
referência nomeado (lacuna L-09 do 03, pendência P-06), "60 fps mobile" não é verificável —
vale para qualquer opção abaixo.

### 3.4 Lojas e lançamento
PC primeiro não exige loja nenhuma (`.tar.gz`/`.zip` já são o formato de release do motor).
Mobile exige conta, assinatura, revisão e política de conteúdo de cada loja — custo e prazo
fora do controle da equipe. Se o lançamento for simultâneo PC+mobile, a loja vira caminho
crítico; se for PC primeiro, o mobile pode amadurecer sem travar a fatia. Classificação
etária/monetização/lojas-alvo já eram lacuna L-12 do 03 e seguem sem decisão.

## 4. Opções

Esforço é relativo (P/M/G/GG) porque a velocidade real do Antigravity neste motor ainda não
foi medida e o gargalo provável é teste em aparelho, não digitação de código. Nenhuma opção
dispensa aparelho real para validar.

### Opção A — Adiar o mobile para depois da fatia vertical (PC primeiro)
Fatia 1–10 completa e validada em Linux/Windows; port mobile como marco seguinte, com o
jogo já provado.
- **Prós:** fatia não espera camada de plataforma nova; gameplay/arte/balanceamento validados
  antes de gastar em port; decisão mobile tomada com dados (o jogo presta? roda leve?).
- **Contras:** risco de descobrir tarde que algo do desenho não cabe no celular (toque,
  performance, HUD) e refazer; promessa "PC+mobile" fica aberta por mais tempo; critério de
  aceite atual da fatia (03 §3.2: 60 fps em mobile real) precisa ser reescrito.
- **Esforço agora:** P (só preparar, §6). **Risco:** médio — controlado se §6 for cumprido,
  alto se a fatia nascer acoplada ao desktop.

### Opção B — Android primeiro (Vulkan/NDK), iOS depois ou nunca
Port para Android reaproveitando o backend Vulkan/SPIR-V existente; camada de plataforma e
áudio novos; iOS fora do primeiro lançamento mobile.
- **Prós:** maior reuso do motor atual (Vulkan é nativo no Android); um SO de cada vez;
  prova toque/performance/loja com metade do custo de "mobile completo".
- **Contras:** fragmentação de aparelhos/GPUs e de versão de Vulkan — exige aparelho de
  referência e piso mínimo de suporte definidos; público iOS fica de fora até segunda decisão.
- **Esforço:** G. **Risco:** médio (técnico conhecido, validação em aparelho é o gargalo).

### Opção C — Android + iOS juntos (Vulkan/NDK + Metal ou MoltenVK)
Os dois ports em paralelo, lançamento mobile simultâneo nas duas lojas.
- **Prós:** cobertura total de uma vez; nenhuma plataforma vira "cidadã de segunda classe".
- **Contras:** dois backends de plataforma/áudio/loja ao mesmo tempo; iOS exige caminho de
  render que o motor não tem (Metal direto = segundo backend de RHI; MoltenVK = dependência
  de tradução a validar contra os recursos Vulkan 1.3 que o motor usa **[verificar no repo]**);
  dobra a superfície de teste antes de o jogo estar provado.
- **Esforço:** GG. **Risco:** alto — é a opção que mais atrasa a fatia vertical.

### Opção D — iOS primeiro
- **Prós:** parque de aparelhos mais homogêneo para testar performance.
- **Contras:** é justamente onde o motor reaproveita menos (sem Vulkan nativo); maior custo
  técnico para o primeiro port; Android continuaria pendente depois.
- **Esforço:** G/GG. **Risco:** alto. Só faz sentido se houver razão de negócio forte
  (público-alvo iOS) — nenhuma registrada até aqui.

### Opção E — Camada de plataforma abstraída já, sem port ainda (preparação)
Não é alternativa a A–D; é o que se faz **agora, em qualquer cenário**: entrada semântica,
HUD ancorado/escalável com áreas seguras, orçamentos mobile de arte/partículas, save/config
portáveis, nada de gameplay lendo GLFW/mouse/hover/caminho de desktop, qualidade gráfica em
níveis. Detalhado em §6.
- **Prós:** mantém todas as portas abertas por custo pequeno; melhora até o PC (remapeamento,
  resoluções variadas).
- **Contras:** exige disciplina de revisão — abstração sem teste mobile pode vazar
  (mitigação: simular geometria/toque no PC e revisar cada entrega contra §6).
- **Esforço:** P/M, distribuído na fatia. **Risco:** baixo.

### Sub-opção a avaliar dentro de B/C — trocar GLFW3 por biblioteca multiplataforma
Substituir a camada de janela/entrada desktop por uma biblioteca que também cubra mobile
(ex.: SDL) em vez de escrever plataforma mobile do zero. **Não é fato do dossiê; é hipótese
a avaliar pelo Antigravity com prova de conceito**, pesando: cobertura real de toque/ciclo de
vida/gamepad Bluetooth, licença, tamanho, e o custo de mexer no que já funciona no desktop
(inclusive `HeadlessWindow` e os 7.625 checks). Sem essa avaliação, não recomendar nem descartar.

## 5. Comparação

| Opção | Esforço | Risco | Atrasa a fatia? | Reuso do motor | Quando faz sentido |
|---|---|---|---|---|---|
| A. Adiar pós-fatia | P agora | Médio (baixo com E) | Não | — | Provar o jogo primeiro |
| B. Android primeiro | G | Médio | Se em paralelo, sim | Alto (Vulkan) | Mobile é requisito, iOS pode esperar |
| C. Android+iOS juntos | GG | Alto | Sim, muito | Médio | Lançamento simultâneo é inegociável |
| D. iOS primeiro | G/GG | Alto | Sim | Baixo | Razão de negócio iOS específica |
| E. Abstrair já | P/M | Baixo | Não | — | Sempre; combina com A ou B |

## 6. Recomendação (fundamentada, sem decidir pelo Alexsandro)

**E agora + A como sequência, com B como primeiro port quando o mobile entrar** — ou seja:
preparar a abstração durante a fatia vertical no PC, fechar e validar a fatia 1–10 em
Linux/Windows, e então fazer o port Android (Vulkan) como marco próprio, deixando iOS para
uma decisão posterior informada pelo custo real do Android.

Fundamentos: (1) a fatia vertical existe para provar gameplay antes de escala — gastar o
primeiro esforço numa camada de plataforma nova inverte essa lógica; (2) o Android é onde o
Umbra25D reaproveita mais (Vulkan/SPIR-V já são o caminho do motor), enquanto o iOS exige o
backend que o motor não tem; (3) o risco clássico de adiar (desenho incompatível com celular)
é mitigável barato agora com E, porque o pacote já desenhou entrada semântica, botões de
toque e orçamentos mobile — falta só não regredir isso na implementação; (4) loja/revisão
mobile fora do caminho crítico da fatia.

**O que mudaria a recomendação:** se mobile simultâneo ao PC for condição de lançamento
(negócio, não técnica), a sequência vira E + B em paralelo à fatia, aceitando o atraso; se o
público-alvo for majoritariamente iOS, D/C voltam à mesa. Essas são decisões do Alexsandro (§7).

Consequência imediata se A for aceita: o critério bloqueante "60 fps em aparelho mobile real"
do 03 §3.2 sai do aceite da fatia e vira critério do marco mobile; no lugar, entram os itens
de preparação do §6 abaixo como bloqueantes da fatia. Sem essa troca registrada, o aceite da
fatia fica impossível de cumprir com o motor atual.

## 7. O que preparar já na fatia vertical (não fechar portas)

Bloqueantes de preparação — verificáveis na entrega do Antigravity (ver checklist 05):

- [ ] Gameplay lê **só ações semânticas** (lista do 02 §5); nenhum código de gameplay lê
      GLFW, tecla, mouse ou coordenada de dedo diretamente. Direção do golpe lida no instante
      do `attack`, igual nos três dispositivos.
- [ ] Botões de toque existem como **layout configurável em dados** (posição/tamanho/opacidade/
      espelhado), mesmo que na fatia só sejam exercitados por simulação com mouse no PC;
      mínimo 64×64 px em 1080p, área de toque > desenho, Slots 1–4 são os próprios botões.
- [ ] HUD ancorado em cantos seguros, margem ≥48 px, escala proporcional a partir de
      1920×1080; testado em 16:9, ~19,5:9 e proporção estreita; retrato mostra aviso de
      paisagem; nenhum elemento essencial sob a área central de combate nem dependente de hover.
- [ ] Orçamentos mobile do 04 §5.3 valendo já no PC: atlas ≤2048×2048, ≤150 partículas de
      ambiente, ≤40 por golpe, ≤6 camadas de parallax, arte no tamanho de jogo.
- [ ] Níveis de qualidade gráfica previstos (o que desliga/reduz primeiro: Bloom, partículas,
      resolução interna) — mesmo que a fatia só use o nível alto no PC.
- [ ] Save `.usave` versionado e configurações (remapeamento, toque, acessibilidade) em
      formato portável, escrita atômica, sem caminho de desktop hardcoded no gameplay.
- [ ] Pausa por perda de foco/suspensão tratada como evento de plataforma desde já
      (alt-tab no PC exercita o mesmo caminho que uma ligação no celular).
- [ ] Áudio só atrás da abstração `umbra::audio`; nenhum gameplay chama ALSA/WinMM.
- [ ] Runtime sem editor e sem hot-reload é o caminho normal de jogo (`UMBRA_WITH_EDITOR=OFF`
      continua compilando e passando nos testes).
- [ ] Aparelho mobile de referência e piso mínimo (SO/GPU/Vulkan) **nomeados** antes do marco
      mobile começar — sem isso, "60 fps mobile" segue inverificável (L-09/P-06).

Fora da fatia, mas registrar desde já: spike técnico mobile com prazo fechado (build vazio
rodando em aparelho real: janela, toque, um sprite, som, suspender/retomar) como primeiro
passo do marco B, com critério de sucesso/fracasso escrito antes de começar.

## 8. Perguntas para o Alexsandro

1. Mobile é requisito do **lançamento** ou pode vir depois do PC? (decide A vs. B em paralelo)
2. Se mobile entrar: **Android primeiro** serve, ou iOS é obrigatório junto?
3. Existe aparelho de referência disponível para teste (modelo/SO)? Sem aparelho real, nenhum
   port é validável.
4. Gamepad Bluetooth no mobile é requisito ou enfeite posterior?
5. Contas de loja (Google Play / App Store) existem ou entram no plano? Monetização e
   classificação etária (L-12) seguem em aberto e afetam conteúdo desde já.
