#pragma once

// Apoio aos testes do catalogo (WP1): pastas temporarias e sidecars sinteticos.

#include "core/fs_util.h"

#include <json.hpp>

#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <ftw.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace wp1 {

struct TempDir {
    std::string path;
    TempDir() {
        char name[] = "/tmp/radiolog-wp1-XXXXXX";
        path = ::mkdtemp(name) ? name : "";
    }
    ~TempDir() {
        if (path.empty()) { return; }
        ::nftw(path.c_str(), [](const char* p, const struct stat*, int, struct FTW*) { return ::remove(p); }, 16, FTW_DEPTH | FTW_PHYS);
    }
    std::string file(const std::string& name) const { return path + "/" + name; }
};

// Escrita direta, sem fsync: milhares de arquivos nos testes.
inline void put(const std::string& path, const std::string& bytes) {
    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) { std::abort(); }
    if (std::fwrite(bytes.data(), 1, bytes.size(), file) != bytes.size()) { std::abort(); }
    std::fclose(file);
}

// Como o SDR++: temporario + rename (o inode muda).
inline void replaceFile(const std::string& path, const std::string& bytes) {
    put(path + ".tmp", bytes);
    if (std::rename((path + ".tmp").c_str(), path.c_str()) != 0) { std::abort(); }
}

inline std::string get(const std::string& path) {
    return radiolog::readFile(path, 64u << 20).value_or("");
}

inline void copyFolder(const std::string& from, const std::string& to) {
    DIR* directory = ::opendir(from.c_str());
    if (!directory) { std::abort(); }
    while (struct dirent* item = ::readdir(directory)) {
        std::string name = item->d_name;
        if (name == "." || name == "..") { continue; }
        put(to + "/" + name, get(from + "/" + name));
    }
    ::closedir(directory);
}

inline void setAge(const std::string& path, int seconds) {
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    now.tv_sec -= seconds;
    timespec times[2] = { now, now };
    ::utimensat(AT_FDCWD, path.c_str(), times, 0);
}

inline std::string uuid(int n) {
    char out[64];
    std::snprintf(out, sizeof(out), "00000000-0000-4000-8000-%012d", n);
    return out;
}

// Sidecar minimo valido para "<stem>.json" com audio "<stem>.wav" de "size" bytes.
inline nlohmann::json sidecar(const std::string& stem, int id, size_t size = 4) {
    return { { "schema", "sdrpp-handheld.recording" }, { "schema_version", "1.0" }, { "recording_id", uuid(id) },
        { "session_id", uuid(900000 + id) }, { "part", 1 }, { "state", "complete" },
        { "finalization", { { "finalized", true }, { "reason", "user" }, { "recovered", false } } },
        { "audio_file", stem + ".wav" }, { "metadata_file", stem + ".json" }, { "size_bytes", size },
        { "time", { { "start_utc", "2026-01-10T12:00:00.000Z" }, { "utc_offset_minutes", -180 }, { "duration_s", 3.0 } } },
        { "audio", { { "format", "WAV" } } }, { "events", nlohmann::json::array() }, { "events_truncated", false },
        { "rf", { { "tuned_frequency_hz", 99700000 }, { "mode", "WFM" }, { "band", "FM Broadcast" } } } };
}

inline void addRecording(const std::string& folder, const std::string& stem, const nlohmann::json& document) {
    put(folder + "/" + stem + ".wav", "RIFF");
    put(folder + "/" + stem + ".json", document.dump(2) + "\n");
}

}
