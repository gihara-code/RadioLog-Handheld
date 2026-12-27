# Estado do projeto

## Marcos
- -1 acesso e diagnóstico: feito (`docs/device-testing.md`).
- 0 arquitetura e design: feito e aprovado.
- WP0 a WP8: commitados.
- Integração e desempenho no RG35XX H: feito (`docs/device-testing.md`, `docs/benchmarks.md`).

- Revisão 01 (`docs/reviews/review-01-architecture.md`): corrigida e validada no RG35XX H.

## Build (2026-12-26)
Host 20/20, ASan+UBSan 20/20, cross aarch64 com `check-binary.sh` (GLIBC_2.27).

## Pendências
- Não testado em aparelho: suspensão/retomada, R36S, X55, Air X, tamanhos Wide e Full HD, cartão FAT/exFAT (R1-10; detalhes em `device-testing.md`).
- Sem teste automático na UI: fila do Player e troca de pasta (o diálogo de exclusão tem `tests/test_delete_flow.cpp`).
- Um engasgo de 367 ms (2 de 10 apertos sem quadro em 0,46 s) numa reindexação de 5001 itens; não se repetiu (`docs/benchmarks.md`).
- Chip "exclusão pendente" não implementado: desnecessário (D8); o que fica pendente aparece em um aviso.
- UBSan acusa estouro de inteiro em `third_party/dr_libs/dr_flac.h` com FLAC corrompido (só registra; código de terceiros).
- `WarnActiveStale` usa relógio de parede (só informativo).
- Anotações de excluídas têm contagem e CSV, sem lista na tela.
