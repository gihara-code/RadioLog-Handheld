#include "doctest.h"

#include "audio/decoder.h"
#include "audio/play_item.h"
#include "audio/player.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <dirent.h>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace radiolog;

namespace {

std::string fixture(const std::string& name) { return std::string(RADIOLOG_FIXTURES) + "/" + name; }

struct Device {
    std::mutex mutex;
    IAudioSink::Pull pull;
    bool paused = true;
    int opens = 0, closes = 0;
    std::atomic<bool> lost { false }, failOpen { false };
};

// Saida falsa: o teste puxa as amostras.
class FakeSink final : public IAudioSink {
public:
    explicit FakeSink(Device& d) : device(d) { }
    Status open(Pull pull) override
    {
        std::lock_guard<std::mutex> lock(device.mutex);
        if (device.failOpen)
            return Status::failure("sem dispositivo");
        device.pull = std::move(pull);
        device.paused = true;
        device.lost = false;
        ++device.opens;
        return Status::success();
    }
    void close() override
    {
        std::lock_guard<std::mutex> lock(device.mutex);
        device.pull = nullptr;
        ++device.closes;
    }
    void setPaused(bool paused) override
    {
        std::lock_guard<std::mutex> lock(device.mutex);
        device.paused = paused;
    }
    double latencyS() const override { return 0.0; }
    bool lost() const override { return device.lost; }

private:
    Device& device;
};

struct Rig {
    Device device;
    std::atomic<int> wakes { 0 };
    Player player { std::make_unique<FakeSink>(device), [this] { ++wakes; } };
    std::vector<int16_t> output;    // estereo, tudo o que foi puxado

