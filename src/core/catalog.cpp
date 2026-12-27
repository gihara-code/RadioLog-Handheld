#include "core/catalog.h"
#include "core/metadata.h"

#include <json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

namespace radiolog {

using nlohmann::json;

namespace {

    constexpr int CACHE_VERSION = 2;
    constexpr size_t MAX_CACHE_BYTES = 64u << 20;
    // O SDR++ atualiza o JSON ativo a cada ~10 s.
    constexpr int64_t STALE_NS = 120ll * 1000000000;
    constexpr auto PARTIAL_INTERVAL = std::chrono::milliseconds(250);
    constexpr uint64_t NEVER_MATCHES = ~0ull;

    // Audio resolvido no disco; separado do que veio do JSON para poder ser refeito.
    struct Audio {
        std::string file;
        Opt<uint64_t> bytes;
        int64_t mtimeNs = 0;
        AudioFormat format = AudioFormat::Unknown;
        uint32_t warnings = WarnNone;

        bool operator==(const Audio& o) const {
            return file == o.file && bytes == o.bytes && mtimeNs == o.mtimeNs && format == o.format && warnings == o.warnings;
        }
    };

    struct Entry {
        uint64_t size = 0;
        int64_t mtimeNs = 0;
        uint64_t inode = 0;
        ParseResult kind = ParseResult::Corrupt;
        RecordingSummary parsed;    // audioFile = nome declarado
        Audio audio;

        bool sameStat(const FileStat& s, bool stableInode) const {
            return size == s.size && mtimeNs == s.mtimeNs && (!stableInode || inode == s.inode);
        }
    };
    using Entries = std::map<std::string, Entry>;
    using AudioFiles = std::unordered_map<std::string, FileStat>;

    AudioFormat formatOfName(const std::string& name) {
        size_t dot = name.find_last_of('.');
        if (dot == std::string::npos) { return AudioFormat::Unknown; }
        std::string ext = name.substr(dot + 1);
        for (char& c : ext) {
            if (c >= 'A' && c <= 'Z') { c = (char)(c - 'A' + 'a'); }
        }
        if (ext == "wav") { return AudioFormat::Wav; }
        if (ext == "mp3") { return AudioFormat::Mp3; }
        if (ext == "flac") { return AudioFormat::Flac; }
        return AudioFormat::Unknown;
    }

    bool isJsonName(const std::string& name) {
        return name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0;
    }

    // declared e, se preciso, o nome do JSON com as extensoes do SDR++.
    // lookup(nome) devolve o stat de um arquivo de audio regular, se existir.
    template <typename Lookup>
    Audio resolveAudio(const Entry& entry, const std::string& metadataFile, const Lookup& lookup) {
        Audio out;
        if (entry.kind == ParseResult::NotARecording) { return out; }
        std::string chosen;
        Opt<FileStat> found;
        const std::string& declared = entry.parsed.audioFile;
        if (!declared.empty()) {
            found = lookup(declared);
            if (found) { chosen = declared; }
        }
        if (!found) {
            std::string stem = metadataFile.substr(0, metadataFile.size() - 5);
            for (const char* ext : { ".wav", ".mp3", ".flac" }) {
                found = lookup(stem + ext);
                if (found) {
                    chosen = stem + ext;
                    // JSON ilegivel: o audio pelo nome e o esperado, nao um aviso.
                    if (entry.kind == ParseResult::Ok) { out.warnings |= WarnAudioNameGuessed; }
                    break;
                }
            }
        }
        if (!found) {
            out.warnings |= WarnAudioMissing;
            return out;
        }
        out.file = chosen;
        out.bytes = found->size;
        out.mtimeNs = found->mtimeNs;
        out.format = formatOfName(chosen);
        if (entry.parsed.state == RecordingState::Complete && entry.parsed.declaredBytes && *entry.parsed.declaredBytes != found->size) {
            out.warnings |= WarnSizeMismatch;
        }
        return out;
    }

