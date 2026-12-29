# Project: Blood Song (Umbra25D Engine)

## Architecture
- **Engine (`umbra::engine`)**: C++23 / CMake 3.28 / Ninja / Vulkan 1.3 engine in `/home/antigravity/umbra25d` (`include/umbra/`, `src/`). Modules: `rhi` (`VulkanBackend`, `VulkanSwapchain`, `Rhi`), `art` (`Flipbook`, `Art25D`), `physics` (120 Hz `FixedClock`, SotN character physics), `audio` (`PositionalMixer2D`, `BgmStreamer`, `AudioDevice`), `platform` (`Window` / `GlfwWindow` + mobile targets), `input` (`SemanticInput`, `VirtualTouchPad`), `game` (`GameSystems`, `SaveData` v2 CRC32), `ui` (`UiContext`, `UiP32Screens`, `UiP33Polish`).
- **Game (`blood_song_core` / `blood_song` / `blood_song_tests`)**: Deterministic 120 Hz simulation (`GameWorld`), canonical data loader (`CanonicalCatalog`), procedural/PCM audio (`BloodSongAudio`), 2.5D renderer (`BloodSongRenderer`), and desktop/mobile entrypoints in `games/blood_song/`.
- **Canon Source**: `/home/antigravity/Symphony-of-Blood` (`dados/*.csv`, `docs/`, `referencias-design/`).
- **Visual & Gameplay Reference**: *Shadow Hunter: Lost World* (`https://youtu.be/79B1oKWF7NQ?is=j1Fubem5CKCERD9K`); *Castlevania: Symphony of the Night* physics.

## Code Layout
- `include/umbra/**`, `src/**`, `shaders/**`, `cmake/**`: Umbra25D engine headers, sources, Vulkan 1.3 GLSL shaders, and CMake modules.
- `games/blood_song/include/blood_song/**`: Game headers (`CanonicalData.hpp`, `GameWorld.hpp`, `AudioEngine.hpp`, `Renderer.hpp`, plus Stage 9 RPG/Hero modules).
- `games/blood_song/src/**`: Game sources (`CanonicalData.cpp`, `GameWorld.cpp`, `AudioEngine.cpp`, `Renderer.cpp`, `main.cpp`).
- `games/blood_song/data/**`: Canonical JSON data (`herois.json`, `ataques.json`, `chefoes.json`, `inimigos.json`, `fases.json`, `progressao.json`).
- `games/blood_song/assets/**`: PNG sprite sheets, normal maps, biome parallax textures, and sidecar JSONs (`enemies_atlas.png`, `alaric_*.png`, `biome_forest_*.png`).
- `games/blood_song/tests/**`: Unit/integration tests (`blood_song_tests.cpp`) and E2E opaque-box test suite (`games/blood_song/tests/e2e/`).

## Feature Inventory
Every Survey feature is assigned a milestone (none unassigned).

