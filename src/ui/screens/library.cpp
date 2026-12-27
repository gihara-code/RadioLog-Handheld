#include "core/format.h"
#include "ui/screens/shared.h"
#include "ui/screens/settings_parts.h"
#include <chrono>
#include <ctime>
#include <unordered_set>

#include <algorithm>
#include <cmath>

// Biblioteca (Gravacoes) e as pecas de lista compartilhadas com Sessoes.

namespace radiolog {

namespace screens {

std::string countText(size_t value) {
    std::string out = std::to_string(value);
    for (int i = (int)out.size() - 3; i > 0; i -= 3) { out.insert((size_t)i, "."); }
    return out;
}

std::string countLine(const AppContext& app, const std::string& count) {
    size_t problems = 0;
    if (app.view) {
        for (const RecordingSummary& item : app.view->items) {
            if (item.warnings & ~(uint32_t)WarnActiveStale) { problems++; }
        }
    }
    return problems ? count + " · " + countText(problems) + " com problema" : count;
}

size_t firstPlayable(const AppContext& app) {
    for (size_t i = 0; app.view && i < app.results.size(); i++) {
        if (playable(app.view->items[app.results[i]])) { return i; }
    }
    return 0;
}

// Sessao com mais de uma parte no catalogo (calculado uma vez por versao).
static bool multiPart(const AppContext& app, const RecordingSummary& item) {
    static CatalogPtr seen;
    static std::unordered_set<std::string> several;
    if (seen != app.view) {
        seen = app.view;
        several.clear();
        std::unordered_set<std::string> once;
        for (size_t i = 0; seen && i < seen->items.size(); i++) {
            const std::string& id = seen->items[i].sessionId;
            if (!id.empty() && !once.insert(id).second) { several.insert(id); }
        }
    }
    return item.part > 1 || several.count(item.sessionId) > 0;
}

float starsWidth() {
    // Mesma conta de widgets::stars, para nao cortar a quinta.
    const theme::Metrics& m = kit::metrics();
    return 5 * std::floor(m.font[(int)theme::Font::Meta] * 0.78f + 0.5f) + 2 * m.space[0] + 1;
}

std::string whenText(const RecordingSummary& item) {
    if (!item.startUtcMs) { return {}; }
    return formatDate(*item.startUtcMs, item.utcOffsetMinutes) + " "
        + formatTime(*item.startUtcMs, item.utcOffsetMinutes);
}

bool playable(const RecordingSummary& item) {
    return item.state != RecordingState::Active && !item.audioFile.empty() && !(item.warnings & WarnAudioMissing);
}

bool openPlayer(AppContext& app, const RecordingSummary& item) {
    if (item.state == RecordingState::Active) {
        app.toast("Gravação em andamento no SDR++: ainda não dá para tocar", Tone::Warn);
        return false;
    }
    if (!playable(item)) {
        app.toast("Áudio não encontrado", Tone::Error);
        return false;
    }
    app.navigate({ ScreenId::Player, item.metadataFile, item.sessionId });
    return true;
}

void openAnnotations(AppContext& app, const RecordingSummary& item) {
    if (item.recordingId.empty()) {
        app.toast("Sem identificador no arquivo de dados: não dá para anotar", Tone::Warn);
        return;
    }
    app.navigate({ ScreenId::Annotations, item.metadataFile, item.sessionId });
}

void openFilters(AppContext& app) { app.navigate({ ScreenId::Filters, "", "" }); }

namespace {

constexpr auto UNDO_WINDOW = std::chrono::milliseconds(2500);  // o tempo do aviso
Opt<Query> clearedQuery;
std::chrono::steady_clock::time_point clearedAt;

}

std::string listWhen(const RecordingSummary& item) {
    std::string out = whenText(item);
    const std::string now = formatDate((int64_t)std::time(nullptr) * 1000, item.utcOffsetMinutes);
    // "26/12/26 11:40" -> "26/12 11:40" no ano corrente.
    if (out.size() > 8 && now.size() == 8 && out.compare(6, 2, now, 6, 2) == 0) { out.erase(5, 3); }
    return out;
}

bool undoClear(AppContext& app, const ActionEvent& event) {
    if (event.phase != Phase::Press || !clearedQuery) { return false; }
    const bool wanted = event.action == Action::Filter && !event.modified && !app.query.hasFilters()
        && std::chrono::steady_clock::now() - clearedAt < UNDO_WINDOW;
    if (wanted) {
        app.query = *clearedQuery;
        app.queryChanged();
        app.toast("Filtros restaurados", Tone::Ok);
    }
    clearedQuery.reset();           // qualquer outro botao encerra a chance
    return wanted;
}

void clearFilters(AppContext& app, const Query* undoTo) {
    clearedQuery = undoTo ? *undoTo : app.query;
    clearedAt = std::chrono::steady_clock::now();
    Query next;
    next.sort = app.query.sort;
    next.descending = app.query.descending;
    app.query = next;
    app.queryChanged();
    app.toast("Filtros limpos · " + std::string(buttonLabel(buttonFor(kit::controls(), Action::Filter))) + " desfaz",
        Tone::Ok);
}

std::string stateChip(const RecordingSummary& item, widgets::Chip& kind) {
    if (item.state == RecordingState::Active) {
        kind = widgets::Chip::Recording;
        return "GRAVANDO";
    }
    if (item.warnings & WarnUnreadable) {
        kind = widgets::Chip::Error;
        return "SEM DADOS";
    }
    if (item.warnings & WarnAudioMissing) {
        kind = widgets::Chip::Error;
        return "SEM ÁUDIO";
    }
    if (item.state == RecordingState::Incomplete) {
        kind = widgets::Chip::Warning;
        return "INCOMPLETA";
    }
    return {};
}

void recordingRow(AppContext& app, const Rect& rect, const RecordingSummary& item, bool selected, bool focused,
    int part) {
    const theme::Metrics& m = kit::metrics();
    const UiProfile profile = kit::profile();
    const bool wide = profile == UiProfile::Wide, full = profile == UiProfile::FullHd;
    const float freqColumn = full ? 250 : wide ? 184 : 156;
    const float modeColumn = full ? 90 : wide ? 62 : 52;
    const float timeColumn = full ? 126 : wide ? 92 : 70;
    const float gap = m.space[1];

    widgets::row(rect, selected, focused);
    if (item.state == RecordingState::Active && !focused) {
        widgets::fill({ rect.x, rect.y, m.focusBar, rect.h }, theme::REC, m.radiusSm);
    }
    const uint32_t muted = focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED;
    Rect inner = kit::inset(rect, m.space[2], full ? 6 : 2);
    Rect top = kit::takeTop(inner, std::floor(inner.h * 0.55f));
    const Rect bottom = inner;

    Opt<Annotation> notes;
    if (!item.recordingId.empty()) { notes = app.annotations.get(item.recordingId); }

    const PlayerStatus status = app.player.status();
    float x = top.x;
    if (status.state != PlayState::Stopped && status.key == item.metadataFile) {
        const float size = std::floor(m.font[(int)theme::Font::Meta] * 0.7f);
        const Rect icon{ x, top.y + (top.h - size) / 2, size, size };
        if (status.state == PlayState::Paused) { kit::pauseIcon(icon, theme::ACCENT); }
        else { kit::playIcon(icon, theme::ACCENT); }
        x += size + m.space[0];
    }
    kit::frequency({ x, top.y, top.x + freqColumn - x, top.h }, item.frequencyHz, false, widgets::Align::Left);
    x = top.x + freqColumn + gap;
    widgets::text({ x, top.y, modeColumn, top.h }, theme::Font::Meta, muted, item.mode.value_or("—"));
    x += modeColumn + gap;

    const float right = top.x + top.w;
    const float stationWidth = right - timeColumn - gap - x;
    const EffectiveStation station = effectiveStation(item, notes ? &*notes : nullptr);
    const bool user = station.origin == StationOrigin::User;
    std::string name = station.name.empty() ? "Sem emissora" : station.name;
    if (item.warnings & WarnUnreadable) { name = item.metadataFile; }
    const float used = widgets::text({ x, top.y, stationWidth - (user ? 3 * m.space[1] : 0), top.h },
        theme::Font::Body, station.name.empty() ? muted : theme::TEXT, name);
    if (user) { kit::userDot(x + used + m.space[1], top.y + top.h / 2); }
    if (item.durationS) {
        widgets::text({ right - timeColumn, top.y, timeColumn, top.h }, theme::Font::Meta, theme::TEXT,
            formatDuration(*item.durationS) + (item.state == RecordingState::Active ? "+" : ""),
            widgets::Align::Right);
    }

    widgets::Chip kind = widgets::Chip::Neutral;
    const std::string chip = stateChip(item, kind);
    float limit = right;
    if (!chip.empty()) {
        const float width = kit::chipWidth(chip, kind);
        limit = right - width - gap;
        widgets::chip(right - width, bottom.y + std::floor((bottom.h - m.chip) / 2), chip, kind);
    }

    // Linha 2: data alinhada com a frequencia; o resto segue as colunas.
    std::string when = listWhen(item);
    if (when.empty()) { when = "Sem data"; }
    if (part > 0) { when = "Parte " + std::to_string(part) + " · " + when; }
    x = bottom.x;
    float textWidth = widgets::textWidth(theme::Font::Meta, when);
    widgets::text({ x, bottom.y, std::min(textWidth + 1, limit - x), bottom.h }, theme::Font::Meta, muted, when);
    x = std::max(bottom.x + freqColumn + gap, x + textWidth + 2 * gap);

    const float stars = notes && notes->rating ? starsWidth() : 0;
    const std::string band = item.warnings & WarnUnreadable ? std::string() : bandLabel(item.band.value_or(""));
    static const char* FORMATS[] = { "", "WAV", "MP3", "FLAC" };
    std::string format = FORMATS[(int)item.format];
    // Parte de uma sessao: o numero vale mais que banda e formato. O total nao
    // e registrado, entao nao aparece.
    if (part == 0 && item.part > 0 && multiPart(app, item)) {
        const std::string label = "Parte " + std::to_string(item.part);
        const float width = widgets::textWidth(theme::Font::Meta, label);
        if (x + width <= limit) {
            widgets::text({ x, bottom.y, width + 1, bottom.h }, theme::Font::Meta,
                focused ? theme::TEXT_ON_FOCUS : theme::TEXT, label);
            x += width + 2 * gap;
        }
        format.clear();
    }
    const float bandWidth = band.empty() ? 0 : widgets::textWidth(theme::Font::Meta, band);
    const float formatWidth = format.empty() ? 0 : widgets::textWidth(theme::Font::Meta, format);
    // Faltando espaco, sai primeiro o formato, depois a banda.
    const float room = limit - x - (stars > 0 ? stars + gap : 0);
    const bool showBand = bandWidth > 0 && bandWidth <= room;
    if (showBand) {
        widgets::text({ x, bottom.y, bandWidth + 1, bottom.h }, theme::Font::Meta, muted, band);
        x += bandWidth + 2 * gap;
    }
    if (stars > 0 && x + stars <= limit) {
        widgets::stars({ x, bottom.y, stars, bottom.h }, notes->rating);
        x += stars + 2 * gap;
    }
    if (formatWidth > 0 && (showBand || bandWidth == 0) && x + formatWidth <= limit) {
        widgets::text({ x, bottom.y, formatWidth + 1, bottom.h }, theme::Font::Meta, muted, format);
    }
}

Blank blankState(const AppContext& app) {
    if (!app.view) { return Blank::Indexing; }
    if (!app.view->folderAvailable && app.view->items.empty()) { return Blank::NoFolder; }
    if (app.view->items.empty()) { return app.view->complete ? Blank::Empty : Blank::Indexing; }
    if (app.results.empty()) { return Blank::NoMatch; }
    return Blank::None;
}

void drawBlank(const AppContext& app, Blank state, const Rect& area) {
    switch (state) {
        case Blank::Indexing:
            widgets::message(area, "Indexando a biblioteca…", "As gravações aparecem assim que forem lidas.",
                widgets::Icon::Folder);
            break;
        case Blank::NoFolder:
            widgets::message(area, "Pasta não encontrada",
                app.settings.recordingsFolder + "\nO cartão está inserido?", widgets::Icon::Warn);
            break;
        case Blank::Empty:
            widgets::message(area, "Nenhuma gravação aqui", "Grave no SDR++ Handheld ou escolha outra pasta.",
                widgets::Icon::Folder);
            break;
        case Blank::NoMatch:
            widgets::message(area, "Nada com estes filtros", filterSummary(app.query), widgets::Icon::Funnel);
            break;
        case Blank::None:
            break;
    }
}

bool handleBlank(AppContext& app, Blank state, const ActionEvent& event) {
    if (state == Blank::None || event.phase != Phase::Press || event.modified) { return false; }
    if (event.action == Action::Confirm && state == Blank::NoFolder) {
        app.requestScan();
        app.toast("Procurando a pasta…", Tone::Ok);
        return true;
    }
    if ((event.action == Action::Confirm && state == Blank::Empty)
        || (event.action == Action::Filter && state == Blank::NoFolder)) {
        app.openOverlay(createFolderPicker(app));
        return true;
    }
    if (event.action == Action::Filter && state == Blank::NoMatch) {
        openFilters(app);
        return true;
    }
    return false;
}

std::vector<Hint> blankHints(Blank state) {
    switch (state) {
        case Blank::NoFolder:
            return { { Action::Confirm, "Tentar de novo" }, { Action::Filter, "Escolher pasta" },
                { Action::Menu, "Menu" } };
        case Blank::Empty:
            return { { Action::Confirm, "Escolher pasta" }, { Action::Menu, "Menu" } };
        case Blank::NoMatch:
            return { { Action::Filter, "Filtros" }, { Action::Back, "Limpar" }, { Action::Menu, "Menu" } };
        default:
            return { { Action::Menu, "Menu" } };
    }
}

void summaryLine(const AppContext& app, const Rect& rect, const std::string& text) {
    const theme::Metrics& m = kit::metrics();
    Rect row = rect;
    if (app.view && !app.view->complete) {
        const std::string indexing = "Indexando · " + countText(app.view->items.size());
        const float width = widgets::textWidth(theme::Font::Meta, indexing);
        widgets::text({ row.x + row.w - width, row.y, width + 1, row.h }, theme::Font::Meta, theme::ACCENT, indexing);
        row.w -= width + m.gap;
    }
    widgets::text(row, theme::Font::Meta, app.query.hasFilters() ? theme::ACCENT : theme::TEXT_MUTED, text);
}

std::string groupKey(const AppContext& app, const RecordingSummary& item) {
    switch (app.query.sort) {
        case SortKey::Date:
            return item.startUtcMs ? formatDate(*item.startUtcMs, item.utcOffsetMinutes) : "";
        case SortKey::Frequency:
            return item.frequencyHz ? std::to_string((long long)(*item.frequencyHz / 1e6)) : "";
        case SortKey::Band: return item.band.value_or("");
        case SortKey::Mode: return item.mode.value_or("");
        case SortKey::Station: {
            Opt<Annotation> notes;
            if (!item.recordingId.empty()) { notes = app.annotations.get(item.recordingId); }
            return foldText(effectiveStation(item, notes ? &*notes : nullptr).name).substr(0, 1);
        }
        case SortKey::Duration:
            return item.durationS ? std::to_string((int)(std::log2(std::max(1.0, *item.durationS / 60.0)))) : "";
        case SortKey::Rating: {
            Opt<Annotation> notes;
            if (!item.recordingId.empty()) { notes = app.annotations.get(item.recordingId); }
            return notes && notes->rating ? std::to_string(*notes->rating) : "";
        }
        case SortKey::State: return std::to_string((int)item.state);
    }
    return {};
}

}

namespace {

using namespace screens;

constexpr int PANE_DELAY_MS = 150;

class LibraryScreen : public ShellScreen {
public:
    explicit LibraryScreen(AppContext& app) : app(app), pane(app, "details-pane") {}

