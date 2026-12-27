#include "core/deletion.h"

#include "core/fs_util.h"
#include "core/json_read.h"
#include "core/library_index.h"
#include "core/metadata.h"

#include <json.hpp>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

// Garantias: so se apagam "<json>.rldel" e "<audio>.rldel" de uma entrada do
// diario (e o marcador dela); nenhum arquivo e sobrescrito; tudo e relativo ao
// descritor da pasta e nunca segue link simbolico.
//
// Cada exclusao deixa na pasta um marcador vazio de nome unico ate acabar. Ele
// prova que a pasta aberta e a mesma: sem ele (cartao trocado, pasta vazia),
// um arquivo ausente nao conta como apagado e o diario fica.
//
// Passos (setFailurePoint): 1 diario "prepared", 2 renomeia o JSON, 3 renomeia o
// audio, 4 diario "committed", 5 anotacao, 6 apaga o JSON, 7 apaga o audio,
// 8 recordings.jsonl, 9 limpa o diario. n = queda imediatamente antes do passo n
// (nada e desfeito); -n = o passo n falha como erro de E/S.

namespace radiolog {

namespace {

    using nlohmann::json;

    constexpr const char* SCHEMA = "sdrpp-handheld.recording";
    constexpr const char* TRASH = ".rldel";
    constexpr const char* MARKER = ".radiolog-exclusao-";
    constexpr int64_t QUIET_NS = 15'000'000'000;
    constexpr int64_t FAT_SLACK_NS = 2'000'000'000;   // FAT guarda mtime de 2 em 2 s
    constexpr size_t MAX_JSON = 8u << 20;

    std::mutex journalMutex;

    struct Crash {};        // queda simulada

    struct Folder {
        int fd = -1;
        explicit Folder(const std::string& path) : fd(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {}
        ~Folder() {
            if (fd >= 0) { ::close(fd); }
        }
        Folder(const Folder&) = delete;
        Folder& operator=(const Folder&) = delete;
        bool stat(const std::string& name, struct stat& out) const {
            return ::fstatat(fd, name.c_str(), &out, AT_SYMLINK_NOFOLLOW) == 0;
        }
        bool exists(const std::string& name) const {
            struct stat info;
            return stat(name, info) || errno != ENOENT;
        }
        bool sync() const { return ::fsync(fd) == 0 || errno == EINVAL || errno == ENOTSUP || errno == EBADF; }
        // Nunca sobrescreve um arquivo existente.
        bool move(const std::string& from, const std::string& to) const {
            if (exists(to)) {
                errno = EEXIST;
                return false;
            }
            return ::renameat(fd, from.c_str(), fd, to.c_str()) == 0;
        }
        Opt<std::string> read(const std::string& name, bool follow = false) const {
            int file = ::openat(fd, name.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | (follow ? 0 : O_NOFOLLOW));
            if (file < 0) { return std::nullopt; }
            struct stat info;
            std::string out;
            bool ok = ::fstat(file, &info) == 0 && S_ISREG(info.st_mode) && (uint64_t)info.st_size <= MAX_JSON;
            char buffer[16384];
            while (ok) {
                ssize_t got = ::read(file, buffer, sizeof(buffer));
                if (got < 0 && errno == EINTR) { continue; }
                if (got == 0) { break; }
                ok = got > 0 && out.size() + (size_t)got <= MAX_JSON;
                if (ok) { out.append(buffer, (size_t)got); }
            }
            ::close(file);
            return ok ? Opt<std::string>(std::move(out)) : Opt<std::string>();
        }
        std::vector<std::string> names() const {
            std::vector<std::string> out;
            int copy = ::openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            DIR* directory = copy >= 0 ? ::fdopendir(copy) : nullptr;
            if (!directory) {
                if (copy >= 0) { ::close(copy); }
                return out;
            }
            while (struct dirent* entry = ::readdir(directory)) { out.push_back(entry->d_name); }
            ::closedir(directory);
            return out;
        }
    };

    int64_t mtimeNs(const struct stat& info) {
        return (int64_t)info.st_mtim.tv_sec * 1000000000 + (int64_t)info.st_mtim.tv_nsec;
    }

