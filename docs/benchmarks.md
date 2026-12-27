# Medições no aparelho

Data: 2026-12-26. Só valores medidos; nada é estimado. Dados sintéticos.

## Ambiente

- RG35XX H (H700, 4x Cortex-A53 até 1,416 GHz, governor `ondemand`, 975 MB), ROCKNIX 20261101, microSD ext4, tela 640x480.
- App 0.1.0 (build `tools/package.sh`), aberto pelo caminho real do menu Ports: `POST /launch` do EmulationStation, que chama `runemu.sh` e `RadioLog.sh`.
- Volume em 15 %, saída em fone.

## Método

- CPU: diferença de `utime+stime` em `/proc/<pid>/stat` (todas as threads) numa janela de 30 s (20 s onde indicado), em % de **um** núcleo. Com `ondemand` o clock médio ficou entre 480 e 630 MHz; os percentuais valem para esse clock, não para 1,4 GHz.
- Memória: `VmRSS` e `VmHWM` de `/proc/<pid>/status`.
- Tempos: `CLOCK_MONOTONIC`. Com `RADIOLOG_TIMING=1` o app registra a entrega de cada quadro (`t frame`), o fim de cada varredura (`t scan`), a duração das consultas (`t query`) e voltas lentas da thread principal (`t lento`, acima de 40 ms).
- Inicialização: do pedido ao EmulationStation até o primeiro quadro (inclui `runemu.sh`). "Frio" = `drop_caches` antes; "quente" = sem.
- Latência de botão: evento escrito no evdev do gamepad até o primeiro quadro entregue depois dele. Não inclui a varredura do painel nem o atraso do compositor.

## Resultados

### Inicialização (15 gravações, 5 repetições, mediana)

| Caso | 1º quadro | min a max |
|---|---|---|
| Frio | 3439 ms | 3285 a 3852 ms |
| Quente | 1390 ms | 1338 a 1534 ms |

Só o app (chamando `RadioLog.sh` direto, sem `runemu.sh`): frio 1933 ms (1874 a 1986), quente 642 ms (634 a 649). Com 5000 itens, frio: 1º quadro 1968 ms e varredura 8148 ms sem cache do app; 2408 ms e 2958 ms com cache.

Com um único item de 1,9 GB, frio: 3433, 3515 e 3624 ms (o arquivo não é lido na partida).

### CPU e memória

| Cenário | CPU | RSS |
|---|---|---|
| Parado na biblioteca | 0,1 % | 30,9 MB |
| Tocando WAV (Player ou biblioteca) | 6,1 a 6,2 % | 31,5 MB |
| Tocando WAV a 1,5x | 8,4 % | 31,6 MB |
| Tocando MP3 128 kbit/s | 7,4 % | 32,5 MB |
| Tocando FLAC | 7,1 % | 32,5 MB |
| Tocando WAV de 1,9 GB | 6,1 a 6,2 % | 31,5 MB |
| Pausado | 0,1 % (antes da correção: 4,8 a 4,9 %) | 31,6 MB |
| Parado, 1000 itens | 0,1 % | 32,3 MB |
| Parado, 5000 itens | 0,1 % | 42,5 MB (pico 44,4) |

A tela só é redesenhada quando muda: 0 quadros/s parado ou pausado, cerca de 1 quadro/s tocando.

**Gargalo corrigido:** pausado, a saída de áudio continuava aberta puxando silêncio e custava quase o mesmo que tocar. O `Player` agora fecha a saída após 2 s parado e reabre ao tocar.

### Forma de onda (cache do kernel frio, tocando ao mesmo tempo)

| Arquivo | Tempo | CPU do processo | RSS máx. |
|---|---|---|---|
| WAV 10 min, 48 kHz estéreo | 4,7 s | 1,3 s | 31,6 MB |
| MP3 10 min, 128 kbit/s | 2,8 s | 3,2 s | 31,8 MB |
| FLAC 10 min | 2,0 s | 2,4 s | 31,6 MB |
| WAV 1,9 GB (2 h 45 min) | 85,6 s | 18,9 s | 31,5 MB |

A geração do WAV é limitada pela leitura do cartão. A onda do arquivo de 1,9 GB ocupa 24 KB em cache.

### Biblioteca grande (3 repetições, mediana; cache do kernel frio)

| Caso | 1º quadro | Varredura concluída | CPU na varredura | RSS |
|---|---|---|---|---|
| 1000 itens, sem cache do app | 3408 ms | 4484 ms | 0,6 s | 33,5 MB |
| 1000 itens, com cache do app | 3513 ms | 3563 ms | 0,1 s | 33,6 MB |
| 5000 itens, sem cache do app | 3350 ms | 9350 ms | 3,7 s | 45,6 MB (pico 47,1) |
| 5000 itens, com cache do app | 3826 ms | 4439 ms | 0,5 s | 42,5 MB (pico 44,4) |

Com os dois caches quentes: 1000 itens, 1º quadro 1544 ms; 5000 itens, 1933 ms (varredura 2017 ms).

### Indexação durante a reprodução (5001 itens)

Todos os JSON alterados e "Atualizar biblioteca" pelo menu, cache do kernel solto: 6,4 a 6,8 s, 4,2 s de CPU, pico de 53,0 MB. `pw-top` com `ERR` 0 antes e depois (rodada de 8,1 s).

