# RadioLog Handheld: design system (v0.1.0)

Referência de implementação da UI (SDL2 + Dear ImGui, desenho próprio via `ImDrawList`). Textos da UI em pt-BR. Contrastes = WCAG, calculados. Larguras de rodapé e colunas medidas com Roboto Medium; revisado em capturas nas três resoluções (`screenshots/`) e no RG35XX H.

## 1. Regras gerais

1. A frequência é o maior texto de cada item ou tela.
2. Um único foco visível por vez. Cor nunca é o único sinal: estado = ícone + texto + cor.
3. `null` aparece como `Não informado` (cor `text.muted`), nunca `0`, vazio ou estimativa. Níveis sempre em `dBFS`, com a nota "não calibrado".
4. Nada do que está na tela exige analógico; ele só acelera.
5. Alterações de anotação são salvas na hora. Não existe botão Salvar.
6. Trocar de tela não para o áudio. Só pausa, fim da sequência, exclusão do item em reprodução ou saída param.
7. Nenhum widget padrão do ImGui visível (sem barra de título, borda, scrollbar ou `NavHighlight` padrão). Desligar a navegação do ImGui (`NavEnableGamepad`); o foco é do app, como no SDR++ Handheld.

## 2. Tokens

### 2.1 Cores

Base herdada de `handheld_widgets.h` do SDR++ Handheld (marcadas com =).

| Token | Hex | Uso | Contraste |
|---|---|---|---|
| `bg.canvas` = | `#0F1319` | Fundo, painéis | |
| `bg.bar` = | `#141920` | Barra superior e rodapé | |
| `bg.row` = | `#1F252D` | Linha, cartão, tecla | |
| `bg.raised` = | `#2C3743` | Seleção em painel sem foco, trilho, chip neutro | |
| `bg.focus` = | `#1A5874` | Item focado | |
| `bg.scrim` | `#000000` a 70 % | Atrás de modal | |
| `line` = | `#2D3742` | Divisória decorativa | 1,5 (decorativa) |
| `text` = | `#ECF1F6` | Principal | canvas 16,4; row 13,6; focus 6,9 |
| `text.muted` | `#A3AFBC` | Secundário | canvas 8,4; row 6,9; raised 5,4 |
| `text.onFocus` | `#C9D4DE` | Secundário sobre `bg.focus` | 5,2 |
| `accent` = | `#48D9FF` | Foco, unidade, progresso, teclas | canvas 11,2; row 9,3; focus 4,7 |
| `accent.ink` = | `#06161E` | Texto sobre `accent`, `good`, `user` | 11,1 / 10,7 / 9,5 |
| `good` = | `#60DE80` | Sinal recuperado, sucesso | canvas 10,9 |
| `warn` = | `#FFC040` | Incompleta, aviso | canvas 11,4; row 9,5 |
| `warn.ink` = | `#281A00` | Texto sobre `warn` | 10,4 |
| `bad` | `#FF8585` | Texto de erro | canvas 7,9; row 6,6 |
| `rec` = | `#C82424` | Fundo do chip GRAVANDO e do botão Excluir, texto branco | 5,6 |
| `user` | `#D9A6FF` | Dado anotado pelo usuário | canvas 9,6; row 8,0 |
| `star` | `#FFD24A` | Avaliação | row 10,7; focus 5,4 |
| `wave.idle` | `#6F8699` | Onda não tocada, contorno de seleção inativa | canvas 4,9 |

Proibido: `text.muted`, `bad` ou `wave.idle` como texto sobre `bg.focus` (< 4,5). Ali o secundário vira `text.onFocus` e o erro vira chip sólido.

### 2.2 Perfis e medidas

| Token (px) | Compact 640x480 | Wide 1280x720 | FullHD 1920x1080 |
|---|---|---|---|
| Escolha automática (largura lógica) | < 960 | 960 a 1599 | >= 1600 |
| `font.meta` (mínimo do app) | 18 | 22 | 32 |
| `font.body` | 20 | 24 | 36 |
| `font.title` | 22 | 28 | 42 |
| `font.freqRow` | 26 | 30 | 42 |
| `font.freqHero` | 56 | 64 | 96 |
| `topBar` | 40 | 48 | 72 |
| `footer` | 36 | 44 | 66 |
| Área útil (altura) | 404 | 628 | 942 |
| `margin` / `gap` | 12 / 8 | 16 / 16 | 24 / 24 |
| `space` 1/2/3/4 | 4/8/12/16 | 5/10/15/20 | 8/16/24/32 |
| `row.list` (2 linhas) | 62 | 73 | 98 |
| `row.menu` (1 linha) | 46 | 54 | 80 |
| `radius` sm/md/lg | 4/6/10 | 5/8/12 | 8/12/18 |
| `focus.border` / `focus.bar` | 2 / 4 | 2 / 5 | 3 / 8 |
| `scrollbar` | 4 | 5 | 8 |
| `chip.h` | 24 | 29 | 42 |

- Resolução diferente das três: usar o perfil da largura e esticar só os painéis; os tamanhos de fonte não mudam.
- O ajuste manual não pode escolher perfil cuja soma de painéis não caiba: Wide exige largura >= 1200; FullHD, >= 1800. Opções inválidas aparecem desabilitadas com o motivo.
- Coordenadas inteiras para texto e linhas (evita borrão).

### 2.3 Tipografia

- **Roboto Medium**, a mesma do SDR++ Handheld. Licença: Apache 2.0 (Roboto clássica) ou OFL 1.1 (Roboto 3.x). Conferir a versão do arquivo empacotado e incluir o texto correspondente em `licenses/`.
- Hierarquia por tamanho e cor; não há segundo peso. Algarismos da Roboto têm largura fixa: não usar fonte mono.
- Assar no atlas só os 5 tamanhos do perfil ativo, 1:1, sem ampliar bitmap. `font.freqHero` só com `0-9 . , - espaço k M G H z`.
- Faixas: U+0020-017F, grego, cirílico, U+2013, U+2014, U+2018-201D, U+2022, U+2026, U+2212. Fora disso, glifo substituto; o dado original não é alterado.
- Texto longo: reticências no fim. Só a linha focada pode rolar (espera 1 s, 40 px/s, uma passada, para). Rolagem desligada em "Reduzir movimento".
- Ícones (estrela, play, pausa, alerta, marcadores, setas, teclas) são primitivas do `ImDrawList`, nunca glifos da fonte. Os símbolos dos wireframes são só ilustração.

### 2.4 Formatos

