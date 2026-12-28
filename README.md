# RadioLog Handheld

Biblioteca de radioescuta para portáteis com ROCKNIX: cataloga, toca e anota as gravações do SDR++ Handheld 0.9. Funciona sem rede e só com os botões do aparelho. Não controla o receptor e não altera os arquivos de áudio nem os JSON do SDR++ (exceto quando você exclui uma gravação).

## Recursos

- Biblioteca com ordenação, pesquisa e filtros; visão por gravação ou por sessão.
- Player de WAV, MP3 e FLAC com busca, velocidade, forma de onda e marcadores de eventos; partes de uma sessão tocam em sequência.
- Anotações próprias: emissora, país, idioma, SINPO, avaliação, etiquetas e comentário.
- Exportação em CSV e exclusão com dupla confirmação.

## Aparelhos

Um único binário AArch64 (ARMv8.0-A, glibc 2.28 ou mais nova).

| Aparelho | Tela | Situação |
|---|---|---|
| Anbernic RG35XX H | 640x480 | aparelho de teste |
| R36S | 640x480 | prevista, não confirmada |
| Powkiddy X55 | 1280x720 | prevista, não confirmada |
| Mangmi Air X | 1920x1080 | prevista, não confirmada |

## Documentação

- [Instalação, atualização e remoção](docs/install.md)
- [Como usar](docs/usage.md)
- [Versão 0.1.0: relatório e testes de aceitação](docs/RELEASE-v0.1.0.md)
- [Compilação e testes](docs/build.md)
- [Arquitetura](docs/architecture.md)

## Licença

GPL-3.0, como o SDR++ (arquivo [LICENSE](LICENSE)). Código de terceiros e licenças: [third_party/VERSIONS.md](third_party/VERSIONS.md). O pacote leva os textos em `radiolog/licenses/` e o código-fonte correspondente em `radiolog/source/`. Os pacotes prontos estão nas [Releases](https://github.com/gihara-code/RadioLog-Handheld/releases).
