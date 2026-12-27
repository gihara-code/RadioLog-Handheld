#include "ui/screens/player_events.h"

#include "core/format.h"
#include "ui/wave_view.h"

#include <algorithm>
#include <cmath>

namespace radiolog {

std::string playerEventTitle(const RecordingEvent& event) {
    return event.type == "preroll_request" ? "Início do pedido" : eventTitle(event);
}

std::string playerEventDetail(const RecordingEvent& event) {
    if (event.type == "preroll_request") { return {}; }
    return eventDescription(event);
}

double eventLanding(const RecordingEvent& event) { return std::max(0.0, event.positionS - 2.0); }

int stepEvent(const EventData& data, int cursor, double position, int direction) {
    const int total = (int)data.events.size();
    // Ainda no ponto do ultimo salto: anda evento a evento.
    if (cursor >= 0 && cursor < total) {
        const double since = position - eventLanding(data.events[cursor]);
        if (since > -0.5 && since < 2.0) {
            const int next = cursor + direction;
            return next >= 0 && next < total ? next : -1;
        }
    }
    if (direction > 0) {
        for (int i = 0; i < total; i++) {
            if (eventLanding(data.events[i]) > position + 0.5) { return i; }
        }
        return -1;
    }
    for (int i = total - 1; i >= 0; i--) {
        if (eventLanding(data.events[i]) < position - 2.0) { return i; }
    }
    return -1;
}

void drawEventList(const Rect& rect, const EventData& data, widgets::ListState& list, size_t& visible,
    int current, bool focused) {
    const theme::Metrics& m = kit::metrics();
    if (data.events.empty()) {
        widgets::text({ rect.x, rect.y, rect.w, widgets::lineHeight(theme::Font::Body) * 2 }, theme::Font::Body,
            theme::TEXT_MUTED, "Nenhum evento registrado", widgets::Align::Center);
        return;
    }
    const float step = m.rowList - m.space[0], gap = m.space[0] / 2;
    Rect area = rect;
    const float note = data.truncated ? 2 * widgets::lineHeight(theme::Font::Meta) : 0;
    const Rect noteRect = kit::takeBottom(area, note);
    visible = std::max<size_t>(1, (size_t)((area.h + gap) / step));
    list.clamp(data.events.size(), visible);
    const bool scrolls = data.events.size() > visible;
    const float width = area.w - (scrolls ? m.scrollbar + m.space[1] : 0);
    const float timeWidth = widgets::textWidth(theme::Font::Meta, "0:00:00") + m.space[1];
    const float icon = m.font[(int)theme::Font::Meta] * 0.7f;
    for (size_t i = list.first; i < data.events.size() && i < list.first + visible; i++) {
        const RecordingEvent& event = data.events[i];
        const Rect row{ area.x, area.y + (i - list.first) * step, width, step - gap };
        const bool selected = i == list.selected;
        // Sem foco so o evento atual e marcado; antes do primeiro, nenhum.
        widgets::row(row, !focused && (int)i == current, selected && focused);
        const uint32_t muted = selected && focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED;
        Rect inner = kit::inset(row, m.space[2], m.space[0] / 2);
        const std::string detail = playerEventDetail(event);
        // Sem detalhe, o titulo fica centrado na linha.
        const Rect first = kit::takeTop(inner, detail.empty() ? inner.h : inner.h / 2);
        widgets::text({ first.x, first.y, timeWidth, first.h }, theme::Font::Meta,
            (int)i == current ? theme::ACCENT : muted, formatDuration(std::max(0.0, event.positionS)));
        float x = first.x + timeWidth;
        if (event.type == "preroll_request") { kit::dot(x + icon / 2, first.y + first.h / 2, icon / 2, theme::REC); }
        else { drawEventMarker(x + icon / 2, first.y + first.h / 2, icon, event.type); }
        x += icon + m.space[1];
        widgets::text({ x, first.y, first.x + first.w - x, first.h }, theme::Font::Body, theme::TEXT,
            playerEventTitle(event));
        widgets::text({ inner.x + timeWidth, inner.y, inner.w - timeWidth, inner.h }, theme::Font::Meta, muted,
            detail);
    }
    widgets::scrollbar(area, list.first, visible, data.events.size());
    if (note > 0) {
        kit::paragraph(noteRect, theme::Font::Meta, theme::WARN, "Só os primeiros 500 eventos foram registrados", 2);
    }
}

namespace {

class EventsSheet : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    EventsSheet(AppContext& app, std::shared_ptr<const EventData> data, int current,
        std::function<void(int)> jump, std::function<double()> position)
        : app(app), data(std::move(data)), jump(std::move(jump)), position(std::move(position)), current(current) {
        list.selected = current > 0 ? (size_t)current : 0;
    }

    void enter(const Route&) override {}

    bool handle(const ActionEvent& event) override {
        if (list.handle(event, data->events.size(), visible)) { return true; }
        if (event.phase != Phase::Press || event.modified) { return event.action != Action::Menu; }
        switch (event.action) {
            case Action::Confirm:
                if (list.selected < data->events.size()) {
                    jump((int)list.selected);
                    app.closeOverlay();
                }
                return true;
            case Action::SectionPrevious:
            case Action::SectionNext: {
                const int next = stepEvent(*data, current, position(),
                    event.action == Action::SectionNext ? 1 : -1);
                if (next >= 0) {
                    current = next;
                    list.selected = (size_t)next;
                    jump(next);
                }
                return true;
            }
            case Action::Alternate:
                app.closeOverlay();
                return true;
            default:
                return false;
        }
    }

    void draw(const Rect& area, bool) override {
        const Rect inner = kit::sheet(area, "Eventos (" + std::to_string(data->events.size()) + ")");
        drawEventList(inner, *data, list, visible, current, true);
    }

    std::vector<Hint> hints() const override {
        return { { Action::Confirm, "Ir para" }, { Action::Back, "Fechar" }, { Action::SectionPrevious, "Marcador" } };
    }

private:
    AppContext& app;
    const std::shared_ptr<const EventData> data;
    const std::function<void(int)> jump;
    const std::function<double()> position;
    int current;
    widgets::ListState list;
    size_t visible = 1;
};

}

std::unique_ptr<IScreen> createEventsSheet(AppContext& app, std::shared_ptr<const EventData> data, int current,
    std::function<void(int)> jump, std::function<double()> position) {
    return std::make_unique<EventsSheet>(app, std::move(data), current, std::move(jump), std::move(position));
}

}
