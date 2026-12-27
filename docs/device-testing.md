# Testes em aparelho: diagnóstico inicial

Data: 2026-12-26. Levantamento somente leitura; nada foi criado ou alterado nos aparelhos.
Acesso: `ssh -o BatchMode=yes root@<device-ip>` (`RADIOLOG_DEVICE`).

## RG35XX H (aparelho de teste)

| Item | Valor |
|---|---|
| SO | ROCKNIX 20261101, kernel 7.2.0, aarch64, `HW_DEVICE=H700` |
| CPU | 4x Cortex-A53 (0xd03), máx. 1,416 GHz, governor `ondemand`; NEON, CRC32, AES; sem extensões ARMv8.2 |
| RAM | 975 MiB (cerca de 650 MiB livres com o menu aberto), sem swap |
| GPU | Mali Bifrost com **Panfrost/Mesa** (não há libmali); `/dev/dri/renderD128`; EGL e GLESv2 presentes |
| Tela | DSI-1 640x480, 60 Hz, transform `normal` (sem rotação no app); HDMI-A-1 desconectada |
| Compositor | Sway; `XDG_RUNTIME_DIR=/var/run/0-runtime-dir`, `WAYLAND_DISPLAY=wayland-1`, `SWAYSOCK=$XDG_RUNTIME_DIR/sway-ipc.0.sock`; há XWayland (`DISPLAY=:0.0`) |
| Variáveis dos Ports | `SDL_VIDEODRIVER=wayland`, `SDL_AUDIODRIVER=pulseaudio`, `SDL_GAMECONTROLLERCONFIG_FILE=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt`, `QUIRK_DEVICE` |
| Áudio | PipeWire 1.6.8 com interface PulseAudio, float32 2ch 48 kHz, saída padrão no alto-falante |

### Armazenamento

| Montagem | Tipo | Tamanho / livre | Observação |
|---|---|---|---|
| `/` | squashfs | somente leitura | não é possível instalar nada no sistema |
| `/flash` | vfat | 2 GB / 824 MB | somente leitura |
| `/storage` e `/storage/roms` | ext4 (`mmcblk0p2`) | 12,8 GB / 12,3 GB | persistente; destino do app e dos dados |
| `/tmp` | tmpfs | 488 MB | volátil |

### Bibliotecas do sistema

| Biblioteca | Versão |
|---|---|
| glibc / libstdc++ | 2.44 / 6.0.36 (GLIBCXX 3.4.36) |
| SDL2 | 2.32.10; vídeo: x11, wayland, KMSDRM, offscreen, dummy, evdev; áudio: pulseaudio, alsa, dsp, disk, dummy |
| SDL3 | 0.4.10 (soname) |
| SDL2_ttf / image / mixer / gfx | 2.20.2 / 2.8.2 / 2.8.0 / 1.0 |
| freetype, harfbuzz, fontconfig | presentes |
| sqlite3 | 3.53.4 |
| mpg123, sndfile, libvorbis | presentes |
| libFLAC, libsamplerate, SoundTouch | **ausentes** |
| Fontes | Liberation em `/usr/share/fonts/liberation` |
| Ferramentas | `python3`, `sqlite3`, `pactl`, `wpctl`; sem `ffprobe` e sem `nproc` |

### Ports e lançamento

| Item | Valor |
|---|---|
| Pasta | `/storage/roms/ports` (também em `/roms/ports`) |
| Lançamento | EmulationStation chama `runemu.sh <script.sh> -Pports`; extensões `.sh` e `.appimage` |
| PortMaster | Só a configuração em `/storage/.config/PortMaster` (`control.txt`, `mapper.txt`, `gptokeyb`); não há pasta `ports/PortMaster` |
| gptokeyb | `/usr/bin/gptokeyb`; desnecessário para app que lê o gamepad direto |
| Menu | `gamelist.xml` na pasta Ports |

O launcher do SDR++ Handheld é a referência: procura o socket Wayland quando iniciado por SSH, grava `log.txt`, restaura governors na saída e não depende de PortMaster.

### Entrada

