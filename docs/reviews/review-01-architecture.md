# Revisão 01: arquitetura, funcionalidade e integridade

Revisor 1 (independente). Data: 2026-12-26. Base: commit `7c8f094`. Nenhum código foi alterado.

## Resultado

| Gravidade | Quantidade |
|---|---|
| Crítico | 0 |
| Alto | 1 |
| Médio | 9 |
| Baixo | 9 |

Não encontrei caminho que apague uma gravação ativa, um arquivo fora da pasta ou uma gravação sem as duas confirmações. A exclusão resistiu a quedas em cada passo, nomes com caminho, links nos arquivos da gravação e escrita simultânea no índice. Os defeitos estão nas bordas: cartão trocado, FAT, pasta trocada, link no temporário do índice.

## Método e limites

- Lidos por inteiro: `src/core` (menos `format.cpp` e `iso_names.cpp`, só em parte), `src/audio`, `src/main.cpp`, `src/ui/app.cpp`, `src/ui/delete_dialog.cpp`, `src/ui/menu.cpp`, `package/`, scripts de build, pacote, deploy e coleta. Lidos em parte: telas, `sdl_platform.cpp`, testes. Não lidos: `widgets.cpp`, `keyboard.cpp`, `filters.cpp`, `sessions.cpp`, `input.cpp`.
- Cópia de `HEAD` compilada em pasta temporária no WSL: host 18/18, ASan+UBSan 18/18, build aarch64 aprovado por `check-binary.sh` (GLIBC_2.27), e 10 executáveis de teste sob `qemu-aarch64 -cpu cortex-a35`, todos aprovados (annotations, catalog, csv_export, decoder, deletion, library_index, metadata, session, settings, waveform).
- Aparelho: só leitura (montagens, listagem da pasta Ports, lista de jogos do EmulationStation). As gravações não foram abertas.
- **Provado** = reproduzido em execução. **Inspeção** = deduzido da leitura, não executado.
- Não verificado por mim: áudio audível, UI em execução, suspensão, R36S, X55, Air X, FAT real em aparelho (usei FAT16 em loop no WSL; exFAT não testado).

## Problemas

### Alto

#### R1-01. Diário de exclusão confirmada é apagado quando a pasta está vazia ou é outro cartão
- **Onde:** `src/core/deletion.cpp:404-409` (`removeTrash` trata `.rldel` ausente como removido), `:414-448` (`finish`), `:590-594` (`recover`).
- **Cenário (provado):** queda logo depois de a exclusão virar `committed`; na abertura seguinte o cartão não está montado e a pasta existe vazia, ou há outro cartão no mesmo caminho. `recover` devolve sucesso e apaga o diário. Quando o cartão certo volta, `um.json.rldel` e `um.wav.rldel` ficam para sempre: não aparecem no app, ocupam até ~2 GB e nada mais os remove. A fase `prepared` trata esse caso (`:384`); a `committed` não. Viola D8 ("daqui em diante a exclusão sempre se conclui").
- **Gravidade:** pouco provável (queda + cartão ausente), mas o único registro da pendência é perdido sem aviso.
- **Recomendação:** guardar no diário a identidade da pasta (por exemplo `st_dev` mais UUID do volume, ou um marcador) ou o progresso de cada remoção. Sem `.rldel`, sem original e sem prova de que a remoção ocorreu ali, manter a entrada.
- **Critério:** teste com `setFailurePoint(6)`, pasta trocada por outra vazia, `recover` (diário permanece), pasta de volta, `recover`: os dois `.rldel` somem e o diário é limpo.

### Médio

