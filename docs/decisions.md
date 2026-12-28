# Decisões

## D1. C++17 + SDL2 + Dear ImGui
Alternativas: SDL3 (soname 3 existe no aparelho, mas não se sabe em todos os ROCKNIX alvo), Qt e LVGL (peso ou visual próprio difícil), GLFW como no SDR++ (sem áudio e com leitura de controle própria), Rust (cadeia nova sem ganho aqui). A combinação escolhida já teve partes comprovadas nestes aparelhos. O ImGui fornece texto e lotes de desenho; navegação, foco e aparência são do app.

## D2. SDL2 do sistema, não empacotado
O SDL do ROCKNIX tem Wayland, PulseAudio e o mapeamento de controles do aparelho. É exceção consciente a "empacotar dependências": SDL2 e GLES já fazem parte do sistema e nada é instalado. Reabrir a decisão se algum aparelho não trouxer `libSDL2-2.0.so.0`.

## D3. dr_libs em vez de libsndfile, mpg123, libFLAC ou FFmpeg
libFLAC falta no sistema, e as outras variam. dr_libs é código único, sem dependências, com callbacks de 64 bits. Custo: menos usado que libFLAC em fluxos danificados; coberto por testes com arquivos cortados.

## D4. Sonic em vez de SoundTouch
Um arquivo C, feito para voz, licença permissiva. SoundTouch é LGPL e maior.

## D5. Anotações em JSONL próprio, não SQLite
`annotations.jsonl`: uma linha por alteração, a última vale. Anexar uma linha com fsync é a escrita mais segura contra queda de energia: no pior caso perde-se a última linha. O usuário consegue ler e copiar. Milhares de registros cabem na memória. SQLite daria consultas que não são necessárias e um arquivo binário a recuperar. Compactação: atômica, com `.bak`; linhas ilegíveis vão para `annotations.rejected.jsonl`.

## D6. O catálogo nasce dos JSON, não do JSONL
O JSONL não tem banda, motivo nem gravações ativas e pode estar atrasado. O app mantém cache próprio, fora da pasta do usuário.

## D7. Atualização de `recordings.jsonl` sem conflito com o SDR++
Como o SDR++ 0.9 se comporta (lido em `core/src/recording/metadata.cpp` e `recorder.cpp`):

- Ao terminar cada gravação, abre o arquivo em modo de anexar, grava **uma linha**, faz fsync e fecha. Não usa lock.
- Reescreve o arquivo inteiro (temporário + rename) só na partida, se recuperou gravações ou se há **menos linhas do que JSON**.
- Nunca lê o conteúdo das linhas. Linhas a mais não têm efeito.

O risco é o app trocar o arquivo enquanto o SDR++ anexa ao antigo. `removeIndexEntry` faz:

1. Gravação ativa na pasta: não mexe, devolve `Deferred`.
2. Abre o arquivo e guarda o descritor, o inode e o tamanho. Copia todas as linhas, byte a byte, menos as que têm o mesmo `recording_id` **e** `metadata_file`. Se nenhuma sai: `NothingToDo`.
3. Grava em `recordings.jsonl.radiolog.tmp` (nome diferente do `.tmp` do SDR++) com fsync. Um resto com esse nome é removido antes e o arquivo é criado com `O_EXCL | O_NOFOLLOW`: um link plantado nunca é seguido.
4. Confere inode e tamanho. Mudaram: recomeça, até 3 vezes; depois `Deferred`.
5. `rename`.
6. Pelo descritor antigo, confere se o arquivo antigo cresceu depois do passo 2; se sim, anexa os bytes novos ao arquivo atual. Repete após 500 ms.

Se ainda assim uma linha se perder, o SDR++ a refaz na próxima partida, pois faltará linha. Se sobrar, os leitores a ignoram, pois o JSON não existe.

"Reconstruir índice" (Configurações > Armazenamento) gera o mesmo texto de `recordings.py rebuild` e usa os passos 3 a 6; é recusado com gravação ativa.

Alternativas: `flock` (o SDR++ não participa); apagar a linha no lugar com espaços (sem corrida, mas `recordings.py check` acusa linha inválida); não atualizar nunca (contraria o requisito).

## D8. Exclusão em duas fases
Áudio e JSON são dois arquivos e não há remoção atômica dos dois.

