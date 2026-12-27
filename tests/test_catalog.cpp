#include "core/catalog.h"
#include "core/metadata.h"
#include "wp1_testing.h"

#include <doctest.h>

#include <chrono>
#include <map>
#include <thread>

using namespace radiolog;
using nlohmann::json;

namespace {

const std::string FIXTURES = RADIOLOG_FIXTURES;

ScanStats scan(Catalog& catalog, int* published = nullptr) {
    std::atomic<bool> cancel{ false };
    return catalog.scan(cancel, [&] {
        if (published) { ++*published; }
    });
}

std::map<std::string, RecordingSummary> byName(const CatalogPtr& snapshot) {
    std::map<std::string, RecordingSummary> out;
    for (const auto& item : snapshot->items) { out[item.metadataFile] = item; }
    return out;
}

std::string cacheFile(const std::string& cacheDir) {
    DIR* directory = ::opendir(cacheDir.c_str());
    REQUIRE(directory);
    std::string out;
    while (dirent* item = ::readdir(directory)) {
        if (std::string(item->d_name).find("catalog-") == 0) { out = cacheDir + "/" + item->d_name; }
    }
    ::closedir(directory);
    return out;
}

}

TEST_CASE("biblioteca sintetica") {
    wp1::TempDir cache;
    Catalog catalog(cache.path);
    CHECK(catalog.snapshot()->items.empty());
    catalog.open(FIXTURES + "/library");
    CHECK_FALSE(catalog.snapshot()->complete);
    int published = 0;
    ScanStats stats = scan(catalog, &published);
    CatalogPtr snapshot = catalog.snapshot();
    CHECK(stats.listed == 11);
    CHECK(stats.parsed == 11);
    CHECK(published >= 1);
    CHECK(snapshot->complete);
    CHECK(snapshot->folderAvailable);
    CHECK(snapshot->items.size() == 11);
    CHECK(snapshot->orphanAudioFiles == 0);
    CHECK(snapshot->activeRecordingPresent);
    for (size_t i = 1; i < snapshot->items.size(); ++i) { CHECK(snapshot->items[i - 1].metadataFile < snapshot->items[i].metadataFile); }
    int active = 0, incomplete = 0;
    for (const auto& item : snapshot->items) {
        CAPTURE(item.metadataFile);
        CHECK((item.warnings & ~(uint32_t)WarnActiveStale) == 0);
        CHECK_FALSE(item.audioFile.empty());
        CHECK(item.audioBytes == Opt<uint64_t>(statFile(FIXTURES + "/library/" + item.audioFile)->size));
        CHECK(item.format != AudioFormat::Unknown);
        if (item.state == RecordingState::Active) { ++active; }
        if (item.state == RecordingState::Incomplete) { ++incomplete; }
    }
    CHECK(active == 1);
    CHECK(incomplete == 1);
}

