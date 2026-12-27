# Instalação

O pacote `radiolog-<versão>-aarch64.tar.gz` não instala nada no sistema: usa o SDL2 e o OpenGL ES do ROCKNIX e não precisa de PortMaster nem de gptokeyb.

```text
radiolog-<versão>-aarch64/
  RadioLog.sh        entrada do menu Ports
  radiolog/          programa, fonte de letra, licenças, código-fonte (source/), install.sh, update.sh, uninstall.sh
```

## Copiando para o cartão

1. Extraia o pacote no computador.
2. Copie `RadioLog.sh` e a pasta `radiolog` para a pasta `ports` das ROMs (no aparelho: `/storage/roms/ports`).
3. No aparelho, atualize a lista de jogos ou reinicie. O app aparece em **Ports** como `RadioLog`.

## Pelo SSH

No aparelho, com o pacote já copiado para `/tmp`:

```sh
cd /tmp && tar -xzf radiolog-*-aarch64.tar.gz
bash radiolog-*-aarch64/radiolog/install.sh
```

`install.sh` confere a integridade do pacote (`SHA256SUMS`), recusa instalar com o app aberto e troca a pasta do programa de uma vez. `--prefix PASTA` muda o destino.

Do computador, `RADIOLOG_DEVICE=usuario@aparelho tools/deploy.sh` faz tudo (veja [build.md](build.md)).

## Atualização

Rode o `update.sh` (ou o `install.sh`) **do pacote novo**:

```sh
bash radiolog-*-aarch64/radiolog/update.sh
```

Só o programa é trocado. Anotações e ajustes continuam onde estão.

## Onde ficam os arquivos

| O quê | Caminho |
|---|---|
| Programa | `/storage/roms/ports/radiolog/` e `/storage/roms/ports/RadioLog.sh` |
| Anotações e ajustes | `/storage/.config/radiolog/` |
| Cache e logs (pode apagar com o app fechado) | `/storage/.cache/radiolog/` |
| Gravações (do SDR++) | `/storage/roms/sdrpp-recordings` |

Para guardar uma cópia das suas anotações, copie a pasta `/storage/.config/radiolog/` com o app fechado.

## Remoção

```sh
bash /storage/roms/ports/radiolog/uninstall.sh           # mantém anotações e ajustes
bash /storage/roms/ports/radiolog/uninstall.sh --purge   # apaga também anotações, ajustes, cache e logs
```

`--purge` não tem volta. Ele é recusado se houver uma exclusão pendente e mostra em qual pasta: deixe a pasta disponível e abra o app uma vez. Se ela não existe mais, `--purge --discard-pending` esquece a pendência sem apagar nenhum arquivo dela (renomeie os `.rldel`, tirando o sufixo, para recuperar). Gravações e CSV exportados nunca são tocados.

Se uma atualização for interrompida e o app sumir do menu, rode o `install.sh` de novo: ele primeiro restaura a versão anterior (`radiolog.old`).

## Problemas

- **Não aparece no menu:** atualize a lista de jogos ou reinicie o aparelho.
- **Fecha logo ao abrir:** veja `/storage/.cache/radiolog/logs/radiolog.log` (as execuções anteriores ficam em `radiolog.log.1` a `.4`).
- **Abrir de novo não faz nada:** o app já está aberto; só uma instância roda por vez.
