#pragma once

#include "ui/kit.h"

#include <functional>
#include <string>
#include <vector>

// Lista de eventos do Player: painel lateral (Wide/FullHd) ou folha (Compact).

namespace radiolog {

struct EventData {
    std::vector<RecordingEvent> events; // em ordem de tempo
    bool truncated = false;
};

std::string playerEventTitle(const RecordingEvent& event);
// Descricao pronta para a Roboto (sem a seta U+2192); "" para o inicio do pedido.
std::string playerEventDetail(const RecordingEvent& event);
// Ponto de chegada de um salto: 2 s antes do evento.
double eventLanding(const RecordingEvent& event);
// Indice do evento anterior (-1) ou seguinte (+1) a partir de position; -1 se nao houver.
int stepEvent(const EventData& data, int cursor, double position, int direction);

// selected destacado; focused: e o item com foco.
void drawEventList(const Rect& rect, const EventData& data, widgets::ListState& list, size_t& visible,
    int current, bool focused);

std::unique_ptr<IScreen> createEventsSheet(AppContext& app, std::shared_ptr<const EventData> data, int current,
    std::function<void(int)> jump, std::function<double()> position);

}
