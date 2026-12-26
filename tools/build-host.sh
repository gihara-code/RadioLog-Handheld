#!/usr/bin/env bash
# Build no PC (Linux ou WSL) e testes. Argumentos extras vao para o cmake.
#   tools/build-host.sh                        core/audio/input + ctest
#   SANITIZE=1 tools/build-host.sh             ASan + UBSan em build-san
#   APP=ON tools/build-host.sh                 compila tambem o app (SDL2/GLES de dev)
set -euo pipefail
cd "$(dirname "$0")/.."

dir=build-host
options=(-DRADIOLOG_BUILD_APP="${APP:-OFF}" -DRADIOLOG_BUILD_TESTS=ON)
if [ "${SANITIZE:-0}" = 1 ]; then
    dir=build-san
    options+=(-DRADIOLOG_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug)
fi

cmake -S . -B "$dir" -G Ninja "${options[@]}" "$@"
cmake --build "$dir"
ctest --test-dir "$dir" --output-on-failure -j 4
