#include "core/annotations.h"

#include "core/format.h"
#include "core/fs_util.h"

#include <json.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace radiolog {

bool Annotation::empty() const {
    for (const auto& value : sinpo) {
        if (value) { return false; }
    }
    return !station && !country && !language && !rating && tags.empty() && !comments;
}

namespace {

    using nlohmann::json;

    constexpr size_t MAX_FILE_BYTES = 256u << 20;
    const char* const FIELD_NAMES[] = { "station", "country", "language", "tag" };

    std::string dumpLine(const json& document) {
        return document.dump(-1, ' ', false, json::error_handler_t::replace);
    }

    // Remove espacos nas pontas e troca UTF-8 invalido, para memoria = disco.
    std::string clean(const std::string& text) {
        const char* spaces = " \t\r\n\f\v";
        size_t first = text.find_first_not_of(spaces);
        if (first == std::string::npos) { return {}; }
        std::string trimmed = text.substr(first, text.find_last_not_of(spaces) - first + 1);
        return json::parse(dumpLine(json(trimmed))).get<std::string>();
    }

    Opt<std::string> cleanOpt(const Opt<std::string>& text) {
        if (!text) { return std::nullopt; }
        std::string value = clean(*text);
        return value.empty() ? Opt<std::string>() : Opt<std::string>(value);
    }

    std::vector<std::string> cleanTags(const std::vector<std::string>& tags) {
        std::vector<std::string> out;
        std::set<std::string> seen;
        for (const auto& tag : tags) {
            std::string value = clean(tag);
            if (!value.empty() && seen.insert(value).second) { out.push_back(value); }
        }
        return out;
    }

    struct Record {
        Annotation annotation;
        json raw = json::object();      // campos desconhecidos sobrevivem aqui
        uint64_t seq = 0;               // ordem da ultima alteracao
        std::string line;               // texto a manter na compactacao
    };

    struct Favorite {
        bool on = false;
        uint64_t seq = 0;
        std::string line;
    };

    using FavoriteKey = std::pair<int, std::string>;

    struct State {
        std::map<std::string, Record> records;
        std::map<FavoriteKey, Favorite> favorites;
        std::vector<std::string> opaque;    // linhas de versoes futuras
        std::vector<std::string> bad;       // vao para annotations.rejected.jsonl
        size_t lines = 0;
        uint64_t seq = 0;
    };

    json serialize(const Record& record) {
        const Annotation& a = record.annotation;
        json out = record.raw;
        if (!out.contains("v")) { out["v"] = 1; }
        out["recording_id"] = a.recordingId;
        auto text = [&](const char* key, const Opt<std::string>& value) {
            if (value) { out[key] = *value; }
            else { out.erase(key); }
        };
        text("station", a.station);
        text("country", a.country);
        text("language", a.language);
        text("comments", a.comments);
        if (std::any_of(a.sinpo.begin(), a.sinpo.end(), [](const Opt<int>& v) { return v.has_value(); })) {
            json sinpo = json::array();
            for (const auto& value : a.sinpo) { sinpo.push_back(value ? json(*value) : json()); }
            out["sinpo"] = sinpo;
        }
        else { out.erase("sinpo"); }
        if (a.rating) { out["rating"] = *a.rating; }
        else { out.erase("rating"); }
        if (!a.tags.empty()) { out["tags"] = a.tags; }
        else { out.erase("tags"); }
        out["updated_utc_ms"] = a.updatedUtcMs;
        if (a.deletedUtcMs) {
            json deleted = { { "utc_ms", *a.deletedUtcMs } };
            if (a.deletedAudioFile) { deleted["audio_file"] = *a.deletedAudioFile; }
            if (a.deletedStartUtcMs) { deleted["start_utc_ms"] = *a.deletedStartUtcMs; }
            if (a.deletedFrequencyHz) { deleted["frequency_hz"] = *a.deletedFrequencyHz; }
            if (a.deletedMode) { deleted["mode"] = *a.deletedMode; }
            out["deleted"] = deleted;
        }
        else { out.erase("deleted"); }
        return out;
    }

