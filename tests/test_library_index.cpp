#include "core/library_index.h"
#include "core/folder_watch.h"
#include "wp1_testing.h"

#include <doctest.h>

#include <atomic>
#include <chrono>
#include <set>
#include <thread>

using namespace radiolog;
using nlohmann::json;

namespace {

const std::string FIXTURES = RADIOLOG_FIXTURES;
// Ferramenta do SDR++, repositorio irmao; so leitura, sempre sobre copias.
const std::string TOOL = FIXTURES + "/../../../SDRPlusPlus-Handheld/tools/recordings/recordings.py";

bool haveTool() { return statFile(TOOL).has_value() && std::system("python3 -c pass >/dev/null 2>&1") == 0; }
int tool(const char* command, const std::string& folder) {
    return std::system(("python3 -B '" + TOOL + "' " + command + " '" + folder + "' >/dev/null").c_str());
}

std::string line(const std::string& id, const std::string& metadata) {
    return json({ { "recording_id", id }, { "metadata_file", metadata }, { "audio_file", "a.wav" } }).dump() + "\n";
}

void appendLikeSdrpp(const std::string& path, const std::string& text) {
    FILE* file = std::fopen(path.c_str(), "a+b");
    REQUIRE(file);
    bool cut = !std::fseek(file, -1, SEEK_END) && std::fgetc(file) != '\n';
    std::fseek(file, 0, SEEK_END);
    std::string all = (cut ? "\n" : "") + text;
    REQUIRE(std::fwrite(all.data(), 1, all.size(), file) == all.size());
    std::fflush(file);
    std::fclose(file);
}

}

TEST_CASE("leitura tolera linhas invalidas e id repetido") {
    wp1::TempDir dir;
    CHECK_FALSE(readIndex(dir.path).exists);
    wp1::put(dir.file(INDEX_FILE), wp1::get(FIXTURES + "/edge/recordings.jsonl"));
    IndexReadResult result = readIndex(dir.path);
    CHECK(result.exists);
    CHECK(result.invalidLines == 4);   // texto solto, objeto cortado, lista e final cortado
    REQUIRE(result.entries.size() == 2);
    CHECK(result.entries[0].metadataFile == "audio_ausente.json");
    CHECK(result.entries[1].audioFile == "fantasma.wav");
}

TEST_CASE("remocao preserva byte a byte as outras linhas") {
    wp1::TempDir dir;
    std::string original = wp1::get(FIXTURES + "/edge/recordings.jsonl");
    wp1::put(dir.file(INDEX_FILE), original);
    std::string expected;
    for (size_t at = 0; at < original.size();) {
        size_t end = original.find('\n', at);
        size_t next = end == std::string::npos ? original.size() : end + 1;
        std::string one = original.substr(at, next - at);
        if (one.find("\"metadata_file\":\"audio_ausente.json\"") == std::string::npos) { expected += one; }
        at = next;
    }
    IndexEntry entry{ "ab577097-09f6-4ea6-8100-ab4a3facfb5b", "audio_ausente.json", "audio_ausente.wav" };

    CHECK(removeIndexEntry(dir.path, entry, true) == IndexUpdate::Deferred);
    CHECK(wp1::get(dir.file(INDEX_FILE)) == original);

    CHECK(removeIndexEntry(dir.path, entry, false) == IndexUpdate::Updated);
    CHECK(wp1::get(dir.file(INDEX_FILE)) == expected);
    CHECK(removeIndexEntry(dir.path, entry, false) == IndexUpdate::NothingToDo);
    CHECK_FALSE(statFile(dir.file("recordings.jsonl.radiolog.tmp")).has_value());
}

TEST_CASE("id e metadata_file precisam coincidir") {
    wp1::TempDir dir;
    CHECK(removeIndexEntry(dir.path, { "x", "x.json", "" }, false) == IndexUpdate::NothingToDo);
    std::string content = line("x", "x.json") + line("x", "copia.json") + line("y", "x.json");
    wp1::put(dir.file(INDEX_FILE), content);
    CHECK(removeIndexEntry(dir.path, { "x", "outro.json", "" }, false) == IndexUpdate::NothingToDo);
    CHECK(removeIndexEntry(dir.path, { "", "x.json", "" }, false) == IndexUpdate::NothingToDo);
    CHECK(wp1::get(dir.file(INDEX_FILE)) == content);
    CHECK(removeIndexEntry(dir.path, { "x", "x.json", "" }, false) == IndexUpdate::Updated);
    CHECK(wp1::get(dir.file(INDEX_FILE)) == line("x", "copia.json") + line("y", "x.json"));
}

