#include <doctest.h>

#include "core/settings.h"
#include "wp2_support.h"

using namespace radiolog;
using wp2::json;

TEST_CASE("padrao sem arquivo; ida e volta depois de reabrir") {
    wp2::TempDir dir;
    Settings s;
    CHECK(SettingsStore(dir.file("novo")).load(s).ok);
    CHECK(s.seekStepS == 10);
    s.recordingsFolder = "/storage/outra pasta";
    s.uiProfile = UiProfile::FullHd;
    s.reduceMotion = true;
    s.groupBySession = true;
    s.sort = SortKey::State;
    s.sortDescending = false;
    s.seekStepS = 300;
    s.autoPlayNextPart = false;
    s.waveformCacheMb = 64;
    s.controlsJson = "{\"a\":1}";
    CHECK(SettingsStore(dir.file("novo")).save(s).ok);
    Settings back;
    CHECK(SettingsStore(dir.file("novo")).load(back).ok);
    CHECK(back.recordingsFolder == s.recordingsFolder);
    CHECK(back.uiProfile == UiProfile::FullHd);
    CHECK(back.reduceMotion);
    CHECK(back.groupBySession);
    CHECK(back.sort == SortKey::State);
    CHECK_FALSE(back.sortDescending);
    CHECK(back.seekStepS == 300);
    CHECK_FALSE(back.autoPlayNextPart);
    CHECK(back.waveformCacheMb == 64);
    CHECK(back.controlsJson == s.controlsJson);
}

TEST_CASE("valor invalido vira padrao e chave desconhecida e preservada") {
    wp2::TempDir dir;
    wp2::write(dir.file("settings.json"),
        R"({"seek_step_s":7,"ui_profile":"gigante","recordings_folder":"relativa","sort":3,"waveform_cache_mb":-1,"futuro":{"x":1}})");
    SettingsStore store(dir.path);
    Settings s;
    CHECK(store.load(s).ok);
    CHECK(s.seekStepS == 10);
    CHECK(s.uiProfile == UiProfile::Auto);
    CHECK(s.recordingsFolder == Settings().recordingsFolder);
    CHECK(s.sort == SortKey::Date);
    CHECK(s.waveformCacheMb == 32);
    CHECK(store.save(s).ok);
    CHECK(json::parse(wp2::read(dir.file("settings.json")))["futuro"]["x"] == 1);
}

TEST_CASE("arquivo corrompido: aviso, padrao e copia antes de sobrescrever") {
    wp2::TempDir dir;
    wp2::write(dir.file("settings.json"), "{\"seek_st");
    SettingsStore store(dir.path);
    Settings s;
    CHECK_FALSE(store.load(s).ok);
    CHECK(s.seekStepS == 10);
    CHECK(store.save(s).ok);
    CHECK(wp2::read(dir.file("settings.json.bad")) == "{\"seek_st");
    CHECK(store.load(s).ok);
}

TEST_CASE("disco cheio nao estraga os ajustes anteriores") {
    wp2::TempDir dir;
    SettingsStore store(dir.path);
    Settings s;
    s.seekStepS = 60;
    REQUIRE(store.save(s).ok);
    std::string before = wp2::read(dir.file("settings.json"));
    {
        wp2::DiskFull full(16);
        s.seekStepS = 5;
        CHECK_FALSE(store.save(s).ok);
    }
    CHECK(wp2::snapshot(dir.path) == std::map<std::string, std::string> { { "settings.json", before } });
}

TEST_CASE("pasta automatica: migracao da 0.1.0 e ida e volta") {
    wp2::TempDir dir;
    SettingsStore store(dir.path);
    Settings s;
    wp2::write(dir.file("settings.json"), R"({"recordings_folder":"/storage/roms/sdrpp-recordings"})");
    CHECK(store.load(s).ok);
    CHECK(s.folderAuto);
    wp2::write(dir.file("settings.json"), R"({"recordings_folder":"/escolhida"})");
    CHECK(store.load(s).ok);
    CHECK_FALSE(s.folderAuto);
    s.folderAuto = true;
    CHECK(store.save(s).ok);
    CHECK(store.load(s).ok);
    CHECK(s.folderAuto);
}
