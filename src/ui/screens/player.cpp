#include "core/format.h"
#include "core/fs_util.h"
#include "core/seek_limit.h"
#include "audio/play_item.h"
#include "ui/kit.h"
#include "ui/screens/annotations_shared.h"
#include "ui/screens/player_events.h"
#include "ui/wave_view.h"

#include <algorithm>
#include <chrono>
#include <cmath>

// Player (design-system 5.2): onda, marcadores, partes da sessao.

namespace radiolog {

namespace {

constexpr int SEEK_STEPS[] = { 1, 5, 10, 30, 60, 300 };
constexpr int64_t SEEK_SEND_MS = 150, SEEK_SETTLE_MS = 800, FLASH_MS = 3000;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string stepLabel(int seconds) {
    return seconds >= 60 ? std::to_string(seconds / 60) + " min" : std::to_string(seconds) + " s";
}

std::string speedLabel(double speed) {
    const bool quarter = std::fabs(speed * 10 - std::round(speed * 10)) > 0.01;
    return formatNumber(speed, quarter ? 2 : 1) + "x";
}

bool playable(const RecordingSummary& item) {
    return item.state != RecordingState::Active && !item.audioFile.empty();
}

// Dados do JSON, preenchidos pela fila.
struct Loaded {
    std::shared_ptr<EventData> events = std::make_shared<EventData>();
    double prerollS = 0;
};

class PlayerScreen : public ShellScreen {
public:
    explicit PlayerScreen(AppContext& app) : app(app), data(std::make_shared<Loaded>()) {}

    std::string menuTarget() const override { return shown; }

    std::string titleExtra() const override {
        const RecordingSummary* item = current();
        if (!item || item->sessionId.empty()) { return {}; }
        const int last = lastPart(item->sessionId);
        return last > 1 ? "Parte " + partLabel(item->part) + "/" + std::to_string(last) : std::string();
    }

    void enter(const Route& route) override {
        eventsFocus = false;
        target.reset();
        const PlayerStatus status = app.player.status();
        const bool active = status.state != PlayState::Stopped && status.state != PlayState::Error;
        // Voltando de uma tela filha (B ainda apertado): a rota pode ser antiga.
        const Button back = buttonFor(kit::controls(), Action::Back);
        const bool returning = back != Button::None && app.platform.physicalButtons()[(size_t)back];
        sync();
        if (route.metadataFile.empty() || (returning && active)) { return; }
        const RecordingSummary* item = kit::findItem(app.view, route.metadataFile);
        if (item && active && status.key == item->metadataFile) {
            follow(route.metadataFile);
            return;
        }
        open(route.metadataFile, true);
    }

    void leave() override { flushSeek(); }

    bool wantsRepeat(Action action) const override {
        return action == Action::Up || action == Action::Down || action == Action::Left || action == Action::Right;
    }

    bool handle(const ActionEvent& event) override {
        sync();
        const bool press = event.phase == Phase::Press;
        if (event.modified) {
            if (event.action == Action::Up || event.action == Action::Down) {
                if (event.phase != Phase::Release) { setZoom(event.action == Action::Up); }
                return true;
            }
            return false;
        }
        const RecordingSummary* item = current();
        if (eventsFocus) {
            if (list.handle(event, data->events->events.size(), visible)) { return true; }
            if (!press) { return false; }
            if (event.action == Action::Confirm) {
                jump((int)list.selected);
                return true;
            }
            if (event.action == Action::Back || event.action == Action::Alternate) {
                eventsFocus = false;
                return true;
            }
        }
        if (event.action == Action::Left || event.action == Action::Right) {
            const int direction = event.action == Action::Right ? 1 : -1;
            if (event.phase == Phase::Release) { flushSeek(); }
            else {
                const int factor = event.phase == Phase::Press || event.heldMs < 1500 ? 1
                    : event.heldMs < 4000 ? 3 : 6;
                seek(direction * app.settings.seekStepS * factor, event.phase == Phase::Repeat);
            }
            return true;
        }
        if (event.action == Action::Up || event.action == Action::Down) {
            if (event.phase != Phase::Release) { changeStep(event.action == Action::Up ? 1 : -1); }
            return true;
        }
        if (!press) { return false; }
        switch (event.action) {
            case Action::Confirm:
                confirm();
                return true;
            case Action::Filter:
                cycleSpeed();
                return true;
            case Action::Annotate:
                if (item) {
                    if (item->recordingId.empty()) {
                        app.toast("Sem identificador: não dá para anotar", Tone::Warn);
                    }
                    else { app.navigate({ ScreenId::Annotations, item->metadataFile, item->sessionId }); }
                }
                return true;
            case Action::Previous:
            case Action::Next:
                neighbour(event.action == Action::Next ? 1 : -1);
                return true;
            case Action::SectionPrevious:
            case Action::SectionNext: {
                const int next = stepEvent(*data->events, eventCursor, position(),
                    event.action == Action::SectionNext ? 1 : -1);
                if (next >= 0) { jump(next); }
                return true;
            }
            case Action::Alternate:
                if (!item) { return true; }
                if (kit::profile() == UiProfile::Compact) {
                    app.openOverlay(createEventsSheet(app, data->events, currentEvent(),
                        [this](int index) { jump(index); }, [this] { return position(); }));
                }
                else if (!data->events->events.empty()) {
                    eventsFocus = true;
                    // Antes do primeiro evento, o cursor vai para o proximo.
                    list.selected = (size_t)std::max(0, currentEvent());
                }
                return true;
            default:
                return false;
        }
    }

