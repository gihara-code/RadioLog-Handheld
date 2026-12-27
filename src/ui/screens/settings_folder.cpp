#include "core/fs_util.h"
#include "core/sdrpp_folder.h"
#include "ui/kit.h"
#include "ui/screens/settings_parts.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

// Escolha da pasta das gravacoes. So pastas; o disco e lido na fila.

namespace radiolog {

namespace {

struct Listing {
    bool done = false;
    bool ok = false;
    std::vector<std::string> folders;
    int recordings = 0;             // arquivos .json
    std::string detected;           // pasta segundo o SDR++
};

std::string parentOf(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) { return "/"; }
    return path.substr(0, slash);
}

// Reticencias no meio: o fim do caminho importa mais.
std::string middle(const std::string& path, float width) {
    if (widgets::textWidth(theme::Font::Body, path) <= width) { return path; }
    const size_t head = path.find('/', 1);
    const std::string start = head == std::string::npos ? "" : path.substr(0, head);
    size_t at = head == std::string::npos ? 1 : head + 1;
    while (at < path.size()) {
        const std::string out = start + "/\xE2\x80\xA6" + path.substr(at);
        if (widgets::textWidth(theme::Font::Body, out) <= width) { return out; }
        at++;
        while (at < path.size() && ((unsigned char)path[at] & 0xC0) == 0x80) { at++; }
    }
    return path;
}

class FolderPicker : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    explicit FolderPicker(AppContext& app) : app(app), listing(std::make_shared<Listing>()) {}

    void enter(const Route&) override {
        path = app.settings.recordingsFolder;
        while (path.size() > 1 && path.back() == '/') { path.pop_back(); }
        open(path);
    }

    bool handle(const ActionEvent& event) override {
        if (asking) {
            if (event.phase != Phase::Press || event.modified) { return true; }
            if (event.action == Action::Left) { use = false; }
            else if (event.action == Action::Right) { use = true; }
            else if (event.action == Action::Back) { asking = false; }
            else if (event.action == Action::Confirm) {
                if (use) { choose(); }
                else { asking = false; }
            }
            return true;
        }
        const std::vector<std::string> entries = rows();
        if (list.handle(event, entries.size(), visible)) { return true; }
        if (event.phase != Phase::Press || event.modified) { return event.action != Action::Menu; }
        if (event.action == Action::Confirm && list.selected < entries.size()) {
            if (entries[list.selected].empty()) { chooseAuto(); }
            else { open(entries[list.selected] == ".." ? parentOf(path) : joinPath(path, entries[list.selected])); }
            return true;
        }
        if (event.action == Action::Filter && listing->done && listing->ok) {
            if (listing->recordings) { choose(); }
            else {
                asking = true;
                use = false;
            }
            return true;
        }
        return false;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        Rect inner = kit::sheet(area, "Pasta das gravações");
        widgets::text(kit::takeTop(inner, widgets::lineHeight(theme::Font::Body)), theme::Font::Body, theme::ACCENT,
            middle(path, inner.w));
        std::string count = "Lendo…";
        if (listing->done) {
            count = !listing->ok ? "Pasta inacessível"
                : listing->recordings == 0 ? "Nenhuma gravação encontrada aqui"
                : listing->recordings == 1 ? "1 gravação encontrada aqui"
                : std::to_string(listing->recordings) + " gravações encontradas aqui";
        }
        widgets::text(kit::takeTop(inner, widgets::lineHeight(theme::Font::Meta) + m.space[1]), theme::Font::Meta,
            listing->done && !listing->ok ? theme::BAD : theme::TEXT_MUTED, count);
        const std::vector<std::string> entries = rows();
        const float gap = m.space[0], step = m.rowMenu + gap;
        visible = std::max<size_t>(1, (size_t)((inner.h + gap) / step));
        list.clamp(entries.size(), visible);
        const float width = inner.w - (entries.size() > visible ? m.scrollbar + m.space[1] : 0);
        for (size_t i = list.first; i < entries.size() && i < list.first + visible; i++) {
            widgets::menuRow({ inner.x, inner.y + (i - list.first) * step, width, m.rowMenu },
                entries[i].empty() ? "Automática (SDR++)" : entries[i] == ".." ? ".. (subir)" : entries[i], "", i == list.selected, false, true);
        }
        widgets::scrollbar(inner, list.first, visible, entries.size());
        if (asking) {
            const float title = widgets::lineHeight(theme::Font::Title);
            const float body = 2 * widgets::lineHeight(theme::Font::Body);
            Rect box = kit::modal(title + body + m.space[3] + m.rowMenu);
            widgets::text(kit::takeTop(box, title), theme::Font::Title, theme::TEXT, "Usar esta pasta?");
            kit::paragraph(kit::takeTop(box, body), theme::Font::Body, theme::TEXT_MUTED,
                "Não há gravações nela. A biblioteca ficará vazia até o SDR++ gravar aqui.", 2);
            const Rect buttons = kit::takeBottom(box, m.rowMenu);
            const float w = (buttons.w - m.gap) / 2;
            kit::button({ buttons.x, buttons.y, w, buttons.h }, "Cancelar", !use);
            kit::button({ buttons.x + w + m.gap, buttons.y, w, buttons.h }, "Usar", use);
        }
    }

