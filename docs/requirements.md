# RadioLog Handheld: requisitos (v0.1.0)

Condensado da missão do usuário. É a referência para arquitetura, implementação e revisões.

## Produto
App nativo, offline, open source, independente (repo próprio em `C:\DEV\RadioLog-Handheld`) para catalogar, tocar, organizar e anotar gravações do **SDR++ Handheld 0.9** em portáteis ROCKNIX. Não controla o SDR. Só botões físicos (sem mouse/teclado/touch). UI e documentação de uso em português (Brasil).

## Referência (somente leitura, NUNCA modificar, nem git que altere a árvore)
`C:\DEV\SDRPlusPlus-Handheld` (branch `feature/handheld-controls-recording`, mesmo conteúdo que master em docs/tools/core):
`docs/recording-metadata.md`, `docs/recording-metadata.schema.json`, `tools/recordings/recordings.py`, `tools/cross-build/`.
Scripts de build que funcionaram no PC: `C:\DEV\SDRPlusPlus-Handheld-build` e sysroot em WSL Ubuntu `/opt/x55` (usar, não alterar; sysroot próprio em `/opt/radiolog`).

## Entrada
- Pasta padrão `/storage/roms/sdrpp-recordings`, selecionável na UI.
- Cada gravação: áudio WAV/MP3/FLAC + JSON de mesmo nome + linha em `recordings.jsonl` (se houver). Schema `sdrpp-handheld.recording` 1.0.
- JSON individual é a fonte da verdade; JSONL é cache reconstruível. Ignorar campos desconhecidos (1.x compatível). `null` = indisponível; nunca inventar valor. dBFS não calibrado nunca exibido como dBm.
- Mesmo `session_id` = partes de uma sessão, ordenadas por `part`. `incomplete` = aviso visual. `recording` = ativa: não alterar nem excluir.
- Áudio ausente, JSON corrompido, linha inválida: tratar sem travar. `callsign,country,language,service,transmission_type` podem ser null.
- O schema real manda; divergências com este texto são documentadas.

## Plataformas
Um único binário AArch64 (ARMv8-A, sem `-mcpu=native`, sem instruções que falhem no Cortex-A35), detecção de recursos em runtime. Referência MÍNIMA: R36S (RK3326, A35, 1 GB, 640x480). Também RG35XX H (H700, A53, 640x480; aparelho de teste, `$RADIOLOG_DEVICE` (usuário root, chave SSH já funciona), Powkiddy X55 (1280x720), Mangmi Air X (1920x1080). NEON quando compatível.

## UI
Uma interface responsiva: perfis Compact 640x480 (telas individuais), Wide 1280x720 (biblioteca+detalhes), Full HD 1920x1080 (multipainel). Automático, com ajuste manual. Tema escuro, alto contraste, frequência em destaque, foco claro, estados distintos para ativa/incompleta, ajuda contextual de botões, identidade consistente com SDR++ Handheld, nada de aparência padrão de biblioteca.
Telas: Biblioteca, Player, Detalhes, Anotações, Sessões, Filtros/ordenação, Configurações.
Controles: D-pad, A/B/X/Y, L1/R1, L2/R2, Start, Select, analógicos; convenções do SDR++ Handheld; repetição controlada; atalhos; remapeamento; perfis por aparelho (posições A/B X/Y diferem) como configuração.

## Funcionalidades
- Biblioteca: data/hora, frequência, banda, modo, emissora, duração, avaliação, estado. Ordenação, pesquisa, filtros (banda, modo, data, emissora, avaliação), visão individual e por sessão, milhares de itens (lista virtualizada), atualização incremental.
- Player: WAV/MP3/FLAC, play/pausa, avançar/retroceder, busca, velocidade, forma de onda (progressiva, em segundo plano, cache descartável invalidado se o arquivo mudar), posição/duração, marcadores de eventos pela `position_s` (ex. frequency_change, signal_lost, rds_change), reprodução sequencial das partes. Volume do sistema. Streaming (nunca carregar tudo). Áudio tem prioridade.
- Detalhes em seções: Gravação, Radiofrequência, Sinal, RDS, Receptor SDR, Equipamento, Antena, Localização, Eventos, Sessão. Separar metadados originais, anotações do usuário e indisponíveis; respeitar unidades/precisão.
- Anotações (armazenamento próprio, chave `recording_id`, nunca reescrever o JSON original): emissora, país, idioma, SINPO (S,I,N,P,O cada 1-5), avaliação 1-5, etiquetas, comentários. Seletores/valores anteriores/favoritos primeiro; teclado virtual só quando necessário. Sobrevivem a reboot, atualização, reconstrução de índice e movimentação do arquivo.
- Exportar CSV UTF-8 com cabeçalho dentro da pasta das gravações (escape correto, metadados + anotações, unidades preservadas, ausentes corretos).
- Excluir uma gravação (áudio+JSON): mostrar item e espaço liberado, duas confirmações, reverificar estado imediatamente antes, nunca ativa, falha parcial recuperável, atualizar índice no formato existente sem conflitar com o SDR++; preservar anotações (documentar o comportamento).

## Desempenho
Milhares de gravações; arquivos ~2 GB (offsets 64 bits); indexação em segundo plano; sem travar UI; caches limitados; sem polling agressivo; não redesenhar a 60 FPS quando parado; resoluções maiores sem custo desnecessário. Medir no hardware: RAM, CPU parado / WAV / MP3 / FLAC / forma de onda / indexação, tempo de inicialização e de carga de biblioteca grande, latência dos controles. Nunca apresentar estimativa como medição.

## Privacidade e segurança
100% offline, sem telemetria nem serviços externos. Nunca usar o comando `paste` no ROCKNIX. Sem dados pessoais em fixtures (sintéticos). Testes destrutivos só com cópias de teste. Gravações reais do usuário intocadas. Sem senhas nos arquivos. IPs da rede local não vão para commits (usar placeholder/variável `RADIOLOG_DEVICE`).

## Instalação
Totalmente independente; menu Ports; tela cheia; diretórios próprios; dados persistentes separados dos binários; scripts de instalar, atualizar, desinstalar (preserva dados do usuário salvo pedido explícito); dependências empacotadas junto em vez de instaladas no sistema. Automatizar compilar→testar→transferir→instalar→executar→coletar.

## Futuro (não implementar; só deixar pontos de extensão)
Bases EiBi/Aoki/HFCC, identificação de emissoras, estatísticas, relatórios de recepção/QSL, histórico.

## Testes exigidos
PC (sem GUI): JSON válido/corrompido/campos desconhecidos/nulos/1.x, JSONL corrompido/linhas inválidas/reconstrução, áudio ausente, sessões multi-parte/partes ausentes/ordem, incompletas, ativas, persistência de anotações, atualização incremental, CSV, falhas parciais, exclusão segura.
Aparelho: início pelo Ports, todos os controles, remapeamento, todas as telas, 3 formatos, pausa/busca/velocidade, forma de onda, marcadores, sequência de partes, indexar tocando, persistência após reboot, suspender/retomar, atualização, integridade dos originais.
UI: 640x480, 1280x720, 1920x1080 com capturas reais (legibilidade, contraste, cortes, sobreposição, foco).
