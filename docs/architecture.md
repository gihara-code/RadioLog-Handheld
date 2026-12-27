# Arquitetura (v0.1.0)

Contratos: [interfaces.md](interfaces.md) e os headers em `src/`. Motivos e alternativas: [decisions.md](decisions.md). Visual: [design-system.md](design-system.md). Fatos do aparelho: [device-testing.md](device-testing.md).

Números marcados **(estimativa)** não foram medidos. Só `docs/device-testing.md` traz medições.

## 1. Stack

| Camada | Escolha | Licença |
|---|---|---|
| Linguagem | C++17, no subconjunto aceito pela libstdc++ 8 | |
| Janela, entrada, áudio | SDL2 **do sistema** (ROCKNIX: 2.32.10), ligado por `libSDL2-2.0.so.0` | zlib |
| Desenho | OpenGL ES 3 + Dear ImGui 1.92.9b, com peças próprias em `ImDrawList` | MIT |
| WAV / MP3 / FLAC | dr_wav, dr_mp3, dr_flac (streaming, callbacks de 64 bits) | domínio público ou MIT-0 |
| Velocidade sem mudar o tom | Sonic | Apache-2.0 |
| JSON | nlohmann/json 3.12.0 | MIT |
| Anotações, ajustes, cache do catálogo | arquivos JSON/JSONL próprios, sem banco | |
| Capturas | stb_image_write | domínio público ou MIT |
| Testes | doctest 2.5.3 | MIT |
| Fonte | Roboto Medium | Apache-2.0 |

Versões e commits exatos: `third_party/VERSIONS.md`.

## 2. Módulos

```text
src/core      metadados, catálogo, sessões, consulta, anotações, CSV, exclusão   (sem SDL, sem ImGui)
src/audio     decodificadores, player, forma de onda                             (sem SDL; depende de core)
src/platform  input.* = lógica pura; o resto = SDL2, EGL, backend do ImGui
src/ui        shell, widgets, telas                                              (ImGui; não inclui SDL)
src/main.cpp  monta tudo
```

Dependências só para cima da lista. `core`, `audio` e `platform/input` compilam e são testados no PC com `-DRADIOLOG_BUILD_APP=OFF`.

Fluxo: pasta -> `Catalog::scan` -> `CatalogSnapshot` imutável -> `runQuery` (com `AnnotationStore`) -> índices -> telas. Detalhes completos são lidos do JSON só quando a tela pede.

## 3. Threads

| Thread | Trabalho | nice | E/S |
|---|---|---|---|
| principal | entrada, estado da UI, desenho | 0 | nenhuma leitura de disco |
| áudio (do SDL) | copia do buffer circular | a do SDL/PipeWire | nenhuma; sem lock, alocação ou log |
| `rl-decode` | decodifica, reamostra, velocidade | -5 | best-effort 2 |
| `rl-worker` (`JobQueue`) | varredura, gravar anotações, CSV, exclusão | 5 | best-effort 7 |
| `rl-wave` (`JobQueue`) | forma de onda | 15 | idle |

- O buffer entre `rl-decode` e a saída é circular, sem lock (um produtor, um consumidor), de 1,5 s. `rl-wave` só avança com `Player::bufferHealthy()`.
- Uma varredura longa não pode atrasar a gravação de uma anotação: `scan` recebe `cancel`, e a UI cancela e reposta a varredura ao postar trabalho essencial. O que já foi lido fica no cache.
- Threads de fundo nunca chamam a UI; chamam `IPlatform::wake()`, que é seguro.

## 4. Áudio

