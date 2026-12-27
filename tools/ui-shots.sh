#!/usr/bin/env bash
# Capturas das telas nos tres tamanhos (Linux ou WSL, SDL offscreen), com os
# dados sinteticos de tests/fixtures/library copiados para uma pasta temporaria.
#
# Uso: tools/ui-shots.sh [--no-build] [PASTA_DE_SAIDA]   (padrao out/shots)
# Requer SDL2 e GLES de desenvolvimento. O tamanho vai em RADIOLOG_WINDOW=LxA.
set -euo pipefail
cd "$(dirname "$0")/.."

build=1
[ "${1:-}" = --no-build ] && { build=0; shift; }
out=$(realpath -m "${1:-out/shots}")
dir=build-shots
if [ $build = 1 ]; then
    cmake -S . -B $dir -G Ninja -DRADIOLOG_BUILD_APP=ON -DRADIOLOG_BUILD_TESTS=OFF
    cmake --build $dir
fi
app=$(realpath $dir/radiolog)
rm -rf $dir/res && cp -R res $dir/res # o app procura res/ ao lado do executavel

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# nome e roteiro (depois de 2 s de carga), um processo por tela.
screens=(
    "biblioteca|"
    "detalhes|2:right;"
    "player|2:confirm;"
    "anotacoes|2:annotate;"
    "filtros|2:filter;"
    "sessoes|2:alternate;"
    "menu|2:menu;"
    "configuracoes|2:menu;2.4:up;2.8:up;3.2:up;3.6:confirm;"
)
fail=0
for size in 640x480 1280x720 1920x1080; do
    mkdir -p "$out/$size"
    for screen in "${screens[@]}"; do
        name=${screen%%|*}
        rm -rf "$tmp/rec" "$tmp/data" "$tmp/cache"
        cp -R tests/fixtures/library "$tmp/rec"
        mkdir -p "$tmp/data" "$tmp/cache"
        # "controls" preenchido: o PC e um aparelho desconhecido e abriria o assistente A/X.
        printf '{"recordings_folder":"%s","controls":"{}"}\n' "$tmp/rec" >"$tmp/data/settings.json"
        png=$out/$size/$name.png
        rm -f "$png"
        SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy RADIOLOG_WINDOW=$size \
            RADIOLOG_RECORDINGS_DIR="$tmp/rec" RADIOLOG_DATA_DIR="$tmp/data" RADIOLOG_CACHE_DIR="$tmp/cache" \
            RADIOLOG_SCRIPT="${screen#*|}5:shot=$png;6:quit" \
            timeout 30 "$app" >"$out/$size/$name.log" 2>&1 || true
        if [ -s "$png" ]; then
            # Largura e altura no IHDR do PNG.
            real=$(python3 -c 'import struct,sys; print("%dx%d" % struct.unpack(">II", open(sys.argv[1],"rb").read(24)[16:]))' "$png")
            [ "$real" = "$size" ] || { echo "TAMANHO $real: $png" >&2; fail=1; }
        else
            echo "FALHOU: $size $name (veja $out/$size/$name.log)" >&2
            fail=1
        fi
    done
done
[ $fail = 0 ] && echo "capturas em $out"
exit $fail