    // false se algum campo conhecido tinha tipo ou faixa invalidos.
    bool deserialize(const json& in, Annotation& a) {
        bool good = true;
        auto present = [&](const json& object, const char* key) -> const json* {
            auto it = object.find(key);
            return it == object.end() || it->is_null() ? nullptr : &*it;
        };
        auto text = [&](const json& object, const char* key, Opt<std::string>& out) {
            const json* value = present(object, key);
            if (!value) { return; }
            if (value->is_string()) { out = cleanOpt(value->get<std::string>()); }
            else { good = false; }
        };
        auto score = [&](const json& value, Opt<int>& out) {
            if (value.is_null()) { return; }
            if (value.is_number_integer() && value.get<int64_t>() >= 1 && value.get<int64_t>() <= 5) { out = value.get<int>(); }
            else { good = false; }
        };
        text(in, "station", a.station);
        text(in, "country", a.country);
        text(in, "language", a.language);
        text(in, "comments", a.comments);
        if (const json* sinpo = present(in, "sinpo")) {
            if (sinpo->is_array() && sinpo->size() == 5) {
                for (size_t i = 0; i < 5; ++i) { score((*sinpo)[i], a.sinpo[i]); }
            }
            else { good = false; }
        }
        if (const json* rating = present(in, "rating")) { score(*rating, a.rating); }
        if (const json* tags = present(in, "tags")) {
            std::vector<std::string> values;
            if (tags->is_array()) {
                for (const auto& tag : *tags) {
                    if (tag.is_string()) { values.push_back(tag.get<std::string>()); }
                    else { good = false; }
                }
            }
            else { good = false; }
            a.tags = cleanTags(values);
        }
        if (const json* updated = present(in, "updated_utc_ms")) {
            if (updated->is_number_integer()) { a.updatedUtcMs = updated->get<int64_t>(); }
            else { good = false; }
        }
        if (const json* deleted = present(in, "deleted")) {
            const json* at = deleted->is_object() ? present(*deleted, "utc_ms") : nullptr;
            if (at && at->is_number_integer()) {
                a.deletedUtcMs = at->get<int64_t>();
                text(*deleted, "audio_file", a.deletedAudioFile);
                text(*deleted, "mode", a.deletedMode);
                const json* start = present(*deleted, "start_utc_ms");
                if (start && start->is_number_integer()) { a.deletedStartUtcMs = start->get<int64_t>(); }
                const json* frequency = present(*deleted, "frequency_hz");
                if (frequency && frequency->is_number()) { a.deletedFrequencyHz = frequency->get<double>(); }
            }
            else { good = false; }
        }
        return good;
    }

    void parseLine(const std::string& line, State& state) {
        ++state.lines;
        json document = json::parse(line, nullptr, false);
        if (!document.is_object()) {
            state.bad.push_back(line);
            return;
        }
        uint64_t seq = ++state.seq;
        auto favorite = document.find("favorite");
        if (favorite != document.end()) {
            std::string field, value;
            if (favorite->is_object()) {
                auto f = favorite->find("field");
                auto v = favorite->find("value");
                if (f != favorite->end() && f->is_string()) { field = f->get<std::string>(); }
                if (v != favorite->end() && v->is_string()) { value = v->get<std::string>(); }
            }
            auto on = document.find("on");
            for (int i = 0; i < 4; ++i) {
                if (field == FIELD_NAMES[i] && !value.empty() && on != document.end() && on->is_boolean()) {
                    state.favorites[{ i, value }] = { on->get<bool>(), seq, line };
                    return;
                }
            }
            state.opaque.push_back(line);
            return;
        }
        auto id = document.find("recording_id");
        if (id == document.end()) {
            state.opaque.push_back(line);
            return;
        }
        if (!id->is_string() || id->get<std::string>().empty()) {
            state.bad.push_back(line);
            return;
        }
        Record record;
        record.annotation.recordingId = id->get<std::string>();
        record.raw = document;
        record.seq = seq;
        record.line = line;
        if (!deserialize(document, record.annotation)) {
            state.bad.push_back(line);
            record.line = dumpLine(serialize(record));
        }
        std::string key = record.annotation.recordingId;
        state.records[key] = std::move(record);
    }

    State parse(const std::string& bytes) {
        State state;
        size_t start = 0;
        while (start < bytes.size()) {
            size_t end = bytes.find('\n', start);
            if (end == std::string::npos) { end = bytes.size(); }
            std::string line = bytes.substr(start, end - start);
            start = end + 1;
            if (!line.empty() && line.back() == '\r') { line.pop_back(); }
            if (!line.empty()) { parseLine(line, state); }
        }
        return state;
    }

