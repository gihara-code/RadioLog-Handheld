#include "core/csv_export.h"

#include "core/fs_util.h"
#include "core/json_read.h"

#include <json.hpp>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <initializer_list>
#include <sys/stat.h>
#include <unistd.h>

namespace radiolog {

std::string csvField(const std::string& value) {
    bool quote = value.find_first_of(",\"\r\n") != std::string::npos
        || (!value.empty() && (value.front() == ' ' || value.back() == ' '));
    if (!quote) { return value; }
    std::string out = "\"";
    for (char c : value) {
        if (c == '"') { out += '"'; }
        out += c;
    }
    return out + "\"";
}

namespace {

    using nlohmann::json;

    const char* const HEADER =
        "recording_id,session_id,part,state,finalization_reason,audio_file,metadata_file,audio_present,"
        "format,size_bytes,start_utc,end_utc,utc_offset_minutes,duration_s,sample_rate_hz,channels,"
        "bitrate_kbps,preroll_recorded_s,peak_dbfs,rms_dbfs,dropped_samples,clipped_samples,capture_gain_db,"
        "frequency_hz,center_frequency_hz,band,mode,filter_bandwidth_hz,source,tuner_gain_db,ppm,"
        "squelch_enabled,squelch_level_db,tuner_agc,rtl_agc,bias_tee,iq_sample_rate_hz,"
        "level_unit,level_min,level_max,level_mean,noise_floor_min,noise_floor_max,noise_floor_mean,"
        "snr_unit,snr_min,snr_max,snr_mean,signal_losses,audio_interruptions,"
        "station_name,memory_name,callsign,country,language,service,transmission_type,"
        "rds_pi,rds_ps,rds_pty,rds_radiotext,dongle_product,dongle_tuner,device_model,"
        "software_application,software_version,sdrpp_version,"
        "antenna_type,antenna_model,antenna_length_m,antenna_orientation,"
        "location_name,latitude,longitude,altitude_m,maidenhead,event_count,"
        "station_file_station,station_file_locality,station_file_operator,station_file_equipment,"
        "station_file_antenna,station_file_rating,station_file_sinpo,station_file_tags,station_file_comments,"
        "user_station,user_country,user_language,user_sinpo_s,user_sinpo_i,user_sinpo_n,user_sinpo_p,"
        "user_sinpo_o,user_rating,user_tags,user_comments,user_updated_utc,deleted_utc\r\n";

    const json* lookup(const json& document, std::initializer_list<const char*> path) {
        const json* at = &document;
        for (const char* key : path) {
            if (!at->is_object()) { return nullptr; }
            auto it = at->find(key);
            if (it == at->end()) { return nullptr; }
            at = &*it;
        }
        return at;
    }

    // Numero no formato do JSON (ponto, sem unidade); ausente ou null = vazio.
    std::string text(const json& document, std::initializer_list<const char*> path) {
        const json* value = lookup(document, path);
        if (!value) { return {}; }
        if (value->is_string()) { return value->get<std::string>(); }
        if (value->is_null()) { return {}; }
        if ((value->is_array() || value->is_object()) && value->empty()) { return {}; }
        return value->dump(-1, ' ', false, json::error_handler_t::replace);
    }

    std::string isoUtc(int64_t ms) {
        time_t seconds = (time_t)(ms / 1000);
        int rest = (int)(ms % 1000);
        if (rest < 0) {
            rest += 1000;
            --seconds;
        }
        struct tm parts;
        if (!gmtime_r(&seconds, &parts)) { return {}; }
        char out[64];
        std::snprintf(out, sizeof(out), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", parts.tm_year + 1900, parts.tm_mon + 1,
            parts.tm_mday, parts.tm_hour, parts.tm_min, parts.tm_sec, rest);
        return out;
    }

    // Tudo o que diz onde a escuta foi feita: colunas apagadas em CsvLocation::Omit.
    const std::initializer_list<const char*> LOCATION_PATHS[] = {
        { "location", "station_name" }, { "location", "locality" }, { "location", "latitude" },
        { "location", "longitude" }, { "location", "altitude_m" }, { "location", "maidenhead" },
        { "manual", "locality" },
    };

    bool hasLocation(const json& document) {
        for (const auto& path : LOCATION_PATHS) {
            if (!text(document, path).empty()) { return true; }
        }
        return false;
    }