TEST_CASE("falha ao gravar nao toca no indice") {
    wp1::TempDir dir;
    wp1::put(dir.file(INDEX_FILE), line("x", "x.json"));
    // O temporario nao pode ser criado (ja existe uma pasta com o nome).
    REQUIRE(makeDirectories(dir.file("recordings.jsonl.radiolog.tmp")));
    CHECK(removeIndexEntry(dir.path, { "x", "x.json", "" }, false) == IndexUpdate::Failed);
    CHECK(wp1::get(dir.file(INDEX_FILE)) == line("x", "x.json"));
}

TEST_CASE("nenhuma linha some com o SDR++ anexando ao mesmo tempo") {
    wp1::TempDir dir;
    std::string path = dir.file(INDEX_FILE);
    std::string seed;
    const int removals = 5;
    for (int i = 0; i < removals; ++i) { seed += line(wp1::uuid(i), "old" + std::to_string(i) + ".json"); }
    for (int i = 0; i < 2000; ++i) { seed += line(wp1::uuid(1000 + i), "keep.json"); }
    wp1::put(path, seed);

    std::atomic<bool> stop{ false };
    int appended = 0;
    std::thread sdrpp([&] {
        while (!stop) {
            appendLikeSdrpp(path, line(wp1::uuid(100000 + appended), "new.json"));
            ++appended;
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
    });
    int updated = 0;
    for (int i = 0; i < removals; ++i) {
        IndexUpdate result = removeIndexEntry(dir.path, { wp1::uuid(i), "old" + std::to_string(i) + ".json", "" }, false);
        CHECK(result != IndexUpdate::Failed);
        if (result == IndexUpdate::Updated) { ++updated; }
    }
    stop = true;
    sdrpp.join();

    IndexReadResult after = readIndex(dir.path);
    CHECK(after.invalidLines == 0);
    std::set<std::string> ids;
    for (const auto& entry : after.entries) { ids.insert(entry.recordingId); }
    CHECK(appended > 50);
    int lost = 0;
    for (int i = 0; i < appended; ++i) { lost += ids.count(wp1::uuid(100000 + i)) ? 0 : 1; }
    for (int i = 0; i < 2000; ++i) { lost += ids.count(wp1::uuid(1000 + i)) ? 0 : 1; }
    CHECK(lost == 0);
    CHECK(ids.size() == (size_t)(2000 + appended + removals - updated));
}

TEST_CASE("reconstrucao: ordem, chaves e gravacao ativa") {
    wp1::TempDir dir;
    wp1::copyFolder(FIXTURES + "/library", dir.path);
    CHECK(rebuildIndex(dir.path) == IndexUpdate::Deferred);   // ha uma ativa
    REQUIRE(::unlink(dir.file("20260606_120000_14.200MHz_USB.json").c_str()) == 0);
    REQUIRE(::unlink(dir.file("20260606_120000_14.200MHz_USB.wav").c_str()) == 0);
    wp1::put(dir.file(INDEX_FILE), "lixo\n");
    CHECK(rebuildIndex(dir.path) == IndexUpdate::Updated);
    CHECK(rebuildIndex(dir.path) == IndexUpdate::NothingToDo);
    IndexReadResult result = readIndex(dir.path);
    CHECK(result.entries.size() == 10);
    CHECK(result.invalidLines == 0);
    CHECK(rebuildIndex(dir.file("nada")) == IndexUpdate::Failed);
}

TEST_CASE("indice igual ao de recordings.py e aceito pelo check") {
    if (!haveTool()) {
        MESSAGE("recordings.py ou python3 ausente: comparacao pulada");
        return;
    }
    wp1::TempDir ours, theirs;
    for (const std::string& folder : { ours.path, theirs.path }) {
        wp1::copyFolder(FIXTURES + "/library", folder);
        REQUIRE(::unlink((folder + "/20260606_120000_14.200MHz_USB.json").c_str()) == 0);
        REQUIRE(::unlink((folder + "/20260606_120000_14.200MHz_USB.wav").c_str()) == 0);
        json odd = wp1::sidecar("zz", 77);
        odd["station"] = { { "name", "AÇÃO \"1\"\\\t\x01 日本" } };
        odd["time"]["duration_s"] = 560.7525;
        odd["rf"]["tuned_frequency_hz"] = 1234567890123.5;
        odd["mode"] = nullptr;
        wp1::addRecording(folder, "zz", odd);
    }
    CHECK(rebuildIndex(ours.path) != IndexUpdate::Failed);
    REQUIRE(tool("rebuild", theirs.path) == 0);
    CHECK(wp1::get(ours.file(INDEX_FILE)) == wp1::get(theirs.file(INDEX_FILE)));
    CHECK(tool("check", ours.path) == 0);

    // Depois de excluir uma gravacao o check continua sem problemas.
    REQUIRE(::unlink(ours.file("zz.json").c_str()) == 0);
    REQUIRE(::unlink(ours.file("zz.wav").c_str()) == 0);
    CHECK(removeIndexEntry(ours.path, { wp1::uuid(77), "zz.json", "zz.wav" }, false) == IndexUpdate::Updated);
    CHECK(tool("check", ours.path) == 0);
}

TEST_CASE("FolderWatch avisa sobre .json e junta rajadas") {
    wp1::TempDir dir;
    FolderWatch watch;
    CHECK_FALSE(watch.changed());
    CHECK_FALSE(watch.watch(dir.file("nada")));
    REQUIRE(watch.watch(dir.path));
    CHECK_FALSE(watch.changed());
    wp1::put(dir.file("a.txt"), "x");
    wp1::put(dir.file(INDEX_FILE), "x");
    CHECK_FALSE(watch.changed());
    wp1::replaceFile(dir.file("a.json"), "{}");
    CHECK(watch.changed());
    REQUIRE(::unlink(dir.file("a.json").c_str()) == 0);
    CHECK_FALSE(watch.changed());          // menos de 2 s
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    CHECK(watch.changed());                // o aviso ficou guardado
    CHECK_FALSE(watch.changed());
}

TEST_CASE("R1-06: pasta criada depois de watch passa a ser observada") {
    wp1::TempDir dir;
    std::string folder = dir.file("gravacoes");
    FolderWatch watch;
    CHECK_FALSE(watch.watch(folder));
    CHECK_FALSE(watch.changed());
    REQUIRE(::mkdir(folder.c_str(), 0755) == 0);
    wp1::put(folder + "/a.json", "{}");
    CHECK(watch.changed());
}

TEST_CASE("R1-06: pasta removida e recriada (cartao) volta a avisar") {
    wp1::TempDir dir;
    std::string folder = dir.file("gravacoes");
    REQUIRE(::mkdir(folder.c_str(), 0755) == 0);
    FolderWatch watch;
    REQUIRE(watch.watch(folder));
    REQUIRE(::rename(folder.c_str(), (folder + "-fora").c_str()) == 0);
    REQUIRE(::mkdir(folder.c_str(), 0755) == 0);
    CHECK(watch.changed());
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    wp1::put(folder + "/a.json", "{}");
    CHECK(watch.changed());
}

TEST_CASE("R1-06: audio que chega por ultimo avisa") {
    wp1::TempDir dir;
    FolderWatch watch;
    REQUIRE(watch.watch(dir.path));
    wp1::put(dir.file("a.wav"), "RIFF");
    CHECK(watch.changed());
}

TEST_CASE("reconstrucao do indice nao troca o que nao mudou e adia com gravacao ativa") {
    wp1::TempDir dir;
    wp1::addRecording(dir.path, "um", wp1::sidecar("um", 1));
    CHECK(rebuildIndex(dir.path) == IndexUpdate::Updated);
    CHECK(rebuildIndex(dir.path) == IndexUpdate::NothingToDo);
    nlohmann::json live = wp1::sidecar("dois", 2);
    live["state"] = "recording";
    wp1::addRecording(dir.path, "dois", live);
    CHECK(rebuildIndex(dir.path) == IndexUpdate::Deferred);
}
