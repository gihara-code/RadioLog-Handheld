#pragma once

// Interno: converte mono/estereo de qualquer taxa para estereo 48 kHz (sinc
// com janela). Em 48 kHz so duplica o canal mono.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace radiolog {

class Resampler {
public:
    Resampler(int inputRate, int outputRate, int channels);
    // Acrescenta a saida estereo intercalada em out.
    void process(const int16_t* in, size_t frames, std::vector<int16_t>& out);
    void flush(std::vector<int16_t>& out);
    void reset();

private:
    static constexpr int TAPS = 16;
    static constexpr int PHASES = 256;
    int channels;
    bool direct;
    double step;                    // quadros de entrada por quadro de saida
    double position = 0.0;          // no historico
    std::vector<float> table;
    std::vector<int16_t> history;   // estereo
};

}
