# Revisão 03: desempenho, estabilidade e entrega

Revisor 3 (independente). Data: 2026-12-26. Base: commit `d1fab9c`. Nenhum código foi alterado.

## Parecer

**Não bloqueia a entrega para uso no RG35XX H.** Nenhuma falha, perda de dados ou alteração das gravações reais foi encontrada.

- Antes de fechar a versão: R3-01 (correção pequena).
- Antes de publicar o repositório ou o pacote: R3-02 e R3-03.
- R36S, X55, Air X e suspensão continuam sem teste. Devem ser anunciados só como "previstos".

| Gravidade | Quantidade |
|---|---|
| Crítico | 0 |
| Alto | 0 |
| Médio | 2 |
| Baixo | 7 |

## Problemas

### Médio

#### R3-01. Exportar CSV grava coordenadas sem o aviso prometido (regressão de R2-10)
- **Onde:** `src/ui/menu.cpp`, `run()`, caso `Command::Export`; o único aviso está em `draw()`, no modo `Export` (linha 178).
- **Evidência (executado):** sem filtro ativo, `START`, `Exportar CSV`, `A` gravou o arquivo direto. As linhas saíram com `Local sintetico,0.0,0.0`, e a tela só mostrou "Exportadas 11 · radiolog_export_….csv". Com filtro ativo o texto sobre coordenadas ainda aparece. `docs/usage.md` diz: "Se as gravações tiverem coordenadas, o app avisa antes de exportar".
- **Efeito:** o usuário pode compartilhar o CSV sem saber que ele contém o local de recepção.
- **Recomendação:** manter a exportação direta quando nenhum item tem localização. Se algum tiver, pedir confirmação com "Exportar sem coordenadas" e "Exportar com coordenadas".
- **Critério:** com a fixture que tem `location`, a exportação sem filtro mostra o aviso antes de criar o arquivo; sem localização, segue direta.

#### R3-02. O sysroot do build depende de um script que não está no repositório
- **Onde:** `docs/device-testing.md:123` manda usar `tools/cross-build/fixlinks.py` "do repo de referência"; `docs/build.md` aponta para essa receita.
- **Evidência:** `git ls-files` não tem o script. O clone limpo só gerou o pacote porque `/opt/radiolog/sysroot-buster` já existia neste PC. A receita do sysroot não foi refeita por mim.
- **Recomendação:** versionar `tools/make-sysroot.sh` com o `mmdebstrap` e a correção de links, e citá-lo em `build.md`.
- **Critério:** com `RADIOLOG_SYSROOT` apontando para uma pasta vazia, o script mais `tools/package.sh` geram um binário aprovado por `check-binary.sh`, usando só arquivos do clone.

### Baixo

#### R3-03. O pacote não diz onde obter o código-fonte
- **Onde:** `NOTICE.txt` (gerado em `tools/package.sh`), `README.md`, tela Sobre (`src/ui/screens/settings.cpp`, `AboutSheet`).
- **Evidência:** nenhum dos três traz endereço ou oferta do código. A tela Sobre lista as licenças dos componentes, mas não a do próprio app (GPL-3.0). A GPL-3.0, seção 6, exige o acesso ao fonte quando o binário é distribuído. Não afeta o uso próprio.
- **Recomendação e critério:** incluir endereço e commit no `NOTICE.txt`, e a linha "RadioLog Handheld: GPL-3.0" em Sobre.

#### R3-04. Leitura e escrita sem trava no diálogo de exclusão
- **Onde:** `src/ui/delete_dialog.cpp`: `plan()` faz `shared->plan = plan` na thread de trabalho, e `describe()`, chamado por `draw()` em "Conferindo a gravação…", lê `state->plan.item`.
- **Evidência (inspeção):** o comentário diz que a tela só lê depois do `done`, mas `draw()` lê antes. A janela é muito curta. ThreadSanitizer não acusou, nem com 5000 JSON alterados e a tela redesenhando.
- **Recomendação e critério:** guardar o plano em um objeto do trabalho e copiá-lo no `done`, como fazem Player e Anotações; nenhum acesso a `State` fora da thread principal.

#### R3-05. Campos do usuário ainda aparecem como "Não informado" no Resumo
- **Onde:** seção Resumo de Detalhes, nas três resoluções.
- **Evidência (executado):** gravação sem anotações mostra "Avaliação: Não informado" e "SINPO: Não informado". O critério de R2-12 reserva esse texto a dados ausentes do SDR++.
- **Recomendação e critério:** ocultar as duas linhas ou usar "Sem avaliação"; nenhum campo do usuário com "Não informado".

