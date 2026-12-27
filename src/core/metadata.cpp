#include "core/metadata.h"
#include "core/format.h"
#include "core/fs_util.h"
#include "core/json_read.h"

#include <json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace radiolog {

using nlohmann::json;

bool parseJsonTolerant(const std::string& text, json& out) {
    out = json::parse(text, nullptr, false);
    if (!out.is_discarded()) { return true; }
    std::string clean = sanitizeUtf8(text);
    if (clean == text) { return false; }
    out = json::parse(clean, nullptr, false);
    return !out.is_discarded();
}

namespace {

    const char* const SCHEMA = "sdrpp-handheld.recording";
    constexpr size_t MAX_EVENTS = 5000;

    // Valor no caminho "a.b.c"; nullptr = ausente ou null.
    const json* find(const json& document, const char* path) {
        const json* node = &document;
        std::string key;
        for (const char* c = path;; ++c) {
            if (*c && *c != '.') {
                key += *c;
                continue;
            }
            if (!node->is_object()) { return nullptr; }
            auto it = node->find(key);
            if (it == node->end() || it->is_null()) { return nullptr; }
            node = &*it;
            key.clear();
            if (!*c) { return node; }
        }
    }

    // Os leitores abaixo marcam "bad" quando o valor existe com tipo errado.
    Opt<std::string> text(const json& document, const char* path, bool& bad) {
        const json* node = find(document, path);
        if (!node) { return std::nullopt; }
        if (!node->is_string()) {
            bad = true;
            return std::nullopt;
        }
        const std::string& value = node->get_ref<const std::string&>();
        if (value.empty()) { return std::nullopt; }
        return value;
    }

    Opt<double> number(const json& document, const char* path, bool& bad) {
        const json* node = find(document, path);
        if (!node) { return std::nullopt; }
        if (!node->is_number()) {
            bad = true;
            return std::nullopt;
        }
        double value = node->get<double>();
        if (!std::isfinite(value)) {
            bad = true;
            return std::nullopt;
        }
        return value;
    }

    Opt<int64_t> integer(const json& document, const char* path, int64_t low, int64_t high, bool& bad) {
        Opt<double> value = number(document, path, bad);
        if (!value) { return std::nullopt; }
        if (*value < (double)low || *value > (double)high || std::floor(*value) != *value) {
            bad = true;
            return std::nullopt;
        }
        return (int64_t)*value;
    }

    enum class Kind { Text, Number, Frequency, Kilo, Flag, Duration, Bytes, Utc, List, Reason, State, Band, Offset };

    struct FieldSpec {
        DetailSection section;
        const char* key;
        const char* label;
        Kind kind;
        int decimals;
        const char* unit;       // "@level"/"@snr": unidade informada pelo arquivo
    };

    using S = DetailSection;