    std::string row(const RecordingSummary& item, const json& doc, const std::string& folder, const Opt<Annotation>& note,
        bool omitLocation = false) {
        std::vector<std::string> f;
        auto add = [&](const std::string& value) { f.push_back(value); };
        auto from = [&](std::initializer_list<const char*> path) { f.push_back(text(doc, path)); };

        std::string part = text(doc, { "part" });
        add(item.recordingId);
        add(!doc.empty() ? text(doc, { "session_id" }) : item.sessionId);
        add(part);
        from({ "state" });
        from({ "finalization", "reason" });

        std::string audio = !item.audioFile.empty() ? item.audioFile : text(doc, { "audio_file" });
        Opt<FileStat> stat;
        if (!item.audioFile.empty() && isPlainFileName(item.audioFile)) { stat = statFile(joinPath(folder, item.audioFile)); }
        add(audio);
        add(item.metadataFile);
        add(stat && stat->regular ? "true" : "false");
        from({ "audio", "format" });
        from({ "size_bytes" });
        from({ "time", "start_utc" });
        from({ "time", "end_utc" });
        from({ "time", "utc_offset_minutes" });
        from({ "time", "duration_s" });
        for (const char* key : { "sample_rate_hz", "channels", "bitrate_kbps", "preroll_recorded_s", "peak_dbfs", "rms_dbfs", "dropped_samples", "clipped_samples", "capture_gain_db" }) {
            from({ "audio", key });
        }
        for (const char* key : { "tuned_frequency_hz", "center_frequency_hz", "band", "mode", "filter_bandwidth_hz", "source", "tuner_gain_db", "ppm",
                 "squelch_enabled", "squelch_level_db", "tuner_agc", "rtl_agc", "bias_tee", "iq_sample_rate_hz" }) {
            from({ "rf", key });
        }
        for (const char* key : { "level_unit", "level_min", "level_max", "level_mean", "noise_floor_min", "noise_floor_max",
                 "noise_floor_mean", "snr_unit", "snr_min", "snr_max", "snr_mean", "signal_losses", "audio_interruptions" }) {
            from({ "signal", key });
        }
        for (const char* key : { "name", "memory_name", "callsign", "country", "language", "service", "transmission_type" }) {
            from({ "station", key });
        }
        for (const char* key : { "pi", "ps", "pty", "radiotext" }) { from({ "station", "rds", key }); }
        // O numero de serie do dongle nunca sai.
        from({ "receiver_hardware", "dongle", "product" });
        from({ "receiver_hardware", "dongle", "tuner" });
        from({ "receiver_hardware", "device_model" });
        for (const char* key : { "application", "version", "sdrpp_version" }) { from({ "software", key }); }
        for (const char* key : { "type", "model", "length_m", "orientation" }) { from({ "antenna", key }); }
        std::string place = text(doc, { "location", "station_name" });
        add(omitLocation ? std::string() : !place.empty() ? place : text(doc, { "location", "locality" }));
        for (const char* key : { "latitude", "longitude", "altitude_m", "maidenhead" }) {
            add(omitLocation ? std::string() : text(doc, { "location", key }));
        }
        const json* events = lookup(doc, { "events" });
        add(events && events->is_array() ? std::to_string(events->size()) : std::string());
        for (const char* key : { "station", "locality", "operator", "equipment", "antenna", "rating", "sinpo", "tags", "comments" }) {
            add(omitLocation && std::strcmp(key, "locality") == 0 ? std::string() : text(doc, { "manual", key }));
        }

        Annotation a = note.value_or(Annotation());
        add(a.station.value_or(""));
        add(a.country.value_or(""));
        add(a.language.value_or(""));
        for (const auto& value : a.sinpo) { add(value ? std::to_string(*value) : std::string()); }
        add(a.rating ? std::to_string(*a.rating) : std::string());
        std::string tags;
        for (const auto& tag : a.tags) { tags += (tags.empty() ? "" : "; ") + tag; }
        add(tags);
        add(a.comments.value_or(""));
        add(note && a.updatedUtcMs ? isoUtc(a.updatedUtcMs) : std::string());
        add(a.deletedUtcMs ? isoUtc(*a.deletedUtcMs) : std::string());

        std::string out;
        for (size_t i = 0; i < f.size(); ++i) {
            if (i) { out += ','; }
            out += csvField(f[i]);
        }
        return out + "\r\n";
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

}

CsvResult exportCsv(const CatalogSnapshot& catalog, const Catalog& source, const AnnotationStore& annotations,
    const std::vector<size_t>& items, const std::atomic<bool>& cancel, const std::function<void(int done)>& progress,
    bool includeDeleted, CsvLocation location) {
    (void)source;   // le o JSON direto: a coluna usa o valor original, nao o texto da tela
    CsvResult result;
    auto systemFailure = [&](int error) {
        result.status = Status::failure(std::string("Não foi possível exportar o CSV: ") + std::strerror(error));
        result.fileName.clear();
        result.rows = 0;
        return result;
    };

    // Antes de criar qualquer arquivo, pelo JSON como esta agora no disco.
    if (location == CsvLocation::Ask) {
        for (size_t index : items) {
            if (cancel) {
                result.status = Status::failure("Exportação cancelada");
                return result;
            }
            if (index >= catalog.items.size()) { continue; }
            const RecordingSummary& item = catalog.items[index];
            if ((item.warnings & WarnUnreadable) || !isPlainFileName(item.metadataFile)) { continue; }
            Opt<std::string> bytes = readFile(joinPath(catalog.folder, item.metadataFile));
            json parsed;
            if (bytes && parseJsonTolerant(*bytes, parsed) && parsed.is_object() && hasLocation(parsed)) {
                result.needsLocationChoice = true;
                result.status = Status::failure("As gravações têm localização: escolha se ela vai no CSV");
                return result;
            }
        }
    }

    time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &local);

