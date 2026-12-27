#include "core/format.h"
#include "ui/screens/shared.h"

#include <algorithm>
#include <cmath>

// Sessoes: gravacoes agrupadas por session_id e a vista de partes.

namespace radiolog {

namespace {

using namespace screens;

struct PartRow {
    int part = 0;
    const RecordingSummary* item = nullptr; // nullptr = parte ausente
};

class SessionsScreen : public ShellScreen {
public:
    explicit SessionsScreen(AppContext& app) : app(app) {}

    void enter(const Route& route) override {
        const std::string wanted = route.sessionId.empty() ? std::string()
                                                           : route.sessionId + "|" + route.metadataFile;
        if (wanted.empty() || wanted == applied) { return; }
        // "Ver sessao": foca a sessao e abre as partes.
        applied = wanted;
        rebuild();
        for (size_t i = 0; i < shown.size(); i++) {
            if (sessions[shown[i]].sessionId != route.sessionId) { continue; }
            list.selected = i;
            list.clamp(shown.size(), visible);
            remember();
            inParts = true;
            const std::vector<PartRow> rows = partRows();
            for (size_t p = 0; p < rows.size(); p++) {
                if (rows[p].item && rows[p].item->metadataFile == route.metadataFile) { parts.selected = p; }
            }
            break;
        }
    }

    std::string menuTarget() const override {
        const RecordingSummary* item = inParts ? focusedPart() : firstOf(current(), false);
        return item ? item->metadataFile : std::string();
    }

