#!/bin/bash
# Instala ou atualiza o RadioLog a partir do pacote extraido.
# Uso: radiolog/install.sh [--prefix PASTA]   (padrao /storage/roms/ports)
# So troca o programa: anotacoes, ajustes, cache e gravacoes nao sao tocados.
set -euo pipefail

fail() { echo "ERRO: $*" >&2; exit 1; }

main() {
    local src pkg prefix=${RADIOLOG_PREFIX:-/storage/roms/ports}
    src="$(cd "$(dirname "$0")" && pwd)"
    pkg="$(dirname "$src")"
    while [ $# -gt 0 ]; do
        case $1 in
            --prefix) prefix=${2:?--prefix precisa de uma pasta}; shift 2 ;;
            *) fail "opcao desconhecida: $1" ;;
        esac
    done
    [ -f "$src/radiolog" ] && [ -f "$pkg/RadioLog.sh" ] || fail "rode a partir do pacote extraido"
    (cd "$pkg" && sha256sum -c radiolog/SHA256SUMS >/dev/null) || fail "pacote corrompido (SHA256SUMS)"

    mkdir -p "$prefix"
    local dest="$prefix/radiolog"
    # Atualizacao interrompida entre os dois mv: a antiga e a unica copia.
    if [ ! -e "$dest" ] && [ -f "$dest.old/VERSION" ]; then
        mv "$dest.old" "$dest"
        echo "Versao anterior restaurada em $dest"
    fi
    if [ -e "$dest" ]; then
        [ "$src" -ef "$dest" ] && fail "este ja e o programa instalado; rode o install.sh de um pacote novo"
        [ -f "$dest/VERSION" ] || fail "$dest existe e nao parece ser o RadioLog"
        local exe
        for exe in /proc/[0-9]*/exe; do
            if [ "$exe" -ef "$dest/radiolog" ]; then fail "o RadioLog esta aberto; feche-o antes"; fi
        done
        echo "Atualizando $(cat "$dest/VERSION") -> $(cat "$src/VERSION")"
    else
        echo "Instalando $(cat "$src/VERSION")"
    fi

    # Copia ao lado e troca por rename: uma falha deixa a versao anterior.
    rm -rf "$dest.new" "$dest.old"
    copy() {
        cp -R "$src" "$dest.new" && chmod +x "$dest.new/radiolog" "$dest.new"/*.sh &&
            cp "$pkg/RadioLog.sh" "$prefix/RadioLog.sh.new" && chmod +x "$prefix/RadioLog.sh.new"
    }
    if ! copy; then
        rm -rf "$dest.new" "$prefix/RadioLog.sh.new"
        fail "nao foi possivel copiar o programa (cartao cheio?); nada mudou"
    fi
    # No cartao antes da troca: uma queda de energia nao deixa o binario truncado.
    sync
    [ -e "$dest" ] && mv "$dest" "$dest.old"
    if ! mv "$dest.new" "$dest"; then
        [ -e "$dest.old" ] && mv "$dest.old" "$dest"
        fail "nao foi possivel instalar em $dest"
    fi
    mv -f "$prefix/RadioLog.sh.new" "$prefix/RadioLog.sh"
    rm -rf "$dest.old"
    sync
    echo "Pronto: $prefix/RadioLog.sh"
}

main "$@"
exit
