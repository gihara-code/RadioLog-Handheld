# RadioLog Handheld v0.1.0

Data: 2026-12-26. Biblioteca, player e caderno de escuta para as gravações do SDR++ Handheld 0.9 em portáteis com ROCKNIX.

## Funcionalidades

- Lista por gravação ou por sessão, ordenação, pesquisa e filtros; atualização sozinha quando a pasta muda.
- Player WAV, MP3 e FLAC: busca, velocidade de 0,5x a 2x sem mudar o tom, forma de onda, marcadores de eventos, partes em sequência, arquivos de 2 GB ou mais.
- Detalhes completos do JSON; dado ausente aparece como "Não informado", nunca como zero.
- Anotações próprias (avaliação, emissora, país, idioma, SINPO, etiquetas, comentário), gravadas na hora.
- CSV em UTF-8, com escolha sobre a localização antes de criar o arquivo.
- Exclusão com duas confirmações, recuperável se interrompida.
- Só botões, offline, interface em pt-BR; três tamanhos de interface.

## Arquitetura e decisões

C++17, SDL2 do sistema, OpenGL ES 3 e Dear ImGui. Módulos `core` (dados), `audio`, `platform` e `ui`; disco fora da thread principal; tela redesenhada só quando muda. Detalhes em [architecture.md](architecture.md) e [decisions.md](decisions.md).

- SDL2 e GLES são os do ROCKNIX (não empacotados); nada é instalado no sistema.
- Decodificadores embutidos (dr_libs) e Sonic para a velocidade.
- Anotações em JSONL próprio, sem banco; os JSON do SDR++ nunca são reescritos.
- `recordings.jsonl` é atualizado com um protocolo que convive com o SDR++ (D7); exclusão em duas fases (D8).

## Dependências e licenças

| Componente | Licença |
|---|---|
| RadioLog Handheld | GPL-3.0 |
| Dear ImGui 1.92.9b, nlohmann/json 3.12.0 | MIT |
| dr_wav, dr_mp3, dr_flac; stb_image_write | domínio público ou MIT(-0) |
| Sonic; fonte Roboto Medium | Apache-2.0 |
| libstdc++ e libgcc (GCC 8), estáticas | GPL-3.0 com exceção de runtime |
| SDL2 (zlib), OpenGL ES, glibc | do sistema, fora do pacote |
| doctest (só testes) | MIT |

Textos em `radiolog/licenses/`; versões em `third_party/VERSIONS.md`.

## Binário universal

Um executável AArch64 para todos os aparelhos: `-march=armv8-a` (ajuste para Cortex-A35, correção 843419 do A53), glibc do sysroot Debian 10 (exige GLIBC 2.27), sem extensões posteriores ao ARMv8.0, conferido por `tools/check-binary.sh`. Depende apenas de libc, libm, libdl, libpthread, SDL2 e GLESv2.

## Testes

| Verificação | Resultado |
|---|---|
| Testes no PC, clone limpo | 21/21 |
| ASan + UBSan | 21/21 |
| Cross aarch64 + `check-binary.sh` | aprovado |
| Sysroot criado do zero por `tools/make-sysroot.sh` | mesmo binário |
| Fonte do pacote compilado sem git | mesmo binário |
| RG35XX H: instalar/atualizar, abrir pelo Ports, fluxo principal | passou |
| Gravações reais antes e depois (61 arquivos) | inalteradas |

A revisão 03 fez ainda apertos aleatórios, caos na pasta e ThreadSanitizer, sem falhas.

## Desempenho medido (RG35XX H, % de um núcleo)

| Situação | CPU | RAM |
|---|---|---|
| Parado | 0,1 % | 41 MB |
| Tocando (binário final) | 8,8 a 8,9 % | 46 MB |
| Tocando WAV, biblioteca pequena | 6,1 a 6,2 % | 32 MB |
| Pico com 5026 itens, onda e rolagem | | 74 MB |

Primeiro quadro pelo menu Ports: 3,4 s a frio, 1,4 s a quente. Botão até a tela: p95 de cerca de 6 ms. Método e tabelas completas em [benchmarks.md](benchmarks.md).

## Capturas

