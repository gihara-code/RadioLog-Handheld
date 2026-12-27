#include "core/metadata.h"
#include "core/format.h"
#include "wp1_testing.h"

#include <doctest.h>

#include <map>

using namespace radiolog;
using nlohmann::json;

namespace {

const std::string FIXTURES = RADIOLOG_FIXTURES;

std::map<std::string, DetailField> byKey(const RecordingDetails& details) {
    std::map<std::string, DetailField> out;
    for (const auto& field : details.fields) { out[field.key] = field; }
    return out;
}

RecordingDetails detailsOf(const std::string& path, const std::string& name) {
    RecordingSummary summary;
    std::string content = wp1::get(path);
    REQUIRE(parseSummary(content, name, summary) == ParseResult::Ok);
    RecordingDetails details;
    REQUIRE(parseDetails(content, summary, details) == ParseResult::Ok);
    return details;
}

const char* const LIBRARY_WFM = "20260110_090000_99.700MHz_WFM_SINTETICA.json";

}

TEST_CASE("parseUtc") {
    CHECK(parseUtc("1970-01-01T00:00:00Z") == Opt<int64_t>(0));
    CHECK(parseUtc("2026-12-26T17:44:11.522Z") == Opt<int64_t>(1798307051522));
    CHECK(parseUtc("2026-12-26T17:44:11.5Z") == Opt<int64_t>(1798307051500));
    CHECK(parseUtc("2028-02-29T00:00:00Z").has_value());
    for (const char* bad : { "", "ontem", "2026-12-26T17:44:11", "2026-12-26 17:44:11Z", "2026-13-01T00:00:00Z",
             "2027-02-29T00:00:00Z", "2026-12-26T24:00:00Z", "2026-12-26T17:44:11.Z", "2026-12-26T17:44:11+00:00" }) {
        CHECK_FALSE(parseUtc(bad).has_value());
    }
}

TEST_CASE("resumo de uma gravacao completa") {
    RecordingSummary s;
    REQUIRE(parseSummary(wp1::get(FIXTURES + "/library/" + LIBRARY_WFM), LIBRARY_WFM, s) == ParseResult::Ok);
    CHECK(s.recordingId == "ab713f2b-1b17-4c05-a07b-670384ed04ad");
    CHECK(s.sessionId == "7f5adcb9-ae8f-4663-9590-f763d6fc8905");
    CHECK(s.part == 1);
    CHECK(s.state == RecordingState::Complete);
    CHECK(s.finalizationReason == Opt<std::string>("user"));
    CHECK(s.metadataFile == LIBRARY_WFM);
    CHECK(s.audioFile == "20260110_090000_99.700MHz_WFM_SINTETICA.wav");
    CHECK(s.format == AudioFormat::Wav);
    CHECK(s.utcOffsetMinutes == Opt<int>(-180));
    CHECK(s.durationS == Opt<double>(3.0));
    CHECK(s.frequencyHz == Opt<double>(99700000));
    CHECK(s.band == Opt<std::string>("FM Broadcast"));
    CHECK(s.mode == Opt<std::string>("WFM"));
    CHECK(s.stationName == Opt<std::string>("SINTETIC"));
    CHECK(s.memoryName == Opt<std::string>("Radio Sintetica"));
    CHECK(s.declaredBytes == Opt<uint64_t>(576044));
    CHECK(s.warnings == WarnNone);
    CHECK_FALSE(s.audioBytes.has_value());
}

TEST_CASE("valores nulos nao viram zero nem texto vazio") {
    RecordingSummary s;
    REQUIRE(parseSummary(wp1::get(FIXTURES + "/edge/tudo_nulo.json"), "tudo_nulo.json", s) == ParseResult::Ok);
    CHECK_FALSE(s.durationS.has_value());
    CHECK_FALSE(s.frequencyHz.has_value());
    CHECK_FALSE(s.startUtcMs.has_value());
    CHECK_FALSE(s.utcOffsetMinutes.has_value());
    CHECK_FALSE(s.band.has_value());
    CHECK_FALSE(s.mode.has_value());
    CHECK_FALSE(s.stationName.has_value());
    CHECK_FALSE(s.memoryName.has_value());
    CHECK_FALSE(s.declaredBytes.has_value());
    CHECK(s.format == AudioFormat::Unknown);
    CHECK(s.warnings == WarnNone);

    RecordingDetails d = detailsOf(FIXTURES + "/edge/tudo_nulo.json", "tudo_nulo.json");
    auto fields = byKey(d);
    for (const char* key : { "rf.tuned_frequency_hz", "rf.mode", "rf.band", "signal.snr_mean", "signal.level_unit",
             "time.start_utc", "time.start_local", "time.duration_s", "audio.sample_rate_hz", "size_bytes",
             "location.latitude", "station.rds.pi", "manual.rating", "manual.tags", "receiver_hardware.device_model" }) {
        REQUIRE(fields.count(key));
        CHECK_FALSE(fields[key].value.has_value());
        CHECK_FALSE(fields[key].raw.has_value());
    }
    CHECK(d.events.empty());
    CHECK_FALSE(d.prerollS.has_value());
}