| evdev | Dispositivo | Códigos |
|---|---|---|
| event3 | `H700 Gamepad` (GUID SDL `1900f6a24b480000df14000000010000`) | 17 botões, 4 eixos (X, Y, RX, RY), 0 hats |
| event2 | `gpio-keys-volume` | 0x72/0x73 (volume, tratado pelo sistema) |
| event0 | `axp20x-pek` | 0x74 (power) |
| event1 | jack de fone | sem teclas |

SDL reconhece como GameController, com mapeamento presente:

| SDL | Botão | evdev | SDL | Botão | evdev |
|---|---|---|---|---|---|
| a | b1 | 0x131 | back / start | b8 / b9 | 0x13a / 0x13b |
| b | b0 | 0x130 | guide | b10 | 0x13c |
| x | b3 | 0x134 | leftstick / rightstick | b11 / b12 | 0x13d / 0x13e |
| y | b2 | 0x133 | dpup / dpdown | b13 / b14 | 0x220 / 0x221 |
| L1 / R1 | b4 / b5 | 0x136 / 0x137 | dpleft / dpright | b15 / b16 | 0x222 / 0x223 |
| L2 / R2 (digitais) | b6 / b7 | 0x138 / 0x139 | sticks | a0..a3 | |

O layout é o Nintendo: SDL `a` é o botão da direita (leste).

### Suspensão

`/sys/power/state`: freeze, mem, disk; `mem_sleep` em `deep`. logind: power e tampa disparam `suspend`; `system.suspendmode=mem`. Falta testar no app a reabertura do dispositivo de áudio após retomar.

### SDR++ Handheld e gravações

| Item | Valor |
|---|---|
| Instalação | `ports/SDR++ RG35XXH EXP.sh` e `ports/sdrpp-rg35xxh-exp/` (cerca de 11 MB). Não tocar |
| Pasta de gravações | `/storage/roms/sdrpp-recordings`, sem subpastas, 171 MB |
| Arquivos | 15 WAV, 8 MP3, 7 FLAC, 30 JSON, 1 `recordings.jsonl` (30 linhas) |
| Schema | `sdrpp-handheld.recording` 1.0; 30 JSON válidos; todos `state=complete` |
| Áudio | 48 kHz; WAV/FLAC 16 bits; mono e estéreo; MP3 com `bits_per_sample` nulo |
| Sessões | 26 arquivos `part=1`, 3 `part=2`, 1 `part=3` |
| Eventos | `signal_lost` (5), `frequency_change` (3), `rds_change` (2) |

Campos presentes (nomes): `schema`, `schema_version`, `recording_id`, `session_id`, `part`, `state`, `audio_file`, `metadata_file`, `size_bytes`, `events_truncated`; blocos `time`, `audio`, `rf`, `signal`, `station` (inclui `rds`), `events[]`, `finalization`, `frontend`, `receiver_hardware` (inclui `dongle`), `software`, `antenna`, `location`, `manual`.

O estado é o campo `state` (não `status`). `receiver_hardware.dongle.serial` e `location` são sensíveis: não copiar para fixtures, logs ou relatórios.

## Outros aparelhos

| Aparelho (suposto) | Resultado |
|---|---|
| Air X, X55, R36S | porta 22 sem resposta (timeout de 5 s); compatibilidade apenas prevista |

## Toolchain no PC (WSL Ubuntu 26.04)

| Item | Valor |
|---|---|
| Compilador | clang/clang++/lld 21.1.8 (cross com `--target=aarch64-linux-gnu`); não há `aarch64-linux-gnu-gcc` |
| Build | cmake 4.2.3, ninja 1.13.2, pkg-config, mmdebstrap 1.5.7 |
| Emulação | qemu-aarch64 10.2.1 (binfmt registrado) |
| Sysroots existentes (não alterar) | `/opt/x55/sysroot` e `/opt/x55/sdrpp-sysroot`: Debian 10, glibc 2.28, libstdc++ 8, SDL2 2.0.9; sem SDL2_ttf nem sqlite dev |
| Sysroot do projeto | `/opt/radiolog/sysroot-buster` |

