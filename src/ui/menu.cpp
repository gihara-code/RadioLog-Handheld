#include "core/csv_export.h"
#include "core/format.h"
#include "ui/screens/shared.h"
#include "ui/kit.h"

#include <algorithm>

// Menu contextual (START), escolha da exportacao CSV e ajuda dos controles.

namespace radiolog {

namespace {

enum class Command {
    NowPlaying, Details, Annotations, Session, Delete, Export, Refresh, Settings, Help, Quit,
    ExportAll, ExportFiltered, None
};

struct Entry {
    Command command = Command::None;
    std::string label, value;
    bool enabled = true;
    bool opens = false;
    bool divider = false;           // linha antes desta
    std::string reason;             // por que esta desabilitada
};

struct HelpLine {
    std::vector<Action> keys;
    std::string text;
};

std::vector<HelpLine> helpFor(ScreenId screen) {
    using A = Action;
    std::vector<HelpLine> lines;
    switch (screen) {
        case ScreenId::Library:
        case ScreenId::Sessions:
            lines = { { { A::Confirm }, "Tocar" }, { { A::Right }, "Detalhes ou partes" }, { { A::Filter }, "Filtros" },
                { { A::Annotate }, "Anotar" }, { { A::Back }, "Limpar filtros" },
                { { A::Previous, A::Next }, "Página" }, { { A::SectionPrevious, A::SectionNext }, "Grupo" },
                { { A::Alternate }, "Gravações / Sessões" } };
            break;
        case ScreenId::Player:
            lines = { { { A::Confirm }, "Tocar ou pausar" }, { { A::Left, A::Right }, "Buscar" },
                { { A::Up, A::Down }, "Passo da busca" }, { { A::Filter }, "Velocidade" }, { { A::Annotate }, "Anotar" },
                { { A::Previous, A::Next }, "Gravação ou parte" }, { { A::SectionPrevious, A::SectionNext }, "Marcador" },
                { { A::Alternate }, "Eventos" }, { { A::Alternate, A::Up }, "Zoom da onda" } };
            break;
        case ScreenId::Details:
            lines = { { { A::Up, A::Down }, "Rolar" }, { { A::Left, A::Right }, "Seção" }, { { A::Confirm }, "Tocar" },
                { { A::Annotate }, "Anotar" }, { { A::Previous, A::Next }, "Outra gravação" } };
            break;
        case ScreenId::Annotations:
            lines = { { { A::Confirm }, "Editar" }, { { A::Left, A::Right }, "Avaliação" },
                { { A::Filter }, "Limpar ou desfazer" }, { { A::Annotate }, "Repetir última" },
                { { A::Previous, A::Next }, "Outra gravação" } };
            break;
        default:
            lines = { { { A::Up, A::Down }, "Linha" }, { { A::Left, A::Right }, "Mudar valor" },
                { { A::Confirm }, "Abrir" }, { { A::Back }, "Voltar" } };
            break;
    }
    lines.push_back({ { A::Alternate, A::Confirm }, "Tocar ou pausar (qualquer tela)" });
    lines.push_back({ { A::Alternate, A::Left }, "Buscar (qualquer tela)" });
    lines.push_back({ { A::Alternate, A::Filter }, "Abrir o que está tocando" });
    lines.push_back({ { A::Alternate, A::Menu }, "Sair" });
    lines.push_back({ { A::Menu }, "Menu" });
    return lines;
}

std::unique_ptr<IScreen> createLocationChoice(AppContext& app, std::vector<size_t> items, bool includeDeleted);

void startExport(AppContext& app, std::vector<size_t> items, bool includeDeleted,
    CsvLocation location = CsvLocation::Ask) {
    struct Job {
        CatalogPtr view;
        std::vector<size_t> items;
        CsvResult result;
        bool includeDeleted = false;
        CsvLocation location = CsvLocation::Ask;
    };
    auto job = std::make_shared<Job>();
    job->view = app.view;
    job->items = std::move(items);
    job->includeDeleted = includeDeleted;
    job->location = location;
    app.toast("Exportando…", Tone::Ok);
    AppContext* context = &app;
    kit::postUrgent(app, "csv", false,
        [context, job](const std::atomic<bool>& cancel) {
            job->result = exportCsv(*job->view, context->catalog, context->annotations, job->items, cancel, {},
                job->includeDeleted, job->location);
        },
        [context, job] {
            const CsvResult& result = job->result;
            if (result.needsLocationChoice) {
                context->openOverlay(createLocationChoice(*context, job->items, job->includeDeleted));
                return;
            }
            if (!result.status) {
                context->toast(result.status.message, Tone::Error);
                return;
            }
            std::string text = "Exportadas " + std::to_string(result.rows) + " \xC2\xB7 " + result.fileName;
            if (result.skipped) { text = std::to_string(result.skipped) + " de fora \xC2\xB7 " + text; }
            context->toast(text, Tone::Ok);
        });
}

// Aviso antes de criar o arquivo quando alguma gravacao tem localizacao.
class LocationChoice : public ShellScreen {
public:
    LocationChoice(AppContext& app, std::vector<size_t> items, bool includeDeleted)
        : app(app), view(app.view), items(std::move(items)), includeDeleted(includeDeleted) {}

