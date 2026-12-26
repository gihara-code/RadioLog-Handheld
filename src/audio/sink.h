#pragma once

#include "core/types.h"

#include <cstddef>
#include <cstdint>
#include <functional>

namespace radiolog {

// Saida de audio. Formato fixo: 48000 Hz, estereo, int16. Implementacoes: SDL
// (platform/sdl_sink.h) e um falso nos testes, que puxa a mao.
class IAudioSink {
public:
    static constexpr int RATE = 48000;
    static constexpr int CHANNELS = 2;
    // Chamado na thread de audio: sem lock, alocacao, log ou E/S.
    using Pull = std::function<void(int16_t* stereo, size_t frames)>;

    virtual ~IAudioSink() = default;
    virtual Status open(Pull pull) = 0;
    virtual void close() = 0;
    virtual void setPaused(bool paused) = 0;
    virtual double latencyS() const = 0; // estimada, para a posicao exibida
    virtual bool lost() const = 0;       // dispositivo sumiu: Player reabre
};

}
