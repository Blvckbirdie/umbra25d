# Notas de Estudo — Cursos de Desenvolvimento de Jogos (Unity & Godot)

> **Nota de transparência:** este documento sintetiza **exclusivamente** o que foi extraído via páginas oficiais, ementas, descrições e snippets públicos de transcrição dos 9 links enviados (não houve reprodução integral de áudio/vídeo dos links do YouTube).

## 1. Fontes Analisadas

| # | Fonte | Conteúdo / Ementa Principal Extraída |
|---|---|---|
| 1 | [Unity Learn — Game Development Pathway (Unity 6.3)](https://learn.unity.com/pathway/game-development) | 12 missões (iniciante, ~12 semanas): fundamentos 3D (Roll-a-Ball) e 2D, planejamento/GDD + controle de versão, áudio, VFX (Particle System vs VFX Graph), UI responsiva, animação/Animator Controller, shaders/materiais URP/Lit PBR, iluminação (lightmaps, Light Probes, Reflection Probes), iteração do controller e build/publicação. |
| 2 | [Godot Engine — Education](https://godotengine.org/education/) | Licenciamento MIT livre, uso em navegador (Web Editor) sem instalação, política mínima de privacidade e recomendação oficial ao app interativo open-source **GDQuest — Learn GDScript From Zero** (e currículo *Learn 2D Gamedev From Zero with Godot 4*, módulos M1–M14 cobrindo editor, GDScript, `Vector2`, `delta`, grids, loops/dicionários, diálogos, top-down, tower defense e side-scroller). |
| 3 | [Complete FREE Beginner Godot Game Developer Course 2026 (`8QKoUBCwNbo`)](https://www.youtube.com/watch?v=8QKoUBCwNbo) | Fundamentos Godot 4, criação de 3 jogos completos, keyframes/animações em loop com ajuste de velocidade e exportação para PC & mobile (Red Fools Studio / William Carlson). |
| 4 | [Godot 4 Intermediate Game Development Course 2026 (`xJ4J6j53pM4`)](https://www.youtube.com/watch?v=xJ4J6j53pM4) | 3 jogos 2D intermediários: *Idle Tavern Simulator* (geração de pedidos, upgrades, save/load JSON/Resource/ConfigFile, helpers), *Tower Defense* (mana, 6 unidades, `NavigationServer` pathfinding, IA progressiva) e *Procedural Dungeon Mining RPG* (criação de personagem, minas procedurais infinitas, escalonamento, loja e chefes). |
| 5 | [Complete Godot Advanced Course — Free Sample (`Ur-ap5N4ITs`)](https://www.youtube.com/watch?v=Ur-ap5N4ITs) | Arquitetura de reset de estado global (`reset_all_vars` em vitória/derrota/reinício), ementas de RTS com pathfinding/economia/combate, Farming RPG (inventário, ciclo dia/noite, NPCs, save/load) e Open-World Platformer (blocos em grid, crafting, baús, luz 2D radial, streaming de assets). |
| 6 | [Code Monkey — Learn Unity Beginner/Intermediate (`AmGSEH7QcDg`, Kitchen Chaos)](https://www.youtube.com/watch?v=AmGSEH7QcDg) | 43 aulas (~10 h) focadas em código limpo: estilo/nomenclatura, URP/Post Processing (Bloom, Vignette, Color Correction, SSAO, AA), Character Controller + `CapsuleCast` (vs `Rigidbody` para multiplayer), `Lerp` vs `Slerp`, Mecanim State Machine (evitar strings mágicas), Cinemachine, refactor de Input System (teclado/gamepad/touch), **Events**, **Singleton com parcimônia**, **Scriptable Objects** (dados orientados a asset), **Interfaces** (`IKitchenObjectParent`), Herança (`virtual`/`override`), World Canvas, State Machine (`StoveCounter`), música/SFX, menu/loading/pause/limpeza de estáticos, níveis de áudio, **key rebinding**, navegação de menu por controle e polish. |
| 7 | [COMPLETE UNITY COURSE — 3D Game Development (`ldP0c2o1FJI`, Zenva)](https://www.youtube.com/watch?v=ldP0c2o1FJI) | Fundamentos do editor Unity 3D, gizmos de transformação/rotação em graus (`X`/`Y`/`Z`), Inspector e cena 3D. |
| 8 | [COMPLETE COURSE — 2D Game Development in Unity (`_pHfTS06Gj0`)](https://www.youtube.com/watch?v=_pHfTS06Gj0) | Fundamentos de cena, transformações, Inspector e fluxo de criação 2D em Unity. |
| 9 | [The Complete Intermediate Unity 6 Course (`18rWJXfkp8Y`)](https://www.youtube.com/watch?v=18rWJXfkp8Y) | Unity 6 **DOTS/ECS**: `Unity.Mathematics` (`float3`), *Authoring Components* editáveis no Inspector e padrão **Baker** (`Baker<T>`) convertendo dados de cena em entidades/componentes de runtime. |

## 2. Mapeamento Direto para o `Umbra25D`

| Conceito dos Cursos | Equivalente Real Hoje no `Umbra25D` | Oportunidade de Evolução |
|---|---|---|
| **Data-driven assets (`ScriptableObject` / `Resource`)** | CSVs canônicos em `Symphony-of-Blood`, `.uscene` e `MetaSchemas` | Formalizar schema tipado de receitas/itens/inimigos editável no Inspector com validação automática. |
| **Authoring vs Runtime (`DOTS Baker<T>`)** | `EditorDocument` (autorado) separado de `PhysicsWorld2D` / `GameWorld` (runtime 120 Hz) + `Baker3Dto25D` | Expor passo explícito de *bake* de cena `.uscene` para pacote binário otimizado de runtime. |
| **Reset limpo de estado / limpeza de estáticos (`reset_all_vars`, Lecture 39)** | `DesktopSession`, `PlatformContractHarness` (`reset_counters()`) | Garantir checklist de zero estado estático mutável em todas as telas (reinício limpo de campanha/boss). |
| **Eventos desacoplados & interfaces (evitar strings mágicas)** | `SemanticAction` (`enum class` bitmask), `IRenderBackend`, `PlatformRuntime::LifecycleCallback` | Substituir chaves literais restantes por IDs tipados/hash em compile-time nos fluxos de UI/animação. |
| **Audio levels, ducking & menu options (Lecture 40)** | `AudioMixerGraph` (6 buses, ducking, Freeverb 5 presets) + painel ImGui `Audio Mixer & Reverb` | Espelhar sliders de Master/Music/SFX também no menu de opções *in-game* do `Blood Song`. |
| **Key rebinding & navegação de menu por controle (Lectures 41–42)** | `InputBindings` + `kPadSouth..kPadDpadRight` + `VirtualTouchPad` | Adicionar tela de remapeamento persistida no Save v2 e foco completo por D-pad/gamepad em todos os menus. |
| **Pós-processamento, iluminação & VFX (Mission 5/6/9/10, Lecture 6)** | Pipeline de 18 efeitos PBR/HDRI/Rayleigh/Mie/God rays/Bloom/ACES/Motion blur + `GpuParticleSimulator` | Adicionar *Light/Reflection Probes* 2.5D assadas por sala para cenas com múltiplas câmaras internas. |
| **Exportação multiplataforma PC/Mobile/Web** | `build/android-arm64` + `umbra25d-bloodsong-arm64-debug.apk` + `build/web-dist/umbra_web_demo.wasm` + CI `macos-latest` | Conectar pipeline Gradle/NDK completo e WebGPU quando SDL3 Web backend amadurecer. |
| **Pathfinding (`NavigationServer`), inventário, crafting & economia** | `RoomGraph` BFS em `LevelMechanics`, `RpgLoadout` / loja / save v2 em `Blood Song` | Extrair grade/A* genérico para `umbra_engine` reaproveitável em chefes/aliados e futuros gêneros. |

## 3. Boas Práticas Consolidadas (Checklist para Próximas Tarefas)

1. **Separar dados autorados de estado de runtime** (padrão `ScriptableObject` / `Baker<T>`).
2. **Usar `delta` / passo fixo determinístico** (`120 Hz` no `Umbra25D`) e `Slerp` / interpolação angular ao rotacionar vetores direcionais.
3. **Preferir `enum`/IDs tipados em vez de strings mágicas** para animações, ações e eventos.
4. **Refatorar incrementalmente** (protótipo rápido → camada limpa de input/interface/eventos).
5. **Medir com profiler antes de otimizar** (`FrameGraphProfiler` + `VulkanWindowRenderer::gpu_timings()`).
6. **Reset explícito ao reiniciar/sair da cena** e *unsubscribe* seguro de listeners quando o publisher vive mais que o subscriber.
7. **Singletons apenas quando realmente isolados**, mantendo baixo acoplamento entre subsistemas.