    int redrawAfterMs() const override {
        const int64_t now = nowMs();
        int next = -1;
        auto take = [&](int64_t ms) {
            if (next < 0 || ms < next) { next = (int)std::max<int64_t>(ms, 16); }
        };
        if (target) { take(sent ? 100 : sendAt - now); }
        if (flashUntil > now) { take(flashUntil - now); }
        if (kit::sticks().rightX != 0 || kit::sticks().rightY != 0) { take(100); }
        const PlayerStatus status = app.player.status();
        if (status.state == PlayState::Loading || waiting) { take(100); }
        if (status.state == PlayState::Playing && status.durationS && waveWidth > 0) {
            // Um quadro por pixel do cursor, no maximo 15 qps.
            const double ms = *status.durationS / zoom / waveWidth * 1000.0 / status.speed;
            take((int64_t)std::clamp(ms, 66.0, 1000.0));
        }
        return next;
    }

    std::vector<Hint> hints() const override {
        if (eventsFocus) {
            return { { Action::Confirm, "Ir para" }, { Action::SectionPrevious, "Marcador" },
                { Action::Back, "Voltar à onda" } };
        }
        const RecordingSummary* item = current();
        if (!item) { return { { Action::Back, "Voltar" } }; }
        std::vector<Hint> out;
        const PlayerStatus status = app.player.status();
        const bool failed = status.state == PlayState::Error && !blocked;
        if (failed) { out.push_back({ Action::Confirm, "Tentar de novo" }); }
        else if (!blocked) {
            out.push_back({ Action::Confirm, status.state == PlayState::Playing ? "Pausar" : "Tocar" });
            out.push_back({ Action::Left, "Buscar" });
            if (!data->events->events.empty()) { out.push_back({ Action::SectionPrevious, "Marcador", true }); }
        }
        if (!item->recordingId.empty()) { out.push_back({ Action::Annotate, "Anotar" }); }
        out.push_back({ Action::Alternate, "Eventos" });
        out.push_back({ Action::Back, "Voltar" });
        return out;
    }

    void draw(const Rect& area, bool) override {
        sync();
        settleSeek();
        sticks();
        const theme::Metrics& m = kit::metrics();
        const RecordingSummary* item = current();
        if (!item) {
            waveWidth = 0;
            widgets::message(area, "Nada tocando", "Escolha uma gravação na biblioteca.");
            return;
        }
        load(*item);
        const UiProfile profile = kit::profile();
        if (profile == UiProfile::Compact || kit::narrowed(area)) {
            drawMain(kit::inset(area, m.margin, m.space[0]), *item);
            return;
        }
        Rect inner = kit::inset(area, m.margin, m.space[1]);
        Rect side = inner;
        side.w = profile == UiProfile::FullHd ? 644.0f : 424.0f;
        side.x = inner.x + inner.w - side.w;
        inner.w -= side.w + m.gap;
        drawMain(inner, *item);

        Rect notes{};
        if (profile == UiProfile::FullHd) {
            notes = kit::takeBottom(side, 430);
            kit::takeBottom(side, m.gap);
        }
        const EventData& events = *data->events;
        const std::string title = "Eventos (" + std::to_string(events.events.size()) + ")";
        widgets::panel(side, title, eventsFocus);
        if (!eventsFocus) {
            // Sem foco a lista acompanha a reproducao.
            list.selected = (size_t)std::max(0, currentEvent());
            if (currentEvent() < 0) { list.first = 0; }
        }
        Rect content = kit::inset(kit::panelContent(side, title), -m.space[1], 0);
        drawEventList(content, events, list, visible, currentEvent(), eventsFocus);
        if (lastPart(item->sessionId) > 1) {
            // As partes ficam na linha do titulo, para nao roubar eventos.
            const float used = widgets::textWidth(theme::Font::Body, title) + 2 * m.gap;
            drawParts({ side.x + used, side.y + m.space[0], side.w - used - m.space[1],
                widgets::lineHeight(theme::Font::Body) + m.space[1] }, *item);
        }
        if (notes.h > 0) { drawNotes(notes, *item); }
    }

private:
    const RecordingSummary* current() const { return kit::findItem(app.view, shown); }