#### R1-02. Mudar de pasta esconde uma exclusão interrompida, sem aviso
- **Onde:** `src/core/deletion.cpp:572-574`; `src/core/catalog.cpp:388-398` (ignora `.rldel`); `src/ui/app.cpp:263`.
- **Cenário (provado no núcleo):** queda na fase `prepared` (a gravação deveria voltar) e o usuário passa a usar outra pasta. `recover` pula a entrada e devolve sucesso. A gravação segue renomeada para `.rldel` e invisível também para o SDR++ até a pasta antiga ser reaberta no app. Além disso, `uninstall.sh --purge` fica recusado ("abra o RadioLog uma vez"), e abrir não resolve; se a pasta antiga deixou de existir, a recusa é permanente.
- **Recomendação:** `recover` também para entradas de outras pastas acessíveis; informar as que restarem. No `--purge`, dizer qual pasta falta e oferecer uma opção explícita.
- **Critério:** teste com entrada `prepared` de A e `recover` chamado com B: A é restaurada, ou a UI recebe uma pendência com o caminho de A.

#### R1-03. Em FAT, a troca de inode bloqueia exclusão válida e anula o cache
- **Onde:** `src/core/deletion.cpp:470` (exige o mesmo inode) e `src/core/catalog.cpp:50` (`sameStat`). O próprio código reconhece que o inode muda em FAT/exFAT (`deletion.cpp:371`).
- **Cenário (provado em FAT16, WSL):** (a) nada mudou no disco, o kernel descartou inodes entre a confirmação e a execução, e a exclusão foi recusada com "A gravação mudou e não foi excluída". Falha para o lado seguro, mas é falsa. (b) após remontar, o JSON inalterado foi relido (1 relido, 0 reaproveitado). Num cartão FAT, toda partida reindexa tudo, contra o requisito de atualização incremental. O RG35XX H de teste usa ext4 e não mostra o problema.
- **Recomendação:** na exclusão, comparar o conteúdo do JSON (os bytes já são lidos) com tamanho e mtime, sem inode. No catálogo, ignorar o inode quando `fstatfs` indicar vfat/exfat.
- **Critério:** teste em FAT montado em loop: plano, `drop_caches=3`, execução com sucesso; e segunda varredura após remontar com `parsed == 0`.

#### R1-04. Temporário do índice segue link simbólico e trunca o alvo
- **Onde:** `src/core/library_index.cpp:147` (`O_CREAT | O_TRUNC` sem `O_NOFOLLOW`/`O_EXCL`).
- **Cenário (provado):** `recordings.jsonl.radiolog.tmp` é um link para um arquivo fora da pasta. Ao excluir uma gravação, o arquivo alvo é truncado e recebe o conteúdo do índice; depois `recordings.jsonl` vira o link. O app roda como root. Contraria a garantia do cabeçalho de `deletion.cpp:21-23`. Exige um link plantado ou copiado para a pasta.
- **Recomendação:** `mkstemp`, como `writeFileAtomic`, ou `unlink` seguido de `O_EXCL | O_NOFOLLOW`.
- **Critério:** com o link plantado, o alvo fica byte a byte igual e `recordings.jsonl` continua arquivo regular.

#### R1-05. Cada exclusão relê todos os JSON da pasta duas vezes, na fila que salva anotações
- **Onde:** `src/core/deletion.cpp:137-165` (`inspectOthers`), chamado em `plan` e em `execute`; `src/ui/delete_dialog.cpp:245`.
- **Cenário (provado no PC, 5000 itens, cache quente):** `plan` 0,11 s e `execute` 0,11 s, contra 0,14 s da primeira varredura completa. No aparelho não foi medido; como referência, a varredura completa de 5000 itens a frio leva ~8 s (`docs/benchmarks.md`). Nenhum dos dois passos aceita cancelamento, e uma anotação editada nesse período espera na mesma fila.
- **Recomendação:** no `plan`, usar o catálogo em memória e só abrir os JSON que mudaram; no `execute`, repetir a leitura completa só se a pasta mudou. Fazer `plan` respeitar `cancel`.
- **Critério:** com 5000 itens, contar JSON abertos por exclusão (meta: O(mudados)) e medir no aparelho o tempo de "Conferindo a gravação…" com cache frio.

