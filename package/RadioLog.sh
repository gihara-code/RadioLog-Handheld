#!/bin/bash
# RadioLog Handheld: entrada do menu Ports (ROCKNIX). Wayland nativo e
# PulseAudio; nao precisa de PortMaster nem de gptokeyb.
# Uso: fica em roms/ports/ ao lado da pasta radiolog/.

SELF=$(readlink -f "$0" 2>/dev/null || echo "$0")
APPDIR="$(cd "$(dirname "$SELF")" && pwd)/radiolog"

# Logs ficam no cache: sobrevivem a atualizacoes e podem ser apagados.
LOGDIR=${RADIOLOG_LOG_DIR:-${RADIOLOG_CACHE_DIR:-/storage/.cache/radiolog}/logs}
mkdir -p "$LOGDIR" 2>/dev/null || { LOGDIR=/tmp/radiolog-logs; mkdir -p "$LOGDIR"; }
LOG="$LOGDIR/radiolog.log"

# Uma instancia so: dois apps escreveriam as mesmas anotacoes.
if command -v flock >/dev/null 2>&1; then
    exec 9>"$LOGDIR/lock"
    flock -n 9 || exit 0
fi

# Uma execucao por arquivo; guarda as 5 ultimas.
for i in 3 2 1; do
    [ -f "$LOG.$i" ] && mv -f "$LOG.$i" "$LOG.$((i + 1))"
done
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.1"

# Sessao do compositor, quando o script e iniciado fora dela (ex.: por SSH).
for d in "${XDG_RUNTIME_DIR:-}" /var/run/0-runtime-dir /run/0-runtime-dir /run/user/0; do
    [ -n "$d" ] && [ -d "$d" ] && { export XDG_RUNTIME_DIR="$d"; break; }
done
if [ -z "${WAYLAND_DISPLAY:-}" ]; then
    for s in "${XDG_RUNTIME_DIR:-/nonexistent}"/wayland-*; do
        [ -S "$s" ] && { export WAYLAND_DISPLAY="${s##*/}"; break; }
    done
fi
[ -n "${WAYLAND_DISPLAY:-}" ] && export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-wayland}"
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-pulseaudio}"
db=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt
[ -z "${SDL_GAMECONTROLLERCONFIG_FILE:-}" ] && [ -f "$db" ] && export SDL_GAMECONTROLLERCONFIG_FILE="$db"

{
    echo "RadioLog $(cat "$APPDIR/VERSION" 2>/dev/null) - $(date)"
    echo "kernel $(uname -r); video=${SDL_VIDEODRIVER:-auto} audio=$SDL_AUDIODRIVER wayland=${WAYLAND_DISPLAY:-nenhum}"
} >"$LOG" 2>&1

cd "$APPDIR" || { echo "pasta ausente: $APPDIR" >>"$LOG"; exit 1; }
[ -x ./radiolog ] || chmod +x ./radiolog

./radiolog "$@" >>"$LOG" 2>&1 &
pid=$!
trap 'kill -TERM "$pid" 2>/dev/null' TERM INT HUP
wait "$pid"
status=$?
# Um sinal interrompe o wait: espera o app terminar de salvar.
while kill -0 "$pid" 2>/dev/null; do
    wait "$pid"
    status=$?
done
echo "saida: $status - $(date)" >>"$LOG"
exit "$status"