TEST_CASE("casos limite, conforme o manifest") {
    wp1::TempDir cache;
    Catalog catalog(cache.path);
    catalog.open(FIXTURES + "/edge");
    scan(catalog);
    CatalogPtr snapshot = catalog.snapshot();
    auto items = byName(snapshot);
    CHECK_FALSE(items.count("station.json"));

    json manifest = json::parse(wp1::get(FIXTURES + "/manifest.json"));
    std::map<std::string, uint32_t> warnings = { { "WarnAudioMissing", WarnAudioMissing }, { "WarnDuplicateId", WarnDuplicateId },
        { "WarnMissingFields", WarnMissingFields }, { "WarnAudioNameGuessed", WarnAudioNameGuessed },
        { "WarnUnsafeName", WarnUnsafeName }, { "WarnSizeMismatch", WarnSizeMismatch } };
    int checked = 0;
    for (auto& [path, info] : manifest.items()) {
        if (path.compare(0, 5, "edge/") != 0 || path.size() < 10 || path.compare(path.size() - 5, 5, ".json") != 0) { continue; }
        std::string name = path.substr(5);
        std::string expect = info.value("expect", "");
        CAPTURE(name);
        if (expect == "NotARecording") { continue; }
        REQUIRE(items.count(name));
        const RecordingSummary& item = items[name];
        ++checked;
        if (warnings.count(expect)) { CHECK((item.warnings & warnings[expect])); }
        else if (expect == "Corrupt" || expect == "UnsupportedVersion") {
            // Sem audio de mesmo nome, soma-se o aviso de audio ausente.
            CHECK(item.warnings == (WarnUnreadable | (item.audioFile.empty() ? WarnAudioMissing : WarnNone)));
        }
        else { CHECK(item.warnings == WarnNone); }
    }
    CHECK(checked >= 14);
    // JSON ilegivel: o audio de mesmo nome continua tocavel.
    CHECK(items["corrompido.json"].audioFile == "corrompido.wav");
    CHECK(items["corrompido.json"].audioBytes.has_value());
    CHECK(items["corrompido.json"].format == AudioFormat::Wav);
    CHECK(items["movido.json"].audioFile == "movido.wav");
    CHECK(items["audio_ausente.json"].audioFile.empty());
    CHECK_FALSE(items["audio_ausente.json"].audioBytes.has_value());
    CHECK_FALSE(snapshot->activeRecordingPresent);
}

TEST_CASE("atualizacao incremental e cache em disco") {
    wp1::TempDir dir, cache;
    for (int i = 0; i < 4; ++i) { wp1::addRecording(dir.path, "r" + std::to_string(i), wp1::sidecar("r" + std::to_string(i), i)); }
    wp1::put(dir.file("station.json"), "{\"location\":{}}");
    wp1::put(dir.file("orfao.mp3"), "x");

    Catalog catalog(cache.path);
    catalog.open(dir.path);
    ScanStats stats = scan(catalog);
    CHECK(stats.parsed == 5);
    CHECK(catalog.snapshot()->items.size() == 4);
    CHECK(catalog.snapshot()->orphanAudioFiles == 1);

    // Nada mudou: nada relido, nada publicado, mesma geracao.
    uint64_t generation = catalog.snapshot()->generation;
    int published = 0;
    stats = scan(catalog, &published);
    CHECK(stats.parsed == 0);
    CHECK(stats.reused == 5);
    CHECK(published == 0);
    CHECK(catalog.snapshot()->generation == generation);

    // Reescrita atomica do SDR++, mesmo tamanho: o inode denuncia.
    json changed = wp1::sidecar("r1", 1);
    changed["rf"]["mode"] = "NFM";
    wp1::replaceFile(dir.file("r1.json"), changed.dump(2) + "\n");
    stats = scan(catalog, &published);
    CHECK(stats.parsed == 1);
    CHECK(published == 1);
    CHECK(byName(catalog.snapshot())["r1.json"].mode == Opt<std::string>("NFM"));
    CHECK(catalog.snapshot()->generation > generation);

    // Audio removido e devolvido sem tocar no JSON.
    REQUIRE(::unlink(dir.file("r2.wav").c_str()) == 0);
    stats = scan(catalog);
    CHECK(stats.parsed == 0);
    CHECK((byName(catalog.snapshot())["r2.json"].warnings & WarnAudioMissing));
    wp1::put(dir.file("r2.wav"), "RIFF");
    scan(catalog);
    CHECK(byName(catalog.snapshot())["r2.json"].warnings == WarnNone);

    REQUIRE(::unlink(dir.file("r3.json").c_str()) == 0);
    REQUIRE(::unlink(dir.file("r3.wav").c_str()) == 0);
    wp1::addRecording(dir.path, "novo", wp1::sidecar("novo", 50));
    stats = scan(catalog);
    CHECK(stats.parsed == 1);
    CHECK(catalog.snapshot()->items.size() == 4);
    CHECK_FALSE(byName(catalog.snapshot()).count("r3.json"));

    // Outra execucao: o cache aparece na hora e nada e relido.
    Catalog again(cache.path);
    again.open(dir.path);
    CatalogPtr cached = again.snapshot();
    CHECK_FALSE(cached->complete);
    CHECK(cached->items.size() == 4);
    CHECK(cached->orphanAudioFiles == 1);
    CHECK(byName(cached)["r1.json"].mode == Opt<std::string>("NFM"));
    CHECK(byName(cached)["r1.json"].declaredBytes == Opt<uint64_t>(4));
    CHECK(byName(cached)["r1.json"].audioBytes == Opt<uint64_t>(4));
    stats = scan(again);
    CHECK(stats.parsed == 0);
    CHECK(again.snapshot()->complete);
}