#### R1-06. Pasta que não existe na partida nunca passa a ser observada
- **Onde:** `src/core/folder_watch.cpp:283-296`; `src/ui/app.cpp:232` e `:767` (únicas chamadas a `watch`, retorno ignorado).
- **Cenário:** app aberto antes da primeira gravação, ou com o cartão fora. `watch` falha e não é refeito; a pasta é criada, o JSON chega e `changed()` segue falso (**provado**). O mesmo vale após `IN_DELETE_SELF` ou desmontagem (**inspeção**). Também só `.json` conta: se o áudio copiado termina depois do JSON, nada avisa e o item fica "SEM ÁUDIO" (**provado** no `FolderWatch`). Atualiza só ao voltar à Biblioteca, retomar ou pedir pelo menu.
- **Recomendação:** refazer `watch` a cada varredura quando estiver inativo ou a pasta tiver sido removida; considerar `.wav`, `.mp3` e `.flac` em `IN_CLOSE_WRITE`/`IN_MOVED_TO`.
- **Critério:** testes: pasta criada depois de `watch` e áudio chegando por último resultam em `changed() == true` sem ação do usuário.

#### R1-07. `capture_gain` do schema atual não é tratado
- **Onde:** `src/core/metadata.cpp:101-234`, `src/core/csv_export.cpp:34-45`, `src/core/format.cpp:260-284`, `src/ui/wave_view.cpp:29-41`.
- **Cenário (provado):** o recorder grava `audio.capture_gain_db` (-12 em AM, SSB e CW) e o evento `capture_gain` (`recorder.cpp:78` e `:307` do SDR++). O campo não aparece em Detalhes nem no CSV, e o evento aparece cru: "capture_gain", "gain_db -12". Sem ele, pico e RMS em dBFS de AM/SSB são lidos 12 dB abaixo sem explicação. Na comparação dos campos folha do schema com `metadata.cpp`, os outros ausentes são `audio.duration_s` (redundante) e nenhum mais.
- **Recomendação:** incluir o campo em Detalhes e no CSV, rótulo e descrição do evento em português; registrar em `decisions.md`.
- **Critério:** teste com o campo e o evento; e um teste que compare as folhas do schema com `FIELDS`, com lista explícita de exceções.

#### R1-08. Dado presente em lista ou objeto aparece como "Não informado"
- **Onde:** `src/core/metadata.cpp:237-245` (`scalar`) e `:354-355`.
- **Cenário (provado):** `manual.sinpo: [4,3,4,4,3]` e `frontend.filters: [{"name":"BPF"}]` resultam em valor indisponível. `station.json` é editado à mão e `decisions.md` admite que esses campos não têm tipo definido. O app afirma que o dado não existe, contra "`null` = indisponível; nunca inventar valor".
- **Recomendação:** quando o valor existe e não é escalar, mostrar o JSON compacto (com limite de tamanho).
- **Critério:** teste: os dois exemplos têm `value` e `raw` não vazios; só `null` ou ausente dá "Não informado".

#### R1-09. Anotações de gravações excluídas ficam inacessíveis
- **Onde:** `src/ui/screens/settings.cpp:137-147`; `AnnotationStore::deletedOnes()` não é chamado por `src/ui`.
- **Cenário:** D9 promete a quantidade em Configurações > Armazenamento, e ela não existe. O diálogo diz "Suas anotações serão mantidas", mas o usuário não tem como ver, contar ou exportar essas anotações pelo app.
- **Recomendação:** mostrar a contagem; de preferência, lista somente leitura e opção de incluí-las no CSV.
- **Critério:** após excluir uma gravação anotada, a tela Armazenamento mostra "1" (captura por `RADIOLOG_SCRIPT`).