    int64_t wallNowNs() {
        timespec now{};
        clock_gettime(CLOCK_REALTIME, &now);
        return (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
    }

    RecordingSummary combine(const Entry& entry, int64_t nowNs) {
        RecordingSummary out = entry.parsed;
        out.audioFile = entry.audio.file;
        out.audioBytes = entry.audio.bytes;
        out.audioMtimeNs = entry.audio.mtimeNs;
        if (out.format == AudioFormat::Unknown) { out.format = entry.audio.format; }
        out.warnings |= entry.audio.warnings;
        // So informativo: nada e liberado nem bloqueado por causa do relogio.
        if (out.state == RecordingState::Active && nowNs - std::max(entry.mtimeNs, entry.audio.mtimeNs) > STALE_NS) {
            out.warnings |= WarnActiveStale;
        }
        return out;
    }

    std::shared_ptr<CatalogSnapshot> buildSnapshot(const std::string& folder, const Entries& entries) {
        auto out = std::make_shared<CatalogSnapshot>();
        out->folder = folder;
        out->items.reserve(entries.size());
        int64_t now = wallNowNs();
        for (const auto& pair : entries) {
            const Entry& entry = pair.second;
            if (entry.kind == ParseResult::NotARecording) { continue; }
            out->items.push_back(combine(entry, now));
            if (out->items.back().state == RecordingState::Active) { out->activeRecordingPresent = true; }
        }
        std::unordered_map<std::string, int> ids;
        for (const auto& item : out->items) {
            if (!item.recordingId.empty()) { ++ids[item.recordingId]; }
        }
        for (auto& item : out->items) {
            if (!item.recordingId.empty() && ids[item.recordingId] > 1) { item.warnings |= WarnDuplicateId; }
        }
        return out;
    }

    bool sameItem(const RecordingSummary& a, const RecordingSummary& b) {
        return a.recordingId == b.recordingId && a.sessionId == b.sessionId && a.part == b.part && a.state == b.state
            && a.finalizationReason == b.finalizationReason && a.metadataFile == b.metadataFile && a.audioFile == b.audioFile
            && a.format == b.format && a.audioBytes == b.audioBytes && a.audioMtimeNs == b.audioMtimeNs
            && a.startUtcMs == b.startUtcMs && a.utcOffsetMinutes == b.utcOffsetMinutes && a.durationS == b.durationS
            && a.frequencyHz == b.frequencyHz && a.band == b.band && a.mode == b.mode && a.stationName == b.stationName
            && a.memoryName == b.memoryName && a.warnings == b.warnings && a.declaredBytes == b.declaredBytes;
    }

    bool sameSnapshot(const CatalogSnapshot& a, const CatalogSnapshot& b) {
        return a.folder == b.folder && a.orphanAudioFiles == b.orphanAudioFiles && a.folderAvailable == b.folderAvailable
            && a.activeRecordingPresent == b.activeRecordingPresent && a.complete == b.complete
            && std::equal(a.items.begin(), a.items.end(), b.items.begin(), b.items.end(), sameItem);
    }

    // --- cache em disco ---

    std::string cachePath(const std::string& cacheDir, const std::string& folder) {
        uint64_t hash = 1469598103934665603ull;     // FNV-1a
        for (unsigned char c : folder) { hash = (hash ^ c) * 1099511628211ull; }
        char name[48];
        std::snprintf(name, sizeof(name), "catalog-%016llx.jsonl", (unsigned long long)hash);
        return joinPath(cacheDir, name);
    }

    template <typename T>
    void putOpt(json& out, const char* key, const Opt<T>& value) {
        if (value) { out[key] = *value; }
    }

    template <typename T>
    void getOpt(const json& in, const char* key, Opt<T>& value) {
        auto it = in.find(key);
        if (it != in.end()) { value = it->get<T>(); }
    }

    std::string cacheLine(const std::string& name, const Entry& e) {
        const RecordingSummary& s = e.parsed;
        json out = { { "n", name }, { "sz", e.size }, { "mt", e.mtimeNs }, { "in", e.inode }, { "k", (int)e.kind } };
        if (e.kind != ParseResult::NotARecording) {
            out["id"] = s.recordingId;
            out["se"] = s.sessionId;
            out["p"] = s.part;
            out["st"] = (int)s.state;
            out["f"] = (int)s.format;
            out["da"] = s.audioFile;
            out["w"] = s.warnings;
            putOpt(out, "fr", s.finalizationReason);
            putOpt(out, "db", s.declaredBytes);
            putOpt(out, "su", s.startUtcMs);
            putOpt(out, "uo", s.utcOffsetMinutes);
            putOpt(out, "du", s.durationS);
            putOpt(out, "hz", s.frequencyHz);
            putOpt(out, "bd", s.band);
            putOpt(out, "md", s.mode);
            putOpt(out, "sn", s.stationName);
            putOpt(out, "mn", s.memoryName);
            out["a"] = e.audio.file;
            out["am"] = e.audio.mtimeNs;
            out["af"] = (int)e.audio.format;
            out["aw"] = e.audio.warnings;
            putOpt(out, "ab", e.audio.bytes);
        }
        return out.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
    }

    bool parseCacheLine(const json& in, std::string& name, Entry& e) {
        // Cache adulterado ou antigo: get<> com tipo errado lanca; a linha e descartada.
        try {
            name = in.at("n").get<std::string>();
            e.size = in.at("sz").get<uint64_t>();
            e.mtimeNs = in.at("mt").get<int64_t>();
            e.inode = in.at("in").get<uint64_t>();
            int kind = in.at("k").get<int>();
            if (kind < 0 || kind > (int)ParseResult::UnsupportedVersion || !isPlainFileName(name) || !isJsonName(name)) { return false; }
            e.kind = (ParseResult)kind;
            RecordingSummary& s = e.parsed;
            s.metadataFile = name;
            if (e.kind == ParseResult::NotARecording) { return true; }
            s.recordingId = in.at("id").get<std::string>();
            s.sessionId = in.at("se").get<std::string>();
            s.part = in.at("p").get<int>();
            s.state = (RecordingState)in.at("st").get<int>();
            s.format = (AudioFormat)in.at("f").get<int>();
            s.audioFile = in.at("da").get<std::string>();
            s.warnings = in.at("w").get<uint32_t>();
            getOpt(in, "fr", s.finalizationReason);
            getOpt(in, "db", s.declaredBytes);
            getOpt(in, "su", s.startUtcMs);
            getOpt(in, "uo", s.utcOffsetMinutes);
            getOpt(in, "du", s.durationS);
            getOpt(in, "hz", s.frequencyHz);
            getOpt(in, "bd", s.band);
            getOpt(in, "md", s.mode);
            getOpt(in, "sn", s.stationName);
            getOpt(in, "mn", s.memoryName);
            e.audio.file = in.at("a").get<std::string>();
            e.audio.mtimeNs = in.at("am").get<int64_t>();
            e.audio.format = (AudioFormat)in.at("af").get<int>();
            e.audio.warnings = in.at("aw").get<uint32_t>();
            getOpt(in, "ab", e.audio.bytes);
            return e.audio.file.empty() || isPlainFileName(e.audio.file);
        }
        catch (const json::exception&) {
            return false;
        }
    }

    bool loadCache(const std::string& path, const std::string& folder, Entries& entries, int& orphans) {
        Opt<std::string> content = readFile(path, MAX_CACHE_BYTES);
        if (!content) { return false; }
        size_t at = 0;
        bool header = true;
        while (at < content->size()) {
            size_t end = content->find('\n', at);
            if (end == std::string::npos) { break; }   // linha cortada
            json line = json::parse(content->begin() + at, content->begin() + end, nullptr, false);
            at = end + 1;
            if (header) {
                if (!line.is_object() || line.value("radiolog_catalog", json()) != CACHE_VERSION
                    || line.value("folder", json()) != folder) {
                    return false;
                }
                json count = line.value("orphans", json());
                orphans = count.is_number_integer() ? count.get<int>() : 0;
                header = false;
                continue;
            }
            std::string name;
            Entry entry;
            if (line.is_object() && parseCacheLine(line, name, entry)) { entries[name] = std::move(entry); }
        }
        return !header;
    }

    void saveCache(const std::string& cacheDir, const std::string& folder, const Entries& entries, int orphans) {
        if (cacheDir.empty() || !makeDirectories(cacheDir)) { return; }
        json header = { { "radiolog_catalog", CACHE_VERSION }, { "folder", folder }, { "orphans", orphans } };
        std::string out = header.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
        for (const auto& pair : entries) {
            // Leitura que falhou nao vai para o cache.
            if (pair.second.size != NEVER_MATCHES) { out += cacheLine(pair.first, pair.second); }
        }
        // Cache e descartavel: falha aqui so custa reler na proxima vez.
        writeFileAtomic(cachePath(cacheDir, folder), out);
    }

}

struct Catalog::Impl {
    std::string cacheDir;
    std::mutex scanMutex;           // uma varredura por vez
    std::mutex mutex;               // protege o que vem abaixo
    std::string folder;
    uint64_t epoch = 0;             // muda a cada open()
    uint64_t generation = 0;
    bool dirty = false;             // cache em disco atrasado
    bool unstableInodes = false;    // so testes
    std::shared_ptr<const Entries> entries = std::make_shared<Entries>();
    CatalogPtr current = std::make_shared<CatalogSnapshot>();

