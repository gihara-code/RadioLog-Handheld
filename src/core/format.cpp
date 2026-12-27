#include "core/format.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace radiolog {

namespace {

    // Sinaliza um campo de evento ausente.
    const std::string* eventField(const RecordingEvent& event, const char* key) {
        for (const auto& field : event.fields) {
            if (field.first == key) { return &field.second; }
        }
        return nullptr;
    }

    // Numero em texto cru ("99700000", "2.1"); independe do locale "C" do processo.
    Opt<double> toNumber(const std::string* text) {
        if (!text || text->empty()) { return std::nullopt; }
        char* end = nullptr;
        double value = std::strtod(text->c_str(), &end);
        if (end != text->c_str() + text->size() || !std::isfinite(value)) { return std::nullopt; }
        return value;
    }

    // Ate "decimals" casas, sem zeros a direita.
    std::string shortNumber(double value, int decimals) {
        std::string out = formatNumber(value, decimals);
        if (out.find(',') != std::string::npos) {
            while (out.back() == '0') { out.pop_back(); }
            if (out.back() == ',') { out.pop_back(); }
        }
        return out;
    }

    std::string frequencyWithUnit(double hz) {
        FrequencyText text = formatFrequency(hz);
        return text.value + text.extraHz + " " + text.unit;
    }

    std::string changeValue(const std::string& type, const std::string* raw) {
        if (!raw) { return TEXT_UNAVAILABLE; }
        if (*raw == "true") { return "ligado"; }
        if (*raw == "false") { return "desligado"; }
        Opt<double> number = toNumber(raw);
        if (number) {
            if (type == "bandwidth_change") { return shortNumber(*number / 1000.0, 1) + " kHz"; }
            if (type == "gain_change") { return shortNumber(*number, 1) + " dB"; }
            if (type == "iq_sample_rate_change") { return shortNumber(*number / 1000.0, 1) + " kHz"; }
            if (type == "squelch_change") { return shortNumber(*number, 1) + " dB"; }
        }
        return *raw;
    }

    bool localParts(int64_t utcMs, Opt<int> offsetMinutes, std::tm& out) {
        int64_t seconds = utcMs / 1000 - (utcMs % 1000 < 0 ? 1 : 0);
        if (offsetMinutes) { seconds += (int64_t)*offsetMinutes * 60; }
        time_t value = (time_t)seconds;
        return gmtime_r(&value, &out) != nullptr;
    }

    // Letra base de U+00C0..U+017F; '\0' mantem o caractere.
    const char* baseLetter(uint32_t code) {
        if (code >= 0xC0 && code <= 0xC5) { return "a"; }
        if (code == 0xC6) { return "ae"; }
        if (code == 0xC7) { return "c"; }
        if (code >= 0xC8 && code <= 0xCB) { return "e"; }
        if (code >= 0xCC && code <= 0xCF) { return "i"; }
        if (code == 0xD0) { return "d"; }
        if (code == 0xD1) { return "n"; }
        if ((code >= 0xD2 && code <= 0xD6) || code == 0xD8) { return "o"; }
        if (code >= 0xD9 && code <= 0xDC) { return "u"; }
        if (code == 0xDD) { return "y"; }
        if (code == 0xDF) { return "ss"; }
        if (code >= 0xE0 && code <= 0xFF) {
            // Minusculas seguem a mesma tabela, 0x20 adiante.
            if (code == 0xF7) { return nullptr; }
            if (code == 0xFE) { return nullptr; }
            if (code == 0xFF) { return "y"; }
            return baseLetter(code - 0x20);
        }
        struct Range {
            uint32_t first, last;
            const char* letter;
        };
        static const Range ranges[] = {
            { 0x100, 0x105, "a" }, { 0x106, 0x10D, "c" }, { 0x10E, 0x111, "d" }, { 0x112, 0x11B, "e" },
            { 0x11C, 0x123, "g" }, { 0x124, 0x127, "h" }, { 0x128, 0x131, "i" }, { 0x132, 0x133, "ij" },
            { 0x134, 0x135, "j" }, { 0x136, 0x138, "k" }, { 0x139, 0x142, "l" }, { 0x143, 0x14B, "n" },
            { 0x14C, 0x151, "o" }, { 0x152, 0x153, "oe" }, { 0x154, 0x159, "r" }, { 0x15A, 0x161, "s" },
            { 0x162, 0x167, "t" }, { 0x168, 0x173, "u" }, { 0x174, 0x175, "w" }, { 0x176, 0x178, "y" },
            { 0x179, 0x17E, "z" }, { 0x17F, 0x17F, "s" }
        };
        for (const Range& range : ranges) {
            if (code >= range.first && code <= range.last) { return range.letter; }
        }
        return nullptr;
    }