| # | Feature | Description | Milestone | Source |
|---|---------|-------------|-----------|--------|
| 1 | SotN Asymmetric Physics | Gravity `-36/0.72x/-54`, variable jump, coyote 10t, buffer 12t, linear friction, dash/backdash cancel | DONE (Stage 1) | Survey 2, 3 |
| 2 | Canonical Data & Multi-Hit | `1.6s` combo window, 16 bosses, Alaric 10 attacks (`Slot1` 4h, `Slot2` 2h, `Slot4` 8h) | DONE (Stage 1) | Survey 2, 3 |
| 3 | Stage 1 Enemy AI (7) & Guardian | 7 unique enemy AIs, Forest Guardian `850 HP`, `65%/35%`, 4 attacks, 2/4 summon cap | DONE (Stage 2) | Survey 2, 3 |
| 4 | Procedural Audio (`umbra::audio`) | 5 SFX + cathedral BGM via `PositionalMixer2D` & `BgmStreamer` | DONE (Stage 2) | Survey 1, 2 |
| 5 | Normal-Mapped 2.5D Sprites | Upload/bind `FlipbookAtlas::normal_rgba8` + `SceneLightingUBO` in `vk_sprite25d` & `VulkanBackend`/`VulkanSwapchain` | M1 (Stage 3) | Survey 1, 2, 3 |
| 6 | Alpha-Blend Elliptical Contact Shadow | Replace opaque `vk_mesh25d` shadow quad with alpha-blended elliptical contact shadow | M1 (Stage 3) | Survey 1, 2, 3 |
| 7 | Rim Light & HDR Bloom Verification | Verify 4-tap + Fresnel rim light and `vk_tonemap.frag` bloom (`1.05` threshold) with normal maps | M1 (Stage 3) | Survey 1, 2, 3 |
| 8 | Desktop Interactive Loop (GLFW3) | `GlfwWindow` + `VulkanWindowRenderer` interactive loop in `main.cpp` (60 fps render / 120 Hz sim, focus-loss auto-pause) | M2 (Stage 4) | Survey 1, 2, 3 |
| 9 | Extended Keyboard/Gamepad Input | Extend `WindowInputState` with `Slot1..4`, `Potion`, `MoveUp`, `MoveDown`, `Confirm`, `Cancel` | M2 (Stage 4) | Survey 1, 3 |
| 10 | Save v2 CRC32 Persistence | `.usave` CRC32 save/load in `blood_song` (corrupt/missing safe rejection, checkpoint respawn) | M2 (Stage 4) | Survey 1, 2, 3 |
| 11 | Alaric 12-Frame `Flipbook` Sheets | 12-frame locked-proportion sheets + normal maps: idle, run, jump, double jump, fall, dash, dodge, N1–N3, directional, Slots 1–4, hurt, death | M3 (Stage 5) | Survey 2, 3 |
| 12 | Remaining 5 Stage-1 Enemy Sprites | Dedicated gothic sprites + normal maps for `nevoa_espectral`, `raiz_subterranea`, `inseto_carne`, `espirito_da_arvore_morta`, `cascudo_apodrecido`; remove proxy fallback | M4 (Stage 6) | Survey 2, 3 |
| 13 | Forest/Swamp 2.5D Parallax Biome | 6-layer Forest/Swamp parallax in `vk_backdrop`/`parallax_backdrop` + `RenderScene25D` biome selector + Ph.1–10 arena lighting | M5 (Stage 7) | Survey 1, 2, 3 |
| 14 | Continuous Rooms (3–4 per Phase) | 3–4 continuous rooms without fade/loading, pre-loaded adjacent room, flaming `"GO"` arrow, preserved HUD/timer/momentum, boss intro cutscene | M5 (Stage 7) | Survey 2, 3 |
| 15 | Demon Slayer VFX (Ribbons, Dust, Sparks) | `SlashRibbonTrail` ribbons, `SparkParticlePool` HDR sparks (`<=40/hit`), non-additive alpha-blended dust/blood mode in `vk_vfx25d`, dash afterimages, hitstop & `0.30x` slow-mo | M6 (Stage 8) | Survey 1, 2, 3 |
| 16 | Localized Blood S0–S4 & Boss Wounds | S0–S4 across 6 body regions, `65%/35%` boss permanent wound overlays (`<=12%` coverage), `Completo/Reduzido/Desligado` toggle | M6 (Stage 8) | Survey 1, 3 |
| 17 | Remaining 4 Playable Heroes | Roderick, Borin, **Morgana (without hat)**, Calenor with unique kits, aura colors, and aura weakness matrix | M7 (Stage 9) | Survey 2, 3 |
| 18 | Real RPG Systems (Equip, Runes, Shop) | 6 equipment slots + upgrades, 3-focus runes (Attack/Defense/Drop), anti-P2W economy & shop applying real stat modifiers | M7 (Stage 9) | Survey 2, 3 |
| 19 | Mobile Port (Android & iOS) | Android NDK (`ANativeWindow` + Vulkan 1.3 + `AAudio` + touch bridge) & iOS (`MoltenVK`/`CAMetalLayer` + `CoreAudio` + `UIKit` touch bridge), `VirtualTouchPad`, `2048x2048` cap | M8 (Stage 10) | Survey 1, 2, 3 |
| 20 | E2E Opaque-Box Test Suite (Tiers 1–4) | Requirement-driven E2E suite covering all Feature Inventory items across Tiers 1–4 | E2E Track | Project Pattern |
| 21 | Final E2E Pass & Tier 5 Hardening | Pass 100% E2E Tiers 1–4 + Tier 5 white-box adversarial coverage hardening + final 1->10 audit | M9 (Final) | Project Pattern |

