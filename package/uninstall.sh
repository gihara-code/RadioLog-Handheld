#!/bin/bash
# Remove o programa. Anotacoes e ajustes ficam, a menos que se peca --purge.
# As gravacoes e os CSV exportados nunca sao tocados.
# Uso: uninstall.sh [--prefix PASTA] [--purge [--discard-pending]]
# --discard-pending esquece uma exclusao pela metade; os arquivos *.rldel ficam
# na pasta das gravacoes (renomeie, tirando o .rldel, para recupera-los).
set -euo pipefail

fail() { echo "ERRO: $*" >&2; exit 1; }

main() {
    local prefix=${RADIOLOG_PREFIX:-/storage/roms/ports} purge=0 discard=0
    local data=${RADIOLOG_DATA_DIR:-/storage/.config/radiolog}
    local cache=${RADIOLOG_CACHE_DIR:-/storage/.cache/radiolog}
    while [ $# -gt 0 ]; do
        case $1 in
            --prefix) prefix=${2:?--prefix precisa de uma pasta}; shift 2 ;;
            --purge) purge=1; shift ;;
            --discard-pending) discard=1; shift ;;
            *) fail "opcao desconhecida: $1" ;;
        esac
    done

    local dest="$prefix/radiolog" exe
    if [ -e "$dest" ]; then
        [ -f "$dest/VERSION" ] || fail "$dest nao parece ser o RadioLog"
        for exe in /proc/[0-9]*/exe; do
            if [ "$exe" -ef "$dest/radiolog" ]; then fail "o RadioLog esta aberto; feche-o antes"; fi
        done
    fi
    # Um diario pendente e o unico registro de uma exclusao pela metade.
    if [ $purge = 1 ] && [ $discard = 0 ] && [ -e "$data/delete-journal.json" ]; then
        echo "Exclusao pendente nestas pastas:" >&2
        sed -n 's/^ *"folder": "\(.*\)",\{0,1\}$/  \1/p' "$data/delete-journal.json" | sort -u >&2
        fail "deixe a pasta (cartao) disponivel e abra o RadioLog uma vez; ou use --discard-pending (os arquivos .rldel ficam)"
    fi

    rm -rf "$dest" "$dest.new" "$dest.old"
    rm -f "$prefix/RadioLog.sh" "$prefix/RadioLog.sh.new"

    if [ $purge = 1 ]; then
        # So os arquivos do app: uma pasta apontada por engano nao e esvaziada.
        rm -f "$data"/annotations*.jsonl* "$data"/settings.json* "$data"/delete-journal.json*
        rm -f "$cache"/catalog-*.jsonl*
        rm -rf "$cache/waveforms" "$cache/logs"
        rmdir "$data" "$cache" 2>/dev/null || true
        echo "Programa, anotacoes, ajustes e cache removidos."
    else
        echo "Programa removido. Anotacoes e ajustes mantidos em $data"
    fi
    sync
}

main "$@"
exit
