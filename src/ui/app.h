#pragma once

#include <string>

// Interno: monta os servicos e roda o laco da UI.

namespace radiolog {

struct AppOptions {
    int width = 0, height = 0;          // 0 = tela cheia
    std::string executableDir;
    std::string recordingsFolder;       // RADIOLOG_RECORDINGS_DIR; "" = dos ajustes
};

int runApp(const AppOptions& options);

}