    bool handle(const ActionEvent& event) override {
        if (undoClear(app, event)) { return true; }
        if (event.action == Action::Alternate) {
            applied.clear();
            return false;
        }
        const Blank state = blankState(app);
        const bool press = event.phase == Phase::Press && !event.modified;
        if (press && event.action == Action::Back && !inParts) {
            if (app.query.hasFilters()) { clearFilters(app); }
            return true;
        }
        if (state != Blank::None) {
            inParts = false;
            return handleBlank(app, state, event);
        }
        sync();
        if (inParts) { return handleParts(event); }
        if (list.handle(event, shown.size(), visible)) {
            remember();
            return true;
        }
        if (event.modified || event.phase == Phase::Release) { return false; }
        if (event.action == Action::SectionPrevious || event.action == Action::SectionNext) {
            jumpGroup(event.action == Action::SectionNext);
            return true;
        }
        if (!press) { return false; }
        const Session* session = current();
        if (!session) { return false; }
        switch (event.action) {
            case Action::Confirm:
                if (const RecordingSummary* item = firstOf(session, true)) { openPlayer(app, *item); }
                else if (const RecordingSummary* any = firstOf(session, false)) { openDetails(*any); }
                return true;
            case Action::Annotate:
                if (const RecordingSummary* item = firstOf(session, false)) { openAnnotations(app, *item); }
                return true;
            case Action::Filter: openFilters(app); return true;
            case Action::Right:
                inParts = true;
                parts = {};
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
        Rect content = kit::inset(area, m.margin, 0);
        if (profile == UiProfile::Compact || kit::narrowed(area)) {
            if (inParts) { drawParts(content, focused); }
            else { drawList(content, focused); }
            return;
        }
        const float width = std::floor(profile == UiProfile::FullHd ? area.w * 0.48f
                                                                    : std::min(600.0f, area.w * 0.47f));
        Rect right = content;
        right.x = content.x + content.w - width;
        right.w = width;
        content.w = right.x - m.gap - content.x;
        drawList(content, focused && !inParts);
        drawParts(right, focused && inParts);
    }

    std::vector<Hint> hints() const override {
        const Blank state = blankState(app);
        if (state != Blank::None) { return blankHints(state); }
        std::vector<Hint> out;
        if (inParts) {
            const RecordingSummary* item = focusedPart();
            if (item) { out.push_back({ Action::Confirm, playable(*item) ? "Tocar daqui" : "Detalhes" }); }
            if (item && !item->recordingId.empty()) { out.push_back({ Action::Annotate, "Anotar" }); }
            out.push_back({ Action::Back, "Voltar" });
            out.push_back({ Action::Menu, "Menu" });
            return out;
        }
        out.push_back({ Action::Confirm, firstOf(current(), true) ? "Tocar" : "Detalhes" });
        out.push_back({ Action::Filter, "Filtrar" });
        const RecordingSummary* first = firstOf(current(), false);
        if (first && !first->recordingId.empty()) { out.push_back({ Action::Annotate, "Anotar" }); }
        out.push_back({ Action::Right, "Partes" });
        out.push_back({ Action::Menu, "Menu" });
        return out;
    }

private:
    void openDetails(const RecordingSummary& item) {
        app.navigate({ ScreenId::Details, item.metadataFile, item.sessionId });
    }

    static std::string keyOf(const CatalogSnapshot& view, const Session& session) {
        if (!session.sessionId.empty() || session.items.empty()) { return session.sessionId; }
        return view.items[session.items.front()].metadataFile;
    }

    // Sessoes com alguma parte no resultado, na ordem da consulta.
    void rebuild() {
        if (!app.view) { return; }
        if (app.view == view && app.results == results) { return; }
        if (app.view != view) {
            view = app.view;
            sessions = groupSessions(*view);
            owner.assign(view->items.size(), 0);
            for (size_t s = 0; s < sessions.size(); s++) {
                for (size_t item : sessions[s].items) { owner[item] = s; }
            }
        }
        results = app.results;
        shown.clear();
        std::vector<bool> added(sessions.size(), false);
        for (size_t item : results) {
            if (item >= owner.size() || added[owner[item]]) { continue; }
            added[owner[item]] = true;
            shown.push_back(owner[item]);
        }
    }

    const Session* current() const {
        if (shown.empty() || view != app.view) { return nullptr; }
        return &sessions[shown[std::min(list.selected, shown.size() - 1)]];
    }

    const RecordingSummary* firstOf(const Session* session, bool mustPlay) const {
        if (!session) { return nullptr; }
        for (size_t i : session->items) {
            if (!mustPlay || playable(view->items[i])) { return &view->items[i]; }
        }
        return nullptr;
    }

    std::vector<PartRow> partRows() const {
        std::vector<PartRow> rows;
        const Session* session = current();
        if (!session) { return rows; }
        for (size_t i : session->items) { rows.push_back({ view->items[i].part, &view->items[i] }); }
        for (int missing : session->missingParts) { rows.push_back({ missing, nullptr }); }
        std::stable_sort(rows.begin(), rows.end(), [](const PartRow& a, const PartRow& b) { return partOrder(a.part) < partOrder(b.part); });
        return rows;
    }

    const RecordingSummary* focusedPart() const {
        const std::vector<PartRow> rows = partRows();
        if (rows.empty()) { return nullptr; }
        size_t at = std::min(parts.selected, rows.size() - 1);
        // Parte ausente nao recebe foco: vai para a vizinha.
        for (size_t i = at; i < rows.size(); i++) {
            if (rows[i].item) { return rows[i].item; }
        }
        for (size_t i = at; i-- > 0;) {
            if (rows[i].item) { return rows[i].item; }
        }
        return nullptr;
    }

    void sync() {
        rebuild();
        list.clamp(shown.size(), visible);
        const Session* session = current();
        if (!session) { return; }
        if (!touched) {
            list.first = 0;
            list.selected = 0;
            for (size_t i = 0; i < shown.size(); i++) {
                if (firstOf(&sessions[shown[i]], true)) {
                    list.selected = i;
                    break;
                }
            }
            list.clamp(shown.size(), visible);
            return;
        }
        if (keyOf(*view, *session) == focusKey) { return; }
        const size_t offset = list.selected >= list.first ? list.selected - list.first : 0;
        for (size_t i = 0; i < shown.size(); i++) {
            if (keyOf(*view, sessions[shown[i]]) == focusKey) {
                list.selected = i;
                list.first = i >= offset ? i - offset : 0;
                list.clamp(shown.size(), visible);
                return;
            }
        }
        focusKey = keyOf(*view, *session);
        inParts = false;
    }

    void remember() {
        touched = true;
        if (const Session* session = current()) { focusKey = keyOf(*view, *session); }
        parts = {};
    }

    void jumpGroup(bool forward) {
        const size_t total = shown.size();
        if (!total) { return; }
        auto key = [&](size_t i) { return groupKey(app, view->items[sessions[shown[i]].items.front()]); };
        size_t at = std::min(list.selected, total - 1);
        if (forward) {
            const std::string here = key(at);
            while (at + 1 < total && key(at) == here) { at++; }
        }
        else {
            if (at > 0 && key(at - 1) != key(at)) { at--; }
            const std::string here = key(at);
            while (at > 0 && key(at - 1) == here) { at--; }
        }
        list.selected = at;
        list.clamp(total, visible);
        remember();
    }

    bool handleParts(const ActionEvent& event) {
        const std::vector<PartRow> rows = partRows();
        const size_t before = parts.selected;
        if (parts.handle(event, rows.size(), partsVisible)) {
            // Pula a linha da parte ausente no sentido do movimento.
            const bool up = event.action == Action::Up || event.action == Action::Previous;
            for (size_t guard = 0; guard < rows.size() && !rows[parts.selected].item; guard++) {
                if (up) { parts.selected = parts.selected ? parts.selected - 1 : before; }
                else { parts.selected = parts.selected + 1 < rows.size() ? parts.selected + 1 : before; }
            }
            parts.clamp(rows.size(), partsVisible);
            return true;
        }
        if (event.phase != Phase::Press || event.modified) { return false; }
        const RecordingSummary* item = focusedPart();
        switch (event.action) {
            case Action::Back:
            case Action::Left: inParts = false; return true;
            case Action::Confirm:
                if (item && playable(*item)) { openPlayer(app, *item); }
                else if (item) { openDetails(*item); }
                return true;
            case Action::Annotate:
                if (item) { openAnnotations(app, *item); }
                return true;
            default: return false;
        }
    }

    void sessionRow(const Rect& rect, const Session& session, bool selected, bool focused) {
        const theme::Metrics& m = kit::metrics();
        const UiProfile profile = kit::profile();
        const float freqColumn = profile == UiProfile::FullHd ? 250 : profile == UiProfile::Wide ? 184 : 156;
        const float timeColumn = profile == UiProfile::FullHd ? 160 : profile == UiProfile::Wide ? 112 : 90;
        const float gap = m.space[1];
        const RecordingSummary& first = view->items[session.items.front()];

        widgets::row(rect, selected, focused);
        if (session.hasActive && !focused) {
            widgets::fill({ rect.x, rect.y, m.focusBar, rect.h }, theme::REC, m.radiusSm);
        }
        const uint32_t muted = focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED;
        Rect inner = kit::inset(rect, m.space[2], profile == UiProfile::FullHd ? 6 : 2);
        Rect top = kit::takeTop(inner, std::floor(inner.h * 0.55f));
        const Rect bottom = inner;

        // Varias frequencias: a da primeira parte e "+n".
        std::vector<long long> others;
        std::string name;
        StationOrigin origin = StationOrigin::None;
        Opt<int> rating;
        bool missingAudio = false;
        for (size_t i : session.items) {
            const RecordingSummary& item = view->items[i];
            if (item.frequencyHz && first.frequencyHz && *item.frequencyHz != *first.frequencyHz) {
                const long long hz = (long long)*item.frequencyHz;
                if (std::find(others.begin(), others.end(), hz) == others.end()) { others.push_back(hz); }
            }
            missingAudio = missingAudio || (item.warnings & WarnAudioMissing);
            Opt<Annotation> notes;
            if (!item.recordingId.empty()) { notes = app.annotations.get(item.recordingId); }
            if (name.empty()) {
                const EffectiveStation station = effectiveStation(item, notes ? &*notes : nullptr);
                name = station.name;
                origin = station.origin;
            }
            if (notes && notes->rating && (!rating || *notes->rating > *rating)) { rating = notes->rating; }
        }

        const float right = top.x + top.w;
        float x = top.x;
        const float extraWidth = others.empty()
            ? 0 : widgets::textWidth(theme::Font::Meta, "+" + std::to_string(others.size())) + m.space[0];
        kit::frequency({ x, top.y, freqColumn - extraWidth, top.h }, first.frequencyHz, false, widgets::Align::Left);
        if (extraWidth > 0) {
            const float at = x + std::min(freqColumn - extraWidth, kit::frequencyWidth(first.frequencyHz, false));
            widgets::text({ at + m.space[0], top.y, extraWidth, top.h }, theme::Font::Meta, muted,
                "+" + std::to_string(others.size()));
        }
        x += freqColumn + gap;
        const bool user = origin == StationOrigin::User;
        const float used = widgets::text({ x, top.y, right - timeColumn - gap - x - (user ? 3 * m.space[1] : 0), top.h },
            theme::Font::Body, name.empty() ? muted : theme::TEXT, name.empty() ? "Sem emissora" : name);
        if (user) { kit::userDot(x + used + m.space[1], top.y + top.h / 2); }
        if (session.knownDurationS > 0) {
            widgets::text({ right - timeColumn, top.y, timeColumn, top.h }, theme::Font::Meta, theme::TEXT,
                formatDuration(session.knownDurationS) + (session.durationIsPartial || session.hasActive ? "+" : ""),
                widgets::Align::Right);
        }

        widgets::Chip kind = widgets::Chip::Neutral;
        std::string chip;
        if (session.hasActive) {
            kind = widgets::Chip::Recording;
            chip = "GRAVANDO";
        }
        else if (!session.missingParts.empty()) {
            kind = widgets::Chip::Warning;
            chip = "FALTA PARTE";
        }
        else if (missingAudio) {
            kind = widgets::Chip::Error;
            chip = "SEM ÁUDIO";
        }
        else if (session.hasIncomplete) {
            kind = widgets::Chip::Warning;
            chip = "INCOMPLETA";
        }
        float limit = right;
        if (!chip.empty()) {
            const float width = kit::chipWidth(chip, kind);
            limit = right - width - gap;
            widgets::chip(right - width, bottom.y + std::floor((bottom.h - m.chip) / 2), chip, kind);
        }
        std::string line = listWhen(first);
        if (line.empty()) { line = "Sem data"; }
        if (first.mode) { line += " · " + *first.mode; }
        if (first.band) { line += " · " + bandLabel(*first.band); }
        if (session.items.size() > 1) { line += " · " + std::to_string(session.items.size()) + " partes"; }
        const float stars = rating ? starsWidth() : 0;
        const float width = widgets::textWidth(theme::Font::Meta, line);
        widgets::text({ bottom.x, bottom.y, limit - bottom.x, bottom.h }, theme::Font::Meta, muted, line);
        if (rating && bottom.x + width + 2 * gap + stars <= limit) {
            widgets::stars({ bottom.x + width + 2 * gap, bottom.y, stars, bottom.h }, rating);
        }
    }

    void drawList(Rect area, bool focused) {
        const theme::Metrics& m = kit::metrics();
        const UiProfile profile = kit::profile();
        const float header = profile == UiProfile::FullHd ? 60 : profile == UiProfile::Wide ? 40 : 32;
        const std::string count = countText(shown.size()) + (shown.size() == 1 ? " sessão" : " sessões");
        summaryLine(app, kit::takeTop(area, header), countLine(app, count) + " · " + querySummary(app.query));

        const float step = m.rowList;
        visible = std::max<size_t>(1, (size_t)(area.h / step));
        list.clamp(shown.size(), visible);
        const float width = area.w - (shown.size() > visible ? m.scrollbar + m.space[0] : 0);
        for (size_t i = list.first; i < shown.size() && i < list.first + visible; i++) {
            const Rect row{ area.x, area.y + (i - list.first) * step, width, step - 2 };
            sessionRow(row, sessions[shown[i]], i == list.selected && !focused, i == list.selected && focused);
        }
        widgets::scrollbar({ area.x, area.y, area.w, visible * step }, list.first, visible, shown.size());
    }

    void drawParts(Rect area, bool focused) {
        const theme::Metrics& m = kit::metrics();
        const UiProfile profile = kit::profile();
        const float header = profile == UiProfile::FullHd ? 60 : profile == UiProfile::Wide ? 40 : 32;
        const Session* session = current();
        if (!session) { return; }
        const std::vector<PartRow> rows = partRows();
        const RecordingSummary& first = view->items[session->items.front()];
        std::string title = "Partes · " + kit::itemTitle(first);
        widgets::text(kit::takeTop(area, header), theme::Font::Meta, focused ? theme::ACCENT : theme::TEXT_MUTED, title);

        const float step = m.rowList;
        const float footnote = widgets::lineHeight(theme::Font::Meta);
        partsVisible = std::max<size_t>(1, (size_t)((area.h - footnote) / step));
        parts.clamp(rows.size(), partsVisible);
        const RecordingSummary* marked = focusedPart();
        const float width = area.w - (rows.size() > partsVisible ? m.scrollbar + m.space[0] : 0);
        for (size_t i = parts.first; i < rows.size() && i < parts.first + partsVisible; i++) {
            const Rect row{ area.x, area.y + (i - parts.first) * step, width, step - 2 };
            if (rows[i].item) {
                recordingRow(app, row, *rows[i].item, false, focused && rows[i].item == marked, rows[i].part);
                continue;
            }
            dashed(row);
            widgets::text(row, theme::Font::Body, theme::WARN, "Parte " + std::to_string(rows[i].part) + " ausente",
                widgets::Align::Center);
        }
        widgets::scrollbar({ area.x, area.y, area.w, partsVisible * step }, parts.first, partsVisible, rows.size());
        const float used = std::min(rows.size(), partsVisible) * step;
        // Partes finais apagadas nao sao detectaveis: nao afirmar sessao completa.
        if (used + footnote <= area.h && !session->sessionId.empty()) {
            widgets::text({ area.x, area.y + used + m.space[0], area.w, footnote }, theme::Font::Meta,
                theme::TEXT_MUTED, "Total de partes da sessão: não informado");
        }
    }

    static void dashed(const Rect& r) {
        const float dash = 8, gap = 6;
        for (float x = r.x; x < r.x + r.w; x += dash + gap) {
            const float end = std::min(x + dash, r.x + r.w);
            widgets::fill({ x, r.y, end - x, 1 }, theme::WAVE_IDLE);
            widgets::fill({ x, r.y + r.h - 1, end - x, 1 }, theme::WAVE_IDLE);
        }
        for (float y = r.y; y < r.y + r.h; y += dash + gap) {
            const float end = std::min(y + dash, r.y + r.h);
            widgets::fill({ r.x, y, 1, end - y }, theme::WAVE_IDLE);
            widgets::fill({ r.x + r.w - 1, y, 1, end - y }, theme::WAVE_IDLE);
        }
    }

    AppContext& app;
    CatalogPtr view;
    std::vector<Session> sessions;
    std::vector<size_t> owner, results, shown;
    widgets::ListState list, parts;
    size_t visible = 1, partsVisible = 1;
    std::string focusKey, applied;
    bool touched = false, inParts = false;
};

}

std::unique_ptr<IScreen> createSessionsScreen(AppContext& app) { return std::make_unique<SessionsScreen>(app); }

}