    // Bytes da sequencia UTF-8 valida em "at"; 0 = invalida, com "skip" bytes a descartar.
    size_t utf8Length(const std::string& text, size_t at, uint32_t& code, size_t& skip) {
        unsigned char lead = (unsigned char)text[at];
        skip = 1;
        if (lead < 0x80) {
            code = lead;
            return 1;
        }
        size_t length;
        unsigned char low = 0x80, high = 0xBF;
        if (lead >= 0xC2 && lead <= 0xDF) {
            length = 2;
            code = lead & 0x1F;
        }
        else if (lead >= 0xE0 && lead <= 0xEF) {
            length = 3;
            code = lead & 0x0F;
            if (lead == 0xE0) { low = 0xA0; }
            if (lead == 0xED) { high = 0x9F; }
        }
        else if (lead >= 0xF0 && lead <= 0xF4) {
            length = 4;
            code = lead & 0x07;
            if (lead == 0xF0) { low = 0x90; }
            if (lead == 0xF4) { high = 0x8F; }
        }
        else {
            return 0;
        }
        for (size_t i = 1; i < length; ++i) {
            if (at + i >= text.size()) {
                skip = i;
                return 0;
            }
            unsigned char next = (unsigned char)text[at + i];
            if (next < (i == 1 ? low : 0x80) || next > (i == 1 ? high : 0xBF)) {
                skip = i;
                return 0;
            }
            code = (code << 6) | (next & 0x3F);
        }
        return length;
    }

}

FrequencyText formatFrequency(double hz) {
    if (!std::isfinite(hz) || hz < 0 || hz > 1e15) { hz = 0; }
    long long total = std::llround(hz);
    long long kilo = total / 1000;
    int rest = (int)(total % 1000);
    FrequencyText out;
    char buffer[32];
    if (total >= 1000000) {
        std::snprintf(buffer, sizeof(buffer), "%lld.%03d", kilo / 1000, (int)(kilo % 1000));
        out.unit = "MHz";
    }
    else {
        std::snprintf(buffer, sizeof(buffer), "%lld", kilo);
        out.unit = "kHz";
    }
    out.value = buffer;
    if (rest) {
        std::snprintf(buffer, sizeof(buffer), ".%03d", rest);
        out.extraHz = buffer;
    }
    return out;
}

std::string formatDuration(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || seconds > 1e12) { seconds = 0; }
    long long total = std::llround(seconds);
    char buffer[48];
    if (total >= 3600) {
        std::snprintf(buffer, sizeof(buffer), "%lld:%02d:%02d", total / 3600, (int)(total / 60 % 60), (int)(total % 60));
    }
    else {
        std::snprintf(buffer, sizeof(buffer), "%d:%02d", (int)(total / 60), (int)(total % 60));
    }
    return buffer;
}

std::string formatBytes(uint64_t bytes) {
    if (bytes < 1024) { return std::to_string(bytes) + " B"; }
    static const char* units[] = { "KB", "MB", "GB", "TB" };
    double value = (double)bytes / 1024.0;
    int unit = 0;
    // 1023,95 ja aparece como 1024,0: passa para a unidade seguinte.
    while (value >= 1023.95 && unit < 3) {
        value /= 1024.0;
        ++unit;
    }
    return formatNumber(value, 1) + " " + units[unit];
}

std::string formatDate(int64_t utcMs, Opt<int> offsetMinutes) {
    std::tm parts;
    if (!localParts(utcMs, offsetMinutes, parts)) { return TEXT_UNAVAILABLE; }
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%02d", parts.tm_mday, parts.tm_mon + 1, (parts.tm_year + 1900) % 100);
    return buffer;
}

