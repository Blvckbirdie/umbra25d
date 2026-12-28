# Test Infrastructure — Blood Song / Umbra25D (M0)

## 1. Overview & Isolation Guarantees
This document describes the requirement-driven, opaque-box End-to-End (E2E) test suite for **Blood Song** on the **Umbra25D** engine (`M0`).

### Strict Isolation Rules
- **Source & Build Isolation**: All E2E test sources live strictly under `/home/antigravity/umbra25d/games/blood_song/tests/e2e/`.
- **Zero Release-Tree Mutation**: `CMakeLists.txt`, `src/`, `include/`, `shaders/`, `games/blood_song/src/`, and `/home/antigravity/umbra25d/build/release/` are never modified or locked by the E2E suite.
- **Dedicated E2E Build Output**: Compiled C++23 E2E binaries and JSON reports are written exclusively to `/home/antigravity/umbra25d/build/e2e/`.

## 2. Architecture
The E2E suite consists of three files in `/home/antigravity/umbra25d/games/blood_song/tests/e2e/`:

1. **`e2e_engine_tests.cpp`** -> compiled with `g++-13 -std=c++23 -Wall -Wextra -Wpedantic -Werror` into `build/e2e/blood_song_e2e`, linking against `build/release/libblood_song_core.a` and `build/release/libumbra_engine.a`.
   - Exercises public C++ APIs only: `blood_song::CanonicalCatalog`, `blood_song::GameWorld`, `blood_song::BloodSongAudio`, `blood_song::BloodSongRenderer`, `umbra::game::SaveData`, `umbra::platform::HeadlessWindow`, `umbra::platform::create_window`, `umbra::platform::is_glfw_compiled`, `umbra::art::FlipbookPlayer`, `umbra::art::resolve_blood_severity`, `umbra::art::blood_particle_budget`, `umbra::art::resolve_localized_hit`, `umbra::input::VirtualTouchPad`, `umbra::input::SemanticInputState`, `umbra::input::InputBindings`, and `umbra::rhi::RenderScene25D`.
   - Outputs structured JSON results to `build/e2e/cpp_results.json`.

2. **`e2e_suite.py`** -> Python 3 opaque-box E2E orchestrator.
   - Executes `build/e2e/blood_song_e2e` and ingests `cpp_results.json`.
   - Executes live `./build/release/blood_song --headless-demo` CLI runs (Stage 1, Stage 10, `DISPLAY` unset, and `--stage invalid`), verifying exit codes, stdout simulation metrics, determinism across runs, and 1920x1080 `P6` PPM frame headers + pixel variance.
   - Validates all `shaders/*.vert` and `shaders/*.frag` (including `vk_sprite25d.frag`, `vk_backdrop.frag`, `parallax_backdrop.frag`, `vk_shadow25d.frag`) against Vulkan 1.3 SPIR-V using `glslangValidator -V`.
   - Cross-checks `/home/antigravity/Symphony-of-Blood/dados/{inimigos,ataques,fases,chefoes}.csv` against `games/blood_song/data/*.json` (IDs, HP, damage, stage numbers).
   - Inspects PNG asset dimensions (`<= 2048x2048`, including `enemies_atlas_normal.png` parity), normal maps, sprite atlas regions, hitstop tiers (`35/60/90/140ms`), and mobile/platform targets for Features #5–#19.
   - Writes combined report to `build/e2e/e2e_report.json`.

3. **`run_e2e.sh`** -> Executable entrypoint.
   - Compiles `build/e2e/blood_song_e2e` and runs `e2e_suite.py`.
   - **Default mode**: exits `0` iff `FAIL == 0` and `IMPLEMENTED_PASS > 0`, clearly separating `IMPLEMENTED_PASS` from `AWAITING_STAGE_4_10` (`AWAITING_IMPLEMENTATION`).
   - **`--strict` mode** (for M9 Final): exits non-zero if any test is `AWAITING_IMPLEMENTATION` or `FAIL`.

## 3. How to Run
```bash
# Default mode (CI / Stage 1–8 development: fails only on regressions)
/home/antigravity/umbra25d/games/blood_song/tests/e2e/run_e2e.sh

# Strict mode (M9 Final: requires 100% PASS across all 230 tests)
/home/antigravity/umbra25d/games/blood_song/tests/e2e/run_e2e.sh --strict
```