    // Registro sem nada do usuario e sem campo desconhecido nao precisa ficar.
    bool worthKeeping(const Record& record) {
        if (!record.annotation.empty()) { return true; }
        for (const auto& item : record.raw.items()) {
            const std::string& key = item.key();
            if (key != "v" && key != "recording_id" && key != "station" && key != "country" && key != "language"
                && key != "comments" && key != "sinpo" && key != "rating" && key != "tags" && key != "updated_utc_ms"
                && key != "deleted") {
                return true;
            }
        }
        return false;
    }

    bool writeAll(int fd, const std::string& bytes) {
        size_t done = 0;
        while (done < bytes.size()) {
            ssize_t written = ::write(fd, bytes.data() + done, bytes.size() - done);
            if (written < 0 && errno == EINTR) { continue; }
            if (written <= 0) {
                if (written == 0) { errno = EIO; }
                return false;
            }
            done += (size_t)written;
        }
        return true;
    }

    // Anexa com fsync. Uma linha cortada antes nao engole a primeira nova.
    Status appendDurable(const std::string& directory, const std::string& path, const std::string& text) {
        auto failure = [&](int error) {
            return Status::failure("Não foi possível gravar " + path + ": " + std::strerror(error));
        };
        int fd = ::open(path.c_str(), O_RDWR | O_APPEND | O_CREAT | O_CLOEXEC | O_NONBLOCK, 0644);
        if (fd < 0) { return failure(errno); }
        struct stat info;
        if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
            ::close(fd);
            return failure(EINVAL);
        }
        std::string bytes;
        char last = '\n';
        if (info.st_size > 0 && ::pread(fd, &last, 1, info.st_size - 1) != 1) {
            int error = errno;
            ::close(fd);
            return failure(error);
        }
        if (last != '\n') { bytes = "\n"; }
        bytes += text;
        bool ok = writeAll(fd, bytes) && ::fsync(fd) == 0;
        int error = errno;
        if (::close(fd) != 0 && ok) {
            ok = false;
            error = errno;
        }
        if (!ok) { return failure(error); }
        return info.st_size == 0 ? syncDirectory(directory) : Status::success();
    }

    int64_t nowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    }

}

struct AnnotationStore::Impl {
    std::string directory, path;
    mutable std::mutex mutex;           // memoria
    std::mutex io;                      // um flush por vez
    State state;
    std::vector<std::pair<std::string, std::string>> pending;   // chave, linha
    uint64_t generation = 0;
    bool loaded = false;
    bool loadFailed = false;

    // Com mutex tomado.
    void queue(const std::string& key, const std::string& line) {
        pending.erase(std::remove_if(pending.begin(), pending.end(),
                          [&](const std::pair<std::string, std::string>& p) { return p.first == key; }),
            pending.end());
        pending.emplace_back(key, line);
    }

    void touch(Record& record) {
        record.seq = ++state.seq;
        record.line = dumpLine(serialize(record));
        queue("r" + record.annotation.recordingId, record.line);
        ++generation;
    }

    // Le do disco, nao da memoria: o que esta no arquivo e o que vale.
    void compactIfNeeded() {
        Opt<std::string> bytes = readFile(path, MAX_FILE_BYTES);
        if (!bytes) { return; }
        State disk = parse(*bytes);
        std::vector<std::pair<uint64_t, const std::string*>> live;
        for (const auto& entry : disk.records) {
            if (worthKeeping(entry.second)) { live.emplace_back(entry.second.seq, &entry.second.line); }
        }
        for (const auto& entry : disk.favorites) {
            if (entry.second.on) { live.emplace_back(entry.second.seq, &entry.second.line); }
        }
        size_t kept = live.size() + disk.opaque.size();
        if (disk.lines <= kept || disk.lines - kept <= kept) { return; }
        std::sort(live.begin(), live.end());
        std::string out;
        for (const auto& line : disk.opaque) { out += line + "\n"; }
        for (const auto& entry : live) { out += *entry.second + "\n"; }

        if (!disk.bad.empty()) {
            std::string rejected;
            for (const auto& line : disk.bad) { rejected += line + "\n"; }
            if (!appendDurable(directory, joinPath(directory, "annotations.rejected.jsonl"), rejected)) { return; }
        }
        if (!writeFileAtomic(path + ".bak", *bytes)) { return; }
        (void)writeFileAtomic(path, out);
    }
};