    bool until(const std::function<bool(const PlayerStatus&)>& done, int ms = 5000)
    {
        for (int i = 0; i < ms; ++i) {
            if (done(player.status()))
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
    bool state(PlayState wanted)
    {
        return until([wanted](const PlayerStatus& s) { return s.state == wanted; });
    }
    // Os comandos sao assincronos: da tempo de o ultimo ser executado.
    void settle() { std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
    // Puxa em blocos de 20 ms, ~10x o tempo real.
    void pump(size_t frames)
    {
        while (frames) {
            const size_t n = std::min<size_t>(960, frames);
            {
                std::lock_guard<std::mutex> lock(device.mutex);
                if (!device.paused && device.pull) {
                    const size_t at = output.size();
                    output.resize(at + n * 2);
                    device.pull(output.data() + at, n);
                }
            }
            frames -= n;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    void pumpToEnd()
    {
        for (int i = 0; i < 3000 && player.status().state == PlayState::Playing; ++i)
            pump(960);
    }
    size_t audibleFrames() const
    {
        size_t n = output.size() / 2;
        while (n && output[(n - 1) * 2] == 0 && output[(n - 1) * 2 + 1] == 0)
            --n;
        return n;
    }
    void load(std::vector<std::string> files, int first = 0, double at = 0.0, bool play = true)
    {
        std::vector<PlayItem> items;
        for (const auto& file : files)
            items.push_back({ "id:" + file, fixture(file), std::nullopt });
        output.clear();
        player.load(std::move(items), first, at, play);
    }
};

// Frequencia do canal esquerdo num trecho da saida (48 kHz).
double frequency(const std::vector<int16_t>& out, size_t from, size_t count)
{
    REQUIRE(out.size() / 2 >= from + count);
    int crossings = 0;
    for (size_t i = from + 1; i < from + count; ++i)
        crossings += out[(i - 1) * 2] < 0 && out[i * 2] >= 0;
    return crossings * 48000.0 / count;
}

bool hasOpenFile(const std::string& needle)
{
    DIR* dir = opendir("/proc/self/fd");
    REQUIRE(dir);
    bool found = false;
    while (const dirent* item = readdir(dir)) {
        char target[4096];
        const ssize_t n = readlink((std::string("/proc/self/fd/") + item->d_name).c_str(), target, sizeof target);
        if (n > 0 && std::string(target, static_cast<size_t>(n)).find(needle) != std::string::npos)
            found = true;
    }
    closedir(dir);
    return found;
}

}

TEST_CASE("tocar, posicao, pausa e fim")
{
    Rig rig;
    CHECK(rig.player.status().state == PlayState::Stopped);
    CHECK(rig.player.bufferHealthy());
    rig.load({ "audio/mono.wav" });
    REQUIRE(rig.state(PlayState::Playing));
    CHECK(rig.player.status().index == 0);
    CHECK(rig.player.status().key == "id:audio/mono.wav");
    CHECK(rig.player.status().durationS.value() == doctest::Approx(3.0));
    CHECK(rig.until([&](const PlayerStatus&) { return rig.player.bufferHealthy(); }));

    rig.pump(48000);
    CHECK(rig.player.status().positionS == doctest::Approx(1.0).epsilon(0.01));

    Status status;
    auto reference = openDecoder(fixture("audio/mono.wav"), std::nullopt, status);
    std::vector<int16_t> mono(48000);
    REQUIRE(reference->read(mono.data(), mono.size()) == mono.size());
    bool equal = true;
    for (size_t i = 0; i < mono.size(); ++i)
        equal = equal && rig.output[i * 2] == mono[i] && rig.output[i * 2 + 1] == mono[i];
    CHECK(equal);

    rig.player.toggle();
    REQUIRE(rig.state(PlayState::Paused));
    const double paused = rig.player.status().positionS;
    rig.pump(9600);
    CHECK(rig.player.status().positionS == paused);
    rig.player.toggle();
    REQUIRE(rig.state(PlayState::Playing));

    rig.pumpToEnd();
    CHECK(rig.player.status().state == PlayState::Ended);
    CHECK(rig.player.status().positionS == doctest::Approx(3.0));
    CHECK(rig.player.status().underruns == 0);
    CHECK(double(rig.audibleFrames()) == doctest::Approx(144000).epsilon(0.001));
    CHECK(rig.wakes > 0);

    // Tocar de novo recomeca.
    rig.output.clear();
    rig.player.play();
    REQUIRE(rig.state(PlayState::Playing));
    CHECK(rig.player.status().positionS < 0.1);
}

TEST_CASE("saltos")
{
    Rig rig;
    rig.load({ "audio/cbr_25s.mp3" }, 0, 10.0, false);
    REQUIRE(rig.state(PlayState::Paused));
    CHECK(rig.player.status().positionS == doctest::Approx(10.0));

    rig.player.seekTo(20.2);
    CHECK(rig.until([](const PlayerStatus& s) { return std::fabs(s.positionS - 20.2) < 0.001; }));
    rig.player.play();
    REQUIRE(rig.state(PlayState::Playing));
    rig.pump(24000);
    CHECK(frequency(rig.output, 0, 24000) == doctest::Approx(2200).epsilon(0.02));
    rig.player.pause();
    REQUIRE(rig.state(PlayState::Paused));

    // Saltos seguidos somam.
    const double start = rig.player.status().positionS;
    for (int i = 0; i < 5; ++i)
        rig.player.seekBy(-3.0);
    CHECK(rig.until([&](const PlayerStatus& s) { return std::fabs(s.positionS - (start - 15.0)) < 0.001; }));

    // So o ultimo absoluto vale; limites sao respeitados.
    rig.player.seekTo(1.0);
    rig.player.seekTo(-50.0);
    CHECK(rig.until([](const PlayerStatus& s) { return s.positionS == 0.0; }));
    rig.player.seekTo(1e12);
    const double length = 552960.0 / 22050;
    CHECK(rig.until([&](const PlayerStatus& s) { return std::fabs(s.positionS - length) < 0.001; }));
    rig.player.play();
    CHECK(rig.until([&](const PlayerStatus& s) {
        rig.pump(960);
        return s.state == PlayState::Ended;
    }));
}

TEST_CASE("velocidade preserva o tom e avanca a posicao na proporcao")
{
    Rig rig;
    rig.player.setSpeed(2.0);
    rig.load({ "audio/mono.flac" });
    REQUIRE(rig.state(PlayState::Playing));
    CHECK(rig.player.status().speed == 2.0);
    rig.pump(48000);
    CHECK(rig.player.status().positionS == doctest::Approx(2.0).epsilon(0.02));
    CHECK(frequency(rig.output, 4800, 9600) == doctest::Approx(200).epsilon(0.05));

    rig.player.setSpeed(0.5);
    CHECK(rig.until([](const PlayerStatus& s) { return s.speed == 0.5 && s.state == PlayState::Playing; }));
    rig.settle();
    const double before = rig.player.status().positionS;
    rig.pump(48000);
    CHECK(rig.player.status().positionS - before == doctest::Approx(0.5).epsilon(0.05));

    rig.player.setSpeed(1.7);       // vira o valor aceito mais proximo
    CHECK(rig.until([](const PlayerStatus& s) { return s.speed == 1.5; }));
    rig.player.seekTo(0.0);
    CHECK(rig.until([](const PlayerStatus& s) { return s.positionS < 0.05 && s.state == PlayState::Playing; }));
    rig.settle();
    rig.output.clear();
    rig.pumpToEnd();
    CHECK(rig.player.status().state == PlayState::Ended);
    CHECK(rig.player.status().underruns == 0);
    CHECK(double(rig.audibleFrames()) == doctest::Approx(12.0 * 48000 / 1.5).epsilon(0.02));
}

TEST_CASE("partes de sessao sem lacuna")
{
    Rig rig;
    rig.load({ "library/20260203_191500_7.355MHz_AM_p1.mp3", "library/20260203_191500_7.355MHz_AM_p2.mp3",
        "library/20260203_191500_7.355MHz_AM_p3.mp3" });
    REQUIRE(rig.state(PlayState::Playing));
    rig.pump(48000 * 5 / 2);
    CHECK(rig.player.status().index == 1);
    CHECK(rig.player.status().positionS == doctest::Approx(0.5).epsilon(0.05));
    rig.pumpToEnd();
    CHECK(rig.player.status().state == PlayState::Ended);
    CHECK(rig.player.status().index == 2);
    CHECK(rig.player.status().underruns == 0);
    CHECK(double(rig.audibleFrames()) == doctest::Approx(6 * 48000).epsilon(0.001));
}

TEST_CASE("troca de taxa entre partes")
{
    Rig rig;
    rig.load({ "library/20260301_050000_145.500MHz_NFM.wav", "library/20260301_050001_145.500MHz_NFM.wav" });
    REQUIRE(rig.state(PlayState::Playing));
    rig.pumpToEnd();
    CHECK(rig.player.status().state == PlayState::Ended);
    CHECK(rig.player.status().index == 1);
    CHECK(double(rig.audibleFrames()) == doctest::Approx(2 * 48000).epsilon(0.001));
    // O tom da segunda parte (44,1 kHz) continua em 200 Hz.
    CHECK(frequency(rig.output, 52800, 38400) == doctest::Approx(200).epsilon(0.03));
}

TEST_CASE("anterior, proxima e parte ilegivel")
{
    Rig rig;
    rig.load({ "audio/mono.wav", "audio/nao_e_audio.wav", "audio/stereo.wav" }, 0, 0.0, false);
    REQUIRE(rig.state(PlayState::Paused));
    rig.player.next();              // a ilegivel vira erro
    REQUIRE(rig.state(PlayState::Error));
    CHECK_FALSE(rig.player.status().error.empty());
    rig.player.next();
    CHECK(rig.until([](const PlayerStatus& s) { return s.index == 2; }));
    rig.player.seekTo(1.0);
    rig.player.previous();          // menos de 3 s: volta um item
    CHECK(rig.state(PlayState::Error));

    // Na sequencia, a ilegivel e pulada.
    rig.load({ "audio/mono.wav", "audio/nao_e_audio.wav", "audio/stereo.wav" });
    REQUIRE(rig.state(PlayState::Playing));
    rig.pumpToEnd();
    CHECK(rig.player.status().state == PlayState::Ended);
    CHECK(rig.player.status().index == 2);
    CHECK_FALSE(rig.player.status().error.empty());
    CHECK(double(rig.audibleFrames()) == doctest::Approx(6 * 48000).epsilon(0.001));

    rig.load({ "audio/cbr_25s.mp3" }, 0, 8.0, false);
    REQUIRE(rig.state(PlayState::Paused));
    CHECK(rig.player.status().error.empty());
    rig.player.previous();
    CHECK(rig.until([](const PlayerStatus& s) { return s.positionS == 0.0; }));
}

TEST_CASE("FLAC sem total: duracao desconhecida")
{
    Rig rig;
    rig.load({ "audio/flac_sem_total.flac" });
    REQUIRE(rig.state(PlayState::Playing));
    CHECK_FALSE(rig.player.status().durationS);
    rig.player.seekTo(2.0);
    CHECK(rig.until([](const PlayerStatus& s) { return std::fabs(s.positionS - 2.0) < 0.001; }));
    rig.pumpToEnd();
    CHECK(rig.player.status().state == PlayState::Ended);
    CHECK(rig.player.status().positionS == doctest::Approx(3.0).epsilon(0.01));
}

TEST_CASE("stop fecha o arquivo antes de retornar")
{
    Rig rig;
    rig.load({ "audio/mono.flac" });
    REQUIRE(rig.state(PlayState::Playing));
    CHECK(hasOpenFile("mono.flac"));
    rig.player.stop();
    CHECK_FALSE(hasOpenFile("mono.flac"));
    CHECK(rig.player.status().state == PlayState::Stopped);
    CHECK(rig.player.status().index == -1);
    rig.player.seekBy(5);
    rig.player.next();
    rig.player.play();
    rig.player.stop();
    CHECK(rig.player.status().state == PlayState::Stopped);
}

TEST_CASE("dispositivo perdido, suspensao e saida indisponivel")
{
    Rig rig;
    rig.load({ "audio/cbr_25s.mp3" });
    REQUIRE(rig.state(PlayState::Playing));
    rig.pump(96000);
    rig.device.lost = true;
    CHECK(rig.until([&](const PlayerStatus& s) { return !rig.device.lost && s.state == PlayState::Playing; }));
    CHECK(rig.device.opens == 2);
    CHECK(rig.player.status().positionS == doctest::Approx(2.0).epsilon(0.02));

    rig.player.onResume();
    REQUIRE(rig.state(PlayState::Paused));
    CHECK(rig.until([&](const PlayerStatus&) { return rig.device.opens == 3; }));
    CHECK(rig.player.status().positionS == doctest::Approx(2.0).epsilon(0.02));

    rig.device.failOpen = true;
    rig.player.onResume();
    REQUIRE(rig.state(PlayState::Error));
    CHECK(rig.player.status().error == "sem dispositivo");
    rig.device.failOpen = false;
    rig.player.play();
    REQUIRE(rig.state(PlayState::Playing));
    CHECK(rig.player.status().positionS == doctest::Approx(2.0).epsilon(0.02));
    CHECK(rig.player.status().error.empty());
}

TEST_CASE("saida parada e fechada e volta ao tocar")
{
    Rig rig;
    rig.load({ "audio/cbr_25s.mp3" });
    REQUIRE(rig.state(PlayState::Playing));
    rig.pump(48000);
    rig.player.pause();
    REQUIRE(rig.state(PlayState::Paused));
    const double position = rig.player.status().positionS;
    CHECK(rig.until([&](const PlayerStatus&) {
        std::lock_guard<std::mutex> lock(rig.device.mutex);
        return rig.device.closes == 1;
    }));
    rig.player.play();
    REQUIRE(rig.state(PlayState::Playing));
    CHECK(rig.device.opens == 2);
    CHECK(rig.player.status().positionS == doctest::Approx(position).epsilon(0.02));
}

TEST_CASE("comandos em rajada e destruicao durante a reproducao")
{
    Rig rig;
    rig.load({ "audio/vbr_25s.mp3", "audio/stereo.flac" });
    for (int i = 0; i < 200; ++i) {
        rig.player.seekTo(i % 25);
        rig.player.setSpeed(SPEEDS[i % 6]);
        rig.player.toggle();
        rig.player.status();
        if (i % 17 == 0)
            rig.player.next();
        if (i % 29 == 0)
            rig.player.previous();
        rig.pump(960);
    }
}

TEST_CASE("R1-16: copias com o mesmo recording_id tem chaves diferentes")
{
    RecordingSummary a;
    a.recordingId = "mesmo";
    a.metadataFile = "a.json";
    a.audioFile = "a.wav";
    RecordingSummary b = a;
    b.metadataFile = "b.json";
    b.audioFile = "b.wav";
    CHECK(playItem(a, "/x").key != playItem(b, "/x").key);
    CHECK(playItem(b, "/x").path == "/x/b.wav");
}
