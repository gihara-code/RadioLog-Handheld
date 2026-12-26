#!/usr/bin/env bash
# Confere um executavel aarch64: dependencias, tetos de glibc e ISA ARMv8.0-A.
# Uso: tools/check-binary.sh <binario>   (use o binario antes do strip: os
# simbolos de mapeamento separam codigo de dados na desmontagem)
set -euo pipefail
[ $# = 1 ] && [ -f "$1" ] || { echo "uso: $0 <binario>" >&2; exit 2; }
bin=$1
max_glibc=2.28
allowed='libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 libSDL2-2.0.so.0 libGLESv2.so.2 ld-linux-aarch64.so.1'
fail=0
error() { echo "FALHA: $*" >&2; fail=1; }

llvm-readelf -h "$bin" | grep -q 'Machine:.*AArch64' || { echo "FALHA: nao e aarch64" >&2; exit 1; }

needed=$(llvm-readelf -d "$bin" | sed -n 's/.*(NEEDED).*\[\(.*\)\].*/\1/p')
for lib in $needed; do
    case " $allowed " in
        *" $lib "*) ;;
        *) error "dependencia nao permitida: $lib" ;;
    esac
done

versions=$(llvm-readelf --version-info "$bin")
glibc=$(grep -o 'GLIBC_[0-9][0-9.]*' <<<"$versions" | sed 's/GLIBC_//' | sort -Vu | tail -1 || true)
if [ -n "$glibc" ] && [ "$(printf '%s\n%s\n' "$glibc" "$max_glibc" | sort -V | tail -1)" != "$max_glibc" ]; then
    error "exige GLIBC_$glibc (teto $max_glibc)"
fi
grep -q 'GLIBCXX_\|CXXABI_' <<<"$versions" && error "libstdc++ deveria ser estatica"

# So FP e NEON ligados: LSE, RDM, dotprod, CRC, crypto, FP16 etc. saem como
# <unknown> ou como .inst. Dicas (bti, paciasp) sao NOP no ARMv8.0 e passam.
# Unica excecao: o "cntd" (SVE) do unwinder da libgcc estatica, que so roda se
# o unwind info citar o registrador VG, coisa que codigo ARMv8.0 nao faz.
unwinder='^<(execute_stack_op|uw_update_context|uw_update_context_1|_Unwind_GetGR)>:$'
# Uma linha "funcao endereco: instrucao" por instrucao que interessa.
suspects() { awk -v pattern="$1" '/^[0-9a-f]+ <.*>:$/ { f = substr($0, index($0, "<")); next }
    $0 ~ pattern { print f, $0 }'; }
cntd=$(llvm-objdump -d --no-show-raw-insn "$bin" | suspects '[[:space:]]cntd[[:space:]]' |
    awk -v ok="$unwinder" '$1 ~ ok { print $2 }')
bad=$(llvm-objdump -d --no-show-raw-insn --mattr=-all,+v8a,+fp-armv8,+neon "$bin" |
    suspects '<unknown>|[[:space:]][.]inst[[:space:]]' |
    awk -v skip="$cntd" 'BEGIN { split(skip, list); for (i in list) known[list[i]] = 1 } !($2 in known)')
[ -z "$bad" ] || { error "instrucoes fora do ARMv8.0-A:"; head -10 <<<"$bad" >&2; }

[ $fail = 0 ] || exit 1
echo "OK: $bin (GLIBC_${glibc:-?}; $(echo $needed))"
