#include "core/format.h"
#include "ui/screens/shared.h"

#include <algorithm>
#include <cmath>
#include <ctime>

// Filtros, ordenacao e pesquisa; efeito imediato. Seletor multiplo e intervalo
// de datas sao overlays.

namespace radiolog {

namespace screens {

const char* sortLabel(SortKey key, bool descending) {
    switch (key) {
        case SortKey::Date: return descending ? "Data, recentes" : "Data, antigas";
        case SortKey::Frequency: return descending ? "Frequência, maior" : "Frequência, menor";
        case SortKey::Band: return "Banda A-Z";
        case SortKey::Mode: return "Modo A-Z";
        case SortKey::Station: return "Emissora A-Z";
        case SortKey::Duration: return descending ? "Mais longas" : "Mais curtas";
        case SortKey::Rating: return "Avaliação";
        case SortKey::State: return "Estado";
    }
    return "";
}

std::string bandLabel(const std::string& value) { return value.empty() ? "Fora de faixa" : bandName(value); }
std::string modeLabel(const std::string& value) { return value.empty() ? "Sem modo" : value; }
std::string stationLabel(const std::string& value) { return value.empty() ? "Sem emissora" : value; }

}

namespace {

using namespace screens;

struct DateParts {
    int day = 1, month = 1, year = 2026;
};

DateParts partsOf(int64_t utcMs) {
    const std::time_t t = (std::time_t)(utcMs / 1000);
    std::tm tm{};
    localtime_r(&t, &tm);
    return { tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900 };
}

// Meia-noite local; mktime normaliza dia e mes fora da faixa.
int64_t midnight(int year, int month, int day) {
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_isdst = -1;
    return (int64_t)std::mktime(&tm) * 1000;
}

enum class DatePreset { All, Today, Week, Month, Year, Range, Count };

int64_t presetStart(DatePreset preset) {
    const DateParts now = partsOf((int64_t)std::time(nullptr) * 1000);
    switch (preset) {
        case DatePreset::Today: return midnight(now.year, now.month, now.day);
        case DatePreset::Week: return midnight(now.year, now.month, now.day - 6);
        case DatePreset::Month: return midnight(now.year, now.month, now.day - 29);
        case DatePreset::Year: return midnight(now.year, 1, 1);
        default: return 0;
    }
}

DatePreset presetOf(const Query& query) {
    if (!query.fromUtcMs && !query.toUtcMs) { return DatePreset::All; }
    if (!query.toUtcMs) {
        for (DatePreset preset : { DatePreset::Today, DatePreset::Week, DatePreset::Month, DatePreset::Year }) {
            if (*query.fromUtcMs == presetStart(preset)) { return preset; }
        }
    }
    return DatePreset::Range;
}

std::string shortDate(int64_t utcMs) {
    const DateParts d = partsOf(utcMs);
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%02d", d.day, d.month, d.year % 100);
    return buffer;
}

std::string dateLabel(const Query& query) {
    switch (presetOf(query)) {
        case DatePreset::All: return "Todas";
        case DatePreset::Today: return "Hoje";
        case DatePreset::Week: return "Últimos 7 dias";
        case DatePreset::Month: return "Últimos 30 dias";
        case DatePreset::Year: return "Este ano";
        default: break;
    }
    const std::string from = query.fromUtcMs ? shortDate(*query.fromUtcMs) : "…";
    const std::string to = query.toUtcMs ? shortDate(*query.toUtcMs - 1000) : "…";
    return from + " a " + to;
}

std::string ratingLabel(const Query& query) {
    if (query.onlyUnrated) { return "Sem avaliação"; }
    if (!query.minRating) { return "Todas"; }
    return std::to_string(*query.minRating) + (*query.minRating == 5 ? " estrelas" : " ou mais");
}

std::string stateText(const Query& query) {
    if (query.onlyProblems) { return "Com problema"; }
    if (query.states.empty()) { return "Todos"; }
    switch (query.states.front()) {
        case RecordingState::Complete: return "Completas";
        case RecordingState::Incomplete: return "Incompletas";
        case RecordingState::Active: return "Gravando";
        default: return "Sem estado";
    }
}

std::string listText(const std::vector<std::string>& values, std::string (*label)(const std::string&), const char* all) {
    if (values.empty()) { return all; }
    if (values.size() == 1) { return label(values.front()); }
    return std::to_string(values.size()) + " selecionadas";
}

}

namespace screens {

std::string filterSummary(const Query& query) {
    std::string out;
    auto add = [&](const std::string& piece) { out += (out.empty() ? "" : " · ") + piece; };
    if (!query.text.empty()) { add("\"" + query.text + "\""); }
    if (!query.bands.empty()) { add(listText(query.bands, bandLabel, "")); }
    if (!query.modes.empty()) { add(listText(query.modes, modeLabel, "")); }
    if (query.fromUtcMs || query.toUtcMs) { add(dateLabel(query)); }
    if (!query.stations.empty()) { add(listText(query.stations, stationLabel, "")); }
    if (query.minRating || query.onlyUnrated) { add(ratingLabel(query)); }
    if (query.onlyProblems || !query.states.empty()) { add(stateText(query)); }
    if (query.onlyMultipart) { add("Várias partes"); }
    return out;
}

std::string querySummary(const Query& query) {
    const std::string filters = filterSummary(query);
    std::string out = sortLabel(query.sort, query.descending);
    if (!filters.empty()) { out += " · " + filters; }
    return out;
}

}

namespace {

enum class Facet { Band, Mode, Station };

class FacetPicker : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    FacetPicker(AppContext& app, Facet facet) : app(app), facet(facet) {}