    std::string lower(std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') { c = (char)(c - 'A' + 'a'); }
        }
        return text;
    }

    bool endsWith(const std::string& text, const std::string& suffix) {
        return text.size() > suffix.size() && lower(text.substr(text.size() - suffix.size())) == suffix;
    }

    bool isAudioName(const std::string& name) {
        return isPlainFileName(name) && (endsWith(name, ".wav") || endsWith(name, ".mp3") || endsWith(name, ".flac"));
    }

    bool isMetadataName(const std::string& name) {
        return isPlainFileName(name) && endsWith(name, ".json");
    }

    std::string stringAt(const json& document, const char* key) {
        if (!document.is_object()) { return {}; }
        auto it = document.find(key);
        return it != document.end() && it->is_string() ? it->get<std::string>() : std::string();
    }

    // O que as varreduras ja sabem, para nao reler a pasta inteira.
    struct Cache {
        const Catalog* catalog = nullptr;
        std::string folder;
        const std::atomic<bool>* cancel = nullptr;
    };

    struct Others {
        int read = 0;               // JSON abertos
        bool cancelled = false;
        bool sharedAudio = false;
        bool sameId = false;
        bool active = false;
    };

    // Le os outros JSON: audio usado por mais de um, id repetido, gravacao ativa.
    Others inspectOthers(const Folder& folder, const std::string& own, const std::string& audio, const std::string& recordingId,
        const Cache& cache) {
        Others out;
        struct stat ownInfo {}, audioInfo {};
        bool hasOwn = folder.stat(own, ownInfo);
        bool hasAudio = !audio.empty() && folder.stat(audio, audioInfo);
        auto sameFile = [](const struct stat& a, const struct stat& b) { return a.st_dev == b.st_dev && a.st_ino == b.st_ino; };
        std::string stemJson = audio.empty() ? std::string() : audio.substr(0, audio.find_last_of('.')) + ".json";

        for (const std::string& name : folder.names()) {
            if (name == own || !endsWith(name, ".json")) { continue; }
            if (cache.cancel && *cache.cancel) {
                out.cancelled = true;
                break;
            }
            struct stat info;
            bool found = folder.stat(name, info);
            if (hasOwn && found && sameFile(info, ownInfo)) { continue; }
            DocumentFacts facts;
            bool known = false;
            if (found && S_ISREG(info.st_mode) && cache.catalog) {
                FileStat stat;
                stat.size = (uint64_t)info.st_size;
                stat.mtimeNs = mtimeNs(info);
                stat.inode = (uint64_t)info.st_ino;
                known = cache.catalog->known(cache.folder, name, stat, facts);
            }
            json document;
            if (!known) {
                ++out.read;
                Opt<std::string> bytes = folder.read(name, true);
                if (bytes) { parseJsonTolerant(*bytes, document); }
            }
            std::string declared = known ? facts.audioFile : stringAt(document, "audio_file");
            struct stat other;
            bool resolves = isPlainFileName(declared) && folder.stat(declared, other);
            if (hasAudio) {
                if (declared == audio || (resolves && sameFile(other, audioInfo))) { out.sharedAudio = true; }
                // "a.json" ilegivel ou sem audio declarado ainda pode ser o dono de "a.wav".
                if (!resolves && lower(name) == lower(stemJson)) { out.sharedAudio = true; }
            }
            if (known) {
                if (!recordingId.empty() && facts.recordingId == recordingId) { out.sameId = true; }
            }
            else if (stringAt(document, "schema") == SCHEMA) {
                if (stringAt(document, "state") == "recording") { out.active = true; }
                if (!recordingId.empty() && stringAt(document, "recording_id") == recordingId) { out.sameId = true; }
            }
        }
        return out;
    }

    struct Inspection {
        DeletePlan plan;
        struct stat audioInfo {};
        Others others;
    };

