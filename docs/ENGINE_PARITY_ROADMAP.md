# Status das 10 Lacunas — Umbra25D vs Godot/Unity

> Avaliação honesta: este motor **não** equivale ao ecossistema de milhares de desenvolvedores do Godot/Unity. O foco é excelência em ação 2D/2.5D determinística (120 Hz, normal maps, rim light, combate por frames).

| # | Lacuna | Status | Implementação real no repo | Limitações conhecidas |
|---|---|---|---|---|
| 1 | Editor visual | Implementado (base jogável) | `EditorApp` + `umbra_editor_gui` (Toolbar, Hierarchy, Viewport drag/zoom/pan, Inspector, Play-in-Editor 120 Hz, transações Undo/Redo, Save/Load) + painéis ImGui Docking completos | `libimgui-dev` não instalado nesta VM; UI nativa usa bitmap font 5×7 sem drag-and-drop avançado |
| 2 | Animação | Implementado | `Animation2D` (rig 2D 13 ossos, IK 2-ossos, eventos, blend, state machine JSON, importadores Aseprite/Spine JSON) + `SkinnedAnimator` 3D | Sem GUI de timeline integrada ao `umbra_editor_gui` ainda |
| 3 | VFX e partículas | Implementado | `VfxSystem` (emissores JSON, trails, distorção, presets Demon Slayer) + `shaders/vk_particles.comp` compilado para SPIR-V e validado por `spirv-val` | Dispatch Vulkan compute ainda não conectado ao pass principal de janela |
| 4 | Hot-reload e baker | Implementado | `HotReloadManager` (FNV-1a, recompilação atômica GLSL→SPIR-V) + `IncrementalAtlasBaker` (shelf packing, normal map Sobel 3×3, cache manifest) | Sem watcher inotify/FSEvents (usa polling) |
| 5 | Profiler e depuração | Implementado | `FrameGraphProfiler` (DAG/ciclos/JSON), `DebugOverlay2D` (colliders/hitboxes/velocidade/histograma), `InputReplayLog` (binário CRC32 + verificação de hash) | Sem query pool Vulkan GPU timestamps ligado ao swapchain real |
| 6 | Plataformas | Parcial / Scaffolded | `PlatformRuntime` (OS/caps/safe-area/lifecycle), upgrade `SdlGpuBackend` (SPIR-V/MSL/DXIL + render pass), toolchains Android/iOS/Emscripten, `AndroidManifest.xml`, `platform/web/index.html` | Builds nativos Android/iOS/Web/consoles não testados aqui (sem NDK/Xcode/EMSDK/SDKs NDA); `libsdl3-dev` ausente na VM |
| 7 | Física e level design | Implementado | `Physics2D` (rampas, one-way, SotN) + `TiledLoader` + `LevelMechanics` (`TriggerWorld2D`, `MovingPlatform2D`, `RoomGraph` BFS/JSON) | Editor gráfico de conexões de sala ainda é via API/JSON |
| 8 | Áudio | Implementado | `AudioMixerGraph` (6 buses, mute/solo, peak/RMS, sidechain ducking, lowpass de oclusão, `StereoReverb` Freeverb com 5 presets) + `StreamingRingBuffer` | Falta integrar `AudioMixerGraph` diretamente no loop ALSA de `DesktopSession` |
| 9 | Scripting | Implementado | `umbra_script_c_api.h` (C99 puro verificado com `gcc -std=c99 -Werror`), `ScriptHost` (`.so` hot-reload), `UmbraScriptVm` (`.uscript` zero-dep com rollback atômico) + `UMBRA_ENABLE_LUA` | `liblua5.4-dev` ausente na VM; VM `.uscript` cobre lógica de sala/eventos, não linguagem completa |
| 10 | Docs, exemplos, CI e pacote | Implementado | `docs/ARCHITECTURE.md`, `docs/GETTING_STARTED.md`, `docs/ENGINE_PARITY_ROADMAP.md`, `templates/minimal_game/`, `cmake/Install.cmake` + CPack TGZ, CI atualizado | Instaladores nativos Windows MSI/macOS DMG dependem de runners específicos |
