#include "ui/selector.h"

#include "core/format.h"

#include <algorithm>
#include <cmath>

namespace radiolog {

namespace {

constexpr size_t RECENT = 5;

struct Entry {
    bool header = false;
    std::string value;              // ou o titulo do grupo
    std::string note;               // origem da sugestao
};

class Selector : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    Selector(AppContext& app, SelectorOptions options)
        : app(app), options(std::move(options)), alive(std::make_shared<bool>(true)) {}

    void enter(const Route&) override {
        build();
        // Foco no valor atual ou no primeiro item.
        selected = 0;
        move(1, true);
    }

    bool handle(const ActionEvent& event) override {
        if (event.phase == Phase::Release || event.modified) { return event.action != Action::Menu; }
        const bool press = event.phase == Phase::Press;
        switch (event.action) {
            case Action::Up: move(-1, press); return true;
            case Action::Down: move(1, press); return true;
            case Action::Previous:
            case Action::Next:
                for (size_t i = 1; i < std::max<size_t>(visibleRows, 2); i++) {
                    move(event.action == Action::Next ? 1 : -1, false);
                }
                return true;
            case Action::SectionPrevious: jumpLetter(-1); return true;
            case Action::SectionNext: jumpLetter(1); return true;
            default: break;
        }
        if (!press) { return true; }
        const Entry* entry = selected < entries.size() && !entries[selected].header ? &entries[selected] : nullptr;
        switch (event.action) {
            case Action::Confirm:
                if (entry) { choose(entry->value); }
                return true;
            case Action::Filter:
                type();
                return true;
            case Action::Annotate:
                if (entry) {
                    const std::string value = entry->value;
                    app.annotations.setFavorite(options.field, value, !isFavorite(value));
                    rebuild(value);
                }
                return true;
            case Action::Back:
                return false;       // o shell fecha
            default:
                return event.action != Action::Menu;
        }
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        Rect inner = kit::sheet(area, options.title);
        if (entries.empty()) {
            widgets::message(inner, "Nada usado ainda", "Use Digitar para escrever o primeiro valor.");
            return;
        }
        const float gap = m.space[0];
        const float headerH = widgets::lineHeight(theme::Font::Meta) + m.space[1];
        const float rowH = m.rowMenu;
        auto height = [&](size_t i) { return (entries[i].header ? headerH : rowH) + gap; };

        // Rola o suficiente para o item focado (e o titulo do seu grupo).
        first = std::min(first, entries.size() - 1);
        if (selected <= first) { first = selected && entries[selected - 1].header ? selected - 1 : selected; }
        for (;;) {
            float used = 0;
            for (size_t i = first; i <= selected; i++) { used += height(i); }
            if (used - gap <= inner.h || first >= selected) { break; }
            first++;
        }
        const float width = inner.w - m.scrollbar - m.space[1];
        float y = inner.y;
        size_t drawn = 0;
        for (size_t i = first; i < entries.size(); i++) {
            const Entry& entry = entries[i];
            const float h = entry.header ? headerH : rowH;
            if (y + h > inner.y + inner.h + 0.5f) { break; }
            if (entry.header) {
                widgets::text({ inner.x, y, width, h }, theme::Font::Meta, theme::TEXT_MUTED, entry.value);
            }
            else {
                drawRow({ inner.x, y, width, h }, entry, i == selected);
            }
            y += h + gap;
            drawn++;
        }
        visibleRows = std::max<size_t>(drawn, 2);
        widgets::scrollbar(inner, first, drawn, entries.size());
    }

    std::vector<Hint> hints() const override {
        std::vector<Hint> out{ { Action::Confirm, options.multiple ? "Marcar" : "Escolher" },
            { Action::Filter, "Digitar" } };
        const bool favorite = selected < entries.size() && !entries[selected].header
            && isFavorite(entries[selected].value);
        out.push_back({ Action::Annotate, favorite ? "Desfavoritar" : "Favorito" });
        out.push_back({ Action::Back, options.multiple ? "Concluir" : "Voltar" });
        return out;
    }

private:
    void drawRow(const Rect& row, const Entry& entry, bool focused) {
        const theme::Metrics& m = kit::metrics();
        widgets::row(row, false, focused);
        Rect inner = kit::inset(row, m.space[2], 0);
        const float mark = std::floor(m.font[(int)theme::Font::Body] * 0.8f);
        const bool chosen = isSelected(entry.value);
        if (options.multiple || chosen) {
            const Rect box{ inner.x, inner.y + (inner.h - mark) / 2, mark, mark };
            if (options.multiple) {
                if (chosen) { widgets::fill(box, theme::ACCENT, m.radiusSm); }
                else { kit::stroke(box, theme::TEXT_MUTED, m.radiusSm, 2.0f); }
            }
            if (chosen) {
                const uint32_t ink = options.multiple ? theme::ACCENT_INK : theme::ACCENT;
                kit::line(box.x + mark * 0.2f, box.y + mark * 0.52f, box.x + mark * 0.42f, box.y + mark * 0.75f, ink, 2.5f);
                kit::line(box.x + mark * 0.42f, box.y + mark * 0.75f, box.x + mark * 0.82f, box.y + mark * 0.28f, ink, 2.5f);
            }
            inner.x += mark + m.space[2];
            inner.w -= mark + m.space[2];
        }
        if (isFavorite(entry.value)) {
            const float size = std::floor(m.font[(int)theme::Font::Meta] * 0.78f);
            widgets::stars({ inner.x + inner.w - size, inner.y, size, inner.h }, 1);
            inner.w -= size + m.space[2];
        }
        if (!entry.note.empty()) {
            const float w = widgets::textWidth(theme::Font::Meta, entry.note);
            widgets::text({ inner.x + inner.w - w, inner.y, w + 1, inner.h }, theme::Font::Meta,
                focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED, entry.note);
            inner.w -= w + m.space[2];
        }
        widgets::text(inner, theme::Font::Body, theme::TEXT, entry.value);
    }

