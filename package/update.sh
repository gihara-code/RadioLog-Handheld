#!/bin/bash
# Atualiza uma instalacao existente com o pacote extraido; preserva os dados.
# Uso: radiolog/update.sh [--prefix PASTA]
set -euo pipefail

prefix=${RADIOLOG_PREFIX:-/storage/roms/ports}
[ "${1:-}" = --prefix ] && prefix=${2:?--prefix precisa de uma pasta}
[ -f "$prefix/radiolog/VERSION" ] || { echo "ERRO: nada instalado em $prefix; use install.sh" >&2; exit 1; }
exec bash "$(dirname "$0")/install.sh" "$@"
