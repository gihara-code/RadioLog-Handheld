# RadioLog Handheld: regras para agentes

App C++17 (SDL2, GLES 3, ImGui) para ROCKNIX aarch64 que cataloga, toca e anota gravações do SDR++ Handheld. UI e documentação de uso em pt-BR.

## Onde está cada coisa

| Assunto | Arquivo |
|---|---|
| Requisitos | `docs/requirements.md` |
| Módulos, threads, caminhos, pacotes de trabalho | `docs/architecture.md` |
| Contratos e convenções | `docs/interfaces.md` e `src/**/*.h` |
| Motivos, protocolo do JSONL, exclusão, divergências do schema | `docs/decisions.md` |
| Visual, controles por tela, textos | `docs/design-system.md` |
| Aparelho e toolchain | `docs/device-testing.md` |
| Estado e relatório da versão | `docs/project-status.md`, `docs/RELEASE-v0.1.0.md` |

Leia só o que o seu pacote precisa.

## Regras

1. Edite apenas os arquivos do seu pacote (`docs/architecture.md`, seção 14). Header público muda só pelo orquestrador.
2. `src/core`, `src/audio` e `src/platform/input*` não incluem SDL nem ImGui.
3. O repositório do SDR++ Handheld e as gravações reais são somente leitura. Teste destrutivo só em cópia ou pasta temporária.
4. Nunca reescreva os JSON do SDR++. `recordings.jsonl` só muda por `core/library_index.h`.
5. `null` nunca vira valor. dBFS nunca vira dBm. Estimativa nunca é apresentada como medição.
6. Thread principal não lê disco; callback de áudio não bloqueia, aloca nem registra log.
7. Nada de rede, telemetria, IP, nome pessoal, senha ou número de série no repositório. Aparelho: variável `RADIOLOG_DEVICE`.
8. No ROCKNIX, nunca use o comando `paste`.
9. Sem `-mcpu`/`-march` além de `armv8-a`. Arquivos com fim de linha LF.
10. Todo comportamento novo do núcleo tem teste em `tests/test_<módulo>.cpp`. Commit só quando o orquestrador pedir.

## Comandos (WSL ou Linux)

```sh
cmake -S . -B build-host -G Ninja -DRADIOLOG_BUILD_APP=OFF && cmake --build build-host && ctest --test-dir build-host --output-on-failure
cmake -S . -B build-san -G Ninja -DRADIOLOG_BUILD_APP=OFF -DRADIOLOG_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build-device -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-rocknix.cmake -DRADIOLOG_BUILD_TESTS=OFF
```

Do Windows: `wsl -d Ubuntu -- bash <script>`; no Git Bash, com `MSYS_NO_PATHCONV=1`.