    // Ordem das telas (docs/requirements.md).
    const FieldSpec FIELDS[] = {
        { S::Recording, "state", "Estado", Kind::State, 0, "" },
        { S::Recording, "finalization.reason", "Motivo do encerramento", Kind::Reason, 0, "" },
        { S::Recording, "finalization.finalized", "Arquivo fechado normalmente", Kind::Flag, 0, "" },
        { S::Recording, "finalization.recovered", "Recuperada após interrupção", Kind::Flag, 0, "" },
        { S::Recording, "time.start_local", "Início", Kind::Utc, 0, "" },
        { S::Recording, "time.start_utc", "Início (UTC)", Kind::Utc, 0, "" },
        { S::Recording, "time.end_utc", "Fim (UTC)", Kind::Utc, 0, "" },
        { S::Recording, "time.utc_offset_minutes", "Fuso", Kind::Offset, 0, "" },
        { S::Recording, "time.duration_s", "Duração", Kind::Duration, 0, "" },
        { S::Recording, "audio_file", "Arquivo de áudio", Kind::Text, 0, "" },
        { S::Recording, "metadata_file", "Arquivo de metadados", Kind::Text, 0, "" },
        { S::Recording, "size_bytes", "Tamanho", Kind::Bytes, 0, "" },
        { S::Recording, "audio.format", "Formato", Kind::Text, 0, "" },
        { S::Recording, "audio.encoder", "Codificador", Kind::Text, 0, "" },
        { S::Recording, "audio.encoder_version", "Versão do codificador", Kind::Text, 0, "" },
        { S::Recording, "audio.bitrate_kbps", "Taxa de bits", Kind::Number, 0, "kbps" },
        { S::Recording, "audio.flac_level", "Nível FLAC", Kind::Number, 0, "" },
        { S::Recording, "audio.sample_rate_hz", "Taxa de amostragem", Kind::Number, 0, "Hz" },
        { S::Recording, "audio.input_sample_rate_hz", "Taxa de entrada", Kind::Number, 0, "Hz" },
        { S::Recording, "audio.channels", "Canais", Kind::Number, 0, "" },
        { S::Recording, "audio.bits_per_sample", "Bits por amostra", Kind::Number, 0, "bits" },
        { S::Recording, "audio.preroll_configured_s", "Pré-gravação configurada", Kind::Number, 1, "s" },
        { S::Recording, "audio.preroll_recorded_s", "Pré-gravação incluída", Kind::Number, 1, "s" },
        { S::Recording, "audio.peak_dbfs", "Pico do áudio", Kind::Number, 1, "dBFS" },
        { S::Recording, "audio.rms_dbfs", "Nível médio do áudio (RMS)", Kind::Number, 1, "dBFS" },
        { S::Recording, "audio.capture_gain_db", "Ganho aplicado na gravação", Kind::Number, 0, "dB" },
        { S::Recording, "audio.clipped_samples", "Amostras saturadas", Kind::Number, 0, "" },
        { S::Recording, "audio.dropped_samples", "Amostras perdidas", Kind::Number, 0, "" },
        { S::Recording, "manual.rating", "Avaliação", Kind::Text, 0, "" },
        { S::Recording, "manual.sinpo", "SINPO", Kind::Text, 0, "" },
        { S::Recording, "manual.tags", "Etiquetas", Kind::List, 0, "" },
        { S::Recording, "manual.comments", "Comentários", Kind::Text, 0, "" },

        { S::RadioFrequency, "rf.tuned_frequency_hz", "Frequência sintonizada", Kind::Frequency, 0, "" },
        { S::RadioFrequency, "rf.center_frequency_hz", "Frequência central", Kind::Frequency, 0, "" },
        { S::RadioFrequency, "rf.band", "Banda", Kind::Band, 0, "" },
        { S::RadioFrequency, "rf.mode", "Modo", Kind::Text, 0, "" },
        { S::RadioFrequency, "rf.filter_bandwidth_hz", "Largura do filtro", Kind::Kilo, 1, "kHz" },
        { S::RadioFrequency, "rf.squelch_enabled", "Silenciador", Kind::Flag, 0, "" },
        { S::RadioFrequency, "rf.squelch_level_db", "Nível do silenciador", Kind::Number, 1, "dB" },
        { S::RadioFrequency, "rf.deemphasis_us", "De-ênfase", Kind::Number, 0, "µs" },
        { S::RadioFrequency, "rf.stereo", "Estéreo", Kind::Flag, 0, "" },
        { S::RadioFrequency, "station.name", "Emissora (RDS)", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.memory_name", "Memória", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.callsign", "Indicativo", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.country", "País", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.language", "Idioma", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.service", "Serviço", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.transmission_type", "Tipo de transmissão", Kind::Text, 0, "" },
        { S::RadioFrequency, "station.notes", "Observações da emissora", Kind::Text, 0, "" },

        { S::Signal, "signal.level_last", "Nível (último)", Kind::Number, 1, "@level" },
        { S::Signal, "signal.level_min", "Nível mínimo", Kind::Number, 1, "@level" },
        { S::Signal, "signal.level_max", "Nível máximo", Kind::Number, 1, "@level" },
        { S::Signal, "signal.level_mean", "Nível médio", Kind::Number, 1, "@level" },
        { S::Signal, "signal.level_unit", "Unidade de nível (não calibrado)", Kind::Text, 0, "" },
        { S::Signal, "signal.level_source", "Origem do nível", Kind::Text, 0, "" },
        { S::Signal, "signal.noise_floor_min", "Ruído mínimo", Kind::Number, 1, "@level" },
        { S::Signal, "signal.noise_floor_max", "Ruído máximo", Kind::Number, 1, "@level" },
        { S::Signal, "signal.noise_floor_mean", "Ruído médio", Kind::Number, 1, "@level" },
        { S::Signal, "signal.snr_last", "SNR (último)", Kind::Number, 1, "@snr" },
        { S::Signal, "signal.snr_min", "SNR mínimo", Kind::Number, 1, "@snr" },
        { S::Signal, "signal.snr_max", "SNR máximo", Kind::Number, 1, "@snr" },
        { S::Signal, "signal.snr_mean", "SNR médio", Kind::Number, 1, "@snr" },
        { S::Signal, "signal.snr_unit", "Unidade de SNR", Kind::Text, 0, "" },
        { S::Signal, "signal.snr_source", "Origem do SNR", Kind::Text, 0, "" },
        { S::Signal, "signal.samples", "Medições", Kind::Number, 0, "" },
        { S::Signal, "signal.signal_losses", "Perdas de sinal", Kind::Number, 0, "" },
        { S::Signal, "signal.audio_interruptions", "Interrupções de áudio", Kind::Number, 0, "" },

        { S::Rds, "rf.rds_enabled", "RDS ligado", Kind::Flag, 0, "" },
        { S::Rds, "station.rds.pi", "PI", Kind::Text, 0, "" },
        { S::Rds, "station.rds.ps", "Nome (PS)", Kind::Text, 0, "" },
        { S::Rds, "station.rds.pty", "Tipo de programa (PTY)", Kind::Number, 0, "" },
        { S::Rds, "station.rds.radiotext", "Radiotexto", Kind::Text, 0, "" },
        { S::Rds, "station.rds.alternate_frequencies_hz", "Frequências alternativas", Kind::List, 0, "" },

        { S::SdrReceiver, "rf.source", "Fonte", Kind::Text, 0, "" },
        { S::SdrReceiver, "rf.iq_sample_rate_hz", "Taxa IQ", Kind::Number, 0, "Hz" },
        { S::SdrReceiver, "rf.tuner_gain_db", "Ganho do sintonizador", Kind::Number, 1, "dB" },
        { S::SdrReceiver, "rf.tuner_agc", "AGC do sintonizador", Kind::Flag, 0, "" },
        { S::SdrReceiver, "rf.rtl_agc", "AGC do RTL", Kind::Flag, 0, "" },
        { S::SdrReceiver, "rf.offset_tuning", "Sintonia com deslocamento", Kind::Flag, 0, "" },
        { S::SdrReceiver, "rf.direct_sampling", "Amostragem direta", Kind::Number, 0, "" },
        { S::SdrReceiver, "rf.ppm", "Correção", Kind::Number, 0, "ppm" },
        { S::SdrReceiver, "rf.bias_tee", "Bias-tee", Kind::Flag, 0, "" },
        { S::SdrReceiver, "receiver_hardware.dongle.manufacturer", "Fabricante do receptor", Kind::Text, 0, "" },
        { S::SdrReceiver, "receiver_hardware.dongle.product", "Receptor", Kind::Text, 0, "" },
        { S::SdrReceiver, "receiver_hardware.dongle.tuner", "Sintonizador", Kind::Text, 0, "" },
        { S::SdrReceiver, "receiver_hardware.dongle.usb_id", "Identificador USB", Kind::Text, 0, "" },
        { S::SdrReceiver, "receiver_hardware.dongle.serial", "Número de série", Kind::Text, 0, "" },

        { S::Equipment, "receiver_hardware.device_model", "Aparelho", Kind::Text, 0, "" },
        { S::Equipment, "receiver_hardware.board", "Placa", Kind::Text, 0, "" },
        { S::Equipment, "receiver_hardware.soc", "SoC", Kind::Text, 0, "" },
        { S::Equipment, "receiver_hardware.architecture", "Arquitetura", Kind::Text, 0, "" },
        { S::Equipment, "receiver_hardware.controller_profile", "Perfil de controle", Kind::Text, 0, "" },
        { S::Equipment, "software.application", "Programa", Kind::Text, 0, "" },
        { S::Equipment, "software.version", "Versão", Kind::Text, 0, "" },
        { S::Equipment, "software.sdrpp_version", "Versão do SDR++", Kind::Text, 0, "" },
        { S::Equipment, "software.git_commit", "Commit", Kind::Text, 0, "" },
        { S::Equipment, "software.os_name", "Sistema", Kind::Text, 0, "" },
        { S::Equipment, "software.os_version", "Versão do sistema", Kind::Text, 0, "" },
        { S::Equipment, "software.kernel", "Kernel", Kind::Text, 0, "" },
        { S::Equipment, "software.librtlsdr_version", "librtlsdr", Kind::Text, 0, "" },
        { S::Equipment, "manual.equipment", "Equipamento", Kind::Text, 0, "" },
        { S::Equipment, "manual.operator", "Operador", Kind::Text, 0, "" },

        { S::Antenna, "antenna.type", "Tipo", Kind::Text, 0, "" },
        { S::Antenna, "antenna.model", "Modelo", Kind::Text, 0, "" },
        { S::Antenna, "antenna.length_m", "Comprimento", Kind::Number, 2, "m" },
        { S::Antenna, "antenna.orientation", "Orientação", Kind::Text, 0, "" },
        { S::Antenna, "frontend.filters", "Filtros", Kind::List, 0, "" },
        { S::Antenna, "frontend.amplifiers", "Amplificadores", Kind::List, 0, "" },
        { S::Antenna, "manual.antenna", "Antena", Kind::Text, 0, "" },

        { S::Location, "location.station_name", "Local da estação", Kind::Text, 0, "" },
        { S::Location, "location.latitude", "Latitude", Kind::Number, 5, "°" },
        { S::Location, "location.longitude", "Longitude", Kind::Number, 5, "°" },
        { S::Location, "location.altitude_m", "Altitude", Kind::Number, 0, "m" },
        { S::Location, "location.accuracy_m", "Precisão", Kind::Number, 0, "m" },
        { S::Location, "location.locality", "Localidade", Kind::Text, 0, "" },
        { S::Location, "location.country", "País", Kind::Text, 0, "" },
        { S::Location, "location.source", "Origem da posição", Kind::Text, 0, "" },
        { S::Location, "location.maidenhead", "Maidenhead", Kind::Text, 0, "" },
        { S::Location, "manual.station", "Estação do ouvinte", Kind::Text, 0, "" },
        { S::Location, "manual.locality", "Localidade do ouvinte", Kind::Text, 0, "" },

        { S::Events, "events_truncated", "Lista de eventos cortada", Kind::Flag, 0, "" },

        { S::Session, "session_id", "Sessão", Kind::Text, 0, "" },
        { S::Session, "part", "Parte", Kind::Number, 0, "" },
        { S::Session, "recording_id", "Identificador da gravação", Kind::Text, 0, "" },
    };

