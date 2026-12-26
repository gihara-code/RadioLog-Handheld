#include <doctest.h>

#include "core/annotations.h"
#include "wp2_support.h"

using namespace radiolog;
using wp2::json;

namespace {
Annotation note(const std::string& id, const std::string& station) {
    Annotation a;
    a.recordingId = id;
    a.station = station;
    return a;
}
size_t lines(const std::string& text) {
    size_t n = 0;
    for (char c : text) { n += c == '\n'; }
    return n;
}
}

TEST_CASE("persistencia depois de reabrir, com limpeza de espacos e etiquetas") {
    wp2::TempDir dir;
    std::string data = dir.file("sub/dados");
    {
        AnnotationStore store(data);
        REQUIRE(store.load().ok);
        Annotation a = note("id1", "  Rádio Exemplo  ");
        a.country = "   ";
        a.sinpo = { 4, 5, std::nullopt, 4, 5 };
        a.rating = 5;
        a.tags = { "DX", " noturna ", "DX", "" };
        a.comments = "linha 1\nlinha \"2\", fim";
        REQUIRE(store.put(a).ok);
        CHECK(store.dirty());
        REQUIRE(store.flush().ok);
        CHECK_FALSE(store.dirty());
    }
    AnnotationStore store(data);
    int invalid = -1;
    REQUIRE(store.load(&invalid).ok);
    CHECK(invalid == 0);
    auto a = store.get("id1");
    REQUIRE(a);
    CHECK(*a->station == "Rádio Exemplo");
    CHECK_FALSE(a->country);
    CHECK(*a->sinpo[0] == 4);
    CHECK_FALSE(a->sinpo[2]);
    CHECK(*a->rating == 5);
    CHECK(a->tags == std::vector<std::string> { "DX", "noturna" });
    CHECK(*a->comments == "linha 1\nlinha \"2\", fim");
    CHECK(a->updatedUtcMs > 0);
}

TEST_CASE("faixas invalidas falham sem mudar nada; esvaziar remove") {
    wp2::TempDir dir;
    AnnotationStore store(dir.path);
    REQUIRE(store.load().ok);
    Annotation a = note("id1", "A");
    REQUIRE(store.put(a).ok);
    uint64_t generation = store.generation();
    a.rating = 6;
    CHECK_FALSE(store.put(a).ok);
    a.rating.reset();
    a.sinpo[1] = 0;
    CHECK_FALSE(store.put(a).ok);
    CHECK_FALSE(store.put(note("", "x")).ok);
    CHECK(store.generation() == generation);

    Annotation empty;
    empty.recordingId = "id1";
    REQUIRE(store.put(empty).ok);
    CHECK_FALSE(store.get("id1"));
    REQUIRE(store.flush().ok);
    AnnotationStore again(dir.path);
    REQUIRE(again.load().ok);
    CHECK_FALSE(again.get("id1"));
}

TEST_CASE("linha cortada e linhas ruins: ignoradas, contadas e guardadas") {
    wp2::TempDir dir;
    std::string path = dir.file("annotations.jsonl");
    wp2::write(path, "{\"recording_id\":\"ok\",\"station\":\"A\",\"rating\":9}\n"
                     "isto nao e json\n"
                     "{\"recording_id\":\"cortada\",\"stat");
    AnnotationStore store(dir.path);
    int invalid = 0;
    REQUIRE(store.load(&invalid).ok);
    CHECK(invalid == 3);
    CHECK(*store.get("ok")->station == "A");
    CHECK_FALSE(store.get("ok")->rating);
    CHECK_FALSE(store.get("cortada"));

    // A linha cortada nao engole a nova.
    REQUIRE(store.put(note("novo", "B")).ok);
    REQUIRE(store.flush().ok);
    AnnotationStore again(dir.path);
    REQUIRE(again.load().ok);
    CHECK(*again.get("novo")->station == "B");

    for (int i = 0; i < 12; ++i) {
        REQUIRE(again.put(note("novo", "B" + std::to_string(i))).ok);
        REQUIRE(again.flush().ok);
    }
    std::string rejected = wp2::read(dir.file("annotations.rejected.jsonl"));
    CHECK(rejected.find("isto nao e json") != std::string::npos);
    CHECK(rejected.find("\"cortada\",\"stat") != std::string::npos);
    CHECK(rejected.find("\"rating\":9") != std::string::npos);
    CHECK(wp2::read(path).find("isto nao") == std::string::npos);
    CHECK(wp2::exists(path + ".bak"));
    AnnotationStore final_(dir.path);
    REQUIRE(final_.load(&invalid).ok);
    CHECK(invalid == 0);
    CHECK(*final_.get("ok")->station == "A");
    CHECK(*final_.get("novo")->station == "B11");
}

