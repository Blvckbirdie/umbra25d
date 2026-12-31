# Ferramentas Conectadas via GitHub (`third_party/`)

Este documento registra as **10 bibliotecas/ferramentas de código aberto** conectadas ao repositório `Umbra25D` como submódulos Git fixados em `third_party/`.

> Nota importante: o `Umbra25D` é um motor próprio em **C++23 / Vulkan 1.3 / SDL3**, **não** um projeto Godot. Por isso, bibliotecas C/C++ standalone compilam e linkam diretamente no CMake, enquanto complementos/apps do **Godot 4** ficam registrados como submódulos de referência e interoperabilidade.

## Resumo e Compatibilidade com Umbra25D (C++23 / Vulkan 1.3)

| # | Ferramenta | Repositório GitHub | Commit / Tag Fixado | Licença | Integração no Umbra25D | Opção CMake |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | **Jolt Physics** | `https://github.com/jrouwe/JoltPhysics` | `294d99a` (`v5.7+`) | MIT | C++17 standalone — **compila, linka e roda** via `JoltPropsWorld` (`JoltBridge.hpp`) | `-DUMBRA_ENABLE_JOLT=ON` |
| 2 | **Terrain 3D** | `https://github.com/TokisanGames/Terrain3D` | `2d1bf62` | MIT | Addon **Godot 4 GDExtension** (`SConstruct` + `godot-cpp`) — **referência/interop** | N/A (submódulo de referência) |
| 3 | **Effekseer** | `https://github.com/effekseer/Effekseer` | `b570008` (tag `1808` / v1.80.8) | MIT | Runtime **core** C++17 — **compila, linka e roda** via `EffekseerVfxBridge` (sem desenho Vulkan ainda; veja nota) | `-DUMBRA_ENABLE_EFFEKSEER=ON` |
| 4 | **Voxel Tools (`godot_voxel`)** | `https://github.com/Zylann/godot_voxel` | `6e52093` | MIT | Módulo/GDExtension **Godot 4** (`SConstruct`/`SCsub`) — **referência/interop** | N/A (submódulo de referência) |
| 5 | **Recast Navigation** | `https://github.com/recastnavigation/recastnavigation` | `b4acaf0` | ZLib | C/C++ standalone (`Recast`, `Detour`, `DetourCrowd`, `DetourTileCache`) — **compila, linka e roda** via `RecastArenaNav` | `-DUMBRA_ENABLE_RECAST=ON` |
| 6 | **Material Maker** | `https://github.com/RodZill4/material-maker` | `bc8ed14` | MIT | App **Godot 4** (`project.godot`) para texturas PBR procedurais — **ferramenta/referência externa** | N/A (submódulo de referência) |
| 7 | **ozz-animation** | `https://github.com/guillaumeblanc/ozz-animation` | `744eb9d` (tag `0.17.0`) | MIT | Runtime C++ standalone (`ozz_base`, `ozz_animation`, `ozz_geometry`) — **compila e linka direto** (compatível com CMake 3.28+) | `-DUMBRA_ENABLE_OZZ=ON` |
| 8 | **meshoptimizer** (+ `gltfpack`) | `https://github.com/zeux/meshoptimizer` | `f098fa6` | MIT | Biblioteca C++ standalone + CLI `gltfpack` para otimização de malhas `.glb`/`.gltf` — **compila e linka direto** | `-DUMBRA_ENABLE_MESHOPT=ON` (`-DUMBRA_BUILD_GLTFPACK=ON`) |
| 9 | **FastNoiseLite** | `https://github.com/Auburn/FastNoiseLite` | `785f37a` | MIT | Header-only C++ (`Cpp/FastNoiseLite.h`) para ruído procedural — **habilita direto** | `-DUMBRA_ENABLE_FASTNOISE=ON` |
| 10 | **raylib** | `https://github.com/raysan5/raylib` | `420168f` | ZLib | Biblioteca C standalone — **compila isolada** (`libraylib.a`), **não** linkada ao `umbra_engine` para evitar conflito com SDL3/Vulkan 1.3 | `-DUMBRA_ENABLE_RAYLIB=ON` |

## Como inicializar todos os 10 submódulos

```bash
git submodule update --init --depth 1 \
  third_party/JoltPhysics \
  third_party/Terrain3D \
  third_party/Effekseer \
  third_party/godot_voxel \
  third_party/recastnavigation \
  third_party/material-maker \
  third_party/ozz-animation \
  third_party/meshoptimizer \
  third_party/FastNoiseLite \
  third_party/raylib
```

## Como compilar as 7 bibliotecas/ferramentas C/C++ standalone

Todas as opções ficam **`OFF` por padrão** em `cmake/ThirdPartyTools.cmake` para manter builds headless, Android NDK e WebAssembly enxutos. Para ativar todas:

```bash
cmake -S . -B build/third-party -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DUMBRA_ENABLE_JOLT=ON \
  -DUMBRA_ENABLE_RECAST=ON \
  -DUMBRA_ENABLE_EFFEKSEER=ON \
  -DUMBRA_ENABLE_OZZ=ON \
  -DUMBRA_ENABLE_MESHOPT=ON \
  -DUMBRA_BUILD_GLTFPACK=ON \
  -DUMBRA_ENABLE_FASTNOISE=ON \
  -DUMBRA_ENABLE_RAYLIB=ON
cmake --build build/third-party --target umbra_upgrade_tests blood_song blood_song_tests gltfpack raylib --parallel
```