    // Reserva o nome final com O_EXCL (vale em exFAT, sem link()): nunca sobrescreve.
    std::string name, path;
    for (int attempt = 1;; ++attempt) {
        name = std::string("radiolog_export_") + stamp + (attempt > 1 ? "_" + std::to_string(attempt) : "") + ".csv";
        path = joinPath(catalog.folder, name);
        int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd >= 0) {
            ::close(fd);
            break;
        }
        if (errno != EEXIST || attempt >= 1000) { return systemFailure(errno); }
    }

    std::string temporary = path + ".XXXXXX";
    int fd = ::mkstemp(&temporary[0]);
    if (fd < 0) {
        int error = errno;
        ::unlink(path.c_str());
        return systemFailure(error);
    }
    (void)::fchmod(fd, 0644);
    auto abandon = [&]() {
        if (fd >= 0) { ::close(fd); }
        ::unlink(temporary.c_str());
        ::unlink(path.c_str());
    };

    bool ok = writeAll(fd, HEADER);
    int done = 0;
    for (size_t index : items) {
        if (!ok) { break; }
        if (cancel) {
            abandon();
            result.status = Status::failure("Exportação cancelada");
            result.rows = 0;
            return result;
        }
        if (index < catalog.items.size()) {
            const RecordingSummary& item = catalog.items[index];
            json document = json::object();
            bool readable = false;
            if (isPlainFileName(item.metadataFile)) {
                Opt<std::string> bytes = readFile(joinPath(catalog.folder, item.metadataFile));
                if (bytes) {
                    json parsed;
                    if (parseJsonTolerant(*bytes, parsed) && parsed.is_object()) {
                        document = std::move(parsed);
                        readable = true;
                    }
                }
            }
            // Passou a ter localizacao depois da conferencia: nunca sem escolha.
            if (location == CsvLocation::Ask && hasLocation(document)) {
                abandon();
                result.needsLocationChoice = true;
                result.status = Status::failure("As gravações têm localização: escolha se ela vai no CSV");
                result.rows = 0;
                return result;
            }
            // Ja ilegivel na varredura: sai com o que se sabe do arquivo.
            if (item.warnings & WarnUnreadable) { document = json::object(); }
            else if (!readable) {
                ++result.skipped;
                if (progress) { progress(++done); }
                continue;
            }
            Opt<Annotation> note;
            if (!item.recordingId.empty()) { note = annotations.get(item.recordingId); }
            ok = writeAll(fd, row(item, document, catalog.folder, note, location == CsvLocation::Omit));
            if (ok) { ++result.rows; }
        }
        if (progress) { progress(++done); }
    }
    // Anotacoes de gravacoes excluidas: so o que ficou registrado na exclusao.
    if (ok && includeDeleted) {
        for (const Annotation& note : annotations.deletedOnes()) {
            if (cancel || !ok) { break; }
            RecordingSummary item;
            item.recordingId = note.recordingId;
            json document = json::object();
            if (note.deletedAudioFile) { document["audio_file"] = *note.deletedAudioFile; }
            if (note.deletedStartUtcMs) { document["time"]["start_utc"] = isoUtc(*note.deletedStartUtcMs); }
            if (note.deletedFrequencyHz) {
                // Hz inteiros, como no JSON do SDR++ (sem "6000000.0").
                double hz = *note.deletedFrequencyHz;
                json& out = document["rf"]["tuned_frequency_hz"];
                if (hz >= 0 && hz < 1e15 && hz == (double)(int64_t)hz) { out = (int64_t)hz; }
                else { out = hz; }
            }
            if (note.deletedMode) { document["rf"]["mode"] = *note.deletedMode; }
            ok = writeAll(fd, row(item, document, catalog.folder, note));
            if (ok) { ++result.rows; }
        }
    }
    if (ok) { ok = ::fsync(fd) == 0; }
    int error = errno;
    if (::close(fd) != 0 && ok) {
        ok = false;
        error = errno;
    }
    fd = -1;
    if (ok && ::rename(temporary.c_str(), path.c_str()) != 0) {
        ok = false;
        error = errno;
    }
    if (!ok) {
        abandon();
        return systemFailure(error);
    }
    result.status = syncDirectory(catalog.folder);
    result.fileName = name;
    return result;
}

}
