# Changelog

Todas as mudanças notáveis do projeto **Umbra25D** são documentadas neste arquivo.

O formato segue [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/) e o projeto adota [Versionamento Semântico](https://semver.org/lang/pt-BR/).

## [Unreleased]

### Adicionado
- Governança completa do repositório GitHub (`CODEOWNERS`, `dependabot.yml`, `PULL_REQUEST_TEMPLATE.md`, formulários de Issue YAML).
- Configuração de qualidade de código (`.clang-format`, `.clang-tidy`, `.editorconfig`), `CONTRIBUTING.md` e `SECURITY.md`.
- Workflow de CI expandido com matriz GCC/Clang, cache `ccache`, resumo automático de benchmarks (`$GITHUB_STEP_SUMMARY`), upload de artefatos Vulkan PNG/GLB/Trace, job dedicado de ASan/UBSan + isolamento `UMBRA_WITH_EDITOR=OFF` e análise estática via `cppcheck`.
- Workflow de release automatizado (`.github/workflows/release.yml`) para tags `v*` com empacotamento `linux-x86_64.tar.gz` e `SHA256SUMS.txt`.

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
