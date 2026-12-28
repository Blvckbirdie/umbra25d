#!/usr/bin/env bash
set -euo pipefail

SPV_DIR="${1:-build/release/shaders}"
OUT_DIR="${2:-}"

if ! command -v spirv-cross >/dev/null 2>&1; then
  echo "ERROR: spirv-cross not found in PATH." >&2
  exit 1
fi

if [ ! -d "${SPV_DIR}" ]; then
  echo "ERROR: SPIR-V directory not found: ${SPV_DIR}" >&2
  exit 1
fi

CLEANUP=0
if [ -z "${OUT_DIR}" ]; then
  OUT_DIR="$(mktemp -d /tmp/umbra_cross_shaders.XXXXXX)"
  CLEANUP=1
fi
trap 'if [ "${CLEANUP}" -eq 1 ]; then rm -rf "${OUT_DIR}"; fi' EXIT

mkdir -p "${OUT_DIR}/msl_macos" "${OUT_DIR}/msl_ios" "${OUT_DIR}/hlsl_sm60" "${OUT_DIR}/hlsl_sm50"

shopt -s nullglob
SPV_FILES=("${SPV_DIR}"/*.spv)
if [ "${#SPV_FILES[@]}" -eq 0 ]; then
  echo "ERROR: No .spv files found in ${SPV_DIR}" >&2
  exit 1
fi

ok_msl_mac=0
ok_msl_ios=0
ok_hlsl_60=0
ok_hlsl_50=0
fail_total=0

run_target() {
  local label="$1"
  local spv="$2"
  local dst="$3"
  shift 3
  if spirv-cross "${spv}" "$@" --output "${dst}" 2>"${OUT_DIR}/err.txt"; then
    return 0
  else
    echo "FAIL [${label}] $(basename "${spv}"): $(tr '\n' ' ' < "${OUT_DIR}/err.txt")" >&2
    fail_total=$((fail_total + 1))
    return 1
  fi
}

for spv in "${SPV_FILES[@]}"; do
  base="$(basename "${spv}" .spv)"
  run_target "msl-macos" "${spv}" "${OUT_DIR}/msl_macos/${base}.metal" --msl --msl-version 20300 && ok_msl_mac=$((ok_msl_mac + 1)) || true
  run_target "msl-ios"   "${spv}" "${OUT_DIR}/msl_ios/${base}.metal"   --msl --msl-version 20300 --msl-ios && ok_msl_ios=$((ok_msl_ios + 1)) || true
  run_target "hlsl-sm60" "${spv}" "${OUT_DIR}/hlsl_sm60/${base}.hlsl"  --hlsl --shader-model 60 && ok_hlsl_60=$((ok_hlsl_60 + 1)) || true
  run_target "hlsl-sm50" "${spv}" "${OUT_DIR}/hlsl_sm50/${base}.hlsl"  --hlsl --shader-model 50 && ok_hlsl_50=$((ok_hlsl_50 + 1)) || true
done

total="${#SPV_FILES[@]}"
echo "Cross-shader validation (${total} SPIR-V modules):"
echo "  MSL macOS 2.3 : ${ok_msl_mac}/${total}"
echo "  MSL iOS 2.3   : ${ok_msl_ios}/${total}"
echo "  HLSL SM 6.0   : ${ok_hlsl_60}/${total}"
echo "  HLSL SM 5.0   : ${ok_hlsl_50}/${total}"
echo "  NOTE: validates SPIRV-Cross translation syntax only (not Apple Metal or console GPU execution)."

if [ "${fail_total}" -ne 0 ]; then
  echo "ERROR: ${fail_total} cross-shader translation failure(s)." >&2
  exit 1
fi
