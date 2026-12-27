#include <doctest.h>

#include "core/deletion.h"
#include "core/library_index.h"
#include "wp2_support.h"

#include <atomic>
#include <memory>
#include <thread>

using namespace radiolog;
using wp2::json;

namespace {

struct Setup {
    wp2::TempDir dir, data;
    std::unique_ptr<AnnotationStore> notes;
    std::unique_ptr<DeletionService> service;

    Setup() { reopen(); }
    // Como reiniciar o app: tudo volta do disco.
    void reopen() {
        service.reset();
        notes = std::make_unique<AnnotationStore>(data.path);
        notes->load();
        service = std::make_unique<DeletionService>(data.path, *notes);
    }
    RecordingSummary add(const std::string& stem, const std::string& id) { return wp2::record(dir.path, stem, id); }
    void annotate(const std::string& id) {
        Annotation a;
        a.recordingId = id;
        a.station = "Minha";
        notes->put(a);
        notes->flush();
    }
    DeletePlan plan(const RecordingSummary& item) const { return service->plan(dir.path, item); }
    DeleteResult remove(const RecordingSummary& item) { return service->execute(plan(item)); }
    bool journal() const { return wp2::exists(data.file("delete-journal.json")); }
    bool marked() const { return !notes->deletedOnes().empty(); }
};

void expectBlocked(Setup& s, const RecordingSummary& item, DeleteBlock why) {
    auto before = wp2::snapshot(s.dir.path);
    DeletePlan p = s.plan(item);
    CHECK((int)p.block == (int)why);
    CHECK_FALSE(p.blockMessage.empty());
    CHECK(s.service->execute(p).outcome == DeleteOutcome::Blocked);
    CHECK(wp2::snapshot(s.dir.path) == before);
    CHECK_FALSE(s.journal());
}

void patch(Setup& s, const std::string& name, const char* key, const json& value) {
    json doc = json::parse(wp2::read(s.dir.file(name)));
    doc[key] = value;
    wp2::write(s.dir.file(name), doc.dump(2));
}

}

TEST_CASE("exclui so os dois arquivos, ajusta o indice e guarda a anotacao") {
    Setup s;
    auto item = s.add("um", "id1");
    s.add("um_2", "id2");
    wp2::write(s.dir.file("station.json"), "{}");
    wp2::write(s.dir.file("um.txt"), "meu");
    wp2::append(s.dir.file("recordings.jsonl"), "linha invalida\n");
    s.annotate("id1");
    auto expected = wp2::snapshot(s.dir.path);

    DeletePlan p = s.plan(item);
    REQUIRE(p.allowed());
    CHECK(p.bytesFreed == 100 + wp2::read(s.dir.file("um.json")).size());
    CHECK(s.service->execute(p).outcome == DeleteOutcome::Deleted);

    expected.erase("um.json");
    expected.erase("um.wav");
    expected["recordings.jsonl"] = wp2::indexLine("um_2", "id2") + "linha invalida\n";
    CHECK(wp2::snapshot(s.dir.path) == expected);
    CHECK_FALSE(s.journal());
    s.reopen();
    REQUIRE(s.notes->deletedOnes().size() == 1);
    CHECK(*s.notes->deletedOnes()[0].station == "Minha");
    CHECK(*s.notes->deletedOnes()[0].deletedAudioFile == "um.wav");
    CHECK(s.service->execute(p).outcome == DeleteOutcome::Blocked);
}

TEST_CASE("audio ausente: sai so o JSON") {
    Setup s;
    auto item = s.add("um", "id1");
    ::unlink(s.dir.file("um.wav").c_str());
    item.audioFile.clear();
    wp2::write(s.dir.file("um.txt"), "meu");
    CHECK(s.remove(item).outcome == DeleteOutcome::Deleted);
    CHECK(wp2::exists(s.dir.file("um.txt")));
    CHECK_FALSE(wp2::exists(s.dir.file("um.json")));
}

