# Revisão 02: design, interface e experiência de uso

Revisor 2 (independente). Data: 2026-12-26. Base: commit `922de99`. Nenhum código foi alterado.

## Resultado

| Gravidade | Quantidade |
|---|---|
| Crítico | 0 |
| Alto | 2 |
| Médio | 13 |
| Baixo | 10 |

O aplicativo já parece um produto: foco forte, estados legíveis sem depender de cor, exclusão segura e boa leitura em 640x480. Os dois problemas altos são a busca no Player, que atravessa 15 minutos em 3 segundos de botão, e a Biblioteca em 1920x1080, que mostra menos informação que a de 1280x720. Os médios se concentram em avisos que cobrem dados, detalhes na ordem errada e comandos sem indicação na tela.

## Método e limites

- 252 capturas novas do build de host (84 telas e estados por resolução: 640x480, 1280x720 e 1920x1080), todas vistas. Fixtures sintéticas: nome longo, 500 eventos, parte ausente, gravação ativa, incompleta, sem áudio, dados ilegíveis, biblioteca de 3.000 itens, pasta vazia e pasta ausente.
- 9 capturas no RG35XX H com o app instalado, dados sintéticos em `/tmp` (já removidos) e som desligado. Uma delas veio do compositor (`grim`). O desenho é igual ao do PC em 640x480. A listagem da pasta real ficou idêntica antes e depois.
- Código lido: telas, menu, widgets, seletor, diálogo de exclusão e teclado. De `wave_view.cpp` e `sinpo.cpp`, só os trechos citados. `settings_controls.cpp` e `player_events.cpp` foram avaliados pelas capturas.
- **Medido** = visto em captura ou execução. **Inspeção** = deduzido do código.
- Não avaliado: legibilidade em mãos no painel físico, som, uso por outras pessoas, R36S, X55 e Air X.
- Capturas em `docs/screenshots/review2-antes/`, com nome `<largura>-<tela>.png` ou `device-<tela>.png`.

## Passos das tarefas frequentes

| Tarefa | Hoje (toques) | Alvo |
|---|---|---|
| Tocar a gravação focada | A = 1 | 1 |
| Abrir o app e tocar a mais recente concluída, com uma gravação ativa no topo | ↓, A = 2 | 1 (R2-07) |
| Avaliar com 4 estrelas | Y, 4× ↓, 4× → = 9 | até 5 (R2-11) |
| Ver o SNR no Compacto | →, 3× R2 = 4 | 1 (R2-03) |
| Chegar ao seletor de pasta com a biblioteca vazia | A, A = 2 | 1 (R2-13) |
| Abrir Configurações | START, 3× ↑, A = 5 | 4 (R2-10) |
| Excluir | START, 3× ↓, A, →, A, segurar X | manter: é destrutivo |

## Problemas

### Alto

#### R2-01. Segurar esquerda ou direita no Player atravessa a gravação inteira
- **Captura:** `640-player.png`, `640-player-busca.png`.
- **Problema (medido):** com passo de 10 s, segurar → por 3 s levou uma gravação de 15:00 de 0:05 ao fim. A repetição já acelera de 95 para 48 ms (`src/platform/input.cpp:13`), e o Player ainda multiplica o passo por 3 após 1,5 s e por 6 após 4 s (`src/ui/screens/player.cpp:110-112`). O avanço passa de 600 s por segundo. Ao chegar ao fim, a reprodução termina e a posição anterior se perde.
- **Recomendação:** limitar a busca segurada a `duração / 10` por segundo, ou seja, no mínimo 10 s para varrer tudo, qualquer que seja o passo. Enquanto o botão estiver segurado, parar 5 s antes do fim; só um novo toque chega ao fim. Um toque curto continua valendo um passo exato. Durante a busca, mostrar o tempo de destino em `title` junto ao cursor.
- **Critério:** em 15:00, `right@3` a partir de 0:05 termina entre 1:00 e 5:00 e continua tocando; `right@20` para em 14:55, sem "Fim" nem troca de parte; um toque anda 10 s (±0,2 s).

