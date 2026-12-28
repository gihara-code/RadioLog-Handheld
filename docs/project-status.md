# Estado do projeto

## Versão 0.1.2 (2026-12-27)
X55: A/B e X/Y seguiam a posição do DualSense virtual, não as letras impressas (relatado no aparelho). Corrigido em `platform/sdl_platform.cpp`. Host 22/22, ASan+UBSan 22/22.

## Versão 0.1.1 (2026-12-27)
Detecção automática da pasta de gravações do SDR++. Host 22/22, ASan+UBSan 22/22, cross aarch64 aprovado. Instalada no RG35XX H e no X55; nos dois a pasta foi detectada (`device-testing.md`).

## Versão 0.1.0 (2026-12-26)
Entregue. Relatório: [RELEASE-v0.1.0.md](RELEASE-v0.1.0.md).

- WP0 a WP8, integração e desempenho no RG35XX H: feitos.
- Revisões 01 (arquitetura), 02 (design) e 03 (entrega): corrigidas (`docs/reviews/`).
- Host 21/21, ASan+UBSan 21/21, cross aarch64 aprovado no `check-binary.sh` (GLIBC_2.27).

## Pendências
- Não testado em aparelho: suspensão/retomada, R36S, Air X, botões, som e reprodução no X55, tamanho Full HD, cartão FAT/exFAT.
- Sem teste automático na UI: fila do Player e troca de pasta.
- Som não conferido por audição; bateria e temperatura não medidas.
- Um engasgo de 367 ms numa reindexação de 5001 itens, não repetido (`docs/benchmarks.md`).
- UBSan acusa estouro de inteiro em `third_party/dr_libs/dr_flac.h` com FLAC corrompido (código de terceiros).
- `WarnActiveStale` usa relógio de parede (só informativo).
- Anotações de excluídas têm contagem e CSV, sem lista na tela.
- Repositório não publicado; o fonte segue dentro do pacote.