TEST_CASE("corrompido, outro schema e versao nao suportada") {
    RecordingSummary s;
    for (const char* name : { "corrompido.json", "lixo.json", "vazio.json", "sem_id.json" }) {
        CAPTURE(name);
        CHECK(parseSummary(wp1::get(FIXTURES + "/edge/" + name), name, s) == ParseResult::Corrupt);
        CHECK(s.metadataFile == name);
        CHECK(s.warnings == WarnUnreadable);
    }
    CHECK(parseSummary(wp1::get(FIXTURES + "/edge/station.json"), "station.json", s) == ParseResult::NotARecording);
    CHECK(parseSummary("[1,2]", "x.json", s) == ParseResult::NotARecording);
    CHECK(parseSummary("{\"schema\":5}", "x.json", s) == ParseResult::NotARecording);
    CHECK(parseSummary(wp1::get(FIXTURES + "/edge/versao2.json"), "versao2.json", s) == ParseResult::UnsupportedVersion);
    CHECK_FALSE(s.recordingId.empty());
    CHECK_FALSE(s.frequencyHz.has_value());
    CHECK(s.warnings == WarnUnreadable);
    RecordingDetails d;
    CHECK(parseDetails("{", s, d) == ParseResult::Corrupt);
    CHECK(parseDetails("{}", s, d) == ParseResult::NotARecording);
}

TEST_CASE("versao 1.x com campos desconhecidos e secoes opcionais ausentes") {
    const char* name = "20260707_070707_88.100MHz_WFM.json";
    RecordingSummary s;
    REQUIRE(parseSummary(wp1::get(FIXTURES + "/library/" + name), name, s) == ParseResult::Ok);
    CHECK(s.warnings == WarnNone);
    CHECK(s.frequencyHz == Opt<double>(88100000));
    detailsOf(FIXTURES + "/library/" + name, name);

    json document = wp1::sidecar("a", 1);
    document["schema_version"] = "1.9";
    document["campo_novo"] = { { "x", 1 } };
    document["rf"]["novo"] = true;
    document.erase("rf");
    CHECK(parseSummary(document.dump(), "a.json", s) == ParseResult::Ok);
    CHECK(s.warnings == WarnNone);
    CHECK_FALSE(s.frequencyHz.has_value());
}

TEST_CASE("tipos errados contam como null e marcam o item") {
    RecordingSummary s;
    REQUIRE(parseSummary(wp1::get(FIXTURES + "/edge/tipos_errados.json"), "tipos_errados.json", s) == ParseResult::Ok);
    CHECK(s.warnings == WarnMissingFields);
    CHECK(s.part == 0);
    CHECK_FALSE(s.durationS.has_value());
    CHECK_FALSE(s.startUtcMs.has_value());
    CHECK_FALSE(s.frequencyHz.has_value());
    CHECK_FALSE(s.mode.has_value());
    detailsOf(FIXTURES + "/edge/tipos_errados.json", "tipos_errados.json");

    // Estruturas inesperadas nao lancam excecao.
    json document = wp1::sidecar("a", 1);
    document["time"] = 5;
    document["audio"] = json::array();
    document["finalization"] = "x";
    document["rf"] = "y";
    document["events"] = { { "a", 1 } };
    document["part"] = -3;
    document["state"] = 7;
    document["size_bytes"] = -1;
    CHECK(parseSummary(document.dump(), "a.json", s) == ParseResult::Ok);
    CHECK(s.state == RecordingState::Unknown);
    CHECK(s.part == 0);
    CHECK_FALSE(s.declaredBytes.has_value());
    RecordingDetails d;
    CHECK(parseDetails(document.dump(), s, d) == ParseResult::Ok);
}