#### R2-02. Em 1920x1080 a Biblioteca mostra menos que em 1280x720
- **Captura:** `1920-lib1.png`, `1920-lib-longa.png`, `1920-lib-semaudio.png`, `1920-det1.png`; compare com `1280-lib1.png` e `640-lib1.png`.
- **Problema (medido):** são três colunas (880, 500 e 444 px) com fontes de 32 a 42 px. "Rádio Exemplo Brasil" vira "Rádio Exemp…" na lista e "Rádio Exempl…" no painel, mas cabe inteira em 640x480. Pares de rótulo e valor quebram em duas linhas, só dois eventos aparecem e o aviso de "Sem áudio" perde a segunda metade. Na seção de anotações, os mesmos campos aparecem no painel central e no da direita.
- **Recomendação:** usar **dois painéis**, como no perfil Wide: lista de 1.040 px, intervalo de 24 e detalhe de 808 px, com margens de 24. No detalhe, Resumo no topo (R2-03) e eventos abaixo, na largura toda. Colunas da lista: frequência 250, modo 90, duração 126; o restante, pelo menos 480 px, para a emissora. Avisos quebram em até 3 linhas de `body` e nunca são cortados.
- **Critério:** em 1920x1080, "Rádio Exemplo Brasil" aparece inteira na lista e no detalhe; o aviso de "Sem áudio" é lido por completo; o painel mostra pelo menos tantos campos quanto o de 1280x720; nenhum campo aparece duas vezes.

### Médio

#### R2-03. Detalhes começam pelo que menos interessa
- **Captura:** `640-det1.png`, `1280-detalhes.png`, `1920-det1.png`.
- **Problema (medido):** a primeira das 11 seções abre com "Arquivo fechado normalmente", "Recuperada após interrupção", "Início (UTC)" e "Fuso (minutos) -180 min". Comentário, banda e SNR ficam nas seções 2 a 4. Seções vazias, como Antena e Localização, também são percorridas. "Unidade de nível (não calibrado): dBFS" repete a unidade que já acompanha cada nível.
- **Recomendação:** criar **Resumo** como primeira seção: emissora, banda, início local e duração, SNR médio e mínimo, SINPO, avaliação, comentário (até 3 linhas) e motivo do encerramento só quando não for normal. Reunir os campos técnicos em **Arquivo**, no fim. R1/R2 pulam seções vazias; o índice as mostra em `text.muted`. Trocar a linha da unidade pela nota "Níveis em dBFS, não calibrados". Mostrar o fuso como "UTC-3".
- **Critério:** SNR médio, banda, duração e avaliação visíveis ao abrir Detalhes em 640x480, sem rolar nem trocar de seção; R1/R2 nunca param em seção sem dados.

#### R2-04. Partes da mesma sessão são indistinguíveis em Gravações
- **Captura:** `640-lib1.png`, `device-lib1.png`.
- **Problema (medido):** três linhas "9.665 MHz, AM, Voz Sintética, 0:30, 31m Broadcast" só diferem pelo horário. Nada diz que são partes de uma sessão.
- **Recomendação:** na segunda linha, trocar o formato (WAV) por "Parte 2" em `meta` e `text.muted` quando a sessão tiver mais de uma parte; usar "Parte 2 de 3" se o total for conhecido. O formato fica em Detalhes.
- **Critério:** as três linhas de 9.665 MHz mostram as partes 3, 2 e 1; gravações de parte única não mostram o texto; nada é cortado a 640 px, inclusive com o chip INCOMPLETA.

#### R2-05. O rodapé do Player esconde a saída e parte dos comandos
- **Captura:** `640-player.png`, `device-player.png`, `1920-player.png`.
- **Problema (medido):** faltam `B Voltar` e `START Menu`, contra a regra de que Voltar não sai do rodapé (`src/ui/screens/player.cpp:182-202`). R1/R2, L1/L2 e ↑/↓ também não aparecem. Em troca, passo e velocidade aparecem duas vezes, na linha de estado e no rodapé, e a posição também, no topo e abaixo da onda.
- **Recomendação:** rodapé `A Pausar · ◀▶ Buscar · R1 R2 Marcador · Y Anotar · SELECT Eventos · B Voltar`; se faltar largura, sai Marcador primeiro. Na linha de estado, juntar o botão ao valor: `▲▼ Passo 10 s` e `X Velocidade 1,0x`. Ocultar o indicador de reprodução do topo quando a tela for o Player.
- **Critério:** `B` presente em todos os estados do Player nas três resoluções; passo, velocidade e posição aparecem uma vez cada; rodapé sem corte a 640 px.