    // Publica se a pasta ainda for a mesma e algo tiver mudado.
    bool publish(uint64_t expectedEpoch, std::shared_ptr<CatalogSnapshot> next) {
        std::lock_guard<std::mutex> lock(mutex);
        if (epoch != expectedEpoch || sameSnapshot(*current, *next)) { return false; }
        next->generation = ++generation;
        current = std::move(next);
        return true;
    }
};

Catalog::Catalog(std::string cacheDir) : impl(new Impl) {
    impl->cacheDir = std::move(cacheDir);
}

Catalog::~Catalog() = default;

void Catalog::open(const std::string& folder) {
    auto loaded = std::make_shared<Entries>();
    int orphans = 0;
    if (!impl->cacheDir.empty() && !loadCache(cachePath(impl->cacheDir, folder), folder, *loaded, orphans)) { loaded->clear(); }
    auto snapshot = buildSnapshot(folder, *loaded);
    snapshot->orphanAudioFiles = orphans;

    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->folder = folder;
    ++impl->epoch;
    impl->dirty = false;
    impl->entries = std::move(loaded);
    snapshot->generation = ++impl->generation;
    impl->current = std::move(snapshot);
}

CatalogPtr Catalog::snapshot() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    return impl->current;
}

ScanStats Catalog::scan(const std::atomic<bool>& cancel, const std::function<void()>& onPublish) {
    std::lock_guard<std::mutex> scanning(impl->scanMutex);
    auto started = std::chrono::steady_clock::now();
    ScanStats stats;
    auto finish = [&]() {
        stats.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return stats;
    };

    std::string folder;
    uint64_t epoch;
    bool dirty;
    std::shared_ptr<const Entries> prior;
    CatalogPtr before;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        folder = impl->folder;
        epoch = impl->epoch;
        dirty = impl->dirty;
        prior = impl->entries;
        before = impl->current;
    }
    if (folder.empty() || cancel) { return finish(); }
    auto publish = [&](std::shared_ptr<CatalogSnapshot> next) {
        if (impl->publish(epoch, std::move(next)) && onPublish) { onPublish(); }
    };