TEST_CASE("nome de audio inseguro e ignorado") {
    RecordingSummary s;
    REQUIRE(parseSummary(wp1::get(FIXTURES + "/edge/nome_inseguro.json"), "nome_inseguro.json", s) == ParseResult::Ok);
    CHECK(s.audioFile.empty());
    CHECK((s.warnings & WarnUnsafeName));
}

TEST_CASE("bytes invalidos em um texto nao perdem o arquivo") {
    json document = wp1::sidecar("a", 1);
    document["station"] = { { "name", "XX" } };
    std::string content = document.dump();
    content.replace(content.find("XX"), 2, "R\xFF");
    RecordingSummary s;
    REQUIRE(parseSummary(content, "a.json", s) == ParseResult::Ok);
    CHECK(s.stationName == Opt<std::string>("R\xEF\xBF\xBD"));
}

TEST_CASE("JSON profundamente aninhado nao derruba a leitura") {
    std::string deep(200000, '[');
    deep += std::string(200000, ']');
    std::string content = wp1::sidecar("a", 1).dump();
    content.insert(content.size() - 1, ",\"extra\":" + deep);
    RecordingSummary s;
    CHECK(parseSummary(content, "a.json", s) == ParseResult::Ok);
    RecordingDetails d;
    CHECK(parseDetails(content, s, d) == ParseResult::Ok);
}

TEST_CASE("detalhes: secoes, unidades e todos os campos do CSV") {
    RecordingDetails d = detailsOf(FIXTURES + "/library/" + LIBRARY_WFM, LIBRARY_WFM);
    auto fields = byKey(d);
    CHECK(fields.size() == d.fields.size());     // chaves unicas
    for (const char* key : { "recording_id", "session_id", "part", "state", "finalization.reason", "audio_file",
             "metadata_file", "size_bytes", "audio.format", "time.start_utc", "time.end_utc",
             "time.utc_offset_minutes", "time.duration_s", "audio.sample_rate_hz", "audio.channels",
             "audio.bitrate_kbps", "audio.preroll_recorded_s", "audio.peak_dbfs", "audio.rms_dbfs",
             "audio.dropped_samples", "rf.tuned_frequency_hz", "rf.center_frequency_hz", "rf.band", "rf.mode",
             "rf.filter_bandwidth_hz", "rf.source", "rf.tuner_gain_db", "rf.ppm", "signal.level_unit",
             "signal.level_min", "signal.level_max", "signal.level_mean", "signal.noise_floor_mean",
             "signal.snr_min", "signal.snr_max", "signal.snr_mean", "signal.signal_losses", "station.name",
             "station.memory_name", "station.callsign", "station.country", "station.language", "station.service",
             "station.transmission_type", "station.rds.pi", "station.rds.ps", "station.rds.pty",
             "station.rds.radiotext", "receiver_hardware.dongle.product", "receiver_hardware.dongle.tuner",
             "receiver_hardware.device_model", "antenna.type", "antenna.model", "antenna.length_m",
             "antenna.orientation", "location.station_name", "location.latitude", "location.longitude",
             "location.altitude_m", "location.maidenhead", "events" }) {
        CAPTURE(key);
        CHECK(fields.count(key) == 1);
    }
    // Secoes em ordem, sem voltar.
    for (size_t i = 1; i + 1 < d.fields.size(); ++i) { CHECK((int)d.fields[i].section >= (int)d.fields[i - 1].section); }

    CHECK(fields["rf.tuned_frequency_hz"].value == Opt<std::string>("99.700 MHz"));
    CHECK(fields["rf.tuned_frequency_hz"].raw == Opt<std::string>("99700000"));
    CHECK(fields["rf.filter_bandwidth_hz"].value == Opt<std::string>("180,0 kHz"));
    CHECK(fields["signal.level_mean"].value == Opt<std::string>("-42,9 dBFS"));
    CHECK(fields["signal.level_mean"].raw == Opt<std::string>("-42.9"));
    CHECK(fields["signal.snr_mean"].value == Opt<std::string>("10,8 dB"));
    CHECK(fields["time.start_local"].value == Opt<std::string>("10/01/2026 09:00:00 (UTC-3)"));
    CHECK(fields["time.start_utc"].value == Opt<std::string>("10/01/2026 12:00:00 UTC"));
    CHECK(fields["time.start_utc"].raw == Opt<std::string>("2026-01-10T12:00:00.000Z"));
    CHECK(fields["station.rds.radiotext"].raw == Opt<std::string>("Teste, \"RDS\""));
    CHECK(fields["rf.stereo"].value == Opt<std::string>("Sim"));
    CHECK_FALSE(fields["manual.tags"].value.has_value());
    CHECK(fields["manual.comments"].fromStationFile);
    CHECK_FALSE(fields["rf.mode"].fromStationFile);

    REQUIRE(d.events.size() == 3);
    CHECK(d.events[0].type == "rds_change");
    CHECK(d.events[1].positionS == 1.5);
    CHECK(d.events[1].utcMs.has_value());
    CHECK(eventDescription(d.events[1]) == "99.700 » 99.900 MHz");
    CHECK(d.events[2].type == "evento_futuro");
    REQUIRE(d.events[2].fields.size() == 1);
    CHECK(d.events[2].fields[0] == std::make_pair(std::string("extra"), std::string("mantido")));
    CHECK_FALSE(d.eventsTruncated);
    CHECK(d.prerollS == Opt<double>(0));
}

