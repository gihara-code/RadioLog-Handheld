#include <doctest.h>

#include "core/fs_util.h"
#include "core/sdrpp_folder.h"
#include "wp2_support.h"

#include <chrono>
#include <filesystem>

using namespace radiolog;

namespace {

    const std::string FALLBACK = "/padrao";

    // age: segundos no passado, para fixar qual config e a mais recente.
    void config(const wp2::TempDir& dir, const std::string& install, const std::string& text, int age) {
        const std::string folder = dir.file(install + "/conf");
        REQUIRE(makeDirectories(folder).ok);
        const std::string path = folder + "/config.json";
        wp2::write(path, text);
        namespace fs = std::filesystem;
        fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::seconds(age));
    }

    std::string at(const std::string& folder) {
        return R"({"handheldRecording":{"directory":")" + folder + R"("}})";
    }

}

TEST_CASE("sem instalacao legivel: padrao") {
    wp2::TempDir dir;
    CHECK(detectSdrppFolder(dir.file("nao-existe"), FALLBACK) == FALLBACK);
    config(dir, "outro-port", at("/a"), 0);
    config(dir, "sdrpp-quebrado", "{\"handheld", 0);
    CHECK(detectSdrppFolder(dir.path, FALLBACK) == FALLBACK);
}

TEST_CASE("usa a pasta da configuracao gravada por ultimo") {
    wp2::TempDir dir;
    config(dir, "sdrpp-a", at("/antiga"), 500);
    config(dir, "sdrpp-b", at("/storage/games-external/sdrpp-recordings"), 100);
    CHECK(detectSdrppFolder(dir.path, FALLBACK) == "/storage/games-external/sdrpp-recordings");
    config(dir, "sdrpp-a", at("/antiga"), 10);
    CHECK(detectSdrppFolder(dir.path, FALLBACK) == "/antiga");
    config(dir, "sdrpp-c", "lixo", 0);
    CHECK(detectSdrppFolder(dir.path, FALLBACK) == "/antiga");
}

TEST_CASE("instalacao sem pasta gravada usa o padrao do SDR++") {
    wp2::TempDir dir;
    config(dir, "sdrpp-a", at("/antiga"), 500);
    for (const char* text : { "{}", R"({"handheldRecording":{"directory":"relativa"}})",
             R"({"handheldRecording":{"directory":3}})", R"({"handheldRecording":[]})" }) {
        config(dir, "sdrpp-b", text, 0);
        CHECK(detectSdrppFolder(dir.path, FALLBACK) == FALLBACK);
    }
}