    int lastPart(const std::string& session) const {
        int last = 1;
        if (session.empty() || !app.view) { return last; }
        for (const RecordingSummary& item : app.view->items) {
            if (item.sessionId == session) { last = std::max(last, item.part); }
        }
        return last;
    }

    // Partes da sessao, em ordem.
    std::vector<const RecordingSummary*> siblings(const RecordingSummary& item) const {
        std::vector<const RecordingSummary*> out;
        if (item.sessionId.empty()) { return { &item }; }
        for (const RecordingSummary& other : app.view->items) {
            if (other.sessionId == item.sessionId && (playable(other) || &other == &item)) { out.push_back(&other); }
        }
        std::stable_sort(out.begin(), out.end(),
            [](const RecordingSummary* a, const RecordingSummary* b) { return partOrder(a->part) < partOrder(b->part); });
        return out;
    }

    void follow(const std::string& file) {
        if (file == shown && !blocked) { return; }
        shown = file;
        blocked = false;
        target.reset();
        eventCursor = -1;
        list = {};
    }

    // A tela acompanha o que o Player toca (emenda de partes, SELECT + A...).
    void sync() {
        const PlayerStatus status = app.player.status();
        if (waiting) {
            if (status.key == waitingId || status.state == PlayState::Error) { waiting = false; }
            else { return; }
        }
        if (blocked || status.state == PlayState::Stopped) {
            if (!shown.empty() && app.view && !current()) { shown.clear(); }
            return;
        }
        if (status.key.empty()) { return; }
        int index = -1;
        for (size_t i = 0; i < queue.size(); i++) {
            if (queue[i].file == status.key) { index = (int)i; }
        }
        if (index < 0) { return; }
        if (lastIndex >= 0 && index == lastIndex + 1) {
            const int was = queue[lastIndex].part, is = queue[index].part;
            const RecordingSummary* item = kit::findItem(app.view, queue[index].file);
            if (was > 0 && is > was + 1) {
                app.toast("Parte " + std::to_string(was + 1) + " ausente, seguindo para a " + std::to_string(is), Tone::Warn);
            }
            else if (item && is > 0) {
                app.toast("Parte " + std::to_string(is) + " de " + std::to_string(lastPart(item->sessionId)), Tone::Ok);
            }
        }
        lastIndex = index;
        follow(queue[index].file);
    }

    void open(const std::string& file, bool play) {
        const RecordingSummary* item = kit::findItem(app.view, file);
        shown = file;
        blocked = !item || !playable(*item);
        waiting = false;
        target.reset();
        eventCursor = -1;
        lastIndex = -1;
        list = {};
        if (blocked) { return; }
        std::vector<const RecordingSummary*> parts{ item };
        if (app.settings.autoPlayNextPart) { parts = siblings(*item); }
        queue.clear();
        std::vector<PlayItem> items;
        int first = 0;
        for (const RecordingSummary* part : parts) {
            if (!playable(*part)) { continue; }
            if (part == item) { first = (int)items.size(); }
            items.push_back(playItem(*part, app.view->folder));
            queue.push_back({ part->metadataFile, part->part });
        }
        waiting = true;
        waitingId = items[first].key;
        lastIndex = first;
        app.player.load(std::move(items), first, 0.0, play);
    }