    void enter(const Route&) override { zone = 0; }

    std::string menuTarget() const override {
        const RecordingSummary* item = current();
        return item ? item->metadataFile : std::string();
    }

    bool handle(const ActionEvent& event) override {
        if (undoClear(app, event)) { return true; }
        const Blank state = blankState(app);
        const bool press = event.phase == Phase::Press && !event.modified;
        if (press && event.action == Action::Back && zone == 0) {
            if (app.query.hasFilters()) { clearFilters(app); }
            return true;
        }
        if (state != Blank::None) {
            zone = 0;
            return handleBlank(app, state, event);
        }
        sync();
        if (kit::profile() == UiProfile::Compact) { zone = 0; }
        if (zone > 0) { return handlePane(event); }

        if (list.handle(event, app.results.size(), visible)) {
            remember();
            return true;
        }
        if (event.modified || event.phase == Phase::Release) { return false; }
        if (event.action == Action::SectionPrevious || event.action == Action::SectionNext) {
            jumpGroup(event.action == Action::SectionNext);
            return true;
        }
        if (!press) { return false; }
        const RecordingSummary* item = current();
        if (!item) { return false; }
        switch (event.action) {
            case Action::Confirm:
                // Sem audio para tocar (ou ainda gravando), A abre os detalhes.
                if (playable(*item)) { openPlayer(app, *item); }
                else { app.navigate({ ScreenId::Details, item->metadataFile, item->sessionId }); }
                return true;
            case Action::Annotate: openAnnotations(app, *item); return true;
            case Action::Filter: openFilters(app); return true;
            case Action::Right:
                if (kit::profile() == UiProfile::Compact) {
                    app.navigate({ ScreenId::Details, item->metadataFile, item->sessionId });
                }
                else {
                    zone = 1;
                    pane.show(item->metadataFile, 0);
                }
                return true;
            default: return false;
        }
    }