#### R1-10. Cobertura: requisitos de teste sem prova
- **Onde:** `tests/`, `docs/device-testing.md`, `docs/project-status.md`.
- **Lacunas:** (a) suspender e retomar no aparelho, exigido, não testado; (b) R36S, que é a referência mínima, X55 e Air X sem teste; (c) "pasta ausente ou trocada: a recuperação espera" (`tests/test_deletion.cpp:320`) só cobre `prepared`, por isso não viu R1-01; (d) nenhum teste em FAT; (e) `src/ui` só tem roteiro de capturas, sem verificação automática: a retenção de 2 s, a fila de trabalhos e a troca de pasta dependem de olhar imagens.
- **Recomendação:** testar suspensão no RG35XX H com áudio tocando e pausado; extrair o estado do diálogo de exclusão para lógica sem ImGui e testá-lo; manter os aparelhos não testados declarados como "previstos".
- **Critério:** registro datado da suspensão em `device-testing.md`; testes novos para (c), (d) e para o diálogo.

### Baixo

#### R1-11. Áudio trocado por outro de mesmo tamanho é excluído sem nova confirmação
- **Onde:** `src/core/deletion.cpp:470-472`; `DeletePlan` não guarda mtime nem inode do áudio.
- **Cenário (provado):** entre confirmar e executar, o WAV é substituído por outro de mesmo tamanho e mtime com mais de 15 s; `execute` exclui o novo. Janela de segundos e caso raro.
- **Recomendação e critério:** incluir o mtime do áudio no plano; o teste descrito deve dar `Blocked`.

#### R1-12. JSON com byte inválido entra no catálogo, mas sai do CSV e não pode ser excluído
- **Onde:** `src/core/csv_export.cpp:227`, `src/core/deletion.cpp:202`; o catálogo usa `parseDocument`, que saneia (`metadata.cpp:22-29`).
- **Cenário (provado):** item normal na lista, sem aviso; o CSV exporta 1 de 2 ("1 de fora"), e a exclusão responde "Metadados inválidos". O SDR++ 0.9 já troca bytes inválidos ao gravar, então só afeta arquivos alterados por fora.
- **Recomendação e critério:** um só leitor tolerante em `metadata.h` para os três; teste com as duas linhas no CSV e exclusão permitida.

#### R1-13. Atualização interrompida pode deixar o aparelho sem o programa
- **Onde:** `package/install.sh:37-48`.
- **Cenário (provado):** a queda entre os dois `mv` deixa só `radiolog.old`. Ao rodar de novo, a linha 37 apaga essa única cópia antes de copiar a nova; se a cópia falhar (cartão cheio), não sobra versão. Também não há `sync` antes da troca (**inspeção**): queda de energia pode deixar o binário novo truncado. Dados do usuário não são afetados.
- **Recomendação e critério:** se `dest` não existe e `dest.old` existe, restaurar primeiro; `sync` antes do `mv`; apagar `.new` em falha. Teste: com só `radiolog.old` e cópia falhando, a versão antiga volta a `radiolog/`.

#### R1-14. Mensagem de exclusão bloqueada engana ou se repete
- **Onde:** `src/ui/delete_dialog.cpp:305-307`.
- **Cenário (inspeção):** todo `Blocked` recebe o prefixo "A gravação mudou e não foi excluída.", mesmo quando a causa é diário ilegível, pasta somente leitura ou índice; e a frase sai duplicada quando a mensagem já é essa.
- **Recomendação e critério:** usar só `result->message`; captura de cada bloqueio com uma causa.

#### R1-15. Reconstrução do índice existe no núcleo e não na UI
- **Onde:** `src/core/library_index.cpp:104` e `:183`; nenhum chamador em `src/ui`. O design-system 5.7 prevê "reconstruir índice".
- **Efeito:** código testado e inalcançável; o usuário depende do SDR++ ou do Python. Além disso, `rebuildIndex` grava sem conferir se o arquivo mudou durante a leitura (`:230-232`), ao contrário de `removeIndexEntry`; importa se for ligado à UI.
- **Recomendação e critério:** oferecer a ação com a mesma conferência de D7, ou remover o código e corrigir o design-system.

