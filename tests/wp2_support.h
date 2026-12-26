#pragma once

// Apoio dos testes do WP2: pasta temporaria e gravacoes sinteticas.

#include "core/fs_util.h"
#include "core/metadata.h"

#include <json.hpp>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace wp2 {

using nlohmann::json;

inline void removeTree(const std::string& path) {
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) { return; }
    if (S_ISDIR(info.st_mode)) {
        if (DIR* directory = ::opendir(path.c_str())) {
            while (dirent* entry = ::readdir(directory)) {
                std::string name = entry->d_name;
                if (name != "." && name != "..") { removeTree(path + "/" + name); }
            }
            ::closedir(directory);
        }
        ::rmdir(path.c_str());
    }
    else { ::unlink(path.c_str()); }
}

struct TempDir {
    std::string path;
    TempDir() {
        char name[] = "/tmp/rl-wp2-test-XXXXXX";
        path = ::mkdtemp(name);
    }
    ~TempDir() { removeTree(path); }
    std::string file(const std::string& name) const { return path + "/" + name; }
};

inline void write(const std::string& path, const std::string& bytes) {
    std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

inline void append(const std::string& path, const std::string& bytes) {
    std::ofstream(path, std::ios::binary | std::ios::app) << bytes;
}

inline std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

inline bool exists(const std::string& path) {
    struct stat info;
    return ::lstat(path.c_str(), &info) == 0;
}

// Nome -> conteudo de tudo na pasta: prova que nada alem do pedido mudou.
inline std::map<std::string, std::string> snapshot(const std::string& folder) {
    std::map<std::string, std::string> out;
    if (DIR* directory = ::opendir(folder.c_str())) {
        while (dirent* entry = ::readdir(directory)) {
            std::string name = entry->d_name;
            if (name != "." && name != "..") { out[name] = read(folder + "/" + name); }
        }
        ::closedir(directory);
    }
    return out;
}

inline void setAge(const std::string& path, int seconds) {
    timespec times[2] = {};
    times[0].tv_sec = times[1].tv_sec = ::time(nullptr) - seconds;
    ::utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW);
}

inline json sidecar(const std::string& stem, const std::string& id) {
    return { { "schema", "sdrpp-handheld.recording" }, { "schema_version", "1.0" }, { "recording_id", id },
        { "session_id", "sessao-" + id }, { "part", 1 }, { "state", "complete" },
        { "finalization", { { "reason", "user" }, { "finalized", true }, { "recovered", false } } },
        { "audio_file", stem + ".wav" }, { "metadata_file", stem + ".json" }, { "size_bytes", 100 },
        { "time", { { "start_utc", "2026-12-26T17:44:11.522Z" }, { "end_utc", nullptr }, { "duration_s", 12.5 },
                      { "utc_offset_minutes", -180 } } },
        { "audio", { { "format", "WAV" }, { "sample_rate_hz", 48000 }, { "channels", 1 } } },
        { "rf", { { "tuned_frequency_hz", 7355000 }, { "band", "NO BAND" }, { "mode", "AM" } } }, { "events", json::array() },
        { "events_truncated", false } };
}

inline std::string indexLine(const std::string& stem, const std::string& id) {
    return json({ { "recording_id", id }, { "metadata_file", stem + ".json" }, { "audio_file", stem + ".wav" } }).dump() + "\n";
}

// JSON + WAV antigo + linha no indice.
inline radiolog::RecordingSummary record(const std::string& folder, const std::string& stem, const std::string& id,
    bool indexed = true) {
    std::string text = sidecar(stem, id).dump(2) + "\n";
    write(folder + "/" + stem + ".json", text);
    write(folder + "/" + stem + ".wav", std::string(100, 'a'));
    setAge(folder + "/" + stem + ".wav", 3600);
    if (indexed) { append(folder + "/recordings.jsonl", indexLine(stem, id)); }
    radiolog::RecordingSummary item;
    radiolog::parseSummary(text, stem + ".json", item);
    item.audioFile = stem + ".wav";
    item.audioBytes = 100;
    return item;
}

// Limita o tamanho de arquivo: escrita parcial seguida de erro, como disco cheio.
struct DiskFull {
    rlimit before {};
    explicit DiskFull(rlim_t bytes) {
        std::signal(SIGXFSZ, SIG_IGN);
        ::getrlimit(RLIMIT_FSIZE, &before);
        rlimit limit = before;
        limit.rlim_cur = bytes;
        ::setrlimit(RLIMIT_FSIZE, &limit);
    }
    ~DiskFull() { ::setrlimit(RLIMIT_FSIZE, &before); }
};

}