| Dado | Formato |
|---|---|
| Frequência >= 1 MHz | `7.355 MHz`; Hz só se != 0, menor e em `text.muted`: `7.355`**.500** ` MHz` |
| Frequência < 1 MHz | `810 kHz`; mesma regra para Hz. Unidade em `accent` |
| Separadores | Frequência usa ponto, como no SDR++; demais números usam vírgula (`10,8 dB`) |
| Data/hora na lista | `26/12/26 12:44`, local da gravação (`start_utc` + `utc_offset_minutes`) |
| Data/hora em Detalhes | `26/12/2026 12:44:11 (UTC-5)` e linha UTC separada |
| Duração | `9:20`, `1:09:20` |
| Tamanho | `8,6 MB` (base 1024) |
| SINPO | `45344`; campo vazio = `–` (`4–3––`) |
| `band: "NO BAND"` | `Fora de faixa` (CSV mantém o original) |
| Nome de banda | pt-BR na tela (`41 m Radiodifusão`, `Aviação`); o CSV mantém o valor bruto |
| Data na lista | Sem o ano quando é o ano corrente (`26/12 12:44`) |
| Fuso (`utc_offset_minutes`) | `UTC-3`, nunca os minutos crus |

Emissora exibida, em ordem: anotação do usuário, `station.memory_name`, `station.name` (RDS), `Sem emissora`. A primeira leva o ponto `user`.

### 2.5 Movimento e redesenho

- Transições: nenhuma entre telas; modal e toast com fade de 120 ms. "Reduzir movimento" remove tudo.
- Redesenhar só com entrada, evento de worker, animação em curso ou mudança visível do cursor de reprodução (>= 1 px ou troca de segundo; teto de 15 qps). Parado: 0 qps.
- Progresso de indexação e de onda: no máximo 4 atualizações/s.

## 3. Componentes

| Componente | Especificação |
|---|---|
| **TopBar** | `bg.bar`, linha inferior `line`. Esquerda: título ou abas. Direita: indexação, mini-estado do áudio (play/pausa + tempo), bateria e relógio (se cabem, nesta ordem de prioridade) |
| **Tabs** | `Gravações` / `Sessões` seguidas da tecla `SELECT`. Ativa: `text` + sublinhado `accent` de 3 px; inativa: `text.muted` |
| **HintBar** | Rodapé (dicas opcionais saem primeiro; o toast ocupa este lugar). Tecla em contorno `accent` + rótulo `text`; gap 14/18/26. Centralizado. Vem da tabela da tela (seção 6) e do mapeamento vigente. Se faltar largura, omite do fim, mas `Voltar`/`Cancelar` nunca sai |
| **KeyGlyph** | Botões frontais: losango de 4 pontos (18 px no Compact) com o ponto da posição física preenchido + letra. Outros: `L1`, `START`, seta |
| **RecordingRow** | Seção 3.2 |
| **SessionRow** | Mesma caixa: 1ª linha frequência e emissora; 2ª data, `3 partes`, duração total, alertas |
| **MenuRow** | Rótulo à esquerda, valor à direita (`accent`; `text` se focado), setas triangulares se ajustável, `>` se abre algo |
| **Chip** | `chip.h`, raio `sm`, padding `space.2`. Variantes: neutro (`bg.raised`/`text`), alerta (`warn`/`warn.ink`), gravando (`rec`/branco), usuário (contorno `user`) |
| **Stars** | 5 estrelas de 14/17/25 px; cheia `star`, vazia só contorno `wave.idle`. Sem avaliação: nada na lista; `Não informado` nos detalhes |
| **Panel** | `bg.canvas`, raio `lg`, contorno `line` 1 px; com foco, contorno `accent` 1 px e título em `accent` |
| **Modal** | `bg.bar`, raio `lg`, `bg.scrim`. Compact: 592 de largura; Wide: 720; FullHD: 1080. Um por vez |
| **Sheet** | Seletores, menu e filtros. Compact: tela cheia entre barras. Wide: 552 à direita. FullHD: 760 à direita. A tela de baixo se reflui na largura restante (uma coluna), nunca fica cortada |
| **Toast** | No lugar do rodapé, nunca sobre dados, com barra lateral na cor do tom (ok, aviso, erro); 2,5 s (erro 5 s); não captura botões; some no próximo aperto e ao trocar de tela. Não aparece no assistente |
| **ProgressBar** | 6/8/12 px, trilho `bg.raised`, `accent`; indeterminada = texto com contagem, sem animação contínua |
| **Scrollbar** | Só indicador, `wave.idle`; polegar mínimo de 24 px |

### 3.1 Estados de foco

| Estado | Aparência |
|---|---|
| Normal | `bg.row` |
| Focado | `bg.focus` + borda `accent` (`focus.border`) + barra esquerda `accent` (`focus.bar`) |
| Selecionado em painel sem foco | `bg.raised` + borda `wave.idle` 1 px |
| Pressionado | `bg.focus` com borda `text` por 80 ms |
| Desabilitado | Texto `text.muted`, sem valor; pode receber foco e explica o motivo no rodapé da linha |
| Tocando agora | Ícone play/pausa `accent` antes da frequência; independente do foco |

A borda é obrigatória: `bg.focus` contra `bg.row` tem só 2,0:1. O foco volta ao mesmo `recording_id` após ordenar, filtrar ou reindexar; se ele sumiu, vai ao vizinho de mesmo índice.

### 3.2 RecordingRow

Compact: linha 616x62, padding 12, área interna 584 (descontados scrollbar e respiro).

```text
|4|12|--- 180 ---|8| 52 |10|------ 256 ------|8|- 70 -|12|
| |  |7.355 MHz  | |WFM |  |Emissora         | | 9:20 |     linha 1: 34 px
| |  |26/12/26 12:44 | Fora de faixa | ★★★★☆ | MP3  [CHIP] |  linha 2: 28 px
```

| Coluna | Compact | Wide | FullHD |
|---|---|---|---|
| Frequência (`freqRow`; Hz e unidade menores, na mesma base) | 156 | 184 | 250 |
| Modo (`meta`) | 52 | 62 | 90 |
| Emissora (`body`) | resto | resto | resto |
| Duração (`meta`, à direita) | 70 | 92 | 126 |

Linha 2 em `meta`: data, `Parte N` (só em sessão com várias partes, no lugar do formato), banda, estrelas, formato; chip de estado à direita. Faltando espaço, sai primeiro o formato, depois a banda.

### 3.3 Estados da gravação