Botões durante a reindexação: 3 rodadas de 14 apertos, todos respondidos, p95 de 4,9 a 5,7 ms; uma volta da thread principal de 125 ms no fim de uma delas. Numa rodada anterior, com os apertos logo após escolher o menu, 2 de 10 ficaram sem quadro em 0,46 s e um levou 367 ms. Não se repetiu nos 42 apertos seguintes; a causa não foi identificada.

### Latência de botão

| Situação | p50 | p95 | máx. |
|---|---|---|---|
| Biblioteca parada (40) | 4,7 ms | 6,3 ms | 6,4 ms |
| Biblioteca tocando (40) | 4,7 ms | 5,4 ms | 7,5 ms |
| Busca no WAV de 1,9 GB (20) | 4,1 ms | 4,4 ms | 4,4 ms |
| 1000 itens, item a item (40) / página (20) | 4,3 ms | 6,0 ms | 6,0 ms |
| 5000 itens, item a item (40) / página (20) | 4,3 ms | 5,9 ms | 6,0 ms |

Na busca, o valor é até o quadro de resposta, não até o som no ponto novo.

## Simulação de aparelho mais fraco (não é um R36S)

RG35XX H limitado a **1 núcleo** (`cpu1..3` offline) e **1008 MHz** de máximo, `ondemand`. Serve para ver a folga do app; o R36S tem Cortex-A35, outra GPU, outro cartão e outro SO, e não foi testado. O `runemu.sh` religa os núcleos a cada abertura, então nas medições interativas o limite foi aplicado depois de o app abrir, e a inicialização foi medida chamando `RadioLog.sh` direto.

| Medida | Simulação | Normal |
|---|---|---|
| Só o app, frio / quente (mediana de 5) | 3170 / 1157 ms | 1933 / 642 ms |
| 5000 itens sem cache do app: 1º quadro / varredura | 3159 / 11869 ms | 1968 / 8148 ms |
| 5000 itens com cache do app: 1º quadro / varredura | 4017 / 4922 ms | 2408 / 2958 ms |
| CPU parado | 0,1 % | 0,1 % |
| CPU tocando WAV / 1,5x / MP3 / FLAC | 7,6 / 9,7 / 8,6 / 8,0 % | 6,2 / 8,4 / 7,4 / 7,1 % |
| Onda de 10 min WAV / MP3 / FLAC (tocando) | 4,2 / 4,9 / 3,6 s | 4,7 / 2,8 / 2,0 s |
| Botão p50 / p95 (biblioteca, busca) | 9 a 10 / 10 a 13 ms | 4 a 5 / 4 a 6 ms |
| Reindexação de 5001 tocando | 8,2 s, voltas de até 137 ms | 6,4 a 6,8 s, até 125 ms |
| Botões durante a reindexação (14) | todos, p95 15,9 ms | todos, p95 4,9 a 5,7 ms |

A memória não muda (31 a 53 MB). A onda do WAV não piora porque é limitada pelo cartão.

## Conferência de exclusão e MP3 VBR (2026-12-26, depois da revisão 01)

RG35XX H, programas de teste descartáveis em `/storage`, dados sintéticos, **cache de disco quente** (arquivos recém-escritos).

| Medida | Valor |
|---|---|
| 5000 itens: varredura sem cache do app | 1,03 s (5000 JSON lidos) |
| Conferência de exclusão lendo a pasta inteira (como era) | 0,54 s, 4999 JSON abertos |
| Conferência de exclusão com o catálogo | 0,08 s, 0 JSON abertos |
| Execução da exclusão (inclui os 0,5 s da segunda olhada no índice) | 0,73 s, 0 JSON abertos |
| Abrir MP3 VBR sem quadro Info, 100 MiB (6 h 47 min) | 0,18 s |

## Depois da revisão 02 (2026-12-26, RG35XX H)

Comparação lado a lado, mesmos dados sintéticos (41 itens; o tocado é um WAV de 15 min com 12 eventos e onda), app aberto por `RadioLog.sh` com pastas próprias, janela de 30 s começando 20 s depois de abrir. "Antes" é o binário do commit `9b5bff1`.

| Cenário | Antes | Depois |
|---|---|---|
| Parado na biblioteca | 0,1 %, 40,5 MB | 0,1 %, 40,7 MB |
| Tocando no Player | 8,4 %, 44,2 MB | 8,4 %, 44,0 MB |
| Tocando na biblioteca | 8,4 %, 44,2 MB | 8,5 %, 44,8 MB |
| Pausado | não medido | 0,1 %, 44,8 MB |

Os valores são maiores que os da tabela principal porque os dados são outros (mais itens, textos longos, eventos), não por causa da revisão.

## Binário final 0.1.0 (2026-12-26, RG35XX H)

11 gravações sintéticas (a tocada é um WAV de 10 min com 3 eventos e anotação), `RadioLog.sh` com pastas próprias, som mudo, janela de 30 s começando 25 s depois de abrir.

| Cenário | CPU | RSS |
|---|---|---|
| Parado na biblioteca | 0,1 % | 40,8 MB |
| Tocando no Player | 8,9 % | 45,8 MB |
| Tocando na biblioteca | 8,8 % | 45,9 MB |

## Carga mais pesada (revisão 03)

Com 5026 itens, onda e lista rolando, o revisor mediu pico de **74,3 MB** de RSS (os 53 MB acima são de uma reindexação de 5001 itens sem essa carga). Detalhes em `reviews/review-03-release.md`.

## Não medido

- R36S, X55 e Air X reais.
- Consumo de bateria e temperatura.
- Interrupções de áudio por audição ou gravação da saída: só o contador `ERR` do `pw-top` na indexação.
- Suspensão e retomada.
