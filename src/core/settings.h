#pragma once

#include "core/query.h"
#include "core/types.h"

#include <string>

namespace radiolog {

enum class UiProfile { Auto, Compact, Wide, FullHd };

struct Settings {
    std::string recordingsFolder = "/storage/roms/sdrpp-recordings";
    bool folderAuto = true;         // segue a pasta do SDR++ (core/sdrpp_folder.h)
    UiProfile uiProfile = UiProfile::Auto;
    bool reduceMotion = false;
    bool groupBySession = false;
    SortKey sort = SortKey::Date;   // filtros nao persistem
    bool sortDescending = true;
    int seekStepS = 10;             // 1, 5, 10, 30, 60, 300
    bool autoPlayNextPart = true;
    int waveformCacheMb = 32;
    std::string controlsJson;       // opaco: ver platform/input.h
};

// <data>/settings.json. Chave ausente, desconhecida ou invalida = padrao; as
// desconhecidas sao preservadas ao gravar.
class SettingsStore {
public:
    explicit SettingsStore(std::string dataDir);
    Status load(Settings& out);
    Status save(const Settings& settings); // atomico
private:
    std::string path;
};

}