## Milestones
| # | Name | Scope | Dependencies | Status |
|---|------|-------|-------------|--------|
| M0 | E2E Testing Track | Requirement-driven opaque-box E2E suite (Tiers 1–4) + `TEST_INFRA.md` + `TEST_READY.md` | none (parallel) | DONE (230 E2E tests: 136 PASS, 94 AWAITING_STAGE_4_10, 0 FAIL; `TEST_READY.md`) |
| M1 | Stage 3: 3D-Look 2D Vulkan 1.3 | `normal_rgba8` + `SceneLightingUBO` in `vk_sprite25d` + alpha-blend elliptical contact shadow + cumulative 1→3 audit | none | DONE (17,725 checks, 0 failures; `vk_sprite25d`, `vk_shadow25d`, `enemies_atlas_normal.png`) |
| M2 | Stage 4: Desktop GLFW3 + Save v2 | `WindowInputState` extension, `GlfwWindow` + `VulkanWindowRenderer` loop, Save v2 CRC32 + cumulative 1→4 audit | M1 | DONE (`umbra_tests` 15,545, `blood_song_tests` 112, 0 failures; `DesktopSession`, `WindowInputState`, Save v2 CRC32) |
| M3 | Stage 5: Alaric 12-Frame Sheets | 12-frame locked-proportion `Flipbook` sheets + normal maps for Alaric + `GameWorld`/`Renderer` wiring + cumulative 1→5 audit | M2 | DONE (19,264 checks, 0 failures; 19 12-frame clips + normal maps, `FlipbookPlayer` wired) |
| M4 | Stage 6: Remaining 5 Enemy Sprites | Bespoke sprites + normal maps for 5 remaining Stage-1 enemies, remove proxy fallback + cumulative 1→6 audit | M3 | IN_PROGRESS |
| M5 | Stage 7: Forest/Swamp & Continuous Rooms | 6-layer Forest/Swamp parallax biome, arena lighting, 3–4 continuous rooms without fade, `"GO"` arrow + cumulative 1→7 audit | M4 | PLANNED |
| M6 | Stage 8: Demon Slayer VFX & Blood S0–S4 | Non-additive particle mode in `vk_vfx25d`, ribbons, dust, HDR sparks, S0–S4 blood, boss wounds + cumulative 1→8 audit | M5 | PLANNED |
| M7 | Stage 9: Remaining Heroes & RPG Systems | Roderick, Borin, Morgana (no hat), Calenor + 6 equip slots + 3-focus runes + economy/shop + cumulative 1→9 audit | M6 | PLANNED |
| M8 | Stage 10: Mobile Port (Android/iOS) & 1→10 Audit | Android NDK/Vulkan/AAudio + iOS MoltenVK/CoreAudio + `VirtualTouchPad` touch bridge + cumulative 1→10 audit | M7 | PLANNED |
| M9 | Final Milestone: E2E Tiers 1–4 + Tier 5 | Pass 100% E2E Tiers 1–4 (`TEST_READY.md`) + Phase 2 Tier 5 adversarial coverage hardening | M8, M0 | PLANNED |

## Interface Contracts
### `umbra::rhi` (`vk_sprite25d` / `vk_vfx25d` / `vk_backdrop`) ↔ `games/blood_song`
- `vk_sprite25d` binds `albedo_rgba8` (sRGB), optional `normal_rgba8` (linear `UNORM`, fallback flat `{0.5, 0.5, 1.0, 1.0}`), and `SceneLightingUBO`.
- `append_contact_shadow_at` renders an alpha-blended elliptical falloff quad.
- `vk_vfx25d` preserves additive modes 0–3 and adds alpha-blended mode for dark blood / dust.
- `RenderScene25D` exposes biome/parallax configuration for Forest/Swamp without breaking existing Gothic Castle tests.

### `umbra::platform::WindowInputState` ↔ `blood_song::FrameInput`
- `WindowInputState` exposes `Slot1..Slot4`, `Potion`, `MoveUp`, `MoveDown`, `Confirm`, `Cancel` alongside existing `CharacterInput` fields, populated from both keyboard and GLFW gamepad.

### `umbra::game::SaveData` ↔ `blood_song`
- `.usave` v2 text format with CRC32 checksum; `load_game_file` returns error/false cleanly on missing/corrupt/tampered files without throwing or crashing.