    // Texto cru de um valor escalar; arrays e objetos ficam fora (sem recursao).
    Opt<std::string> scalar(const json& node) {
        if (node.is_string()) {
            const std::string& value = node.get_ref<const std::string&>();
            if (value.empty()) { return std::nullopt; }
            return value;
        }
        if (node.is_boolean() || node.is_number()) { return node.dump(); }
        return std::nullopt;
    }

    // Lista ou objeto onde se esperava um valor simples: JSON compacto e curto.
    std::string compact(const json& node) {
        constexpr size_t LIMIT = 200;
        std::string out = node.dump(-1, ' ', false, json::error_handler_t::replace);
        if (out.size() > LIMIT) {
            size_t end = LIMIT;
            while (end > 0 && ((unsigned char)out[end] & 0xC0) == 0x80) { --end; }
            out = out.substr(0, end) + "…";
        }
        return out;
    }

    bool hasContent(const json& node) { return (node.is_array() || node.is_object()) && !node.empty(); }

    std::string utcText(int64_t ms, int offsetMinutes) {
        time_t seconds = (time_t)(ms / 1000 - (ms % 1000 < 0 ? 1 : 0) + (int64_t)offsetMinutes * 60);
        std::tm parts{};
        if (!gmtime_r(&seconds, &parts)) { return TEXT_UNAVAILABLE; }
        char buffer[80];
        std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%04d %02d:%02d:%02d", parts.tm_mday, parts.tm_mon + 1,
            parts.tm_year + 1900, parts.tm_hour, parts.tm_min, parts.tm_sec);
        return buffer;
    }

    std::string offsetText(int minutes) {
        std::string out = minutes < 0 ? "UTC-" : "UTC+";
        int absolute = minutes < 0 ? -minutes : minutes;
        out += std::to_string(absolute / 60);
        if (absolute % 60) { out += (absolute % 60 < 10 ? ":0" : ":") + std::to_string(absolute % 60); }
        return out;
    }

    void fillField(const json& document, const FieldSpec& spec, DetailField& out) {
        if (spec.key == std::string("time.start_local")) {
            // Derivado: so para a tela.
            bool bad = false;
            Opt<std::string> start = text(document, "time.start_utc", bad);
            Opt<int64_t> offset = integer(document, "time.utc_offset_minutes", -1440, 1440, bad);
            Opt<int64_t> ms = start ? parseUtc(*start) : std::nullopt;
            if (ms && offset) { out.value = utcText(*ms, (int)*offset) + " (" + offsetText((int)*offset) + ")"; }
            return;
        }
        const json* node = find(document, spec.key);
        if (!node) { return; }
        if (hasContent(*node) && !(spec.kind == Kind::List && node->is_array())) {
            out.raw = compact(*node);
            out.value = out.raw;
            return;
        }

        if (spec.kind == Kind::List) {
            if (!node->is_array()) {
                out.raw = scalar(*node);
                out.value = out.raw;
                return;
            }
            std::string raw, shown;
            for (const json& item : *node) {
                Opt<std::string> piece = hasContent(item) ? Opt<std::string>(compact(item)) : scalar(item);
                if (!piece) { continue; }
                if (!raw.empty()) {
                    raw += "; ";
                    shown += "; ";
                }
                raw += *piece;
                if (std::string(spec.key) == "station.rds.alternate_frequencies_hz" && item.is_number()) {
                    FrequencyText f = formatFrequency(item.get<double>());
                    shown += f.value + f.extraHz + " " + f.unit;
                }
                else {
                    shown += *piece;
                }
            }
            if (!raw.empty()) {
                out.raw = raw;
                out.value = shown;
            }
            return;
        }

        switch (spec.kind) {
        case Kind::Offset:
            // Na tela "UTC-3"; o CSV continua em minutos.
            if (!node->is_number_integer() || node->get<double>() < -1440 || node->get<double>() > 1440) { return; }
            out.raw = node->dump();
            out.value = offsetText((int)node->get<int64_t>());
            return;
        case Kind::Flag:
            if (!node->is_boolean()) { return; }
            out.raw = node->dump();
            out.value = node->get<bool>() ? "Sim" : "Não";
            return;
        case Kind::Number:
        case Kind::Frequency:
        case Kind::Kilo:
        case Kind::Duration:
        case Kind::Bytes: {
            if (!node->is_number()) { return; }
            double value = node->get<double>();
            if (!std::isfinite(value)) { return; }
            if ((spec.kind == Kind::Duration || spec.kind == Kind::Bytes || spec.kind == Kind::Frequency) && (value < 0 || value > 1e18)) { return; }
            out.raw = node->dump();
            if (spec.kind == Kind::Frequency) {
                FrequencyText f = formatFrequency(value);
                out.value = f.value + f.extraHz + " " + f.unit;
                return;
            }
            if (spec.kind == Kind::Duration) {
                out.value = formatDuration(value);
                return;
            }
            if (spec.kind == Kind::Bytes) {
                out.value = formatBytes((uint64_t)value);
                return;
            }
            if (spec.kind == Kind::Kilo) { value /= 1000.0; }
            // Inteiros sem casas; "decimals" vale para os demais.
            std::string shown = formatNumber(value, spec.decimals);
            std::string unit = spec.unit;
            if (unit == "@level" || unit == "@snr") {
                bool bad = false;
                unit = text(document, unit == "@level" ? "signal.level_unit" : "signal.snr_unit", bad).value_or("");
            }
            if (unit == "°") { shown += unit; }
            else if (!unit.empty()) { shown += " " + unit; }
            out.value = shown;
            return;
        }
        default:
            break;
        }

        Opt<std::string> raw = scalar(*node);
        if (!raw) { return; }
        out.raw = raw;
        out.value = raw;
        if (spec.kind == Kind::Band && *raw == "NO BAND") { out.value = "Fora de faixa"; }
        else if (spec.kind == Kind::Reason) { out.value = reasonLabel(*raw); }
        else if (spec.kind == Kind::State) {
            if (*raw == "recording") { out.value = stateLabel(RecordingState::Active); }
            else if (*raw == "complete") { out.value = stateLabel(RecordingState::Complete); }
            else if (*raw == "incomplete") { out.value = stateLabel(RecordingState::Incomplete); }
        }
        else if (spec.kind == Kind::Utc) {
            if (Opt<int64_t> ms = parseUtc(*raw)) { out.value = utcText(*ms, 0) + " UTC"; }
        }
    }

    bool isUnsupportedVersion(const json& document) {
        bool bad = false;
        Opt<std::string> version = text(document, "schema_version", bad);
        if (!version) { return false; }
        return version->substr(0, version->find('.')) != "1";
    }

}