    Inspection inspect(const std::string& folderPath, const RecordingSummary& item, const Cache& cache) {
        Inspection out;
        DeletePlan& plan = out.plan;
        plan.folder = folderPath;
        plan.item = item;
        auto block = [&](DeleteBlock why, const char* message) {
            plan.block = why;
            plan.blockMessage = message;
            return out;
        };
        const std::string& name = item.metadataFile;
        if (!isMetadataName(name)) { return block(DeleteBlock::Unreadable, "Nome de arquivo inválido; nada foi alterado."); }
        Folder folder(folderPath);
        if (folder.fd < 0) { return block(DeleteBlock::Missing, "A pasta das gravações não está disponível."); }
        struct statvfs volume;
        if ((::fstatvfs(folder.fd, &volume) == 0 && (volume.f_flag & ST_RDONLY)) || ::faccessat(folder.fd, ".", W_OK, 0) != 0) {
            return block(DeleteBlock::ReadOnly, "A pasta das gravações é somente leitura.");
        }
        struct stat info;
        if (!folder.stat(name, info)) { return block(DeleteBlock::Missing, "A gravação não está mais na pasta."); }
        if (!S_ISREG(info.st_mode)) { return block(DeleteBlock::NotRegularFile, "Os metadados não são um arquivo comum."); }
        plan.metadataSize = (uint64_t)info.st_size;
        plan.metadataMtimeNs = mtimeNs(info);

        Opt<std::string> bytes = folder.read(name);
        if (!bytes) { return block(DeleteBlock::Unreadable, "Não foi possível ler os metadados."); }
        plan.metadataBytes = *bytes;
        json document;
        parseJsonTolerant(*bytes, document);
        RecordingSummary parsed;
        if (stringAt(document, "schema") != SCHEMA || parseSummary(*bytes, name, parsed) != ParseResult::Ok) {
            return block(DeleteBlock::Unreadable, "Metadados inválidos: não é possível confirmar que a gravação está parada.");
        }
        std::string state = stringAt(document, "state");
        if (state == "recording") {
            return block(DeleteBlock::ActiveRecording,
                "Gravação em andamento no SDR++. Se o aparelho desligou durante a gravação, abra o SDR++ uma vez para finalizá-la.");
        }
        if (state != "complete" && state != "incomplete") {
            return block(DeleteBlock::Unreadable, "Estado desconhecido: não é possível confirmar que a gravação está parada.");
        }
        if (stringAt(document, "recording_id") != item.recordingId) {
            return block(DeleteBlock::ChangedOnDisk, "A gravação mudou e não foi excluída.");
        }

        std::string declared = stringAt(document, "audio_file");
        if (!declared.empty() && !isAudioName(declared)) {
            return block(DeleteBlock::Unreadable, "O nome do áudio nos metadados não é válido; nada foi alterado.");
        }
        std::string audio;
        if (!declared.empty() && folder.exists(declared)) { audio = declared; }
        else {
            // Mesmo criterio do catalogo: o nome do JSON com a extensao do formato.
            std::string format;
            auto section = document.find("audio");
            if (section != document.end()) { format = lower(stringAt(*section, "format")); }
            std::string stem = name.substr(0, name.size() - 5);
            int found = 0;
            for (const char* extension : { "wav", "mp3", "flac" }) {
                bool wanted = format.empty() || format == extension;
                if (wanted && folder.exists(stem + "." + extension)) {
                    audio = stem + "." + extension;
                    ++found;
                }
            }
            if (found > 1) { return block(DeleteBlock::SharedAudio, "Há mais de um áudio com este nome; nada foi alterado."); }
        }
        if (!item.audioFile.empty() && item.audioFile != audio) {
            return block(DeleteBlock::ChangedOnDisk, "A gravação mudou e não foi excluída.");
        }
        plan.item.audioFile = audio;
        plan.bytesFreed = plan.metadataSize;
        if (!audio.empty()) {
            if (!folder.stat(audio, out.audioInfo)) { return block(DeleteBlock::Missing, "Não foi possível verificar o áudio."); }
            if (!S_ISREG(out.audioInfo.st_mode)) { return block(DeleteBlock::NotRegularFile, "O áudio não é um arquivo comum."); }
            plan.bytesFreed += (uint64_t)out.audioInfo.st_size;
            plan.audioSize = (uint64_t)out.audioInfo.st_size;
            plan.audioMtimeNs = mtimeNs(out.audioInfo);
            plan.audioInode = (uint64_t)out.audioInfo.st_ino;
            int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            // Modulo: sem RTC o relogio pode estar atras do mtime.
            if (std::llabs(now - mtimeNs(out.audioInfo)) < QUIET_NS) {
                return block(DeleteBlock::RecentlyModified, "O áudio acabou de ser alterado. Tente de novo em alguns segundos.");
            }
        }
        if (folder.exists(name + TRASH) || (!audio.empty() && folder.exists(audio + TRASH))) {
            return block(DeleteBlock::ChangedOnDisk, "Há restos de uma exclusão anterior com este nome; nada foi alterado.");
        }
        out.others = inspectOthers(folder, name, audio, item.recordingId, cache);
        if (out.others.cancelled) { return block(DeleteBlock::ChangedOnDisk, "Conferência cancelada."); }
        if (out.others.sharedAudio) { return block(DeleteBlock::SharedAudio, "Outra gravação usa o mesmo áudio; nada foi alterado."); }
        return out;
    }

