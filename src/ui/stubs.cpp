#include "core/format.h"
#include "ui/kit.h"

#include <algorithm>

// Stubs com simbolo fraco: somem sozinhos quando WP6/WP7 definirem a fabrica em
// seu arquivo (nao edite este para isso). Apagar quando todas existirem.

namespace radiolog {

namespace {

class Placeholder : public ShellScreen {
public:
    Placeholder(AppContext&, std::string name) : name(std::move(name)) {}
    void enter(const Route&) override {}
    bool handle(const ActionEvent&) override { return false; }
    void draw(const Rect& area, bool) override { widgets::message(area, name, "Tela ainda não implementada."); }
    std::vector<Hint> hints() const override { return { { Action::Back, "Voltar" } }; }

private:
    const std::string name;
};

// Lista minima so para exercitar o shell antes do WP6.
class StubLibrary : public ShellScreen {
public:
    explicit StubLibrary(AppContext& app) : app(app) {}
    void enter(const Route&) override {}

    std::string menuTarget() const override {
        if (!app.view || list.selected >= app.results.size()) { return {}; }
        return app.view->items[app.results[list.selected]].metadataFile;
    }

    bool handle(const ActionEvent& event) override {
        if (list.handle(event, app.results.size(), visible)) { return true; }
        if (event.phase != Phase::Press || event.modified) { return false; }
        Route route;
        route.metadataFile = menuTarget();
        if (event.action == Action::Confirm) { route.screen = ScreenId::Player; }
        else if (event.action == Action::Right) { route.screen = ScreenId::Details; }
        else if (event.action == Action::Annotate) { route.screen = ScreenId::Annotations; }
        else if (event.action == Action::Filter) { route.screen = ScreenId::Filters; }
        else { return false; }
        app.navigate(route);
        return true;
    }

    void draw(const Rect& area, bool focused) override {
        const theme::Metrics& m = kit::metrics();
        if (app.results.empty()) {
            widgets::message(area, "Nenhuma gravação aqui", "Grave no SDR++ Handheld ou escolha outra pasta.");
            return;
        }
        const Rect rows = kit::inset(area, m.margin, m.space[0]);
        const float step = m.rowList;
        visible = std::max<size_t>(1, (size_t)(rows.h / step));
        list.clamp(app.results.size(), visible);
        for (size_t i = list.first; i < app.results.size() && i < list.first + visible; i++) {
            const RecordingSummary& item = app.view->items[app.results[i]];
            const Rect row{ rows.x, rows.y + (i - list.first) * step, rows.w - m.scrollbar - m.space[0], step - 2 };
            widgets::row(row, !focused && i == list.selected, focused && i == list.selected);
            Rect inner = kit::inset(row, m.space[2], 2);
            Rect first = kit::takeTop(inner, inner.h / 2);
            const float column = widgets::lineHeight(theme::Font::FreqRow) * 5.5f;
            widgets::frequency({ first.x, first.y, column, first.h }, item.frequencyHz, false);
            const Opt<Annotation> notes = app.annotations.get(item.recordingId);
            const EffectiveStation station = effectiveStation(item, notes ? &*notes : nullptr);
            widgets::text({ first.x + column + m.space[1], first.y, first.w - column - m.space[1], first.h },
                theme::Font::Body, theme::TEXT, station.name.empty() ? "Sem emissora" : station.name);
            widgets::text(first, theme::Font::Meta, theme::TEXT,
                item.durationS ? formatDuration(*item.durationS) : "", widgets::Align::Right);
            if (item.startUtcMs) {
                widgets::text({ inner.x, inner.y, column, inner.h }, theme::Font::Meta, theme::TEXT_ON_FOCUS,
                    formatDate(*item.startUtcMs, item.utcOffsetMinutes) + " "
                        + formatTime(*item.startUtcMs, item.utcOffsetMinutes));
            }
            widgets::stars({ inner.x + column + m.space[1], inner.y, inner.w - column, inner.h },
                notes ? notes->rating : Opt<int>());
            auto kind = widgets::Chip::Neutral;
            std::string chip;
            if (item.state == RecordingState::Active) {
                kind = widgets::Chip::Recording;
                chip = "GRAVANDO";
            }
            else if (item.warnings & WarnAudioMissing) {
                kind = widgets::Chip::Error;
                chip = "SEM ÁUDIO";
            }
            else if (item.state == RecordingState::Incomplete) {
                kind = widgets::Chip::Warning;
                chip = "INCOMPLETA";
            }
            if (!chip.empty()) {
                widgets::chip(inner.x + inner.w - kit::chipWidth(chip, kind), inner.y + (inner.h - m.chip) / 2, chip, kind);
            }
        }
        widgets::scrollbar(rows, list.first, visible, app.results.size());
    }

    std::vector<Hint> hints() const override {
        return { { Action::Confirm, "Tocar" }, { Action::Filter, "Filtrar" }, { Action::Annotate, "Anotar" },
            { Action::Right, "Detalhes" }, { Action::Menu, "Menu" } };
    }

private:
    AppContext& app;
    widgets::ListState list;
    size_t visible = 1;
};

#define RADIOLOG_STUB __attribute__((weak))

}

RADIOLOG_STUB std::unique_ptr<IScreen> createLibraryScreen(AppContext& app) {
    return std::make_unique<StubLibrary>(app);
}
RADIOLOG_STUB std::unique_ptr<IScreen> createSessionsScreen(AppContext& app) {
    return std::make_unique<Placeholder>(app, "Sessões");
}
RADIOLOG_STUB std::unique_ptr<IScreen> createFiltersScreen(AppContext& app) {
    return std::make_unique<Placeholder>(app, "Filtros");
}
RADIOLOG_STUB std::unique_ptr<IScreen> createPlayerScreen(AppContext& app) {
    return std::make_unique<Placeholder>(app, "Player");
}
RADIOLOG_STUB std::unique_ptr<IScreen> createDetailsScreen(AppContext& app) {
    return std::make_unique<Placeholder>(app, "Detalhes");
}
RADIOLOG_STUB std::unique_ptr<IScreen> createAnnotationsScreen(AppContext& app) {
    return std::make_unique<Placeholder>(app, "Anotações");
}
RADIOLOG_STUB std::unique_ptr<IScreen> createSettingsScreen(AppContext& app) {
    return std::make_unique<Placeholder>(app, "Configurações");
}
RADIOLOG_STUB std::unique_ptr<IScreen> createKeyboard(AppContext& app, const std::string&, const std::string&,
    std::function<void(Opt<std::string>)> done) {
    struct Cancelled : Placeholder {
        Cancelled(AppContext& app, std::function<void(Opt<std::string>)> done)
            : Placeholder(app, "Teclado"), context(app), done(std::move(done)) {}
        bool handle(const ActionEvent& event) override {
            if (event.action == Action::Back && event.phase == Phase::Press) {
                auto reply = std::move(done);
                context.closeOverlay();
                if (reply) { reply(std::nullopt); }
            }
            return true;
        }
        AppContext& context;
        std::function<void(Opt<std::string>)> done;
    };
    return std::make_unique<Cancelled>(app, std::move(done));
}

}