    void load(const RecordingSummary& item) {
        if (item.state != RecordingState::Active) { wave.request(app, app.view->folder, item); }
        else { wave.reset(); }
        const std::string key = item.metadataFile + '/' + std::to_string(item.audioMtimeNs);
        if (key == dataKey) { return; }
        dataKey = key;
        data = std::make_shared<Loaded>();
        if (item.warnings & WarnUnreadable) { return; }
        auto result = std::make_shared<Loaded>();
        std::shared_ptr<Loaded> holder = data;
        AppContext* context = &app;
        const RecordingSummary copy = item;
        kit::postUrgent(app, "player-details", false,
            [context, result, copy](const std::atomic<bool>&) {
                RecordingDetails details;
                if (!context->catalog.loadDetails(copy, details)) { return; }
                std::vector<RecordingEvent>& events = result->events->events;
                events = std::move(details.events);
                result->events->truncated = details.eventsTruncated;
                if (details.prerollS && *details.prerollS > 0) {
                    result->prerollS = *details.prerollS;
                    RecordingEvent request;
                    request.type = "preroll_request";
                    request.positionS = result->prerollS;
                    events.push_back(request);
                }
                events.erase(std::remove_if(events.begin(), events.end(),
                    [](const RecordingEvent& e) { return !std::isfinite(e.positionS); }), events.end());
                std::stable_sort(events.begin(), events.end(), [](const RecordingEvent& a, const RecordingEvent& b) {
                    return a.positionS < b.positionS;
                });
            },
            [context, holder, result] {
                *holder = *result;
                context->requestRedraw();
            });
    }

    // Do decodificador quando e o item tocando; senao, o declarado no JSON.
    bool isLoaded() const {
        if (blocked) { return false; }
        const PlayerStatus status = app.player.status();
        for (const Queued& entry : queue) {
            if (entry.file == shown) { return entry.file == status.key; }
        }
        return false;
    }

    double duration() const {
        if (isLoaded()) {
            const Opt<double> d = app.player.status().durationS;
            if (d) { return *d; }
        }
        const RecordingSummary* item = current();
        return item && item->durationS ? *item->durationS : 0.0;
    }

    double position() const {
        if (target) { return *target; }
        return isLoaded() ? app.player.status().positionS : 0.0;
    }

    // held: repeticao de botao ou analogico preso, com limite de velocidade.
    void seek(double delta, bool held) {
        if (!isLoaded()) { return; }
        const double total = duration();
        const int64_t now = nowMs();
        double wanted = held ? heldSeekTarget(position(), delta, total, (now - stepMs) / 1000.0)
                             : std::max(0.0, position() + delta);
        if (total > 0) { wanted = std::min(wanted, total); }
        stepMs = now;
        target = wanted;
        sent = false;
        sendAt = now + SEEK_SEND_MS;
        eventCursor = -1;
    }

    void flushSeek() {
        if (target && !sent) {
            app.player.seekTo(*target);
            sent = true;
            sendAt = nowMs();
        }
    }

    // Mostra o destino ate o decodificador chegar nele.
    void settleSeek() {
        if (!target) { return; }
        const int64_t now = nowMs();
        if (!sent && now >= sendAt) { flushSeek(); }
        else if (sent && (now - sendAt > SEEK_SETTLE_MS
            || (now - sendAt > 60 && std::fabs(app.player.status().positionS - *target) < 0.6))) {
            target.reset();
        }
    }

    // Analogico direito: horizontal busca fina de 1 s; vertical, zoom.
    void sticks() {
        const kit::Sticks& s = kit::sticks();
        const int64_t now = nowMs();
        if (s.rightX == 0 && s.rightY == 0) {
            stickNext = 0;
            return;
        }
        if (now < stickNext) { return; }
        stickNext = now + 200;
        if (std::fabs(s.rightX) >= std::fabs(s.rightY)) {
            seek(s.rightX > 0 ? 1.0 : -1.0, false);
            flushSeek();
        }
        else {
            setZoom(s.rightY < 0);
            stickNext = now + 350;
        }
    }

    void setZoom(bool in) {
        zoom = in ? std::min(32, zoom * 2) : std::max(1, zoom / 2);
        app.requestRedraw();
    }

    void changeStep(int direction) {
        int index = 2;
        for (int i = 0; i < 6; i++) {
            if (SEEK_STEPS[i] == app.settings.seekStepS) { index = i; }
        }
        const int next = std::clamp(index + direction, 0, 5);
        if (next == index) { return; }
        app.settings.seekStepS = SEEK_STEPS[next];
        app.saveSettings();
    }

    void cycleSpeed() {
        const double speed = app.player.status().speed;
        const int count = (int)(sizeof(SPEEDS) / sizeof(SPEEDS[0]));
        int index = 2;
        for (int i = 0; i < count; i++) {
            if (std::fabs(SPEEDS[i] - speed) < 0.01) { index = i; }
        }
        app.player.setSpeed(SPEEDS[(index + 1) % count]);
    }

