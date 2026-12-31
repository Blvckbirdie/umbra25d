# Umbra25D / Blood Song Agent Instructions

For any game-development task, load the `router` skill first and follow the skill it points to.

- **Engine note:** `Umbra25D` is a custom **C++23 / Vulkan 1.3 / SDL3** engine (not Godot, Unity, or Unreal). Prioritize the cross-engine `disciplines/`, `genres/`, and `workflows/` skills while keeping `Umbra25D` / `Blood Song` architecture intact (`CMakeLists.txt` `VERSION 1.1.1`).
- **Skills source:** All 83 skills are pinned as a Git submodule at `third_party/awesome-gamedev-agent-skills` (Apache-2.0) and registered via `.agents/skills.json`.
- **Submodules:** Third-party libraries live under `third_party/` and are documented in `docs/THIRD_PARTY_TOOLS.md`.