    void draw(const Rect& area, bool focused) override {
        const theme::Metrics& m = kit::metrics();
        const Blank state = blankState(app);
        if (state != Blank::None) {
            drawBlank(app, state, area);
            return;
        }
        sync();
        const UiProfile profile = kit::profile();
        Rect listArea = kit::inset(area, m.margin, 0);
        Rect detail{};
        if (profile != UiProfile::Compact && !kit::narrowed(area)) {
            const float width = profile == UiProfile::FullHd ? std::floor(area.w * 808 / 1920)
                                                             : std::floor(std::min(552.0f, area.w * 0.432f));
            detail = { area.x + area.w - m.margin - width, area.y, width, area.h };
            listArea.w = detail.x - m.gap - listArea.x;
        }
        drawList(listArea, focused && (zone == 0 || profile == UiProfile::Compact));

        const RecordingSummary* item = current();
        if (detail.w <= 0 || !item) { return; }
        pane.show(item->metadataFile, zone > 0 ? 0 : PANE_DELAY_MS);
        pane.refresh();
        detail.y += m.space[1];
        detail.h -= 2 * m.space[1];
        drawDetail(detail, *item, focused && zone == 1);
    }

    std::vector<Hint> hints() const override {
        const Blank state = blankState(app);
        if (state != Blank::None) { return blankHints(state); }
        if (zone == 1) {
            const bool events = eventsBelow() && !pane.empty(Section::Events);
            std::vector<Hint> out;
            out.push_back({ Action::Confirm, events || section == Section::Events ? "Tocar daqui"
                : section == Section::Session ? "Ver parte" : "Abrir" });
            out.push_back({ Action::Up, events ? "Evento" : "Rolar" });
            out.push_back({ Action::SectionPrevious, "Seção" });
            out.push_back({ Action::Back, "Lista" });
            return out;
        }
        std::vector<Hint> out;
        const RecordingSummary* item = current();
        const bool plays = item && playable(*item);
        out.push_back({ Action::Confirm, plays ? "Tocar" : "Detalhes" });
        out.push_back({ Action::Filter, "Filtrar" });
        if (item && !item->recordingId.empty()) { out.push_back({ Action::Annotate, "Anotar" }); }
        if (plays) { out.push_back({ Action::Right, "Detalhes" }); }
        out.push_back({ Action::Menu, "Menu" });
        return out;
    }

