#include "wp1_testing.h"

#include <doctest.h>

using namespace radiolog;

TEST_CASE("statFile: tamanho, inode e links simbolicos") {
    wp1::TempDir dir;
    CHECK_FALSE(statFile(dir.file("nada")).has_value());
    wp1::put(dir.file("a"), "12345");
    Opt<FileStat> a = statFile(dir.file("a"));
    REQUIRE(a);
    CHECK(a->size == 5);
    CHECK(a->regular);
    CHECK(a->inode != 0);
    REQUIRE(::symlink(dir.file("a").c_str(), dir.file("link").c_str()) == 0);
    CHECK_FALSE(statFile(dir.file("link"))->regular);
    CHECK_FALSE(statFile(dir.path)->regular);
    wp1::setAge(dir.file("a"), 100);
    CHECK(statFile(dir.file("a"))->mtimeNs < a->mtimeNs);
}

TEST_CASE("arquivos acima de 4 GB mantem o tamanho") {
    wp1::TempDir dir;
    wp1::put(dir.file("grande.wav"), "x");
    REQUIRE(::truncate(dir.file("grande.wav").c_str(), (off_t)5 << 30) == 0);
    CHECK(statFile(dir.file("grande.wav"))->size == (5ull << 30));
    CHECK_FALSE(readFile(dir.file("grande.wav")).has_value());
}

TEST_CASE("readFile respeita o limite e recusa o que nao e arquivo") {
    wp1::TempDir dir;
    std::string content(100000, 'z');
    content[500] = '\0';
    wp1::put(dir.file("a"), content);
    CHECK(readFile(dir.file("a")).value_or("") == content);
    CHECK(readFile(dir.file("a"), content.size()).has_value());
    CHECK_FALSE(readFile(dir.file("a"), content.size() - 1).has_value());
    CHECK_FALSE(readFile(dir.path).has_value());
    CHECK_FALSE(readFile(dir.file("nada")).has_value());
    REQUIRE(::mkfifo(dir.file("fifo.json").c_str(), 0600) == 0);
    CHECK_FALSE(readFile(dir.file("fifo.json")).has_value());
    wp1::put(dir.file("vazio"), "");
    CHECK(readFile(dir.file("vazio")).value_or("x").empty());
}

TEST_CASE("writeFileAtomic substitui o conteudo, mantem o modo e nao deixa temporario") {
    wp1::TempDir dir;
    std::string path = dir.file("dados.json");
    REQUIRE(writeFileAtomic(path, "um"));
    CHECK(wp1::get(path) == "um");
    struct stat info;
    REQUIRE(::stat(path.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0644);
    REQUIRE(::chmod(path.c_str(), 0600) == 0);
    uint64_t inode = statFile(path)->inode;
    REQUIRE(writeFileAtomic(path, "dois"));
    CHECK(wp1::get(path) == "dois");
    CHECK(statFile(path)->inode != inode);
    REQUIRE(::stat(path.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0600);

    int entries = 0;
    DIR* directory = ::opendir(dir.path.c_str());
    REQUIRE(directory);
    while (dirent* item = ::readdir(directory)) {
        if (item->d_name[0] != '.') { ++entries; }
    }
    ::closedir(directory);
    CHECK(entries == 1);
}

TEST_CASE("writeFileAtomic falha sem destruir o original") {
    wp1::TempDir dir;
    Status status = writeFileAtomic(dir.file("nao/existe.json"), "x");
    CHECK_FALSE(status);
    CHECK_FALSE(status.message.empty());
    // Destino e uma pasta: rename falha e o temporario sai.
    REQUIRE(makeDirectories(dir.file("pasta/filho")));
    CHECK_FALSE(writeFileAtomic(dir.file("pasta"), "x"));
    CHECK(listDirectories(dir.path) == std::vector<std::string>{ "pasta" });
}

TEST_CASE("makeDirectories e listDirectories") {
    wp1::TempDir dir;
    CHECK(makeDirectories(dir.file("b/c/d")));
    CHECK(makeDirectories(dir.file("b/c/d")));
    CHECK(makeDirectories(dir.file("a/")));
    CHECK(makeDirectories(dir.file("C")));
    CHECK(makeDirectories(dir.file(".oculta")));
    wp1::put(dir.file("arquivo"), "");
    CHECK(listDirectories(dir.path) == std::vector<std::string>{ "a", "b", "C" });
    CHECK_FALSE(makeDirectories(dir.file("arquivo/sub")));
    CHECK_FALSE(makeDirectories(""));
    CHECK(listDirectories(dir.file("nada")).empty());
    CHECK(syncDirectory(dir.path));
    CHECK_FALSE(syncDirectory(dir.file("arquivo")));
}

TEST_CASE("nomes simples e juncao de caminhos") {
    CHECK(isPlainFileName("a.wav"));
    CHECK(isPlainFileName("..a"));
    for (const char* bad : { "", ".", "..", "a/b", "../a", "a\\b" }) { CHECK_FALSE(isPlainFileName(bad)); }
    CHECK_FALSE(isPlainFileName(std::string("a\0b", 3)));
    CHECK(joinPath("/x", "a") == "/x/a");
    CHECK(joinPath("/x/", "a") == "/x/a");
    CHECK(joinPath("", "a") == "a");
}

TEST_CASE("resolveAppPaths obedece as variaveis") {
    ::setenv("RADIOLOG_DATA_DIR", "/tmp/dados", 1);
    ::setenv("RADIOLOG_CACHE_DIR", "/tmp/cache", 1);
    AppPaths paths = resolveAppPaths("/opt/radiolog");
    CHECK(paths.dataDir == "/tmp/dados");
    CHECK(paths.cacheDir == "/tmp/cache");
    CHECK(paths.resourceDir == "/opt/radiolog/res");
    ::unsetenv("RADIOLOG_DATA_DIR");
    ::unsetenv("RADIOLOG_CACHE_DIR");
    struct stat info;
    if (::stat("/storage", &info) != 0) {
        ::setenv("XDG_CONFIG_HOME", "/tmp/cfg", 1);
        ::setenv("XDG_CACHE_HOME", "/tmp/che", 1);
        paths = resolveAppPaths("");
        CHECK(paths.dataDir == "/tmp/cfg/radiolog");
        CHECK(paths.cacheDir == "/tmp/che/radiolog");
    }
}
