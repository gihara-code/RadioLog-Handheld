#pragma once

#include "core/types.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace radiolog {

struct StreamInfo {
    AudioFormat format = AudioFormat::Unknown;
    int sampleRate = 0;
    int channels = 0;               // 1 ou 2; mais canais: abrir falha
    uint64_t totalFrames = 0;       // 0 = desconhecido (FLAC interrompido)
    bool cheapSeek = false;         // WAV e MP3 CBR: salto O(1)
};

// Streaming; offsets de 64 bits; memoria constante. Uma instancia por thread:
// Player e Waveform abrem cada um a sua, somente leitura.
class IDecoder {
public:
    virtual ~IDecoder() = default;
    virtual const StreamInfo& info() const = 0;
    // int16 intercalado nos canais do arquivo. Menos que frames = fim.
    virtual size_t read(int16_t* out, size_t frames) = 0;
    // Quadro exato em WAV e FLAC; em MP3 no maximo 1 quadro MPEG de erro.
    virtual bool seek(uint64_t frame) = 0;
    virtual uint64_t position() const = 0;
};

// Decide pelo conteudo, nao pela extensao. Tolera arquivo interrompido:
// tamanho do WAV sai do arquivo se o cabecalho mentir; MP3 cortado termina no
// ultimo quadro inteiro; FLAC sem total usa durationHintS so para exibir.
std::unique_ptr<IDecoder> openDecoder(const std::string& path, Opt<double> durationHintS, Status& status);

}