TEST_CASE("cache corrompido, de outra pasta ou adulterado e ignorado") {
    wp1::TempDir dir, cache;
    wp1::addRecording(dir.path, "a", wp1::sidecar("a", 1));
    {
        Catalog catalog(cache.path);
        catalog.open(dir.path);
        scan(catalog);
    }
    std::string path = cacheFile(cache.path);
    REQUIRE_FALSE(path.empty());
    std::string good = wp1::get(path);
    std::string header = good.substr(0, good.find('\n') + 1);
    for (const std::string& bad : { std::string("lixo\n"), std::string("\x00\xff", 2), std::string(), std::string("{}\n"),
             header + "{\"n\":5}\n[1]\n{\"n\":\"a.json\",\"sz\":\"x\"}\n", good.substr(0, good.size() - 7) }) {
        wp1::put(path, bad);
        Catalog catalog(cache.path);
        catalog.open(dir.path);
        CHECK(catalog.snapshot()->items.empty());
        CHECK(scan(catalog).parsed == 1);
        CHECK(catalog.snapshot()->items.size() == 1);
    }
    // Sem pasta de cache o catalogo funciona igual.
    Catalog none("");
    none.open(dir.path);
    scan(none);
    CHECK(none.snapshot()->items.size() == 1);
}

TEST_CASE("pasta indisponivel e devolvida") {
    wp1::TempDir dir, cache;
    std::string folder = dir.file("gravacoes");
    REQUIRE(makeDirectories(folder));
    wp1::addRecording(folder, "a", wp1::sidecar("a", 1));
    Catalog catalog(cache.path);
    catalog.open(folder);
    scan(catalog);
    REQUIRE(::rename(folder.c_str(), dir.file("fora").c_str()) == 0);
    int published = 0;
    scan(catalog, &published);
    CHECK(published == 1);
    CHECK_FALSE(catalog.snapshot()->folderAvailable);
    CHECK(catalog.snapshot()->items.empty());
    scan(catalog, &published);
    CHECK(published == 1);
    REQUIRE(::rename(dir.file("fora").c_str(), folder.c_str()) == 0);
    CHECK(scan(catalog).parsed == 0);
    CHECK(catalog.snapshot()->folderAvailable);
    CHECK(catalog.snapshot()->items.size() == 1);
}

TEST_CASE("gravacao ativa: atualizacao e aviso de parada") {
    wp1::TempDir dir, cache;
    json document = wp1::sidecar("a", 1);
    document["state"] = "recording";
    document["size_bytes"] = nullptr;
    wp1::addRecording(dir.path, "a", document);
    Catalog catalog(cache.path);
    catalog.open(dir.path);
    scan(catalog);
    CHECK(catalog.snapshot()->activeRecordingPresent);
    CHECK(catalog.snapshot()->items[0].warnings == WarnNone);
    wp1::addRecording(dir.path, "b", wp1::sidecar("b", 2));    // cria o cache
    scan(catalog);
    wp1::setAge(dir.file("a.json"), 3600);
    wp1::setAge(dir.file("a.wav"), 3600);
    scan(catalog);
    CHECK(catalog.snapshot()->items[0].warnings == WarnActiveStale);
    CHECK(catalog.snapshot()->items[0].state == RecordingState::Active);

    // Atualizacoes da ativa nao regravam o cache; o encerramento grava.
    std::string cached = wp1::get(cacheFile(cache.path));
    document["time"]["duration_s"] = 20.0;
    wp1::replaceFile(dir.file("a.json"), document.dump());
    scan(catalog);
    CHECK(catalog.snapshot()->items[0].durationS == Opt<double>(20.0));
    CHECK(wp1::get(cacheFile(cache.path)) == cached);

    document["state"] = "complete";
    document["size_bytes"] = 4;
    wp1::replaceFile(dir.file("a.json"), document.dump());
    scan(catalog);
    CHECK_FALSE(catalog.snapshot()->activeRecordingPresent);
    CHECK(catalog.snapshot()->items[0].warnings == WarnNone);
    CHECK(wp1::get(cacheFile(cache.path)) != cached);
}

