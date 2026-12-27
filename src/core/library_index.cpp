#include "core/library_index.h"
#include "core/fs_util.h"

#include <json.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>

// Aqui o POSIX e direto: o protocolo D7 depende do descritor do arquivo antigo.

namespace radiolog {

using nlohmann::json;

namespace {

    constexpr size_t MAX_INDEX_BYTES = 64u << 20;
    constexpr const char* TEMPORARY_SUFFIX = ".radiolog.tmp";
    constexpr auto SECOND_LOOK = std::chrono::milliseconds(500);

    struct Descriptor {
        int fd;
        explicit Descriptor(int value) : fd(value) {}
        ~Descriptor() {
            if (fd >= 0) { ::close(fd); }
        }
        Descriptor(const Descriptor&) = delete;
        Descriptor& operator=(const Descriptor&) = delete;
    };

    // Acrescenta a "out" tudo o que houver a partir de "from".
    bool readFrom(int fd, uint64_t from, std::string& out) {
        char buffer[16384];
        for (;;) {
            ssize_t got = ::pread(fd, buffer, sizeof(buffer), (off_t)from);
            if (got < 0 && errno == EINTR) { continue; }
            if (got < 0 || out.size() + (size_t)got > MAX_INDEX_BYTES) { return false; }
            if (got == 0) { return true; }
            out.append(buffer, (size_t)got);
            from += (uint64_t)got;
        }
    }

    bool writeAll(int fd, const std::string& bytes) {
        size_t done = 0;
        while (done < bytes.size()) {
            ssize_t written = ::write(fd, bytes.data() + done, bytes.size() - done);
            if (written < 0 && errno == EINTR) { continue; }
            if (written <= 0) { return false; }
            done += (size_t)written;
        }
        return true;
    }

    // O texto do campo, ou "" se ausente ou de outro tipo.
    std::string stringField(const json& object, const char* key) {
        auto it = object.find(key);
        return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
    }

    // Copia byte a byte, menos as linhas da gravacao; devolve quantas saíram.
    int filterLines(const std::string& content, const IndexEntry& entry, std::string& out) {
        int removed = 0;
        out.reserve(content.size());
        for (size_t at = 0; at < content.size();) {
            size_t end = content.find('\n', at);
            size_t next = end == std::string::npos ? content.size() : end + 1;
            json line = json::parse(content.begin() + at, content.begin() + next, nullptr, false);
            if (line.is_object() && stringField(line, "recording_id") == entry.recordingId
                && stringField(line, "metadata_file") == entry.metadataFile) {
                ++removed;
            }
            else {
                out.append(content, at, next - at);
            }
            at = next;
        }
        return removed;
    }

    // Anexa ao indice atual o que o SDR++ escreveu no arquivo antigo.
    bool appendTail(const std::string& path, std::string tail, bool wasTerminated) {
        Descriptor out(::open(path.c_str(), O_RDWR | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644));
        if (out.fd < 0) { return false; }
        struct stat info;
        char last = '\n';
        if (::fstat(out.fd, &info) == 0 && info.st_size > 0 && ::pread(out.fd, &last, 1, info.st_size - 1) != 1) { last = '\n'; }
        // Se o original terminava no meio de uma linha, a cauda e a continuacao dela.
        if (last != '\n' && wasTerminated && tail[0] != '\n') { tail.insert(0, 1, '\n'); }
        return writeAll(out.fd, tail) && ::fsync(out.fd) == 0;
    }

    enum class Replace { Done, Changed, Failed };

