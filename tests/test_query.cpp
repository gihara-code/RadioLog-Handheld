#include <doctest.h>

#include "core/query.h"
#include "wp2_support.h"

using namespace radiolog;

namespace {
RecordingSummary item(const std::string& id, int64_t start, double hz) {
    RecordingSummary s;
    s.recordingId = id;
    s.metadataFile = id + ".json";
    s.audioFile = id + ".wav";
    s.state = RecordingState::Complete;
    s.startUtcMs = start;
    s.frequencyHz = hz;
    return s;
}
std::vector<std::string> ids(const CatalogSnapshot& c, const AnnotationStore& a, const Query& q) {
    std::vector<std::string> out;
    for (size_t i : runQuery(c, a, q)) { out.push_back(c.items[i].recordingId); }
    return out;
}
using Ids = std::vector<std::string>;
}

TEST_CASE("emissora exibida, filtros, pesquisa e ordenacao") {
    wp2::TempDir dir;
    AnnotationStore notes(dir.path);
    REQUIRE(notes.load().ok);
    CatalogSnapshot catalog;
    catalog.items = { item("a", 1000, 7355000), item("b", 2000, 99700000), item("c", 3000, 999500) };
    catalog.items[0].stationName = "RDS A";
    catalog.items[0].memoryName = "Memória";
    catalog.items[0].mode = "AM";
    catalog.items[1].stationName = "  Rádio Ção ";
    catalog.items[1].mode = "WFM";
    catalog.items[1].band = "FM";
    catalog.items[2].state = RecordingState::Active;
    catalog.items[2].warnings = WarnActiveStale;
    catalog.items[2].startUtcMs.reset();
    catalog.items[2].durationS = 5;

    Annotation n;
    n.recordingId = "a";
    n.rating = 4;
    n.tags = { "Noturna" };
    n.comments = "sinal fraco";
    REQUIRE(notes.put(n).ok);

    CHECK(effectiveStation(catalog.items[0], nullptr).origin == StationOrigin::Memory);
    CHECK(effectiveStation(catalog.items[1], nullptr).name == "Rádio Ção");
    CHECK(effectiveStation(catalog.items[1], nullptr).origin == StationOrigin::Rds);
    CHECK(effectiveStation(catalog.items[2], nullptr).origin == StationOrigin::None);
    Annotation user;
    user.station = "Minha";
    CHECK(effectiveStation(catalog.items[0], &user).origin == StationOrigin::User);

    Query q;
    CHECK_FALSE(q.hasFilters());
    CHECK(ids(catalog, notes, q) == Ids { "b", "a", "c" });
    q.descending = false;
    CHECK(ids(catalog, notes, q) == Ids { "a", "b", "c" });
    q.sort = SortKey::Frequency;
    CHECK(ids(catalog, notes, q) == Ids { "c", "a", "b" });
    q.sort = SortKey::Rating;
    q.descending = true;
    CHECK(ids(catalog, notes, q) == Ids { "a", "b", "c" });
    q.sort = SortKey::Station;
    q.descending = false;
    CHECK(ids(catalog, notes, q) == Ids { "a", "b", "c" });
    q.sort = SortKey::Duration;
    CHECK(ids(catalog, notes, q) == Ids { "c", "b", "a" });
    q.sort = SortKey::State;
    q.descending = true;
    CHECK(ids(catalog, notes, q) == Ids { "c", "b", "a" });

    auto search = [&](const char* text) {
        Query s;
        s.text = text;
        return ids(catalog, notes, s);
    };
    CHECK(search("cao") == Ids { "b" });
    CHECK(search("NOTURNA fraco") == Ids { "a" });
    CHECK(search("7355") == Ids { "a" });
    CHECK(search("7,355") == Ids { "a" });
    CHECK(search("99.700") == Ids { "b" });
    CHECK(search("999.500") == Ids { "c" });
    CHECK(search("c.wav") == Ids { "c" });
    CHECK(search("nada").empty());

    auto filtered = [&](auto change) {
        Query f;
        change(f);
        CHECK(f.hasFilters());
        return ids(catalog, notes, f);
    };
    CHECK(filtered([](Query& f) { f.bands = { "" }; }) == Ids { "a", "c" });
    CHECK(filtered([](Query& f) { f.modes = { "WFM" }; }) == Ids { "b" });
    CHECK(filtered([](Query& f) { f.stations = { "Memória" }; }) == Ids { "a" });
    CHECK(filtered([](Query& f) { f.states = { RecordingState::Active }; }) == Ids { "c" });
    CHECK(filtered([](Query& f) { f.fromUtcMs = 1000; f.toUtcMs = 2000; }) == Ids { "a" });
    CHECK(filtered([](Query& f) { f.minRating = 3; }) == Ids { "a" });
    CHECK(filtered([](Query& f) { f.onlyUnrated = true; }) == Ids { "b", "c" });
    CHECK(filtered([](Query& f) { f.onlyProblems = true; }).empty());

    Facets facets = collectFacets(catalog, notes);
    REQUIRE(facets.bands.size() == 2);
    CHECK(facets.bands[0].value == "FM");
    CHECK(facets.bands[1].value == "");
    CHECK(facets.bands[1].count == 2);
    CHECK(facets.modes.size() == 3);
    CHECK(facets.stations.front().value == "Memória");
}

TEST_CASE("so sessoes com varias partes") {
    wp2::TempDir dir;
    AnnotationStore notes(dir.path);
    REQUIRE(notes.load().ok);
    CatalogSnapshot catalog;
    catalog.items = { item("a", 1000, 1e6), item("b", 2000, 1e6), item("c", 3000, 1e6), item("d", 4000, 1e6) };
    catalog.items[0].sessionId = "s1";
    catalog.items[1].sessionId = "s1";
    catalog.items[2].sessionId = "s2";
    catalog.items[3].sessionId = "s3";
    catalog.items[3].part = 2;              // a parte 1 foi apagada

    Query q;
    q.onlyMultipart = true;
    CHECK(q.hasFilters());
    CHECK(ids(catalog, notes, q) == Ids { "d", "b", "a" });
}
