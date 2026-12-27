#include "core/format.h"

#include <doctest.h>

#include <algorithm>
#include <set>

using namespace radiolog;

TEST_CASE("frequencia em MHz e kHz, com Hz a parte") {
    auto text = [](double hz) {
        FrequencyText f = formatFrequency(hz);
        return f.value + "|" + f.extraHz + "|" + f.unit;
    };
    CHECK(text(7355000) == "7.355||MHz");
    CHECK(text(99700000) == "99.700||MHz");
    CHECK(text(108000500) == "108.000|.500|MHz");
    CHECK(text(1000000) == "1.000||MHz");
    CHECK(text(810000) == "810||kHz");
    CHECK(text(810007) == "810|.007|kHz");
    CHECK(text(999999) == "999|.999|kHz");
    CHECK(text(1600000000.0) == "1600.000||MHz");
    CHECK(text(-1) == "0||kHz");
}

TEST_CASE("duracao, tamanho e numeros") {
    CHECK(formatDuration(0) == "0:00");
    CHECK(formatDuration(560.7525) == "9:21");
    CHECK(formatDuration(3599.6) == "1:00:00");
    CHECK(formatDuration(3723) == "1:02:03");
    CHECK(formatDuration(-3) == "0:00");
    CHECK(formatBytes(0) == "0 B");
    CHECK(formatBytes(1023) == "1023 B");
    CHECK(formatBytes(1536) == "1,5 KB");
    CHECK(formatBytes(8972928) == "8,6 MB");
    CHECK(formatBytes(1048575) == "1,0 MB");
    CHECK(formatBytes(3ull << 30) == "3,0 GB");
    CHECK(formatNumber(10.84, 1) == "10,8");
    CHECK(formatNumber(-42.94, 1) == "-42,9");
    CHECK(formatNumber(-0.01, 1) == "0,0");
    CHECK(formatNumber(7, 0) == "7");
}

TEST_CASE("data e hora no fuso da gravacao") {
    int64_t ms = 1798307051522; // 2026-12-26T17:44:11.522Z
    CHECK(formatDate(ms, -300) == "26/12/26");
    CHECK(formatTime(ms, -300) == "12:44");
    CHECK(formatTime(ms, std::nullopt) == "17:44 UTC");
    CHECK(formatDate(ms, 600) == "27/12/26");
    CHECK(formatTime(ms, 330) == "23:14");
}

TEST_CASE("rotulos e eventos") {
    CHECK(std::string(stateLabel(RecordingState::Active)) == "Gravando");
    CHECK(std::string(stateLabel(RecordingState::Unknown)) == TEXT_UNAVAILABLE);
    CHECK(reasonLabel("interrupted") == "Interrompida (queda ou desligamento)");
    CHECK(reasonLabel("motivo_novo") == "motivo_novo");
    CHECK(reasonLabel("") == TEXT_UNAVAILABLE);

    auto event = [](const char* type, std::vector<std::pair<std::string, std::string>> fields) {
        RecordingEvent e;
        e.type = type;
        e.fields = std::move(fields);
        return e;
    };
    CHECK(eventTitle(event("signal_lost", {})) == "Sinal perdido");
    CHECK(eventTitle(event("evento_futuro", {})) == "evento_futuro");
    CHECK(eventTitle(event("", {})) == "Evento");
    CHECK(eventDescription(event("frequency_change", { { "from_hz", "7355000" }, { "to_hz", "7360000" } })) == "7.355 » 7.360 MHz");
    CHECK(eventDescription(event("frequency_change", { { "from_hz", "810000" }, { "to_hz", "1000000" } })) == "810 kHz » 1.000 MHz");
    CHECK(eventDescription(event("frequency_change", { { "to_hz", "7360000" } })) == "Não informado » 7.360 MHz");
    CHECK(eventDescription(event("signal_lost", { { "snr_db", "2.1" } })) == "SNR 2,1 dB");
    CHECK(eventDescription(event("signal_lost", {})).empty());
    CHECK(eventDescription(event("mode_change", { { "field", "mode" }, { "from", "WFM" }, { "to", "AM" } })) == "WFM » AM");
    CHECK(eventDescription(event("bandwidth_change", { { "from", "180000" }, { "to", "12500.0" } })) == "180 kHz » 12,5 kHz");
    CHECK(eventDescription(event("stereo_change", { { "from", "false" }, { "to", "true" } })) == "desligado » ligado");
    CHECK(eventDescription(event("gain_change", { { "to", "28.0" } })) == "Não informado » 28 dB");
    CHECK(eventDescription(event("rds_change", { { "pi", "F0F0" }, { "ps", "SINTETIC" } })) == "SINTETIC · PI F0F0");
    CHECK(eventDescription(event("overload", { { "dropped_samples", "12" } })) == "12 amostras perdidas");
    CHECK(eventDescription(event("audio_sample_rate_change", { { "from_hz", "48000" }, { "to_hz", "44100" } })) == "48000 » 44100 Hz");
    CHECK(eventDescription(event("novo", { { "x", "1" } })) == "x 1");
}

TEST_CASE("foldText remove caixa e acento latino") {
    CHECK(foldText("AÇÃO São José") == "acao sao jose");
    CHECK(foldText("Ærø Straße Łódź") == "aero strasse lodz");
    CHECK(foldText("e\xCC\x81" "x") == "ex");
    CHECK(foldText("2 × 3 ÷ Þ") == "2 × 3 ÷ Þ");
    CHECK(foldText("Радио 日本") == "Радио 日本");
    CHECK(foldText("\xFF" "A") == "\xFF" "a");
}

TEST_CASE("sanitizeUtf8 troca so o que e invalido") {
    const std::string bad = "\xEF\xBF\xBD";
    CHECK(sanitizeUtf8("Rádio 日本 \xF0\x9F\x93\xBB") == "Rádio 日本 \xF0\x9F\x93\xBB");
    CHECK(sanitizeUtf8("a\xFFz") == "a" + bad + "z");
    CHECK(sanitizeUtf8("a\xC3") == "a" + bad);
    CHECK(sanitizeUtf8("\xC0\xAF") == bad + bad);
    CHECK(sanitizeUtf8("\xED\xA0\x80") == bad + bad + bad);
    CHECK(sanitizeUtf8("\xE2\x82z") == bad + "z");
}

TEST_CASE("listas de paises e idiomas: sem repeticao e em ordem") {
    for (const auto* names : { &countryNames(), &languageNames() }) {
        CHECK(names->size() > 100);
        std::set<std::string> unique(names->begin(), names->end());
        CHECK(unique.size() == names->size());
        CHECK(std::is_sorted(names->begin(), names->end(), [](const std::string& a, const std::string& b) { return foldText(a) < foldText(b); }));
        for (const auto& name : *names) { CHECK(sanitizeUtf8(name) == name); }
    }
    CHECK(std::count(countryNames().begin(), countryNames().end(), "Brasil") == 1);
    CHECK(std::count(languageNames().begin(), languageNames().end(), "Português") == 1);
}

TEST_CASE("banda na tela em portugues; desconhecida sai como veio") {
    CHECK(radiolog::bandName("41m Broadcast") == "41 m Radiodifusão");
    CHECK(radiolog::bandName("20m Ham Band") == "20 m Radioamador");
    CHECK(radiolog::bandName("70cm Ham Band") == "70 cm Radioamador");
    CHECK(radiolog::bandName("Broadcast AM") == "Radiodifusão AM");
    CHECK(radiolog::bandName("FM") == "FM");
    CHECK(radiolog::bandName("Banda inventada") == "Banda inventada");
}