    DIR* directory = ::opendir(folder.c_str());
    if (!directory) {
        // Cartao retirado ou pasta errada: o cache fica para quando voltar.
        auto next = std::make_shared<CatalogSnapshot>();
        next->folder = folder;
        next->folderAvailable = false;
        next->complete = true;
        publish(std::move(next));
        return finish();
    }
    std::vector<std::pair<std::string, FileStat>> documents;
    AudioFiles audioFiles;
    while (struct dirent* item = ::readdir(directory)) {
        if (cancel) { break; }
        std::string name = item->d_name;
        if (name.empty() || name[0] == '.') { continue; }
        bool document = isJsonName(name);
        if (!document && formatOfName(name) == AudioFormat::Unknown) { continue; }
        Opt<FileStat> stat = statFile(joinPath(folder, name));
        if (!stat || !stat->regular) { continue; }
        if (document) { documents.emplace_back(std::move(name), *stat); }
        else { audioFiles.emplace(std::move(name), *stat); }
    }
    ::closedir(directory);
    if (cancel) { return finish(); }
    std::sort(documents.begin(), documents.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    stats.listed = (int)documents.size();

    auto lookup = [&](const std::string& name) -> Opt<FileStat> {
        auto it = audioFiles.find(name);
        if (it != audioFiles.end()) { return it->second; }
        // Extensao fora da lista ou nome oculto: confere no disco.
        if (formatOfName(name) != AudioFormat::Unknown && name[0] != '.') { return std::nullopt; }
        Opt<FileStat> stat = statFile(joinPath(folder, name));
        return stat && stat->regular ? stat : std::nullopt;
    };

    auto next = std::make_shared<Entries>();
    // Parcial: o ja lido por cima do cache, sem o que sumiu da pasta.
    auto merged = [&](size_t done) {
        auto out = std::make_shared<Entries>(*next);
        for (size_t i = done; i < documents.size(); ++i) {
            auto it = prior->find(documents[i].first);
            if (it != prior->end()) { out->emplace(*it); }
        }
        return out;
    };

    const bool stable = !impl->unstableInodes && hasStableInodes(folder);
    auto lastPublish = started;
    size_t done = 0;
    for (; done < documents.size() && !cancel; ++done) {
        const std::string& name = documents[done].first;
        const FileStat& stat = documents[done].second;
        Entry entry;
        bool changed = false;
        auto old = prior->find(name);
        // Sem inode, a gravacao ativa e sempre relida: FAT arredonda o mtime.
        if (old != prior->end() && old->second.sameStat(stat, stable)
            && (stable || old->second.parsed.state != RecordingState::Active)) {
            entry = old->second;
            ++stats.reused;
        }
        else {
            Opt<std::string> content = readFile(joinPath(folder, name));
            entry.size = stat.size;
            entry.mtimeNs = stat.mtimeNs;
            entry.inode = stat.inode;
            if (content) {
                entry.kind = parseSummary(*content, name, entry.parsed);
                ++stats.parsed;
            }
            else {
                // Sumiu ou nao pode ser lido (ou e grande demais): tenta de novo depois.
                entry.size = NEVER_MATCHES;
                entry.kind = ParseResult::Corrupt;
                entry.parsed.metadataFile = name;
                entry.parsed.warnings = WarnUnreadable;
            }
            changed = true;
        }
        Audio audio = resolveAudio(entry, name, lookup);
        if (!(audio == entry.audio)) {
            entry.audio = std::move(audio);
            changed = true;
        }
        // A ativa muda a cada ~10 s: nao vale regravar o cache (cartao) por ela,
        // que de todo modo e relida pelo stat.
        if (changed && !(entry.kind == ParseResult::Ok && entry.parsed.state == RecordingState::Active)) { dirty = true; }
        next->emplace(name, std::move(entry));

        if (!before->complete && std::chrono::steady_clock::now() - lastPublish >= PARTIAL_INTERVAL) {
            publish(buildSnapshot(folder, *merged(done + 1)));
            lastPublish = std::chrono::steady_clock::now();
        }
    }

    if (cancel) {
        // Guarda o que foi lido; a proxima varredura continua dali.
        auto kept = merged(done);
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (impl->epoch == epoch) {
            impl->entries = std::move(kept);
            impl->dirty = dirty;
        }
        return finish();
    }

    for (const auto& pair : *prior) {
        if (!next->count(pair.first)) { dirty = true; }
    }

    auto snapshot = buildSnapshot(folder, *next);
    snapshot->complete = true;
    std::set<std::string> used;
    for (const auto& item : snapshot->items) {
        if (!item.audioFile.empty()) { used.insert(item.audioFile); }
    }
    for (const auto& pair : audioFiles) {
        if (!used.count(pair.first)) { ++snapshot->orphanAudioFiles; }
    }
    int orphans = snapshot->orphanAudioFiles;
    if (orphans != before->orphanAudioFiles) { dirty = true; }
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (impl->epoch != epoch) { return finish(); }
        impl->entries = next;
        impl->dirty = false;
    }
    publish(std::move(snapshot));
    if (dirty) { saveCache(impl->cacheDir, folder, *next, orphans); }
    return finish();
}