TEST_CASE("NO BAND, dados manuais e numero de serie") {
    json document = wp1::sidecar("a", 1);
    document["rf"]["band"] = "NO BAND";
    document["manual"] = { { "rating", 4 }, { "tags", { "noite", "dx" } }, { "station", "Minha estacao" } };
    document["receiver_hardware"] = { { "dongle", { { "serial", "00000001" } } } };
    RecordingSummary s;
    REQUIRE(parseSummary(document.dump(), "a.json", s) == ParseResult::Ok);
    CHECK_FALSE(s.band.has_value());
    RecordingDetails d;
    REQUIRE(parseDetails(document.dump(), s, d) == ParseResult::Ok);
    auto fields = byKey(d);
    CHECK(fields["rf.band"].value == Opt<std::string>("Fora de faixa"));
    CHECK(fields["rf.band"].raw == Opt<std::string>("NO BAND"));
    CHECK(fields["manual.tags"].raw == Opt<std::string>("noite; dx"));
    CHECK(fields["manual.rating"].raw == Opt<std::string>("4"));
    CHECK(fields["manual.station"].fromStationFile);
    CHECK(fields["receiver_hardware.dongle.serial"].value.has_value());
    CHECK_FALSE(fields["receiver_hardware.dongle.serial"].raw.has_value());
}

TEST_CASE("eventos incompletos sao descartados, sem inventar posicao") {
    RecordingDetails d = detailsOf(FIXTURES + "/edge/eventos_ruins.json", "eventos_ruins.json");
    REQUIRE(d.events.size() == 1);
    CHECK(d.events[0].type == "signal_lost");
    CHECK(d.events[0].positionS == 99.0);
    CHECK_FALSE(d.events[0].utcMs.has_value());
    CHECK(d.events[0].fields.empty());
    CHECK(d.eventsTruncated);
}

TEST_CASE("eventos fora de ordem sao ordenados por posicao") {
    json document = wp1::sidecar("a", 1);
    document["events"] = { { { "type", "b" }, { "position_s", 2.0 } }, { { "type", "a" }, { "position_s", 1.0 } },
        { { "type", "c" }, { "position_s", -1.0 } } };
    RecordingSummary s;
    REQUIRE(parseSummary(document.dump(), "a.json", s) == ParseResult::Ok);
    RecordingDetails d;
    REQUIRE(parseDetails(document.dump(), s, d) == ParseResult::Ok);
    REQUIRE(d.events.size() == 2);
    CHECK(d.events[0].type == "a");
}

TEST_CASE("R1-07: ganho de captura em detalhes e no evento") {
    json doc = wp1::sidecar("um", 1);
    doc["audio"]["capture_gain_db"] = -12;
    doc["events"] = { { { "type", "capture_gain" }, { "position_s", 1.0 }, { "gain_db", -12 } } };
    RecordingSummary summary;
    REQUIRE(parseSummary(doc.dump(), "um.json", summary) == ParseResult::Ok);
    RecordingDetails details;
    REQUIRE(parseDetails(doc.dump(), summary, details) == ParseResult::Ok);
    auto fields = byKey(details);
    REQUIRE(fields.count("audio.capture_gain_db") == 1);
    CHECK(fields["audio.capture_gain_db"].value == Opt<std::string>("-12 dB"));
    CHECK(fields["audio.capture_gain_db"].raw == Opt<std::string>("-12"));
    REQUIRE(details.events.size() == 1);
    CHECK(eventTitle(details.events[0]) == "Ganho de gravação");
    CHECK(eventDescription(details.events[0]) == "-12 dB na captura");
}