    void confirm() {
        if (blocked) {
            const RecordingSummary* item = current();
            app.toast(item && item->state == RecordingState::Active ? "Gravação em andamento no SDR++"
                                                                    : "Áudio não encontrado", Tone::Error);
            return;
        }
        const PlayState state = app.player.status().state;
        if (state == PlayState::Stopped || state == PlayState::Error || !isLoaded()) { open(shown, true); }
        else { app.player.toggle(); }
    }

    // L1 / L2: parte vizinha; no limite da sessao, a gravacao vizinha da lista.
    void neighbour(int direction) {
        const RecordingSummary* item = current();
        if (!item) { return; }
        if (direction < 0 && isLoaded() && position() > 3.0) {
            target = 0.0;
            sent = false;
            flushSeek();
            return;
        }
        const bool play = app.player.status().state != PlayState::Paused;
        const std::vector<const RecordingSummary*> parts = siblings(*item);
        const auto at = std::find(parts.begin(), parts.end(), item);
        if (at != parts.end() && (direction > 0 ? at + 1 != parts.end() : at != parts.begin())) {
            open((*(at + direction))->metadataFile, play);
            return;
        }
        const int total = (int)app.results.size();
        int index = -1;
        for (int i = 0; i < total; i++) {
            if (app.view->items[app.results[i]].metadataFile == shown) { index = i; }
        }
        for (int i = index + direction; index >= 0 && i >= 0 && i < total; i += direction) {
            const RecordingSummary& other = app.view->items[app.results[i]];
            if (playable(other) && (item->sessionId.empty() || other.sessionId != item->sessionId)) {
                open(other.metadataFile, play);
                return;
            }
        }
        app.toast(direction > 0 ? "Não há próxima gravação" : "Não há gravação anterior", Tone::Warn);
    }

    void jump(int index) {
        const std::vector<RecordingEvent>& events = data->events->events;
        if (index < 0 || index >= (int)events.size()) { return; }
        eventCursor = index;
        const RecordingEvent& event = events[index];
        if (isLoaded()) {
            target = eventLanding(event);
            sent = false;
            flushSeek();
        }
        const std::string detail = playerEventDetail(event);
        flash = formatDuration(std::max(0.0, event.positionS)) + "  " + playerEventTitle(event)
            + (detail.empty() ? "" : " \xC2\xB7 " + detail);
        flashType = event.type;
        flashUntil = nowMs() + FLASH_MS;
        app.requestRedraw();
    }

    // Ultimo evento ja alcancado (ou o do ultimo salto).
    int currentEvent() const {
        const std::vector<RecordingEvent>& events = data->events->events;
        const double at = position();
        if (eventCursor >= 0 && eventCursor < (int)events.size()) {
            const double since = at - eventLanding(events[eventCursor]);
            if (since > -0.5 && since < 2.0) { return eventCursor; }
        }
        int found = -1;
        for (size_t i = 0; i < events.size(); i++) {
            if (events[i].positionS <= at + 0.25) { found = (int)i; }
        }
        return found;
    }

    std::string metaLine(const RecordingSummary& item) const {
        std::string out;
        auto add = [&](const std::string& value) {
            if (!value.empty()) { out += (out.empty() ? "" : " \xC2\xB7 ") + value; }
        };
        if (item.mode) { add(*item.mode); }
        add(item.band ? bandName(*item.band) : std::string("Fora de faixa"));
        if (item.startUtcMs) {
            add(formatDate(*item.startUtcMs, item.utcOffsetMinutes) + " "
                + formatTime(*item.startUtcMs, item.utcOffsetMinutes));
        }
        add(item.format == AudioFormat::Wav ? "WAV" : item.format == AudioFormat::Mp3 ? "MP3"
            : item.format == AudioFormat::Flac ? "FLAC" : "");
        return out;
    }