Bloqueiam a exclusão (nada muda): `state` diferente de `complete` ou `incomplete` (inclusive `recording` e desconhecido); schema, versão ou `recording_id` diferentes do confirmado; áudio que não seja `.wav`, `.mp3` ou `.flac`, ou com separador de caminho; mais de um áudio com o nome do JSON; áudio ou JSON que seja link simbólico ou não seja arquivo comum; áudio usado por outro JSON, inclusive por hard link; resto `.rldel` com o mesmo nome; áudio alterado há menos de 15 s; pasta somente leitura; pendência anterior para o mesmo arquivo.

1. Relê o JSON e exige a mesma identidade da confirmação: conteúdo, tamanho e mtime do JSON; nome, tamanho e mtime do áudio (e inode do áudio, fora de FAT/exFAT/FUSE, onde ele muda sozinho).
2. Cria na pasta um marcador vazio `.radiolog-exclusao-<único>` e grava o diário (fase `prepared`, com o nome do marcador), ambos com fsync.
3. Renomeia o JSON para `<nome>.json.rldel` e depois o áudio para `<nome>.<ext>.rldel`. O JSON sai primeiro: se parar aí, o SDR++ não vê uma gravação sem áudio. Falha: desfaz.
4. Relê o JSON renomeado: se virou `recording` ou mudou, desfaz.
5. Diário para `committed`. Daqui em diante a exclusão sempre se conclui.
6. Marca a anotação (`markDeleted` + `flush`), remove os dois `.rldel`, ajusta o JSONL (D7), atualiza o diário e só então apaga o marcador. Índice adiado: o diário guarda só essa pendência.

`recover()` desfaz `prepared` e conclui `committed`, na pasta atual e em qualquer outra pasta registrada que esteja acessível (nas outras, o JSONL espera). O marcador prova que a pasta aberta é a mesma: sem ele (cartão ausente, pasta vazia, outro cartão no mesmo caminho), um arquivo que não está lá não conta como apagado, a anotação não é marcada e o diário fica, com um aviso que cita a pasta. Não apaga `.rldel` sem diário correspondente. `uninstall.sh --purge` recusa uma pendência; `--discard-pending` a esquece sem tocar nos arquivos.

Exclusão definitiva, sem lixeira: o usuário quer liberar espaço, e há duas confirmações.

`recording` antigo (sem atualização) continua bloqueado: só o SDR++ sabe se está ativo, e ele o recupera na próxima partida. O app mostra essa explicação.

A conferência de áudio compartilhado e de gravação ativa usa o que a varredura já leu e só abre os JSON cujo `stat` mudou (e os que não são gravações paradas); a primeira conferência antes da varredura terminar lê tudo, e pode ser cancelada com `B`.

## D9. Anotações de gravações excluídas
São mantidas, com data da exclusão, arquivo, horário, frequência e modo. Não aparecem na Biblioteca; Configurações > Armazenamento mostra a quantidade, e Exportar CSV > Todas as inclui no fim (`audio_present=false`, `deleted_utc` preenchida). Se o mesmo `recording_id` reaparecer (cópia de segurança restaurada), voltam a valer sozinhas. Não há limpeza automática nem lista na tela. Só se marca `deleted` o que o app excluiu: arquivo sumido pode ser cartão retirado ou outra pasta.

## D10. Gravação ativa não toca
O design-system desabilita tocar e excluir, e a mesma regra cobre a forma de onda. Evita ler um arquivo em escrita e disputar CPU com o receptor.

## D11. libstdc++ estática, sysroot Debian 10
Deixa o binário independente da versão de C++ do sistema e compatível com ROCKNIX mais antigos (glibc >= 2.28).

## D12. CSV sem BOM, vírgula e ponto decimal
Formato previsível para ferramentas (RFC 4180). O Excel em português exige importar escolhendo UTF-8 e vírgula; a documentação de uso explica. O conteúdo não é alterado para neutralizar fórmulas.

## D13. Valores fora do tipo esperado
Lista ou objeto onde se esperava um valor simples (`station.json` é editado à mão) aparece como JSON compacto, cortado em 200 bytes; só `null` ou ausente é "Não informado". `part` ausente ou inválida fica desconhecida (tela "?"): vai para o fim da sessão e não conta como lacuna nem duplicata. `audio.capture_gain_db` e o evento `capture_gain` aparecem em Detalhes, nos eventos e no CSV; níveis não são corrigidos por ele.