- Saída fixa em 48000 Hz, estéreo, int16 (`SDL_OpenAudioDevice`, período de cerca de 20 ms). Arquivos em outra taxa passam por `SDL_AudioStream`, dentro da implementação do sink ou de um conversor em `src/audio`; o SDR++ grava quase sempre em 48 kHz. O driver vem do ambiente do Port (`SDL_AUDIODRIVER`), nunca do código. Volume: do sistema.
- **WAV:** salto direto. O tamanho dos dados é limitado ao arquivo, porque um cabeçalho interrompido pode mentir.
- **MP3:** o SDR++ grava CBR (LAME, quadro Info no início). Os pontos de salto (um a cada 10 s) são calculados em O(1) a partir do cabeçalho e conferidos em três posições do arquivo. Se não conferirem, trata como VBR e varre os cabeçalhos na própria thread de decodificação, sob demanda: na abertura (para saber a duração) e nos saltos. Arquivos do SDR++ não caem nesse caso; o tempo medido está em `benchmarks.md`.
- **FLAC:** o SDR++ não grava SEEKTABLE; dr_flac salta por busca binária nos quadros. FLAC interrompido não tem total: `totalFrames = 0`, e a duração do JSON é só exibição.
- Partes de sessão: o próximo arquivo é aberto antes do fim do atual; taxa ou canais diferentes não criam lacuna, pois a saída é fixa.
- Velocidade diferente de 1,0 passa pelo Sonic; em 1,0 o caminho é direto.
- Suspensão: `CLOCK_BOOTTIME` avança e `CLOCK_MONOTONIC` não. Ao retomar: pausa, reabre a saída, mantém a posição.

## 5. Indexação

1. `Catalog::open` publica na hora o cache `<cache>/catalog-<hash da pasta>.jsonl` (1ª linha: versão do formato).
2. `scan`: `readdir` + `stat` de cada `.json` e do áudio. Só relê o JSON cujo tamanho, mtime ou inode mudou. A escrita atômica do SDR++ troca o inode, então toda atualização é percebida. Em FAT, exFAT e FUSE o inode de um arquivo parado pode mudar: ali valem tamanho e mtime, e a gravação ativa é sempre relida.
3. Publica parciais a cada 250 ms na primeira varredura; depois, só o resultado final.
4. Grava o cache (atômico) se algo mudou.

Gatilhos: abertura, volta para a Biblioteca, retomada, pedido do usuário e `inotify` sobre `.json` e áudio (no máximo uma vez a cada 2 s). A pasta que ainda não existe, sumiu ou foi trocada (cartão) é observada de novo, por um `stat` a cada volta do laço; não há outro polling. Uma gravação ativa muda o JSON a cada 10 s e custa um JSON relido. `recordings.jsonl` não é usado para montar o catálogo: não tem banda nem motivo, não lista gravações ativas e pode estar atrasado.

Ordenar e filtrar 5000 itens roda na thread principal só quando algo muda: menos de 20 ms no A35 **(estimativa)**.

## 6. Forma de onda

- 8192 faixas por arquivo (mín, máx, RMS), 24 KB; atende ao zoom de 32x.
- Arquivo com mais de 1 s de áudio por faixa (acima de ~2,3 h) e salto barato (WAV, MP3 CBR): lê no máximo 1 s por faixa e marca `sparse`.
- Cache em `<cache>/waveforms/`, padrão de 32 MB, removendo os menos usados. Chave: `recording_id`, tamanho, mtime e versão do formato.
- Só é gerada ao abrir o Player, nunca pela rolagem. Uma por vez.

## 7. Redesenho

O laço dorme em `SDL_WaitEventTimeout` até: evento, `wake()`, prazo de repetição de tecla ou `redrawAfterMs()` da tela. Desenha só se algo ficou sujo. Tocando: no máximo 15 quadros/s, e só se o cursor andou 1 px ou o segundo mudou. Parado: 0 quadros. Janela oculta: não desenha, o áudio segue. Cada quadro redesenha a tela toda; não há retângulos parciais.

O driver de vídeo vem do ambiente (Wayland no ROCKNIX). A janela pode nascer 1x1: nada é desenhado até o compositor informar o tamanho.

## 8. Binário universal

