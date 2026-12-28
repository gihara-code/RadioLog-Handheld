#!/usr/bin/env bash
# Compila para aarch64 e monta o pacote de instalacao (Linux ou WSL).
# Uso: tools/package.sh [--no-build]
# Saida: dist/radiolog-<versao>-aarch64.tar.gz (+ .sha256) e a pasta extraida.
set -euo pipefail
cd "$(dirname "$0")/.."

build=1
[ "${1:-}" = --no-build ] && build=0
[ $build = 1 ] && bash tools/build-device.sh
bin=build-device/radiolog
[ -f "$bin" ] || { echo "ERRO: $bin ausente" >&2; exit 1; }
# Antes do strip: a conferencia precisa dos simbolos.
bash tools/check-binary.sh "$bin"

version=$(sed -n 's/^project(radiolog VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$version" ] || { echo "ERRO: versao nao encontrada no CMakeLists.txt" >&2; exit 1; }
name=radiolog-$version-aarch64
stage=dist/$name
rm -rf "$stage" "dist/$name.tar.gz"
mkdir -p "$stage/radiolog/res/fonts" "$stage/radiolog/licenses"

llvm-strip -o "$stage/radiolog/radiolog" "$bin"
cp res/fonts/*.ttf res/fonts/LICENSE-* "$stage/radiolog/res/fonts/"
cp package/install.sh package/update.sh package/uninstall.sh "$stage/radiolog/"
cp package/RadioLog.sh "$stage/"
echo "$version" >"$stage/radiolog/VERSION"

# Toda licenca de codigo que vai no binario; falta de uma delas aborta.
licenses=$stage/radiolog/licenses
cp LICENSE "$licenses/RadioLog-GPL-3.0.txt"
cp third_party/nlohmann/LICENSE.MIT "$licenses/nlohmann-json.txt"
cp third_party/dr_libs/LICENSE "$licenses/dr_libs.txt"
cp third_party/sonic/LICENSE "$licenses/sonic.txt"
cp third_party/imgui/LICENSE.txt "$licenses/imgui.txt"
cp third_party/stb/LICENSE "$licenses/stb.txt"
cp res/fonts/LICENSE-Roboto.txt "$licenses/Roboto.txt"
cp third_party/VERSIONS.md "$licenses/VERSIONS.md"
cat >"$licenses/NOTICE.txt" <<'NOTICE'
RadioLog Handheld: GPL-3.0 (RadioLog-GPL-3.0.txt).
Codigo de terceiros no binario e suas licencas: VERSIONS.md e os arquivos desta pasta.
libstdc++ e libgcc (GCC 8) sao ligadas estaticamente: GPL-3.0 com a
GCC Runtime Library Exception 3.1.
SDL2, OpenGL ES e glibc sao os do sistema e nao acompanham o pacote.

Codigo-fonte correspondente a este binario (GPL-3.0, secao 6):
  radiolog/source/radiolog-VERSAO-src.tar.gz, dentro deste pacote e da
  pasta instalada no aparelho. Compilacao: docs/build.md do arquivo.
O fonte tambem esta em https://github.com/gihara-code/RadioLog-Handheld.
Quem repassar o binario deve repassar tambem o fonte correspondente.
NOTICE

epoch=${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct 2>/dev/null || echo 0)}

# Fonte correspondente: os arquivos rastreados, como estao na arvore compilada
# (sem as capturas, que nao entram no build).
source_list() {
    if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        git ls-files -z -- . ':!docs/screenshots'
    else
        find . -type f ! -path './build*' ! -path './dist/*' ! -path './out/*' \
            ! -path './docs/screenshots/*' ! -path '*/__pycache__/*' -printf '%P\0'
    fi
}
commit=$(git rev-parse HEAD 2>/dev/null || echo "desconhecido (compilado sem git)")
[ -z "$(git status --porcelain --untracked-files=no 2>/dev/null)" ] || commit="$commit (com alteracoes locais)"
mkdir -p "$stage/radiolog/source"
source_list | LC_ALL=C sort -z |
    tar --null --no-recursion --files-from=- --owner=0 --group=0 --numeric-owner --mtime="@$epoch" \
        --mode='u+rwX,go+rX,go-w' --transform="s,^,radiolog-$version/," -cf - |
    gzip -n9 >"$stage/radiolog/source/radiolog-$version-src.tar.gz"
sed -i "s/VERSAO/$version/" "$licenses/NOTICE.txt"
echo "Commit: $commit" >>"$licenses/NOTICE.txt"

# Caminhos sem espacos dentro de radiolog/; RadioLog.sh tambem.
(cd "$stage" && find RadioLog.sh radiolog -type f ! -name SHA256SUMS | LC_ALL=C sort |
    xargs sha256sum >radiolog/SHA256SUMS)

tar -C dist --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$epoch" \
    --mode='u+rwX,go+rX,go-w' -cf - "$name" | gzip -n9 >"dist/$name.tar.gz"
(cd dist && sha256sum "$name.tar.gz" >"$name.tar.gz.sha256")
echo "pacote: dist/$name.tar.gz"