    void drawMain(Rect area, const RecordingSummary& item) {
        const theme::Metrics& m = kit::metrics();
        const UiProfile profile = kit::profile();
        const bool compact = profile == UiProfile::Compact;
        const bool fullHd = profile == UiProfile::FullHd;
        const auto align = compact ? widgets::Align::Center : widgets::Align::Left;
        const float heroH = m.font[(int)theme::Font::FreqHero] * (compact ? 1.25f : 1.35f);
        const float bodyH = widgets::lineHeight(theme::Font::Body) + m.space[0];
        const float metaH = widgets::lineHeight(theme::Font::Meta) + m.space[0];
        const Opt<Annotation> notes = app.annotations.get(item.recordingId);
        const EffectiveStation station = effectiveStation(item, notes ? &*notes : nullptr);

        kit::frequency(kit::takeTop(area, std::floor(heroH)), item.frequencyHz, true, align);

        // Emissora e avaliacao.
        Rect line = kit::takeTop(area, bodyH);
        const Opt<int> rating = notes ? notes->rating : Opt<int>();
        const float starsW = rating ? starsWidth() : 0;
        if (rating) { widgets::stars({ line.x + line.w - starsW, line.y, starsW, line.h }, rating); }
        line.w -= starsW ? starsW + m.gap : 0;
        if (station.origin == StationOrigin::User) {
            kit::userDot(line.x, line.y + line.h / 2);
            line.x += m.space[3];
            line.w -= m.space[3];
        }
        widgets::text(line, theme::Font::Body, station.name.empty() ? theme::TEXT_MUTED : theme::TEXT,
            station.name.empty() ? "Sem emissora" : station.name);

        // Dados da gravacao; o rotulo do evento os substitui por 3 s apos um salto.
        line = kit::takeTop(area, metaH);
        if (flashUntil > nowMs()) {
            const float icon = m.font[(int)theme::Font::Meta] * 0.7f;
            drawEventMarker(line.x + icon / 2, line.y + line.h / 2, icon, flashType);
            line.x += icon + m.space[1];
            line.w -= icon + m.space[1];
            widgets::text(line, theme::Font::Meta, theme::TEXT, flash);
        }
        else {
            widgets::text(line, theme::Font::Meta, theme::TEXT_MUTED, metaLine(item));
        }

        if (item.state == RecordingState::Incomplete) {
            const Rect banner = kit::takeTop(area, metaH + m.space[0]);
            const float used = widgets::chip(banner.x, banner.y + (banner.h - m.chip) / 2, "INCOMPLETA",
                widgets::Chip::Warning);
            widgets::text({ banner.x + used + m.space[2], banner.y, banner.w - used - m.space[2], banner.h },
                theme::Font::Meta, theme::WARN,
                item.finalizationReason ? reasonLabel(*item.finalizationReason) : std::string("Não informado"));
        }
        kit::takeTop(area, m.space[1]);

        const Rect status = kit::takeBottom(area, metaH + m.space[1]);
        const Rect times = kit::takeBottom(area, widgets::lineHeight(theme::Font::Title) + m.space[1]);
        const PlayerStatus player = app.player.status();
        const bool loaded = isLoaded();
        const bool failed = !blocked && player.state == PlayState::Error;

        const float maxWave = fullHd ? 400.0f : profile == UiProfile::Wide ? 280.0f : 160.0f;
        const float laneH = fullHd ? 44.0f : profile == UiProfile::Wide ? 32.0f : 24.0f;
        const float waveH = std::min(maxWave, area.h - laneH);
        // Sobra vertical dividida, para o bloco nao colar no topo.
        kit::takeTop(area, std::floor((area.h - waveH - laneH) / 2));
        const Rect waveRect = kit::takeTop(area, waveH);
        const Rect lane = kit::takeTop(area, laneH);
        waveWidth = waveRect.w;

        const Rect problem{ waveRect.x, waveRect.y, waveRect.w, waveRect.h + lane.h + times.h };
        if (blocked && item.state == RecordingState::Active) {
            widgets::fill(problem, theme::BG_ROW, m.radiusMd);
            widgets::message(problem, "Gravação em andamento", "O SDR++ ainda está gravando este arquivo.");
            return;
        }
        if (blocked) {
            widgets::fill(problem, theme::BG_ROW, m.radiusMd);
            widgets::message(problem, "Áudio não encontrado", "Detalhes e anotações continuam disponíveis.");
            return;
        }
        if (failed) {
            const bool output = player.error.find("saída") != std::string::npos
                || player.error.find("Áudio indisponível") != std::string::npos;
            widgets::fill(problem, theme::BG_ROW, m.radiusMd);
            widgets::message(problem, output ? "Sem saída de áudio" : "Não foi possível tocar",
                output ? "Feche outros aplicativos de áudio." : player.error);
            return;
        }

        WaveParams params;
        if (target) { params.cursorLabel = formatDuration(std::floor(*target)); }
        params.durationS = duration();
        params.positionS = position();
        params.cursor = loaded;
        params.zoom = zoom;
        params.prerollS = data->prerollS;
        params.events = &data->events->events;
        wave.draw(waveRect, lane, params);

        const double total = params.durationS, at = params.positionS;
        widgets::text(times, theme::Font::Title, theme::TEXT, formatDuration(std::floor(at)));
        if (total > 0) {
            widgets::text(times, theme::Font::Title, theme::TEXT_MUTED,
                "-" + formatDuration(std::floor(std::max(0.0, total - at))), widgets::Align::Right);
        }
        if (zoom > 1) {
            widgets::text(times, theme::Font::Meta, theme::ACCENT, "Zoom " + std::to_string(zoom) + "x",
                widgets::Align::Center);
        }

        drawStatus(status, player, total);
    }