| Estado | Condição | Lista | Player/Detalhes | Ações |
|---|---|---|---|---|
| Completa | `complete` | Sem chip | Sem aviso | Todas |
| Ativa | `recording` | Chip `● GRAVANDO` (`rec`), barra esquerda `rec`; duração do JSON com `+` (`2:10+`) | Faixa "Gravação em andamento no SDR++" | Detalhes e anotar. Tocar e excluir desabilitados, com motivo |
| Incompleta | `incomplete` | Chip `! INCOMPLETA` (`warn`) | Faixa `warn` com o motivo traduzido (seção 8) | Todas; se a decodificação falhar, estado de erro |
| Sem áudio | Arquivo ausente | Chip contorno `bad` `SEM ÁUDIO` | Onda trocada por mensagem | Detalhes, anotar, excluir |
| Metadados inválidos | JSON corrompido/ausente | Frequência `—`, nome do arquivo na linha 1, chip `bad` `SEM DADOS` | Detalhes mostra só o que existe | Tocar se houver áudio; excluir desabilitado (não dá para provar que está inativa); anotar só com `recording_id` válido |

O ponto do chip GRAVANDO não pisca. Barra de foco tem prioridade sobre a barra `rec`; o chip permanece.

## 4. Navegação

```text
Biblioteca (Gravações <-SELECT-> Sessões)
 |- A ........ Player ........ SELECT Eventos | Y Anotações
 |- direita .. Detalhes (ou Partes, em Sessões)
 |- X ........ Filtros ....... Pesquisa (1ª linha)
 |- Y ........ Anotações ..... Seletor | SINPO | Teclado
 `- START .... Menu .......... Configurações | Exportar | Excluir | Sair