    // --- diario ---------------------------------------------------------

    std::string journalPath(const std::string& dataDir) { return joinPath(dataDir, "delete-journal.json"); }

    std::string normalized(std::string folder) {
        while (folder.size() > 1 && folder.back() == '/') { folder.pop_back(); }
        return folder;
    }

    // Ilegivel por E/S ou de versao futura: falha e nao toca. Corrompido: guarda
    // de lado e segue (os .rldel sem diario nunca sao apagados).
    Status loadJournal(const std::string& dataDir, json& entries) {
        entries = json::array();
        std::string path = journalPath(dataDir);
        errno = 0;
        if (!statFile(path) && errno == ENOENT) { return Status::success(); }
        Opt<std::string> bytes = readFile(path);
        if (!bytes) { return Status::failure("Não foi possível ler o diário de exclusão"); }
        json document = json::parse(*bytes, nullptr, false);
        bool shaped = document.is_object() && document.contains("version") && document["version"].is_number_integer()
            && document.contains("entries") && document["entries"].is_array();
        if (shaped && document["version"] == 1) {
            entries = document["entries"];
            return Status::success();
        }
        if (shaped) { return Status::failure("Diário de exclusão de uma versão mais nova"); }
        if (::rename(path.c_str(), (path + ".bad").c_str()) != 0) { return Status::failure("Diário de exclusão corrompido"); }
        return Status::failure("Diário de exclusão corrompido; foi guardado como delete-journal.json.bad");
    }