### Sysroot do projeto (criado e verificado)

Debian 10 arm64 em `/opt/radiolog/sysroot-buster`, isolado de `/opt/x55`. A receita reproduzível é `tools/make-sysroot.sh` (ver [build.md](build.md)). O sysroot original foi criado por:

```sh
mmdebstrap --variant=extract --architectures=arm64 \
  --aptopt='Acquire::Check-Valid-Until "false"' \
  --keyring=/usr/share/keyrings/debian-archive-removed-keys.gpg \
  --include=libc6-dev,libgcc-8-dev,libstdc++-8-dev,linux-libc-dev,libsdl2-dev,libsdl2-ttf-dev,libsqlite3-dev \
  buster /opt/radiolog/sysroot-buster "deb http://archive.debian.org/debian buster main"
# depois: corrigir symlinks absolutos (hoje: tools/fixlinks.py)
```

Versões no sysroot: glibc 2.28, SDL2 2.0.9, SDL2_ttf 2.0.15, sqlite 3.27.2.

Verificação: hello world C++17 com SDL2, SDL2_ttf e sqlite, compilado com clang (`--target=aarch64-linux-gnu -march=armv8-a --rtlib=libgcc -fuse-ld=lld`), exige no máximo GLIBC_2.17 e executou em `qemu-aarch64 -cpu cortex-a35` (driver de vídeo `dummy`). Ainda **não** foi executado no aparelho.

A API disponível em compilação é a do SDL 2.0.9: não usar funções mais novas sem consulta em tempo de execução.

## Implicações para a arquitetura

- Compilar contra glibc 2.28 com `-march=armv8-a`, sem `-mcpu`. O toolchain do SDR++ usa `-mcpu=cortex-a55` e não deve ser copiado.
- libstdc++ 8: C++17 parcial (`std::filesystem` exige `-lstdc++fs`; sem `<charconv>` para ponto flutuante).
- Decodificadores embutidos (por exemplo dr_wav, dr_mp3, dr_flac), pois não há libFLAC.
- Usar SDL2 do sistema e não fixar o driver de vídeo ou áudio no código; respeitar o ambiente do Port.
- Fontes: empacotar a fonte do app em vez de depender das do sistema.

## Pacote e scripts (WP8)

Validado no RG35XX H em 2026-12-26, só com prefixo temporário em `/tmp` e o esqueleto de janela do WP0 no lugar do app: instalar, atualizar, recusar pacote corrompido, recusar instalar com o app aberto, instância única, encerramento por TERM no launcher, desinstalar, `--purge` (inclusive a recusa com exclusão pendente), `deploy.sh` e `collect.sh`.

Falta validar: início pelo menu Ports, launcher com vídeo Wayland na tela, `--measure` com o app real e `ui-shots.sh`.

## Integração no RG35XX H (2026-12-26)

Instalado em `/storage/roms/ports` com `tools/deploy.sh`; aparece em Ports depois de `GET http://127.0.0.1:1234/reloadgames` (API local do EmulationStation). `POST /launch` com o caminho do `.sh` abre o app pelo mesmo caminho do menu, e o EmulationStation fica sem reagir aos botões enquanto o app roda.

Os botões foram injetados escrevendo `input_event` em `/dev/input/event3`; os analógicos precisam de reinjeção contínua, porque o driver relê o ADC. As capturas daquela rodada foram feitas com `grim`; as atuais em `screenshots/device-*.png` são da versão final, pelo `shot=` do `RADIOLOG_SCRIPT`, todas com dados sintéticos.

| Item | Resultado |
|---|---|
| Abrir pelo Ports, fechar com `SELECT`+`START` | passou |
| Todos os botões e os dois analógicos (testador) | passou |
| Remapeamento, restauração por `L1`+`R1`, assistente A/X com respostas trocadas | passou |
| Biblioteca, sessões, partes, detalhes, player, eventos, filtros, anotações, teclado, SINPO, menu, CSV, configurações | passou |
| WAV, MP3, FLAC: tocar, pausar, buscar, velocidade, marcadores, sequência de 3 partes | passou |
| Exclusão em cópia sintética, com índice adiado por gravação ativa e concluído depois | passou |
| Anotações e ajustes após fechar, atualizar e reiniciar o aparelho | passou (sha256 iguais) |
| Gravações reais (lista, tamanho, mtime, sha256) antes e depois | inalteradas |
| Suspensão e retomada | **não testado**: o RTC não expõe `wakealarm` e não há `rtcwake`, então o retorno não era garantido |
| R36S, X55, Air X | **não testado** |

