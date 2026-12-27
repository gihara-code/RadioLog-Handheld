#include <doctest.h>

#include "core/csv_export.h"
#include "wp2_support.h"

using namespace radiolog;
using wp2::json;

namespace {

std::vector<std::vector<std::string>> parseCsv(const std::string& text) {
    std::vector<std::vector<std::string>> rows(1, std::vector<std::string>(1));
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        std::string& field = rows.back().back();
        if (quoted) {
            if (c != '"') { field += c; }
            else if (i + 1 < text.size() && text[i + 1] == '"') { field += text[++i]; }
            else { quoted = false; }
        }
        else if (c == '"') { quoted = true; }
        else if (c == ',') { rows.back().emplace_back(); }
        else if (c == '\r') {
            ++i;
            rows.emplace_back(1);
        }
        else { field += c; }
    }
    rows.pop_back();
    return rows;
}

std::string column(const std::vector<std::vector<std::string>>& rows, size_t row, const std::string& name) {
    for (size_t i = 0; i < rows[0].size(); ++i) {
        if (rows[0][i] == name) { return rows[row][i]; }
    }
    FAIL("coluna ausente: " << name);
    return {};
}

struct Setup {
    wp2::TempDir dir, data;
    AnnotationStore notes { data.path };
    Catalog source { data.path };
    CatalogSnapshot catalog;
    std::atomic<bool> cancel { false };

    Setup() {
        notes.load();
        catalog.folder = dir.path;
    }
    CsvResult run(const std::vector<size_t>& items) { return exportCsv(catalog, source, notes, items, cancel, {}); }
};

}

TEST_CASE("csvField") {
    CHECK(csvField("abc") == "abc");
    CHECK(csvField("a,b") == "\"a,b\"");
    CHECK(csvField("a\"b") == "\"a\"\"b\"");
    CHECK(csvField("a\nb") == "\"a\nb\"");
    CHECK(csvField(" a") == "\" a\"");
}

TEST_CASE("colunas, escape, ausentes, anotacoes e sem numero de serie") {
    Setup s;
    s.catalog.items.push_back(wp2::record(s.dir.path, "um", "id1"));
    json doc = json::parse(wp2::read(s.dir.file("um.json")));
    doc["station"] = { { "name", "A, \"B\"" }, { "rds", { { "pi", "B203" } } }, { "memory_name", nullptr } };
    doc["receiver_hardware"] = { { "device_model", "RG35XX H" }, { "dongle", { { "serial", "SEGREDO123" }, { "tuner", "FC0013" } } } };
    doc["signal"] = { { "level_unit", "dBFS" }, { "level_max", -39.5 } };
    doc["location"] = nullptr;
    wp2::write(s.dir.file("um.json"), doc.dump());

    Annotation a;
    a.recordingId = "id1";
    a.sinpo = { 4, std::nullopt, 3, std::nullopt, 5 };
    a.tags = { "DX", "noturna" };
    a.comments = "linha1\nlinha2";
    REQUIRE(s.notes.put(a).ok);

    int last = 0;
    CsvResult r = exportCsv(s.catalog, s.source, s.notes, { 0, 99 }, s.cancel, [&](int done) { last = done; });
    REQUIRE(r.status.ok);
    CHECK(r.rows == 1);
    CHECK(r.skipped == 0);
    CHECK(last == 2);
    CHECK(r.fileName.rfind("radiolog_export_", 0) == 0);
    std::string text = wp2::read(s.dir.file(r.fileName));
    CHECK(text.rfind("recording_id,", 0) == 0);
    CHECK(text.find("SEGREDO") == std::string::npos);
    auto rows = parseCsv(text);
    REQUIRE(rows.size() == 2);
    REQUIRE(rows[1].size() == rows[0].size());
    CHECK(rows[0].size() == 99);
    CHECK(column(rows, 1, "recording_id") == "id1");
    CHECK(column(rows, 1, "state") == "complete");
    CHECK(column(rows, 1, "audio_present") == "true");
    CHECK(column(rows, 1, "frequency_hz") == "7355000");
    CHECK(column(rows, 1, "duration_s") == "12.5");
    CHECK(column(rows, 1, "band") == "NO BAND");
    CHECK(column(rows, 1, "end_utc") == "");
    CHECK(column(rows, 1, "station_name") == "A, \"B\"");
    CHECK(column(rows, 1, "rds_pi") == "B203");
    CHECK(column(rows, 1, "level_max") == "-39.5");
    CHECK(column(rows, 1, "latitude") == "");
    CHECK(column(rows, 1, "event_count") == "0");
    CHECK(column(rows, 1, "dongle_tuner") == "FC0013");
    CHECK(column(rows, 1, "user_sinpo_s") == "4");
    CHECK(column(rows, 1, "user_sinpo_i") == "");
    CHECK(column(rows, 1, "user_tags") == "DX; noturna");
    CHECK(column(rows, 1, "user_comments") == "linha1\nlinha2");
    CHECK(column(rows, 1, "user_updated_utc").back() == 'Z');
}

