#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace radiolog {

// Velocidade sem mudar o tom (Sonic). Em 1.0 o Player nao passa por aqui.
class TimeStretch {
public:
    TimeStretch(int sampleRate, int channels);
    ~TimeStretch();
    void setSpeed(double speed);
    void write(const int16_t* interleaved, size_t frames);
    size_t read(int16_t* interleaved, size_t maxFrames);
    void flush();
    void reset();                   // descarta tudo (salto)
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
