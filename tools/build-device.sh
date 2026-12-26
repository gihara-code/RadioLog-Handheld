#!/usr/bin/env bash
# Cross-build aarch64 (clang + sysroot Debian 10) e verificacao do binario.
# Saida: build-device/radiolog (com simbolos; o pacote faz o strip).
set -euo pipefail
cd "$(dirname "$0")/.."

sysroot=${RADIOLOG_SYSROOT:-/opt/radiolog/sysroot-buster}
if [ ! -d "$sysroot/usr/include/SDL2" ]; then
    echo "sysroot ausente: $sysroot (veja docs/device-testing.md)" >&2
    exit 1
fi

cmake -S . -B build-device -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-rocknix.cmake \
    -DRADIOLOG_SYSROOT="$sysroot" -DRADIOLOG_BUILD_TESTS=OFF "$@"
cmake --build build-device
bash tools/check-binary.sh build-device/radiolog