    bool allowsGlobalCombos() const override { return true; }

    void enter(const Route&) override {
        if (!app.view) { return; }
        const Facets facets = collectFacets(*app.view, app.annotations);
        values = facet == Facet::Band ? facets.bands : facet == Facet::Mode ? facets.modes : facets.stations;
        // Abre no primeiro marcado.
        const std::vector<std::string>& chosen = selection();
        for (size_t i = 0; i < values.size(); i++) {
            if (std::find(chosen.begin(), chosen.end(), values[i].value) != chosen.end()) {
                list.selected = i;
                break;
            }
        }
    }

    bool handle(const ActionEvent& event) override {
        if (list.handle(event, values.size(), visible)) { return true; }
        if (event.modified) { return false; }
        if (event.phase == Phase::Release) { return true; }
        if (event.action == Action::SectionPrevious || event.action == Action::SectionNext) {
            jumpLetter(event.action == Action::SectionNext);
            return true;
        }
        if (event.phase != Phase::Press) { return true; }
        std::vector<std::string>& chosen = selection();
        if (event.action == Action::Confirm && list.selected < values.size()) {
            const std::string value = values[list.selected].value;
            auto it = std::find(chosen.begin(), chosen.end(), value);
            if (it == chosen.end()) { chosen.push_back(value); }
            else { chosen.erase(it); }
            app.queryChanged();
        }
        else if (event.action == Action::Filter) {
            chosen.clear();
            app.queryChanged();
        }
        else if (event.action == Action::Back || event.action == Action::Menu) {
            app.closeOverlay();
        }
        return true;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        const char* title = facet == Facet::Band ? "Banda" : facet == Facet::Mode ? "Modo" : "Emissora";
        const std::vector<std::string>& chosen = selection();
        const std::string count = chosen.empty() ? std::string("todas") : countText(chosen.size()) + (chosen.size() == 1 ? " marcada" : " marcadas");
        Rect inner = kit::sheet(area, std::string(title) + " · " + count);
        const float step = m.rowMenu + m.space[0];
        visible = std::max<size_t>(1, (size_t)((inner.h + m.space[0]) / step));
        list.clamp(values.size(), visible);
        const float width = inner.w - (values.size() > visible ? m.scrollbar + m.space[1] : 0);
        for (size_t i = list.first; i < values.size() && i < list.first + visible; i++) {
            const Rect row{ inner.x, inner.y + (i - list.first) * step, width, m.rowMenu };
            const bool focused = i == list.selected;
            widgets::row(row, false, focused);
            const float box = std::floor(m.font[(int)theme::Font::Body] * 0.9f);
            const Rect mark{ row.x + m.space[2], row.y + std::floor((row.h - box) / 2), box, box };
            if (std::find(chosen.begin(), chosen.end(), values[i].value) != chosen.end()) {
                widgets::fill(mark, theme::ACCENT, m.radiusSm);
                kit::line(mark.x + box * 0.22f, mark.y + box * 0.52f, mark.x + box * 0.42f, mark.y + box * 0.72f,
                    theme::ACCENT_INK, 2.5f);
                kit::line(mark.x + box * 0.42f, mark.y + box * 0.72f, mark.x + box * 0.8f, mark.y + box * 0.28f,
                    theme::ACCENT_INK, 2.5f);
            }
            else { kit::stroke(mark, theme::WAVE_IDLE, m.radiusSm, 2.0f); }
            const std::string n = countText((size_t)values[i].count);
            const float countWidth = widgets::textWidth(theme::Font::Meta, n);
            const float x = mark.x + box + m.space[2];
            const float end = row.x + row.w - m.space[2];
            const std::string& value = values[i].value;
            const std::string label = facet == Facet::Band ? bandLabel(value)
                : facet == Facet::Mode ? modeLabel(value) : stationLabel(value);
            widgets::text({ x, row.y, end - countWidth - m.space[2] - x, row.h }, theme::Font::Body, theme::TEXT, label);
            widgets::text({ end - countWidth, row.y, countWidth + 1, row.h }, theme::Font::Meta,
                focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED, n);
        }
        widgets::scrollbar(inner, list.first, visible, values.size());
    }