#### R1-16. `recording_id` repetido confunde o Player
- **Onde:** `src/ui/screens/player.cpp:295-311` e `:329-335`; `src/ui/app.cpp:329-336`.
- **Cenário (inspeção):** duas cópias da mesma gravação na pasta têm o mesmo id e a mesma sessão. As duas entram na fila (toca duas vezes) e a tela sempre associa o id à última, mostrando arquivo e eventos do outro item.
- **Recomendação e critério:** usar `metadataFile` como chave do `PlayItem`; teste de fila com id repetido.

#### R1-17. `part` ausente ou inválida vira 1
- **Onde:** `src/core/metadata.cpp:458`.
- **Cenário (inspeção):** o item recebe "campos ausentes", mas entra na sessão como parte 1 e pode acusar parte duplicada. É um valor inventado, ainda que sinalizado.
- **Recomendação e critério:** tornar `part` opcional, ou deixá-la fora da ordenação e das lacunas; teste com `part` nula.

#### R1-18. CSV cobre só parte dos metadados
- **Onde:** `src/core/csv_export.cpp:34-45`.
- **Efeito:** faltam, entre outros, seção `manual`, `software`, silenciador, AGC, bias-tee, `iq_sample_rate_hz`, `clipped_samples`, `audio_interruptions`, `snr_unit` e unidade de ruído. As colunas `snr_*_db` fixam a unidade no nome, embora o arquivo traga `snr_unit`.
- **Recomendação e critério:** ampliar, ou registrar em `decisions.md` a lista escolhida e o motivo; incluir `snr_unit`.

#### R1-19. Documentação divergente do código
- **Onde:** `docs/architecture.md` §4 (varredura VBR em segundo plano; é síncrona em `decoder.cpp:207` e nos saltos), §9 (nome do launcher), `docs/decisions.md` D8 (faltam os bloqueios mais restritos) e D9 (contagem inexistente), `docs/design-system.md` 5.7 (reconstruir índice). Parte já está em `project-status.md`.
- **Efeito:** MP3 sem Info e sem taxa constante é varrido inteiro na abertura, na thread de decodificação; o tempo num arquivo grande não foi medido.
- **Critério:** textos corrigidos e uma medição do caso VBR.

## Hipóteses testadas que não se confirmaram

- `uninstall.sh` no menu Ports: a pasta tem scripts `.sh`, mas a API do EmulationStation do RG35XX H lista só `RadioLog.sh` e o SDR++. Outras versões do ROCKNIX não foram conferidas.
- Perda de anotação com duas instâncias durante a compactação: 0 em 300 rodadas. A janela existe no código, mas o launcher impede a segunda instância.
- `uninstall.sh` sem `--purge`: removeu só o programa e o launcher. Com `--purge`, os padrões se limitam a nomes do app (inspeção).

## Avaliação por área

| Área | Avaliação |
|---|---|
| Modularidade | Boa: núcleo sem SDL/ImGui, contratos pequenos, testável no PC. `App` (`app.cpp`, 957 linhas) concentra navegação, trabalhos e desenho. `writeAll` está repetida em quatro arquivos |
| ARMv8-A / A35 | Correto: `-march=armv8-a`, sem outline atomics, verificação de ISA e dependências; testes do núcleo passam em `qemu -cpu cortex-a35`. Falta hardware A35 |
| Schema | Leitura fiel e tolerante; falhas em R1-07, R1-08 e R1-17 |
| Áudio | Streaming, callback sem lock, emenda de partes, WAV/MP3 acima de 2 GB testados com arquivo esparso. Sem defeito provado. Nenhuma audição nesta revisão |
| Concorrência com o SDR++ | Protocolo D7 coerente com `appendIndex`/`rebuildIndex` do SDR++; teste concorrente passa. Resta R1-04 |
| Exclusão | Sólida em ext4; R1-01 a R1-05 e R1-11 |
| Anotações | Anexo com fsync, `.bak`, linhas ruins preservadas, versão futura preservada. Sem defeito provado; resta R1-09 |
| Sessões | Ordem, lacunas internas, duplicadas e parciais corretas; R1-16 e R1-17 |
| Privacidade | Sem código de rede; número de série fora do CSV; aviso de coordenadas; nenhum IP versionado encontrado por `git grep` |
| Pacote | Soma conferida, recusa com app aberto, dados separados; R1-13 e a recusa de `--purge` em R1-02 |