    int redrawAfterMs() const override {
        return kit::profile() == UiProfile::Compact ? -1 : pane.redrawAfterMs();
    }

private:
    const RecordingSummary* current() const {
        if (!app.view || app.results.empty()) { return nullptr; }
        const size_t at = app.results[std::min(list.selected, app.results.size() - 1)];
        return at < app.view->items.size() ? &app.view->items[at] : nullptr;
    }

    // Depois de reordenar, filtrar ou indexar, o foco volta ao mesmo arquivo na
    // mesma altura da tela; se ele sumiu, fica o vizinho de mesmo indice.
    void sync() {
        list.clamp(app.results.size(), visible);
        const RecordingSummary* item = current();
        if (!item) { return; }
        if (!touched) {
            // Ao abrir: a primeira que toca, com a ativa ainda visivel no topo.
            list.first = 0;
            list.selected = firstPlayable(app);
            list.clamp(app.results.size(), visible);
            return;
        }
        if (item->metadataFile == focusFile) { return; }
        const size_t offset = list.selected >= list.first ? list.selected - list.first : 0;
        for (size_t i = 0; i < app.results.size(); i++) {
            if (app.view->items[app.results[i]].metadataFile == focusFile) {
                list.selected = i;
                list.first = i >= offset ? i - offset : 0;
                list.clamp(app.results.size(), visible);
                return;
            }
        }
        focusFile = item->metadataFile;
    }

