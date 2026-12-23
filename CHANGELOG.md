# Changelog

Todas as mudanças notáveis do projeto **Umbra25D** são documentadas neste arquivo.

O formato segue [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/) e o projeto adota [Versionamento Semântico](https://semver.org/lang/pt-BR/).

## [Unreleased]

## [1.1.0] - 2026-12-23

### Adicionado
- **HUD & Overlay ao Vivo no Vulkan 1.3 Swapchain (`vk_hud.vert/.frag`):** 21 shaders SPIR-V validados + Passe 5 Porter-Duff `SRC_ALPHA` em `VulkanWindowRenderer::render_and_present(scene, &hud, custom_rgba8_overlay)` + `HudRenderer::rasterize_rgba8` e `EditorOverlay::rasterize_rgba8`.
- **Codec PNG Zero-Deps (`umbra::assets::PngCodec`):** encoder/decoder PNG completo (RFC 1950/1951 DEFLATE inflate, 5 filtros de scanline, CRC-32/Adler-32) + `load_multilayer_sprite_png`/`save_multilayer_sprite_png` + flag `--png-prefix` no `umbra_baker`.
- **Importador de Tilemaps Tiled (`.tmj`, `umbra::scene::TiledLoader`):** mesclagem gulosa de tiles em AABBs + camadas de objetos (plataformas, rampas, luzes, inimigos, pilares, spawn), mapa de exemplo `assets/scenes/sample_tiled_crypt.tmj`, suporte automático em `umbra_game --scene=*.tmj` e `umbra_editor_cli --import-tiled`.
- **Editor Desktop Interativo (`umbra_editor_cli --interactive`):** janela GLFW3 + Vulkan 1.3 Swapchain + `EditorOverlay` ao vivo com mouse/teclado (`Z/Y/G/[/]/WASD/L/Del/Ctrl+S`) e detecção opcional `UMBRA_ENABLE_IMGUI`.
- **Streaming de Música BGM (`umbra::audio::BgmStreamer`):** suporte a `.ogg` Vorbis (`UMBRA_ENABLE_OGG`), `.wav`, cross-fade *equal-power* e trilha barroca gótica procedural em Ré menor (`Dm → Bb → Gm → A7`) integrada ao `AudioDevice::attach_bgm`.
- **Portabilidade Nativa Windows / MSVC & Release Dupla:** `_aligned_malloc`, `LoadLibrary`/`UMBRA_MODULE_EXPORT`, backend nativo Windows **WinMM** (`waveOut`), job **`build-and-test-windows` (`windows-latest` MSVC x64)** no CI e empacotamento duplo **Linux `.tar.gz` + Windows `.zip`** no `release.yml`.

## [1.0.0] - 2026-12-23

### Adicionado
- **Scripting C++ Hot-Reload (`umbra::scripting`, Issue `#4`):** API C-ABI estável (`UmbraGameModuleAPI`), `HotReloadModule` via `dlopen` com *shadow-copy* e preservação de arena de estado alinhada a 64B, `RoomScriptEngine` zero-alloc e biblioteca dinâmica real `libumbra_sample_module.so`.
- **Editor Overlay Nativo (`umbra::editor`, Issue `#3`):** `EditorOverlay` isolado em `umbra_editor` (grade, gizmos de plataformas/rampas/luzes/patrulha, painel Inspector, atalhos e gancho condicional Dear ImGui) + flag `--overlay` no `umbra_editor_cli`.
- **Campanha 3-Salas & Sistemas de Jogo (`umbra::game`):** `WorldMap` (`01_cathedral_nave.uscene` → `02_bell_tower.uscene` → `03_throne_of_ash.uscene`), portais com destravamento, *checkpoints*, **Save/Load `.usave` com integridade CRC32 IEEE 802.3**, `GameFlowState` e chefe de 2 fases ***Ashen Sovereign***.
- **HUD & Minimapa Estilo *Castlevania: SoTN* (`umbra::rhi::HudRenderer`):** fonte bitmap 5×7 zero-deps, barra de HP gótica, badges `COMBO`/`DODGE`, barra de chefe multi-fase, banner de eventos e minimapa das 3 salas.
- **Integração Completa no `umbra_game` & QA:** `7.582` checks CTest validados em **GCC 13**, **Clang 18/`libc++`**, **ASan/UBSan** e build isolado **`-DUMBRA_WITH_EDITOR=OFF`**.

## [0.2.0] - 2026-12-23

### Adicionado
- **Janela Desktop & Input Real-Time (`umbra::platform`):** `Window.hpp/.cpp` com `GlfwWindow` (teclado + gamepad com detecção de borda e resize) e fallback determinístico `HeadlessWindow` para CI.
- **Vulkan 1.3 Interactive Swapchain (`umbra::rhi`):** `VulkanWindowRenderer` apresentando diretamente os 4 passes SPIR-V Dynamic Rendering na imagem da Swapchain com recriação automática em resize e helpers puros testáveis.
- **Áudio Real-Time & `.wav` PCM zero-deps (`umbra::audio`):** `WavLoader` (16/24-bit PCM, 32-bit float, downmix mono, reamostragem e gravação `.wav`), `ProceduralSfxFactory` (5 SFX dark-fantasy) e `AudioDevice` lock-free com backend ALSA + fallback `NullCapture`.
- **Executável Jogável Desktop (`umbra_game`):** loop 120 Hz unindo `.uscene`, Shadow Hunter 3D glTF, física SoTN, combate/IA, Swapchain Vulkan 1.3 e áudio real-time (com modo `--headless` exportando PPM + WAV 48 kHz).
- **CI/CD & Governança:** matriz GCC 13 + Clang 18/`libc++` com `ccache`, `libglfw3-dev`/`libasound2-dev`, resumo de benchmarks, `cppcheck`, `release.yml`, `dependabot.yml`, `CODEOWNERS`, templates YAML e `7.503` checks CTest.

## [0.1.0] - 2026-12-22

### Adicionado
- **Núcleo Data-Oriented (C++23):**
  - `umbra::ecs`: ECS baseado em Sparse-Set paginado + SoA (alinhamento 64B, IDs geracionais 32-bit).
  - `umbra::mem`: `FrameArena` *double-buffered* (bump alloc `O(1)`, zero heap allocs no hot path) e `PoolAllocator<T>`.
  - `umbra::jobs`: Job System multithread com `JobCounter` atômico (64B-aligned) e `parallel_for` cooperativo.
  - `umbra::profiler`: scopes RAII em nanossegundos, métricas `P50/P95/P99/Max` e exportação Chrome Trace (`umbra_trace.json`).
- **Física 2D Estilo *Castlevania: SoTN* (120 Hz) & Áudio Lock-Free:**
  - Gravidade assimétrica, *apex hang*, corte de pulo variável, *coyote time*, *jump buffer*, Backdash com *i-frames*, *hitstop*, plataformas *one-way* (*drop-through*), rampas até 50°, Swept AABB CCD e `SpatialHashGrid` CSR zero-alloc.
  - Mixer de áudio posicional 2D (`umbra::audio`) via fila SPSC lock-free com panning *constant-power*.
- **Combate 2.5D, IA Data-Oriented & Câmera Dinâmica:**
  - `umbra::combat`: *frame data* 120 Hz, combo de 3 golpes (`Light1 → Light2 → HeavyFinisher`), `AirSlash`, cancelamento por backdash e *Perfect Dodge*.
  - `umbra::gameplay`: IA (`ShadowStalker`, `ArmoredWarden`), `Camera25D` com *look-ahead* e *trauma shake*, e `SparkParticlePool` SoA.
- **Pipeline 3D (`glTF 2.0` + Skinning + Baker 3D→2.5D):**
  - Loader/exporter **glTF 2.0 / GLB zero-deps** (`src/assets/GltfLoader.cpp`) e `SkinnedAnimator` zero-alloc com LBS e extração de sockets 3D.
  - CLI `umbra_baker` (`apps/baker/main.cpp`) gerando *sprite sheets* multi-camada (`Albedo`, `Normal 3D`, `DRMO`, `Emissive HDR`) + `sockets.json` com supersampling 2×2.
- **Renderização Nativa Vulkan 1.3 & Shaders SPIR-V:**
  - `VulkanBackend` 1.3 real (`dynamicRendering`, `synchronization2`, HDR `RGBA16F`, `D32_SFLOAT`, Bloom Kawase e ACES Tonemapping) + fallback automático zero-deps `SoftwareRefBackend`.
  - Compilação build-time de **19 shaders GLSL 4.60 → SPIR-V** via `cmake/Shaders.cmake` (`glslangValidator` + `spirv-val`).
- **Editor Isolado & Formato `.uscene`:**
  - Biblioteca separada `umbra_editor` controlada por `UMBRA_WITH_EDITOR=ON|OFF`, pilha Undo/Redo, seleção espacial, *snap-to-grid*, `LookDevRig` orbital e executável `umbra_editor_cli`.
  - Cena de demonstração `assets/scenes/gothic_cathedral.uscene`.
- **Build System & Verificação:**
  - CMake 3.28 + Ninja com presets (`debug`, `debug-asan`, `profile`, `release`), `umbra_tests` (**7.429 checks**), `umbra_bench` e `umbra_sandbox`.

[Unreleased]: https://github.com/Blvckbirdie/umbra25d/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/Blvckbirdie/umbra25d/releases/tag/v0.1.0
