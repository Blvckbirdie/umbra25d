# Blood Song no Umbra25D — reconciliação do pacote

Decisão do Alexsandro em 2026-12-24: "Blood Song vai rodar no Umbra25D, reconcilia o pacote para ele". Godot 4 deixa de ser motor-alvo. Fluxo oficial: Alexsandro dita → Muses/agentes produzem conceitos/linguagem em pacote e prompts detalhados → Google Antigravity constrói sobre o repo existente → Muses validam o retorno.

## Índice
1. `01-mapa-migra-muda-morre.md` — o que migra, muda e morre do pacote Godot.
2. `02-prompts-antigravity-umbra25d.md` — 13 prompts (00 bootstrap no repo + fatia vertical fases 1–10) no modelo padrão.
3. `03-pipeline-dados-umbra25d.md` + `ferramentas/csv_para_umbra.py` — CSV fonte editável → JSON de tuning; protótipo testado.
4. `04-lacuna-mobile.md` — opções e recomendação (E preparar já + A adiar + B Android primeiro), sem decidir pelo Alexsandro.
5. `05-checklist-aceite-antigravity.md` — build, ctest ≥7.625 checks, benchmarks, CI 5/5, bloqueantes e roteiro de conferência.

## O que permanece
O jogo: 151 fases, 16 chefões (Lúcifer na 151), 5 heróis, fatia vertical 1–10, valores canônicos (combo 1,6 s; Guardião 65/35% Lobos fase B ≤2/≤4; Slots 6 s/0, 8 s/0, 10 s/15 aura, Ultimate 100), arte gótica à mão, narrativa, CSV como fonte, protocolo dono/revisor.

## O que morre
Godot/GDScript, `.tscn`/`.tres`/`project.godot`/Autoloads/Input Map, `csv_para_tres.py` como destino, prompt 00 antigo, árvores de pastas disputadas. Mobile/toque suspensos até decisão (motor v1.1.0: Linux/Windows).

## Lacunas estruturais a confirmar no repositório
Mobile; animação 2D flipbook (dossiê cita sprite multi-camada e glTF+LBS+baker); texto/menus/diálogos/localização (só HudRenderer/`vk_hud`); sintaxe `.uscene`; schema/chaves do TuningHotReloader; extensibilidade do Combat2D para direcionais/Slots/aura/combo; boss 3 fases + invocação. Nenhuma API foi inventada além do dossiê — o prompt 00 manda inventariar o código real antes de implementar.

## Pendências do Alexsandro
Fusão da história (Drácula = Soberano fase 150? filho=Libras, amigo=Príncipe, Mary/Salem, destino de Drácula); mobile (no lançamento? Android primeiro? aparelho de referência?); onde a camada de jogo vive na árvore do Umbra25D; fusão dos dois dialetos de CSV; quem opera o Antigravity e com que acesso ao repo privado.
