# Contratos

Os headers são a fonte da verdade; este arquivo é o mapa. Todos compilam sozinhos (`radiolog_header_check`).

| Header | Papel |
|---|---|
| `core/types.h` | `RecordingSummary`, `RecordingEvent`, `RecordingDetails`, avisos, `Status` |
| `core/fs_util.h` | stat, leitura limitada, escrita atômica, listagem de pastas, `AppPaths` |
| `core/metadata.h` | JSON -> resumo ou detalhes |
| `core/catalog.h` | varredura incremental e `CatalogSnapshot` imutável |
| `core/session.h` | agrupamento por `session_id`, partes ausentes |
| `core/query.h` | filtro, pesquisa, ordenação, facetas, emissora exibida |
| `core/annotations.h` | anotações, sugestões, favoritos |
| `core/library_index.h` | `recordings.jsonl` |
| `core/deletion.h` | exclusão em duas fases e recuperação |
| `core/csv_export.h` | exportação |
| `core/settings.h`, `core/jobs.h`, `core/folder_watch.h`, `core/format.h` | ajustes, filas de trabalho, inotify, textos pt-BR |
| `audio/decoder.h`, `audio/sink.h`, `audio/player.h`, `audio/time_stretch.h`, `audio/waveform.h` | áudio |
| `platform/input.h` | botões, perfis, remapeamento, repetição (lógica pura) |
| `platform/input_delete_flow.h` | passos das confirmações de exclusão (lógica pura) |
| `platform/platform.h` | janela, laço, quadro, captura, bateria, criação do sink |
| `ui/theme.h`, `ui/screen.h`, `ui/widgets.h` | tokens, contrato das telas, peças |

## Regras

- `nullopt` = `null` ou ausente no JSON. Nunca vira zero nem texto vazio.
- Chave de um item na UI e no Player (`PlayItem::key`): `metadataFile`. `recordingId` é a chave das anotações e pode faltar em JSON ilegível.
- Erros esperados voltam em `Status` ou enum, com texto pt-BR. Exceções não cruzam módulos.
- `CatalogSnapshot`, `Waveform` publicada e `PlayerStatus` podem ser lidos em qualquer thread.
- Bloqueiam e só rodam em `JobQueue`: `Catalog::scan`, `loadDetails`, `AnnotationStore::flush`, `exportCsv`, `DeletionService::plan`/`execute`/`recover`, `WaveformCache::store`, `buildWaveform`.
- Telas só usam o `Rect` recebido e os `Metrics` do perfil. Só `widgets.cpp`, `fonts.cpp` e `wave_view.cpp` chamam `ImDrawList` diretamente, salvo necessidade local.

## Sequências

**Salvar anotação:** `put()` na UI -> tela muda na hora -> `worker.post("annotations", essential, flush)`. Falha do `flush` mantém `dirty()` e mostra a faixa de erro.

**Excluir:** `plan()` no worker -> confirmação 1 -> confirmação 2 -> se for o item atual, `player.stop()` -> cancelar a onda e esperar a `waveformJobs` soltar o arquivo -> `execute()` no worker -> `waveforms.remove()` -> aviso -> `requestScan()`.

**Mudança de catálogo ou anotação:** `generation` diferente -> `queryChanged()` -> novo `view` e `results`; o foco volta para o mesmo `metadataFile`. `results` só vale para o `view` com que foi calculado.

## Colunas do CSV

Nesta ordem. Ausente = campo vazio. Números com ponto; horários em ISO 8601 UTC.

```text
recording_id, session_id, part, state, finalization_reason, audio_file, metadata_file, audio_present,
format, size_bytes, start_utc, end_utc, utc_offset_minutes, duration_s, sample_rate_hz, channels,
bitrate_kbps, preroll_recorded_s, peak_dbfs, rms_dbfs, dropped_samples, clipped_samples, capture_gain_db,
frequency_hz, center_frequency_hz, band, mode, filter_bandwidth_hz, source, tuner_gain_db, ppm,
squelch_enabled, squelch_level_db, tuner_agc, rtl_agc, bias_tee, iq_sample_rate_hz,
level_unit, level_min, level_max, level_mean, noise_floor_min, noise_floor_max, noise_floor_mean,
snr_unit, snr_min, snr_max, snr_mean, signal_losses, audio_interruptions,
station_name, memory_name, callsign, country, language, service, transmission_type,
rds_pi, rds_ps, rds_pty, rds_radiotext, dongle_product, dongle_tuner, device_model,
software_application, software_version, sdrpp_version,
antenna_type, antenna_model, antenna_length_m, antenna_orientation,
location_name, latitude, longitude, altitude_m, maidenhead, event_count,
station_file_station, station_file_locality, station_file_operator, station_file_equipment,
station_file_antenna, station_file_rating, station_file_sinpo, station_file_tags, station_file_comments,
user_station, user_country, user_language, user_sinpo_s, user_sinpo_i, user_sinpo_n, user_sinpo_p,
user_sinpo_o, user_rating, user_tags, user_comments, user_updated_utc, deleted_utc
```

