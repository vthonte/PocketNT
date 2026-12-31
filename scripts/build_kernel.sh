#!/usr/bin/env bash
# Builds the pocketnt kernel for Android arm64 with the NDK (from macOS or Linux). "CPU=x64 scripts/build_kernel.sh" builds
# it for a computer with Linux and an x64 processor, into build/android-x64: the same static programs.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NDK="${ANDROID_NDK_HOME:-}"
if [[ -z "$NDK" ]]; then
  NDK="$(ls -d "$HOME"/Library/Android/sdk/ndk/* "$HOME"/Android/Sdk/ndk/* 2>/dev/null | sort -V | tail -1 || true)"
fi
[[ -d "$NDK" ]] || { echo "Set ANDROID_NDK_HOME" >&2; exit 1; }
case ${CPU:-arm64} in
  arm64) OUT="$ROOT/build/android" ABI=arm64-v8a ;;
  x64) OUT="$ROOT/build/android-x64" ABI=x86_64 ;;
  *) echo "CPU is arm64 or x64" >&2; exit 1 ;;
esac
cmake -S "$ROOT/kernel" -B "$OUT" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=$ABI -DANDROID_PLATFORM=android-29 \
  -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" >/dev/null
cmake --build "$OUT"
echo "[kernel]" $(ls "$OUT"/pocketnt "$OUT"/pnt{gpu,vk,sound,camera,setup} 2>/dev/null)
