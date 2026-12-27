#!/usr/bin/env bash
# Cria o sysroot Debian 10 (arm64, glibc 2.28, SDL2 2.0.9) do cross-build.
# Uso: tools/make-sysroot.sh [PASTA]
#      padrao: $RADIOLOG_SYSROOT ou /opt/radiolog/sysroot-buster
# Requer (Ubuntu/Debian): mmdebstrap, debian-archive-keyring, python3, uidmap.
# Nao precisa de root se a pasta for gravavel pelo usuario. Baixa cerca de
# 100 MB de archive.debian.org. Nunca escreve sobre uma pasta com conteudo.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dest=${1:-${RADIOLOG_SYSROOT:-/opt/radiolog/sysroot-buster}}
keyring=/usr/share/keyrings/debian-archive-removed-keys.gpg
mirror=${RADIOLOG_DEBIAN_MIRROR:-http://archive.debian.org/debian}

fail() { echo "ERRO: $*" >&2; exit 1; }
command -v mmdebstrap >/dev/null || fail "instale o mmdebstrap"
command -v python3 >/dev/null || fail "instale o python3"
[ -f "$keyring" ] || fail "instale o debian-archive-keyring ($keyring ausente)"
if [ -d "$dest" ] && [ -n "$(ls -A "$dest")" ]; then
    fail "$dest ja tem conteudo; apague-a ou escolha outra pasta"
fi
mkdir -p "$dest" || fail "sem permissao para criar $dest"
[ -w "$dest" ] || fail "sem permissao de escrita em $dest"

# Pela saida em tar o mmdebstrap funciona sem root; a extracao e do usuario.
# Release antiga: a data de validade ja passou, a assinatura continua conferida.
mmdebstrap --variant=extract --architectures=arm64 --format=tar \
    --aptopt='Acquire::Check-Valid-Until "false"' \
    --keyring="$keyring" \
    --include=libc6-dev,libgcc-8-dev,libstdc++-8-dev,linux-libc-dev,libsdl2-dev \
    buster - "deb $mirror buster main" |
    tar -xf - -C "$dest" --no-same-owner --exclude='./dev/*' --delay-directory-restore
# Pastas somente leitura impediriam apagar o sysroot depois.
chmod -R u+w "$dest"
python3 "$here/fixlinks.py" "$dest"
[ -d "$dest/usr/include/SDL2" ] || fail "sysroot incompleto"
echo "sysroot pronto em $dest"