AnnotationStore::AnnotationStore(std::string dataDir) : impl(new Impl) {
    impl->directory = dataDir;
    impl->path = joinPath(dataDir, "annotations.jsonl");
}

AnnotationStore::~AnnotationStore() = default;

Status AnnotationStore::load(int* invalidLines) {
    std::lock_guard<std::mutex> io(impl->io);
    if (invalidLines) { *invalidLines = 0; }
    errno = 0;
    bool missing = !statFile(impl->path) && errno == ENOENT;
    Opt<std::string> bytes = missing ? Opt<std::string>(std::string()) : readFile(impl->path, MAX_FILE_BYTES);
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (!bytes) {
        impl->loadFailed = true;
        return Status::failure("Não foi possível ler as anotações; nada será alterado");
    }
    impl->state = parse(*bytes);
    impl->pending.clear();
    impl->loaded = true;
    impl->loadFailed = false;
    ++impl->generation;
    if (invalidLines) { *invalidLines = (int)impl->state.bad.size(); }
    return Status::success();
}

Opt<Annotation> AnnotationStore::get(const std::string& recordingId) const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    auto it = impl->state.records.find(recordingId);
    if (it == impl->state.records.end()) { return std::nullopt; }
    if (it->second.annotation.empty()) { return std::nullopt; }
    return it->second.annotation;
}

Status AnnotationStore::put(const Annotation& annotation) {
    if (annotation.recordingId.empty()) { return Status::failure("Gravação sem identificador: não é possível anotar"); }
    auto outside = [](const Opt<int>& value) { return value && (*value < 1 || *value > 5); };
    if (outside(annotation.rating)) { return Status::failure("A avaliação vai de 1 a 5"); }
    if (std::any_of(annotation.sinpo.begin(), annotation.sinpo.end(), outside)) {
        return Status::failure("Cada item do SINPO vai de 1 a 5");
    }
    Annotation value = annotation;
    value.station = cleanOpt(value.station);
    value.country = cleanOpt(value.country);
    value.language = cleanOpt(value.language);
    value.comments = cleanOpt(value.comments);
    value.tags = cleanTags(value.tags);

    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->loadFailed) { return Status::failure("As anotações não puderam ser lidas; nada foi alterado"); }
    auto found = impl->state.records.find(value.recordingId);
    if (found == impl->state.records.end() && value.empty() && !value.deletedUtcMs) { return Status::success(); }
    Record& record = impl->state.records[value.recordingId];
    if (value.updatedUtcMs == 0 || value.updatedUtcMs == record.annotation.updatedUtcMs) { value.updatedUtcMs = nowMs(); }
    record.annotation = value;
    impl->touch(record);
    return Status::success();
}

Status AnnotationStore::flush() {
    std::lock_guard<std::mutex> io(impl->io);
    std::vector<std::pair<std::string, std::string>> batch;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        batch = impl->pending;
    }
    if (batch.empty()) { return Status::success(); }
    Status made = makeDirectories(impl->directory);
    if (!made) { return made; }
    std::string text;
    for (const auto& entry : batch) { text += entry.second + "\n"; }
    Status written = appendDurable(impl->directory, impl->path, text);
    if (!written) { return written; }
    bool mayCompact = false;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        // So sai o que foi gravado; um put() durante a escrita continua pendente.
        for (const auto& entry : batch) {
            auto it = std::find(impl->pending.begin(), impl->pending.end(), entry);
            if (it != impl->pending.end()) { impl->pending.erase(it); }
        }
        mayCompact = impl->loaded;
    }
    if (mayCompact) { impl->compactIfNeeded(); }
    return Status::success();
}

bool AnnotationStore::dirty() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    return !impl->pending.empty();
}

void AnnotationStore::markDeleted(const RecordingSummary& item, int64_t nowUtcMs) {
    std::lock_guard<std::mutex> lock(impl->mutex);
    auto it = impl->state.records.find(item.recordingId);
    if (it == impl->state.records.end() || it->second.annotation.empty()) { return; }
    Annotation& a = it->second.annotation;
    a.deletedUtcMs = nowUtcMs;
    a.deletedAudioFile = item.audioFile.empty() ? Opt<std::string>() : Opt<std::string>(item.audioFile);
    a.deletedStartUtcMs = item.startUtcMs;
    a.deletedFrequencyHz = item.frequencyHz;
    a.deletedMode = item.mode;
    impl->touch(it->second);
}