    void remember() {
        touched = true;
        if (const RecordingSummary* item = current()) { focusFile = item->metadataFile; }
        cursor = {};
        events = {};
    }

    void jumpGroup(bool forward) {
        const size_t total = app.results.size();
        auto key = [&](size_t i) { return groupKey(app, app.view->items[app.results[i]]); };
        size_t at = std::min(list.selected, total - 1);
        if (forward) {
            const std::string here = key(at);
            while (at + 1 < total && key(at) == here) { at++; }
        }
        else {
            // Inicio do grupo atual; se ja esta nele, inicio do anterior.
            if (at > 0 && key(at - 1) != key(at)) { at--; }
            const std::string here = key(at);
            while (at > 0 && key(at - 1) == here) { at--; }
        }
        list.selected = at;
        list.clamp(total, visible);
        remember();
    }

    // Full HD: o resumo deixa lugar para os eventos logo abaixo.
    bool eventsBelow() const { return kit::profile() == UiProfile::FullHd && section == Section::Summary; }

    bool handlePane(const ActionEvent& event) {
        const bool press = event.phase == Phase::Press && !event.modified;
        const Section shown = eventsBelow() ? Section::Events : section;
        DetailsView::Cursor& at = eventsBelow() ? events : cursor;
        if (pane.handle(event, shown, at)) { return true; }
        if (event.phase == Phase::Release || event.modified) { return false; }
        if (event.action == Action::SectionPrevious || event.action == Action::SectionNext) {
            section = pane.step(section, event.action == Action::SectionNext ? 1 : -1);
            cursor = {};
            return true;
        }
        if (!press) { return false; }
        switch (event.action) {
            case Action::Left:
            case Action::Back: zone = 0; return true;
            case Action::Right: return true;
            case Action::Confirm: {
                std::string part;
                if (pane.activate(shown, at, part)) {
                    if (!part.empty()) { focusOn(part); }
                }
                else if (const RecordingSummary* item = current()) {
                    app.navigate({ ScreenId::Details, item->metadataFile, item->sessionId });
                }
                return true;
            }
            case Action::Annotate:
                if (const RecordingSummary* item = current()) { openAnnotations(app, *item); }
                return true;
            default: return false;
        }
    }