    Status saveJournal(const std::string& dataDir, const json& entries) {
        std::string path = journalPath(dataDir);
        if (entries.empty()) {
            if (::unlink(path.c_str()) != 0 && errno != ENOENT) { return Status::failure("Não foi possível limpar o diário"); }
            return syncDirectory(dataDir);
        }
        Status made = makeDirectories(dataDir);
        if (!made) { return made; }
        json document = { { "version", 1 }, { "entries", entries } };
        return writeFileAtomic(path, document.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
    }

    struct Entry {
        std::string folder, metadata, audio, recordingId, phase, marker;
        uint64_t metadataSize = 0, audioSize = 0;
        int64_t metadataMtimeNs = 0, audioMtimeNs = 0;
        bool markAnnotation = false;
        Opt<int64_t> startUtcMs;
        Opt<double> frequencyHz;
        Opt<std::string> mode;

        json toJson() const {
            json out = { { "folder", folder }, { "metadata", metadata }, { "audio", audio }, { "recording_id", recordingId },
                { "phase", phase }, { "metadata_size", metadataSize }, { "metadata_mtime_ns", metadataMtimeNs },
                { "audio_size", audioSize }, { "audio_mtime_ns", audioMtimeNs }, { "mark_annotation", markAnnotation } };
            if (startUtcMs) { out["start_utc_ms"] = *startUtcMs; }
            if (frequencyHz) { out["frequency_hz"] = *frequencyHz; }
            if (mode) { out["mode"] = *mode; }
            if (!marker.empty()) { out["marker"] = marker; }
            return out;
        }

        static Opt<Entry> fromJson(const json& in) {
            Entry e;
            e.folder = stringAt(in, "folder");
            e.metadata = stringAt(in, "metadata");
            e.audio = stringAt(in, "audio");
            e.recordingId = stringAt(in, "recording_id");
            e.phase = stringAt(in, "phase");
            auto number = [&](const char* key) -> int64_t {
                auto it = in.find(key);
                return it != in.end() && it->is_number_integer() ? it->get<int64_t>() : 0;
            };
            // Um diario adulterado nao pode apontar para fora da pasta.
            if (e.folder.empty() || !isMetadataName(e.metadata) || (!e.audio.empty() && !isAudioName(e.audio))) { return std::nullopt; }
            if (e.phase != "prepared" && e.phase != "committed" && e.phase != "index") { return std::nullopt; }
            e.metadataSize = (uint64_t)number("metadata_size");
            e.metadataMtimeNs = number("metadata_mtime_ns");
            e.audioSize = (uint64_t)number("audio_size");
            e.audioMtimeNs = number("audio_mtime_ns");
            auto mark = in.find("mark_annotation");
            e.markAnnotation = mark != in.end() && mark->is_boolean() && mark->get<bool>();
            if (in.contains("start_utc_ms")) { e.startUtcMs = number("start_utc_ms"); }
            auto frequency = in.find("frequency_hz");
            if (frequency != in.end() && frequency->is_number()) { e.frequencyHz = frequency->get<double>(); }
            std::string mode = stringAt(in, "mode");
            if (!mode.empty()) { e.mode = mode; }
            std::string marker = stringAt(in, "marker");
            if (isPlainFileName(marker) && marker.compare(0, std::strlen(MARKER), MARKER) == 0) { e.marker = marker; }
            return e;
        }

        bool sameTarget(const json& other) const {
            return stringAt(other, "folder") == folder && stringAt(other, "metadata") == metadata;
        }
    };

    // Substitui (ou remove, phase vazia) a entrada deste alvo no diario.
    Status storeEntry(const std::string& dataDir, const Entry& entry) {
        json entries;
        Status loaded = loadJournal(dataDir, entries);
        if (!loaded) { return loaded; }
        json out = json::array();
        for (const auto& other : entries) {
            if (!entry.sameTarget(other)) { out.push_back(other); }
        }
        if (!entry.phase.empty()) { out.push_back(entry.toJson()); }
        return saveJournal(dataDir, out);
    }

    // Mesmo arquivo que o diario registrou? Sem inode: em FAT/exFAT ele muda.
    bool matches(const Folder& folder, const std::string& name, uint64_t size, int64_t mtime) {
        struct stat info;
        return folder.stat(name, info) && S_ISREG(info.st_mode) && (uint64_t)info.st_size == size
            && std::llabs(mtimeNs(info) - mtime) <= FAT_SLACK_NS;
    }

    // A pasta aberta e a mesma em que a exclusao comecou?
    bool sameFolder(const Folder& folder, const Entry& e) {
        return !e.marker.empty() && folder.exists(e.marker);
    }

    bool createMarker(const Folder& folder, const std::string& name) {
        int fd = ::openat(folder.fd, name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd < 0) { return false; }
        bool ok = ::fsync(fd) == 0;
        ::close(fd);
        return folder.sync() && ok;
    }

    void removeMarker(const Folder& folder, const Entry& e) {
        if (!e.marker.empty()) { (void)::unlinkat(folder.fd, e.marker.c_str(), 0); }
    }

    std::string newMarkerName() {
        static std::atomic<unsigned> counter { 0 };
        int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        return MARKER + std::to_string(now) + "-" + std::to_string((long long)::getpid()) + "-" + std::to_string(++counter);
    }

    // Devolve os .rldel aos nomes originais. false = sobrou algo por resolver.
    bool restore(const Folder& folder, const Entry& e) {
        bool complete = true;
        const bool here = sameFolder(folder, e);
        auto back = [&](const std::string& name, uint64_t size, int64_t mtime) {
            std::string trash = name + TRASH;
            if (!folder.exists(trash)) {
                // Sem marcador, so o proprio arquivo prova que nada falta.
                if (!folder.exists(name) || (!here && !matches(folder, name, size, mtime))) { complete = false; }
                return;
            }
            if (!matches(folder, trash, size, mtime) || !folder.move(trash, name)) { complete = false; }
        };
        // Audio primeiro: o SDR++ nunca ve um JSON sem audio.
        if (!e.audio.empty()) { back(e.audio, e.audioSize, e.audioMtimeNs); }
        back(e.metadata, e.metadataSize, e.metadataMtimeNs);
        return folder.sync() && complete;
    }

    struct Faults {
        int point = 0;
        // Queda em "n" lanca; "-n" devolve true para o passo falhar.
        bool at(int step) const {
            if (point == step) { throw Crash(); }
            return point == -step;
        }
    };

    // Ausente so vale como apagado na pasta certa.
    bool removeTrash(const Folder& folder, const std::string& name, uint64_t size, int64_t mtime, bool here, bool fail) {
        std::string trash = name + TRASH;
        if (!folder.exists(trash)) { return here; }
        if (fail || !matches(folder, trash, size, mtime)) { return false; }
        return ::unlinkat(folder.fd, trash.c_str(), 0) == 0 || errno == ENOENT;
    }

    enum class Finish { Done, IndexPending, Stuck };

    // Conclui uma entrada "committed". So apaga .rldel.
    Finish finish(const std::string& dataDir, AnnotationStore& annotations, const Folder& folder, Entry& e,
        bool activePresent, const Faults& faults) {
        const bool here = sameFolder(folder, e);
        // Outra pasta no mesmo caminho: nem a anotacao e marcada.
        if (!here && !matches(folder, e.metadata + TRASH, e.metadataSize, e.metadataMtimeNs)
            && (e.audio.empty() || !matches(folder, e.audio + TRASH, e.audioSize, e.audioMtimeNs))) {
            return Finish::Stuck;
        }
        bool annotationSaved = true;
        bool failAnnotation = faults.at(5);
        if (e.markAnnotation) {
            RecordingSummary item;
            item.recordingId = e.recordingId;
            item.audioFile = e.audio;
            item.startUtcMs = e.startUtcMs;
            item.frequencyHz = e.frequencyHz;
            item.mode = e.mode;
            int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            annotations.markDeleted(item, now);
            annotationSaved = !failAnnotation && annotations.flush().ok;
        }
        bool failJson = faults.at(6);
        bool removed = removeTrash(folder, e.metadata, e.metadataSize, e.metadataMtimeNs, here, failJson);
        bool failAudio = faults.at(7);
        if (!e.audio.empty()) { removed = removeTrash(folder, e.audio, e.audioSize, e.audioMtimeNs, here, failAudio) && removed; }
        removed = folder.sync() && removed;
        if (!removed) { return Finish::Stuck; }

        bool failIndex = faults.at(8);
        IndexUpdate update = failIndex ? IndexUpdate::Failed
            : removeIndexEntry(e.folder, { e.recordingId, e.metadata, e.audio }, activePresent);
        bool indexed = update == IndexUpdate::Updated || update == IndexUpdate::NothingToDo;

        bool failClear = faults.at(9);
        Entry next = e;
        if (!annotationSaved) { next.phase = "committed"; }
        else if (!indexed) { next.phase = "index"; }
        else { next.phase.clear(); }
        // Se o diario nao puder ser atualizado, recover() repete: tudo aqui e idempotente.
        // O marcador so sai depois de o diario deixar de precisar dele.
        if (!failClear && storeEntry(dataDir, next) && next.phase != "committed") { removeMarker(folder, e); }
        return indexed ? Finish::Done : Finish::IndexPending;
    }

}

DeletionService::DeletionService(std::string dataDir, AnnotationStore& annotations, const Catalog* catalog)
    : dataDir(std::move(dataDir)), annotations(annotations), catalog(catalog) {}

void DeletionService::setFailurePoint(int step) { failurePoint = step; }

DeletePlan DeletionService::plan(const std::string& folder, const RecordingSummary& item,
    const std::atomic<bool>* cancel) const {
    Inspection out = inspect(folder, item, { catalog, folder, cancel });
    lastRead = out.others.read;
    return out.plan;
}

DeleteResult DeletionService::execute(const DeletePlan& confirmed) {
    std::lock_guard<std::mutex> lock(journalMutex);
    auto result = [](DeleteOutcome outcome, std::string message) { return DeleteResult { outcome, std::move(message) }; };
    if (!confirmed.allowed()) { return result(DeleteOutcome::Blocked, confirmed.blockMessage); }

    Inspection now = inspect(confirmed.folder, confirmed.item, { catalog, confirmed.folder, nullptr });
    lastRead = now.others.read;
    const DeletePlan& plan = now.plan;
    if (!plan.allowed()) { return result(DeleteOutcome::Blocked, plan.blockMessage); }
    const bool stableInodes = !unstableInodes && hasStableInodes(plan.folder);
    if (plan.metadataBytes != confirmed.metadataBytes || plan.metadataSize != confirmed.metadataSize
        || plan.metadataMtimeNs != confirmed.metadataMtimeNs || plan.bytesFreed != confirmed.bytesFreed
        || plan.item.audioFile != confirmed.item.audioFile || plan.audioSize != confirmed.audioSize
        || plan.audioMtimeNs != confirmed.audioMtimeNs || (stableInodes && plan.audioInode != confirmed.audioInode)) {
        return result(DeleteOutcome::Blocked, "A gravação mudou e não foi excluída.");
    }
    Folder folder(plan.folder);
    if (folder.fd < 0) { return result(DeleteOutcome::Blocked, "A pasta das gravações não está disponível."); }

    Entry e;
    e.folder = normalized(plan.folder);
    e.metadata = plan.item.metadataFile;
    e.audio = plan.item.audioFile;
    e.recordingId = plan.item.recordingId;
    e.phase = "prepared";
    e.metadataSize = plan.metadataSize;
    e.metadataMtimeNs = plan.metadataMtimeNs;
    if (!e.audio.empty()) {
        e.audioSize = (uint64_t)now.audioInfo.st_size;
        e.audioMtimeNs = mtimeNs(now.audioInfo);
    }
    e.markAnnotation = !now.others.sameId;     // outra copia do mesmo id continua valendo
    e.startUtcMs = plan.item.startUtcMs;
    e.frequencyHz = plan.item.frequencyHz;
    e.mode = plan.item.mode;

    json entries;
    Status journal = loadJournal(dataDir, entries);
    if (!journal) { return result(DeleteOutcome::Blocked, journal.message + ". Nada foi excluído."); }
    for (const auto& other : entries) {
        if (stringAt(other, "folder") == e.folder && stringAt(other, "phase") != "index"
            && (e.sameTarget(other) || (!e.audio.empty() && stringAt(other, "audio") == e.audio))) {
            return result(DeleteOutcome::Blocked, "Há uma exclusão pendente para este arquivo. Atualize a biblioteca.");
        }
    }

    Faults faults { failurePoint };
    bool jsonMoved = false, audioMoved = false;
    auto undo = [&](const char* why) {
        bool clean = true;
        if (audioMoved) { clean = folder.move(e.audio + TRASH, e.audio); }
        if (jsonMoved) { clean = folder.move(e.metadata + TRASH, e.metadata) && clean; }
        clean = folder.sync() && clean;
        if (!clean) {
            return result(DeleteOutcome::NeedsRecovery, std::string(why) + " A recuperação será feita na próxima abertura.");
        }
        Entry done = e;
        done.phase.clear();
        // Se falhar, recover() ve que nada falta.
        if (storeEntry(dataDir, done)) { removeMarker(folder, e); }
        return result(DeleteOutcome::RolledBack, std::string(why) + " Nada mudou.");
    };

    try {
        bool failPrepare = faults.at(1);
        e.marker = newMarkerName();
        if (failPrepare || !createMarker(folder, e.marker) || !storeEntry(dataDir, e)) {
            removeMarker(folder, e);
            return result(DeleteOutcome::Blocked, "Não foi possível registrar a exclusão. Nada mudou.");
        }
        bool failJson = faults.at(2);
        if (failJson || !folder.move(e.metadata, e.metadata + TRASH)) { return undo("Não foi possível excluir."); }
        jsonMoved = true;
        if (!folder.sync()) { return undo("Não foi possível excluir."); }
        bool failAudio = faults.at(3);
        if (!e.audio.empty()) {
            if (failAudio || !folder.move(e.audio, e.audio + TRASH)) { return undo("Não foi possível excluir o áudio."); }
            audioMoved = true;
            if (!folder.sync()) { return undo("Não foi possível excluir o áudio."); }
        }
        bool failCommit = faults.at(4);
        // O SDR++ pode ter escrito entre a verificacao e a renomeacao.
        Opt<std::string> renamed = folder.read(e.metadata + TRASH);
        if (!renamed || *renamed != plan.metadataBytes || folder.exists(e.metadata)
            || (audioMoved && (!matches(folder, e.audio + TRASH, e.audioSize, e.audioMtimeNs) || folder.exists(e.audio)))) {
            return undo("A gravação mudou e não foi excluída.");
        }
        e.phase = "committed";
        if (failCommit || !storeEntry(dataDir, e)) {
            // A escrita pode ter chegado ao disco: volta a "prepared" antes de desfazer.
            e.phase = "prepared";
            (void)storeEntry(dataDir, e);
            return undo("Não foi possível confirmar a exclusão.");
        }

        switch (finish(dataDir, annotations, folder, e, now.others.active, faults)) {
        case Finish::Done: return result(DeleteOutcome::Deleted, "Gravação excluída.");
        case Finish::IndexPending:
            return result(DeleteOutcome::DeletedIndexPending, "Gravação excluída. O índice será ajustado depois.");
        case Finish::Stuck: break;
        }
        return result(DeleteOutcome::NeedsRecovery, "A exclusão será concluída na próxima abertura.");
    }
    catch (const Crash&) {
        return result(DeleteOutcome::NeedsRecovery, "A exclusão será concluída na próxima abertura.");
    }
}

Status DeletionService::recover(const std::string& folderPath, bool activeRecordingPresent) {
    std::lock_guard<std::mutex> lock(journalMutex);
    json entries;
    Status journal = loadJournal(dataDir, entries);
    if (!journal) { return journal; }
    if (entries.empty()) { return Status::success(); }
    std::string wanted = normalized(folderPath);
    std::string pending;
    int others = 0;
    for (const auto& raw : entries) {
        Opt<Entry> parsed = Entry::fromJson(raw);
        if (!parsed) { continue; }
        Entry e = *parsed;
        const bool current = e.folder == wanted;
        auto wait = [&](const char* why) {
            if (pending.empty()) { pending = std::string(why) + " em " + e.folder + ": " + e.metadata; }
            else { ++others; }
        };
        Folder folder(e.folder);
        if (folder.fd < 0) {
            if (current || e.phase != "index") { wait("Exclusão pendente (pasta indisponível)"); }
            continue;
        }
        // Em outra pasta nao se sabe se ha gravacao ativa: o JSONL espera.
        const bool active = current ? activeRecordingPresent : true;
        Entry cleared = e;
        cleared.phase.clear();
        auto done = [&]() {
            if (storeEntry(dataDir, cleared)) { removeMarker(folder, e); }
        };

        bool leftovers = folder.exists(e.metadata + TRASH) || (!e.audio.empty() && folder.exists(e.audio + TRASH));
        if (e.phase == "prepared") {
            if (restore(folder, e)) { done(); }
            else { wait("Uma exclusão interrompida ainda não pôde ser desfeita"); }
        }
        else if (!leftovers && folder.exists(e.metadata)) {
            // Desfeita antes, ou a gravacao foi restaurada depois: nada a apagar.
            // Em "committed", so na pasta certa: em outra, o resto ficaria orfao.
            if (e.phase == "index" || sameFolder(folder, e)) { done(); }
            else { wait("Exclusão pendente (a pasta parece outra)"); }
        }
        else if (e.phase == "committed") {
            if (finish(dataDir, annotations, folder, e, active, Faults()) == Finish::Stuck) {
                wait("Uma exclusão ainda não pôde ser concluída");
            }
        }
        else {
            IndexUpdate update = removeIndexEntry(e.folder, { e.recordingId, e.metadata, e.audio }, active);
            if (update == IndexUpdate::Updated || update == IndexUpdate::NothingToDo) { done(); }
        }
    }
    if (pending.empty()) { return Status::success(); }
    if (others) { pending += " (e mais " + std::to_string(others) + ")"; }
    return Status::failure(pending);
}

}
