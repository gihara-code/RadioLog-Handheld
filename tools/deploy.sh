#!/usr/bin/env bash
# Pipeline: testar -> compilar -> empacotar -> transferir -> instalar ->
# executar -> coletar. Roda em Linux, WSL ou Git Bash (compila pelo WSL e usa o
# ssh do Windows).
#
# RADIOLOG_DEVICE=usuario@aparelho tools/deploy.sh [opcoes]
#   --prefix PASTA   destino (padrao /storage/roms/ports)
#   --no-test        pula os testes no PC
#   --no-build       usa o pacote que ja esta em dist/
#   --run            abre o app depois de instalar
#   --script TEXTO   roteiro de botoes (RADIOLOG_SCRIPT); implica --run
#   --collect        traz logs e dados do sistema (tools/collect.sh)
set -euo pipefail
cd "$(dirname "$0")/.."
. tools/lib-device.sh
require_device

prefix=/storage/roms/ports
test=1 build=1 run=0 collect=0 script=
while [ $# -gt 0 ]; do
    case $1 in
        --prefix) prefix=${2:?}; shift 2 ;;
        --no-test) test=0; shift ;;
        --no-build) build=0; shift ;;
        --run) run=1; shift ;;
        --script) script=${2:?}; run=1; shift 2 ;;
        --collect) collect=1; shift ;;
        *) echo "opcao desconhecida: $1" >&2; exit 2 ;;
    esac
done

# Ferramentas de build: aqui se existirem, senao no WSL.
linux() {
    if command -v cmake >/dev/null 2>&1 && command -v clang >/dev/null 2>&1; then
        bash "$@"
    else
        MSYS_NO_PATHCONV=1 wsl.exe -d "${RADIOLOG_WSL:-Ubuntu}" --cd "$(pwd -W)" -- bash "$@"
    fi
}

[ $test = 1 ] && linux tools/build-host.sh
[ $build = 1 ] && linux tools/package.sh
package=$(ls -t dist/radiolog-*-aarch64.tar.gz 2>/dev/null | head -1)
[ -n "$package" ] || { echo "ERRO: nenhum pacote em dist/" >&2; exit 1; }
name=$(basename "$package" .tar.gz)
stage=/tmp/radiolog-deploy

echo "== transferindo $name"
remote "rm -rf $stage && mkdir -p $stage && tar -xzf - -C $stage" <"$package"
echo "== instalando em $prefix"
remote "bash $stage/$name/radiolog/install.sh --prefix $(quote "$prefix") && rm -rf $stage"

if [ $run = 1 ]; then
    echo "== abrindo o app"
    env=
    [ -n "$script" ] && env="RADIOLOG_SCRIPT=$(quote "$script")"
    remote "$env setsid bash $(quote "$prefix/RadioLog.sh") </dev/null >/dev/null 2>&1 &"
    sleep 5
    remote 'pidof radiolog >/dev/null && echo "em execucao" || echo "nao esta em execucao (veja o log)"'
fi
[ $collect = 1 ] && bash tools/collect.sh
exit 0