Atalhos do sistema (`/usr/bin/input_sense`): `L1` é o modificador; `L1`+`X`/`Y`/`A` abrem ferramentas e `L1`+`SELECT`+`START` força o encerramento.

## Depois da revisão 01 (2026-12-26, RG35XX H)

App reinstalado com `tools/deploy.sh`. Só dados sintéticos em pasta própria (`RADIOLOG_RECORDINGS_DIR`, `_DATA_DIR`, `_CACHE_DIR`), apagada no fim; botões por `RADIOLOG_SCRIPT`.

| Item | Resultado |
|---|---|
| `test_deletion`, `test_delete_flow`, `test_csv_export` no aparelho (aarch64) | passaram (`test_session` também, menos o caso que lê as fixtures, não copiadas) |
| `tests/package_scripts.sh` no aparelho (BusyBox) | passou |
| Exclusão anotada pelo diálogo (segurar `X`), contagem em Armazenamento, CSV "Todas" com a excluída | passou |
| Detalhes com `capture_gain_db` e `manual.sinpo` em lista; "Reconstruir índice" | passou |
| Exclusão interrompida: desfeita com o app em outra pasta; confirmada esperou a pasta vazia e concluiu na volta; aviso com o caminho | passou |
| Pasta criada depois de o app abrir; áudio chegando depois do JSON | a lista se atualizou sozinha |
| Gravações reais (nome, tamanho, mtime, sha256 de 61 arquivos) antes e depois | inalteradas |

FAT foi testado só no PC (`sudo tests/fat_check.sh`, FAT16 em loop no WSL); exFAT e cartão FAT em aparelho, não.

Continuam **não testados**, e portanto apenas previstos: suspensão e retomada (sem `wakealarm`/`rtcwake`, o retorno não era garantido; precisa de alguém com o aparelho na mão: tocar, apertar power, retomar, conferir som e posição, repetir pausado), R36S, X55, Air X e os tamanhos Wide e Full HD em aparelho.

## Entrega v0.1.0 (2026-12-26, RG35XX H)

| Item | Resultado |
|---|---|
| Atualização com `tools/deploy.sh`, `SHA256SUMS` no aparelho | passou |
| Início pelo caminho do Ports (`POST /launch`), Wayland e PulseAudio, encerramento por TERM | passou (saída 0) |
| Tocar, buscar, avaliar, exportar CSV sem coordenadas, excluir (dados sintéticos) | passou; índice adiado pela gravação ativa sintética |
| Capturas das telas (`RADIOLOG_SCRIPT`) | 26 refeitas |
| Gravações reais (nome, tamanho, mtime, sha256 de 61 arquivos) antes e depois | inalteradas |
| Suspensão e retomada; botões físicos e som por audição | **não testados** |

## 0.1.1 no RG35XX H e no X55 (2026-12-27)

| Item | RG35XX H | Powkiddy X55 |
|---|---|---|
| ROCKNIX / kernel | 20261101 / 7.2.0 | 20261201 / 7.3.5 |
| Instalação | atualização da 0.1.0 | primeira instalação |
| Abrir (por SSH), capturar Configurações, sair | passou (640x480) | passou (1280x720, perfil "X55") |
| Pasta detectada do SDR++ | passou | passou |
| Gravações antes e depois | inalteradas | inalteradas |

No X55 o InputPlumber expõe os controles próprios como um "DualSense" virtual, que o app reconheceu como GameController; o mapeamento dos botões físicos não foi testado. No X55 não se testou reprodução, som, abertura pelo menu Ports nem suspensão.