## Requisito por requisito

| Requisito | Situação | Observação |
|---|---|---|
| Independente, offline, pt-BR, só botões | Atendido | |
| Pasta padrão e seleção na UI | Atendido | R1-06 se ela ainda não existe |
| JSON como fonte, desconhecidos ignorados, `null` | Parcial | R1-07, R1-08, R1-17 |
| JSONL reconstruível | Parcial | Sem ação na UI (R1-15) |
| Ativa protegida, incompleta sinalizada | Atendido | |
| Áudio ausente, JSON e linhas ruins | Atendido | |
| Binário universal ARMv8-A | Atendido no build | R36S, X55 e Air X não testados |
| Perfis Compact, Wide e Full HD | Parcial | Wide e Full HD só em captura no PC |
| Controles, repetição, remapeamento, perfis | Atendido segundo testes e docs | Não executado por mim |
| Biblioteca: ordenar, pesquisar, filtrar, sessões, milhares de itens | Atendido | Medido até 5000 |
| Atualização incremental | Parcial | R1-03 (FAT), R1-06 |
| Player: 3 formatos, busca, velocidade, onda, marcadores, sequência | Atendido | R1-16; varredura VBR síncrona (R1-19) |
| Detalhes em seções, original x usuário x indisponível | Parcial | R1-07, R1-08 |
| Anotações completas e persistentes | Atendido | Acesso às de excluídas: R1-09 |
| CSV | Parcial | R1-12, R1-18 |
| Exclusão segura | Parcial | R1-01 a R1-04, R1-11 |
| Desempenho medido | Parcial | Sem R36S. No RG35XX H a abertura fria (3,4 s pelo menu; 1,9 s só o app) passa da meta de 1,5 s, definida para o R36S com cache |
| Privacidade | Atendido | |
| Instalar, atualizar, desinstalar | Parcial | R1-13; `--purge` em R1-02 |
| Pontos de extensão (EiBi, QSL...) | Não documentado | Campos reservados são lidos; não achei ponto de extensão descrito |
| Testes no PC | Quase completo | R1-10 (c), (d) e (e) |
| Testes no aparelho | Parcial | Falta suspender/retomar (R1-10) |
| Chip "exclusão pendente" | Não implementado | Já declarado em `project-status.md`; D8 o dispensa, mas R1-01 e R1-02 mostram pendências que o usuário não vê |

## Correção

Feita em 2026-12-26, no branch `fix/revisao-01`. Commits: `89bcd5d` (núcleo), `b006ff9` (UI), `8c13bf7` (pacote), `f18bfd9` (ajustes achados no aparelho). Os testes de integridade (R1-01, 02, 03, 04, 06, 07, 08, 11, 13, 17) foram rodados antes da correção e falharam.