    std::vector<Hint> hints() const override {
        std::vector<Hint> out{ { Action::Confirm, "Marcar" }, { Action::Filter, "Limpar" }, { Action::Back, "Concluir" } };
        if (values.size() > 50) { out.push_back({ Action::SectionPrevious, "Letra" }); }
        return out;
    }

private:
    std::vector<std::string>& selection() {
        return facet == Facet::Band ? app.query.bands : facet == Facet::Mode ? app.query.modes : app.query.stations;
    }

    void jumpLetter(bool forward) {
        if (values.empty()) { return; }
        auto letter = [&](size_t i) { return foldText(values[i].value).substr(0, 1); };
        size_t at = std::min(list.selected, values.size() - 1);
        const std::string here = letter(at);
        if (forward) {
            while (at + 1 < values.size() && letter(at) == here) { at++; }
        }
        else {
            if (at > 0) { at--; }
            const std::string previous = letter(at);
            while (at > 0 && letter(at - 1) == previous) { at--; }
        }
        list.selected = at;
        list.clamp(values.size(), visible);
    }

    AppContext& app;
    const Facet facet;
    std::vector<FacetValue> values;
    widgets::ListState list;
    size_t visible = 1;
};

// Intervalo: dia/mes/ano do inicio e do fim.
class RangePicker : public ShellScreen {
public:
    explicit RangePicker(AppContext& app) : app(app) {}

    void enter(const Route&) override {
        const int64_t now = (int64_t)std::time(nullptr) * 1000;
        const DateParts a = partsOf(app.query.fromUtcMs ? *app.query.fromUtcMs : presetStart(DatePreset::Month));
        const DateParts b = partsOf(app.query.toUtcMs ? *app.query.toUtcMs - 1000 : now);
        fields[0] = a.day; fields[1] = a.month; fields[2] = a.year;
        fields[3] = b.day; fields[4] = b.month; fields[5] = b.year;
    }

    bool handle(const ActionEvent& event) override {
        if (event.modified) { return false; }
        if (event.phase == Phase::Release) { return true; }
        switch (event.action) {
            case Action::Left: field = (field + 5) % 6; break;
            case Action::Right: field = (field + 1) % 6; break;
            case Action::Up: step(1); break;
            case Action::Down: step(-1); break;
            case Action::Confirm:
                if (event.phase == Phase::Press) { apply(); }
                break;
            case Action::Filter:
                app.query.fromUtcMs.reset();
                app.query.toUtcMs.reset();
                app.queryChanged();
                app.closeOverlay();
                break;
            case Action::Back:
            case Action::Menu: app.closeOverlay(); break;
            default: break;
        }
        return true;
    }