Defines exportados automaticamente para o código C++ via `umbra_third_party`:
- `UMBRA_HAS_JOLT` (`0`/`1`)
- `UMBRA_HAS_RECAST` (`0`/`1`)
- `UMBRA_HAS_EFFEKSEER` (`0`/`1`)
- `UMBRA_HAS_OZZ` (`0`/`1`)
- `UMBRA_HAS_MESHOPT` (`0`/`1`)
- `UMBRA_HAS_FASTNOISE` (`0`/`1`)
- `UMBRA_HAS_RAYLIB` (`0`/`1`)

## Pontes ativas no motor e no Blood Song

- **`JoltPropsWorld`** (`include/umbra/physics/JoltBridge.hpp`, `src/physics/JoltBridge.cpp`): mantém intacto o controlador 120 Hz SotN de Alaric e simula até 64 destroços/estilhaços secundários e ondas de choque em `BloodSongRenderer` (fallback cinemático quando `OFF`).
- **`RecastArenaNav`** (`include/umbra/navigation/RecastBridge.hpp`, `src/navigation/RecastBridge.cpp`): gera NavMesh real da arena (`rcHeightfield`/`rcPolyMesh`/`dtNavMesh`/`dtNavMeshQuery`) a cada troca de sala/estágio, com fallback `GridPathfinder2D` quando `OFF`. *(A IA de inimigos do Blood Song ainda não consulta `find_path()`.)*
- **`EffekseerVfxBridge`** (`include/umbra/vfx/EffekseerBridge.hpp`, `src/vfx/EffekseerBridge.cpp`): gerencia o runtime core `Effekseer::Manager` e recebe os disparos das habilidades `Slot 1–4`. *(A renderização GPU de arquivos `.efkefc` exige os submódulos aninhados `LLGI` e `glslang` dentro de `third_party/Effekseer`.)*

## Notas técnicas e limitações

- **`ozz-animation` e CMake 3.28:** o `CMakeLists.txt` raiz de `ozz-animation` 0.17.0 pede CMake 3.30 para samples/ferramentas. `cmake/ThirdPartyTools.cmake` compila diretamente os 27 fontes de runtime (`ozz_base`, `ozz_animation`, `ozz_geometry`) sem alterar o submódulo, funcionando em CMake 3.28+.
- **`EffekseerRendererVulkan`:** para além do runtime core já integrado, inicializar os submódulos aninhados `Dev/Cpp/3rdParty/LLGI` e `Dev/Cpp/3rdParty/glslang` dentro de `third_party/Effekseer`.
- **`raylib`:** compilada como alvo estático separado (`raylib`) para protótipos/estudo, sem linkar em `umbra_engine` para não colidir com símbolos de janela/áudio/gráficos de SDL3 + Vulkan 1.3. Em Linux sem `X11/extensions/Xrandr.h`, `cmake/ThirdPartyTools.cmake` seleciona automaticamente `PLATFORM=Memory` (`GRAPHICS_API_OPENGL_SOFTWARE`); para janela desktop X11/GLFW, instale `libxrandr-dev` e passe `-DPLATFORM=Desktop`.
- **Terrain 3D, Voxel Tools e Material Maker:** dependem diretamente do **Godot Engine 4** (`godot-cpp`, árvore do Godot ou editor Godot 4). Servem como referência algorítmica (clipmaps, transvoxel/marching cubes, grafos PBR) e ferramenta externa de criação de texturas (Material Maker exportando mapas albedo/normal/roughness PNG consumidos pelo Umbra25D).

## Protótipo nativo combinado (`blood_song_3p_proto`)

O executável `apps/blood_song_3p_proto/main.cpp` reúne as 6 bibliotecas C++ linkáveis diretamente no motor `Umbra25D` (Vulkan 1.3 + SDL3):
- `FastNoiseLite`: gera o perfil de terreno, pilares e bioma (Floresta/Cripta) por `--seed <N>`.
- `meshoptimizer`: deduplica e otimiza a malha do terreno/pilares (`444 -> 101` vértices com 2 pilares).
- `Recast/Detour 1.6`: assa os pilares no `NavMesh` e **guia a IA dos inimigos** desviando dos obstáculos.
- `Jolt Physics 5.7`: simula blocos destrutíveis, ondas de choque das skills e estilhaços girando com gravidade.
- `Effekseer 1.80.8 core`: recebe os eventos de disparo das skills de fogo (`Slot 1`).
- `ozz-animation 0.17.0`: runtime esquelético linkado junto aos sprites pintados de Alaric.

## Skills de agente (`third_party/awesome-gamedev-agent-skills`)

- Repositório: `https://github.com/gamedev-skills/awesome-gamedev-agent-skills` (Apache-2.0, commit `87a50af`).
- **83 skills** (`router` + 82 skills em `disciplines`, `genres`, `workflows`, `godot`, `unity`, `unreal`, `web-engines`, `other-engines` e `ebitengine`).
- Registradas **sem duplicação** em `.agents/skills.json` e referenciadas em `AGENTS.md` (carregadas automaticamente por sessões abertas dentro do repositório `umbra25d`).