`level_*` e `noise_floor_*` estão na unidade de `level_unit` (dBFS não calibrado); `snr_*` na de `snr_unit`. `audio_present`: `true`/`false`. `user_tags`: separadas por `; `. Lista ou objeto no JSON sai como JSON compacto. `station_file_*` é a seção `manual` do JSON (a estação do ouvinte, não a emissora). Em "Todas", as anotações de gravações excluídas vêm no fim, com `deleted_utc`. O número de série do dongle nunca é exportado. Coordenadas existem só se o usuário as ligou no SDR++. `exportCsv` recebe `CsvLocation`: com `Ask` (padrão), se algum item tiver `location.*` ou `manual.locality`, nada é criado e o resultado vem com `needsLocationChoice`; `Omit` deixa vazias as colunas de local, coordenadas, altitude, grid e localidade.

## Diretórios

```text
src/{core,audio,platform,ui,ui/screens}   tests/  tests/fixtures/   third_party/  res/
cmake/  tools/  package/  docs/  docs/reviews/
```

## Convenções

- C++17 sem extensões; 4 espaços; `camelCase` em funções e variáveis, `PascalCase` em tipos; um namespace, `radiolog`.
- Comentários no código em português sem acento, curtos, só para o que o código não mostra. Textos da UI em pt-BR com acento.
- Includes a partir de `src/`: `#include "core/types.h"`. Terceiros só em `.cpp` ou em headers internos com sufixo `_sdl.h` ou `_imgui.h`.
- libstdc++ 8: sem `std::from_chars`/`to_chars` para `double`; não depender do locale (`strtod` com locale "C").
- Sem avisos com `-Wall -Wextra` em g++ e clang++.
- Implementação pode acrescentar membros privados; mudança pública passa pelo orquestrador.

## Build

```sh
# testes no PC (Linux ou WSL)
cmake -S . -B build-host -G Ninja -DRADIOLOG_BUILD_APP=OFF && cmake --build build-host && ctest --test-dir build-host --output-on-failure
# app no PC: -DRADIOLOG_BUILD_APP=ON (SDL2 e GLES de desenvolvimento)
# aparelho
cmake -S . -B build-device -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-rocknix.cmake -DRADIOLOG_BUILD_TESTS=OFF && cmake --build build-device
```

Opções: `RADIOLOG_BUILD_APP`, `RADIOLOG_BUILD_TESTS`, `RADIOLOG_SANITIZE`, `RADIOLOG_SYSROOT`.

## Telas

Registro: cada tela define a sua fábrica de `ui/screen.h` (`createLibraryScreen`, ...) em `src/ui/screens/*.cpp`. Não há lista para editar: `ui/stubs.cpp` tem versões fracas que somem quando a fábrica real é linkada. O WP7 também define `createKeyboard` (`ui/kit.h`) em `ui/keyboard.cpp`.

Componentes: `ui/widgets.h` (texto, linha focada, chips, `menuRow`, `panel`, frequência, estrelas, progresso, rolagem, vazio/erro, `ListState`) e `ui/kit.h` (recortes de `Rect`, folha, modal, botão, ícones, parágrafo, serviços). Medidas vêm de `kit::metrics()`; nada de widget do ImGui.

O que o shell faz, e a tela não repete:

- Barra superior, rodapé (a partir de `hints()`), toasts, menu, exclusão, aviso de L1 + R1, dicas do SELECT segurado.
- `SELECT` + A, esquerda/direita e X; `SELECT` + START (sair). `SELECT` + cima/baixo chega à tela.
- Se `handle` devolver `false`: B fecha o overlay ou volta, START abre o menu (`menuTarget()`), SELECT sozinho troca Gravações/Sessões.
- Grava anotações após cada `put()`/`setFavorite` (a falha fica em `kit::annotationError()`), varre a pasta, refaz a consulta e aplica ajustes em `saveSettings()` (inclusive troca de pasta).

Regras para a tela:

- Herde de `ShellScreen` para informar título, item focado ou bloquear os atalhos globais.
- `enter(route)` é chamado de novo ao voltar: restaure o foco por `metadataFile`. O Player recebe `{Player, metadataFile, sessionId}`, carrega só se não for o que já toca e, com `metadataFile` vazio, mostra o atual.
- Disco só em fila: `kit::postUrgent` passa à frente da varredura. O `done` pode rodar depois de um overlay fechar: não capture `this` de um overlay sem um `shared_ptr` de controle.
- Resultado vindo de outra thread (publicação da onda): `app.platform.wake()`. Animação: `redrawAfterMs()`.
- Forma de onda: poste em `waveformJobs` com a chave `WAVE_JOB`.
- Overlay recebe a área entre as barras e desenha o próprio fundo com `kit::sheet` ou `kit::modal`. `draw` roda sobre o `ImDrawList` de fundo; a tela é recortada na área, o overlay não.
- Filtros: no Wide/FullHD o shell já entrega o retângulo lateral com a lista atrás; a tela só desenha o conteúdo.
- Rodapé: `Action::Left` desenha esquerda/direita, `Up` cima/baixo, `Right` só a direita, `Previous` L1 L2, `SectionPrevious` R1 R2.
- `widgets::chip` já desenha o ponto de GRAVANDO e o `!` de aviso: passe só o texto. `stars` sem valor não desenha nada.