TEST_CASE("compactacao preserva campos e linhas de versoes futuras") {
    wp2::TempDir dir;
    std::string path = dir.file("annotations.jsonl");
    wp2::write(path, "{\"v\":2,\"recording_id\":\"x\",\"station\":\"A\",\"qsl\":{\"sent\":true}}\n"
                     "{\"v\":2,\"outro_tipo\":1}\n");
    AnnotationStore store(dir.path);
    REQUIRE(store.load().ok);
    for (int i = 0; i < 20; ++i) {
        Annotation a = *store.get("x");
        a.rating = 1 + i % 5;
        REQUIRE(store.put(a).ok);
        REQUIRE(store.flush().ok);
    }
    std::string text = wp2::read(path);
    CHECK(lines(text) <= 5);
    CHECK(text.find("outro_tipo") != std::string::npos);
    CHECK(text.find("\"qsl\":{\"sent\":true}") != std::string::npos);
}

TEST_CASE("falha de gravacao mantem pendente; escrita parcial nao corrompe o resto") {
    wp2::TempDir dir;
    std::string path = dir.file("annotations.jsonl");
    AnnotationStore store(dir.path);
    REQUIRE(store.load().ok);
    REQUIRE(::mkdir(path.c_str(), 0755) == 0);
    REQUIRE(store.put(note("a", "um")).ok);
    CHECK_FALSE(store.flush().ok);
    CHECK(store.dirty());
    ::rmdir(path.c_str());
    CHECK(store.flush().ok);

    REQUIRE(store.put(note("b", std::string(500, 'x'))).ok);
    {
        wp2::DiskFull full(wp2::read(path).size() + 40);
        CHECK_FALSE(store.flush().ok);
    }
    CHECK(store.dirty());
    {
        AnnotationStore disk(dir.path);
        int invalid = 0;
        REQUIRE(disk.load(&invalid).ok);
        CHECK(invalid == 1);
        CHECK(disk.get("a"));
    }
    CHECK(store.flush().ok);
    AnnotationStore again(dir.path);
    REQUIRE(again.load().ok);
    CHECK(again.get("a"));
    CHECK(again.get("b")->station->size() == 500);
}

TEST_CASE("leitura impossivel bloqueia alteracoes") {
    wp2::TempDir dir;
    REQUIRE(::mkdir(dir.file("annotations.jsonl").c_str(), 0755) == 0);
    AnnotationStore store(dir.path);
    CHECK_FALSE(store.load().ok);
    CHECK_FALSE(store.put(note("a", "x")).ok);
    CHECK_FALSE(store.dirty());
}

TEST_CASE("sugestoes, favoritos e ultima anotacao") {
    wp2::TempDir dir;
    AnnotationStore store(dir.path);
    REQUIRE(store.load().ok);
    for (auto [id, station] : { std::pair<const char*, const char*> { "1", "Beta" }, { "2", "Beta" }, { "3", "Álfa" }, { "4", "Casa" } }) {
        REQUIRE(store.put(note(id, station)).ok);
    }
    store.setFavorite(SuggestionField::Station, "Zulu", true);
    auto s = store.suggestions(SuggestionField::Station);
    REQUIRE(s.size() == 4);
    CHECK(s[0].value == "Zulu");
    CHECK(s[0].favorite);
    CHECK(s[1].value == "Beta");
    CHECK(s[1].uses == 2);
    CHECK(s[2].value == "Álfa");
    CHECK(s[3].value == "Casa");
    CHECK(store.latest("4")->recordingId == "3");
    CHECK(store.latest("")->recordingId == "4");
    REQUIRE(store.flush().ok);
    AnnotationStore again(dir.path);
    REQUIRE(again.load().ok);
    CHECK(again.suggestions(SuggestionField::Station)[0].value == "Zulu");
    again.setFavorite(SuggestionField::Station, "Zulu", false);
    REQUIRE(again.flush().ok);
    AnnotationStore third(dir.path);
    REQUIRE(third.load().ok);
    CHECK(third.suggestions(SuggestionField::Station).size() == 3);
}

TEST_CASE("marcar como excluida e reanexar") {
    wp2::TempDir dir;
    AnnotationStore store(dir.path);
    REQUIRE(store.load().ok);
    REQUIRE(store.put(note("a", "X")).ok);
    RecordingSummary item;
    item.recordingId = "a";
    item.audioFile = "a.wav";
    item.frequencyHz = 7355000.0;
    store.markDeleted(item, 1234);
    item.recordingId = "sem-anotacao";
    store.markDeleted(item, 1234);
    REQUIRE(store.flush().ok);
    AnnotationStore again(dir.path);
    REQUIRE(again.load().ok);
    REQUIRE(again.deletedOnes().size() == 1);
    CHECK(*again.deletedOnes()[0].deletedUtcMs == 1234);
    CHECK(*again.deletedOnes()[0].deletedAudioFile == "a.wav");
    CHECK(*again.deletedOnes()[0].deletedFrequencyHz == 7355000.0);
    CHECK_FALSE(again.deletedOnes()[0].deletedMode);
    again.reattach({ "a", "outro" });
    CHECK(again.deletedOnes().empty());
    REQUIRE(again.flush().ok);
    AnnotationStore third(dir.path);
    REQUIRE(third.load().ok);
    CHECK(third.deletedOnes().empty());
    CHECK(third.get("a"));
}
