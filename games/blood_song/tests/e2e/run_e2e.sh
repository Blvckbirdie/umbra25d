#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="/home/antigravity/umbra25d"
E2E_SRC_DIR="${REPO_ROOT}/games/blood_song/tests/e2e"
E2E_BUILD_DIR="${REPO_ROOT}/build/e2e"
RELEASE_DIR="${REPO_ROOT}/build/release"

mkdir -p "${E2E_BUILD_DIR}"

export PKG_CONFIG_PATH="/usr/local/lib/pkgconfig:${PKG_CONFIG_PATH:-}"

EXTRA_DEFS=()
EXTRA_LIBS=()
if pkg-config --exists sdl3; then
    EXTRA_DEFS+=(-DUMBRA_HAS_SDL_GPU=1)
    read -r -a SDL3_FLAGS <<< "$(pkg-config --libs sdl3)"
    EXTRA_LIBS+=("${SDL3_FLAGS[@]}")
fi
if pkg-config --exists lua5.4; then
    EXTRA_DEFS+=(-DUMBRA_HAS_LUA=1)
    read -r -a LUA_FLAGS <<< "$(pkg-config --libs lua5.4)"
    EXTRA_LIBS+=("${LUA_FLAGS[@]}")
fi
if pkg-config --exists imgui; then
    EXTRA_DEFS+=(-DUMBRA_HAS_IMGUI=1)
fi

echo "[E2E] Compiling e2e_engine_tests.cpp -> ${E2E_BUILD_DIR}/blood_song_e2e ..."
g++-13 -std=c++23 -O2 -Wall -Wextra -Wpedantic -Werror \
    -DUMBRA_PLATFORM_LINUX=1 \
    -DUMBRA_HAS_VULKAN=1 \
    -DUMBRA_HAS_GLFW=1 \
    -DUMBRA_HAS_ALSA=1 \
    -DUMBRA_HAS_OGG=1 \
    "${EXTRA_DEFS[@]}" \
    -DUMBRA_SHADER_SPV_DIR="\"${RELEASE_DIR}/shaders\"" \
    -I"${REPO_ROOT}/games/blood_song/include" \
    -I"${REPO_ROOT}/include" \
    "${E2E_SRC_DIR}/e2e_engine_tests.cpp" \
    "${RELEASE_DIR}/libblood_song_core.a" \
    "${RELEASE_DIR}/libumbra_engine.a" \
    /usr/lib/x86_64-linux-gnu/libvulkan.so \
    /usr/lib/x86_64-linux-gnu/libglfw.so.3.3 \
    /usr/lib/x86_64-linux-gnu/libasound.so \
    /usr/lib/x86_64-linux-gnu/libvorbisfile.so \
    "${EXTRA_LIBS[@]}" \
    -ldl -lpthread \
    -o "${E2E_BUILD_DIR}/blood_song_e2e"

echo "[E2E] Running e2e_suite.py ..."
python3 "${E2E_SRC_DIR}/e2e_suite.py" "$@"
