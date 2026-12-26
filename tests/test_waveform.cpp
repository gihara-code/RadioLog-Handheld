#include "doctest.h"

#include "audio/waveform.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <string>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

using namespace radiolog;

namespace {

std::string fixture(const std::string& name) { return std::string(RADIOLOG_FIXTURES) + "/audio/" + name; }

struct TempDir {
    std::string path;
    TempDir()
    {
        char name[] = "/tmp/rl-wave-XXXXXX";
        REQUIRE(mkdtemp(name));
        path = name;
    }
    ~TempDir()
    {
        for (const char* sub : { "/waveforms", "" }) {
            const std::string dir = path + sub;
            if (DIR* handle = opendir(dir.c_str())) {
                while (const dirent* item = readdir(handle))
                    unlink((dir + "/" + item->d_name).c_str());
                closedir(handle);
                rmdir(dir.c_str());
            }
        }
    }
};

WaveformPtr build(const std::string& path, Opt<double> hint = std::nullopt)
{
    std::atomic<bool> cancel { false };
    return buildWaveform(path, hint, cancel, [] { return true; }, {});
}

void checkTone(const WaveformPtr& w)
{
    REQUIRE(w);
    CHECK(w->complete);
    CHECK(w->ready == Waveform::BINS);
    REQUIRE(w->bins.size() == size_t(Waveform::BINS));
    // Amplitude 8000: pico 31/32 e RMS ~22 em 127. Um bin pode ser menor que
    // um ciclo do tom, entao vale o extremo de um trecho.
    for (int from : { 100, Waveform::BINS / 2, Waveform::BINS - 500 }) {
        INFO("trecho ", from);
        int low = 0, high = 0;
        for (int i = from; i < from + 400; ++i) {
            low = std::min<int>(low, w->bins[i].min);
            high = std::max<int>(high, w->bins[i].max);
        }
        CHECK(std::abs(high - 31) <= 4);
        CHECK(std::abs(low + 32) <= 4);
    }
    double rms = 0;
    for (const WaveBin& bin : w->bins)
        rms += bin.rms;
    CHECK(rms / Waveform::BINS == doctest::Approx(22).epsilon(0.15));
}

}

TEST_CASE("forma de onda dos tres formatos, curtos e sem total")
{
    for (const char* name : { "stereo.wav", "cbr_25s.mp3", "vbr_25s.mp3", "mono.flac" }) {
        INFO(name);
        const auto w = build(fixture(name));
        checkTone(w);
        CHECK_FALSE(w->sparse);
    }
    // Total desconhecido, com dica exata, errada ou ausente.
    checkTone(build(fixture("flac_sem_total.flac")));
    checkTone(build(fixture("flac_sem_total.flac"), 0.5));
    checkTone(build(fixture("flac_cortado.flac"), 600.0));
    CHECK_FALSE(build(fixture("nao_e_audio.wav")));
    CHECK_FALSE(build(fixture("vazio.mp3")));
}

TEST_CASE("arquivo longo e amostrado")
{
    TempDir dir;
    const std::string path = dir.path + "/longo.wav";
    const uint32_t rate = 8000, bytesPerSecond = rate * 2;
    const uint64_t data = uint64_t(Waveform::BINS + 100) * bytesPerSecond;
    std::string header(44, '\0');
    {
        std::ifstream in(fixture("mono.wav"), std::ios::binary);
        in.read(&header[0], 44);
    }
    std::memcpy(&header[24], &rate, 4);
    std::memcpy(&header[28], &bytesPerSecond, 4);
    std::memset(&header[40], 0, 4);
    std::ofstream(path, std::ios::binary) << header;
    REQUIRE(truncate(path.c_str(), static_cast<off_t>(44 + data)) == 0);
    const auto w = build(path);
    REQUIRE(w);
    CHECK(w->sparse);
    CHECK(w->complete);
}

TEST_CASE("cancelar, esperar a vez e publicar parciais")
{
    std::atomic<bool> cancel { true };
    CHECK_FALSE(buildWaveform(fixture("mono.flac"), std::nullopt, cancel, {}, {}));

    // Cancelada enquanto espera o player.
    cancel = false;
    std::thread stopper([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        cancel = true;
    });
    CHECK_FALSE(buildWaveform(fixture("mono.flac"), std::nullopt, cancel, [] { return false; }, {}));
    stopper.join();

    cancel = false;
    int calls = 0, published = 0, partial = 0;
    const auto result = buildWaveform(
        fixture("mono.wav"), std::nullopt, cancel,
        [&] {
            if (++calls % 2000 == 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(150));
            return true;
        },
        [&](WaveformPtr w) {
            ++published;
            partial += !w->complete && w->ready > 0 && w->ready < Waveform::BINS;
        });
    REQUIRE(result);
    CHECK(published >= 2);
    CHECK(partial >= 1);
}

TEST_CASE("cache: ida e volta, invalidacao e limite")
{
    TempDir dir;
    const auto w = build(fixture("stereo.wav"));
    REQUIRE(w);
    const uint64_t entry = 32 + Waveform::BINS * 3;
    WaveformCache cache(dir.path, entry * 3);
    const WaveformKey key { "a1", 1000, 55 };
    CHECK_FALSE(cache.load(key));
    CHECK(cache.bytes() == 0);
    cache.store(key, *w);
    const auto loaded = cache.load(key);
    REQUIRE(loaded);
    CHECK(loaded->complete);
    CHECK(loaded->ready == Waveform::BINS);
    CHECK(loaded->bins[4000].max == w->bins[4000].max);
    CHECK(loaded->bins[4000].min == w->bins[4000].min);
    CHECK(loaded->bins[4000].rms == w->bins[4000].rms);
    CHECK(cache.bytes() == entry);
    CHECK_FALSE(cache.load({ "a1", 1001, 55 }));
    CHECK_FALSE(cache.load({ "a1", 1000, 56 }));

    // Arquivo estragado e descartado.
    REQUIRE(truncate((dir.path + "/waveforms/a1.rlwf").c_str(), 100) == 0);
    CHECK_FALSE(cache.load(key));

    // Parcial nao e gravada; id perigoso e ignorado.
    Waveform partial = *w;
    partial.complete = false;
    cache.store({ "p", 1, 1 }, partial);
    CHECK_FALSE(cache.load({ "p", 1, 1 }));
    cache.store({ "../fora", 1, 1 }, *w);
    cache.store({ "", 1, 1 }, *w);
    CHECK(access((dir.path + "/fora.rlwf").c_str(), F_OK) != 0);
    cache.remove("a1");
    CHECK(cache.bytes() == 0);

    // Sai o usado ha mais tempo.
    const auto age = [&](const char* id, long seconds) {
        const timeval times[2] = { { seconds, 0 }, { seconds, 0 } };
        REQUIRE(utimes((dir.path + "/waveforms/" + id + ".rlwf").c_str(), times) == 0);
    };
    cache.store({ "b", 1, 1 }, *w);
    age("b", 1000);
    cache.store({ "c", 1, 1 }, *w);
    age("c", 2000);
    cache.store({ "d", 1, 1 }, *w);
    age("d", 3000);
    CHECK(cache.load({ "b", 1, 1 }));    // usar renova
    cache.store({ "e", 1, 1 }, *w);
    CHECK(cache.bytes() == entry * 3);
    CHECK_FALSE(cache.load({ "c", 1, 1 }));
    CHECK(cache.load({ "b", 1, 1 }));
    CHECK(cache.load({ "e", 1, 1 }));
    cache.clear();
    CHECK(cache.bytes() == 0);
}