    // Passos 3 a 6 do D7: "content" e o que havia no descritor antigo.
    Replace replaceIndex(const std::string& folder, const std::string& path, const std::string& temporary, int old,
        const struct stat& info, const std::string& content, const std::string& next) {
        {
            // Resto de uma queda, ou um link plantado: removido (nunca seguido).
            if (::unlink(temporary.c_str()) != 0 && errno != ENOENT) { return Replace::Failed; }
            Descriptor out(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644));
            if (out.fd < 0) { return Replace::Failed; }
            // FAT e exFAT nao tem permissoes; a falha nao importa.
            if (::fchmod(out.fd, info.st_mode & 0777) != 0) { errno = 0; }
            if (!writeAll(out.fd, next) || ::fsync(out.fd) != 0) {
                ::unlink(temporary.c_str());
                return Replace::Failed;
            }
        }
        struct stat now;
        if (::stat(path.c_str(), &now) != 0 || now.st_ino != info.st_ino || (uint64_t)now.st_size != content.size()) {
            ::unlink(temporary.c_str());
            return Replace::Changed;
        }
        if (::rename(temporary.c_str(), path.c_str()) != 0) {
            ::unlink(temporary.c_str());
            return Replace::Failed;
        }
        syncDirectory(folder);

        uint64_t seen = content.size();
        bool terminated = content.empty() || content.back() == '\n';
        for (int look = 0; look < 2; ++look) {
            if (look) { std::this_thread::sleep_for(SECOND_LOOK); }
            std::string tail;
            if (!readFrom(old, seen, tail) || tail.empty()) { continue; }
            // Falha ao anexar: faltara uma linha e o SDR++ refaz o indice.
            if (!appendTail(path, tail, terminated)) { return Replace::Failed; }
            seen += tail.size();
            terminated = tail.back() == '\n';
        }
        return Replace::Done;
    }

}

IndexReadResult readIndex(const std::string& folder) {
    IndexReadResult out;
    std::string path = joinPath(folder, INDEX_FILE);
    out.exists = statFile(path).has_value();
    Opt<std::string> content = readFile(path, MAX_INDEX_BYTES);
    if (!content) { return out; }
    std::unordered_map<std::string, size_t> byId;
    for (size_t at = 0; at < content->size();) {
        size_t end = content->find('\n', at);
        size_t stop = end == std::string::npos ? content->size() : end;
        size_t begin = at;
        at = stop + 1;
        if (content->find_first_not_of(" \t\r", begin) >= stop) { continue; }
        json line = json::parse(content->begin() + begin, content->begin() + stop, nullptr, false);
        std::string id = line.is_object() ? stringField(line, "recording_id") : std::string();
        if (id.empty()) {
            ++out.invalidLines;
            continue;
        }
        IndexEntry entry{ id, stringField(line, "metadata_file"), stringField(line, "audio_file") };
        auto found = byId.emplace(id, out.entries.size());
        if (found.second) { out.entries.push_back(std::move(entry)); }
        else { out.entries[found.first->second] = std::move(entry); }
    }
    return out;
}