    bool usesSheet() const override { return true; }
    bool hidesToast() const override { return true; }     // o "Exportando…" fica para tras
    void enter(const Route&) override {}

    bool handle(const ActionEvent& event) override {
        if (list.handle(event, 2, 2)) { return true; }
        if (event.phase != Phase::Press || event.modified) { return true; }
        if (event.action == Action::Back || event.action == Action::Menu) { app.closeOverlay(); }
        else if (event.action == Action::Confirm) {
            const CsvLocation choice = list.selected == 1 ? CsvLocation::Include : CsvLocation::Omit;
            app.closeOverlay();
            // Os indices valem so para o catalogo em que foram escolhidos.
            if (view != app.view) { app.toast("A biblioteca mudou; exporte de novo", Tone::Warn); }
            else { startExport(app, items, includeDeleted, choice); }
        }
        return true;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        Rect inner = kit::sheet(area, "Há localização no CSV");
        const float step = m.rowMenu + m.space[0];
        widgets::menuRow({ inner.x, inner.y, inner.w, m.rowMenu }, "Exportar sem coordenadas", "",
            list.selected == 0, false, false);
        widgets::menuRow({ inner.x, inner.y + step, inner.w, m.rowMenu }, "Exportar com coordenadas", "",
            list.selected == 1, false, false);
        const Rect note = kit::takeBottom(inner, 4 * widgets::lineHeight(theme::Font::Meta) + m.space[1]);
        kit::paragraph(note, theme::Font::Meta, theme::TEXT_MUTED,
            "Gravações registram onde foram recebidas. Sem coordenadas também ficam de fora o nome do local e a localidade.",
            4);
    }

    std::vector<Hint> hints() const override {
        return { { Action::Confirm, "Exportar" }, { Action::Back, "Cancelar" } };
    }

private:
    AppContext& app;
    const CatalogPtr view;
    const std::vector<size_t> items;
    const bool includeDeleted;
    widgets::ListState list;
};

std::unique_ptr<IScreen> createLocationChoice(AppContext& app, std::vector<size_t> items, bool includeDeleted) {
    return std::make_unique<LocationChoice>(app, std::move(items), includeDeleted);
}

class MainMenu : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    MainMenu(AppContext& app, const std::string& metadataFile) : app(app), target(metadataFile) {}

    void enter(const Route&) override {
        origin = kit::currentScreen();
        build();
    }

