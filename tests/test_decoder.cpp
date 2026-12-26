#include "doctest.h"

#include "audio/decoder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <unistd.h>
#include <vector>

using namespace radiolog;

namespace {

std::string fixture(const std::string& name) { return std::string(RADIOLOG_FIXTURES) + "/audio/" + name; }

struct TempFile {
    std::string path;
    TempFile()
    {
        char name[] = "/tmp/rl-audio-XXXXXX";
        const int fd = mkstemp(name);
        REQUIRE(fd >= 0);
        close(fd);
        path = name;
    }
    ~TempFile() { std::remove(path.c_str()); }
};

std::string slurp(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void spit(const std::string& path, const std::string& bytes)
{
    std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

std::unique_ptr<IDecoder> open(const std::string& path)
{
    Status status;
    auto decoder = openDecoder(path, std::nullopt, status);
    INFO(path, ": ", status.message);
    REQUIRE(decoder);
    CHECK(status.ok);
    return decoder;
}

std::vector<int16_t> readFrames(IDecoder& d, size_t frames)
{
    std::vector<int16_t> out(frames * d.info().channels);
    const size_t got = d.read(out.data(), frames);
    out.resize(got * d.info().channels);
    return out;
}

std::vector<int16_t> readAll(IDecoder& d)
{
    std::vector<int16_t> all;
    for (;;) {
        const auto chunk = readFrames(d, 4000);
        if (chunk.empty())
            return all;
        all.insert(all.end(), chunk.begin(), chunk.end());
    }
}

// Frequencia do canal 0 por cruzamentos de zero em 200 ms.
double frequencyAt(IDecoder& d, double seconds)
{
    const int rate = d.info().sampleRate, channels = d.info().channels;
    REQUIRE(d.seek(static_cast<uint64_t>(seconds * rate)));
    const auto pcm = readFrames(d, rate / 5);
    const size_t frames = pcm.size() / channels;
    REQUIRE(frames > 100);
    double first = -1, last = -1;
    int count = 0;
    for (size_t i = 1; i < frames; ++i) {
        const int a = pcm[(i - 1) * channels], b = pcm[i * channels];
        if (a < 0 && b >= 0) {
            last = double(i - 1) + double(-a) / (b - a);
            if (count++ == 0)
                first = last;
        }
    }
    REQUIRE(count > 2);
    return (count - 1) * rate / (last - first);
}

void checkTones(IDecoder& d, int seconds)
{
    for (int n : { seconds - 1, 0, seconds / 2, 1 }) {
        INFO("segundo ", n);
        CHECK(frequencyAt(d, n + 0.3) == doctest::Approx(200 + 100 * n).epsilon(0.02));
    }
}

// Saltar e ler tem de dar o mesmo que a leitura corrida.
void checkSeekExact(const std::string& path)
{
    INFO(path);
    auto linear = open(path);
    const auto all = readAll(*linear);
    const int channels = linear->info().channels;
    const uint64_t frames = all.size() / channels;
    REQUIRE(frames > 5000);
    auto d = open(path);
    std::mt19937 random(7);
    std::vector<uint64_t> targets = { 0, 1, 575, 1152, frames / 2, frames - 100, 3000, frames - 1, 10 };
    for (int i = 0; i < 25; ++i)
        targets.push_back(random() % frames);
    for (uint64_t at : targets) {
        INFO("quadro ", at);
        REQUIRE(d->seek(at));
        CHECK(d->position() == at);
        const auto got = readFrames(*d, 3000);
        const size_t want = std::min<uint64_t>(3000, frames - at);
        REQUIRE(got.size() == want * channels);
        int worst = 0;
        for (size_t i = 0; i < got.size(); ++i)
            worst = std::max(worst, std::abs(got[i] - all[at * channels + i]));
        CHECK(worst <= 2);
        CHECK(d->position() == at + want);
    }
    CHECK(d->seek(frames + 100000));
    CHECK(readFrames(*d, 100).size() <= 100u * channels);
    CHECK(d->seek(5));
    CHECK(readFrames(*d, 100).size() == 100u * channels);
}

}

TEST_CASE("fixtures: formato, canais e duracao")
{
    struct Case {
        const char* name;
        AudioFormat format;
        int rate, channels;
        uint64_t frames;
        bool cheap;
    };
    const Case cases[] = {
        { "mono.wav", AudioFormat::Wav, 48000, 1, 144000, true },
        { "stereo.wav", AudioFormat::Wav, 48000, 2, 144000, true },
        { "wav_44k1.wav", AudioFormat::Wav, 44100, 1, 44100, true },
        { "wav_cabecalho_mente.wav", AudioFormat::Wav, 48000, 1, 48000, true },
        { "wav_cabecalho_zero.wav", AudioFormat::Wav, 48000, 1, 48000, true },
        { "wav_cortado.wav", AudioFormat::Wav, 48000, 1, 48000, true },
        // 32 kbps: o LAME baixou para 22050 Hz e nao escreveu o quadro Info.
        { "cbr_25s.mp3", AudioFormat::Mp3, 22050, 1, 552960, true },
        { "cbr_stereo.mp3", AudioFormat::Mp3, 48000, 2, 144000, true },
        { "vbr_25s.mp3", AudioFormat::Mp3, 48000, 1, 1200000, false },
        { "stereo.flac", AudioFormat::Flac, 48000, 2, 144000, false },
        { "mono.flac", AudioFormat::Flac, 48000, 1, 576000, false },
        { "flac_com_nome.wav", AudioFormat::Flac, 48000, 2, 144000, false },
        { "flac_sem_total.flac", AudioFormat::Flac, 48000, 2, 0, false },
    };
    for (const Case& c : cases) {
        INFO(c.name);
        auto d = open(fixture(c.name));
        CHECK(d->info().format == c.format);
        CHECK(d->info().sampleRate == c.rate);
        CHECK(d->info().channels == c.channels);
        CHECK(d->info().totalFrames == c.frames);
        CHECK(d->info().cheapSeek == c.cheap);
        const uint64_t decoded = readAll(*d).size() / c.channels;
        CHECK(decoded == (c.frames ? c.frames : 144000));
    }
}

TEST_CASE("arquivos que nao abrem dao mensagem")
{
    for (const char* name : { "tres_canais.wav", "nao_e_audio.wav", "vazio.mp3", "nao_existe.wav" }) {
        INFO(name);
        Status status;
        CHECK_FALSE(openDecoder(fixture(name), std::nullopt, status));
        CHECK_FALSE(status.ok);
        CHECK_FALSE(status.message.empty());
    }
}

TEST_CASE("lixo e cabecalhos pela metade nao derrubam")
{
    TempFile temp;
    for (const char* name : { "mono.wav", "cbr_25s.mp3", "stereo.flac", "vbr_25s.mp3" }) {
        const std::string whole = slurp(fixture(name));
        for (size_t size : { size_t(1), size_t(4), size_t(12), size_t(40), size_t(45), size_t(200), size_t(1000) }) {
            INFO(name, " ", size);
            spit(temp.path, whole.substr(0, size));
            Status status;
            auto d = openDecoder(temp.path, std::nullopt, status);
            if (d) {
                readAll(*d);
                d->seek(10);
                readFrames(*d, 100);
            } else {
                CHECK_FALSE(status.message.empty());
            }
        }
        std::string broken = whole;
        std::mt19937 random(3);
        for (size_t i = 100; i < broken.size(); i += 97)
            broken[i] = static_cast<char>(random());
        spit(temp.path, broken);
        Status status;
        if (auto d = openDecoder(temp.path, std::nullopt, status)) {
            readAll(*d);
            d->seek(d->info().totalFrames / 2);
            readFrames(*d, 1000);
        }
    }
}

TEST_CASE("salto preciso")
{
    for (const char* name : { "mono.wav", "stereo.wav", "wav_cortado.wav", "cbr_25s.mp3", "cbr_stereo.mp3",
             "vbr_25s.mp3", "mp3_cortado.mp3", "stereo.flac", "mono.flac", "flac_sem_total.flac", "flac_cortado.flac" })
        checkSeekExact(fixture(name));
}

TEST_CASE("salto cai no tom certo")
{
    for (const char* name : { "cbr_25s.mp3", "vbr_25s.mp3" }) {
        INFO(name);
        checkTones(*open(fixture(name)), 25);
    }
    checkTones(*open(fixture("mono.flac")), 12);
    checkTones(*open(fixture("mono.wav")), 3);
}

TEST_CASE("arquivos interrompidos terminam no ultimo quadro inteiro")
{
    auto mp3 = open(fixture("mp3_cortado.mp3"));
    CHECK(double(mp3->info().totalFrames) / mp3->info().sampleRate == doctest::Approx(12.5).epsilon(0.02));
    CHECK(std::llabs(static_cast<long long>(readAll(*mp3).size()) - static_cast<long long>(mp3->info().totalFrames)) <= 1152);
    checkTones(*mp3, 12);

    auto flac = open(fixture("flac_cortado.flac"));
    CHECK(flac->info().totalFrames == 0);
    const size_t frames = readAll(*flac).size() / 2;
    CHECK(double(frames) / 48000 == doctest::Approx(2.0).epsilon(0.1));
    CHECK(flac->seek(uint64_t(1) << 40));
    CHECK(readFrames(*flac, 10).empty());
}

TEST_CASE("MP3 sem quadro Info (gravacao interrompida)")
{
    TempFile temp;
    for (bool vbr : { false, true }) {
        INFO("vbr ", vbr);
        const int seconds = vbr ? 25 : 3;
        std::string bytes = slurp(fixture(vbr ? "vbr_25s.mp3" : "cbr_stereo.mp3"));
        // O LAME deixa o primeiro quadro zerado ate fechar o arquivo.
        const size_t tag = bytes.find(vbr ? "Xing" : "Info");
        REQUIRE(tag != std::string::npos);
        const size_t length = bytes.find(std::string("\xFF", 1) + bytes[1], 4);
        REQUIRE(length != std::string::npos);
        std::fill(bytes.begin() + 4, bytes.begin() + (vbr ? tag + 160 : length), '\0');
        spit(temp.path, bytes);
        auto d = open(temp.path);
        CHECK(d->info().cheapSeek == !vbr);
        CHECK(double(d->info().totalFrames) / 48000 == doctest::Approx(seconds).epsilon(0.03));
        for (int n : { seconds - 1, 0, seconds / 2 })
            CHECK(frequencyAt(*d, n + 0.3) == doctest::Approx(200 + 100 * n).epsilon(0.02));
        checkSeekExact(temp.path);
    }
}

TEST_CASE("WAV esparso maior que 2 GB")
{
    TempFile temp;
    const uint64_t dataBytes = 2600000000ull;
    std::string header = slurp(fixture("mono.wav")).substr(0, 44);
    std::memset(&header[40], 0, 4);     // interrompido: tamanho zero
    spit(temp.path, header);
    REQUIRE(truncate(temp.path.c_str(), static_cast<off_t>(44 + dataBytes)) == 0);
    const uint64_t mark = dataBytes / 2 - 1000;
    {
        std::fstream out(temp.path, std::ios::binary | std::ios::in | std::ios::out);
        out.seekp(static_cast<std::streamoff>(44 + mark * 2));
        const int16_t samples[4] = { 1234, -1234, 4321, -4321 };
        out.write(reinterpret_cast<const char*>(samples), sizeof samples);
    }
    auto d = open(temp.path);
    CHECK(d->info().totalFrames == dataBytes / 2);
    REQUIRE(d->seek(mark));
    const auto got = readFrames(*d, 2000);
    REQUIRE(got.size() == 1000);
    CHECK(got[0] == 1234);
    CHECK(got[3] == -4321);
    CHECK(d->position() == dataBytes / 2);
    REQUIRE(d->seek(100));
    CHECK(readFrames(*d, 10).size() == 10);
}

TEST_CASE("MP3 CBR esparso maior que 2 GB")
{
    // 64 quadros reais (sem o Info) repetidos no inicio, nos pontos de
    // conferencia e no alvo; o resto e buraco.
    const std::string source = slurp(fixture("cbr_stereo.mp3"));
    const size_t frameBytes = 384;      // 128 kbps a 48 kHz
    REQUIRE(source.compare(36, 4, "Info") == 0);
    const std::string run = source.substr(frameBytes, 64 * frameBytes);
    const uint64_t frames = 6000000, target = 5800000;
    TempFile temp;
    spit(temp.path, run);
    REQUIRE(truncate(temp.path.c_str(), static_cast<off_t>(frames * frameBytes)) == 0);
    {
        std::fstream out(temp.path, std::ios::binary | std::ios::in | std::ios::out);
        for (uint64_t at : { frames / 4 - 8, frames / 2 - 8, frames - 64, target - 20 }) {
            out.seekp(static_cast<std::streamoff>(at * frameBytes));
            out << run;
        }
    }
    auto d = open(temp.path);
    CHECK(d->info().cheapSeek);
    CHECK(d->info().totalFrames > frames * 1152 - 2 * 1152);
    CHECK(frequencyAt(*d, double(target * 1152) / 48000) == doctest::Approx(200).epsilon(0.05));
}