## D14. Colunas do CSV
Entram os campos que ajudam a comparar recepções e a preencher relatórios, inclusive a seção `manual` (como `station_file_*`, separada das anotações `user_*`). Ficam de fora os que só descrevem o aparelho ou o arquivo (kernel, sistema, commit, codificador, fabricante e USB do receptor, número de série, `frontend`, RDS estendido); eles continuam nos Detalhes. Lista em `interfaces.md`.

## D15. Chave do Player
O Player identifica cada item pelo `metadataFile`: `recording_id` falta nos ilegíveis e se repete em cópias.

# Divergências

## Schema real x requisitos

| Requisito | Schema 1.0 | Tratamento |
|---|---|---|
| `callsign`, `country`, `language`, `service`, `transmission_type` "podem ser null" | São **sempre** null, assim como `station.notes` e `rds.alternate_frequencies_hz` | Campos lidos; nada depende deles |
| Emissora | Três origens: `station.memory_name`, `station.name` (RDS) e a anotação | Anotação > memória > RDS, com a origem visível |
| | `manual.station` é a **estação do ouvinte**, não a emissora | Exibido em Detalhes; nunca usado como emissora |
| Avaliação, SINPO, etiquetas e comentários só do usuário | `manual.rating`, `sinpo`, `tags`, `comments` existem, copiados de `station.json` para toda gravação e sem tipo definido | Dado original, somente leitura, rótulo "(estação)"; não preenche anotações nem filtros |
| Banda | "NO BAND" quando fora de faixa | Tela: "Fora de faixa"; CSV: original; filtro: item próprio |
| Linha em `recordings.jsonl` por gravação | Só das terminadas | Ativas vêm do JSON |
| Seções de detalhes | Só `time`, `audio`, `events`, `finalization` e identificação são obrigatórias | Seção ausente = "Não informado" |
| Unidades | `level_unit` e `snr_unit` vêm no arquivo | Usa a do arquivo; nunca converte para dBm |
| Duração | Em gravação ativa ou interrompida, até 10 s atrasada; no FLAC interrompido não é corrigida | Player usa a do decodificador, quando existe |
| Arquivos de ~2 GB | O SDR++ divide antes de 1900 MB | Suporta mais que isso mesmo assim |
| `recording` = ativa | Também é o estado deixado por queda de energia até a próxima partida do SDR++ | D8 |
| Partes de sessão | Não há total de partes | Só lacunas internas são detectáveis |
| Movimentação do arquivo | `audio_file` e `metadata_file` guardam o nome original | Se `audio_file` não existe, tenta o nome do JSON com `.wav`, `.mp3`, `.flac` e marca `WarnAudioNameGuessed` |

## Contratos x design-system

- **"Exclusão pendente"** (5.8): com D8 não sobra item pela metade; o resultado é "excluída", "nada mudou" ou "será concluída na próxima abertura". O chip não é necessário; a mensagem usa `DeleteResult::message`.
- **Repetição:** o design-system (320/95/48 ms) prevalece sobre valores anteriores.
- **Fontes:** o ImGui 1.92 rasteriza os glifos sob demanda; não é preciso listar faixas, só limitar os tamanhos aos 5 do perfil.
- **Perfil manual:** se não cabe na largura, volta ao automático.
- **L1 + R1** (restaurar): botões físicos, antes de trocas e remapeamento, como no SDR++.

## Saída de áudio fechada quando parada
Pausado ou no fim, o `Player` fecha o dispositivo após 2 s e reabre ao tocar. Aberto e em pausa, o SDL seguia puxando silêncio (4,8 % de um núcleo no RG35XX H; 0,1 % depois).

## Pasta automática (0.1.1)
Na partida, `core/sdrpp_folder` lê `handheldRecording.directory` de `ports/sdrpp*/conf/config.json`, sem escrever. Com várias instalações vale o `config.json` mais recente; sem a chave, o padrão do SDR++. A escolha à mão (`folder_auto: false`) desliga a detecção. Ajustes da 0.1.0 com pasta diferente do padrão contam como escolha à mão. Uma pasta por vez.

## Botões do X55 (0.1.2)
O InputPlumber expõe os botões do X55 como DualSense (vendor 054c), que o SDL informa por posição; as letras impressas são as da Nintendo. Com o perfil detectado "x55" e controle Sony, a plataforma troca A/B e X/Y na leitura; os ajustes "Trocar A e B" e "Trocar X e Y" continuam em "Não". Efeito colateral: um DualSense externo ligado ao X55 também é lido trocado.