    // Estado, passo e velocidade com o botao que os muda, e a duracao total.
    void drawStatus(const Rect& status, const PlayerStatus& player, double total) {
        const theme::Metrics& m = kit::metrics();
        const float icon = std::floor(m.font[(int)theme::Font::Meta] * 0.8f);
        const Rect mark{ status.x, status.y + (status.h - icon) / 2, icon, icon };
        const bool playing = player.state == PlayState::Playing;
        const bool ended = player.state == PlayState::Ended;
        if (playing) { kit::playIcon(mark, theme::ACCENT); }
        else if (ended) { widgets::fill(mark, theme::ACCENT); }
        else { kit::pauseIcon(mark, theme::ACCENT); }
        const std::string word = playing ? "Tocando" : player.state == PlayState::Loading ? "Abrindo…"
            : ended ? "Fim" : "Pausado";
        const std::string step = "Passo " + stepLabel(app.settings.seekStepS);
        const std::string speed = "Velocidade " + speedLabel(player.speed);
        const std::string length = total > 0 ? "Total " + formatDuration(total) : std::string("Total não informado");
        const Button filter = buttonFor(kit::controls(), Action::Filter);
        const float inside = m.space[0], arrows = kit::arrowsWidth(), key = kit::keyWidth(filter);
        const float widths[4] = { icon + m.space[1] + widgets::textWidth(theme::Font::Meta, word),
            arrows + inside + widgets::textWidth(theme::Font::Meta, step),
            key + inside + widgets::textWidth(theme::Font::Meta, speed),
            widgets::textWidth(theme::Font::Meta, length) };
        const float gap = std::max(m.space[1], (status.w - widths[0] - widths[1] - widths[2] - widths[3]) / 3);
        float x = status.x;
        widgets::text({ x + icon + m.space[1], status.y, widths[0], status.h }, theme::Font::Meta, theme::TEXT, word);
        x += widths[0] + gap;
        kit::arrowsGlyph({ x, status.y, arrows, status.h }, false);
        widgets::text({ x + arrows + inside, status.y, widths[1], status.h }, theme::Font::Meta, theme::TEXT_MUTED, step);
        x += widths[1] + gap;
        widgets::keyGlyph({ x, status.y, key, status.h }, filter, kit::deviceProfile());
        widgets::text({ x + key + inside, status.y, widths[2], status.h }, theme::Font::Meta,
            std::fabs(player.speed - 1.0) < 0.01 ? theme::TEXT_MUTED : theme::ACCENT, speed);
        widgets::text({ status.x, status.y, status.w, status.h }, theme::Font::Meta, theme::TEXT_MUTED, length,
            widgets::Align::Right);
    }

