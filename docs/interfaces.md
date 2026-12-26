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
| `platform/platform.h` | janela, laço, quadro, captura, bateria, criação do sink |
| `ui/theme.h`, `ui/screen.h`, `ui/widgets.h` | tokens, contrato das telas, peças |

## Regras

- `nullopt` = `null` ou ausente no JSON. Nunca vira zero nem texto vazio.
- Chave de um item na UI: `metadataFile`. `recordingId` é a chave das anotações e pode faltar em JSON ilegível.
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
bitrate_kbps, preroll_recorded_s, peak_dbfs, rms_dbfs, dropped_samples,
frequency_hz, center_frequency_hz, band, mode, filter_bandwidth_hz, source, tuner_gain_db, ppm,
level_unit, level_min, level_max, level_mean, noise_floor_mean, snr_min_db, snr_max_db, snr_mean_db,
signal_losses, station_name, memory_name, callsign, country, language, service, transmission_type,
rds_pi, rds_ps, rds_pty, rds_radiotext, dongle_product, dongle_tuner, device_model,
antenna_type, antenna_model, antenna_length_m, antenna_orientation,
location_name, latitude, longitude, altitude_m, maidenhead, event_count,
user_station, user_country, user_language, user_sinpo_s, user_sinpo_i, user_sinpo_n, user_sinpo_p,
user_sinpo_o, user_rating, user_tags, user_comments, user_updated_utc
```

`level_*` e `noise_floor_mean` estão na unidade de `level_unit` (dBFS não calibrado). `audio_present`: `true`/`false`. `user_tags`: separadas por `; `. O número de série do dongle nunca é exportado. Coordenadas saem só se o usuário as ligou no SDR++; a UI avisa antes de exportar quando houver.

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
