# Como usar

Tudo é feito pelos botões. O rodapé de cada tela mostra o que cada botão faz nela. A letra impressa é a que vale: **A** confirma e **B** volta em qualquer aparelho.

## Primeiros passos

1. Grave no SDR++ Handheld.
2. Abra **RadioLog** no menu Ports. A lista mostra as gravações da pasta configurada no SDR++ Handheld (sem configuração, `/storage/roms/sdrpp-recordings`). Em **Configurações > Pasta das gravações** dá para escolher outra pasta com `X` (**Usar esta**) ou voltar à opção **Automática (SDR++)**.
3. `A` toca, `Y` anota, direita abre os detalhes, `START` abre o menu.

## Botões gerais

| Botões | Ação |
|---|---|
| `A` / `B` | Confirmar / voltar |
| `START` | Menu |
| `SELECT` (ao soltar) | Alternar Gravações e Sessões; no Player, Eventos |
| `SELECT` + `A` | Tocar ou pausar de qualquer tela |
| `SELECT` + esquerda/direita | Buscar no que está tocando |
| `SELECT` + `X` | Abrir o Player do que está tocando |
| `SELECT` + `START` | Sair |
| `L1` + `R1` por 3 s | Restaurar os controles padrão |

`SELECT` + qualquer coisa não vale no teclado virtual nem na exclusão. Segurar `SELECT` mostra as combinações da tela no rodapé. Regra dos ombros: **1 = anterior ou acima, 2 = próximo ou abaixo**. O volume é o do aparelho.

## Por tela

| Tela | D-pad | A | B | X | Y | L1 / L2 | R1 / R2 | START |
|---|---|---|---|---|---|---|---|---|
| Gravações | item; direita Detalhes | Tocar (Detalhes, se não toca) | Limpar filtros | Filtros | Anotar | Página | Grupo (dia ou valor da ordenação) | Menu |
| Sessões | item; direita Partes | Tocar sessão | Limpar filtros | Filtros | Anotar 1ª parte | Página | Grupo | Menu |
| Partes | item; esquerda volta | Tocar daqui | Voltar | | Anotar | Página | | Menu |
| Player | esquerda/direita busca; cima/baixo passo | Tocar ou pausar | Voltar (segue tocando) | Velocidade | Anotar | Gravação ou parte | Marcador | Menu |
| Eventos | cima/baixo | Ir para | Fechar | | | Página | Evento (já salta) | Menu |
| Detalhes | cima/baixo rola; esquerda/direita seção | Tocar | Voltar | | Anotar | Gravação | Seção | Menu |
| Anotações | campo; avaliação | Editar | Voltar | Limpar ou desfazer | Repetir última | Gravação | | Menu |
| Filtros | linha; valor | Abrir | Ver lista | Limpar | | | | Fechar |

No Player, `SELECT` + cima/baixo aplica zoom na forma de onda.

No ROCKNIX, `L1` também é o modificador dos atalhos do próprio sistema: apertar `A`, `X` ou `Y` **enquanto** `L1` está segurado abre captura de tela, MangoHud ou o guia do sistema, e `L1` + `SELECT` + `START` força o encerramento. No app, aperte um de cada vez.

O direcional repete quando segurado; a busca acelera. Os analógicos são opcionais: o esquerdo rola listas e busca, o direito faz busca fina e zoom.

## Player

Cima/baixo muda o passo e `X` a velocidade; os dois aparecem na linha sob a onda. Segurar esquerda/direita acelera até um décimo da duração por segundo e para 5 s antes do fim, mostrando o destino. Passos de busca: 1, 5, 10, 30, 60 ou 300 s. Velocidades: 0,5 a 2,0 vezes, mantendo o tom. A forma de onda é gerada em segundo plano na primeira vez; dá para tocar e buscar enquanto isso. Os marcadores mostram os eventos (mudança de frequência, perda de sinal, RDS). Saltar para um evento começa 2 s antes dele. Ao fim de uma parte, a próxima da sessão toca sozinha (pode ser desligado).