```

| Tarefa | Botões |
|---|---|
| Tocar a gravação focada | A (1) |
| Pausar de qualquer tela | SELECT + A (1) |
| Anotar a focada ou a que toca | Y (1) |
| Dar 4 estrelas a partir da lista | Y, baixo até Avaliação, direita x4 |
| Filtrar por modo | X, baixo, direita |
| Pesquisar | X, A (2) |
| Ver sessões | SELECT (1) |
| Pular ao próximo evento | R2 (1) |

`B` sobe um nível e restaura foco e rolagem. Na Biblioteca, `B` limpa a pesquisa/filtros ativos (com toast "Filtros limpos") e, sem filtros, não faz nada. Sair: menu ou SELECT + START.

**Menu (START)**, contextual, foco na primeira linha:
`Detalhes`, `Anotações`, `Ver sessão`, `Tocando agora` (se houver e fora do Player); divisória; `Excluir gravação...` em vermelho; divisória; `Exportar CSV`, `Atualizar biblioteca`, `Ajuda dos controles`, `Configurações`, `Sair`. Filtros ficam só em `X`.
O título identifica o alvo: `7.355 MHz · 26/12/26 12:44`. Exportar respeita o filtro e pergunta `Todas (2.340)` ou `Filtradas (128)` só quando há filtro. Se alguma gravação tiver localização, antes de criar o arquivo aparece `Exportar sem coordenadas` (foco inicial) ou `Exportar com coordenadas`. Na Biblioteca, o foco inicial é o primeiro item que toca; em item que não toca, `A` abre os detalhes e o rodapé diz `Detalhes`.

## 5. Wireframes

`[A]` = KeyGlyph. Números à direita = altura em px. O foco aparece como `>`.

### 5.1 Biblioteca

**Compact** (6 linhas visíveis; 32 + 6 x 62 = 404)

```text
+-------------------- 640 --------------------+
| Gravações  Sessões [SELECT]    ▶ 3:12   87% | 40
+---------------------------------------------+
| 128 de 2.340 · Data, recentes · WFM         | 32 resumo do filtro
|>7.355 MHz   WFM  Rádio Exemplo         9:20 | 62
| 26/12/26 12:44  Fora de faixa  ★★★★☆  MP3   |
| 99.700 MHz  WFM  Exemplo FM         1:09:20 | 62
| 26/12/26 11:30  FM           [! INCOMPLETA] |
| ...                                         | 62 x 4
+---------------------------------------------+
|[A]Tocar [X]Filtrar [Y]Anotar [>]Detalhes [START]Menu| 36
+---------------------------------------------+
```

**Wide** (lista x16 w680; detalhe x712 w552; resumo 40 + 8 x 73)

```text
+------------------------------ 1280 ------------------------------+
| Gravações  Sessões [SELECT]                  ▶ 3:12   87%  12:51 | 48
+------------- 680 --------------+16+------------- 552 ------------+
| 128 de 2.340 · Data, recentes  |  | 7.355 MHz              WFM   | 80 freqHero
|>7.355 MHz  WFM Rádio Ex.. 9:20 |  | Rádio Exemplo •    ★★★★☆     | 40
| 26/12/26 12:44 Fora de.. MP3   |  | [onda reduzida, sem cursor]  | 72
| 99.700 MHz WFM Exemplo FM ...  |  | Gravação | RF | Sinal | ... | 36
| ...  8 linhas de 73            |  | rótulo ............... valor | 38 x n
+--------------------------------+--+------------------------------+
|                             rodapé                               | 44
+------------------------------------------------------------------+
```

**FullHD**: dois painéis, como no Wide (lista x24 w1040; detalhe w808). No detalhe: frequência, emissora, avisos (até 3 linhas), onda, seção (Resumo por padrão) e, abaixo, Eventos na largura toda.

`freqHero` reduz até 60 % para caber no painel. O painel lateral atualiza 150 ms após o foco parar e quando a onda entra no cache; ondas reduzidas só do cache, nunca geradas pela rolagem. `direita`/`esquerda` movem o foco entre painéis; `A` na lista sempre toca.

### 5.2 Player

**Compact** (área útil 404; soma 382 + respiros)

```text
+---------------------------------------------+
| Player                      Parte 2/3   87% | 40
+---------------------------------------------+
|          7.355 MHz                          | 96 freqHero 56, centrado
| Rádio Exemplo                    ★★★★☆      | 32
| WFM · Fora de faixa · 26/12/26 12:44 · MP3  | 26
| ▁▃▅▇▅▃▂▁▂▅▇█▇▅▃|▁▂▃▅▃▂▁▁▂▃▂▁▂▃▅▇▅▃▂▁        | 120 onda, x12 w616
|     ◆      ▼▲        ●3                     | 24 marcadores
| 3:12                              -6:08     | 40 title; total na linha abaixo
| ▶   Passo 10 s      1,0x      Total 9:20    | 36
+---------------------------------------------+
|[A]Pausar [<>]Buscar [Y]Anotar [SELECT]Eventos [B]Voltar| 36
+---------------------------------------------+
```

**Wide**: coluna principal x16 w808; Eventos x840 w424, sempre visível.

```text
| 7.355 MHz (64)                    | Eventos (12)            | 104
| Rádio Exemplo   ★★★★☆             |>0:00 Início do pedido   | 40
| WFM · Fora de faixa · data · MP3  | 1:20 Frequência alterada| 32
| [onda 808 x 240]                  |      7.355 » 7.360 MHz  | 240
| [marcadores]                      | 3:02 Sinal perdido      | 32
| 3:12                     -6:08    | ...                     | 48
| ▶ Passo 10 s   1,0x   Total 9:20  | Partes: 1 [2] 3         | 48
```

**FullHD**: principal x24 w1204 (onda 1204 x 400); à direita x1252 w644, Eventos (altura 560) sobre Anotações (altura 358, leitura; `Y` edita), gap 24.

- Passo (`cima`/`baixo`) e velocidade (`X`) aparecem, com os botões, na linha de estado. `R1`/`R2 Marcador` é a primeira dica a sair quando falta largura.
- Lista de eventos sem foco destaca só o evento atual (nenhum antes do primeiro). Marcadores agrupam em faixas fixas de 24/28/40 px com a contagem até `99+`.
- Buscar segurando: no máximo um décimo da duração por segundo, parando 5 s antes do fim; o destino aparece junto ao cursor.
- Buscar: segurar `esquerda`/`direita` acelera o passo (x1; após 1,5 s x3; após 4 s x6). A posição muda na tela na hora; o decodificador só recebe o destino 150 ms após o último passo ou ao soltar.
- Passos: 1, 5, 10, 30, 60, 300 s. Velocidades: 0,5 / 0,75 / 1,0 / 1,25 / 1,5 / 2,0, tom preservado se a arquitetura permitir.
- Fim da parte: emenda a próxima da sessão com toast `Parte 3 de 3`. Lacuna: `Parte 2 ausente, seguindo para a 3`. Fim da sessão: para no final.
- Lista de Eventos no Compact é um Sheet; `A` salta 2 s antes do evento e fecha.

### 5.3 Detalhes

```text
+---------------------------------------------+
| 7.355 MHz · Rádio Exemplo                87%| 40
+---------------------------------------------+
|  <  Sinal  3/10  >       R1 R2              | 40 seção
| SNR médio                         10,8 dB   | 34
| SNR mínimo / máximo          8,5 / 14,2 dB  | 34
| Nível médio                    -42,9 dBFS   | 34
| ...                                         |
| Não calibrado: não compare entre receptores.| nota
| Indisponíveis: Silenciador (nível)          | agrupados no fim da seção
+---------------------------------------------+
|[A]Tocar  [Y]Anotar  [R1 R2]Seção  [B]Voltar | 36
+---------------------------------------------+
```

Wide/FullHD: mesma tela em dois painéis, índice de seções (w300 / w460) à esquerda, campos à direita.

Ordem das seções (as vazias são puladas e aparecem apagadas no índice; o contador conta só as que têm dados):

| Seção | Campos |
|---|---|
| Resumo | banda, início, duração, SNR médio e mínimo, avaliação, SINPO, comentário (até 3 linhas), emissora original; em duas colunas quando cabem |
| Suas anotações | emissora, país, idioma, SINPO, avaliação, etiquetas, comentário (`Adicionar` se vazio) |
| Radiofrequência | sintonizada, central, banda, modo, filtro, silenciador, de-ênfase, estéreo |
| Sinal | SNR, nível e piso (último, mín, máx, médio), medições, perdas, interrupções; nota única "Níveis em dBFS, não calibrados" |
| RDS | PI, PS, PTY, radiotexto, frequências alternativas, memória usada |
| Receptor SDR | fonte, dongle, sintonizador, ganho/AGC, taxa IQ, ppm, bias-tee, amostragem direta |
| Equipamento | aparelho, SoC, app e versão, sistema, filtros e amplificadores |
| Antena | tipo, modelo, comprimento, orientação |
| Localização | local, coordenadas, altitude, precisão, grid, fonte |
| Eventos | tempo, tipo, detalhe; `A` toca dali |
| Sessão | parte n de N, partes e estados; `A` abre a parte |
| Arquivo | arquivo, estado, motivo, início/fim local e UTC, fuso, duração, tamanho, formato, codificador, taxa, canais, bits, bitrate/nível FLAC, pré-gravação, pico, RMS, saturadas, perdidas |

Origem do dado: original = texto normal; anotação do usuário = ponto e rótulo `user`; `manual.*` do JSON = original com o sufixo "(estação)". Se usuário e original divergem, mostra a anotação e, abaixo em `muted`, `Original: ...`. Campos `null` não ocupam linha: vão para "Indisponíveis" ao fim. Seção toda nula: "O SDR++ não registrou estes dados." RDS só com `station.rds` presente; `location: null` = "Localização desativada nesta gravação."

### 5.4 Anotações

```text
+---------------------------------------------+
| Anotações · 7.355 MHz 26/12/26 12:44        | 40
+---------------------------------------------+
|>Avaliação           ◀ ★★★★☆ ▶               | 46
| Emissora              Rádio Exemplo •     > | 46
| País                  Brasil •            > | 46
| Idioma                Não informado       > | 46
| SINPO                 45344 •             > | 46
| Etiquetas             DX, noturna •       > | 46
| Comentário            Sinal estável co... > | 46
| RDS: EXEMPLO    Repetir copia da anterior   | 40 contexto da linha
+---------------------------------------------+
|[A]Editar [X]Limpar [Y]Repetir última [B]Voltar| 36
+---------------------------------------------+
```

- Avaliação é o primeiro campo e o foco inicial. `esquerda`/`direita` em Avaliação: vazio, 1 a 5 (do vazio, direita dá 1 e esquerda dá 5). `Y` preenche **só campos vazios** de emissora, país e idioma com os da última gravação anotada; toast lista o que copiou. `X` limpa o campo; toast `Emissora limpa · X desfaz`. O desfazer (um nível) vale para a mesma linha ou enquanto o campo seguir vazio, e também reverte o `Y`.
- Wide: formulário w680 + contexto w552 (dados originais, para consultar ao anotar). FullHD: + sessão, só quando há várias partes. Etiquetas em até 2 linhas; comentário em até 3 (focado, no Compact) ou 6.
- Falha ao gravar: faixa `bad` fixa "Anotação não salva: <motivo>. [A] Tentar de novo"; o valor digitado permanece.

**Seletor** (emissora, país, idioma, etiquetas)

```text
| Emissora                                    | 40
| Sugestões desta gravação                    | 30
|>EXEMPLO  (RDS)                              | 46
| Usadas recentemente                         | 30
| ★ Rádio Exemplo                             | 46
| Exemplo FM                                  | 46
| Todas (A-Z) ...                             |
|[A]Escolher [X]Digitar [Y]Favorito [B]Voltar | 36
```

Ordem: valor atual, sugestões (memória, RDS), favoritos, 5 usados recentemente, todos (A-Z). Sem duplicatas. Sugestão nunca é aplicada sozinha. País e idioma: lista ISO em pt-BR embutida, recentes primeiro. Etiquetas: seleção múltipla com caixas; `A` marca, `B` conclui. `L1`/`L2` pulam página; em listas > 50, `R1`/`R2` pulam a letra inicial.

**SINPO** (Compact: 5 colunas de 112, gap 12, x16)

```text
|    S        I        N        P        O    | 34
|  Sinal   Interf.   Ruído  Propag.   Geral   | 28
|   ▲                                         | 20
| [  4  ]  [  5  ]  [  3  ]  [  –  ]  [  –  ] | 90 freqHero
|   ▼                                         | 20
| 4 = Bom                                     | 40 significado da nota
| 453––                                       | 40
|[<>]Campo [^v]Nota [X]Limpar  [A]Concluir    | 36
```

Ciclo da nota: `–`, 1 a 5, sem dar a volta. Primeira `cima` num campo vazio vai a 3. Escala: S 5 excelente, 4 bom, 3 regular, 2 fraco, 1 quase inaudível; I, N e P 5 nenhum(a), 4 leve, 3 moderado(a), 2 severo(a), 1 extremo(a); O 5 excelente, 4 bom, 3 regular, 2 ruim, 1 inutilizável. O campo O nunca é calculado.

**Teclado virtual** (Compact: tecla 56x54, gap 6, x13; Wide: 88x72, gap 8; FullHD: 132x104, gap 12)

```text
| Emissora: Rádio Exem|                       | 56 campo com cursor
| [Rádio Exemplo] [Exemplo FM]                | 40 sugestões por prefixo
|  1  2  3  4  5  6  7  8  9  0               | 54
|  q  w  e  r  t  y  u  i  o  p               | 54
|  a  s  d  f  g  h  j  k  l  ç               | 54
|  z  x  c  v  b  n  m  ,  .  -               | 54
| [R1]Aa [R2]áé #? [SELECT]acento [L1][L2]cursor | 34 legenda
|[X]Apagar (segure: tudo) [Y]Espaço [START]OK | 36
```

- Sem sugestões por prefixo, a faixa mostra `Sem sugestões` (o teclado não se move). Segurar `X` por 0,8 s apaga tudo.
- `A` digita; `X` apaga (repete); `Y` espaço; `L1`/`L2` cursor; `R1` minúscula/Maiúscula/CAIXA; `R2` alterna letras, acentos (`á à â ã é ê í ó ô õ ú ü ç ñ`) e símbolos; `SELECT` percorre os acentos da última letra; `START` conclui; `B` cancela (com texto alterado, pergunta "Descartar texto?", foco em `Continuar`).
- O D-pad dá a volta nas bordas. `cima` na 1ª fileira entra nas sugestões; `A` completa e conclui. Maiúscula automática no início.
- Limites: emissora 80, etiqueta 32, comentário 2000 caracteres; contador a partir de 80 %. Comentário usa 3 linhas de campo (100 px) e esconde as sugestões no Compact.

### 5.5 Sessões

```text
| Gravações  Sessões [SELECT]             87% | 40
| 412 sessões · Data, recentes                | 32
|>7.355 MHz   Rádio Exemplo           1:32:10 | 62
| 26/12 12:44 · WFM · FM · 3 partes [! FALTA] |
| ...                                         |
|[A]Tocar [X]Filtrar [Y]Anotar [>]Partes [START]Menu| 36
```

- Linha 2: data, modo, banda e `N partes` (nada se for uma só); `+` na duração de sessão ativa.
- `A` toca a partir da primeira parte tocável. `direita` abre as partes (RecordingRow com `Parte n`); no Wide/FullHD elas ficam no painel direito.
- Várias frequências: mostra a da primeira parte + `+2`. Parte que falta entre as presentes: linha fantasma tracejada `Parte 2 ausente`, sem foco. Partes finais ausentes não são dedutíveis: não afirmar que a sessão está completa.
- Sessão com parte ativa: chip GRAVANDO. Sessão de 1 parte aparece normalmente. Excluir age numa parte por vez.

### 5.6 Filtros, ordenação e pesquisa

```text
| Filtros                      128 de 2.340   | 40 contagem ao vivo
|>Pesquisar            "exemplo"            > | 46
| Ordenar por        ◀ Data, recentes ▶       | 46
| Banda              ◀ Todas ▶                | 46
| Modo               ◀ WFM ▶                  | 46
| Data               ◀ Últimos 7 dias ▶       | 46
| Emissora             Todas                > | 46
| Avaliação          ◀ 3 ou mais ▶            | 46
| Estado             ◀ Todos ▶                | 46
| Só com várias partes ◀ Não ▶                | 46
| Limpar tudo                                 | 46
|[A]Escolher [<>]Mudar [X]Limpar [B]Ver lista | 36
```

- Efeito imediato, sem "Aplicar". `X` limpa a linha; segunda vez seguida em linha já vazia limpa todas. Limpar tudo mostra `Filtros limpos · X desfaz` por 2,5 s (qualquer outro aperto encerra). A contagem usa a mesma frase na barra e no menu de exportação, e o resumo fica em `accent` com filtro ativo. A seleção múltipla abre no primeiro item marcado. `A` em Banda, Modo e Emissora abre seleção múltipla só com valores existentes na biblioteca.
- Ordenar: data (recentes/antigas), frequência (crescente/decrescente), emissora A-Z, duração, avaliação. Ausentes sempre no fim.
- Data: Todas, Hoje, 7 dias, 30 dias, Este ano, Intervalo (dois seletores dia/mês/ano). Avaliação: Todas, 1 a 5 ou mais, Sem avaliação. Estado: Todos, Completas, Incompletas, Gravando, Com problema.
- Pesquisa: teclado virtual, sem distinção de acento/caixa, em emissora, frequência (`7355`, `7.355`), etiquetas, comentário e nome do arquivo. Filtra ao concluir. Filtros persistem até sair; a ordenação persiste sempre.
- Wide: Sheet à direita com a lista visível atualizando. FullHD: igual.

### 5.7 Configurações

```text
| Configurações                               | 40
|>Pasta das gravações   /storage/roms/sd... > | 46
| Tamanho da interface ◀ Automático ▶         | 46 Automático | Compact | Wide | Full HD
| Controles             RG35XX H            > | 46
| Passo de busca       ◀ 10 s ▶               | 46
| Tocar partes em sequência   ◀ Sim ▶         | 46
| Reduzir movimento    ◀ Não ▶                | 46
| Armazenamento e cache                     > | 46 uso, limpar ondas, reconstruir índice
| Sobre e licenças (linhas longas quebram)  > | 46
|[A]Abrir [<>]Mudar [B]Voltar                 | 36
```

Trocar "Tamanho da interface" aplica na hora e pede confirmação com contagem de 10 s; sem resposta, volta ao anterior.

**Pasta**

```text
| /storage/roms/sdrpp-recordings              | 40 caminho, reticências no meio
| 2.340 gravações encontradas aqui            | 32 contagem em segundo plano
|>..                                          | 46
| 2025                                      > | 46
|[A]Abrir [X]Usar esta [B]Voltar              | 36
```

Só pastas. `B` sai sem mudar; `..` sobe. `X` em pasta sem gravações pede confirmação. A seguir: indexação. As anotações não dependem da pasta.

**Controles**

```text
| Controles                                   | 40
| Aparelho           ◀ Automático (RG35XX H) ▶| 46
| Trocar A e B       ◀ Não ▶                  | 46
| Trocar X e Y       ◀ Não ▶                  | 46
|>Confirmar                      A (direita)  | 46
| Voltar                         B (embaixo)  | 46
| ... demais funções da seção 6.1             |
| Testar controle                           > | 46
| Restaurar padrões                           | 46
```

- `A` numa função abre a captura: "Solte tudo e aperte o botão para **Confirmar**" com contagem de 8 s (expirou = cancela). Botão ocupado: as funções trocam entre si e um toast informa. Direcional, FN, SELECT + START e L1 + R1 são recusados com o motivo.
- Um botão pressionado durante a troca fica inerte até ser solto.
- Testar controle: desenho do aparelho com botões acesos e eixos; sai segurando Voltar 1 s ou após 10 s sem entrada.

### 5.8 Exclusão (dupla confirmação)

```text
Passo 1                                    Passo 2
+-------------- 592 ---------------+       +-------------- 592 ---------------+
| Excluir esta gravação?           | 44    | Excluir definitivamente?         | 44
| 7.355 MHz · Rádio Exemplo        | 34    | 7.355 MHz · 26/12/26 12:44       | 34
| 26/12/26 12:44 · 9:20 · parte 1/3| 30    | Não é possível desfazer.         | 30
| 20261226_124411_7.355MHz_WFM.mp3 | 30    |                                  |
| Áudio e JSON · libera 8,6 MB     | 30    | [======------------]             | 24
| Suas anotações serão mantidas.   | 30    | Segure [X] por 2 s               | 34
| >[ Cancelar ]     [ Excluir... ] | 52    |                                  |
+----------------------------------+       +----------------------------------+
 [<>]Escolher [A]Confirmar [B]Cancelar      [X]Segure 2 s para excluir [B]Cancelar