- `-march=armv8-a -mtune=cortex-a35 -mno-outline-atomics`, linker com `--fix-cortex-a53-843419`. Sem `-mcpu`, LSE, CRC, crypto ou dotprod. NEON é parte do ARMv8-A: autovetorização e `arm_neon.h` são livres, sem detecção em runtime.
- Sysroot Debian 10: teto `GLIBC_2.28`. libstdc++ e libgcc estáticas. Dependências dinâmicas permitidas: `libc`, `libm`, `libpthread`, `libdl`, `libSDL2-2.0.so.0`, `libGLESv2.so.2`.
- Verificação automática no pacote: `readelf -d` contra essa lista, maior `GLIBC_x` <= 2.28 e desmontagem sem instruções de ARMv8.1 ou posterior.
- Empacotado: binário, `res/fonts`, `licenses/`, launcher e scripts. SDL2 e GLES são do sistema, pois têm os ajustes do ROCKNIX para cada aparelho.

## 9. Caminhos

| O quê | Onde | Variável |
|---|---|---|
| Programa | `/storage/roms/ports/radiolog/` e `/storage/roms/ports/RadioLog.sh` | |
| Dados | `/storage/.config/radiolog/` (`annotations.jsonl`, `settings.json`, `delete-journal.json`) | `RADIOLOG_DATA_DIR` |
| Cache | `/storage/.cache/radiolog/` (pode ser apagado) | `RADIOLOG_CACHE_DIR` |
| Gravações | a do SDR++ Handheld; sem ela, `/storage/roms/sdrpp-recordings` | `RADIOLOG_RECORDINGS_DIR` |
| Instalações do SDR++ (só leitura) | `/storage/roms/ports/sdrpp*/conf/config.json` | `RADIOLOG_PORTS_DIR` |

Fora do ROCKNIX (sem `/storage`): `$XDG_CONFIG_HOME` e `$XDG_CACHE_HOME`. Atualizar substitui só a pasta do programa.

## 10. Orçamento no R36S (estimativa, a medir)

| Item | Meta |
|---|---|
| RAM total (RSS), 5000 gravações | <= 90 MB, sendo ~5 MB do catálogo e o resto Mesa, SDL e fontes |
| CPU parado | < 1 % de um núcleo |
| Tocando WAV / FLAC / MP3, tela atualizando | < 8 / 10 / 12 % de um núcleo |
| Abertura com cache até a lista | < 1,5 s |
| Primeira indexação de 5000 JSON | < 15 s, com a lista já utilizável |
| Botão até a tela | < 60 ms |
| MP3 de 1 h, forma de onda | < 90 s em segundo plano |

## 11. Riscos

| Risco | Mitigação |
|---|---|
| SDR++ anexa ao JSONL enquanto o app o altera | Protocolo D7; o JSONL é cache e o SDR++ o refaz se faltar linha |
| Exclusão interrompida no meio | Duas fases com diário e testes de falha em cada passo (D8) |
| dr_libs fixado em commit ainda sem versão | Commit fixo, testes com WAV/MP3/FLAC gerados por LAME e libFLAC, inclusive cortados |
| Salto em MP3 impreciso | Conferência do CBR; erro aceito de 1 quadro (24 ms) |
| SDL 2.0.9 no sysroot, 2.32 no aparelho | ABI compatível; não usar função posterior à 2.0.9 sem `SDL_GetVersion` e `dlsym` |
| Panfrost, libmali e Adreno diferentes | Só recursos básicos do GLES 3; confirmar em cada aparelho |
| R36S, X55 e Air X sem acesso agora | Compatibilidade **prevista**, não confirmada |
| Suspender com áudio aberto | `onResume` e `IAudioSink::lost`; testar no aparelho |
| Relógio errado sem RTC | mtime só é comparado por igualdade; nunca por "mais novo", exceto o bloqueio de 15 s |

## 12. Testes