## Anotações

São salvas na hora, sem botão Salvar, e ficam separadas dos arquivos do SDR++. A avaliação é o primeiro campo: esquerda/direita dá as estrelas. `Y` preenche só os campos vazios de emissora, país e idioma com os da última gravação anotada; `X` limpa o campo, e `X` de novo desfaz (também desfaz o `Y`). Em emissora, país, idioma e etiquetas aparece primeiro um seletor; no seletor, `X` abre o teclado e `Y` marca favorito.

**SINPO:** S sinal, I interferência, N ruído, P propagação, O geral, de 1 a 5 (5 é o melhor). Esquerda/direita muda o campo, cima/baixo a nota, `X` limpa, `A` conclui.

**Teclado virtual:** `A` digita, `X` apaga, `Y` espaço, `L1`/`L2` movem o cursor, `R1` maiúsculas, `R2` acentos e símbolos, `SELECT` acentua a última letra, segurar `X` apaga tudo, `START` conclui, `B` cancela.

## Filtros e pesquisa

`X` na lista abre os filtros (banda, modo, data, emissora, avaliação, estado, só com várias partes), com efeito imediato. Depois de limpar, `X` desfaz por alguns segundos; a última linha é **Limpar tudo**. A pesquisa é a primeira linha e procura em emissora, frequência, etiquetas, comentário e nome do arquivo, sem diferenciar acentos nem maiúsculas. Os filtros valem até sair; a ordenação é lembrada.

## Exportar CSV

Menu > **Exportar CSV**. Sem filtros ativos, exporta sem perguntar o conjunto. O arquivo (UTF-8, separado por vírgula, decimais com ponto) é gravado na pasta das gravações. **Todas** inclui também, no fim, as anotações de gravações já excluídas (coluna `deleted_utc`). No Excel em português, importe o arquivo escolhendo UTF-8 e vírgula. Se alguma gravação do conjunto tiver localização, o app pergunta antes de criar o arquivo: **Exportar sem coordenadas** (também deixa de fora o nome do local e a localidade) ou **Exportar com coordenadas**; `B` cancela.

## Excluir

Menu > **Excluir gravação...**. Há duas confirmações; a segunda pede **segurar `X` por 2 s**. O áudio e o JSON são apagados de vez, sem lixeira. As anotações são mantidas e voltam se o mesmo arquivo for restaurado de uma cópia. Uma gravação em andamento no SDR++ não pode ser excluída nem tocada.

Se o aparelho desligar no meio de uma exclusão, o app a conclui ou desfaz na abertura seguinte, mesmo que você tenha mudado de pasta. Se a pasta ou o cartão não estiver disponível, aparece o aviso "Exclusão pendente" com o caminho e nada é esquecido: recoloque o cartão e abra o app. Os arquivos `.rldel` e `.radiolog-exclusao-*` são dessa exclusão em andamento; não os apague à mão.

## Estados

| Marca | Significado |
|---|---|
| GRAVANDO | O SDR++ está gravando (ou foi interrompido e ainda não a recuperou; abra o SDR++) |
| INCOMPLETA | Terminou antes da hora; o motivo aparece no Player e nos Detalhes |
| SEM ÁUDIO | O JSON existe, o áudio não |
| SEM DADOS | O JSON está ilegível; o áudio ainda pode ser tocado |

`Não informado` significa que o SDR++ não registrou o dado. Níveis são em dBFS, não calibrados.

## Configurações

Armazenamento mostra o espaço usado e quantas anotações são de gravações excluídas, apaga as formas de onda, atualiza a biblioteca e reconstrói o índice (`recordings.jsonl`, só sem gravação em andamento).

Pasta das gravações, tamanho da interface (com confirmação em 10 s), controles (perfil, trocar A/B e X/Y, remapear, testar), passo de busca, tocar partes em sequência, reduzir movimento, armazenamento e cache, sobre e licenças. Se um mapeamento sair errado, segure `L1` + `R1` por 3 s.