TEST_CASE("R1-07: toda folha conhecida do schema tem campo") {
    json doc = wp1::sidecar("um", 1);
    RecordingSummary summary;
    REQUIRE(parseSummary(doc.dump(), "um.json", summary) == ParseResult::Ok);
    RecordingDetails details;
    REQUIRE(parseDetails(doc.dump(), summary, details) == ParseResult::Ok);
    auto fields = byKey(details);
    // recording-metadata.schema.json e .md do SDR++. Fora da tela: "schema",
    // "schema_version" (formato) e "audio.duration_s" (igual a time.duration_s).
    for (const char* key : { "recording_id", "session_id", "part", "state", "finalization.reason",
             "finalization.finalized", "finalization.recovered", "audio_file", "metadata_file", "size_bytes",
             "time.start_utc", "time.end_utc", "time.utc_offset_minutes", "time.duration_s", "audio.format",
             "audio.encoder", "audio.encoder_version", "audio.bitrate_kbps", "audio.flac_level",
             "audio.sample_rate_hz", "audio.input_sample_rate_hz", "audio.channels", "audio.bits_per_sample",
             "audio.preroll_configured_s", "audio.preroll_recorded_s", "audio.dropped_samples", "audio.peak_dbfs",
             "audio.rms_dbfs", "audio.clipped_samples", "audio.capture_gain_db", "events_truncated" }) {
        CAPTURE(key);
        CHECK(fields.count(key) == 1);
    }
}

TEST_CASE("R1-08: lista ou objeto presente nao vira Nao informado") {
    json doc = wp1::sidecar("um", 1);
    doc["manual"] = { { "sinpo", { 4, 3, 4, 4, 3 } }, { "comments", std::string() }, { "rating", nullptr } };
    doc["frontend"] = { { "filters", { { { "name", "BPF" } } } }, { "amplifiers", json::array() } };
    doc["antenna"] = { { "type", { { "a", std::string(2000, 'x') } } } };
    RecordingSummary summary;
    REQUIRE(parseSummary(doc.dump(), "um.json", summary) == ParseResult::Ok);
    RecordingDetails details;
    REQUIRE(parseDetails(doc.dump(), summary, details) == ParseResult::Ok);
    auto fields = byKey(details);
    CHECK(fields["manual.sinpo"].value == Opt<std::string>("[4,3,4,4,3]"));
    CHECK(fields["manual.sinpo"].raw == Opt<std::string>("[4,3,4,4,3]"));
    CHECK(fields["frontend.filters"].value == Opt<std::string>("{\"name\":\"BPF\"}"));
    CHECK(fields["frontend.filters"].raw.has_value());
    CHECK_FALSE(fields["frontend.amplifiers"].value.has_value());
    CHECK_FALSE(fields["manual.rating"].value.has_value());
    CHECK_FALSE(fields["manual.comments"].value.has_value());
    REQUIRE(fields["antenna.type"].value.has_value());
    CHECK(fields["antenna.type"].value->size() <= 210);
}

TEST_CASE("R1-17: part ausente ou invalida nao vira 1") {
    for (const json& part : { json(nullptr), json("2"), json(0) }) {
        json doc = wp1::sidecar("um", 1);
        doc["part"] = part;
        RecordingSummary summary;
        REQUIRE(parseSummary(doc.dump(), "um.json", summary) == ParseResult::Ok);
        CHECK(summary.part == 0);
    }
}

TEST_CASE("fuso aparece como UTC-3 e o CSV guarda os minutos") {
    auto sidecar = wp1::sidecar("a", 1);
    sidecar["time"]["utc_offset_minutes"] = -180;
    const std::string content = sidecar.dump();
    RecordingSummary s;
    REQUIRE(parseSummary(content, "a.json", s) == ParseResult::Ok);
    RecordingDetails d;
    REQUIRE(parseDetails(content, s, d) == ParseResult::Ok);
    auto fields = byKey(d);
    CHECK(fields["time.utc_offset_minutes"].value.value_or("") == "UTC-3");
    CHECK(fields["time.utc_offset_minutes"].raw.value_or("") == "-180");
}