#### R3-06. Painel Anotações vazio no Player em 1920x1080
- **Onde:** `src/ui/screens/player.cpp`, `drawNotes()`.
- **Evidência (executado):** com só a avaliação preenchida, o painel mostra apenas o título; a avaliação não é uma das linhas. "Sem anotações" também não aparece, porque existe uma.
- **Recomendação e critério:** incluir a avaliação no painel; ele nunca fica sem conteúdo.

#### R3-07. Capturas `device-*.png` mostram a interface antiga
- **Evidência:** as 25 capturas de `docs/screenshots/device-*.png` são anteriores à revisão 02: menu com "Filtros e ordenação", título "Tocando", avaliação na quinta linha.
- **Recomendação e critério:** refazer com o binário atual, ou mover para uma pasta de histórico.

#### R3-08. Documentos de estado desatualizados
- **Evidência:** `project-status.md` diz "Host 20/20" (são 21) e não cita a revisão 02. `AGENTS.md`, regra 1, aponta para a seção 13 de `architecture.md` como lista de pacotes de trabalho; hoje ela trata de pontos de extensão. `benchmarks.md` informa pico de 53 MB com 5001 itens; com 5026 itens, onda e lista rolando, medi 74,3 MB.
- **Recomendação e critério:** atualizar os três.

#### R3-09. O pacote em `dist/` não é o do commit final
- **Evidência:** o binário é idêntico ao do clone limpo, e os arquivos do pacote também. O `.tar.gz` difere porque as datas vêm do commit, e o de `dist/` foi feito antes do último commit (só documentação).
- **Recomendação e critério:** gerar o pacote a partir do commit marcado; o sha256 publicado deve ser igual ao de um clone limpo dessa marca.

## O que foi verificado

### Build e pacote
- Clone limpo no WSL: host 21/21, ASan+UBSan 21/21, cross aprovado (GLIBC_2.27), nenhum aviso do compilador.
- O binário do clone, o de `dist/` e o instalado no aparelho têm o mesmo sha256. Dois builds seguidos do clone geram o mesmo `.tar.gz`.
- Licenças de todos os componentes ligados estão no pacote. O binário não contém caminhos locais nem nomes.

### Estabilidade no PC (app completo, interface incluída)

| Teste | Resultado |
|---|---|
| Apertos aleatórios, 12 sementes de até 120 s, 3 resoluções, ASan+UBSan | nenhum erro de memória do app (112 bytes vazados em módulo já descarregado, atribuídos ao driver GL do PC; códigos de saída não registrados) |
| O mesmo, com arquivos apagados, truncados, renomeados, trocados por lixo e pasta sumindo: 24 sementes, 29 min somados | 0 erros, todas saíram com código 0 |
| ThreadSanitizer: 3 sementes de 90 s, exclusões, 5 testes de núcleo e áudio | 0 corridas acusadas (veja R3-04) |

### RG35XX H (dados sintéticos, som mudo)

| Medida | Resultado | `benchmarks.md` |
|---|---|---|
| Parado, 65 e 5025 itens | 0,1 %, 0 quadros/s, 40,6 e 53,6 MB | 0,1 % |
| Tocando WAV de 2 GB | 6,1 a 6,2 %, 45 MB | 6,1 a 6,2 % |
| Tocando 5026 itens, rolando a lista, 3 reindexações | 7,6 % em 230 s, 67,9 MB | não havia |
| Voltas lentas da thread principal nesse teste | até 91 ms; 187 ms em outra rodada | até 125 ms |
| 11 reindexações seguidas de 5026 itens | 58,0 a 59,6 MB, sem crescimento contínuo | não havia |

- **Áudio contínuo:** a posição avançou 282 s em 282 s de roteiro. O `ERR` do `pw-top` ficou em 0 por 3 min sem carga e foi de 0 a 2 em cerca de 5 min com as reindexações. O teste também alterava 5000 arquivos, então a causa não foi separada. Não houve audição.
- **WAV de 3,9 GB:** busca segurada, salto entre itens e marcador corretos.
- **Pasta some tocando 2 GB:** o som continua, a Biblioteca mostra "Pasta não encontrada" e se recupera sozinha.
- **Apertos aleatórios com caos:** 2 rodadas de 120 s, saída 0, sem falha no `dmesg`. O truncamento não ocorreu ali, porque o ROCKNIX não tem `truncate`.
- Uma volta de 697 ms apareceu em uma rodada com capturas de tela. Não se repetiu em duas rodadas iguais sem captura; a causa provável é a gravação do PNG, não confirmada.
- **Instalação em prefixo de teste:** instalar, abrir, recusar atualização com o app aberto, recusar segunda instância, atualizar com dados iguais, remover mantendo dados e `--purge`: corretos. No PC, pacote corrompido foi recusado e um arquivo alheio na pasta de dados sobreviveu ao `--purge`.
- **Abertura pelo EmulationStation** e encerramento por TERM: corretos.
- **Gravações reais:** nome, tamanho, data e sha256 iguais antes e depois. App, dados, `gamelist.xml` e volume restaurados.