void AnnotationStore::reattach(const std::vector<std::string>& presentIds) {
    std::lock_guard<std::mutex> lock(impl->mutex);
    for (const auto& id : presentIds) {
        auto it = impl->state.records.find(id);
        if (it == impl->state.records.end() || !it->second.annotation.deletedUtcMs) { continue; }
        Annotation& a = it->second.annotation;
        a.deletedUtcMs.reset();
        a.deletedAudioFile.reset();
        a.deletedStartUtcMs.reset();
        a.deletedFrequencyHz.reset();
        a.deletedMode.reset();
        impl->touch(it->second);
    }
}

std::vector<Annotation> AnnotationStore::deletedOnes() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    std::vector<Annotation> out;
    for (const auto& entry : impl->state.records) {
        if (entry.second.annotation.deletedUtcMs) { out.push_back(entry.second.annotation); }
    }
    return out;
}

Opt<Annotation> AnnotationStore::latest(const std::string& exceptRecordingId) const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    const Record* best = nullptr;
    for (const auto& entry : impl->state.records) {
        const Record& record = entry.second;
        if (entry.first == exceptRecordingId || record.annotation.empty()) { continue; }
        if (!best || std::make_pair(record.annotation.updatedUtcMs, record.seq) > std::make_pair(best->annotation.updatedUtcMs, best->seq)) {
            best = &record;
        }
    }
    return best ? Opt<Annotation>(best->annotation) : Opt<Annotation>();
}

std::vector<Suggestion> AnnotationStore::suggestions(SuggestionField field) const {
    std::map<std::string, Suggestion> found;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        for (const auto& entry : impl->state.records) {
            const Annotation& a = entry.second.annotation;
            auto use = [&](const std::string& value) {
                Suggestion& s = found[value];
                s.value = value;
                ++s.uses;
                s.lastUsedUtcMs = std::max(s.lastUsedUtcMs, a.updatedUtcMs);
            };
            if (field == SuggestionField::Tag) {
                for (const auto& tag : a.tags) { use(tag); }
                continue;
            }
            const Opt<std::string>& value = field == SuggestionField::Station ? a.station
                : field == SuggestionField::Country ? a.country : a.language;
            if (value) { use(*value); }
        }
        for (const auto& entry : impl->state.favorites) {
            if (entry.first.first != (int)field || !entry.second.on) { continue; }
            Suggestion& s = found[entry.first.second];
            s.value = entry.first.second;
            s.favorite = true;
        }
    }
    std::vector<std::pair<std::string, Suggestion>> sorted;
    for (auto& entry : found) { sorted.emplace_back(foldText(entry.first), std::move(entry.second)); }
    std::sort(sorted.begin(), sorted.end(), [](const auto& x, const auto& y) {
        if (x.second.favorite != y.second.favorite) { return x.second.favorite; }
        if (x.second.uses != y.second.uses) { return x.second.uses > y.second.uses; }
        if (x.first != y.first) { return x.first < y.first; }
        return x.second.value < y.second.value;
    });
    std::vector<Suggestion> out;
    for (auto& entry : sorted) { out.push_back(std::move(entry.second)); }
    return out;
}

void AnnotationStore::setFavorite(SuggestionField field, const std::string& value, bool favorite) {
    std::string name = clean(value);
    if (name.empty()) { return; }
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->loadFailed) { return; }
    FavoriteKey key { (int)field, name };
    auto it = impl->state.favorites.find(key);
    if ((it != impl->state.favorites.end() && it->second.on) == favorite) { return; }
    json document = { { "v", 1 }, { "favorite", { { "field", FIELD_NAMES[(int)field] }, { "value", name } } }, { "on", favorite } };
    std::string line = dumpLine(document);
    impl->state.favorites[key] = { favorite, ++impl->state.seq, line };
    impl->queue(std::string("f") + FIELD_NAMES[(int)field] + "\n" + name, line);
    ++impl->generation;
}

uint64_t AnnotationStore::generation() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    return impl->generation;
}

}