Opt<int64_t> parseUtc(const std::string& value) {
    static const char* const shape = "dddd-dd-ddTdd:dd:dd";
    if (value.size() < 20 || value.back() != 'Z') { return std::nullopt; }
    for (size_t i = 0; i < 19; ++i) {
        bool digit = value[i] >= '0' && value[i] <= '9';
        if (shape[i] == 'd' ? !digit : value[i] != shape[i]) { return std::nullopt; }
    }
    int millis = 0;
    if (value.size() > 20) {
        if (value[19] != '.' || value.size() == 21) { return std::nullopt; }
        int scale = 100;
        for (size_t i = 20; i + 1 < value.size(); ++i) {
            if (value[i] < '0' || value[i] > '9') { return std::nullopt; }
            millis += (value[i] - '0') * scale;
            scale /= 10;
        }
    }
    auto part = [&](size_t at, size_t length) {
        int out = 0;
        for (size_t i = at; i < at + length; ++i) { out = out * 10 + (value[i] - '0'); }
        return out;
    };
    int year = part(0, 4), month = part(5, 2), day = part(8, 2);
    int hour = part(11, 2), minute = part(14, 2), second = part(17, 2);
    if (month < 1 || month > 12 || hour > 23 || minute > 59 || second > 60) { return std::nullopt; }
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    static const int lengths[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (day < 1 || day > lengths[month - 1] + (month == 2 && leap ? 1 : 0)) { return std::nullopt; }
    // Dias desde 1970-01-01 no calendario gregoriano.
    int y = year - (month <= 2 ? 1 : 0);
    int era = (y >= 0 ? y : y - 399) / 400;
    int yearOfEra = y - era * 400;
    int dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    int64_t days = (int64_t)era * 146097 + dayOfEra - 719468;
    return (days * 86400 + hour * 3600 + minute * 60 + second) * 1000 + millis;
}

ParseResult parseSummary(const std::string& content, const std::string& metadataFile, RecordingSummary& out) {
    out = RecordingSummary();
    out.metadataFile = metadataFile;
    json document;
    if (!parseJsonTolerant(content, document)) {
        out.warnings = WarnUnreadable;
        return ParseResult::Corrupt;
    }
    bool bad = false;
    if (!document.is_object() || text(document, "schema", bad).value_or("") != SCHEMA) { return ParseResult::NotARecording; }

    if (isUnsupportedVersion(document)) {
        out.recordingId = text(document, "recording_id", bad).value_or("");
        out.warnings = WarnUnreadable;
        return ParseResult::UnsupportedVersion;
    }
    bad = false;
    Opt<std::string> id = text(document, "recording_id", bad);
    if (!id) {
        out.warnings = WarnUnreadable;
        return ParseResult::Corrupt;
    }
    out.recordingId = *id;

    // Obrigatorios do schema: a chave precisa existir (o valor pode ser null onde previsto).
    for (const char* key : { "schema_version", "session_id", "part", "state", "finalization", "audio_file",
             "metadata_file", "size_bytes", "time", "audio", "events", "events_truncated" }) {
        if (!document.contains(key)) { bad = true; }
    }
    for (const char* key : { "finalization", "time", "audio" }) {
        const json* node = find(document, key);
        if (!node || !node->is_object()) { bad = true; }
    }
    if (const json* events = find(document, "events")) {
        if (!events->is_array()) { bad = true; }
    }
    else {
        bad = true;
    }

    out.sessionId = text(document, "session_id", bad).value_or("");
    out.part = (int)integer(document, "part", 1, 1000000, bad).value_or(0);
    std::string state = text(document, "state", bad).value_or("");
    if (state == "recording") { out.state = RecordingState::Active; }
    else if (state == "complete") { out.state = RecordingState::Complete; }
    else if (state == "incomplete") { out.state = RecordingState::Incomplete; }
    else { bad = true; }
    out.finalizationReason = text(document, "finalization.reason", bad);

    if (Opt<std::string> audio = text(document, "audio_file", bad)) {
        if (isPlainFileName(*audio)) { out.audioFile = *audio; }
        else { out.warnings |= WarnUnsafeName; }
    }
    else {
        bad = true;
    }
    std::string format = text(document, "audio.format", bad).value_or("");
    if (format == "WAV") { out.format = AudioFormat::Wav; }
    else if (format == "MP3") { out.format = AudioFormat::Mp3; }
    else if (format == "FLAC") { out.format = AudioFormat::Flac; }

    if (Opt<int64_t> size = integer(document, "size_bytes", 0, (int64_t)1 << 52, bad)) { out.declaredBytes = (uint64_t)*size; }
    if (Opt<std::string> start = text(document, "time.start_utc", bad)) {
        out.startUtcMs = parseUtc(*start);
        if (!out.startUtcMs) { bad = true; }
    }
    if (Opt<int64_t> offset = integer(document, "time.utc_offset_minutes", -1440, 1440, bad)) { out.utcOffsetMinutes = (int)*offset; }
    out.durationS = number(document, "time.duration_s", bad);
    if (out.durationS && (*out.durationS < 0 || *out.durationS > 1e9)) {
        out.durationS.reset();
        bad = true;
    }
    out.frequencyHz = number(document, "rf.tuned_frequency_hz", bad);
    if (out.frequencyHz && (*out.frequencyHz < 0 || *out.frequencyHz > 1e15)) {
        out.frequencyHz.reset();
        bad = true;
    }
    out.band = text(document, "rf.band", bad);
    if (out.band && *out.band == "NO BAND") { out.band.reset(); }
    out.mode = text(document, "rf.mode", bad);
    out.stationName = text(document, "station.name", bad);
    out.memoryName = text(document, "station.memory_name", bad);

    if (bad) { out.warnings |= WarnMissingFields; }
    return ParseResult::Ok;
}

ParseResult parseDetails(const std::string& content, const RecordingSummary& summary, RecordingDetails& out) {
    out = RecordingDetails();
    out.summary = summary;
    json document;
    if (!parseJsonTolerant(content, document)) { return ParseResult::Corrupt; }
    bool bad = false;
    if (!document.is_object() || text(document, "schema", bad).value_or("") != SCHEMA) { return ParseResult::NotARecording; }
    if (isUnsupportedVersion(document)) { return ParseResult::UnsupportedVersion; }
    if (!text(document, "recording_id", bad)) { return ParseResult::Corrupt; }

    out.fields.reserve(sizeof(FIELDS) / sizeof(FIELDS[0]) + 1);
    for (const FieldSpec& spec : FIELDS) {
        DetailField field;
        field.section = spec.section;
        field.key = spec.key;
        field.label = spec.label;
        field.fromStationFile = field.key.compare(0, 7, "manual.") == 0;
        fillField(document, spec, field);
        // O numero de serie so aparece na tela; nunca e exportado.
        if (field.key == "receiver_hardware.dongle.serial") { field.raw.reset(); }
        out.fields.push_back(std::move(field));
    }

    if (const json* events = find(document, "events")) {
        if (events->is_array()) {
            for (const json& item : *events) {
                if (out.events.size() >= MAX_EVENTS) {
                    out.eventsTruncated = true;
                    break;
                }
                bool wrong = false;
                Opt<std::string> type = text(item, "type", wrong);
                Opt<double> position = number(item, "position_s", wrong);
                // Sem tipo ou posicao nao ha onde marcar; nada e inventado.
                if (!type || !position || *position < 0) { continue; }
                RecordingEvent event;
                event.type = *type;
                event.positionS = *position;
                if (Opt<std::string> utc = text(item, "utc", wrong)) { event.utcMs = parseUtc(*utc); }
                for (auto it = item.begin(); it != item.end(); ++it) {
                    if (it.key() == "type" || it.key() == "position_s" || it.key() == "utc") { continue; }
                    if (Opt<std::string> value = scalar(it.value())) { event.fields.emplace_back(it.key(), *value); }
                }
                out.events.push_back(std::move(event));
            }
            std::stable_sort(out.events.begin(), out.events.end(),
                [](const RecordingEvent& a, const RecordingEvent& b) { return a.positionS < b.positionS; });
            DetailField count;
            count.section = DetailSection::Events;
            count.key = "events";
            count.label = "Eventos registrados";
            count.value = std::to_string(out.events.size());
            count.raw = count.value;
            out.fields.push_back(std::move(count));
        }
    }
    const json* truncated = find(document, "events_truncated");
    if (truncated && truncated->is_boolean() && truncated->get<bool>()) { out.eventsTruncated = true; }
    out.prerollS = number(document, "audio.preroll_recorded_s", bad);
    return ParseResult::Ok;
}

}
