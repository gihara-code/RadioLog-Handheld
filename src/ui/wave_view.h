#pragma once

#include "audio/waveform.h"
#include "ui/kit.h"

#include <memory>
#include <string>
#include <vector>

// Forma de onda do Player: geracao em fundo, cache, zoom e marcadores.

namespace radiolog {

struct WaveParams {
    double durationS = 0;           // 0 = desconhecida
    double positionS = 0;
    bool cursor = true;
    int zoom = 1;                   // 1..32
    double prerollS = 0;
    const std::vector<RecordingEvent>* events = nullptr; // em ordem de tempo
    std::string cursorLabel;        // destino da busca em curso, junto ao cursor
};

class WaveView {
public:
    WaveView();
    // Nada a fazer se ja for o mesmo arquivo. Nunca chamar com gravacao ativa.
    void request(AppContext& app, const std::string& folder, const RecordingSummary& item);
    void reset();
    // wave = area das barras; lane = faixa dos marcadores (h = 0: sem marcadores).
    void draw(const Rect& wave, const Rect& lane, const WaveParams& params);

private:
    struct Shared;
    std::shared_ptr<Shared> shared;
    std::string key;

    struct Bar { float low = 0, high = 0; bool ready = false; };
    std::vector<Bar> bars;
    const Waveform* built = nullptr;
    int builtReady = -1;
    double builtStart = -1, builtZoom = -1;
};

// Forma e cor de um tipo de evento (design-system, secao 7).
void drawEventMarker(float cx, float cy, float size, const std::string& type);

}
