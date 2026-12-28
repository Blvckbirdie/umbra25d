# Umbra25D — Arquitetura e Fluxo de Desenvolvimento

## Subsistemas (`include/umbra/`)
- **Core / Jobs / Memory**: `EngineLoop.hpp`, `JobSystem.hpp`, `Allocators.hpp` (120 Hz determinístico, PRNG `Pcg32`).
- **RHI 2.5D**: `IRenderBackend` com `VulkanBackend` / `VulkanSwapchain` (Vulkan 1.3 + SPIR-V), `SdlGpuBackend` (SDL3 GPU SPIR-V/MSL/DXIL) e `SoftwareRefBackend` (CPU determinístico).
- **Arte & Animação**: `Flipbook`, `Art25D`, `SkinnedAnimator` (3D glTF), `Baker3Dto25D` e `Animation2D` (rig esqueletal 2D, IK 2-ossos, máquina de estados JSON, importadores Aseprite/Spine).
- **VFX & Partículas**: `VfxSystem` (emissores JSON, trails, distorção, layout `std430` idêntico a `shaders/vk_particles.comp`).
- **Pipeline de Assets**: `HotReloadManager` (FNV-1a 64-bit, recompilação atômica GLSL→SPIR-V) e `IncrementalAtlasBaker` (shelf packing + normal map Sobel + cache manifest).
- **Física & Level Design**: `Physics2D` (gravidade assimétrica SotN, rampas, one-way, coyote/buffer/hitstop), `LevelMechanics` (`TriggerWorld2D`, `MovingPlatform2D`, `RoomGraph` BFS) e `TiledLoader`.
- **Áudio**: `PositionalMixer2D`, `AudioDevice` (ALSA/WinMM/Null), `BgmStreamer`, `AudioMixerGraph` (buses Master/Music/SFX/Ambience/UI/Voice, mute/solo/ducking, reverb estéreo Freeverb, lowpass de oclusão, `StreamingRingBuffer`).
- **Scripting**: `ScriptHost` (C-ABI dinâmico `.so/.dll/.dylib` com hot-reload), `umbra_script_c_api.h` (C99 puro) e `UmbraScriptVm` (`.uscript` zero-dependência com rollback atômico e gancho opcional Lua 5.4).
- **Profiler & Debug**: `Profiler`, `FrameGraphProfiler` (ordenação topológica/detecção de ciclos/JSON), `DebugOverlay2D` (colliders/hitboxes/velocidade/histograma) e `InputReplayLog` (binário com CRC32).
- **Editor Visual (isolado via `UMBRA_WITH_EDITOR`)**: `EditorDocument` (transações, Undo/Redo, salvar/carregar `.uscene`), `EditorOverlay` (grid, gizmos, inspector + painel Dear ImGui Docking opcional) e `EditorApp` (`umbra_editor_gui` com Toolbar, Hierarchy, Viewport drag/zoom/pan, Play-in-Editor 120 Hz).
- **Multiplataforma**: `PlatformRuntime` (`Linux`, `Windows`, `macOS`, `Android`, `iOS`, `WebAssembly`), safe-area insets, ciclo de vida e toolchains em `cmake/toolchains/`.