TEST_CASE("audio achado pelo nome do JSON") {
    Setup s;
    auto item = s.add("um", "id1");
    patch(s, "um.json", "audio_file", "antigo.wav");
    CHECK(s.remove(item).outcome == DeleteOutcome::Deleted);
    CHECK_FALSE(wp2::exists(s.dir.file("um.wav")));
}

TEST_CASE("gravacao ativa, recente, estranha ou mudada e recusada") {
    Setup s;
    auto item = s.add("um", "id1");
    SUBCASE("ativa, mesmo parada ha muito tempo") {
        patch(s, "um.json", "state", "recording");
        item.warnings = WarnActiveStale;
        expectBlocked(s, item, DeleteBlock::ActiveRecording);
    }
    SUBCASE("estado desconhecido") {
        patch(s, "um.json", "state", "paused");
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("audio alterado agora") {
        wp2::append(s.dir.file("um.wav"), "x");
        expectBlocked(s, item, DeleteBlock::RecentlyModified);
    }
    SUBCASE("corrompido") {
        wp2::write(s.dir.file("um.json"), "{\"schema\":");
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("outro schema") {
        patch(s, "um.json", "schema", "outra.coisa");
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("versao maior incompativel") {
        patch(s, "um.json", "schema_version", "2.0");
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("outro recording_id") {
        patch(s, "um.json", "recording_id", "outro");
        expectBlocked(s, item, DeleteBlock::ChangedOnDisk);
    }
    SUBCASE("sumiu") {
        ::unlink(s.dir.file("um.json").c_str());
        expectBlocked(s, item, DeleteBlock::Missing);
    }
    SUBCASE("resto .rldel nunca e sobrescrito") {
        wp2::write(s.dir.file("um.wav.rldel"), "antigo");
        expectBlocked(s, item, DeleteBlock::ChangedOnDisk);
    }
    SUBCASE("mudou depois da confirmacao") {
        DeletePlan p = s.plan(item);
        REQUIRE(p.allowed());
        patch(s, "um.json", "part", 2);
        auto before = wp2::snapshot(s.dir.path);
        CHECK(s.service->execute(p).outcome == DeleteOutcome::Blocked);
        CHECK(wp2::snapshot(s.dir.path) == before);
    }
    SUBCASE("virou ativa depois da confirmacao") {
        DeletePlan p = s.plan(item);
        patch(s, "um.json", "state", "recording");
        CHECK(s.service->execute(p).outcome == DeleteOutcome::Blocked);
        CHECK(wp2::exists(s.dir.file("um.wav")));
    }
}

TEST_CASE("caminhos fora da pasta, links e nomes repetidos") {
    Setup s;
    wp2::TempDir outside;
    wp2::write(outside.file("fora.wav"), "precioso");
    wp2::setAge(outside.file("fora.wav"), 3600);
    auto item = s.add("um", "id1");

    SUBCASE("audio_file absoluto") {
        patch(s, "um.json", "audio_file", outside.file("fora.wav"));
        item.audioFile.clear();
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("audio_file com ..") {
        patch(s, "um.json", "audio_file", "../fora.wav");
        item.audioFile.clear();
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("audio_file apontando para arquivo que nao e audio") {
        wp2::write(s.dir.file("station.json"), "{}");
        patch(s, "um.json", "audio_file", "station.json");
        item.audioFile.clear();
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("metadataFile fora da pasta") {
        item.metadataFile = "../um.json";
        expectBlocked(s, item, DeleteBlock::Unreadable);
    }
    SUBCASE("audio e link simbolico") {
        ::unlink(s.dir.file("um.wav").c_str());
        REQUIRE(::symlink(outside.file("fora.wav").c_str(), s.dir.file("um.wav").c_str()) == 0);
        expectBlocked(s, item, DeleteBlock::NotRegularFile);
    }
    SUBCASE("JSON e link simbolico") {
        ::rename(s.dir.file("um.json").c_str(), outside.file("um.json").c_str());
        REQUIRE(::symlink(outside.file("um.json").c_str(), s.dir.file("um.json").c_str()) == 0);
        expectBlocked(s, item, DeleteBlock::NotRegularFile);
    }
    SUBCASE("outro JSON usa o mesmo audio") {
        wp2::write(s.dir.file("copia.json"), wp2::read(s.dir.file("um.json")));
        expectBlocked(s, item, DeleteBlock::SharedAudio);
        auto copy = item;
        copy.metadataFile = "copia.json";
        expectBlocked(s, copy, DeleteBlock::SharedAudio);
    }
    SUBCASE("hard link do audio em outra gravacao") {
        s.add("dois", "id2");
        ::unlink(s.dir.file("dois.wav").c_str());
        REQUIRE(::link(s.dir.file("um.wav").c_str(), s.dir.file("dois.wav").c_str()) == 0);
        expectBlocked(s, item, DeleteBlock::SharedAudio);
    }
    SUBCASE("o dono pelo nome esta corrompido") {
        wp2::write(s.dir.file("copia.json"), wp2::read(s.dir.file("um.json")));
        wp2::write(s.dir.file("um.json"), "{cortado");
        auto copy = item;
        copy.metadataFile = "copia.json";
        expectBlocked(s, copy, DeleteBlock::SharedAudio);
    }
    CHECK(wp2::read(outside.file("fora.wav")) == "precioso");
}

TEST_CASE("mesmo recording_id em outra copia: a anotacao continua valendo") {
    Setup s;
    auto item = s.add("um", "id1");
    s.add("copia", "id1");
    s.annotate("id1");
    CHECK(s.remove(item).outcome == DeleteOutcome::Deleted);
    CHECK_FALSE(s.marked());
    CHECK(wp2::exists(s.dir.file("copia.wav")));
    CHECK(wp2::read(s.dir.file("recordings.jsonl")) == wp2::indexLine("copia", "id1"));
}

TEST_CASE("queda em cada ponto e recuperacao") {
    for (int point = 1; point <= 9; ++point) {
        for (bool hasAudio : { true, false }) {
            CAPTURE(point);
            CAPTURE(hasAudio);
            Setup s;
            auto item = s.add("um", "id1");
            s.add("dois", "id2");
            if (!hasAudio) {
                ::unlink(s.dir.file("um.wav").c_str());
                item.audioFile.clear();
            }
            s.annotate("id1");
            auto before = wp2::snapshot(s.dir.path);
            auto after = before;
            after.erase("um.json");
            after.erase("um.wav");
            after["recordings.jsonl"] = wp2::indexLine("dois", "id2");

            DeletePlan p = s.plan(item);
            REQUIRE(p.allowed());
            s.service->setFailurePoint(point);
            CHECK(s.service->execute(p).outcome == DeleteOutcome::NeedsRecovery);
            s.reopen();
            CHECK(s.service->recover(s.dir.path + "/", false).ok);
            // Antes de "committed" nada se perde; depois a exclusao se conclui.
            bool deleted = point >= 5;
            CHECK(wp2::snapshot(s.dir.path) == (deleted ? after : before));
            CHECK(s.marked() == deleted);
            CHECK_FALSE(s.journal());
            CHECK(s.service->recover(s.dir.path, false).ok);
            CHECK(wp2::snapshot(s.dir.path) == (deleted ? after : before));
        }
    }
}

TEST_CASE("erro de E/S em cada passo") {
    for (int step = 1; step <= 9; ++step) {
        CAPTURE(step);
        Setup s;
        auto item = s.add("um", "id1");
        s.add("dois", "id2");
        s.annotate("id1");
        auto before = wp2::snapshot(s.dir.path);
        DeletePlan p = s.plan(item);
        s.service->setFailurePoint(-step);
        DeleteOutcome outcome = s.service->execute(p).outcome;
        if (step == 1) { CHECK(outcome == DeleteOutcome::Blocked); }
        else if (step <= 4) { CHECK(outcome == DeleteOutcome::RolledBack); }
        else if (step == 6 || step == 7) { CHECK(outcome == DeleteOutcome::NeedsRecovery); }
        else if (step == 8) { CHECK(outcome == DeleteOutcome::DeletedIndexPending); }
        else { CHECK(outcome == DeleteOutcome::Deleted); }
        if (step <= 4) {
            CHECK(wp2::snapshot(s.dir.path) == before);
            CHECK_FALSE(s.journal());
        }
        s.reopen();
        CHECK(s.service->recover(s.dir.path, false).ok);
        CHECK(wp2::exists(s.dir.file("um.json")) == (step <= 4));
        CHECK(wp2::exists(s.dir.file("um.wav")) == (step <= 4));
        CHECK_FALSE(wp2::exists(s.dir.file("um.json.rldel")));
        CHECK_FALSE(wp2::exists(s.dir.file("um.wav.rldel")));
        CHECK(wp2::exists(s.dir.file("dois.wav")));
        CHECK_FALSE(s.journal());
    }
}

TEST_CASE("gravacao ativa na pasta adia o indice") {
    Setup s;
    auto item = s.add("um", "id1");
    s.add("viva", "id2");
    patch(s, "viva.json", "state", "recording");
    std::string index = wp2::read(s.dir.file("recordings.jsonl"));
    CHECK(s.remove(item).outcome == DeleteOutcome::DeletedIndexPending);
    CHECK(wp2::read(s.dir.file("recordings.jsonl")) == index);
    CHECK(s.journal());
    s.reopen();
    CHECK(s.service->recover(s.dir.path, true).ok);
    CHECK(s.journal());
    // Uma pendencia de indice nao impede excluir outra.
    patch(s, "viva.json", "state", "complete");
    CHECK(s.service->recover(s.dir.path, false).ok);
    CHECK(wp2::read(s.dir.file("recordings.jsonl")) == wp2::indexLine("viva", "id2"));
    CHECK_FALSE(s.journal());
}

TEST_CASE("pasta ausente ou trocada: a recuperacao espera") {
    Setup s;
    auto item = s.add("um", "id1");
    DeletePlan p = s.plan(item);
    s.service->setFailurePoint(3);
    s.service->execute(p);
    s.reopen();
    std::string away = s.dir.path + "-fora";
    REQUIRE(::rename(s.dir.path.c_str(), away.c_str()) == 0);
    CHECK_FALSE(s.service->recover(s.dir.path, false).ok);
    CHECK(s.journal());
    REQUIRE(::mkdir(s.dir.path.c_str(), 0755) == 0);     // cartao nao montado
    CHECK_FALSE(s.service->recover(s.dir.path, false).ok);
    CHECK(s.journal());
    ::rmdir(s.dir.path.c_str());
    REQUIRE(::rename(away.c_str(), s.dir.path.c_str()) == 0);
    CHECK(s.service->recover("/outra/pasta", false).ok);
    CHECK_FALSE(s.journal());
    CHECK(wp2::exists(s.dir.file("um.json")));
    CHECK(wp2::exists(s.dir.file("um.wav")));
}

TEST_CASE("recover nunca sobrescreve nem apaga o que nao reconhece") {
    Setup s;
    auto item = s.add("um", "id1");
    DeletePlan p = s.plan(item);
    s.service->setFailurePoint(4);
    s.service->execute(p);
    s.reopen();
    SUBCASE("um arquivo novo ocupou o nome original") {
        wp2::write(s.dir.file("um.wav"), "novo");
        CHECK_FALSE(s.service->recover(s.dir.path, false).ok);
        CHECK(wp2::read(s.dir.file("um.wav")) == "novo");
        CHECK(wp2::read(s.dir.file("um.wav.rldel")) == std::string(100, 'a'));
        CHECK(s.journal());
    }
    SUBCASE(".rldel sem diario fica") {
        ::unlink(s.data.file("delete-journal.json").c_str());
        CHECK(s.service->recover(s.dir.path, false).ok);
        CHECK(wp2::exists(s.dir.file("um.wav.rldel")));
        CHECK(wp2::exists(s.dir.file("um.json.rldel")));
    }
    SUBCASE("diario corrompido e guardado e nada e apagado") {
        wp2::write(s.data.file("delete-journal.json"), "{\"ver");
        CHECK_FALSE(s.service->recover(s.dir.path, false).ok);
        CHECK(wp2::exists(s.data.file("delete-journal.json.bad")));
        CHECK(wp2::exists(s.dir.file("um.wav.rldel")));
    }
    SUBCASE("diario de versao futura nao e tocado e bloqueia") {
        std::string future = "{\"version\":2,\"entries\":[]}";
        wp2::write(s.data.file("delete-journal.json"), future);
        CHECK_FALSE(s.service->recover(s.dir.path, false).ok);
        auto other = s.add("dois", "id2");
        CHECK(s.remove(other).outcome == DeleteOutcome::Blocked);
        CHECK(wp2::read(s.data.file("delete-journal.json")) == future);
        CHECK(wp2::exists(s.dir.file("dois.wav")));
    }
}

TEST_CASE("diario adulterado nao alcanca fora da pasta") {
    Setup s;
    wp2::TempDir outside;
    wp2::write(outside.file("x.json.rldel"), "a");
    wp2::write(outside.file("x.wav.rldel"), "b");
    json entry = { { "folder", s.dir.path }, { "metadata", "../x.json" }, { "audio", "../x.wav" }, { "phase", "committed" } };
    wp2::write(s.data.file("delete-journal.json"), json({ { "version", 1 }, { "entries", { entry } } }).dump());
    CHECK(s.service->recover(s.dir.path, false).ok);
    CHECK(wp2::exists(outside.file("x.json.rldel")));
    CHECK(wp2::exists(outside.file("x.wav.rldel")));
}

TEST_CASE("SDR++ anexando ao indice durante exclusoes: nenhuma linha some") {
    Setup s;
    std::vector<RecordingSummary> items;
    for (int i = 0; i < 30; ++i) { items.push_back(s.add("g" + std::to_string(i), "id" + std::to_string(i))); }
    std::atomic<bool> stop { false };
    std::atomic<int> written { 0 };
    std::string path = s.dir.file("recordings.jsonl");
    std::thread recorder([&] {
        // Como metadata.cpp do SDR++: abre em anexo, uma linha, fsync, fecha.
        while (!stop && written < 3000) {
            std::string line = wp2::indexLine("novo" + std::to_string(written), "novo-" + std::to_string(written));
            int fd = ::open(path.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
            if (fd >= 0 && ::write(fd, line.data(), line.size()) == (ssize_t)line.size()) { ++written; }
            if (fd >= 0) {
                ::fsync(fd);
                ::close(fd);
            }
            std::this_thread::sleep_for(std::chrono::microseconds(500 + (written % 7) * 1500));
        }
    });
    int pending = 0;
    for (const auto& item : items) {
        DeleteOutcome outcome = s.remove(item).outcome;
        pending += outcome == DeleteOutcome::DeletedIndexPending;
        CHECK((outcome == DeleteOutcome::Deleted || outcome == DeleteOutcome::DeletedIndexPending));
    }
    stop = true;
    recorder.join();
    CHECK(s.service->recover(s.dir.path, false).ok);
    std::string index = wp2::read(path);
    int lost = 0, left = 0;
    for (int i = 0; i < written; ++i) { lost += index.find("\"novo-" + std::to_string(i) + "\"") == std::string::npos; }
    for (int i = 0; i < 30; ++i) { left += index.find("\"id" + std::to_string(i) + "\"") != std::string::npos; }
    MESSAGE("linhas anexadas: " << written.load() << ", adiadas: " << pending);
    CHECK(lost == 0);
    CHECK(left == 0);
}

// --- revisao 01 ---

TEST_CASE("R1-01: exclusao confirmada espera a pasta certa") {
    Setup s;
    auto item = s.add("um", "id1");
    s.annotate("id1");
    DeletePlan p = s.plan(item);
    s.service->setFailurePoint(6);
    CHECK(s.service->execute(p).outcome == DeleteOutcome::NeedsRecovery);
    s.reopen();
    std::string away = s.dir.path + "-fora";
    REQUIRE(::rename(s.dir.path.c_str(), away.c_str()) == 0);
    REQUIRE(::mkdir(s.dir.path.c_str(), 0755) == 0);
    SUBCASE("pasta vazia (cartao nao montado)") {}
    SUBCASE("outro cartao com os mesmos nomes") {
        wp2::write(s.dir.file("um.json"), "{}");
        wp2::write(s.dir.file("um.wav"), "outro");
    }
    auto other = wp2::snapshot(s.dir.path);
    CHECK_FALSE(s.service->recover(s.dir.path, false).ok);
    CHECK(s.journal());
    CHECK(wp2::snapshot(s.dir.path) == other);
    wp2::removeTree(s.dir.path);
    REQUIRE(::rename(away.c_str(), s.dir.path.c_str()) == 0);
    CHECK(s.service->recover(s.dir.path, false).ok);
    CHECK_FALSE(s.journal());
    CHECK(wp2::snapshot(s.dir.path) == std::map<std::string, std::string> { { "recordings.jsonl", "" } });
}

TEST_CASE("R1-02: a recuperacao alcanca a pasta antiga depois da troca") {
    Setup s;
    wp2::TempDir next;
    auto item = s.add("um", "id1");
    auto before = wp2::snapshot(s.dir.path);
    DeletePlan p = s.plan(item);
    s.service->setFailurePoint(3);
    s.service->execute(p);
    s.reopen();
    CHECK(s.service->recover(next.path, false).ok);
    CHECK(wp2::snapshot(s.dir.path) == before);
    CHECK_FALSE(s.journal());
}

TEST_CASE("R1-02: pasta antiga sumida vira aviso com o caminho") {
    Setup s;
    wp2::TempDir next;
    auto item = s.add("um", "id1");
    DeletePlan p = s.plan(item);
    s.service->setFailurePoint(3);
    s.service->execute(p);
    s.reopen();
    std::string away = s.dir.path + "-fora";
    REQUIRE(::rename(s.dir.path.c_str(), away.c_str()) == 0);
    Status status = s.service->recover(next.path, false);
    CHECK_FALSE(status.ok);
    CHECK(status.message.find(s.dir.path) != std::string::npos);
    CHECK(s.journal());
    REQUIRE(::rename(away.c_str(), s.dir.path.c_str()) == 0);
}

// Como em FAT depois de o kernel descartar o inode: mesmo conteudo e mtime.
static void newInode(const std::string& path) {
    struct stat info;
    REQUIRE(::stat(path.c_str(), &info) == 0);
    wp2::write(path + ".novo", wp2::read(path));
    timespec times[2] = { info.st_mtim, info.st_mtim };
    REQUIRE(::utimensat(AT_FDCWD, (path + ".novo").c_str(), times, 0) == 0);
    REQUIRE(::rename((path + ".novo").c_str(), path.c_str()) == 0);
}

TEST_CASE("R1-03: inode novo do JSON nao recusa a exclusao") {
    Setup s;
    auto item = s.add("um", "id1");
    DeletePlan p = s.plan(item);
    REQUIRE(p.allowed());
    newInode(s.dir.file("um.json"));
    CHECK(s.service->execute(p).outcome == DeleteOutcome::Deleted);
}

TEST_CASE("R1-11: audio trocado por outro do mesmo tamanho exige nova confirmacao") {
    Setup s;
    auto item = s.add("um", "id1");
    DeletePlan p = s.plan(item);
    REQUIRE(p.allowed());
    wp2::write(s.dir.file("um.wav"), std::string(100, 'z'));
    wp2::setAge(s.dir.file("um.wav"), 1800);
    CHECK(s.service->execute(p).outcome == DeleteOutcome::Blocked);
    CHECK(wp2::read(s.dir.file("um.wav")) == std::string(100, 'z'));
}

TEST_CASE("R1-04: link no temporario do indice nao alcanca o alvo") {
    Setup s;
    wp2::TempDir outside;
    wp2::write(outside.file("alvo"), "precioso");
    auto item = s.add("um", "id1");
    s.add("dois", "id2");
    REQUIRE(::symlink(outside.file("alvo").c_str(), s.dir.file("recordings.jsonl.radiolog.tmp").c_str()) == 0);
    CHECK(s.remove(item).outcome == DeleteOutcome::Deleted);
    CHECK(wp2::read(outside.file("alvo")) == "precioso");
    struct stat info;
    REQUIRE(::lstat(s.dir.file("recordings.jsonl").c_str(), &info) == 0);
    CHECK(S_ISREG(info.st_mode));
    CHECK(wp2::read(s.dir.file("recordings.jsonl")) == wp2::indexLine("dois", "id2"));
}

TEST_CASE("R1-05: depois da varredura so os JSON mudados sao abertos") {
    Setup s;
    Catalog catalog(s.data.path);
    auto item = s.add("um", "id1");
    for (int i = 2; i <= 40; ++i) { s.add("g" + std::to_string(i), "id" + std::to_string(i)); }
    catalog.open(s.dir.path);
    std::atomic<bool> cancel { false };
    catalog.scan(cancel, {});
    DeletionService service(s.data.path, *s.notes, &catalog);
    REQUIRE(service.plan(s.dir.path, item).allowed());
    CHECK(service.documentsRead() == 0);
    // Um JSON mudado passa a usar o mesmo audio: tem de ser visto.
    patch(s, "g2.json", "audio_file", "um.wav");
    DeletePlan p = service.plan(s.dir.path, item);
    CHECK(service.documentsRead() == 1);
    CHECK(p.block == DeleteBlock::SharedAudio);
    patch(s, "g2.json", "audio_file", "g2.wav");
    p = service.plan(s.dir.path, item);
    REQUIRE(p.allowed());
    CHECK(service.execute(p).outcome == DeleteOutcome::Deleted);
    CHECK(service.documentsRead() == 1);
    cancel = true;
    CHECK_FALSE(service.plan(s.dir.path, s.add("outra", "idx"), &cancel).allowed());
}

TEST_CASE("R1-12: byte invalido no JSON nao impede excluir") {
    Setup s;
    auto item = s.add("um", "id1");
    std::string doc = wp2::read(s.dir.file("um.json"));
    doc.insert(doc.find("NO BAND"), "\xff");
    wp2::write(s.dir.file("um.json"), doc);
    CHECK(s.remove(item).outcome == DeleteOutcome::Deleted);
}

// So com tests/fat_check.sh.
TEST_CASE("FAT: inode descartado pelo kernel nao recusa a exclusao") {
    const char* mount = std::getenv("RADIOLOG_FAT_MNT");
    if (!mount) { return; }
    wp2::TempDir data;
    AnnotationStore notes(data.path);
    notes.load();
    DeletionService service(data.path, notes);
    CHECK_FALSE(hasStableInodes(mount));
    std::string folder = std::string(mount) + "/gravacoes";
    REQUIRE(::mkdir(folder.c_str(), 0755) == 0);
    auto item = wp2::record(folder, "um", "id1");
    DeletePlan p = service.plan(folder, item);
    REQUIRE(p.allowed());
    ::sync();
    wp2::write("/proc/sys/vm/drop_caches", "3\n");
    CHECK(service.execute(p).outcome == DeleteOutcome::Deleted);
    CHECK(wp2::snapshot(folder) == std::map<std::string, std::string> { { "recordings.jsonl", "" } });
}