    bool handle(const ActionEvent& event) override {
        if (mode == Mode::Help) {
            const size_t total = helpFor(origin).size();
            if (event.phase != Phase::Release && (event.action == Action::Up || event.action == Action::Down)) {
                const size_t last = total > visible ? total - visible : 0;
                if (event.action == Action::Up && list.first > 0) { list.first--; }
                if (event.action == Action::Down && list.first < last) { list.first++; }
                return true;
            }
        }
        else if (list.handle(event, entries.size(), visible)) {
            return true;
        }
        if (event.phase != Phase::Press || event.modified) { return true; }
        if (event.action == Action::Menu) {
            app.closeOverlay();
        }
        else if (event.action == Action::Back) {
            if (mode == Mode::Main) { app.closeOverlay(); }
            else {
                mode = Mode::Main;
                build();
            }
        }
        else if (event.action == Action::Confirm && mode != Mode::Help && list.selected < entries.size()
            && entries[list.selected].enabled) {
            run(entries[list.selected].command);
        }
        return true;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        const RecordingSummary* item = kit::findItem(app.view, target);
        const std::string title = mode == Mode::Help ? "Ajuda dos controles"
            : mode == Mode::Export ? "Exportar CSV"
            : item ? kit::itemTitle(*item) : "Menu";
        Rect inner = kit::sheet(area, title);
        if (mode == Mode::Help) {
            drawHelp(inner);
            return;
        }
        Rect note{};
        if (mode == Mode::Export) {
            note = kit::takeBottom(inner, 3 * widgets::lineHeight(theme::Font::Meta) + m.space[1]);
        }
        else if (list.selected < entries.size() && !entries[list.selected].reason.empty()) {
            note = kit::takeBottom(inner, 2 * widgets::lineHeight(theme::Font::Meta) + m.space[0]);
        }
        const float step = m.rowMenu + m.space[0];
        visible = std::max<size_t>(1, (size_t)((inner.h + m.space[0]) / step));
        list.clamp(entries.size(), visible);
        const bool scrolls = entries.size() > visible;
        const float width = inner.w - (scrolls ? m.scrollbar + m.space[1] : 0);
        float y = inner.y;
        for (size_t i = list.first; i < entries.size() && i < list.first + visible; i++) {
            const Entry& entry = entries[i];
            if (entry.divider && i != list.first) {
                widgets::fill({ inner.x, y - m.space[0] / 2 - 1, width, 2 }, theme::WAVE_IDLE);
            }
            widgets::menuRow({ inner.x, y, width, m.rowMenu }, entry.label, entry.value, i == list.selected, false,
                entry.opens, entry.enabled, entry.command == Command::Delete);
            y += step;
        }
        widgets::scrollbar(inner, list.first, visible, entries.size());
        if (note.h > 0) {
            const std::string text = mode == Mode::Export
                ? "O arquivo fica na pasta das gravações. Se houver localização, o app pergunta antes."
                : entries[list.selected].reason;
            kit::paragraph(note, theme::Font::Meta, theme::TEXT_MUTED, text, mode == Mode::Export ? 3 : 2);
        }
    }

    std::vector<Hint> hints() const override {
        if (mode == Mode::Help) { return { { Action::Up, "Rolar" }, { Action::Back, "Voltar" } }; }
        // O rodape diz o que A faz de fato.
        const Command command = list.selected < entries.size() ? entries[list.selected].command : Command::None;
        const char* verb = command == Command::Refresh ? "Atualizar" : command == Command::Quit ? "Sair"
            : command == Command::ExportAll || command == Command::ExportFiltered
                || (command == Command::Export && !app.query.hasFilters()) ? "Exportar" : "Abrir";
        return { { Action::Confirm, verb }, { Action::Back, "Voltar" } };
    }

private:
    enum class Mode { Main, Export, Help };

    void drawHelp(const Rect& inner) {
        const theme::Metrics& m = kit::metrics();
        const std::vector<HelpLine> lines = helpFor(origin);
        const float height = widgets::lineHeight(theme::Font::Body) + m.space[1];
        visible = std::max<size_t>(1, (size_t)(inner.h / height));
        const size_t last = lines.size() > visible ? lines.size() - visible : 0;
        list.first = std::min(list.first, last);
        const float keysWidth = inner.w * 0.36f;
        float y = inner.y;
        for (size_t i = list.first; i < lines.size() && i < list.first + visible; i++) {
            float x = inner.x;
            for (Action action : lines[i].keys) {
                const Button button = buttonFor(kit::controls(), action);
                const float w = kit::keyWidth(button);
                widgets::keyGlyph({ x, y, w, height }, button, kit::deviceProfile());
                x += w + m.space[1];
            }
            widgets::text({ inner.x + keysWidth, y, inner.w - keysWidth - m.scrollbar - m.space[1], height },
                theme::Font::Body, theme::TEXT, lines[i].text);
            y += height;
        }
        widgets::scrollbar(inner, list.first, visible, lines.size());
    }

