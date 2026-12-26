# Código de terceiros (fixado)

Copiado para o repositório sem alterações, só os arquivos listados, com o texto da licença ao lado (WP0). As licenças abaixo devem ser conferidas no arquivo baixado.

| Pasta | Projeto | Versão | Arquivos | Licença |
|---|---|---|---|---|
| `nlohmann/` | nlohmann/json | v3.12.0 | `json.hpp` (cabeçalho único) | MIT |
| `dr_libs/` | mackron/dr_libs | commit `dfbebc36e7a17a0f9511798c1bd77d96f0e74413` | `dr_wav.h` (0.14.7), `dr_mp3.h` (0.7.5), `dr_flac.h` (0.13.5) | domínio público ou MIT-0 |
| `sonic/` | waywardgeek/sonic | commit `b93885dcb70aae50c6f76b0fe4e0868f029a077e` | `sonic.c`, `sonic.h` | Apache-2.0 |
| `imgui/` | ocornut/imgui | v1.92.9b | núcleo + `backends/imgui_impl_{sdl2,opengl3}.*`, `imgui_impl_opengl3_loader.h` | MIT |
| `stb/` | nothings/stb | fixar o commit ao baixar | `stb_image_write.h` (capturas) | domínio público ou MIT |
| `doctest/` | doctest/doctest | v2.5.3 | `doctest.h` (só testes) | MIT |

As versões dos três `dr_*` constam como ainda não lançadas nesse commit: por isso o commit, e não a versão, é a referência.

Fora desta pasta: SDL2 (zlib) e OpenGL ES vêm do sistema; a fonte vai em `res/fonts/` com a sua licença.