    void focusOn(const std::string& file) {
        for (size_t i = 0; i < app.results.size(); i++) {
            if (app.view->items[app.results[i]].metadataFile == file) {
                list.selected = i;
                list.clamp(app.results.size(), visible);
                remember();
                zone = 0;
                return;
            }
        }
        app.toast("Essa parte está fora dos filtros atuais", Tone::Warn);
    }

    void drawList(Rect area, bool focused) {
        const theme::Metrics& m = kit::metrics();
        const UiProfile profile = kit::profile();
        const float header = profile == UiProfile::FullHd ? 60 : profile == UiProfile::Wide ? 40 : 32;
        const size_t total = app.view->items.size(), shown = app.results.size();
        const std::string count = shown == total ? countText(total) + (total == 1 ? " gravação" : " gravações")
                                                 : countText(shown) + " de " + countText(total);
        summaryLine(app, kit::takeTop(area, header), countLine(app, count) + " · " + querySummary(app.query));

        const float step = m.rowList;
        visible = std::max<size_t>(1, (size_t)(area.h / step));
        list.clamp(shown, visible);
        const bool scrolls = shown > visible;
        const float width = area.w - (scrolls ? m.scrollbar + m.space[0] : 0);
        for (size_t i = list.first; i < shown && i < list.first + visible; i++) {
            const Rect row{ area.x, area.y + (i - list.first) * step, width, step - 2 };
            recordingRow(app, row, app.view->items[app.results[i]], i == list.selected && !focused,
                i == list.selected && focused);
        }
        widgets::scrollbar({ area.x, area.y, area.w, visible * step }, list.first, visible, shown);
    }