#### R2-06. Avisos cobrem dados e seguem para a tela seguinte
- **Captura:** `640-lib-ativa.png`, `640-lib-ativa-toast.png`, `640-det-ativa.png`, `640-anot-limpo.png`, `640-assistente.png`.
- **Problema (medido):** o aviso flutuante cobre a última linha da lista ou a dica da tela por 2,5 a 5 s e continua visível depois de navegar. "2 itens com problema" surge ao abrir o app, sem dizer quais são nem o que fazer, e aparece até sobre o assistente. Recusa e sucesso têm o mesmo peso visual.
- **Recomendação:** desenhar o aviso **no lugar do rodapé** (alturas 36, 44 e 66 px, fonte `body`), com barra lateral de 4 px: `accent` para sucesso, `warn` para recusa e `bad` para erro. Encerrar ao trocar de tela ou no próximo botão com efeito. Trocar "2 itens com problema" por texto fixo no cabeçalho, "41 gravações · 2 com problema", com esses itens acessíveis pelo filtro Estado.
- **Critério:** nenhuma linha de lista, campo ou dica coberta em captura com aviso; aviso ausente na tela seguinte; nada sobreposto ao assistente.

#### R2-07. O foco inicial cai numa gravação que não toca
- **Captura:** `640-lib-ativa.png`, `640-lib-ativa-toast.png`.
- **Problema (medido):** com uma gravação em andamento, ela é a primeira linha e recebe o foco. `A` só responde "ainda não dá para tocar".
- **Recomendação:** ao abrir, focar a primeira gravação que toca, mantendo a ativa visível no topo. `A` sobre a ativa abre Detalhes, que já traz a explicação, e o rodapé mostra `A Detalhes`.
- **Critério:** abrir o app e apertar `A` toca a gravação concluída mais recente; o rodapé indica uma ação válida para `A` em toda linha.

#### R2-08. Muitos eventos viram um único "9+" fora do lugar
- **Captura:** `640-player-longa.png`.
- **Problema (medido):** 500 eventos em 75 s aparecem como uma bolha "9+" no meio da onda, com uma linha vertical que não corresponde a evento algum. O agrupamento encadeia vizinhos sem limite de largura (`src/ui/wave_view.cpp:262-270`).
- **Recomendação:** agrupar por faixas fixas de 24, 28 e 40 px (Compacto, Wide, FullHD), com o marcador no centro da faixa. Usar a cor da maior gravidade e mostrar o número só quando houver mais de um evento, até "99+". Sem linha vertical em grupos.
- **Critério:** com os 500 eventos sintéticos, pelo menos 15 marcadores ao longo da onda em 640x480; nenhum grupo cobre mais que sua faixa; com 12 eventos espaçados, nada muda.

#### R2-09. A lista destaca um evento que ainda não ocorreu
- **Captura:** `1280-player.png`, `1920-player.png`.
- **Problema (medido):** em 0:03, o evento de 1:09 já está destacado como atual, por causa de `max(0, currentEvent())` (`src/ui/screens/player.cpp:155` e `:238`).
- **Recomendação:** antes do primeiro evento, nenhum destaque; a lista fica no topo. Ao receber o foco, o cursor vai para o próximo evento.
- **Critério:** antes do primeiro evento, nenhuma linha com borda ou fundo de seleção; ao cruzar 1:09, o destaque aparece.

#### R2-10. Menu longo, com item inútil no foco e exclusão sem destaque
- **Captura:** `640-menu.png`, `640-menu-player.png`, `640-exportar.png`.
- **Problema (medido):** são 10 ou 11 entradas, com rolagem nas três resoluções. No Player, o foco começa em "Tocando agora", que leva à própria tela. "Excluir gravação…" é vizinha de "Filtros e ordenação" e não tem cor de perigo. "Exportar CSV" abre uma página para confirmar uma única opção, com o rodapé "Abrir".
- **Recomendação:** nove itens, com divisores: Detalhes, Anotações, Ver sessão | Excluir gravação… (texto em `bad`) | Exportar CSV, Atualizar biblioteca, Ajuda, Configurações, Sair. Remover "Filtros e ordenação", que já está em X. Mostrar "Tocando agora" só fora do Player e sem o foco inicial. Sem filtros ativos, Exportar CSV exporta direto. O rodapé usa o verbo da ação: Atualizar, Exportar, Sair.
- **Critério:** sem reprodução ativa, menu sem rolagem em 1280x720 e 1920x1080; Configurações com START, ↑, ↑, A; foco inicial nunca numa ação sem efeito; nenhum rodapé "Abrir" em ação imediata.