## 4. Four-Tier Test Design (230 Tests)
| Tier | Scope | Count |
|------|-------|-------|
| **Tier 1** | Single-feature opaque-box tests (`>= 5` per feature × 19 features) | 95 |
| **Tier 2** | Boundary conditions, error handling, invalid/corrupt inputs, caps, cooldowns (`>= 5` per feature × 19 features) | 95 |
| **Tier 3** | Pairwise integration tests across features | 28 |
| **Tier 4** | Real-world end-to-end scenarios (CLI + PPM, Stage 10 Guardian fight, Save v2 lifecycle, CSV↔JSON parity, GLSL SPIR-V, Stages 4/7/8/9–10 E2E) | 12 |
| **Total** | | **230** |

## 5. Feature-to-Test Matrix (Features #1–#19)
| # | Feature | Milestone | Tier 1 | Tier 2 | Tier 3 Refs | Tier 4 Refs |
|---|---------|-----------|--------|--------|-------------|-------------|
| 1 | SotN Asymmetric Physics | DONE (Stage 1) | `T1_F01_01..05` | `T2_F01_01..05` | `T3_01,02,05,07,09,14` | `T4_01,02,04,05` |
| 2 | Canonical Data & Multi-Hit | DONE (Stage 1) | `T1_F02_01..05` | `T2_F02_01..05` | `T3_01,03,06,10,28` | `T4_01,02,07` |
| 3 | Stage 1 Enemy AI (7) & Guardian | DONE (Stage 2) | `T1_F03_01..05` | `T2_F03_01..05` | `T3_02,03,04,08,11,22,28` | `T4_01,02,06,07` |
| 4 | Procedural Audio (`umbra::audio`) | DONE (Stage 2) | `T1_F04_01..05` | `T2_F04_01..05` | `T3_04,05,06` | `T4_02,04` |
| 5 | Normal-Mapped 2.5D Sprites | M1 (Stage 3) | `T1_F05_01..05` | `T2_F05_01..05` | `T3_11,15,19,20` | `T4_08` |
| 6 | Alpha-Blend Elliptical Contact Shadow | M1 (Stage 3) | `T1_F06_01..05` | `T2_F06_01..05` | `T3_16` | `T4_08` |
| 7 | Rim Light & HDR Bloom | M1 (Stage 3) | `T1_F07_01..05` | `T2_F07_01..05` | `T3_15,16,24` | `T4_08` |
| 8 | Desktop Interactive Loop (GLFW3) | M2 (Stage 4) | `T1_F08_01..05` | `T2_F08_01..05` | `T3_14,17,18` | `T4_09` |
| 9 | Extended Keyboard/Gamepad Input | M2 (Stage 4) | `T1_F09_01..05` | `T2_F09_01..05` | `T3_17,27` | `T4_09` |
| 10 | Save v2 CRC32 Persistence | M2 (Stage 4) | `T1_F10_01..05` | `T2_F10_01..05` | `T3_07,12,13,18,26` | `T4_03,09` |
| 11 | Alaric 12-Frame `Flipbook` Sheets | M3 (Stage 5) | `T1_F11_01..05` | `T2_F11_01..05` | `T3_19` | `T4_04` |
| 12 | Remaining 5 Stage-1 Enemy Sprites | M4 (Stage 6) | `T1_F12_01..05` | `T2_F12_01..05` | `T3_20` | `T4_04` |
| 13 | Forest/Swamp 2.5D Parallax Biome | M5 (Stage 7) | `T1_F13_01..05` | `T2_F13_01..05` | `T3_21` | `T4_08,10` |
| 14 | Continuous Rooms (3–4 per Phase) | M5 (Stage 7) | `T1_F14_01..05` | `T2_F14_01..05` | `T3_21,22` | `T4_10` |
| 15 | Demon Slayer VFX (Ribbons, Dust, Sparks) | M6 (Stage 8) | `T1_F15_01..05` | `T2_F15_01..05` | `T3_23,24` | `T4_08,11` |
| 16 | Localized Blood S0–S4 & Boss Wounds | M6 (Stage 8) | `T1_F16_01..05` | `T2_F16_01..05` | `T3_08,12,23` | `T4_11` |
| 17 | Remaining 4 Playable Heroes | M7 (Stage 9) | `T1_F17_01..05` | `T2_F17_01..05` | `T3_25` | `T4_12` |
| 18 | Real RPG Systems (Equip, Runes, Shop) | M7 (Stage 9) | `T1_F18_01..05` | `T2_F18_01..05` | `T3_25,26` | `T4_12` |
| 19 | Mobile Port (Android & iOS) | M8 (Stage 10) | `T1_F19_01..05` | `T2_F19_01..05` | `T3_09,10,13,27` | `T4_12` |