TEST_CASE("cancelar guarda o que ja foi lido") {
    wp1::TempDir dir, cache;
    for (int i = 0; i < 2000; ++i) { wp1::addRecording(dir.path, "r" + std::to_string(i), wp1::sidecar("r" + std::to_string(i), i)); }
    Catalog catalog(cache.path);
    catalog.open(dir.path);
    std::atomic<bool> cancel{ true };
    CHECK(catalog.scan(cancel, {}).parsed == 0);
    CHECK_FALSE(catalog.snapshot()->complete);

    // Cancela no meio, na primeira publicacao parcial (se houver tempo para uma).
    cancel = false;
    std::thread stopper([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        cancel = true;
    });
    ScanStats first = catalog.scan(cancel, {});
    stopper.join();
    ScanStats second = scan(catalog);
    CHECK(first.parsed + second.parsed == 2000);
    CHECK(second.reused == first.parsed);
    CHECK(catalog.snapshot()->items.size() == 2000);
}

TEST_CASE("loadDetails le o JSON atual") {
    wp1::TempDir dir, cache;
    wp1::addRecording(dir.path, "a", wp1::sidecar("a", 1));
    Catalog catalog(cache.path);
    catalog.open(dir.path);
    scan(catalog);
    RecordingSummary item = catalog.snapshot()->items[0];
    json document = wp1::sidecar("a", 1);
    document["rf"]["mode"] = "AM";
    wp1::replaceFile(dir.file("a.json"), document.dump());
    RecordingDetails details;
    REQUIRE(catalog.loadDetails(item, details));
    CHECK(details.summary.mode == Opt<std::string>("AM"));
    CHECK(details.summary.audioFile == "a.wav");
    CHECK(details.summary.audioBytes == Opt<uint64_t>(4));
    CHECK_FALSE(details.fields.empty());

    wp1::replaceFile(dir.file("a.json"), "{ cortado");
    Status status = catalog.loadDetails(item, details);
    CHECK_FALSE(status);
    CHECK_FALSE(status.message.empty());
    CHECK(details.summary.metadataFile == "a.json");
    CHECK(details.fields.empty());
    REQUIRE(::unlink(dir.file("a.json").c_str()) == 0);
    CHECK_FALSE(catalog.loadDetails(item, details));
    item.metadataFile = "../a.json";
    CHECK_FALSE(catalog.loadDetails(item, details));
}

TEST_CASE("snapshot em outra thread durante a varredura") {
    wp1::TempDir dir, cache;
    for (int i = 0; i < 500; ++i) { wp1::addRecording(dir.path, "r" + std::to_string(i), wp1::sidecar("r" + std::to_string(i), i)); }
    Catalog catalog(cache.path);
    catalog.open(dir.path);
    std::atomic<bool> done{ false };
    std::thread reader([&] {
        uint64_t last = 0;
        while (!done) {
            CatalogPtr snapshot = catalog.snapshot();
            CHECK(snapshot->generation >= last);
            last = snapshot->generation;
            std::this_thread::yield();
        }
    });
    scan(catalog);
    done = true;
    reader.join();
    CHECK(catalog.snapshot()->items.size() == 500);
}

