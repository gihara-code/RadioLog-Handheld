#include "ui/app.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace {

std::string executableDir() {
    char path[PATH_MAX];
    const ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
    if (length <= 0) { return "."; }
    const std::string full(path, (size_t)length);
    const size_t slash = full.rfind('/');
    return slash == std::string::npos ? "." : full.substr(0, slash);
}

}

// Variaveis: RADIOLOG_WINDOW=LxA, RADIOLOG_RECORDINGS_DIR, RADIOLOG_DATA_DIR,
// RADIOLOG_CACHE_DIR, RADIOLOG_SCRIPT. O log vai para stderr (o launcher grava).
int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--version") == 0) {
        std::printf("RadioLog %s\n", RADIOLOG_VERSION);
        return 0;
    }
    radiolog::AppOptions options;
    options.executableDir = executableDir();
    if (const char* size = std::getenv("RADIOLOG_WINDOW")) {
        if (std::sscanf(size, "%dx%d", &options.width, &options.height) != 2) {
            std::fprintf(stderr, "RADIOLOG_WINDOW invalida: %s\n", size);
            options.width = options.height = 0;
        }
    }
    if (const char* folder = std::getenv("RADIOLOG_RECORDINGS_DIR")) { options.recordingsFolder = folder; }
    return radiolog::runApp(options);
}