TEST_CASE("nunca sobrescreve; JSON sumido e contado; ilegivel sai com o que ha") {
    Setup s;
    s.catalog.items.push_back(wp2::record(s.dir.path, "um", "id1"));
    s.catalog.items.push_back(wp2::record(s.dir.path, "dois", "id2"));
    s.catalog.items.push_back(wp2::record(s.dir.path, "ruim", "id3"));
    s.catalog.items[2].warnings = WarnUnreadable;
    wp2::write(s.dir.file("ruim.json"), "{cortado");
    ::unlink(s.dir.file("dois.json").c_str());

    CsvResult first = s.run({ 0, 1, 2 });
    std::string content = wp2::read(s.dir.file(first.fileName));
    CsvResult second = s.run({ 0 });
    REQUIRE(first.status.ok);
    REQUIRE(second.status.ok);
    CHECK(first.rows == 2);
    CHECK(first.skipped == 1);
    CHECK(first.fileName != second.fileName);
    CHECK(wp2::read(s.dir.file(first.fileName)) == content);
}

TEST_CASE("cancelar ou encher o disco nao deixa arquivo pela metade") {
    Setup s;
    s.catalog.items.push_back(wp2::record(s.dir.path, "um", "id1"));
    auto before = wp2::snapshot(s.dir.path);
    s.cancel = true;
    CHECK_FALSE(s.run({ 0 }).status.ok);
    CHECK(wp2::snapshot(s.dir.path) == before);
    s.cancel = false;
    {
        wp2::DiskFull full(200);
        CsvResult r = s.run({ 0 });
        CHECK_FALSE(r.status.ok);
        CHECK(r.fileName.empty());
    }
    CHECK(wp2::snapshot(s.dir.path) == before);
    s.catalog.folder = s.dir.file("nao-existe");
    CHECK_FALSE(s.run({ 0 }).status.ok);
}

TEST_CASE("R1-12: byte invalido no JSON sai no CSV") {
    Setup s;
    s.catalog.items.push_back(wp2::record(s.dir.path, "um", "id1"));
    s.catalog.items.push_back(wp2::record(s.dir.path, "dois", "id2"));
    std::string doc = wp2::read(s.dir.file("um.json"));
    doc.insert(doc.find("NO BAND"), "\xff");
    wp2::write(s.dir.file("um.json"), doc);
    CsvResult r = s.run({ 0, 1 });
    CHECK(r.rows == 2);
    CHECK(r.skipped == 0);
}

