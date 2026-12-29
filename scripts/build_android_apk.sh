#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_ROOT="${ANDROID_HOME:-/opt/android-sdk}"
NDK_HOME="${ANDROID_NDK_HOME:-${SDK_ROOT}/ndk/27.2.12479018}"
BUILD_TOOLS="${SDK_ROOT}/build-tools/35.0.0"
PLATFORM_JAR="${SDK_ROOT}/platforms/android-35/android.jar"
OUT_DIR="${1:-${REPO_ROOT}/build/android-apk}"
APK_NAME="umbra25d-bloodsong-arm64-debug.apk"

for req in "${NDK_HOME}" "${BUILD_TOOLS}/aapt2" "${BUILD_TOOLS}/zipalign" "${BUILD_TOOLS}/apksigner" "${PLATFORM_JAR}"; do
  if [ ! -e "${req}" ]; then
    echo "ERROR: Required Android SDK/NDK component missing: ${req}" >&2
    exit 1
  fi
done

echo "[APK] Building libumbra_blood_song_android.so (arm64-v8a, android-28)..."
rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}/stage/lib/arm64-v8a" "${OUT_DIR}/bridge-build"

ANDROID_NDK_HOME="${NDK_HOME}" cmake -S "${REPO_ROOT}/platform/android" -B "${OUT_DIR}/bridge-build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="${REPO_ROOT}/cmake/toolchains/android-arm64.cmake" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build "${OUT_DIR}/bridge-build" --parallel

cp "${OUT_DIR}/bridge-build/libumbra_blood_song_android.so" "${OUT_DIR}/stage/lib/arm64-v8a/"
LIBCXX_SHARED="${NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
if [ -f "${LIBCXX_SHARED}" ]; then
  cp "${LIBCXX_SHARED}" "${OUT_DIR}/stage/lib/arm64-v8a/"
fi

echo "[APK] Linking AndroidManifest.xml via aapt2..."
"${BUILD_TOOLS}/aapt2" link \
  -I "${PLATFORM_JAR}" \
  --manifest "${REPO_ROOT}/platform/android/AndroidManifest.xml" \
  -o "${OUT_DIR}/unsigned.apk"

echo "[APK] Adding arm64-v8a native libraries & aligning..."
(cd "${OUT_DIR}/stage" && zip -r -0 "${OUT_DIR}/unsigned.apk" lib)
"${BUILD_TOOLS}/zipalign" -f -p 4 "${OUT_DIR}/unsigned.apk" "${OUT_DIR}/aligned.apk"

KEYSTORE="${OUT_DIR}/debug.keystore"
if [ ! -f "${KEYSTORE}" ]; then
  keytool -genkeypair -v -keystore "${KEYSTORE}" -storepass android -alias androiddebugkey \
    -keypass android -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Android Debug,O=Umbra25D,C=BR" >/dev/null 2>&1
fi

echo "[APK] Signing & verifying ${OUT_DIR}/${APK_NAME}..."
"${BUILD_TOOLS}/apksigner" sign \
  --ks "${KEYSTORE}" --ks-pass pass:android --key-pass pass:android --ks-key-alias androiddebugkey \
  --out "${OUT_DIR}/${APK_NAME}" "${OUT_DIR}/aligned.apk"

"${BUILD_TOOLS}/apksigner" verify --print-certs "${OUT_DIR}/${APK_NAME}"
"${BUILD_TOOLS}/aapt2" dump badging "${OUT_DIR}/${APK_NAME}" | head -n 15
ls -lh "${OUT_DIR}/${APK_NAME}"
echo "[APK] Ready for physical device: adb install -r ${OUT_DIR}/${APK_NAME}"