std::string formatTime(int64_t utcMs, Opt<int> offsetMinutes) {
    std::tm parts;
    if (!localParts(utcMs, offsetMinutes, parts)) { return TEXT_UNAVAILABLE; }
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d%s", parts.tm_hour, parts.tm_min, offsetMinutes ? "" : " UTC");
    return buffer;
}

std::string formatNumber(double value, int decimals) {
    if (!std::isfinite(value)) { return TEXT_UNAVAILABLE; }
    if (decimals < 0) { decimals = 0; }
    if (decimals > 9) { decimals = 9; }
    char buffer[400];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    std::string out = buffer;
    bool allZero = true;
    for (char& c : out) {
        if (c >= '1' && c <= '9') { allZero = false; }
        if ((c < '0' || c > '9') && c != '-') { c = ','; }
    }
    if (allZero && !out.empty() && out[0] == '-') { out.erase(0, 1); }
    return out;
}

const char* stateLabel(RecordingState state) {
    switch (state) {
    case RecordingState::Active: return "Gravando";
    case RecordingState::Complete: return "Completa";
    case RecordingState::Incomplete: return "Incompleta";
    default: return TEXT_UNAVAILABLE;
    }
}

std::string bandName(const std::string& band) {
    static const char* exact[][2] = {
        { "Broadcast AM", "Radiodifusão AM" }, { "Broadcast FM", "Radiodifusão FM" },
        { "Long Wave", "Ondas longas" }, { "Medium Wave", "Ondas médias" }, { "Aviation", "Aviação" },
        { "Air Band", "Aviação" }, { "Marine", "Marítima" }, { "NO BAND", "Fora de faixa" }
    };
    for (const auto& row : exact) {
        if (band == row[0]) { return row[1]; }
    }
    // "41m Broadcast" -> "41 m Radiodifusão".
    static const char* suffix[][2] = { { " Broadcast", " Radiodifusão" }, { " Ham Band", " Radioamador" } };
    for (const auto& row : suffix) {
        const std::string tail = row[0];
        if (band.size() <= tail.size() || band.compare(band.size() - tail.size(), tail.size(), tail) != 0) { continue; }
        std::string head = band.substr(0, band.size() - tail.size());
        const size_t unit = head.find_first_not_of("0123456789.");
        if (unit != std::string::npos && unit > 0 && (head.substr(unit) == "m" || head.substr(unit) == "cm")) {
            head.insert(unit, " ");
        }
        return head + row[1];
    }
    return band;
}

std::string reasonLabel(const std::string& finalizationReason) {
    static const char* table[][2] = {
        { "user", "Encerrada pelo usuário" },
        { "shutdown", "SDR++ fechado" },
        { "format_change", "Formato alterado" },
        { "size_limit", "Limite de tamanho do arquivo" },
        { "receiver_stopped", "Receptor parado" },
        { "no_audio", "Sem áudio por 30 s" },
        { "disk_full", "Cartão cheio" },
        { "write_error", "Erro de gravação" },
        { "directory_unavailable", "Pasta indisponível" },
        { "encoder_error", "Erro do codificador" },
        { "overload", "Aparelho sobrecarregado" },
        { "interrupted", "Interrompida (queda ou desligamento)" }
    };
    for (const auto& row : table) {
        if (finalizationReason == row[0]) { return row[1]; }
    }
    return finalizationReason.empty() ? std::string(TEXT_UNAVAILABLE) : finalizationReason;
}

std::string eventTitle(const RecordingEvent& event) {
    static const char* table[][2] = {
        { "frequency_change", "Frequência alterada" },
        { "mode_change", "Modo alterado" },
        { "band_change", "Banda alterada" },
        { "bandwidth_change", "Filtro alterado" },
        { "gain_change", "Ganho alterado" },
        { "capture_gain", "Ganho de gravação" },
        { "agc_change", "AGC alterado" },
        { "squelch_change", "Silenciador alterado" },
        { "stereo_change", "Estéreo alterado" },
        { "bias_tee_change", "Bias-tee alterado" },
        { "rds_change", "RDS alterado" },
        { "signal_lost", "Sinal perdido" },
        { "signal_recovered", "Sinal recuperado" },
        { "audio_interrupted", "Áudio interrompido" },
        { "audio_resumed", "Áudio retomado" },
        { "overload", "Sobrecarga" },
        { "audio_sample_rate_change", "Taxa de áudio alterada" },
        { "iq_sample_rate_change", "Taxa IQ alterada" }
    };
    for (const auto& row : table) {
        if (event.type == row[0]) { return row[1]; }
    }
    return event.type.empty() ? std::string("Evento") : event.type;
}

