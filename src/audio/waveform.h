#pragma once

#include "core/types.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace radiolog {

// Maior dos canais.
struct WaveBin {
    int8_t min = 0;
    int8_t max = 0;
    uint8_t rms = 0;                // 0..127
};

struct Waveform {
    static constexpr int BINS = 8192; // arquivo inteiro; basta para o zoom de 32x
    std::vector<WaveBin> bins;
    int ready = 0;                  // bins validos desde o inicio
    bool complete = false;
    bool sparse = false;            // amostrada: ate 1 s de audio por bin
};
using WaveformPtr = std::shared_ptr<const Waveform>;

struct WaveformKey {
    std::string recordingId;
    uint64_t size = 0;
    int64_t mtimeNs = 0;
};

// <cache>/waveforms/<recording_id>.rlwf. Tamanho, mtime ou versao do formato
// diferentes: descarta e refaz.
class WaveformCache {
public:
    WaveformCache(std::string cacheDir, uint64_t maxBytes);
    WaveformPtr load(const WaveformKey& key) const;
    void store(const WaveformKey& key, const Waveform& waveform); // atomico; remove os mais antigos
    void remove(const std::string& recordingId);
    void clear();
    uint64_t bytes() const;
    static uint64_t generation();      // muda quando o cache muda
private:
    std::string directory;
    uint64_t maxBytes;
};

// Roda na JobQueue de forma de onda. Entre blocos confere cancel e espera
// (dormindo) enquanto mayRun() for falso. publish no maximo a cada 250 ms.
// Nao usar com gravacao ativa. nullptr se cancelada ou ilegivel.
WaveformPtr buildWaveform(const std::string& path, Opt<double> durationHintS, const std::atomic<bool>& cancel,
    const std::function<bool()>& mayRun, const std::function<void(WaveformPtr)>& publish);

}