| Item | Gravidade | Correção | Commit | Verificação |
|---|---|---|---|---|
| R1-01 | Alto | Marcador único por exclusão na pasta; sem ele, arquivo ausente não conta como apagado, a anotação não é marcada e o diário fica | `89bcd5d` | `test_deletion` "R1-01" (pasta vazia e outro cartão); aparelho |
| R1-02 | Médio | `recover` atende qualquer pasta acessível e avisa o caminho das demais; `uninstall.sh --purge` mostra a pasta e aceita `--discard-pending` (não apaga `.rldel`) | `89bcd5d`, `8c13bf7`, `f18bfd9` | `test_deletion` "R1-02" (2), `package_scripts.sh`; aparelho |
| R1-03 | Médio | Exclusão compara o conteúdo do JSON; catálogo ignora inode em vfat/exfat/FUSE e relê a ativa | `89bcd5d` | `test_deletion` "R1-03", `test_catalog` "R1-03"; `fat_check.sh` em FAT16 real (`drop_caches` e remontagem) |
| R1-04 | Médio | Temporário removido e criado com `O_EXCL\|O_NOFOLLOW`; anexo sem seguir link | `89bcd5d` | `test_deletion` "R1-04" |
| R1-05 | Médio | Conferência usa o que a varredura leu (só abre os mudados) e pode ser cancelada | `89bcd5d`, `b006ff9` | `test_deletion` "R1-05"; aparelho, 5000 itens: 4999 JSON / 0,54 s para 0 JSON / 0,08 s (cache quente; a frio não medido) |
| R1-06 | Médio | Observador refeito quando a pasta aparece ou é trocada; áudio também conta | `89bcd5d` | `test_library_index` "R1-06" (3); aparelho |
| R1-07 | Médio | `capture_gain_db` em Detalhes e CSV; evento com título, descrição e marcador; D13 | `89bcd5d` | `test_metadata` "R1-07" (campo e lista de folhas do schema, copiada no teste); aparelho |
| R1-08 | Médio | Lista/objeto aparece como JSON compacto (200 bytes) | `89bcd5d` | `test_metadata` "R1-08"; aparelho |
| R1-09 | Médio | Contagem em Armazenamento; CSV "Todas" inclui as excluídas. Sem lista na tela | `89bcd5d`, `b006ff9` | `test_csv_export` "R1-18 e R1-09"; aparelho (mostra "1") |
| R1-10 | Médio | (c) coberto; (d) teste em FAT; (e) passos do diálogo extraídos para `platform/input_delete_flow`. **Ficam:** (a) suspensão e (b) R36S/X55/Air X, sem hardware ou retomada garantida (documentado); teste da fila e da troca de pasta na UI, que exigiria separar o `App` | `b006ff9` | `test_delete_flow`, `fat_check.sh`, `device-testing.md` |
| R1-11 | Baixo | Plano guarda tamanho, mtime e inode (fora de FAT) do áudio | `89bcd5d` | `test_deletion` "R1-11" |
| R1-12 | Baixo | Um só leitor tolerante (`core/json_read.h`) para catálogo, CSV e exclusão | `89bcd5d` | `test_deletion` e `test_csv_export` "R1-12" |
| R1-13 | Baixo | Restaura `radiolog.old` antes de tudo, `sync` antes da troca, apaga `.new` em falha | `8c13bf7` | `package_scripts.sh` (PC e aparelho) |
| R1-14 | Baixo | Só a mensagem do núcleo | `b006ff9` | Inspeção |
| R1-15 | Baixo | "Reconstruir índice" em Armazenamento, com a conferência do D7 | `89bcd5d`, `b006ff9` | `test_library_index` (reconstrução e comparação com `recordings.py`); aparelho |
| R1-16 | Baixo | Chave do Player é o `metadataFile` | `b006ff9` | `test_player` "R1-16" (chaves distintas); a fila em si não tem teste |
| R1-17 | Baixo | `part` desconhecida (0, tela "?"), fora de lacunas e duplicatas | `89bcd5d`, `b006ff9` | `test_metadata` e `test_session` "R1-17" |
| R1-18 | Baixo | CSV ampliado; `snr_*_db` virou `snr_*` + `snr_unit`; escolha em D14 | `89bcd5d` | `test_csv_export` |
| R1-19 | Baixo | `architecture.md`, `decisions.md`, `interfaces.md`, `usage.md`, `install.md` atualizados (o design-system 5.7 passou a valer com R1-15) | commit de documentação | VBR de 100 MiB no aparelho: 0,18 s (`benchmarks.md`) |

Também: pontos de extensão descritos em `architecture.md`, seção 13. Depois das correções: host 20/20, ASan+UBSan 20/20, cross aarch64 aprovado por `check-binary.sh` (GLIBC_2.27).

Mudanças de comportamento a conhecer: a pasta das gravações recebe um `.radiolog-exclusao-*` enquanto uma exclusão não termina; diários antigos, sem marcador, só concluem se os `.rldel` ainda existirem; o cache do catálogo muda de versão (uma releitura completa na primeira abertura).
