#include "platform/sdl_sink.h"

#include <SDL.h>

#include <string>

namespace radiolog {

SdlSink::~SdlSink() { close(); }

void SdlSink::callback(void* self, uint8_t* stream, int bytes) {
    size_t frames = (size_t)bytes / (CHANNELS * sizeof(int16_t));
    static_cast<SdlSink*>(self)->source(reinterpret_cast<int16_t*>(stream), frames);
}

Status SdlSink::open(Pull pull) {
    close();
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        return Status::failure(std::string("Áudio indisponível: ") + SDL_GetError());
    }
    source = std::move(pull);
    SDL_AudioSpec want{}, have{};
    want.freq = RATE;
    want.format = AUDIO_S16SYS;
    want.channels = CHANNELS;
    want.samples = 1024;            // ~21 ms
    want.callback = callback;
    want.userdata = this;
    // Sem mudancas permitidas: o SDL converte o que o dispositivo nao aceitar.
    device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!device) {
        return Status::failure(std::string("Não foi possível abrir a saída de áudio: ") + SDL_GetError());
    }
    latency = 2.0 * have.samples / RATE;
    return Status::success();
}

void SdlSink::close() {
    if (device) { SDL_CloseAudioDevice(device); }
    device = 0;
}

void SdlSink::setPaused(bool paused) {
    if (device) { SDL_PauseAudioDevice(device, paused ? 1 : 0); }
}

double SdlSink::latencyS() const { return latency; }

bool SdlSink::lost() const {
    return device && SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_STOPPED;
}

}
