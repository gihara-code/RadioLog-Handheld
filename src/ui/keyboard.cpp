#include "core/annotations.h"
#include "core/format.h"
#include "ui/kit.h"

#include <algorithm>
#include <cmath>

// Teclado virtual (design-system 5.4). O titulo recebido define o limite e a
// origem das sugestoes.

namespace radiolog {

namespace {

constexpr int COLUMNS = 10, ROWS = 4;
constexpr int CLEAR_HOLD_MS = 800;

const char* const PAGES[3][ROWS] = {
    { "1 2 3 4 5 6 7 8 9 0", "q w e r t y u i o p", "a s d f g h j k l ç", "z x c v b n m , . -" },
    { "á à â ã é ê í ó ô õ", "ú ü ç ñ è ë ì î ò ö", "ä å ï ù û ý ø æ œ ß", "ª º ° § ¿ ¡ « » · ´" },
    { "1 2 3 4 5 6 7 8 9 0", "! ? @ # $ % & * ( )", "_ + = / \\ | < > [ ]", "{ } : ; ' \" ~ ^ , ." },
};

// Grupos de acentos percorridos com SELECT.
const char* const ACCENTS[] = { "a á à â ã ä", "e é ê è ë", "i í ì î ï", "o ó ô õ ò ö", "u ú ü ù û", "c ç", "n ñ" };

std::vector<std::string> words(const char* line) {
    std::vector<std::string> out;
    const std::string text = line;
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find(' ', start);
        if (end == std::string::npos) { end = text.size(); }
        out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

// Maiuscula de ASCII e Latin-1.
std::string upper(const std::string& c) {
    std::string out = c;
    if (out.size() == 1 && out[0] >= 'a' && out[0] <= 'z') { out[0] = (char)(out[0] - 32); }
    else if (out.size() == 2 && (unsigned char)out[0] == 0xC3) {
        const unsigned char b = (unsigned char)out[1];
        if (b >= 0xA0 && b <= 0xBE && b != 0xB7) { out[1] = (char)(b - 0x20); }
    }
    else if (c == "œ") { out = "Œ"; }
    return out;
}

size_t previousChar(const std::string& s, size_t at) {
    if (at == 0) { return 0; }
    at--;
    while (at > 0 && ((unsigned char)s[at] & 0xC0) == 0x80) { at--; }
    return at;
}

size_t nextChar(const std::string& s, size_t at) {
    if (at >= s.size()) { return s.size(); }
    at++;
    while (at < s.size() && ((unsigned char)s[at] & 0xC0) == 0x80) { at++; }
    return at;
}

size_t length(const std::string& s) {
    size_t n = 0;
    for (char c : s) {
        if (((unsigned char)c & 0xC0) != 0x80) { n++; }
    }
    return n;
}

class Keyboard : public ShellScreen {
public:
    Keyboard(AppContext& app, const std::string& title, const std::string& initial,
        std::function<void(Opt<std::string>)> done)
        : app(app), title_(title), initial(initial), text(initial), cursor(initial.size()), done(std::move(done)) {
        multiline = title.find("Coment") != std::string::npos;
        limit = multiline ? 2000 : title.find("Etiqueta") != std::string::npos ? 32 : 80;
        SuggestionField field{};
        bool suggests = true;
        if (title.find("Emissora") != std::string::npos) { field = SuggestionField::Station; }
        else if (title.find("Etiqueta") != std::string::npos) { field = SuggestionField::Tag; }
        else if (title.find("País") != std::string::npos) { field = SuggestionField::Country; }
        else if (title.find("Idioma") != std::string::npos) { field = SuggestionField::Language; }
        else { suggests = false; }
        if (suggests) {
            for (const Suggestion& s : app.annotations.suggestions(field)) { words_.push_back(s.value); }
            const std::vector<std::string>* catalog = field == SuggestionField::Country ? &countryNames()
                : field == SuggestionField::Language ? &languageNames() : nullptr;
            if (catalog) { words_.insert(words_.end(), catalog->begin(), catalog->end()); }
        }
        autoShift();
    }

    void enter(const Route&) override {}
    bool allowsGlobalCombos() const override { return false; }

    bool wantsRepeat(Action action) const override {
        return action == Action::Up || action == Action::Down || action == Action::Left || action == Action::Right
            || action == Action::Previous || action == Action::Next || action == Action::Filter;
    }

    bool handle(const ActionEvent& event) override {
        if (event.phase == Phase::Release) { return true; }
        const bool press = event.phase == Phase::Press;
        if (asking) {
            if (!press) { return true; }
            if (event.action == Action::Left) { discard = false; }
            else if (event.action == Action::Right) { discard = true; }
            else if (event.action == Action::Back) { asking = false; }
            else if (event.action == Action::Confirm) {
                if (discard) { finish(std::nullopt); }
                else { asking = false; }
            }
            return true;
        }
        const std::vector<std::string> matches = suggestions();
        const int top = matches.empty() ? 0 : -1;
        switch (event.action) {
            case Action::Up:
                row--;
                if (row < top) { row = ROWS - 1; }
                if (row < 0) { suggestion = 0; }
                break;
            case Action::Down:
                row++;
                if (row >= ROWS) { row = top; suggestion = 0; }
                break;
            case Action::Left:
            case Action::Right: {
                const int d = event.action == Action::Right ? 1 : -1;
                if (row < 0) {
                    const int n = (int)matches.size();
                    suggestion = (suggestion + d + n) % std::max(1, n);
                }
                else { column = (column + d + COLUMNS) % COLUMNS; }
                break;
            }
            case Action::Confirm:
                if (!press) { break; }
                if (row < 0) {
                    if (suggestion < (int)matches.size()) { finish(matches[suggestion]); }
                }
                else { insert(keyAt(row, column)); }
                break;
            case Action::Filter:        // apagar; segurado 0,8 s limpa tudo
                if (!press && event.heldMs >= CLEAR_HOLD_MS) {
                    text.clear();
                    cursor = 0;
                    autoShift();
                }
                else if (cursor > 0) {
                    const size_t from = previousChar(text, cursor);
                    text.erase(from, cursor - from);
                    cursor = from;
                    autoShift();
                }
                break;
            case Action::Annotate:
                if (press) { insert(" "); }
                break;
            case Action::Previous: cursor = previousChar(text, cursor); break;
            case Action::Next: cursor = nextChar(text, cursor); break;
            case Action::SectionPrevious:
                if (press) { shift = (shift + 1) % 3; }
                break;
            case Action::SectionNext:
                if (press) { page = (page + 1) % 3; }
                break;
            case Action::Alternate:
                if (press) { cycleAccent(); }
                break;
            case Action::Menu:
                if (press) { finish(text); }
                break;
            case Action::Back:
                if (!press) { break; }
                if (text != initial) {
                    asking = true;
                    discard = false;
                }
                else { finish(std::nullopt); }
                break;
            default: break;
        }
        return true;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        widgets::fill(area, theme::BG_CANVAS);
        const UiProfile profile = kit::profile();
        const float keyW = profile == UiProfile::FullHd ? 132.0f : profile == UiProfile::Wide ? 88.0f : 56.0f;
        const float keyH = profile == UiProfile::FullHd ? 104.0f : profile == UiProfile::Wide ? 72.0f : 54.0f;
        const float gap = profile == UiProfile::FullHd ? 12.0f : profile == UiProfile::Wide ? 8.0f : 6.0f;
        const float width = COLUMNS * keyW + (COLUMNS - 1) * gap;
        const float left = std::floor(area.x + (area.w - width) / 2);

        const std::vector<std::string> matches = suggestions();
        if (matches.empty() && row < 0) { row = 0; }
        const float line = widgets::lineHeight(theme::Font::Body);
        const int lines = multiline ? 3 : 1;
        const float fieldH = lines * line + 2 * m.space[1];
        const float chipsH = m.chip + m.space[2];
        const float keysH = ROWS * keyH + (ROWS - 1) * gap;
        const float captionH = widgets::lineHeight(theme::Font::Meta);
        const bool hasChips = !words_.empty();
        const float legendH = m.chip + m.space[2];
        const float height = captionH + fieldH + (hasChips ? chipsH : m.space[2]) + keysH + legendH;
        float y = std::floor(area.y + std::max(0.0f, (area.h - height) / 2));

        widgets::text({ left, y, width * 0.75f, captionH }, theme::Font::Meta, theme::TEXT_MUTED, title_);
        const size_t used = length(text);
        std::string info = shift == 2 ? "CAIXA ALTA" : shift == 1 ? "Maiúscula" : "";
        if (used * 5 >= limit * 4) {
            info += (info.empty() ? "" : " \xC2\xB7 ") + std::to_string(used) + "/" + std::to_string(limit);
        }
        widgets::text({ left, y, width, captionH }, theme::Font::Meta, used >= limit ? theme::WARN : theme::ACCENT,
            info, widgets::Align::Right);
        y += captionH;

        drawField({ left, y, width, fieldH }, lines);
        y += fieldH;

        if (hasChips) {
            float x = left;
            const float cy = y + (chipsH - m.chip) / 2;
            for (size_t i = 0; i < matches.size(); i++) {
                const float w = std::min(width / 2, widgets::textWidth(theme::Font::Meta, matches[i]) + 2 * m.space[2]);
                if (x + w > left + width) { break; }
                const Rect chip{ x, cy, w, m.chip };
                const bool focus = row < 0 && (int)i == suggestion;
                widgets::fill(chip, focus ? theme::BG_FOCUS : theme::BG_RAISED, m.radiusSm);
                if (focus) { kit::stroke(chip, theme::ACCENT, m.radiusSm, m.focusBorder); }
                widgets::text(kit::inset(chip, m.space[1], 0), theme::Font::Meta, theme::TEXT, matches[i],
                    widgets::Align::Center);
                x += w + gap;
            }
            if (matches.empty()) {
                widgets::text({ left, cy, width, m.chip }, theme::Font::Meta, theme::TEXT_MUTED, "Sem sugestões");
            }
            y += chipsH;
        }
        else { y += m.space[2]; }
        drawLegend({ left, y + keysH + m.space[2], width, m.chip });

        for (int r = 0; r < ROWS; r++) {
            for (int c = 0; c < COLUMNS; c++) {
                const Rect key{ left + c * (keyW + gap), y + r * (keyH + gap), keyW, keyH };
                const bool focus = r == row && c == column;
                widgets::row(key, false, focus);
                widgets::text(key, theme::Font::Title, theme::TEXT, keyAt(r, c), widgets::Align::Center);
            }
        }

        if (asking) {
            const float title = widgets::lineHeight(theme::Font::Title);
            Rect inner = kit::modal(title + m.space[3] + m.rowMenu);
            widgets::text(kit::takeTop(inner, title), theme::Font::Title, theme::TEXT, "Descartar texto?",
                widgets::Align::Center);
            const Rect buttons = kit::takeBottom(inner, m.rowMenu);
            const float w = (buttons.w - m.gap) / 2;
            kit::button({ buttons.x, buttons.y, w, buttons.h }, "Continuar", !discard);
            kit::button({ buttons.x + w + m.gap, buttons.y, w, buttons.h }, "Descartar", discard);
        }
    }

    std::vector<Hint> hints() const override {
        if (asking) {
            return { { Action::Left, "Escolher" }, { Action::Confirm, "Confirmar" }, { Action::Back, "Continuar" } };
        }
        return { { Action::Filter, "Apagar (segure: tudo)" }, { Action::Annotate, "Espaço" },
            { Action::Menu, "OK" }, { Action::Back, "Cancelar" } };
    }

private:
    // O que fazem os botoes de cima; a pagina de acentos ou simbolos em destaque.
    void drawLegend(const Rect& rect) const {
        const theme::Metrics& m = kit::metrics();
        struct Item {
            std::vector<Action> keys;
            const char* text;
            bool active;
        };
        const Item items[] = { { { Action::SectionPrevious }, "Aa", shift != 0 },
            { { Action::SectionNext }, "áé #?", page != 0 }, { { Action::Alternate }, "acento", false },
            { { Action::Previous, Action::Next }, "cursor", false } };
        auto keyWidth = [&](Action action) { return kit::keyWidth(buttonFor(kit::controls(), action)); };
        float total = -m.space[3];
        for (const Item& item : items) {
            for (Action action : item.keys) { total += keyWidth(action) + m.space[0]; }
            total += widgets::textWidth(theme::Font::Meta, item.text) + m.space[3];
        }
        float x = rect.x + std::max(0.0f, std::floor((rect.w - total) / 2));
        for (const Item& item : items) {
            for (Action action : item.keys) {
                const float w = keyWidth(action);
                widgets::keyGlyph({ x, rect.y, w, rect.h }, buttonFor(kit::controls(), action), kit::deviceProfile());
                x += w + m.space[0];
            }
            const float w = widgets::textWidth(theme::Font::Meta, item.text);
            widgets::text({ x, rect.y, w + 1, rect.h }, theme::Font::Meta,
                item.active ? theme::ACCENT : theme::TEXT_MUTED, item.text);
            x += w + m.space[3];
        }
    }
    std::string keyAt(int r, int c) const {
        const std::vector<std::string> keys = words(PAGES[page][r]);
        if (c >= (int)keys.size()) { return ""; }
        return shift ? upper(keys[c]) : keys[c];
    }

    void insert(const std::string& value) {
        if (value.empty() || length(text) >= limit) { return; }
        text.insert(cursor, value);
        cursor += value.size();
        if (shift == 1) { shift = 0; }
        autoShift();
    }

    // Maiuscula automatica no inicio do texto e apos ponto.
    void autoShift() {
        if (shift == 2) { return; }
        const bool start = cursor == 0 || (cursor >= 2 && text.compare(cursor - 2, 2, ". ") == 0);
        shift = start ? 1 : 0;
    }

    void cycleAccent() {
        if (cursor == 0) { return; }
        const size_t from = previousChar(text, cursor);
        const std::string last = text.substr(from, cursor - from);
        for (const char* group : ACCENTS) {
            const std::vector<std::string> forms = words(group);
            for (size_t i = 0; i < forms.size(); i++) {
                const bool small = forms[i] == last, big = upper(forms[i]) == last;
                if (!small && !big) { continue; }
                const std::string& next = forms[(i + 1) % forms.size()];
                const std::string value = small ? next : upper(next);
                text.replace(from, cursor - from, value);
                cursor = from + value.size();
                return;
            }
        }
    }

    std::vector<std::string> suggestions() const {
        std::vector<std::string> out;
        if (words_.empty()) { return out; }
        const std::string prefix = foldText(text);
        for (const std::string& word : words_) {
            const std::string folded = foldText(word);
            if (folded.compare(0, prefix.size(), prefix) != 0 || word == text) { continue; }
            // "portugues" digitado antes e o da lista ISO contam como um so.
            const bool repeated = std::any_of(out.begin(), out.end(),
                [&](const std::string& other) { return foldText(other) == folded; });
            if (!repeated) { out.push_back(word); }
            if (out.size() == 4) { break; }
        }
        return out;
    }

    // Quebra por largura, guardando o inicio de cada linha.
    std::vector<size_t> wrap(float width) const {
        std::vector<size_t> starts{ 0 };
        size_t lineStart = 0, lastSpace = 0;
        for (size_t at = 0; at < text.size();) {
            const size_t next = nextChar(text, at);
            if (widgets::textWidth(theme::Font::Body, text.substr(lineStart, next - lineStart)) > width) {
                lineStart = lastSpace > lineStart ? lastSpace : at;
                starts.push_back(lineStart);
            }
            if (text[at] == ' ') { lastSpace = next; }
            at = next;
        }
        return starts;
    }

    void drawField(const Rect& box, int lines) {
        const theme::Metrics& m = kit::metrics();
        widgets::fill(box, theme::BG_ROW, m.radiusMd);
        kit::stroke(box, theme::ACCENT, m.radiusMd, 1.0f);
        const Rect inner = kit::inset(box, m.space[2], m.space[1]);
        const float height = widgets::lineHeight(theme::Font::Body);
        const float caret = std::max(2.0f, m.focusBorder);
        if (lines == 1) {
            // Janela que mantem o cursor visivel.
            size_t start = 0;
            while (start < cursor
                && widgets::textWidth(theme::Font::Body, text.substr(start, cursor - start)) > inner.w - caret) {
                start = nextChar(text, start);
            }
            size_t end = start;
            while (end < text.size() && widgets::textWidth(theme::Font::Body,
                text.substr(start, nextChar(text, end) - start)) <= inner.w - caret) {
                end = nextChar(text, end);
            }
            widgets::text({ inner.x, inner.y, inner.w, height }, theme::Font::Body, theme::TEXT,
                text.substr(start, end - start));
            const float x = widgets::textWidth(theme::Font::Body, text.substr(start, cursor - start));
            widgets::fill({ inner.x + x, inner.y + 2, caret, height - 4 }, theme::ACCENT);
            return;
        }
        const std::vector<size_t> starts = wrap(inner.w - caret);
        size_t at = 0;
        for (size_t i = 0; i < starts.size(); i++) {
            if (starts[i] <= cursor) { at = i; }
        }
        const size_t top = at >= (size_t)lines ? at - lines + 1 : 0;
        for (size_t i = top; i < starts.size() && i < top + lines; i++) {
            const size_t end = i + 1 < starts.size() ? starts[i + 1] : text.size();
            const float y = inner.y + (i - top) * height;
            widgets::text({ inner.x, y, inner.w + m.space[1], height }, theme::Font::Body, theme::TEXT,
                text.substr(starts[i], end - starts[i]));
            if (i == at) {
                const float x = widgets::textWidth(theme::Font::Body, text.substr(starts[i], cursor - starts[i]));
                widgets::fill({ inner.x + x, y + 2, caret, height - 4 }, theme::ACCENT);
            }
        }
    }

    // Fecha antes de responder: done pode abrir ou fechar outro overlay.
    void finish(Opt<std::string> result) {
        auto reply = std::move(done);
        done = nullptr;
        app.closeOverlay();
        if (reply) { reply(std::move(result)); }
    }

    AppContext& app;
    const std::string title_, initial;
    std::string text;
    size_t cursor;
    std::function<void(Opt<std::string>)> done;
    std::vector<std::string> words_;    // fonte das sugestoes
    bool multiline = false;
    size_t limit = 80;
    int row = 1, column = 0, suggestion = 0, page = 0, shift = 0;
    bool asking = false, discard = false;
};

}

std::unique_ptr<IScreen> createKeyboard(AppContext& app, const std::string& title, const std::string& initial,
    std::function<void(Opt<std::string>)> done) {
    return std::make_unique<Keyboard>(app, title, initial, std::move(done));
}

}