TEST_CASE("desempenho com 5000 gravacoes sinteticas") {
    wp1::TempDir dir, cache;
    const int count = 5000;
    // Sidecar de tamanho proximo do real (~3 KB).
    json base = json::parse(wp1::get(FIXTURES + "/library/20260110_090000_99.700MHz_WFM_SINTETICA.json"));
    for (int i = 0; i < count; ++i) {
        std::string stem = "20260101_" + std::to_string(1000000 + i) + "_99.700MHz_WFM";
        base["recording_id"] = wp1::uuid(i);
        base["session_id"] = wp1::uuid(100000 + i / 3);
        base["part"] = i % 3 + 1;
        base["audio_file"] = stem + ".wav";
        base["metadata_file"] = stem + ".json";
        base["size_bytes"] = 4;
        wp1::addRecording(dir.path, stem, base);
    }
    auto since = [](std::chrono::steady_clock::time_point t) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    };
    Catalog catalog(cache.path);
    catalog.open(dir.path);
    int published = 0;
    ScanStats first = scan(catalog, &published);
    CHECK(first.parsed == count);
    CHECK(catalog.snapshot()->items.size() == (size_t)count);
    ScanStats second = scan(catalog);
    CHECK(second.parsed == 0);
    Catalog again(cache.path);
    auto start = std::chrono::steady_clock::now();
    again.open(dir.path);
    double opening = since(start);
    CHECK(again.snapshot()->items.size() == (size_t)count);
    MESSAGE("primeira varredura " << first.seconds << " s (" << published << " publicacoes); sem mudancas "
                                  << second.seconds << " s; abrir do cache " << opening << " s");
    // Folga para ASan e qemu; os tempos reais saem na mensagem.
    CHECK(first.seconds < 120.0);
    CHECK(second.seconds < 60.0);
    CHECK(opening < 60.0);
}

TEST_CASE("R1-03: em FAT o inode novo nao rele o JSON") {
    wp1::TempDir dir, cache;
    wp1::addRecording(dir.path, "um", wp1::sidecar("um", 1));
    Catalog catalog(cache.path);
    catalog.assumeUnstableInodes();
    catalog.open(dir.path);
    scan(catalog);
    struct stat info;
    REQUIRE(::stat(dir.file("um.json").c_str(), &info) == 0);
    wp1::replaceFile(dir.file("um.json"), wp1::get(dir.file("um.json")));
    timespec times[2] = { info.st_mtim, info.st_mtim };
    REQUIRE(::utimensat(AT_FDCWD, dir.file("um.json").c_str(), times, 0) == 0);
    ScanStats stats = scan(catalog);
    CHECK(stats.parsed == 0);
    CHECK(stats.reused == 1);
}

// So com tests/fat_check.sh.
TEST_CASE("FAT: depois de remontar nada e relido") {
    const char* mount = std::getenv("RADIOLOG_FAT_MNT");
    const char* image = std::getenv("RADIOLOG_FAT_IMG");
    if (!mount || !image) { return; }
    wp1::TempDir cache;
    std::string folder = std::string(mount) + "/catalogo";
    REQUIRE(::mkdir(folder.c_str(), 0755) == 0);
    for (int i = 0; i < 20; ++i) {
        std::string stem = "g" + std::to_string(i);
        wp1::addRecording(folder, stem, wp1::sidecar(stem, i));
    }
    {
        Catalog catalog(cache.path);
        catalog.open(folder);
        scan(catalog);
    }
    std::string again = "umount '" + std::string(mount) + "' && mount -t vfat -o loop '" + image + "' '" + mount + "'";
    REQUIRE(std::system(again.c_str()) == 0);
    Catalog catalog(cache.path);
    catalog.open(folder);
    ScanStats stats = scan(catalog);
    CHECK(stats.parsed == 0);
    CHECK(stats.reused == 20);
}