bool Catalog::known(const std::string& folder, const std::string& name, const FileStat& stat, DocumentFacts& out) const {
    std::shared_ptr<const Entries> entries;
    bool stable;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (folder != impl->folder) { return false; }
        entries = impl->entries;
        stable = !impl->unstableInodes;
    }
    auto it = entries->find(name);
    if (it == entries->end()) { return false; }
    const Entry& e = it->second;
    if (e.kind != ParseResult::Ok || e.parsed.state == RecordingState::Active
        || !e.sameStat(stat, stable && hasStableInodes(folder))) {
        return false;
    }
    out.audioFile = e.parsed.audioFile;
    out.recordingId = e.parsed.recordingId;
    return true;
}

void Catalog::assumeUnstableInodes() {
    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->unstableInodes = true;
}

Status Catalog::loadDetails(const RecordingSummary& item, RecordingDetails& out) const {
    out = RecordingDetails();
    out.summary = item;
    std::string folder = snapshot()->folder;
    if (folder.empty() || !isPlainFileName(item.metadataFile) || !isJsonName(item.metadataFile)) {
        return Status::failure("Gravação inválida");
    }
    std::string path = joinPath(folder, item.metadataFile);
    Opt<std::string> content = readFile(path);
    if (!content) { return Status::failure("Não foi possível ler os metadados: " + item.metadataFile); }

    Entry entry;
    entry.kind = parseSummary(*content, item.metadataFile, entry.parsed);
    if (entry.kind == ParseResult::UnsupportedVersion) { return Status::failure("Versão dos metadados não suportada"); }
    if (entry.kind != ParseResult::Ok) { return Status::failure("Arquivo de metadados corrompido"); }
    if (Opt<FileStat> stat = statFile(path)) {
        entry.size = stat->size;
        entry.mtimeNs = stat->mtimeNs;
        entry.inode = stat->inode;
    }
    entry.audio = resolveAudio(entry, item.metadataFile, [&](const std::string& name) -> Opt<FileStat> {
        Opt<FileStat> stat = statFile(joinPath(folder, name));
        return stat && stat->regular ? stat : std::nullopt;
    });
    RecordingSummary fresh = combine(entry, wallNowNs());
    // Repeticao de id depende dos outros arquivos: mantem o que a varredura viu.
    fresh.warnings |= item.warnings & WarnDuplicateId;
    if (parseDetails(*content, fresh, out) != ParseResult::Ok) { return Status::failure("Arquivo de metadados corrompido"); }
    return Status::success();
}

}