Em `docs/screenshots/`: `device-*.png` (RG35XX H, 640x480) e `*-1280x720.png`, `*-1920x1080.png` (PC). Todas com dados sintéticos. Exemplos: [biblioteca](screenshots/device-biblioteca-anotada.png), [player](screenshots/device-player-marcador.png), [anotações](screenshots/device-anotacoes.png), [exportação](screenshots/device-exportar.png), [exclusão](screenshots/device-excluir-2.png).

## Revisões

- **01, arquitetura e integridade (19 itens):** exclusão à prova de cartão trocado e de FAT, índice sem seguir links, atualização interrompida, pasta que some e volta.
- **02, design e uso (25 itens):** busca segurada com limite, Full HD em dois painéis, Resumo primeiro, menu reorganizado, avisos sem cobrir dados, desfazer.
- **03, desempenho e entrega (9 itens):** aviso de localização no CSV, sysroot reproduzível, fonte no pacote, corrida no diálogo de exclusão, campos do usuário, capturas e documentos.

Ressalvas que ficaram: sem teste automático da fila do Player e da troca de pasta; anotações de excluídas sem tela própria.

## Compatibilidade

| Aparelho | Situação |
|---|---|
| Anbernic RG35XX H (ROCKNIX 20261101) | **confirmada** |
| R36S, Powkiddy X55, Mangmi Air X | prevista, **não testada** |

## Limitações conhecidas

- Suspensão e retomada não testadas; som não conferido por audição; bateria e temperatura não medidas.
- Cartão FAT/exFAT testado só no PC (FAT16).
- Um engasgo de 367 ms numa reindexação de 5001 itens, não repetido.
- FLAC corrompido pode gerar aviso do UBSan no dr_flac.
- O repositório ainda não foi publicado.

## Onde está e como usar

| O quê | Caminho |
|---|---|
| Programa no aparelho | `/storage/roms/ports/RadioLog.sh` e `/storage/roms/ports/radiolog/` (menu Ports > RadioLog) |
| Anotações e ajustes | `/storage/.config/radiolog/` |
| Cache e logs | `/storage/.cache/radiolog/` |
| Gravações | `/storage/roms/sdrpp-recordings` |
| Pacote no PC | `dist/radiolog-0.1.0-aarch64.tar.gz` e `.sha256` |
| Fonte | este repositório (marca `v0.1.0`) e `radiolog/source/` no pacote |

Compilar (Linux ou WSL, ver [build.md](build.md)): `tools/make-sysroot.sh` uma vez, depois `tools/package.sh`. Instalar: [install.md](install.md).

## Próximas recomendações

1. Fazer o roteiro abaixo, em especial suspensão.
2. Testar no R36S, X55 e Air X antes de anunciar suporte.
3. Publicar o repositório e pôr o endereço no `NOTICE.txt`.
4. Testes automáticos da fila do Player e da troca de pasta; lista de anotações de excluídas.

## Testes de aceitação (com o aparelho na mão)

| # | Faça | Esperado |
|---|---|---|
| 1 | Abrir por Ports > RadioLog | Lista das gravações; o EmulationStation não reage enquanto o app roda |
| 2 | Configurações > Controles > Testar; apertar todos os botões e analógicos | Cada um acende no lugar certo; `A` confirma, `B` volta |
| 3 | Tocar uma gravação; volume do aparelho; fone e alto-falante | Som limpo, sem estalos |
| 4 | Segurar direita no Player; mudar velocidade | Busca acelera e para antes do fim; tom mantido |
| 5 | Tocando, apertar power; esperar 1 min; retomar | App volta, som e posição corretos (ou `A` retoma) |
| 6 | Repetir o 5 pausado | Continua pausado; `A` toca |
| 7 | Anotar avaliação e SINPO; fechar com `SELECT`+`START`; reabrir | Anotação mantida |
| 8 | Menu > Exportar CSV | Se houver localização, pergunta antes; arquivo na pasta das gravações |
| 9 | Excluir só uma gravação descartável (segurar `X` 2 s) | Some da lista; não pode ser desfeito |
| 10 | Abrir o SDR++ e gravar; voltar ao RadioLog | A gravação nova aparece |
