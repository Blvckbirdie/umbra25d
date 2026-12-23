# Umbra25D Engine (C++23 + Vulkan 1.3)

[![Umbra25D CI](https://github.com/Blvckbirdie/umbra25d/actions/workflows/ci.yml/badge.svg)](https://github.com/Blvckbirdie/umbra25d/actions/workflows/ci.yml)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](https://en.cppreference.com/w/cpp/23)
[![Vulkan 1.3](https://img.shields.io/badge/Vulkan-1.3%20SPIR--V-AC162C?logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

**Umbra25D** é um motor de jogos **2D/2.5D de alta performance em C++23**, projetado para ação *dark fantasy* com estética inspirada em *Shadow Hunter: Lost World* (silhuetas metálicas com *Fresnel Rim Light*, iluminação dinâmica, cortes luminosos HDR com *Bloom* e *ACES Tonemapping*) e física/gravidade 2D calibradas no estilo **Castlevania: Symphony of the Night (SoTN)**.

![Render Vulkan 1.3 — Showcase Híbrido 3D glTF ao Vivo vs Sprite 2.5D Baked](docs/images/vulkan_hybrid_3d.png)

---

## Destaques Técnicos

- **Núcleo Data-Oriented em C++23:**
  - `umbra::ecs`: **Sparse-Set paginado + SoA** com alinhamento 64B, gerações 32-bit (`20b id | 12b gen`) e iteração contígua sobre o menor conjunto.
  - `umbra::mem`: **`FrameArena` double-buffered** (`O(1)` bump alloc, **0 alocações heap no hot path**) e **`PoolAllocator<T>`**.
  - `umbra::jobs`: **Job System multithread** com `JobCounter` atômico (64B-aligned) e `parallel_for` cooperativo sem deadlock.
  - `umbra::profiler`: scopes RAII em nanossegundos, estatísticas `P50/P95/P99/Max` e exportação **Chrome Trace (`trace.json`)**.
- **Física 2D Estilo *Castlevania: SoTN* (120 Hz Determinístico) & Áudio Lock-Free:**
  - Gravidade assimétrica (`g_up = -36 m/s²`, *apex hang* `0.75×`, `g_down = -52 m/s²`), corte de pulo variável (`0.45×`), *coyote time* (83 ms), *jump buffer* (100 ms), **Backdash estilo Alucard** com *i-frames* (100 ms), *hitstop*, plataformas *one-way* (*drop-through*), rampas até 50°, **Swept AABB CCD** e `SpatialHashGrid` CSR zero-alloc.
  - Mixer de áudio posicional 2D (`umbra::audio`) via fila **SPSC lock-free** com panning *constant-power* e atenuação por distância.
- **Combate 2.5D, IA Data-Oriented & Câmera Dinâmica:**
  - `umbra::combat`: *frame data* 120 Hz, combo de 3 golpes (`Light1 → Light2 → HeavyFinisher`) + `AirSlash`, cancelamento por backdash e **Perfect Dodge** via *i-frames*.
  - `umbra::gameplay`: IA (`ShadowStalker` e `ArmoredWarden` com ataques telegrafados), `Camera25D` com *look-ahead* e *trauma shake* e `SparkParticlePool` SoA.
- **Pipeline de Personagens 3D (`glTF 2.0` + LBS Skinning + Baker 3D→2.5D):**
  - Carregador/exportador **glTF 2.0 / GLB zero-deps** (`KHR_materials_emissive_strength`, `skins`, `animations`).
  - `SkinnedAnimator` zero-alloc com `Quat::slerp`, *cross-fade* e extração de sockets 3D de armas.
  - **`umbra_baker`**: gera *sprite sheets* multi-camada (`Albedo`, `Normal Map 3D`, `DRMO [Depth/Roughness/Metallic/AO]`, `Emissive HDR`) + `sockets.json` com *supersampling* 2×2.
- **Renderização Nativa Vulkan 1.3 Dynamic Rendering + 19 Shaders SPIR-V:**
  - Compilação automática em build-time via `glslangValidator -V --target-env vulkan1.3` + validação `spirv-val`.
  - **`VulkanBackend` 1.3 real** (`dynamicRendering`, `synchronization2`, `HDR RGBA16F`, `D32_SFLOAT`, Bloom + ACES Tonemap) + fallback automático **`SoftwareRefBackend`** zero-deps para CI/headless.
- **Editor Isolado (`umbra_editor`) & Formato `.uscene`:**
  - Biblioteca separada controlada por `UMBRA_WITH_EDITOR=ON|OFF` (zero acoplamento com o runtime), com pilha **Undo/Redo**, seleção espacial, *snap-to-grid*, `LookDevRig` orbital e `umbra_editor_cli`.

---

## Galeria (Renders Reais do Motor em Vulkan 1.3)

| Chefe *Ashen Sovereign* + HUD SoTN + Minimapa (`umbra_game`) | Editor Overlay Nativo sobre Vulkan 1.3 (`umbra_editor_cli`) |
| :---: | :---: |
| ![Boss Fight + HUD SoTN em Vulkan 1.3](docs/images/v100_boss_hud_vulkan.png) | ![EditorOverlay nativo em Vulkan 1.3](docs/images/v100_editor_overlay_vulkan.png) |

| Vertical Slice de Combate (Vulkan 1.3) | Showcase 3D glTF vs Sprite 2.5D *Baked* (Vulkan 1.3) |
| :---: | :---: |
| ![Combate 2.5D em Vulkan 1.3](docs/images/vulkan_combat_frame.png) | ![Preview 3D vs 2.5D em Vulkan 1.3](docs/images/vulkan_hybrid_3d.png) |

**Atlas Multi-Camada 6-Frame (`HeavySlash`) gerado pelo `umbra_baker` (Albedo / Normal 3D / DRMO / Emissive):**

![Atlas 4 canais gerado pelo umbra_baker](docs/images/baked_hunter_channels.png)

---

## Benchmarks & QA Medidos (Release `-O3 + LTO`, GCC 13.3 & Clang 18/`libc++`)

| Workload | P50 (ms) | P95 (ms) | P99 (ms) |
| :--- | ---: | ---: | ---: |
| **Core (100.000 ECS + 10.000 SpatialHash + 10.000 FrameArena)** | **2,033** | **2,330** | **2,774** |
| **Combate & Gameplay (1.000 Inimigos AI/Combat + 512 Sparks)** | **0,043** | **0,079** | **0,159** |
| **Animação 3D + LBS Skinning (20 personagens / 48.400 verts)** | **0,943** | **1,060** | **1,268** |
| **Suíte de Testes (`ctest` — Linux GCC/Clang/ASan & Windows MSVC)** | **7.625 checks** | **0 falhas** | **0 warnings** |

---

## Como Compilar e Rodar

### Pré-requisitos
- **Ubuntu/Debian:**
  ```bash
  sudo apt-get install g++ cmake ninja-build libvulkan-dev glslang-tools spirv-tools mesa-vulkan-drivers libglfw3-dev libasound2-dev libvorbis-dev
  ```
- **Windows (MSVC 2022 + Ninja):** compila nativamente sem WSL2 usando áudio **WinMM**, `LoadLibrary` hot-reload e Vulkan 1.3 opcional. *(Sem Vulkan/GLFW/Ogg instalados, o motor compila com fallback zero-deps.)*

### Build, Testes e Benchmarks
```bash
# Compilar em Release (-O3 + LTO + compilação automática dos 21 shaders SPIR-V)
cmake --preset release
cmake --build --preset release

# Rodar os 7.625 checks unitários e de integração (Vulkan 1.3, Swapchain, GLFW3, PNG, Tiled, BGM/Ogg & Hot-Reload)
ctest --preset release --output-on-failure

# Rodar macrobenchmarks e gerar umbra_trace.json (chrome://tracing / Perfetto)
./build/release/umbra_bench
```

### Executáveis CLI & Jogo Desktop
```bash
# Abrir o executável jogável nativo (Janela GLFW3 + Vulkan 1.3 Swapchain + HUD vk_hud + BGM Gótica + Áudio ALSA/WinMM)
./build/release/umbra_game

# Rodar uma sala Tiled (.tmj) ou fase de chefe em modo headless (exporta frame Vulkan 1.3 com HUD + áudio .wav)
./build/release/umbra_game --headless --room=2 --frames=120 --backend=vulkan --out-frame=build/game.ppm --out-wav=build/game.wav

# Importar mapa do Tiled (.tmj) no Editor CLI e gerar preview Vulkan 1.3 com EditorOverlay (ou --interactive no desktop)
./build/release/umbra_editor_cli --import-tiled=assets/scenes/sample_tiled_crypt.tmj --validate --backend=vulkan --overlay --render-preview=build/tiled_editor.ppm

# Gerar shadow_hunter.glb, fazer bake 3D->2.5D em 4 canais PNG + sockets.json e showcase híbrido em Vulkan 1.3
./build/release/umbra_baker --generate-sample --png-prefix=build/hunter_sheet --backend=vulkan --showcase-out=build/hybrid.ppm

# Vertical Slice de Combate 2.5D renderizado em Vulkan 1.3 (960x540 PPM)
./build/release/umbra_sandbox --backend=vulkan --out=build/combat.ppm
```

---

## Estrutura do Repositório

```text
umbra25d/
├── CMakeLists.txt & CMakePresets.json   # Build C++23 + Ninja (Linux GCC/Clang & Windows MSVC)
├── cmake/                               # CompilerOptions, Sanitizers, Backends (Vulkan/GLFW3/ALSA/WinMM/Ogg/ImGui), Shaders (SPIR-V)
├── include/umbra/                       # API pública modular (core, math, mem, jobs, ecs, platform, physics, audio, combat, gameplay, game, scripting, art, assets, rhi, scene, editor, profiler)
├── src/                                 # Implementações C++23 (incl. VulkanBackend, VulkanSwapchain + vk_hud, PngCodec, TiledLoader, BgmStreamer)
├── modules/sample_game_module/          # Módulo dinâmico hot-reload (.so / .dll) via UmbraGameModuleAPI
├── shaders/                             # 21 shaders GLSL 4.60 validados para Vulkan 1.3 / SPIR-V
├── assets/scenes/                       # Campanha 3-salas (.uscene) + mapa Tiled de exemplo (sample_tiled_crypt.tmj)
├── apps/                                # umbra_game, umbra_sandbox, umbra_baker, umbra_editor_cli
├── tests/ & benchmarks/                 # 7.625 checks CTest + benchmarks de estresse & Chrome Trace
└── .github/workflows/                   # CI Linux (GCC/Clang/ASan/cppcheck) + Windows MSVC & Releases duplas (.tar.gz + .zip)
```

## Licença

Distribuído sob a licença **MIT**. Veja [LICENSE](LICENSE).
