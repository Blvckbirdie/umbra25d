#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_ROOT="${ANDROID_HOME:-/opt/android-sdk}"
NDK_HOME="${ANDROID_NDK_HOME:-${SDK_ROOT}/ndk/27.2.12479018}"
BUILD_TOOLS="${SDK_ROOT}/build-tools/35.0.0"
PLATFORM_JAR="${SDK_ROOT}/platforms/android-35/android.jar"
ENGINE_BUILD="${REPO_ROOT}/build/android-arm64"
OUT_DIR="${1:-${REPO_ROOT}/build/android-apk}"
APK_NAME="umbra25d-bloodsong-arm64-debug.apk"

for req in "${NDK_HOME}" "${BUILD_TOOLS}/aapt2" "${BUILD_TOOLS}/zipalign" "${BUILD_TOOLS}/apksigner" "${PLATFORM_JAR}"; do
  if [ ! -e "${req}" ]; then
    echo "ERROR: Required Android SDK/NDK component missing: ${req}" >&2
    exit 1
  fi
done

echo "[APK] Step 1/5: Building libumbra_engine.a + libblood_song_core.a + SPIR-V shaders (arm64-v8a)..."
ANDROID_NDK_HOME="${NDK_HOME}" cmake -S "${REPO_ROOT}" -B "${ENGINE_BUILD}" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="${REPO_ROOT}/cmake/toolchains/android-arm64.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DUMBRA_TARGET_ANDROID=ON \
  -DUMBRA_ENABLE_VULKAN=ON \
  -DUMBRA_ENABLE_ALSA=OFF \
  -DUMBRA_ENABLE_GLFW=OFF \
  -DUMBRA_ENABLE_IMGUI=OFF \
  -DUMBRA_ENABLE_LUA=OFF \
  -DUMBRA_ENABLE_OGG=OFF \
  -DUMBRA_ENABLE_SDL_GPU=OFF \
  -DUMBRA_BUILD_TESTS=OFF \
  -DUMBRA_BUILD_BENCHMARKS=OFF \
  -DUMBRA_BUILD_SANDBOX=OFF \
  -DUMBRA_BUILD_BAKER=OFF \
  -DUMBRA_WITH_EDITOR=OFF
cmake --build "${ENGINE_BUILD}" --target umbra_engine blood_song_core --parallel

echo "[APK] Step 2/5: Linking libumbra_blood_song_android.so (Vulkan 1.3 + AAudio + AInputQueue + Blood Song)..."
rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}/stage/lib/arm64-v8a" "${OUT_DIR}/bridge-build" "${OUT_DIR}/assets_pkg"

ANDROID_NDK_HOME="${NDK_HOME}" cmake -S "${REPO_ROOT}/platform/android" -B "${OUT_DIR}/bridge-build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="${REPO_ROOT}/cmake/toolchains/android-arm64.cmake" \
  -DUMBRA_ANDROID_BUILD_DIR="${ENGINE_BUILD}" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build "${OUT_DIR}/bridge-build" --parallel

cp "${OUT_DIR}/bridge-build/libumbra_blood_song_android.so" "${OUT_DIR}/stage/lib/arm64-v8a/"
LIBCXX_SHARED="${NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
if [ -f "${LIBCXX_SHARED}" ]; then
  cp "${LIBCXX_SHARED}" "${OUT_DIR}/stage/lib/arm64-v8a/"
fi

echo "[APK] Step 3/5: Staging game data, PNG/JSON art, UI, fonts, localization, and SPIR-V shaders..."
mkdir -p \
  "${OUT_DIR}/assets_pkg/games/blood_song/data" \
  "${OUT_DIR}/assets_pkg/games/blood_song/assets" \
  "${OUT_DIR}/assets_pkg/assets/fonts" \
  "${OUT_DIR}/assets_pkg/assets/ui" \
  "${OUT_DIR}/assets_pkg/assets/localization" \
  "${OUT_DIR}/assets_pkg/shaders"

cp -r "${REPO_ROOT}/games/blood_song/data/." "${OUT_DIR}/assets_pkg/games/blood_song/data/"
cp -r "${REPO_ROOT}/games/blood_song/assets/." "${OUT_DIR}/assets_pkg/games/blood_song/assets/"
cp -r "${REPO_ROOT}/assets/fonts/." "${OUT_DIR}/assets_pkg/assets/fonts/"
cp -r "${REPO_ROOT}/assets/ui/." "${OUT_DIR}/assets_pkg/assets/ui/"
cp -r "${REPO_ROOT}/assets/localization/." "${OUT_DIR}/assets_pkg/assets/localization/"
cp "${ENGINE_BUILD}/shaders/"*.spv "${OUT_DIR}/assets_pkg/shaders/"

echo "[APK] Step 4/5: Linking AndroidManifest.xml + assets/ via aapt2 & aligning..."
"${BUILD_TOOLS}/aapt2" link \
  -I "${PLATFORM_JAR}" \
  --manifest "${REPO_ROOT}/platform/android/AndroidManifest.xml" \
  -A "${OUT_DIR}/assets_pkg" \
  -0 .spv -0 .png \
  -o "${OUT_DIR}/unsigned.apk"

(cd "${OUT_DIR}/stage" && zip -r -0 "${OUT_DIR}/unsigned.apk" lib)
"${BUILD_TOOLS}/zipalign" -f -p 4 "${OUT_DIR}/unsigned.apk" "${OUT_DIR}/aligned.apk"

KEYSTORE="${OUT_DIR}/debug.keystore"
if [ ! -f "${KEYSTORE}" ]; then
  keytool -genkeypair -v -keystore "${KEYSTORE}" -storepass android -alias androiddebugkey \
    -keypass android -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Android Debug,O=Umbra25D,C=BR" >/dev/null 2>&1
fi

echo "[APK] Step 5/5: Signing & verifying ${OUT_DIR}/${APK_NAME}..."
"${BUILD_TOOLS}/apksigner" sign \
  --ks "${KEYSTORE}" --ks-pass pass:android --key-pass pass:android --ks-key-alias androiddebugkey \
  --out "${OUT_DIR}/${APK_NAME}" "${OUT_DIR}/aligned.apk"

"${BUILD_TOOLS}/apksigner" verify --print-certs "${OUT_DIR}/${APK_NAME}"
"${BUILD_TOOLS}/aapt2" dump badging "${OUT_DIR}/${APK_NAME}" | head -n 15
echo "[APK] Exported symbols check:"
"${NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm" -D --defined-only \
  "${OUT_DIR}/stage/lib/arm64-v8a/libumbra_blood_song_android.so" | grep -E "ANativeActivity_onCreate|umbra_android_"
ASSET_COUNT="$(unzip -l "${OUT_DIR}/${APK_NAME}" | grep -c " assets/" || true)"
echo "[APK] Packaged assets/ entries: ${ASSET_COUNT}"
ls -lh "${OUT_DIR}/${APK_NAME}"
echo "[APK] Ready for physical device: adb install -r ${OUT_DIR}/${APK_NAME}"