#### R2-11. Avaliar exige 9 toques, e a linha está desalinhada
- **Captura:** `640-anot.png`, `640-anot-aval.png`, `1920-anot.png`, `device-anot.png`.
- **Problema (medido):** dar estrelas é a anotação mais rápida de fazer, mas fica na quinta linha. As estrelas começam cerca de 6 px à direita dos outros valores, e o ponto lilás de "anotado por você" vem depois delas, não antes.
- **Recomendação:** pôr Avaliação na primeira linha, com o foco inicial. A partir de vazio, → marca 1 e ← marca 5. Usar as mesmas colunas de ponto e valor das outras linhas, com as setas a `space.2` das estrelas.
- **Critério:** 4 estrelas em até 5 toques e 5 estrelas em 2, contando Y; x das estrelas igual ao x do texto das outras linhas (±1 px); ponto sempre antes do valor.

#### R2-12. Texto anotado não pode ser lido por inteiro
- **Captura:** `640-anot.png`, `1280-anot.png`, `1920-anot.png`, `1920-player.png`.
- **Problema (medido):** comentário e etiquetas ficam numa linha com reticências, mesmo em 1280 e 1920, onde há bastante área vazia abaixo. Em 1920, a coluna "Sessão" só diz "Gravação sem outras partes". O painel do Player corta etiquetas e não mostra o comentário. Campos nunca preenchidos repetem "Não informado", que parece dado do SDR++.
- **Recomendação:** quebrar Etiquetas em até 2 linhas e Comentário em até 3 (Wide e FullHD: 6). No Compacto, só a linha focada se expande. Ocultar "Sessão" quando houver uma parte. No Player em FullHD, mostrar o comentário em até 3 linhas. Usar "Adicionar" em `text.muted` para campo vazio de anotação e manter "Não informado" para dado ausente do SDR++.
- **Critério:** o comentário sintético das fixtures é lido inteiro nas três resoluções; nenhum campo vazio do usuário mostra "Não informado".

#### R2-13. "Escolher pasta" não abre a escolha de pasta
- **Captura:** `640-vazio.png`.
- **Problema (medido):** o botão abre Configurações, e é preciso apertar A de novo (`src/ui/screens/library.cpp:213-216`). Esta é a primeira tela de quem ainda não tem gravações na pasta padrão.
- **Recomendação:** abrir direto o seletor de pasta; Voltar retorna à Biblioteca. Usar ícones diferentes: pasta para "Nenhuma gravação aqui", funil para "Nada com estes filtros" e `!` em `warn` só para "Pasta não encontrada".
- **Critério:** um toque leva ao seletor; escolhida a pasta, a Biblioteca abre com ela; "!" só aparece em erro.

#### R2-14. Painel sobreposto corta o conteúdo de trás em telas largas
- **Captura:** `1280-controles.png`, `1920-controles.png`, `1280-filtros-nada0.png`, `1920-filtros-nada0.png`, `1280-sobre.png`.
- **Problema (medido):** em Configurações, o painel cobre os valores da lista centralizada. Em Filtros, "Nada com estes filtros" fica cortado em 1280 e encostado no painel em 1920. Em Sobre, as frases terminam em "SDR++ Ha…" e "não usa a re…"; a que se perde é justamente a garantia de que o app não usa a rede.
- **Recomendação:** com painel aberto, desenhar a tela de trás na largura restante (728 px em Wide e 1.160 px em FullHD, menos margens). Configurações vira lista à esquerda e painel à direita. Estados vazios se centralizam nessa área. Sobre quebra linhas.
- **Critério:** nenhum texto cortado pela borda do painel nas duas resoluções largas; frases de Sobre completas nas três.