TEST_CASE("R1-18 e R1-09: colunas do arquivo da estacao e anotacoes de excluidas") {
    Setup s;
    s.catalog.items.push_back(wp2::record(s.dir.path, "um", "id1"));
    json doc = json::parse(wp2::read(s.dir.file("um.json")));
    doc["audio"]["capture_gain_db"] = -12;
    doc["signal"] = { { "snr_unit", "dB" }, { "snr_mean", 21 } };
    doc["manual"] = { { "sinpo", { 4, 3, 4, 4, 3 } }, { "operator", "Fulano" } };
    wp2::write(s.dir.file("um.json"), doc.dump());
    Annotation a;
    a.recordingId = "apagada";
    a.station = "Antiga";
    REQUIRE(s.notes.put(a).ok);
    RecordingSummary gone;
    gone.recordingId = "apagada";
    gone.audioFile = "velha.wav";
    gone.frequencyHz = 6000000;
    s.notes.markDeleted(gone, 1000);
    CsvResult r = exportCsv(s.catalog, s.source, s.notes, { 0 }, s.cancel, {}, true);
    REQUIRE(r.status.ok);
    CHECK(r.rows == 2);
    auto rows = parseCsv(wp2::read(s.dir.file(r.fileName)));
    REQUIRE(rows.size() == 3);
    REQUIRE(rows[2].size() == rows[0].size());
    CHECK(column(rows, 1, "capture_gain_db") == "-12");
    CHECK(column(rows, 1, "snr_mean") == "21");
    CHECK(column(rows, 1, "snr_unit") == "dB");
    CHECK(column(rows, 1, "station_file_sinpo") == "[4,3,4,4,3]");
    CHECK(column(rows, 1, "station_file_operator") == "Fulano");
    CHECK(column(rows, 1, "deleted_utc") == "");
    CHECK(column(rows, 2, "recording_id") == "apagada");
    CHECK(column(rows, 2, "audio_file") == "velha.wav");
    CHECK(column(rows, 2, "audio_present") == "false");
    CHECK(column(rows, 2, "frequency_hz") == "6000000");
    CHECK(column(rows, 2, "user_station") == "Antiga");
    CHECK(column(rows, 2, "deleted_utc") == "1970-01-01T00:00:01.000Z");
}

TEST_CASE("R3-01: localizacao so sai no CSV depois de escolhida") {
    Setup s;
    s.catalog.items.push_back(wp2::record(s.dir.path, "um", "id1"));
    s.catalog.items.push_back(wp2::record(s.dir.path, "dois", "id2"));
    json doc = json::parse(wp2::read(s.dir.file("dois.json")));
    doc["location"] = { { "station_name", "Local sintetico" }, { "latitude", 0.0 }, { "longitude", 0.0 },
        { "altitude_m", 10 }, { "maidenhead", "JJ00aa" } };
    doc["manual"] = { { "locality", "Localidade sintetica" }, { "operator", "Fulano" } };
    wp2::write(s.dir.file("dois.json"), doc.dump());

    // Sem escolha: pede e nao cria nada.
    const auto before = wp2::snapshot(s.dir.path);
    CsvResult ask = s.run({ 0, 1 });
    CHECK(ask.needsLocationChoice);
    CHECK_FALSE(ask.status.ok);
    CHECK(ask.fileName.empty());
    CHECK(ask.rows == 0);
    CHECK(wp2::snapshot(s.dir.path) == before);

    // Itens sem localizacao seguem direto.
    CsvResult plain = s.run({ 0 });
    CHECK(plain.status.ok);
    CHECK_FALSE(plain.needsLocationChoice);
    CHECK(plain.rows == 1);

    CsvResult omit = exportCsv(s.catalog, s.source, s.notes, { 1 }, s.cancel, {}, false, CsvLocation::Omit);
    REQUIRE(omit.status.ok);
    const std::string text = wp2::read(s.dir.file(omit.fileName));
    CHECK(text.find("sintetic") == std::string::npos);
    CHECK(text.find("JJ00aa") == std::string::npos);
    auto rows = parseCsv(text);
    REQUIRE(rows.size() == 2);
    for (const char* name : { "location_name", "latitude", "longitude", "altitude_m", "maidenhead",
             "station_file_locality" }) {
        CHECK(column(rows, 1, name) == "");
    }
    CHECK(column(rows, 1, "station_file_operator") == "Fulano");

    CsvResult include = exportCsv(s.catalog, s.source, s.notes, { 1 }, s.cancel, {}, false, CsvLocation::Include);
    REQUIRE(include.status.ok);
    rows = parseCsv(wp2::read(s.dir.file(include.fileName)));
    CHECK(column(rows, 1, "location_name") == "Local sintetico");
    CHECK(column(rows, 1, "latitude") == "0.0");
    CHECK(column(rows, 1, "maidenhead") == "JJ00aa");
    CHECK(column(rows, 1, "station_file_locality") == "Localidade sintetica");
}
