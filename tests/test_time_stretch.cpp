#include "doctest.h"

#include "audio/player.h"
#include "audio/time_stretch.h"

#include <cmath>
#include <vector>

using namespace radiolog;

TEST_CASE("velocidade muda a duracao e preserva o tom")
{
    const int rate = 48000, frames = rate * 2;
    std::vector<int16_t> in(frames);
    for (int i = 0; i < frames; ++i)
        in[i] = static_cast<int16_t>(8000 * std::sin(2 * 3.14159265358979 * 440 * i / rate));

    for (double speed : SPEEDS) {
        INFO("velocidade ", speed);
        TimeStretch stretch(rate, 1);
        stretch.setSpeed(speed);
        std::vector<int16_t> out, chunk(1024);
        for (int at = 0; at < frames; at += 1000) {
            stretch.write(in.data() + at, std::min(1000, frames - at));
            while (const size_t n = stretch.read(chunk.data(), chunk.size()))
                out.insert(out.end(), chunk.begin(), chunk.begin() + n);
        }
        stretch.flush();
        while (const size_t n = stretch.read(chunk.data(), chunk.size()))
            out.insert(out.end(), chunk.begin(), chunk.begin() + n);
        CHECK(double(out.size()) == doctest::Approx(frames / speed).epsilon(0.03));
        int crossings = 0;
        const size_t a = out.size() / 4, b = out.size() * 3 / 4;
        for (size_t i = a + 1; i < b; ++i)
            crossings += out[i - 1] < 0 && out[i] >= 0;
        CHECK(crossings * double(rate) / (b - a) == doctest::Approx(440).epsilon(0.03));

        stretch.reset();
        CHECK(stretch.read(chunk.data(), chunk.size()) == 0);
    }
}