### Correções anteriores, por amostragem

| Item | Situação |
|---|---|
| R1-06, R1-13, R1-15 | testes automáticos passam; pasta que some e volta conferida no aparelho |
| R2-01 | `right@3` parou em 4:23 e `right@20` em 14:55, tocando |
| R2-02, 04, 05, 06, 07, 11, 14, 16, 17, 21 | conferidas em captura |
| R2-10 | menu correto; criou R3-01 |
| R2-12 | parcial: R3-05 |
| R2-22, R2-23 | desfazer filtros e campo limpo funcionam |

### Privacidade
Busca em todo o histórico de texto por IP, nome, e-mail, senha, chave e MAC: nada. PNG, áudio e fonte sem metadados pessoais. Autor dos commits é um endereço `noreply`. As capturas vistas só têm dados sintéticos. Restam caminhos `C:\DEV\…` em `requirements.md`, sem dado pessoal.

## Requisito por requisito

| Requisito | Situação |
|---|---|
| Independente, offline, pt-BR, só botões | Atendido |
| Leitura do schema, nulos, corrompidos, ativa, incompleta | Atendido |
| Binário único ARMv8-A | Atendido no build; executado só no RG35XX H |
| Perfis Compact, Wide e Full HD | Atendido; Wide e Full HD só no PC (R3-06) |
| Biblioteca, sessões, filtros, milhares de itens, atualização incremental | Atendido |
| Player, onda, marcadores, sequência, 2 GB ou mais | Atendido |
| Detalhes e anotações | Atendido, com R3-05 |
| CSV | Parcial: R3-01 |
| Exclusão segura | Atendido, com R3-04 |
| Desempenho medido, sem trabalho ocioso | Atendido no RG35XX H; bateria não medida |
| Privacidade e segurança | Atendido, salvo R3-01 |
| Instalar, atualizar, remover, dados separados | Atendido |
| Pontos de extensão | Atendido (`architecture.md`, seção 13) |
| Testes no PC | Atendido |
| Testes no aparelho | Parcial: falta suspender e retomar |

## Não verificado

- Suspensão e retomada; R36S, X55, Air X; cartão FAT/exFAT em aparelho; som por audição; bateria e temperatura.
- Apertos aleatórios por evdev. Usei `RADIOLOG_SCRIPT`, que entra no mesmo tradutor de botões: por evdev, o EmulationStation também poderia receber os apertos.
- Reinício do aparelho (não era necessário).

## Correção

Feita em 2026-12-26. Todos os itens foram tratados.

| Item | Gravidade | Correção | Commit | Verificação |
|---|---|---|---|---|
| R3-01 | Médio | `exportCsv` confere os JSON antes de criar qualquer arquivo; havendo localização, a UI pergunta: sem coordenadas (padrão; omite também nome do local e localidade) ou com | `6c6ef4d` | `test_csv_export` "R3-01"; PC e RG35XX H (arquivo gerado sem nenhuma coluna de localização preenchida) |
| R3-02 | Médio | `tools/make-sysroot.sh` e `tools/fixlinks.py` | `5d493a1` | Sysroot criado do zero em pasta nova, sem root (354 MB); clone limpo com ele passou no `check-binary.sh`; binário idêntico ao do sysroot original |
| R3-03 | Baixo | Pacote leva o fonte correspondente em `radiolog/source/`; `NOTICE.txt` com commit e sem inventar endereço; Sobre mostra a GPL-3.0 | `5d493a1`, `e38a4e4`, `6c6ef4d` | O fonte extraído do pacote, sem git, gerou o mesmo binário; captura `device-sobre.png` |
| R3-04 | Baixo | Plano montado em objeto do trabalho e copiado na thread principal | `6c6ef4d` | Inspeção; `test_delete_flow`; exclusão no aparelho |
| R3-05 | Baixo | Avaliação e SINPO vazios não aparecem no Resumo | `6c6ef4d` | Captura no PC |
| R3-06 | Baixo | Avaliação no painel Anotações do Full HD | `6c6ef4d` | Captura 1920x1080 no PC |
| R3-07 | Baixo | 26 capturas `device-*.png` refeitas com a interface atual e dados sintéticos | commit do relatório | Conferidas uma a uma |
| R3-08 | Baixo | `project-status.md`, `benchmarks.md` e `AGENTS.md` (seção 14) atualizados | commit do relatório | Leitura |
| R3-09 | Baixo | Pacote de `dist/` gerado de um clone limpo da marca `v0.1.0` | marca `v0.1.0` | `dist/*.sha256` |

Também removida a linha "Unidade de SNR: dB" de Detalhes > Sinal (os valores já trazem a unidade). Corrigido o roteiro de Configurações em `tools/ui-shots.sh`, que abria a Ajuda.
