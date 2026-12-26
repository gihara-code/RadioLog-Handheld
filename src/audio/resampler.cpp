#include "audio/resampler.h"

#include <algorithm>
#include <cmath>

namespace radiolog {

Resampler::Resampler(int inputRate, int outputRate, int channelCount)
    : channels(channelCount), direct(inputRate == outputRate), step(double(inputRate) / outputRate)
{
    if (!direct) {
        const double pi = 3.14159265358979323846;
        const double cutoff = 0.95 * std::min(1.0, 1.0 / step);
        table.resize(size_t(PHASES + 1) * TAPS);
        for (int p = 0; p <= PHASES; ++p) {
            double sum = 0.0;
            float* row = &table[size_t(p) * TAPS];
            for (int t = 0; t < TAPS; ++t) {
                const double x = t - (TAPS / 2 - 1) - double(p) / PHASES;
                const double sinc = x == 0.0 ? cutoff : std::sin(pi * cutoff * x) / (pi * x);
                const double window = 0.5 + 0.5 * std::cos(pi * x / (TAPS / 2));
                row[t] = static_cast<float>(sinc * window);
                sum += row[t];
            }
            for (int t = 0; t < TAPS; ++t)
                row[t] = static_cast<float>(row[t] / sum);
        }
    }
    reset();
}

void Resampler::reset()
{
    history.assign(direct ? 0 : size_t(TAPS / 2 - 1) * 2, 0);
    position = 0.0;
}

void Resampler::process(const int16_t* in, size_t frames, std::vector<int16_t>& out)
{
    std::vector<int16_t>& sink = direct ? out : history;
    const size_t start = sink.size();
    sink.resize(start + frames * 2);
    for (size_t i = 0; i < frames; ++i) {
        sink[start + i * 2] = in[i * channels];
        sink[start + i * 2 + 1] = in[i * channels + channels - 1];
    }
    if (direct)
        return;

    const size_t available = history.size() / 2;
    while (size_t(position) + TAPS <= available) {
        const size_t base = size_t(position);
        const float* row = &table[size_t((position - double(base)) * PHASES + 0.5) * TAPS];
        float left = 0.0f, right = 0.0f;
        for (int t = 0; t < TAPS; ++t) {
            left += row[t] * history[(base + t) * 2];
            right += row[t] * history[(base + t) * 2 + 1];
        }
        out.push_back(static_cast<int16_t>(std::lrintf(std::max(-32768.0f, std::min(32767.0f, left)))));
        out.push_back(static_cast<int16_t>(std::lrintf(std::max(-32768.0f, std::min(32767.0f, right)))));
        position += step;
    }
    const size_t used = std::min(size_t(position), available);
    history.erase(history.begin(), history.begin() + used * 2);
    position -= double(used);
}

void Resampler::flush(std::vector<int16_t>& out)
{
    if (direct)
        return;
    const int16_t silence[TAPS] = {};
    process(silence, TAPS / 2, out);
    reset();
}

}