    void draw(const Rect&, bool) override {
        const theme::Metrics& m = kit::metrics();
        const float title = widgets::lineHeight(theme::Font::Title);
        const float meta = widgets::lineHeight(theme::Font::Meta);
        const float box = m.rowMenu * 1.2f, arrow = m.font[(int)theme::Font::Meta] * 0.6f;
        Rect inner = kit::modal(title + 2 * (meta + box + 2 * arrow + 3 * m.space[1]));
        widgets::text(kit::takeTop(inner, title), theme::Font::Title, theme::TEXT, "Intervalo de datas");
        for (int line = 0; line < 2; line++) {
            kit::takeTop(inner, m.space[1]);
            widgets::text(kit::takeTop(inner, meta), theme::Font::Meta, theme::TEXT_MUTED, line ? "Até" : "De");
            kit::takeTop(inner, arrow + m.space[0]);
            const Rect row = kit::takeTop(inner, box);
            kit::takeTop(inner, arrow + m.space[0]);
            const float unit = std::floor(row.w / 6);
            float x = row.x + std::floor((row.w - 4 * unit) / 2);
            for (int i = 0; i < 3; i++) {
                const int index = line * 3 + i;
                const float width = i == 2 ? std::floor(unit * 1.6f) : unit;
                const Rect cell{ x, row.y, width, row.h };
                const bool focused = index == field;
                widgets::row(cell, false, focused);
                char buffer[16];
                std::snprintf(buffer, sizeof(buffer), i == 2 ? "%04d" : "%02d", fields[index]);
                widgets::text(cell, theme::Font::Title, theme::TEXT, buffer, widgets::Align::Center);
                if (focused) {
                    const float cx = cell.x + cell.w / 2;
                    kit::triangle({ cx - arrow, cell.y - arrow - m.space[0], 2 * arrow, arrow }, kit::Dir::Up,
                        theme::ACCENT);
                    kit::triangle({ cx - arrow, cell.y + cell.h + m.space[0], 2 * arrow, arrow }, kit::Dir::Down,
                        theme::ACCENT);
                }
                x += width + std::floor(unit * 0.2f);
            }
        }
    }

    std::vector<Hint> hints() const override {
        return { { Action::Left, "Campo" }, { Action::Up, "Valor" }, { Action::Confirm, "Aplicar" },
            { Action::Filter, "Limpar" }, { Action::Back, "Cancelar" } };
    }

private:
    void step(int delta) {
        const int part = field % 3;
        int& value = fields[field];
        value += delta;
        if (part == 2) { value = std::clamp(value, 2000, 2099); }
        else {
            const int top = part == 1 ? 12 : 31;
            value = value < 1 ? top : value > top ? 1 : value;
        }
    }

    void apply() {
        int64_t from = midnight(fields[2], fields[1], fields[0]);
        int64_t last = midnight(fields[5], fields[4], fields[3]);
        DateParts end{ fields[3], fields[4], fields[5] };
        if (last < from) {
            std::swap(from, last);
            end = partsOf(last);
        }
        app.query.fromUtcMs = from;
        app.query.toUtcMs = midnight(end.year, end.month, end.day + 1);
        app.queryChanged();
        app.closeOverlay();
    }

    AppContext& app;
    int fields[6] = {};
    int field = 0;
};

enum Row { Search, Sort, Band, Mode, Date, Station, Rating, State, Parts, ClearAll, ROWS };

struct SortChoice {
    SortKey key;
    bool descending;
};
const SortChoice SORTS[] = { { SortKey::Date, true }, { SortKey::Date, false }, { SortKey::Frequency, false },
    { SortKey::Frequency, true }, { SortKey::Station, false }, { SortKey::Duration, true },
    { SortKey::Duration, false }, { SortKey::Rating, true }, { SortKey::Band, false }, { SortKey::Mode, false },
    { SortKey::State, true } };

class FiltersScreen : public ShellScreen {
public:
    explicit FiltersScreen(AppContext& app) : app(app) {}

    void enter(const Route&) override { facetGeneration = 0; }

    bool handle(const ActionEvent& event) override {
        if (undoClear(app, event)) { return true; }
        // A lista nao da a volta por L1/L2 aqui.
        if (event.action == Action::Up || event.action == Action::Down) {
            if (list.handle(event, ROWS, visible)) {
                clearedRow = -1;
                return true;
            }
        }
        if (event.modified || event.phase == Phase::Release) { return false; }
        const int row = (int)list.selected;
        if (event.action == Action::Left || event.action == Action::Right) {
            change(row, event.action == Action::Right ? 1 : -1);
            clearedRow = -1;
            return true;
        }
        if (event.phase != Phase::Press) { return false; }
        if (event.action == Action::Confirm) {
            open(row);
            return true;
        }
        if (event.action == Action::Filter) {
            if (clearedRow == row && empty(row)) {
                clearFilters(app, &beforeClear);
                clearedRow = -1;
            }
            else {
                beforeClear = app.query;
                clear(row);
                clearedRow = row;
                app.queryChanged();
            }
            return true;
        }
        return false;
    }

