#pragma once

#include "audio/sink.h"

#include <cstdint>

// Saida pelo SDL (driver do ambiente). open() deixa o dispositivo pausado:
// o som comeca em setPaused(false).

namespace radiolog {

class SdlSink : public IAudioSink {
public:
    ~SdlSink() override;
    Status open(Pull pull) override;
    void close() override;
    void setPaused(bool paused) override;
    double latencyS() const override;
    bool lost() const override;

private:
    static void callback(void* self, uint8_t* stream, int bytes);
    Pull source;
    uint32_t device = 0;
    double latency = 0.0;
};

}