- **PC, sem GUI** (`tests/test_*.cpp`, um executável por arquivo): toda a lista de `requirements.md`. Pastas temporárias, dados sintéticos. Também com ASan/UBSan.
- **Compatibilidade do índice:** o resultado de `rebuildIndex` e de `removeIndexEntry` é aceito por `recordings.py check` do SDR++ e igual byte a byte ao de `rebuild`.
- **Concorrência do JSONL:** processo que anexa em laço enquanto o app remove linhas; nenhuma linha pode sumir.
- **Player:** sink falso que puxa amostras; posição, saltos, emenda de partes, velocidade, perda do dispositivo.
- **aarch64 no PC:** os mesmos testes sob `qemu-aarch64 -cpu cortex-a35`.
- **UI:** `RADIOLOG_SCRIPT` aperta botões e salva PNG com o driver `offscreen` nos três tamanhos.
- **Aparelho:** só cópias de teste em pasta própria; as gravações reais só podem ser lidas.

## 13. Pontos de extensão

Nada disto está implementado; são os lugares previstos para crescer sem mudar o formato atual.

| Extensão | Onde entra |
|---|---|
| Lista de emissoras (EiBi e afins) | Nova origem em `effectiveStation` (`core/query.h`), abaixo de anotação, memória e RDS, com a origem visível; nunca grava no JSON |
| QSL, relatórios de escuta | Campos novos em `annotations.jsonl` (campos desconhecidos já são preservados) e colunas no fim do CSV |
| Indicativo, país, idioma do SDR++ | Já lidos e exportados; hoje o SDR++ grava `null` |
| Outros formatos de áudio | `audio/decoder.h` e a lista de extensões do catálogo, da exclusão e do observador de pasta |

## 14. Pacotes de trabalho

Cada arquivo tem um só dono. Os headers já existem; mudança de contrato passa pelo orquestrador. `CMakeLists.txt` usa GLOB, então ninguém precisa editá-lo.

| Pacote | Arquivos (dono exclusivo) | Depende de |
|---|---|---|
| **WP0 Base** | `third_party/**`, `res/**`, `CMakeLists.txt`, `cmake/**`, `tools/build-host.sh`, `tools/build-device.sh`, `tools/check-binary.sh`, `tools/make-fixtures.py`, `tests/fixtures/**` | |
| **WP1 Catálogo** | `src/core/{fs_util,metadata,catalog,session,library_index,folder_watch,format,iso_names}.cpp`; `tests/test_{fs_util,metadata,catalog,session,library_index,format}.cpp` | WP0 (JSON) |
| **WP2 Dados do usuário** | `src/core/{annotations,query,csv_export,deletion,settings,jobs}.cpp`; `tests/test_{annotations,query,csv_export,deletion,settings,jobs}.cpp` | WP0; `fs_util` do WP1 |
| **WP3 Áudio** | `src/audio/**`; `tests/test_{decoder,player,time_stretch,waveform}.cpp` | WP0 |
| **WP4 Plataforma** | `src/platform/**`; `tests/test_input.cpp` | WP0 |
| **WP5 Shell da UI** | `src/main.cpp`, `src/ui/{app,layout,widgets,fonts,menu,delete_dialog}.cpp` e headers internos | WP4 |
| **WP6 Telas de consulta** | `src/ui/screens/{library,sessions,filters,details}.cpp` e seus auxiliares `library_*`, `sessions_*`, `filters_*`, `details_*` | WP5 (`widgets`) |
| **WP7 Telas de uso** | `src/ui/screens/{player,annotations,settings}.cpp`, `src/ui/{selector,sinpo,keyboard,wave_view}.cpp` e auxiliares `player_*`, `annotations_*`, `settings_*` | WP5 (`widgets`) |
| **WP8 Pacote e aparelho** | `package/**`, `tools/{package,deploy,collect,ui-shots}.*`, `README.md`, `docs/{install,build,usage}.md`, `docs/device-testing.md` | WP0 |

Ordem:

1. **M0:** WP0 (curto; libera os demais).
2. **M1, em paralelo:** WP1, WP2, WP3, WP4. O WP1 entrega `fs_util.cpp` primeiro. WP8 começa pelo launcher.
3. **M2:** WP5, que entrega `widgets` e `layout` primeiro; em seguida WP6 e WP7 em paralelo.
4. **M3:** integração no aparelho e medições (WP8).
5. **M4:** três ciclos de revisão e correção.

Cada desenvolvedor usa a própria pasta de build (`build-wpN`).
