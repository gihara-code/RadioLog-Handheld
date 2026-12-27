#include "core/sdrpp_folder.h"

#include "core/fs_util.h"

#include <json.hpp>

#include <cstdlib>

namespace radiolog {

std::string sdrppPortsDir() {
    const char* dir = std::getenv("RADIOLOG_PORTS_DIR");
    return dir && *dir ? dir : "/storage/roms/ports";
}

std::string detectSdrppFolder(const std::string& portsDir, const std::string& fallback) {
    using nlohmann::json;
    std::string found = fallback;
    bool any = false;
    int64_t newest = 0;
    for (const std::string& name : listDirectories(portsDir)) {
        if (name.rfind("sdrpp", 0) != 0) { continue; }
        const std::string path = joinPath(joinPath(joinPath(portsDir, name), "conf"), "config.json");
        const Opt<FileStat> info = statFile(path);
        if (!info || !info->regular || (any && info->mtimeNs <= newest)) { continue; }
        const Opt<std::string> bytes = readFile(path, 4u << 20);
        if (!bytes) { continue; }
        const json config = json::parse(*bytes, nullptr, false);
        if (!config.is_object()) { continue; }
        std::string folder;
        const auto recording = config.find("handheldRecording");
        if (recording != config.end() && recording->is_object()) {
            const auto directory = recording->find("directory");
            if (directory != recording->end() && directory->is_string()) { folder = directory->get<std::string>(); }
        }
        const bool usable = !folder.empty() && folder[0] == '/' && folder.find('\0') == std::string::npos;
        found = usable ? folder : fallback;
        newest = info->mtimeNs;
        any = true;
    }
    return found;
}

}
