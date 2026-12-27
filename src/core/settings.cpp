#include "core/settings.h"

#include "core/fs_util.h"

#include <json.hpp>

#include <cerrno>
#include <initializer_list>

namespace radiolog {

namespace {

    using nlohmann::json;
    constexpr size_t MAX_BYTES = 1u << 20;
    const char* const PROFILES[] = { "auto", "compact", "wide", "fullhd" };
    const char* const SORTS[] = { "date", "frequency", "band", "mode", "station", "duration", "rating", "state" };

    bool readBool(const json& document, const char* key, bool fallback) {
        auto it = document.find(key);
        return it != document.end() && it->is_boolean() ? it->get<bool>() : fallback;
    }

    int64_t readInt(const json& document, const char* key, int64_t fallback) {
        auto it = document.find(key);
        return it != document.end() && it->is_number_integer() ? it->get<int64_t>() : fallback;
    }

    std::string readString(const json& document, const char* key) {
        auto it = document.find(key);
        return it != document.end() && it->is_string() ? it->get<std::string>() : std::string();
    }

    template <size_t N>
    int indexOf(const char* const (&names)[N], const std::string& value, int fallback) {
        for (size_t i = 0; i < N; ++i) {
            if (value == names[i]) { return (int)i; }
        }
        return fallback;
    }

}

SettingsStore::SettingsStore(std::string dataDir) : path(joinPath(dataDir, "settings.json")) {}

Status SettingsStore::load(Settings& out) {
    out = Settings();
    errno = 0;
    if (!statFile(path) && errno == ENOENT) { return Status::success(); }
    Opt<std::string> bytes = readFile(path, MAX_BYTES);
    if (!bytes) { return Status::failure("Não foi possível ler os ajustes; usando o padrão"); }
    json document = json::parse(*bytes, nullptr, false);
    if (!document.is_object()) { return Status::failure("Arquivo de ajustes inválido; usando o padrão"); }

    const Settings defaults;
    std::string folder = readString(document, "recordings_folder");
    if (!folder.empty() && folder[0] == '/' && folder.find('\0') == std::string::npos) { out.recordingsFolder = folder; }
    // Ajustes da 0.1.0 nao tem a chave: pasta diferente do padrao foi escolha a mao.
    out.folderAuto = readBool(document, "folder_auto", out.recordingsFolder == defaults.recordingsFolder);
    out.uiProfile = (UiProfile)indexOf(PROFILES, readString(document, "ui_profile"), (int)defaults.uiProfile);
    out.reduceMotion = readBool(document, "reduce_motion", defaults.reduceMotion);
    out.groupBySession = readBool(document, "group_by_session", defaults.groupBySession);
    out.sort = (SortKey)indexOf(SORTS, readString(document, "sort"), (int)defaults.sort);
    out.sortDescending = readBool(document, "sort_descending", defaults.sortDescending);
    int64_t step = readInt(document, "seek_step_s", defaults.seekStepS);
    for (int valid : { 1, 5, 10, 30, 60, 300 }) {
        if (step == valid) { out.seekStepS = valid; }
    }
    out.autoPlayNextPart = readBool(document, "auto_play_next_part", defaults.autoPlayNextPart);
    int64_t cache = readInt(document, "waveform_cache_mb", defaults.waveformCacheMb);
    if (cache >= 1 && cache <= 1024) { out.waveformCacheMb = (int)cache; }
    out.controlsJson = readString(document, "controls");
    return Status::success();
}

Status SettingsStore::save(const Settings& settings) {
    json document = json::object();
    errno = 0;
    bool exists = statFile(path).has_value() || errno != ENOENT;
    if (exists) {
        Opt<std::string> bytes = readFile(path, MAX_BYTES);
        if (!bytes) { return Status::failure("Não foi possível ler os ajustes atuais; nada foi gravado"); }
        json previous = json::parse(*bytes, nullptr, false);
        if (previous.is_object()) { document = std::move(previous); }
        else {
            // Guarda o arquivo ilegivel antes de substitui-lo.
            Status kept = writeFileAtomic(path + ".bad", *bytes);
            if (!kept) { return kept; }
        }
    }
    document["recordings_folder"] = settings.recordingsFolder;
    document["folder_auto"] = settings.folderAuto;
    document["ui_profile"] = PROFILES[(int)settings.uiProfile];
    document["reduce_motion"] = settings.reduceMotion;
    document["group_by_session"] = settings.groupBySession;
    document["sort"] = SORTS[(int)settings.sort];
    document["sort_descending"] = settings.sortDescending;
    document["seek_step_s"] = settings.seekStepS;
    document["auto_play_next_part"] = settings.autoPlayNextPart;
    document["waveform_cache_mb"] = settings.waveformCacheMb;
    document["controls"] = settings.controlsJson;

    size_t slash = path.find_last_of('/');
    if (slash != std::string::npos && slash > 0) {
        Status made = makeDirectories(path.substr(0, slash));
        if (!made) { return made; }
    }
    return writeFileAtomic(path, document.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
}

}