std::string eventDescription(const RecordingEvent& event) {
    const std::string& type = event.type;
    if (type == "frequency_change") {
        Opt<double> from = toNumber(eventField(event, "from_hz"));
        Opt<double> to = toNumber(eventField(event, "to_hz"));
        if (!from && !to) { return ""; }
        if (from && to) {
            FrequencyText a = formatFrequency(*from), b = formatFrequency(*to);
            if (a.unit == b.unit) { return a.value + a.extraHz + " » " + b.value + b.extraHz + " " + b.unit; }
        }
        return (from ? frequencyWithUnit(*from) : std::string(TEXT_UNAVAILABLE)) + " » "
            + (to ? frequencyWithUnit(*to) : std::string(TEXT_UNAVAILABLE));
    }
    if (type == "audio_sample_rate_change") {
        const std::string* from = eventField(event, "from_hz");
        const std::string* to = eventField(event, "to_hz");
        if (!from && !to) { return ""; }
        return (from ? *from : std::string(TEXT_UNAVAILABLE)) + " » " + (to ? *to : std::string(TEXT_UNAVAILABLE)) + " Hz";
    }
    if (type == "signal_lost" || type == "signal_recovered") {
        Opt<double> snr = toNumber(eventField(event, "snr_db"));
        return snr ? "SNR " + formatNumber(*snr, 1) + " dB" : "";
    }
    if (type == "rds_change") {
        const std::string* ps = eventField(event, "ps");
        const std::string* pi = eventField(event, "pi");
        std::string out = ps ? *ps : "";
        if (pi) { out += (out.empty() ? "PI " : " · PI ") + *pi; }
        return out;
    }
    if (type == "capture_gain") {
        const std::string* gain = eventField(event, "gain_db");
        return gain ? *gain + " dB na captura" : "";
    }
    if (type == "overload") {
        const std::string* dropped = eventField(event, "dropped_samples");
        return dropped ? *dropped + " amostras perdidas" : "";
    }
    const std::string* from = eventField(event, "from");
    const std::string* to = eventField(event, "to");
    if (from || to) { return changeValue(type, from) + " » " + changeValue(type, to); }
    // Tipo desconhecido: mostra o que veio.
    std::string out;
    for (const auto& field : event.fields) {
        if (!out.empty()) { out += " · "; }
        out += field.first + " " + field.second;
    }
    return out;
}

std::string foldText(const std::string& utf8) {
    std::string out;
    out.reserve(utf8.size());
    for (size_t at = 0; at < utf8.size();) {
        uint32_t code = 0;
        size_t skip = 1;
        size_t length = utf8Length(utf8, at, code, skip);
        if (length == 0) {
            out += utf8[at];
            at += 1;
            continue;
        }
        if (length == 1) {
            char c = utf8[at];
            out += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
        }
        else if (code >= 0x300 && code <= 0x36F) {
            // Acento combinante (texto decomposto): descartado.
        }
        else if (const char* letter = baseLetter(code)) {
            out += letter;
        }
        else {
            out.append(utf8, at, length);
        }
        at += length;
    }
    return out;
}

std::string sanitizeUtf8(const std::string& bytes) {
    std::string out;
    out.reserve(bytes.size());
    for (size_t at = 0; at < bytes.size();) {
        uint32_t code = 0;
        size_t skip = 1;
        size_t length = utf8Length(bytes, at, code, skip);
        if (length == 0) {
            out += "\xEF\xBF\xBD";
            at += skip;
            continue;
        }
        out.append(bytes, at, length);
        at += length;
    }
    return out;
}

}