IndexUpdate removeIndexEntry(const std::string& folder, const IndexEntry& entry, bool activeRecordingPresent) {
    if (entry.recordingId.empty()) { return IndexUpdate::NothingToDo; }
    if (activeRecordingPresent) { return IndexUpdate::Deferred; }
    std::string path = joinPath(folder, INDEX_FILE);
    std::string temporary = path + TEMPORARY_SUFFIX;

    for (int attempt = 0; attempt < 3; ++attempt) {
        Descriptor old(::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
        if (old.fd < 0) { return errno == ENOENT ? IndexUpdate::NothingToDo : IndexUpdate::Failed; }
        struct stat info;
        if (::fstat(old.fd, &info) != 0 || !S_ISREG(info.st_mode)) { return IndexUpdate::Failed; }
        std::string content, kept;
        if (!readFrom(old.fd, 0, content)) { return IndexUpdate::Failed; }
        if (filterLines(content, entry, kept) == 0) { return IndexUpdate::NothingToDo; }

        switch (replaceIndex(folder, path, temporary, old.fd, info, content, kept)) {
        case Replace::Changed: continue;
        case Replace::Failed: return IndexUpdate::Failed;
        case Replace::Done: return IndexUpdate::Updated;
        }
    }
    return IndexUpdate::Deferred;
}

namespace {

// O texto que o indice deve ter, segundo os JSON.
IndexUpdate buildIndexText(const std::string& folder, std::string& text) {
    DIR* directory = ::opendir(folder.c_str());
    if (!directory) { return IndexUpdate::Failed; }
    std::vector<std::string> names;
    while (struct dirent* item = ::readdir(directory)) {
        std::string name = item->d_name;
        if (name.size() >= 5 && name.compare(name.size() - 5, 5, ".json") == 0) { names.push_back(std::move(name)); }
    }
    ::closedir(directory);
    std::sort(names.begin(), names.end());

    // Como recordings.py: recording_id repetido vale o ultimo nome; ordem por inicio e id.
    std::map<std::string, std::pair<std::string, std::string>> entries; // id -> (inicio, linha)
    for (const std::string& name : names) {
        Opt<std::string> content = readFile(joinPath(folder, name));
        if (!content) { continue; }
        json document = json::parse(*content, nullptr, false);
        if (!document.is_object() || stringField(document, "schema") != "sdrpp-handheld.recording") { continue; }
        if (stringField(document, "state") == "recording") { return IndexUpdate::Deferred; }

        auto get = [](const json& object, const char* key) {
            if (!object.is_object()) { return json(); }
            auto it = object.find(key);
            return it == object.end() ? json() : *it;
        };
        json entry;
        for (const char* key : { "schema_version", "recording_id", "session_id", "part", "audio_file",
                 "metadata_file", "state", "size_bytes" }) {
            entry[key] = get(document, key);
        }
        entry["start_utc"] = get(get(document, "time"), "start_utc");
        entry["duration_s"] = get(get(document, "time"), "duration_s");
        entry["format"] = get(get(document, "audio"), "format");
        entry["frequency_hz"] = get(get(document, "rf"), "tuned_frequency_hz");
        entry["mode"] = get(get(document, "rf"), "mode");
        entry["station"] = get(get(document, "station"), "name");
        entries[stringField(document, "recording_id")] = { stringField(entry, "start_utc"),
            entry.dump(-1, ' ', false, json::error_handler_t::replace) + "\n" };
    }

    std::vector<std::pair<std::pair<std::string, std::string>, const std::string*>> ordered;
    for (const auto& pair : entries) { ordered.push_back({ { pair.second.first, pair.first }, &pair.second.second }); }
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& line : ordered) { text += *line.second; }
    return IndexUpdate::Updated;
}

}

IndexUpdate rebuildIndex(const std::string& folder) {
    std::string path = joinPath(folder, INDEX_FILE);
    std::string temporary = path + TEMPORARY_SUFFIX;
    for (int attempt = 0; attempt < 3; ++attempt) {
        // Antes de ler os JSON: o que o SDR++ anexar depois disso e percebido.
        Descriptor old(::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
        if (old.fd < 0 && errno != ENOENT) { return IndexUpdate::Failed; }
        struct stat info {};
        std::string content, text;
        if (old.fd >= 0 && (::fstat(old.fd, &info) != 0 || !S_ISREG(info.st_mode) || !readFrom(old.fd, 0, content))) {
            return IndexUpdate::Failed;
        }
        IndexUpdate built = buildIndexText(folder, text);
        if (built != IndexUpdate::Updated) { return built; }
        if (old.fd < 0) { return writeFileAtomic(path, text) ? IndexUpdate::Updated : IndexUpdate::Failed; }
        if (content == text) { return IndexUpdate::NothingToDo; }
        switch (replaceIndex(folder, path, temporary, old.fd, info, content, text)) {
        case Replace::Changed: continue;
        case Replace::Failed: return IndexUpdate::Failed;
        case Replace::Done: return IndexUpdate::Updated;
        }
    }
    return IndexUpdate::Deferred;
}

}