    void drawDetail(const Rect& rect, const RecordingSummary& item, bool focused) {
        const theme::Metrics& m = kit::metrics();
        const bool full = kit::profile() == UiProfile::FullHd;
        widgets::panel(rect, "", focused);
        Rect inner = kit::inset(rect, m.gap, m.space[1]);

        Rect hero = kit::takeTop(inner, full ? 96 : 68);
        std::string mode = item.mode.value_or("");
        const float modeWidth = widgets::textWidth(theme::Font::Title, mode);
        if (!mode.empty()) {
            widgets::text({ hero.x + hero.w - modeWidth, hero.y, modeWidth + 1, hero.h }, theme::Font::Title,
                theme::TEXT_MUTED, mode);
            hero.w -= modeWidth + m.gap;
        }
        kit::frequency(hero, item.frequencyHz, true, widgets::Align::Left);

        Opt<Annotation> notes;
        if (!item.recordingId.empty()) { notes = app.annotations.get(item.recordingId); }
        const EffectiveStation station = effectiveStation(item, notes ? &*notes : nullptr);
        Rect line = kit::takeTop(inner, widgets::lineHeight(theme::Font::Title));
        const float used = widgets::text({ line.x, line.y, line.w - 4 * m.space[1], line.h }, theme::Font::Title,
            station.name.empty() ? theme::TEXT_MUTED : theme::TEXT,
            station.name.empty() ? "Sem emissora" : station.name);
        if (station.origin == StationOrigin::User) { kit::userDot(line.x + used + m.space[1], line.y + line.h / 2); }
        // No resumo a data e a duracao ja estao abaixo.
        if (section != Section::Summary) {
            std::string meta = whenText(item).empty() ? "Sem data" : whenText(item);
            if (item.durationS) { meta += " · " + formatDuration(*item.durationS); }
            widgets::text(kit::takeTop(inner, widgets::lineHeight(theme::Font::Meta)), theme::Font::Meta,
                theme::TEXT_MUTED, meta);
        }
        kit::takeTop(inner, m.space[1]);
        const float banner = pane.bannerHeight(inner.w);
        if (banner > 0) {
            pane.drawBanner(kit::takeTop(inner, banner));
            kit::takeTop(inner, m.space[1]);
        }
        pane.drawWave(kit::takeTop(inner, full ? 92 : 64));
        kit::takeTop(inner, m.space[1]);
        pane.drawSwitcher(kit::takeTop(inner, m.rowMenu * 0.85f), section, focused);
        kit::takeTop(inner, m.space[0]);
        if (!eventsBelow()) {
            pane.drawBody(inner, section, cursor, focused);
            return;
        }
        // O resumo leva o que precisa; sobra ao menos um evento inteiro.
        const float title = widgets::lineHeight(theme::Font::Meta) + m.space[1];
        const float event = 2 * widgets::lineHeight(theme::Font::Meta) + 3 * m.space[0] + 2;
        const float summary = std::min(pane.contentHeight(inner.w, section), inner.h - title - event);
        pane.drawBody(kit::takeTop(inner, summary), section, cursor, false);
        widgets::fill(kit::takeTop(inner, 1), theme::LINE);
        widgets::text(kit::takeTop(inner, title), theme::Font::Meta, theme::TEXT_MUTED, "Eventos");
        pane.drawBody(inner, Section::Events, events, focused);
    }

    AppContext& app;
    widgets::ListState list;
    size_t visible = 1;
    std::string focusFile;
    bool touched = false;
    int zone = 0;                   // 0 lista, 1 detalhes
    DetailsView pane;
    DetailsView::Cursor cursor, events;
    Section section = Section::Summary;
};

}

std::unique_ptr<IScreen> createLibraryScreen(AppContext& app) { return std::make_unique<LibraryScreen>(app); }

}
