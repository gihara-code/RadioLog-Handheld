#!/bin/bash
# install.sh e uninstall.sh em pastas temporarias. Uso: tests/package_scripts.sh [raiz do repo]
set -u
root=${1:-$(cd "$(dirname "$0")/.." && pwd)}
tmp=$(mktemp -d /tmp/radiolog-pkg-XXXXXX)
trap 'rm -rf "$tmp"' EXIT
failures=0
check() { local what=$1; shift; "$@" || { echo "FALHOU: $what" >&2; failures=$((failures + 1)); }; }

pkg=$tmp/pkg
mkdir -p "$pkg/radiolog" "$tmp/bin"
cp "$root/package/install.sh" "$root/package/uninstall.sh" "$pkg/radiolog/"
echo "#!/bin/sh" >"$pkg/RadioLog.sh"
echo novo >"$pkg/radiolog/radiolog"
echo 2.0 >"$pkg/radiolog/VERSION"
(cd "$pkg" && sha256sum RadioLog.sh radiolog/radiolog radiolog/VERSION >radiolog/SHA256SUMS)

# R1-13: atualizacao interrompida deixou so radiolog.old e a nova copia falha.
ports=$tmp/ports
mkdir -p "$ports/radiolog.old"
echo 1.0 >"$ports/radiolog.old/VERSION"
echo velho >"$ports/radiolog.old/radiolog"
printf '#!/bin/sh\n[ "$1" = -R ] && { mkdir -p "$3"; exit 1; }\nexec /bin/cp "$@"\n' >"$tmp/bin/cp"
chmod +x "$tmp/bin/cp"
PATH="$tmp/bin:$PATH" bash "$pkg/radiolog/install.sh" --prefix "$ports" >/dev/null 2>&1
check "instalacao com copia falha deve falhar" [ $? != 0 ]
check "a versao antiga volta a radiolog/" grep -qx velho "$ports/radiolog/radiolog"
check "nao sobra radiolog.new" [ ! -e "$ports/radiolog.new" ]
bash "$pkg/radiolog/install.sh" --prefix "$ports" >/dev/null 2>&1
check "instalacao normal depois" grep -qx novo "$ports/radiolog/radiolog"
check "nao sobra radiolog.old" [ ! -e "$ports/radiolog.old" ]

# R1-02: --purge com exclusao pendente diz a pasta e tem saida explicita.
data=$tmp/data cache=$tmp/cache rec=$tmp/gravacoes
mkdir -p "$data" "$cache" "$rec"
printf '{\n  "entries": [\n    {\n      "folder": "%s",\n      "metadata": "a.json"\n    }\n  ],\n  "version": 1\n}\n' "$rec" >"$data/delete-journal.json"
echo x >"$rec/a.json.rldel"
run() { RADIOLOG_DATA_DIR="$data" RADIOLOG_CACHE_DIR="$cache" bash "$root/package/uninstall.sh" --prefix "$ports" "$@" 2>&1; }
out=$(run --purge)
check "--purge recusado" [ $? != 0 ]
check "a recusa cita a pasta" grep -qF "$rec" <<<"$out"
check "a recusa cita --discard-pending" grep -qF -- --discard-pending <<<"$out"
check "diario intacto" [ -f "$data/delete-journal.json" ]
run --purge --discard-pending >/dev/null
check "--discard-pending conclui" [ $? = 0 ]
check "diario removido" [ ! -e "$data/delete-journal.json" ]
check "arquivos da gravacao nunca sao apagados" [ -f "$rec/a.json.rldel" ]

[ $failures = 0 ] && echo OK
exit $((failures != 0))
