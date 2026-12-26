# Funcoes comuns de deploy.sh e collect.sh (para "source").
# O alvo vem sempre de RADIOLOG_DEVICE (ex.: root@endereco); nada fica no repo.

require_device() {
    [ -n "${RADIOLOG_DEVICE:-}" ] || { echo "ERRO: defina RADIOLOG_DEVICE=usuario@aparelho" >&2; exit 2; }
}

remote() {
    ssh -o BatchMode=yes -o ConnectTimeout=8 "$RADIOLOG_DEVICE" "$@"
}

# Aspas para o shell remoto.
quote() { printf '%q' "$1"; }