#### R2-15. "Onda gerada ao tocar" continua depois de a onda existir
- **Captura:** `1280-lib-tocando.png`.
- **Problema (medido):** ao voltar do Player, a gravação que está tocando ainda mostra esse texto. A chave de `DetailsView::refresh` não inclui a existência da onda (`src/ui/screens/details.cpp:164-173`).
- **Recomendação:** incluir a versão da onda em cache na chave. Para a gravação em reprodução, desenhar a posição sobre a miniatura.
- **Critério:** voltar do Player mostra a onda em até 1 s, sem mudar a seleção; apagar as formas de onda devolve o texto.

### Baixo

#### R2-16. Unidade e Hz competem com a frequência
- **Captura:** `640-player.png`, `640-player-longa.png`, `640-lib1.png`.
- **Problema (medido):** "MHz" e ".500" têm o tamanho do número principal. O SDR++ Handheld usa corpo menor, e o design-system pede o mesmo para os Hz.
- **Recomendação:** Hz e unidade a cerca de 60% do corpo, na mesma linha de base: 34, 38 e 58 px no destaque; 18, 18 e 26 px na lista. Reduzir a coluna de frequência de 180, 212 e 300 px para perto de 156, 184 e 250 px e dar a sobra à emissora.
- **Critério:** "108.000.500 MHz" cabe na nova coluna nas três resoluções; unidade no corpo indicado.

#### R2-17. Título e ícone do Player não acompanham o estado
- **Captura:** `640-player-busca.png`.
- **Problema (medido):** o topo diz "Tocando" também em pausa e no fim (`src/ui/app.cpp:553`); "Fim" usa o ícone de pausa.
- **Recomendação:** título fixo "Player"; no fim, ícone de quadrado.
- **Critério:** nenhuma captura com "Tocando" fora de reprodução.

#### R2-18. Linhas de evento diferem entre Player e Detalhes
- **Captura:** `640-det10.png`, `640-det11.png`, `1920-player.png`.
- **Problema (medido):** em Detalhes, a descrição alinha com o horário, não com o título, e encosta na borda inferior. No Player, está certo.
- **Recomendação:** uma só função de desenho; descrição no x do marcador; respiro inferior de `space.1` (4, 5 e 8 px).
- **Critério:** a mesma linha é idêntica nas duas telas; respiro mínimo respeitado.

#### R2-19. Teclado e SINPO omitem comandos
- **Captura:** `640-teclado.png`, `640-sinpo.png`.
- **Problema (medido):** o teclado não indica L1/L2 (cursor), SELECT (acento) nem a página atual, e "Aa / áé" junta dois botões diferentes. Substituir um texto preenchido exige segurar X. A faixa de sugestões ocupa espaço mesmo vazia. O rodapé do SINPO não mostra B.
- **Recomendação:** acima das teclas, em `meta`: `R1 Aa · R2 áé #? · SELECT acento · L1 L2 cursor`, com a página ativa em `accent`. X segurado por 0,8 s limpa tudo. Recolher a faixa vazia. SINPO com `B Voltar`.
- **Critério:** todos os botões ativos indicados nas duas telas, sem corte a 640 px.

#### R2-20. Assistente e remapeamento explicam pouco
- **Captura:** `640-assistente.png`, `640-remapear.png`.
- **Problema (medido):** o assistente não tem título nem motivo, o rodapé fica vazio e a letra pedida é pequena. Se o tempo acaba, a mensagem é "Botões identificados", embora o padrão tenha sido usado (inspeção, `src/ui/screens/settings_wizard.cpp:72-80`).
- **Recomendação:** título "Vamos conferir os botões", passo "1 de 2", letra em `freqHero`. Ao expirar: "Padrão mantido. Ajuste em Configurações, Controles".
- **Critério:** mensagens distintas para identificação e tempo esgotado; título e passo visíveis.

#### R2-21. Sessões repetem Gravações
- **Captura:** `640-sess.png`, `1920-sess.png`.
- **Problema (medido):** nas fixtures, 36 de 38 sessões têm uma parte. As linhas não mostram modo nem banda. A ativa mostra 2:10, e na lista de gravações, 2:10+. "Total de partes da sessão: não informado" é ruído. `Y` anota a partir da sessão, mas o rodapé não diz.
- **Recomendação:** modo e banda na segunda linha, `+` na duração ativa, "3 partes" em `text` e nada quando houver só uma. Remover a linha do total desconhecido. Oferecer em Filtros "Só com várias partes". Incluir `Y Anotar` no rodapé.
- **Critério:** duração igual nas duas abas; nenhuma linha "não informado" em Sessões; `Y` no rodapé.