    void draw(const Rect& area, bool focused) override {
        const theme::Metrics& m = kit::metrics();
        const bool sheet = kit::profile() != UiProfile::Compact;
        Rect inner = sheet ? area : kit::inset(area, m.margin, m.space[0]);
        const size_t total = app.view ? app.view->items.size() : 0;
        const std::string count = countText(app.results.size()) + " de " + countText(total);
        if (sheet) {
            Rect header = kit::takeTop(inner, widgets::lineHeight(theme::Font::Title) + m.space[2]);
            widgets::text(header, theme::Font::Title, theme::TEXT, "Filtros");
            widgets::text(header, theme::Font::Meta, theme::ACCENT, count, widgets::Align::Right);
        }
        const float step = m.rowMenu + m.space[0];
        visible = std::max<size_t>(1, (size_t)((inner.h + m.space[0]) / step));
        list.clamp(ROWS, visible);
        const float width = inner.w - (ROWS > visible ? m.scrollbar + m.space[1] : 0);
        static const char* LABELS[] = { "Pesquisar", "Ordenar por", "Banda", "Modo", "Data", "Emissora", "Avaliação",
            "Estado", "Só com várias partes", "Limpar tudo" };
        const Query& q = app.query;
        for (size_t i = list.first; i < ROWS && i < list.first + visible; i++) {
            std::string value;
            bool adjustable = true, opens = false;
            switch ((Row)i) {
                case Search:
                    value = q.text.empty() ? "" : "\"" + q.text + "\"";
                    adjustable = false;
                    opens = true;
                    break;
                case Sort: value = sortLabel(q.sort, q.descending); break;
                case Band: value = listText(q.bands, bandLabel, "Todas"); opens = true; break;
                case Mode: value = listText(q.modes, modeLabel, "Todos"); opens = true; break;
                case Date: value = dateLabel(q); opens = presetOf(q) == DatePreset::Range; break;
                case Station:
                    value = listText(q.stations, stationLabel, "Todas");
                    adjustable = false;
                    opens = true;
                    break;
                case Rating: value = ratingLabel(q); break;
                case State: value = stateText(q); break;
                case Parts: value = q.onlyMultipart ? "Sim" : "Não"; break;
                case ClearAll: adjustable = false; break;
                default: break;
            }
            widgets::menuRow({ inner.x, inner.y + (i - list.first) * step, width, m.rowMenu }, LABELS[i], value,
                focused && i == list.selected, adjustable, opens && !adjustable);
        }
        widgets::scrollbar(inner, list.first, visible, ROWS);
    }

    std::vector<Hint> hints() const override {
        const int row = (int)list.selected;
        std::vector<Hint> out;
        if (row == Search || row == Station || row == Band || row == Mode || row == Date) {
            out.push_back({ Action::Confirm, row == Search ? "Digitar" : "Escolher" });
        }
        if (row == ClearAll) {
            out.push_back({ Action::Confirm, "Limpar tudo" });
            out.push_back({ Action::Back, "Ver lista" });
            return out;
        }
        if (row != Search && row != Station) { out.push_back({ Action::Left, "Mudar" }); }
        out.push_back({ Action::Filter, clearedRow == row && empty(row) ? "Limpar tudo" : "Limpar" });
        out.push_back({ Action::Back, "Ver lista" });
        return out;
    }

private:
    bool empty(int row) const {
        const Query& q = app.query;
        switch (row) {
            case Search: return q.text.empty();
            case Sort: return q.sort == SortKey::Date && q.descending;
            case Band: return q.bands.empty();
            case Mode: return q.modes.empty();
            case Date: return !q.fromUtcMs && !q.toUtcMs;
            case Station: return q.stations.empty();
            case Rating: return !q.minRating && !q.onlyUnrated;
            case State: return !q.onlyProblems && q.states.empty();
            case Parts: return !q.onlyMultipart;
            default: return true;
        }
    }

    void clear(int row) {
        Query& q = app.query;
        switch (row) {
            case Search: q.text.clear(); break;
            case Sort: q.sort = SortKey::Date; q.descending = true; break;
            case Band: q.bands.clear(); break;
            case Mode: q.modes.clear(); break;
            case Date: q.fromUtcMs.reset(); q.toUtcMs.reset(); break;
            case Station: q.stations.clear(); break;
            case Rating: q.minRating.reset(); q.onlyUnrated = false; break;
            case State: q.onlyProblems = false; q.states.clear(); break;
            case Parts: q.onlyMultipart = false; break;
            default: break;
        }
    }

