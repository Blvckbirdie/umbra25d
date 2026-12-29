#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EMSDK_DIR="${EMSDK:-/home/antigravity/tools/emsdk}"
BUILD_DIR="${REPO_ROOT}/build/wasm-demo"
DIST_DIR="${1:-${REPO_ROOT}/build/web-dist}"

if [ ! -f "${EMSDK_DIR}/emsdk_env.sh" ]; then
  echo "ERROR: emsdk not found at ${EMSDK_DIR}" >&2
  exit 1
fi

# shellcheck disable=SC1090
source "${EMSDK_DIR}/emsdk_env.sh" >/dev/null

echo "[WASM] Configuring & building umbra_engine for WebAssembly..."
emcmake cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DUMBRA_COMPILE_SHADERS=OFF \
  -DUMBRA_ENABLE_VULKAN=OFF \
  -DUMBRA_ENABLE_SDL_GPU=OFF \
  -DUMBRA_ENABLE_GLFW=OFF \
  -DUMBRA_ENABLE_ALSA=OFF \
  -DUMBRA_ENABLE_OGG=OFF \
  -DUMBRA_ENABLE_IMGUI=OFF \
  -DUMBRA_ENABLE_LUA=OFF \
  -DUMBRA_WITH_EDITOR=OFF \
  -DUMBRA_BUILD_TESTS=OFF \
  -DUMBRA_BUILD_BENCHMARKS=OFF \
  -DUMBRA_BUILD_SANDBOX=OFF \
  -DUMBRA_BUILD_BAKER=OFF \
  -DUMBRA_BUILD_GAME=OFF

cmake --build "${BUILD_DIR}" --target umbra_engine --parallel

echo "[WASM] Linking umbra_web_demo.js + umbra_web_demo.wasm..."
mkdir -p "${DIST_DIR}"
em++ -std=c++23 -O2 -I"${REPO_ROOT}/include" \
  "${REPO_ROOT}/apps/web_demo/main.cpp" \
  "${BUILD_DIR}/libumbra_engine.a" \
  -sALLOW_MEMORY_GROWTH=1 \
  -sEXPORTED_FUNCTIONS='["_main","_umbra_web_width","_umbra_web_height","_umbra_web_render_frame","_umbra_web_rgba_ptr"]' \
  -sEXPORTED_RUNTIME_METHODS='["HEAPU8"]' \
  -o "${DIST_DIR}/umbra_web_demo.js"

cp "${REPO_ROOT}/platform/web/index.html" "${DIST_DIR}/index.html"
ls -lh "${DIST_DIR}"

echo "[WASM] Running Node.js smoke execution..."
node "${DIST_DIR}/umbra_web_demo.js"