    std::vector<Hint> hints() const override {
        if (asking) {
            return { { Action::Left, "Escolher" }, { Action::Confirm, "Confirmar" }, { Action::Back, "Cancelar" } };
        }
        const std::vector<std::string> entries = rows();
        const bool onAuto = list.selected < entries.size() && entries[list.selected].empty();
        return { { Action::Confirm, onAuto ? "Escolher" : "Abrir" }, { Action::Filter, "Usar esta" }, { Action::Back, "Voltar" } };
    }

private:
    std::vector<std::string> rows() const {
        std::vector<std::string> out;
        if (path != "/") { out.push_back(".."); }
        out.push_back("");             // linha "Automatica"
        if (listing->done) { out.insert(out.end(), listing->folders.begin(), listing->folders.end()); }
        return out;
    }

    void open(const std::string& folder) {
        path = folder.empty() ? "/" : folder;
        list = {};
        listing = std::make_shared<Listing>();
        auto result = std::make_shared<Listing>();
        std::shared_ptr<Listing> holder = listing;
        AppContext* context = &app;
        const std::string target = path;
        kit::postUrgent(app, "settings-folder", false,
            [result, target](const std::atomic<bool>&) {
                namespace fs = std::filesystem;
                std::error_code error;
                fs::directory_iterator it(target, error);
                result->ok = !error;
                for (; !error && it != fs::directory_iterator(); it.increment(error)) {
                    if (it->path().extension() == ".json") { result->recordings++; }
                }
                if (result->ok) { result->folders = listDirectories(target); }
                result->detected = detectSdrppFolder(sdrppPortsDir(), Settings().recordingsFolder);
                result->done = true;
            },
            [context, holder, result] {
                *holder = *result;
                context->requestRedraw();
            });
    }

    void chooseAuto() {
        if (!listing->done) { return; }
        app.settings.folderAuto = true;
        app.settings.recordingsFolder = listing->detected;
        app.saveSettings();
        app.closeOverlay();
        app.toast("Pasta automática do SDR++", Tone::Ok);
    }

    void choose() {
        app.settings.folderAuto = false;
        app.settings.recordingsFolder = path;
        app.saveSettings();
        app.closeOverlay();
        app.toast("Pasta das gravações alterada", Tone::Ok);
    }

    AppContext& app;
    std::string path;
    std::shared_ptr<Listing> listing;
    widgets::ListState list;
    size_t visible = 1;
    bool asking = false, use = false;
};

}

std::unique_ptr<IScreen> createFolderPicker(AppContext& app) { return std::make_unique<FolderPicker>(app); }

}