    // Todas -> cada valor existente na biblioteca.
    void cycle(std::vector<std::string>& chosen, const std::vector<FacetValue>& values, int delta) {
        const int count = (int)values.size() + 1;
        int at = 0;
        if (chosen.size() == 1) {
            for (size_t i = 0; i < values.size(); i++) {
                if (values[i].value == chosen.front()) { at = (int)i + 1; }
            }
        }
        at = (at + delta + count) % count;
        chosen.clear();
        if (at > 0) { chosen.push_back(values[(size_t)at - 1].value); }
    }

    void change(int row, int delta) {
        Query& q = app.query;
        if ((row == Band || row == Mode) && app.view
            && (facetGeneration != app.view->generation || !facetGeneration)) {
            facets = collectFacets(*app.view, app.annotations);
            facetGeneration = app.view->generation;
        }
        switch (row) {
            case Sort: {
                const int count = (int)(sizeof(SORTS) / sizeof(SORTS[0]));
                int at = 0;
                for (int i = 0; i < count; i++) {
                    if (SORTS[i].key == q.sort && SORTS[i].descending == q.descending) { at = i; }
                }
                at = (at + delta + count) % count;
                q.sort = SORTS[at].key;
                q.descending = SORTS[at].descending;
                break;
            }
            case Band: cycle(q.bands, facets.bands, delta); break;
            case Mode: cycle(q.modes, facets.modes, delta); break;
            case Date: {
                const int count = (int)DatePreset::Count;
                const DatePreset next = (DatePreset)(((int)presetOf(q) + delta + count) % count);
                if (next == DatePreset::Range) {
                    // Parte do ano corrente; A ajusta as duas datas.
                    const DateParts now = partsOf((int64_t)std::time(nullptr) * 1000);
                    q.fromUtcMs = midnight(now.year - 1, now.month, now.day);
                    q.toUtcMs = midnight(now.year, now.month, now.day + 1);
                    break;
                }
                q.toUtcMs.reset();
                if (next == DatePreset::All) { q.fromUtcMs.reset(); }
                else { q.fromUtcMs = presetStart(next); }
                break;
            }
            case Rating: {
                // Todas, 1..5, sem avaliacao.
                int at = q.onlyUnrated ? 6 : q.minRating.value_or(0);
                at = (at + delta + 7) % 7;
                q.onlyUnrated = at == 6;
                q.minRating.reset();
                if (at >= 1 && at <= 5) { q.minRating = at; }
                break;
            }
            case State: {
                static const RecordingState STATES[] = { RecordingState::Complete, RecordingState::Incomplete,
                    RecordingState::Active };
                int at = q.onlyProblems ? 4 : 0;
                if (!q.states.empty()) {
                    for (int i = 0; i < 3; i++) {
                        if (q.states.front() == STATES[i]) { at = i + 1; }
                    }
                }
                at = (at + delta + 5) % 5;
                q.onlyProblems = at == 4;
                q.states.clear();
                if (at >= 1 && at <= 3) { q.states.push_back(STATES[at - 1]); }
                break;
            }
            case Parts: q.onlyMultipart = !q.onlyMultipart; break;
            default: return;
        }
        app.queryChanged();
    }

    void open(int row) {
        if (row == ClearAll) {
            if (app.query.hasFilters()) { clearFilters(app); }
        }
        else if (row == Search) {
            AppContext* context = &app;
            app.editText("Pesquisar", app.query.text, [context](Opt<std::string> text) {
                if (!text) { return; }
                context->query.text = *text;
                context->queryChanged();
            });
        }
        else if (row == Band || row == Mode || row == Station) {
            app.openOverlay(std::make_unique<FacetPicker>(app,
                row == Band ? Facet::Band : row == Mode ? Facet::Mode : Facet::Station));
        }
        else if (row == Date) { app.openOverlay(std::make_unique<RangePicker>(app)); }
        else { change(row, 1); }
    }

    AppContext& app;
    widgets::ListState list;
    size_t visible = 1;
    int clearedRow = -1;
    Query beforeClear;        // estado antes do primeiro X, para o desfazer de "Limpar tudo"
    Facets facets;
    uint64_t facetGeneration = 0;
};

}

std::unique_ptr<IScreen> createFiltersScreen(AppContext& app) { return std::make_unique<FiltersScreen>(app); }

}
