#!/usr/bin/env bash
# Traz do aparelho os logs, a versao instalada, dados do sistema e, se o app
# estiver aberto, amostras de memoria e CPU. Nunca copia gravacoes, anotacoes
# nem os JSON do SDR++.
#
# RADIOLOG_DEVICE=usuario@aparelho tools/collect.sh [--prefix PASTA] [--measure SEG]
# Saida: out/collect-<data>/ (ignorada pelo git; pode conter nomes de arquivos).
set -euo pipefail
cd "$(dirname "$0")/.."
. tools/lib-device.sh
require_device

prefix=/storage/roms/ports measure=0
while [ $# -gt 0 ]; do
    case $1 in
        --prefix) prefix=${2:?}; shift 2 ;;
        --measure) measure=${2:?}; shift 2 ;;
        *) echo "opcao desconhecida: $1" >&2; exit 2 ;;
    esac
done
case $measure in *[!0-9]*) echo "--measure pede segundos" >&2; exit 2 ;; esac

out=out/collect-$(date +%Y%m%d-%H%M%S)
mkdir -p "$out"

remote "bash -s -- $(quote "$prefix")" >"$out/sistema.txt" <<'REMOTE'
echo "versao instalada: $(cat "$1/radiolog/VERSION" 2>/dev/null || echo nenhuma)"
echo "kernel: $(uname -r) $(uname -m)"
grep -E '^(NAME|VERSION|HW_DEVICE)=' /etc/os-release
tr '\0' ' ' </proc/device-tree/model; echo
grep -E '^(MemTotal|MemAvailable):' /proc/meminfo
df -h /storage | tail -1
REMOTE

# Logs do launcher (atual e anteriores), se houver.
if remote 'test -d /storage/.cache/radiolog/logs'; then
    remote 'tar -C /storage/.cache/radiolog --exclude=lock -cf - logs' | tar -xf - -C "$out"
else
    echo "sem logs"
fi

if [ "$measure" -gt 0 ]; then
    # CPU em % de um nucleo, pela diferenca de utime+stime em /proc.
    remote "bash -s -- $measure" >"$out/medidas.txt" <<'REMOTE'
pid=$(pidof radiolog) || { echo "app fechado"; exit 0; }
pid=${pid%% *}
hz=$(getconf CLK_TCK 2>/dev/null || echo 100)
ticks() { awk '{ sub(/^.*\) /, ""); print $12 + $13 }' "/proc/$pid/stat"; }
a=$(ticks)
sleep "$1"
[ -d "/proc/$pid" ] || { echo "app fechou durante a medida"; exit 0; }
b=$(ticks)
awk -v d=$((b - a)) -v hz="$hz" -v s="$1" 'BEGIN { printf "cpu: %.1f %% de um nucleo em %d s\n", d * 100 / hz / s, s }'
grep -E '^(VmRSS|VmHWM|Threads):' "/proc/$pid/status"
REMOTE
    cat "$out/medidas.txt"
fi
echo "coletado em $out"
