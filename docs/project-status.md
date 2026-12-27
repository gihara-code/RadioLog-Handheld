# Estado do projeto

## Marcos
- -1 acesso e diagnóstico: feito (`docs/device-testing.md`).
- 0 arquitetura e design: feito e aprovado.
- WP0 a WP8: commitados.
- Integração e desempenho no RG35XX H: feito (`docs/device-testing.md`, `docs/benchmarks.md`).

## Build (do zero, 2026-12-26)
Host 18/18, ASan+UBSan 18/18, cross aarch64 com `check-binary.sh` (GLIBC_2.27), capturas do PC geradas.

## Pendências
- Não testado: suspensão/retomada, R36S, X55, Air X, tamanhos Wide e Full HD em aparelho.
- Um engasgo de 367 ms (2 de 10 apertos sem quadro em 0,46 s) numa reindexação de 5001 itens; não se repetiu (`docs/benchmarks.md`).
- Chip "exclusão pendente" não implementado: exige expor o diário da exclusão ao catálogo (mudança de header). Hoje o diário é resolvido numa varredura seguinte.
- UBSan acusa estouro de inteiro em `third_party/dr_libs/dr_flac.h` com FLAC corrompido (só registra).
- Varredura de MP3 VBR é sob demanda (desvia da arquitetura §4).
- `architecture.md`: fonte é Apache-2.0; launcher é `RadioLog.sh`; doc é `build.md`.
- `decisions.md`: registrar as regras de exclusão mais restritas (estado complete/incomplete, só wav/mp3/flac, symlink/hardlink/`.rldel`/duplicata bloqueiam).
- `WarnActiveStale` usa relógio de parede (só informativo).