#### R2-22. Filtros: percurso lento e limpeza sem volta
- **Captura:** `640-filtros-banda.png`, `640-big-filtros.png`.
- **Problema (medido):** `B` na lista apaga todos os filtros com um toque, sem desfazer. "Limpar tudo" só surge com um segundo X numa linha vazia. O seletor de valores abre no primeiro item, não no marcado. No Compacto, "3000 de 3000" fica sem separador de milhar. O resumo dos filtros ativos é só texto cinza.
- **Recomendação:** após `B`, aviso "Filtros limpos · X desfaz". Item "Limpar tudo" no fim de Filtros. Abrir no primeiro valor marcado. Resumo em `accent` quando houver filtro.
- **Critério:** filtros restaurados com um toque; "3.000 de 3.000" em todos os perfis.

#### R2-23. "Repetir última" não tem desfazer
- **Captura:** `640-anot-limpo.png`.
- **Problema (inspeção):** "Repetir última" altera vários campos sem volta. O desfazer de X se perde ao sair da linha (`src/ui/screens/annotations.cpp:61`), sem aviso.
- **Recomendação:** um desfazer da última alteração, válido até sair da tela; logo após Repetir, X mostra "Desfazer".
- **Critério:** Y e em seguida X devolve todos os campos ao valor anterior.

#### R2-24. Rótulos que destoam do português da interface
- **Captura:** `640-lib1.png`, `1920-lib1.png`.
- **Problema (medido):** as bandas vêm em inglês do JSON ("31m Broadcast", "20m Ham Band", "Air Band"). No seletor de País e Idioma, os grupos são "Usadas recentemente" e "Todas". O ano se repete em toda linha.
- **Recomendação:** tabela só de exibição (31 m Radiodifusão, 20 m Radioamador, Aviação), sem alterar JSON nem CSV. "Usados recentemente" e "Todos" para País e Idioma. "26/12 11:40" para o ano corrente.
- **Critério:** banda desconhecida aparece como veio; CSV inalterado.

#### R2-25. Texto do Player fixa a letra Y
- **Captura:** nenhuma.
- **Problema (inspeção):** "Sem anotações. Y para anotar." ignora trocas e remapeamento (`src/ui/screens/player.cpp:738`).
- **Recomendação:** usar o glifo da ação, como no rodapé.
- **Critério:** com X e Y trocados, o texto mostra o botão certo.

## O que manter

- Foco com borda, barra e preenchimento, visível em todas as telas.
- GRAVANDO, INCOMPLETA e SEM ÁUDIO distintos por forma, texto e cor.
- Exclusão em duas etapas, com Cancelar como padrão, resumo do que some e X segurado por 2 s.
- Paleta, topo e rodapé coerentes com o SDR++ Handheld.
- Lista em 640x480, a melhor das três: densa e sem cortes nos nomes comuns.
- Prévia do tamanho da interface com retorno automático em 10 s.

## Ordem sugerida

1. R2-01, R2-05, R2-09 e R2-17 (Player).
2. R2-06 e R2-07 (avisos e foco inicial).
3. R2-02, R2-03 e R2-16 juntos, porque o Resumo e a largura da frequência definem o painel e as colunas de 1920; depois R2-14.
4. R2-04, R2-08, R2-10, R2-11, R2-12, R2-13 e R2-15.
5. Os baixos restantes.

## Correção

Feita em 2026-12-26, em `master`. Todos os itens foram tratados. Capturas "depois" em `../screenshots/review2-depois/`, com os mesmos nomes das de antes (`det10` e `det11` mostram Eventos e Sessão na nova ordem; `lib-ativa-toast` mostra os detalhes da ativa, sem o aviso antigo).

