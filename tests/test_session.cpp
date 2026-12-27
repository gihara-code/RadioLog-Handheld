#include "core/session.h"
#include "wp1_testing.h"

#include <doctest.h>

#include <atomic>

using namespace radiolog;

namespace {

RecordingSummary item(const std::string& name, const std::string& session, int part, Opt<int64_t> start, Opt<double> duration) {
    RecordingSummary out;
    out.metadataFile = name;
    out.sessionId = session;
    out.part = part;
    out.startUtcMs = start;
    out.durationS = duration;
    out.state = RecordingState::Complete;
    return out;
}

}

TEST_CASE("sessoes: ordem das partes, lacunas e totais") {
    CatalogSnapshot catalog;
    catalog.items = { item("a3", "s1", 3, 3000, 10.0), item("a1", "s1", 1, 1000, 20.0), item("b", "s2", 1, 5000, 1.0),
        item("c2", "s3", 2, 4000, std::nullopt), item("c2b", "s3", 2, 4500, 2.0) };
    std::vector<Session> sessions = groupSessions(catalog);
    REQUIRE(sessions.size() == 3);
    CHECK(sessions[0].sessionId == "s2");
    CHECK(sessions[1].sessionId == "s3");
    CHECK(sessions[2].sessionId == "s1");

    CHECK(sessions[2].items == std::vector<size_t>{ 1, 0 });
    CHECK(sessions[2].missingParts == std::vector<int>{ 2 });
    CHECK(sessions[2].knownDurationS == 30.0);
    CHECK(sessions[2].durationIsPartial);
    CHECK(sessions[2].startUtcMs == Opt<int64_t>(1000));
    CHECK_FALSE(sessions[2].duplicateParts);

    CHECK(sessions[1].duplicateParts);
    CHECK(sessions[1].missingParts == std::vector<int>{ 1 });
    CHECK(sessions[1].durationIsPartial);
    CHECK_FALSE(sessions[0].durationIsPartial);
    CHECK(sessions[0].missingParts.empty());
}

TEST_CASE("sem session_id cada item fica sozinho; sem data vai para o fim") {
    CatalogSnapshot catalog;
    catalog.items = { item("z", "", 7, std::nullopt, std::nullopt), item("y", "", 1, 10, 1.0), item("x", "s", 1, std::nullopt, 1.0) };
    catalog.items[0].state = RecordingState::Active;
    catalog.items[1].state = RecordingState::Incomplete;
    std::vector<Session> sessions = groupSessions(catalog);
    REQUIRE(sessions.size() == 3);
    CHECK(sessions[0].items == std::vector<size_t>{ 1 });
    CHECK(sessions[0].hasIncomplete);
    CHECK(sessions[1].items == std::vector<size_t>{ 2 });
    CHECK(sessions[2].items == std::vector<size_t>{ 0 });
    CHECK(sessions[2].hasActive);
    CHECK(sessions[2].missingParts.empty());
    CHECK(groupSessions(CatalogSnapshot()).empty());
}

TEST_CASE("part absurda nao gera lista gigante") {
    CatalogSnapshot catalog;
    catalog.items = { item("a", "s", 1000000, 1, 1.0) };
    CHECK(groupSessions(catalog)[0].missingParts.size() == 1000);
}

TEST_CASE("sessoes das fixtures") {
    wp1::TempDir cache;
    Catalog catalog(cache.path);
    catalog.open(std::string(RADIOLOG_FIXTURES) + "/library");
    std::atomic<bool> cancel{ false };
    catalog.scan(cancel, {});
    CatalogPtr snapshot = catalog.snapshot();
    int three = 0, gap = 0, rateChange = 0;
    for (const Session& session : groupSessions(*snapshot)) {
        const std::string& first = snapshot->items[session.items[0]].metadataFile;
        if (first.find("20260203") == 0) {
            REQUIRE(session.items.size() == 3);
            for (size_t i = 0; i < 3; ++i) { CHECK(snapshot->items[session.items[i]].part == (int)i + 1); }
            CHECK(session.missingParts.empty());
            ++three;
        }
        if (first.find("20260404") == 0) {
            CHECK(session.missingParts == std::vector<int>{ 2 });
            ++gap;
        }
        if (first.find("20260301") == 0) {
            CHECK(session.items.size() == 2);
            ++rateChange;
        }
    }
    CHECK(three == 1);
    CHECK(gap == 1);
    CHECK(rateChange == 1);
}

TEST_CASE("R1-17: parte desconhecida nao conta como duplicada nem como lacuna") {
    CatalogSnapshot catalog;
    catalog.items = { item("a", "s", 1, 1, 1.0), item("b", "s", 0, 2, 1.0), item("c", "s", 0, 3, 1.0) };
    Session session = groupSessions(catalog)[0];
    CHECK_FALSE(session.duplicateParts);
    CHECK(session.missingParts.empty());
    CHECK(session.items.front() == 0);
}