```

- Passo 1 com foco inicial em **Cancelar**. O passo 2 usa outro botão e ação de segurar, para que apertos repetidos de `A` não excluam. Soltar antes zera a barra. X já pressionado ao abrir não conta.
- O estado é relido ao abrir o passo 1 e imediatamente antes de excluir. Se virou ativa ou mudou: "A gravação mudou e não foi excluída."
- Item tocando: o passo 1 avisa "A reprodução será interrompida"; só para após o passo 2.
- Sucesso: toast `Excluída · 8,6 MB liberados`, foco no próximo item. Falha parcial: modal com o que saiu e o que restou, `Tentar de novo` / `Fechar`; o item fica na lista com chip `EXCLUSÃO PENDENTE` (contorno `bad`).

### 5.9 Vazio, erro, indexando

Bloco centrado: ícone 48/58/86 px, título `font.title`, até 2 linhas `font.body`, uma ação.

| Situação | Título | Texto | Ação |
|---|---|---|---|
| Pasta sem gravações | Nenhuma gravação aqui | Grave no SDR++ Handheld ou escolha outra pasta. | `A` Escolher pasta |
| Filtro sem resultado | Nada com estes filtros | WFM · Últimos 7 dias | `X` Filtros, `B` Limpar |
| Pasta inacessível | Pasta não encontrada | Caminho. O cartão está inserido? | `A` Tentar de novo, `X` Escolher pasta |
| Áudio ausente | Áudio não encontrado | Nome do arquivo. Detalhes e anotações continuam disponíveis. | `B` Voltar |
| Decodificação falhou | Não foi possível tocar | Motivo curto. A gravação pode estar incompleta. | `A` Tentar de novo, `B` Voltar |
| Saída de áudio falhou | Sem saída de áudio | Feche outros aplicativos de áudio. | `A` Tentar de novo |
| Sem anotações | (na linha) `Adicionar`; no Player, `Sem anotações.` | | `Y` Anotar |

- Primeira indexação: lista já utilizável e crescente; no resumo, `Indexando 820 de 2.340` + ProgressBar de 6 px. Total desconhecido: `Indexando · 820`. Não ordenar de novo sob o foco: novos itens entram sem mover a linha focada na tela.
- Reindexação incremental: só o ícone na TopBar. Itens com problema: contados na linha de resumo (`· 3 com problema`), sem toast; localizáveis em Estado = Com problema.
- Abertura do app: primeiro quadro com a estrutura e o índice salvo; nenhuma tela de abertura.

## 6. Controles

### 6.1 Funções e padrões

Mesma convenção do SDR++ Handheld: **a letra impressa manda, não a posição**. A confirma, B volta, em todo aparelho.

| Função | Padrão | Equivale no SDR++ |
|---|---|---|
| Confirmar | A | Confirm |
| Voltar | B | Back |
| Filtro / velocidade | X | Filter (cicla a largura; aqui, a velocidade) |
| Anotar | Y | Memories (guardar/favoritar) |
| Menu | START | Menu |
| Alternar / modificador | SELECT (age ao soltar) | Mute / modificador |
| Anterior / página acima | L1 | Memory - |
| Próxima / página abaixo | L2 | Memory + |
| Trecho anterior (grupo, seção, marcador) | R1 | Seek up |
| Trecho seguinte | R2 | Seek down |

Regra única dos ombros: **1 = anterior/acima, 2 = próximo/abaixo**. Divergência consciente: no SDR++, R1 é seek para frequência maior; aqui R1 é sempre anterior. O direcional não é remapeável.

### 6.2 Posição por aparelho

| Perfil | Direita | Embaixo | Cima | Esquerda |
|---|---|---|---|---|
| RG35XX H, R36S, X55 (Nintendo) | A | B | X | Y |
| Air X (Xbox) | B | A | Y | X |

- Detecção pelo device tree (`model` + `compatible`), com as mesmas palavras do SDR++: `rg35xx-h`, `x55`, `air x`/`mangmi`, `r36s`/`r35s`/`rk3326`.
- O perfil só muda o desenho do KeyGlyph e as descrições (`A (direita)`). Quem corrige um mapeamento SDL invertido é `Trocar A e B` / `Trocar X e Y`, aplicado antes das funções.
- Aparelho desconhecido, na primeira abertura: "Vamos conferir os botões", "1 de 2": "Aperte o botão com a letra **A**" e depois "**X**"; o resultado define as trocas. 8 s sem resposta = padrões, com o toast `Padrão mantido. Ajuste em Configurações, Controles`. Nos conhecidos não aparece.
- Os rodapés mostram o botão real do aparelho, com trocas e remapeamento.
- **L1 + R1 por 3 s restaura os padrões** em qualquer tela, com contagem visível a partir de 1 s.

### 6.3 Mapa por tela

`—` = sem ação (nenhum som ou toast). Segurando = repete.

| Tela | D-pad | A | B | X | Y | L1 / L2 | R1 / R2 | SELECT (soltar) | START |
|---|---|---|---|---|---|---|---|---|---|
| Gravações | cima/baixo item; direita Detalhes ou painel; esquerda painel anterior | Tocar e abrir Player | Limpar filtros | Filtros | Anotar | Página | Grupo anterior/seguinte (dia, ou valor da ordenação) | Sessões | Menu |
| Sessões | idem; direita Partes | Tocar sessão | Limpar filtros | Filtros | Anotar 1ª parte | Página | Grupo | Gravações | Menu |
| Partes | cima/baixo; esquerda volta | Tocar daqui | Voltar | — | Anotar | Página | — | — | Menu |
| Player | esquerda/direita busca; cima/baixo passo | Tocar/pausar | Voltar (segue tocando) | Próxima velocidade | Anotar | Gravação/parte anterior/próxima | Marcador anterior/próximo | Eventos | Menu |
| Eventos | cima/baixo | Ir para | Fechar | — | — | Página | Evento anterior/próximo e já salta | Fechar | Menu |
| Detalhes | cima/baixo rola; esquerda/direita seção | Tocar (evento/parte focado: abrir) | Voltar | — | Anotar | Gravação anterior/próxima | Seção | — | Menu |
| Anotações | cima/baixo campo; esquerda/direita avaliação | Editar | Voltar | Limpar/desfazer | Repetir última | Gravação anterior/próxima | — | — | Menu |
| Seletor | cima/baixo | Escolher/marcar | Voltar | Digitar | Favorito | Página | Letra | — | — |
| SINPO | esquerda/direita campo; cima/baixo nota | Concluir | Concluir | Limpar campo | — | — | — | — | — |
| Teclado | mover | Digitar | Cancelar | Apagar | Espaço | Cursor | Maiúsculas / página | Acento | Concluir |
| Filtros | cima/baixo; esquerda/direita valor | Abrir | Ver lista | Limpar | — | — | — | — | Fechar |
| Menu, Configurações | cima/baixo; esquerda/direita valor | Abrir | Voltar | — | — | Página | — | — | Fechar |
| Pasta | cima/baixo | Abrir pasta | Sair sem mudar | Usar esta | — | Página | — | — | — |
| Exclusão 1 | esquerda/direita | Confirmar | Cancelar | — | — | — | — | — | — |
| Exclusão 2 | — | — | Cancelar | Segurar 2 s | — | — | — | — | — |

Em Anotações e Detalhes, `L1`/`L2` seguem a ordem e o filtro atuais da lista. No Player seguem a sessão (várias partes) ou, no limite dela, a lista.

**Combinações**

| Combinação | Onde | Ação |
|---|---|---|
| SELECT + A | Todas, menos teclado e exclusão | Tocar/pausar |
| SELECT + esquerda/direita | Idem | Buscar pelo passo |
| SELECT + X | Idem | Abrir Player do que toca |
| SELECT + cima/baixo | Player | Zoom da onda (como o zoom do espectro no SDR++) |
| SELECT + START | Todas | Sair; salva tudo antes |
| L1 + R1, 3 s | Todas | Restaurar controles |

SELECT + Y fica livre de propósito: é "gravar" no SDR++. Se SELECT participou de uma combinação, soltá-lo não faz nada. L1 e R1 agem ao apertar; enquanto os dois estão pressionados, nenhum age nem repete.

**Analógicos** (zona morta 20 %, opcionais): esquerdo vertical rola listas com velocidade proporcional; esquerdo horizontal busca contínua no Player; direito horizontal busca fina (1 s); direito vertical zoom da onda. L3/R3 sem função. Volume: botões do aparelho.

**Repetição** (valores do SDR++): início em 320 ms, intervalo de 95 ms; após 1,5 s, 48 ms em listas. Repetem: direcional, L1/L2 (página), Apagar. Nunca repetem: A, B, X em outras telas, Y, START, SELECT. A repetição para no fim da lista; só um novo aperto dá a volta. Ao trocar de tela, botões pressionados ficam inertes até soltar.

### 6.4 Rodapés

Largura medida no Compact (limite 616 px; fonte 18).

| Tela | Dicas, em ordem | px |
|---|---|---|
| Gravações | A Tocar (ou Detalhes), X Filtrar, Y Anotar, direita Detalhes, START Menu | 582 |
| Sessões | A Tocar, X Filtrar, Y Anotar, direita Partes, START Menu | <= 616 |
| Player | A Pausar, esq/dir Buscar, R1 R2 Marcador (opcional), Y Anotar, SELECT Eventos, B Voltar | <= 616 |
| Eventos | A Ir para, B Fechar, R1 R2 Marcador | 378 |
| Detalhes | A Tocar, Y Anotar, R1 R2 Seção, B Voltar | 459 |
| Anotações | A Editar, X Limpar, Y Repetir última, B Voltar | 514 |
| Seletor | A Escolher, X Digitar, Y Favorito, B Voltar | 485 |
| SINPO | esq/dir Campo, cima/baixo Nota, X Limpar, A Concluir | 430 |
| Teclado | X Apagar (segure: tudo), Y Espaço, START OK, B Cancelar | <= 616 |
| Filtros | A Escolher, esq/dir Mudar, X Limpar, B Ver lista | 473 |
| Configurações | A Abrir, esq/dir Mudar, B Voltar | 303 |
| Pasta | A Abrir, X Usar esta, B Voltar | 346 |
| Exclusão 1 | esq/dir Escolher, A Confirmar, B Cancelar | 385 |
| Exclusão 2 | X Segure 2 s para excluir, B Cancelar | 370 |

Rótulos seguem o contexto: `Pausar`/`Tocar`; dica de ação indisponível some (ex.: `Tocar` em gravação ativa). Segurando SELECT por 300 ms, o rodapé mostra as combinações da tela. `Ajuda dos controles` no menu mostra a tabela completa da tela de origem.

## 7. Forma de onda e marcadores

**Onda**
- Barras verticais simétricas: 2 px + 1 px de vão (Compact e Wide), 3 + 2 (FullHD). Altura mínima 2 px. Pico (min/máx) por barra; estéreo reduzido ao maior dos canais.
- Tocado `accent`; por tocar `wave.idle`; cursor `text`, 2/2/3 px, altura total com triângulo no topo. Fundo `bg.row`, raio `md`.
- Escala linear com ganho **só visual** até o pico do arquivo, no máximo +24 dB, para gravações baixas. Sem eixo em dB: a escala não é medida.
- Geração progressiva: trecho pendente = linha central pontilhada `wave.idle`, com `Gerando onda 42 %` em `meta` no canto. Não bloqueia tocar, buscar nem marcadores. Falhou: barra de progresso simples no lugar e `Onda indisponível`.
- Gerada ao abrir o Player; suspensa se o áudio estiver em risco. Zoom 1x a 32x, dobrando, centrado no cursor; acima de 1x aparece um mini-mapa de 6 px embaixo e a janela acompanha o cursor por página.
- Geometria reconstruída só com novos dados, zoom, tamanho ou troca de item; o cursor é desenhado à parte.
- Pré-gravação: fundo `bg.raised` de 0 a `preroll_recorded_s`, linha tracejada e rótulo `REC` no instante do pedido. Só se > 0.

**Marcadores** (faixa abaixo da onda; haste de 1 px até a onda, 40 % de opacidade)

| Forma | Cor | Tipos |
|---|---|---|
| Losango | `accent` | `frequency_change`, `band_change` |
| Quadrado | `text` | `mode_change`, `bandwidth_change`, `gain_change`, `agc_change`, `squelch_change`, `stereo_change`, `bias_tee_change`, `iq_sample_rate_change`, `audio_sample_rate_change` |
| Círculo | `user` | `rds_change` |
| Triângulo para baixo | `warn` | `signal_lost`, `audio_interrupted` |
| Triângulo para cima | `good` | `signal_recovered`, `audio_resumed` |
| X | `bad` | `overload` |
| Anel | `text.muted` | Tipo desconhecido (mostra o nome bruto) |

- Tamanho 12/14/20 px. x = `position_s` / duração. Posição negativa ou além da duração: preso à borda, com o valor original na lista. Sem `position_s` válido: só na lista.
- Faixas fixas de 24/28/40 px; dois ou mais na mesma faixa viram uma pílula com a contagem (até `99+`), na cor de maior gravidade: `bad`, `warn`, `accent`, demais. R1/R2 ainda percorrem evento a evento.
- R1 volta ao evento anterior; se passaram menos de 2 s dele, ao que vem antes. Saltos caem 2 s antes do evento, nunca abaixo de 0. Ao saltar, o rótulo do evento substitui a linha de metadados por 3 s.
- Trecho entre `signal_lost` e `signal_recovered`: onda com 45 % de opacidade. Sem recuperação: até o fim.
- `events_truncated`: aviso no fim da lista, "Só os primeiros 500 eventos foram registrados".
- Lista de eventos: hora relativa, nome pt-BR e detalhe (`7.355 » 7.360 MHz`; `SNR 2,1 dB`).

## 8. Textos traduzidos

| `finalization.reason` | Texto |
|---|---|
| `user` | Encerrada pelo usuário |
| `shutdown` | SDR++ fechado |
| `format_change` | Formato alterado |
| `size_limit` | Limite de tamanho do arquivo |
| `receiver_stopped` | Receptor parado |
| `no_audio` | Sem áudio por 30 s |
| `disk_full` | Cartão cheio |
| `write_error` | Erro de gravação |
| `directory_unavailable` | Pasta indisponível |
| `encoder_error` | Erro do codificador |
| `overload` | Aparelho sobrecarregado |
| `interrupted` | Interrompida (queda ou desligamento) |
| outro / null | Valor bruto / Não informado |

| Evento | Texto | Evento | Texto |
|---|---|---|---|
| `frequency_change` | Frequência alterada | `rds_change` | RDS alterado |
| `mode_change` | Modo alterado | `signal_lost` | Sinal perdido |
| `band_change` | Banda alterada | `signal_recovered` | Sinal recuperado |
| `bandwidth_change` | Filtro alterado | `audio_interrupted` | Áudio interrompido |
| `gain_change` | Ganho alterado | `audio_resumed` | Áudio retomado |
| `agc_change` | AGC alterado | `overload` | Sobrecarga |
| `squelch_change` | Silenciador alterado | `audio_sample_rate_change` | Taxa de áudio alterada |
| `stereo_change` | Estéreo alterado | `iq_sample_rate_change` | Taxa IQ alterada |
| `bias_tee_change` | Bias-tee alterado | | |

## 9. Verificação visual

Capturar cada tela nos 3 perfis com os mesmos dados sintéticos: frequência `108.000.500 MHz`, emissora de 80 caracteres, `null` em tudo, ativa, incompleta, sem áudio, 500 eventos, 0 e 5.000 itens.

- [ ] Nenhum texto abaixo de `font.meta`; nada cortado sem reticências; nada sobreposto.
- [ ] Foco único e identificável em captura em tons de cinza.
- [ ] Rodapé confere com a ação real, com Trocar A/B ligado e no perfil Air X.
- [ ] GRAVANDO, INCOMPLETA e SEM ÁUDIO distinguíveis sem cor.
- [ ] Apertar A 20 vezes a partir de `Excluir gravação...` nunca exclui.
- [ ] Remapeamento ruim recuperável com L1 + R1 por 3 s.
- [ ] Parado, sem áudio: nenhum quadro redesenhado.