| Item | Gravidade | Correção | Commit | Verificação |
|---|---|---|---|---|
| R2-01 | Alto | Segurar anda no máximo 1/10 da duração por segundo e para 5 s antes do fim; destino junto ao cursor (`core/seek_limit.h`) | `9439517` | `test_seek` |
| R2-02 | Alto | Full HD com dois painéis (detalhe de 808 px), Resumo no topo e eventos abaixo | `af15cce` | capturas 1920 |
| R2-03 | Médio | Seção Resumo primeiro; seções vazias puladas e apagadas no índice; `UTC-3` em vez de minutos; nota única de dBFS | `af15cce` | capturas; `test_metadata` |
| R2-04 | Médio | `Parte N` na linha 2 quando a sessão tem várias partes | `ddc6794` | capturas |
| R2-05 | Médio | Rodapé com Voltar e Marcador; passo e velocidade com os botões na linha de estado | `9439517` | capturas |
| R2-06 | Médio | Aviso no lugar do rodapé, com tom; some no próximo aperto e ao trocar de tela; itens com problema vão para o resumo | `394e32c` | capturas |
| R2-07 | Médio | Foco inicial no primeiro item que toca; em item que não toca, `A` abre Detalhes | `394e32c` | capturas |
| R2-08 | Médio | Marcadores em faixas fixas com contagem até `99+` | `ddc6794` | capturas com 500 eventos |
| R2-09 | Médio | Sem foco, só o evento atual é destacado | `9439517` | capturas |
| R2-10 | Médio | Menu reordenado, Filtros removido, excluir em vermelho entre divisórias, exportação direta sem filtro | `ddc6794` | capturas |
| R2-11 | Médio | Avaliação é o primeiro campo e o foco inicial; colunas alinhadas | `ddc6794` | capturas |
| R2-12 | Médio | Etiquetas em 2 linhas, comentário em 3 ou 6; `Adicionar` nos vazios; painéis do Full HD revistos | `ddc6794` | capturas |
| R2-13 | Médio | `A` na biblioteca vazia abre o seletor de pasta | `ddc6794` | capturas |
| R2-14 | Médio | Tela de baixo reflui ao lado das folhas; Sobre quebra linhas | `7a352e9` | capturas 1280 e 1920 |
| R2-15 | Médio | Painel atualiza quando a onda entra no cache; miniatura mostra o trecho tocado | `ddc6794` | capturas |
| R2-16 | Baixo | Hz e unidade menores; colunas de frequência mais estreitas | `af15cce` | capturas |
| R2-17 | Baixo | Título `Player`; ícone de parado no fim | `9439517` | capturas |
| R2-18 | Baixo | Descrição do evento em Detalhes alinhada ao marcador. As duas listas seguem com código próprio: medidas e interação diferem, unificar não muda o que se vê | `f1a2054` | capturas |
| R2-19 | Baixo | Legenda de L/R/SELECT, segurar X apaga tudo, `Sem sugestões`. SINPO já mostrava A e B no rodapé | `f1a2054` | capturas |
| R2-20 | Baixo | Assistente diz o que faz e a etapa; ao expirar, avisa onde ajustar | `f1a2054` | capturas |
| R2-21 | Baixo | Linha 2 com data, modo, banda e partes; `+` na ativa; Y Anotar; filtro "Só com várias partes"; rodapé de total removido | `f1a2054`, `0774c07` | `test_query`; capturas |
| R2-22 | Baixo | `X` desfaz "Limpar", linha Limpar tudo, seletor abre no marcado, contagem igual em todo lugar | `f1a2054`, `d03be7a` | capturas; aparelho |
| R2-23 | Baixo | Desfazer de um nível, inclusive do `Y` | `f1a2054` | capturas |
| R2-24 | Baixo | Nomes de banda em pt-BR (CSV mantém o bruto); `Usados recentemente` e `Todos (A-Z)`; data sem o ano corrente na lista | `f1a2054` | `test_format`; capturas |
| R2-25 | Baixo | `Sem anotações.` com o glifo do botão vigente | `ddc6794` | capturas |

### Verificação geral

- Testes no PC: 21 de 21, também com ASan/UBSan. Cross aarch64 e `check-binary.sh`: GLIBC_2.27.
- RG35XX H, dados sintéticos, por `RADIOLOG_SCRIPT`: biblioteca, player (busca segurada, eventos, menu), detalhes, anotações, seletor, teclado (segurar `X`), filtros, menu, sessões e partes. O teste achou que "Limpar tudo" pelo segundo `X` não era desfeito; corrigido e repetido no aparelho.
- CPU e memória sem diferença em relação à versão anterior (`../benchmarks.md`).
- Full HD e Wide só foram conferidos no PC; R36S, X55 e Air X não foram testados.