    void build() {
        entries.clear();
        list = {};
        auto add = [&](Command command, const std::string& label, bool opens = true) -> Entry& {
            Entry entry;
            entry.command = command;
            entry.label = label;
            entry.opens = opens;
            entries.push_back(entry);
            return entries.back();
        };
        if (mode == Mode::Export) {
            const size_t total = app.view ? app.view->items.size() : 0;
            add(Command::ExportAll, "Todas", false).value = screens::countText(total);
            if (app.query.hasFilters()) {
                add(Command::ExportFiltered, "Filtradas", false).value = screens::countText(app.results.size());
                list.selected = 1;
            }
            return;
        }
        const RecordingSummary* item = kit::findItem(app.view, target);
        if (item) {
            add(Command::Details, "Detalhes");
            Entry& notes = add(Command::Annotations, "Anotações");
            if (item->recordingId.empty()) {
                notes.enabled = false;
                notes.reason = "Sem identificador no arquivo de dados: não dá para anotar.";
            }
            if (!item->sessionId.empty()) { add(Command::Session, "Ver sessão"); }
        }
        if (origin != ScreenId::Player && app.player.status().state != PlayState::Stopped) {
            add(Command::NowPlaying, "Tocando agora");
        }
        if (item) {
            const bool above = !entries.empty();
            Entry& remove = add(Command::Delete, "Excluir gravação…");
            remove.divider = above;
            if (item->state == RecordingState::Active) {
                remove.enabled = false;
                remove.reason = "Gravação em andamento no SDR++.";
            }
            else if (item->warnings & WarnUnreadable) {
                remove.enabled = false;
                remove.reason = "Dados ilegíveis: não dá para provar que a gravação terminou.";
            }
        }
        const size_t general = entries.size();
        add(Command::Export, "Exportar CSV", app.query.hasFilters());
        add(Command::Refresh, "Atualizar biblioteca", false);
        add(Command::Help, "Ajuda dos controles");
        add(Command::Settings, "Configurações");
        add(Command::Quit, "Sair", false);
        if (general > 0) { entries[general].divider = true; }
    }

    void run(Command command) {
        const RecordingSummary* item = kit::findItem(app.view, target);
        Route route;
        route.metadataFile = target;
        if (item) { route.sessionId = item->sessionId; }
        auto go = [&](ScreenId screen) {
            route.screen = screen;
            app.navigate(route); // fecha o menu
        };
        switch (command) {
            case Command::NowPlaying: {
                const std::string key = app.player.status().key;
                route = {};
                if (app.view) {
                    for (const RecordingSummary& other : app.view->items) {
                        if (other.metadataFile == key) {
                            route.metadataFile = other.metadataFile;
                            route.sessionId = other.sessionId;
                            break;
                        }
                    }
                }
                go(ScreenId::Player);
                break;
            }
            case Command::Details: go(ScreenId::Details); break;
            case Command::Annotations: go(ScreenId::Annotations); break;
            case Command::Session: go(ScreenId::Sessions); break;
            case Command::Delete: {
                std::unique_ptr<IScreen> dialog = createDeleteDialog(app, target);
                app.closeOverlay();
                app.openOverlay(std::move(dialog));
                break;
            }
            case Command::Export:
                if (app.query.hasFilters()) {
                    mode = Mode::Export;
                    build();
                    break;
                }
                [[fallthrough]];        // sem filtro nao ha o que escolher
            case Command::ExportAll: {
                Query all;
                all.sort = app.query.sort;
                all.descending = app.query.descending;
                std::vector<size_t> items = runQuery(*app.view, app.annotations, all);
                app.closeOverlay();
                startExport(app, std::move(items), true);    // "Todas": tambem as excluidas
                break;
            }
            case Command::ExportFiltered:
                app.closeOverlay();
                startExport(app, app.results, false);
                break;
            case Command::Refresh:
                app.closeOverlay();
                app.requestScan();
                app.toast("Atualizando a biblioteca", Tone::Ok);
                break;
            case Command::Settings: go(ScreenId::Settings); break;
            case Command::Help:
                mode = Mode::Help;
                list = {};
                break;
            case Command::Quit: kit::requestQuit(); break;
            case Command::None: break;
        }
    }

    AppContext& app;
    const std::string target;
    ScreenId origin = ScreenId::Library;
    Mode mode = Mode::Main;
    std::vector<Entry> entries;
    widgets::ListState list;
    size_t visible = 1;
};

}

std::unique_ptr<IScreen> createMainMenu(AppContext& app, const std::string& metadataFile) {
    return std::make_unique<MainMenu>(app, metadataFile);
}

}