    bool isSelected(const std::string& value) const {
        return std::find(options.selected.begin(), options.selected.end(), value) != options.selected.end();
    }

    bool isFavorite(const std::string& value) const {
        for (const Suggestion& s : suggestions) {
            if (s.favorite && s.value == value) { return true; }
        }
        return false;
    }

    void build() {
        entries.clear();
        suggestions = app.annotations.suggestions(options.field);
        std::vector<std::string> seen;
        auto group = [&](const std::string& title, const std::vector<std::pair<std::string, std::string>>& values) {
            bool first = true;
            for (const auto& value : values) {
                const std::string folded = foldText(value.first);
                if (value.first.empty() || std::find(seen.begin(), seen.end(), folded) != seen.end()) { continue; }
                if (first) { entries.push_back({ true, title, "" }); }
                first = false;
                seen.push_back(folded);
                entries.push_back({ false, value.first, value.second });
            }
        };
        std::vector<std::pair<std::string, std::string>> values;
        for (const std::string& value : options.selected) { values.push_back({ value, "" }); }
        group(options.multiple ? "Marcadas" : "Valor atual", values);
        group("Sugestões desta gravação", options.context);

        values.clear();
        for (const Suggestion& s : suggestions) {
            if (s.favorite) { values.push_back({ s.value, "" }); }
        }
        group("Favoritos", values);

        std::vector<Suggestion> recent = suggestions;
        std::stable_sort(recent.begin(), recent.end(),
            [](const Suggestion& a, const Suggestion& b) { return a.lastUsedUtcMs > b.lastUsedUtcMs; });
        values.clear();
        for (const Suggestion& s : recent) {
            if (s.lastUsedUtcMs && values.size() < RECENT) { values.push_back({ s.value, "" }); }
        }
        const bool masculine = options.field == SuggestionField::Country
            || options.field == SuggestionField::Language;
        group(masculine ? "Usados recentemente" : "Usadas recentemente", values);

        std::vector<std::pair<std::string, std::string>> all;
        for (const Suggestion& s : suggestions) { all.push_back({ s.value, "" }); }
        if (options.catalog) {
            for (const std::string& name : *options.catalog) { all.push_back({ name, "" }); }
        }
        std::stable_sort(all.begin(), all.end(),
            [](const auto& a, const auto& b) { return foldText(a.first) < foldText(b.first); });
        allStart = entries.size();
        group(masculine ? "Todos (A-Z)" : "Todas (A-Z)", all);
    }

    void rebuild(const std::string& keep) {
        build();
        selected = 0;
        for (size_t i = 0; i < entries.size(); i++) {
            if (!entries[i].header && entries[i].value == keep) {
                selected = i;
                return;
            }
        }
        move(1, true);
    }

    // Um item para cima ou para baixo, pulando os titulos.
    void move(int direction, bool wrap) {
        if (entries.empty()) { return; }
        const int total = (int)entries.size();
        int at = (int)selected;
        for (int n = 0; n < total; n++) {
            at += direction;
            if (at < 0 || at >= total) {
                if (!wrap) { return; }
                at = (at + total) % total;
            }
            if (!entries[at].header) {
                selected = (size_t)at;
                return;
            }
        }
    }

    void jumpLetter(int direction) {
        if (selected >= entries.size()) { return; }
        auto initial = [&](size_t i) {
            const std::string folded = foldText(entries[i].value);
            return folded.empty() ? '\0' : folded[0];
        };
        if (selected < allStart) {
            if (direction > 0 && allStart + 1 < entries.size()) { selected = allStart + 1; }
            return;
        }
        const char letter = initial(selected);
        const int total = (int)entries.size();
        for (int i = (int)selected + direction; i > (int)allStart && i < total; i += direction) {
            if (!entries[i].header && initial((size_t)i) != letter) {
                size_t at = (size_t)i;
                // Para tras: vai ao primeiro da letra.
                while (direction < 0 && at > allStart + 1 && initial(at - 1) == initial(at)) { at--; }
                selected = at;
                return;
            }
        }
    }

    void choose(const std::string& value) {
        if (!options.multiple) {
            options.apply({ value });
            app.closeOverlay();
            return;
        }
        auto it = std::find(options.selected.begin(), options.selected.end(), value);
        if (it != options.selected.end()) { options.selected.erase(it); }
        else { options.selected.push_back(value); }
        options.apply(options.selected);
        rebuild(value);
    }

    void type() {
        const std::string initial = !options.multiple && !options.selected.empty() ? options.selected.front() : "";
        std::weak_ptr<bool> token = alive;
        // O titulo define limites e sugestoes do teclado.
        app.editText(options.multiple ? "Etiqueta" : options.title, initial, [this, token](Opt<std::string> text) {
            if (!token.lock() || !text) { return; }
            if (!options.multiple) {
                options.apply(text->empty() ? std::vector<std::string>{} : std::vector<std::string>{ *text });
                app.closeOverlay();
                return;
            }
            if (!text->empty() && !isSelected(*text)) {
                options.selected.push_back(*text);
                options.apply(options.selected);
            }
            rebuild(*text);
        });
    }

    AppContext& app;
    SelectorOptions options;
    std::shared_ptr<bool> alive;
    std::vector<Suggestion> suggestions;
    std::vector<Entry> entries;
    size_t selected = 0, first = 0, allStart = 0, visibleRows = 8;
};

}

std::unique_ptr<IScreen> createSelector(AppContext& app, SelectorOptions options) {
    return std::make_unique<Selector>(app, std::move(options));
}

}
