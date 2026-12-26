# Compilação e testes

O build é feito em Linux ou WSL (testado com Ubuntu, clang/lld e cmake com Ninja).

## Dependências no PC

- `cmake`, `ninja-build`, `clang`, `lld`, `llvm`, `python3`
- para o app no PC e as capturas: `libsdl2-dev`, `libgles-dev`
- para o aarch64: sysroot Debian 10 em `/opt/radiolog/sysroot-buster` (receita em [device-testing.md](device-testing.md); outro caminho com `RADIOLOG_SYSROOT`)

O código de terceiros está em `third_party/`; nada é baixado durante o build.

## Scripts

| Comando | O que faz |
|---|---|
| `tools/build-host.sh` | núcleo, áudio e entrada no PC, com testes (`SANITIZE=1` para ASan/UBSan) |
| `tools/build-device.sh` | cross-build aarch64 e conferência do binário |
| `tools/package.sh` | build do aparelho e pacote em `dist/` (`--no-build` reaproveita o binário) |
| `tools/deploy.sh` | testa, compila, empacota, transfere e instala no aparelho |
| `tools/collect.sh` | traz logs e dados do sistema para `out/`; `--measure SEG` mede CPU e RAM do app aberto |
| `tools/ui-shots.sh` | captura as telas em 640x480, 1280x720 e 1920x1080 com dados sintéticos |

`tools/check-binary.sh` (chamado pelos builds) recusa dependências fora da lista, glibc acima de 2.28 e instruções posteriores ao ARMv8.0-A.

Do Windows: `wsl -d Ubuntu -- bash tools/package.sh`. O `deploy.sh` também roda no Git Bash (compila pelo WSL e usa o `ssh` do Windows).

## Aparelho

O alvo vem só da variável de ambiente; não grave endereços no repositório. O acesso é por chave SSH.

```sh
export RADIOLOG_DEVICE=usuario@aparelho
tools/deploy.sh --run
tools/collect.sh --measure 30
```

Para testar sem tocar na instalação real, use `--prefix /tmp/radiolog-teste` no `deploy.sh`. O prefixo muda só o programa: ao abrir o app de um prefixo de teste, defina também `RADIOLOG_DATA_DIR`, `RADIOLOG_CACHE_DIR` e `RADIOLOG_RECORDINGS_DIR` para cópias.

## Versão

A versão vem de `project(radiolog VERSION ...)` no `CMakeLists.txt` e vai para o nome do pacote e para `radiolog/VERSION`.