    void drawParts(const Rect& rect, const RecordingSummary& item) {
        const theme::Metrics& m = kit::metrics();
        const std::vector<const RecordingSummary*> parts = siblings(item);
        const float y = rect.y + (rect.h - m.chip) / 2;
        // Alinhado a direita; "Partes" so se couber.
        const int count = lastPart(item.sessionId);
        const float chips = count * (m.chip + m.space[0]) - m.space[0];
        const float label = widgets::textWidth(theme::Font::Meta, "Partes") + m.space[2];
        float x = std::max(rect.x, rect.x + rect.w - chips);
        if (x - label >= rect.x) {
            widgets::text({ x - label, y, label, m.chip }, theme::Font::Meta, theme::TEXT_MUTED, "Partes");
        }
        int expected = 1;
        for (const RecordingSummary* part : parts) {
            // Lacuna conhecida: quadro vazio.
            for (; expected < part->part && x + m.chip <= rect.x + rect.w + 1; expected++) {
                const Rect ghost{ x, y, m.chip, m.chip };
                kit::stroke(ghost, theme::LINE, m.radiusSm, 1.0f);
                widgets::text(ghost, theme::Font::Meta, theme::WAVE_IDLE, "–", widgets::Align::Center);
                x += m.chip + m.space[0];
            }
            expected = part->part + 1;
            if (x + m.chip > rect.x + rect.w + 1) { break; }
            const bool now = part == &item;
            const Rect box{ x, y, m.chip, m.chip };
            widgets::fill(box, now ? theme::ACCENT : theme::BG_RAISED, m.radiusSm);
            widgets::text(box, theme::Font::Meta, now ? theme::ACCENT_INK : theme::TEXT, partLabel(part->part),
                widgets::Align::Center);
            x += m.chip + m.space[0];
        }
    }

    // FullHd: anotacoes em leitura; Y edita.
    void drawNotes(const Rect& rect, const RecordingSummary& item) {
        const theme::Metrics& m = kit::metrics();
        widgets::panel(rect, "Anotações", false);
        Rect inner = kit::panelContent(rect, "Anotações");
        const Opt<Annotation> notes = app.annotations.get(item.recordingId);
        if (!notes || notes->empty()) {
            const Rect line = kit::takeTop(inner, widgets::lineHeight(theme::Font::Meta) + m.space[0]);
            const float used = widgets::text(line, theme::Font::Meta, theme::TEXT_MUTED, "Sem anotações.");
            const Button button = buttonFor(kit::controls(), Action::Annotate);
            const float key = kit::keyWidth(button), x = line.x + used + m.space[2];
            widgets::keyGlyph({ x, line.y, key, line.h }, button, kit::deviceProfile());
            widgets::text({ x + key + m.space[0], line.y, line.x + line.w - x - key, line.h }, theme::Font::Meta,
                theme::TEXT_MUTED, "Anotar");
            return;
        }
        const float line = widgets::lineHeight(theme::Font::Meta) + m.space[0];
        auto row = [&](const std::string& label, const std::string& value) {
            if (value.empty() || inner.h < line) { return; }
            const Rect r = kit::takeTop(inner, line);
            widgets::text({ r.x, r.y, r.w * 0.3f, r.h }, theme::Font::Meta, theme::TEXT_MUTED, label);
            widgets::text({ r.x + r.w * 0.3f, r.y, r.w * 0.7f, r.h }, theme::Font::Meta, theme::TEXT, value);
        };
        row("Avaliação", notes->rating ? std::to_string(*notes->rating) + " de 5" : std::string());
        row("Emissora", notes->station.value_or(""));
        const std::string country = notes->country.value_or(""), language = notes->language.value_or("");
        row(country.empty() ? "Idioma" : language.empty() ? "País" : "Origem",
            country + (country.empty() || language.empty() ? "" : " · ") + language);
        row("SINPO", hasSinpo(notes->sinpo) ? sinpoText(notes->sinpo) : std::string());
        row("Etiquetas", joinTags(notes->tags));
        if (notes->comments && inner.h >= widgets::lineHeight(theme::Font::Meta)) {
            kit::paragraph(inner, theme::Font::Meta, theme::TEXT, *notes->comments,
                std::min(3, (int)(inner.h / widgets::lineHeight(theme::Font::Meta))));
        }
    }

    struct Queued {
        std::string file;           // tambem a chave no Player
        int part = 1;
    };

    AppContext& app;
    std::string shown;              // metadataFile na tela
    bool blocked = false;           // item sem reproducao: nao segue o Player
    std::vector<Queued> queue;      // o que foi entregue ao Player
    bool waiting = false;           // load() ainda nao executado
    std::string waitingId;
    int lastIndex = -1;

    std::string dataKey;
    std::shared_ptr<Loaded> data;
    WaveView wave;
    float waveWidth = 0;
    int zoom = 1;

    Opt<double> target;             // destino da busca em curso
    bool sent = false;
    int64_t sendAt = 0, stickNext = 0, stepMs = 0;

    widgets::ListState list;
    size_t visible = 1;
    bool eventsFocus = false;
    int eventCursor = -1;
    std::string flash, flashType;
    int64_t flashUntil = 0;
};

}

std::unique_ptr<IScreen> createPlayerScreen(AppContext& app) { return std::make_unique<PlayerScreen>(app); }

}
