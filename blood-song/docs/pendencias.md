# Blood Song — pendências e divergências

## Decisões do Alexsandro em aberto

1. Época/geografia: Londres séc. V (Alaric), Rússia (Roderick) e Salem no
   continente americano (Morgana) convivem num mundo próprio sem cronologia
   real, ou há explicação de tempos/lugares diferentes?
2. Roderick perdeu o pai por causa de Drácula? É assim que ele conhece a
   verdade que conta ao Alaric?
3. Salem da Morgana é o reino das bruxas? É a mesma Salem de onde Mary fugiu?
   (Na história, Salem e Mary eram sugestões do Alexsandro; as fichas fixam
   Morgana Salem, mas não fecham isso.)
4. Calenor Silvanthir é a elfa arqueira da história ("serena") ou um elfo?
5. Calenor e Borin entram na jornada no caminho (como na história) ou cada
   herói vira jogável no seu estágio?
6. O que são as cinco Auras e os fragmentos da Blood Song na história do
   filho de Drácula? Qual o destino de Drácula na fase 150 (morre, redimido
   ao saber do filho, sacrifica-se contra Lúcifer)? Por que Alaric é mais
   forte que o pai (sangue vampírico + ciência da mãe)?
7. Fusão narrativa: a proposta (história do Alexsandro como espinha dorsal,
   Blood Song/fragmentos/auras como mecanismo, Drácula = chefão da 150,
   Lúcifer na 151) foi em grande parte confirmada pelas fichas, mas o
   mecanismo das auras/fragmentos continua sem decisão.
8. Mobile: entra no lançamento ou depois da fatia vertical? Android primeiro?
   Aparelho de referência? (Recomendação registrada: preparar já + port
   pós-fatia + Android/Vulkan primeiro; spike Android no Marco 0.)
9. Quem opera o Antigravity, com que acesso ao repo privado do motor, e onde
   a camada de jogo vive na árvore do Umbra25D.
10. Avaliar o protótipo HTML de combate (sensação de combate) — retorno vira
    parâmetro oficial.

## A confirmar no repositório do motor (prompt 00)

16 itens inventariados em `docs/umbra25d/`, 8 bloqueantes para a fatia
vertical. Os principais: animação 2D flipbook não citada no dossiê (ameaça a
arte à mão); texto/menus/diálogos/localização não descritos; sintaxe
`.uscene`; schema do TuningHotReloader; extensibilidade do Combat2D para
direcionais/Slots/aura/combo; chefão em fases + invocação; plataforma mobile
inexistente. Nenhuma API foi inventada além do dossiê.

## Divergências entre fontes (a mais recente vence)

- **CSV em `dados/` ainda usam nomes/IDs antigos** (libras, principe, elfa,
  anao_guerreiro, lobo_de_raizes, corvo_do_pantano etc.), fraqueza a fogo do
  Guardião e cenas `.tscn` — tudo supersedido pelas fichas, pelo mapa único
  de lacaios e pelo Umbra25D. Os números herdados são ponto de partida, não
  cânone. Falta migrar os CSV para os IDs novos e fundir os dois dialetos de
  CSV existentes (canônico `esquemas.py` × pacote compartilhado).
- **`docs/historia.md`** mantém a seção "Mapeamento (a confirmar)" e "Em
  aberto" da versão original; mapeamento Alaric/Roderick já confirmado
  (ver `decisoes.md`), o resto segue em aberto acima.
- **`docs/umbra25d/00–05`** foram escritos antes das fichas: citam "Lobos" na
  invocação do Guardião, filho=Libras/amigo=Príncipe como pendência e
  prompts com "Libras jogável" (prompt 03). Valem as fichas + mapa único
  (`06-reconciliacao-fichas.md`) e os docs 01–05 atualizados.
- **`docs/agentes-m/`** é anterior à decisão Umbra25D (parte mira Godot:
  `.tres`, `csv_para_tres.py`). Mantido como histórico de processo/QA; onde
  divergir, valem `docs/umbra25d/` e docs 01–05.
- **Datas nos cabeçalhos dos docs 01–05** dizem 2026-12-23 para fichas e
  decisão Umbra25D; ambas são de 2026-12-24 (ver `decisoes.md`).
- Chefões das fases 100/110/130/140 têm mecânica incompatível com as fichas
  novas e precisam de ficha nova; 80/90/120 precisam de revisão
  (`06-reconciliacao-fichas.md` §3). Estágios 2–5 ganharam elenco nomeado
  pelas fichas: 36 fichas de lacaios a criar.
