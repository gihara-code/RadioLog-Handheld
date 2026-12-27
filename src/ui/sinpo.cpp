#include "ui/sinpo.h"

#include "ui/screens/annotations_shared.h"

#include <algorithm>
#include <cmath>

namespace radiolog {

namespace {

const char* const LETTERS[5] = { "S", "I", "N", "P", "O" };
const char* const NAMES[5] = { "Sinal", "Interf.", "Ruído", "Propag.", "Geral" };

const char* meaning(int field, int value) {
    static const char* const signal[5] = { "quase inaudível", "fraco", "regular", "bom", "excelente" };
    static const char* const trouble[5] = { "extremo(a)", "severo(a)", "moderado(a)", "leve", "nenhum(a)" };
    static const char* const overall[5] = { "inutilizável", "ruim", "regular", "bom", "excelente" };
    const char* const* table = field == 0 ? signal : field == 4 ? overall : trouble;
    return table[value - 1];
}

const char* const SUBJECT[5] = { "Sinal", "Interferência", "Ruído", "Problemas de propagação", "Avaliação geral" };

class Sinpo : public ShellScreen {
public:
    Sinpo(AppContext& app, const std::array<Opt<int>, 5>& value,
        std::function<void(const std::array<Opt<int>, 5>&)> change)
        : app(app), value(value), change(std::move(change)) {}

    void enter(const Route&) override {}
    bool allowsGlobalCombos() const override { return false; }

    bool handle(const ActionEvent& event) override {
        if (event.phase == Phase::Release) { return true; }
        const bool press = event.phase == Phase::Press;
        Opt<int>& now = value[column];
        switch (event.action) {
            case Action::Left: column = std::max(0, column - 1); break;
            case Action::Right: column = std::min(4, column + 1); break;
            case Action::Up: set(now ? std::min(5, *now + 1) : 3); break;
            case Action::Down:
                if (now) { set(*now > 1 ? Opt<int>(*now - 1) : Opt<int>()); }
                break;
            case Action::Filter:
                if (press) { set(std::nullopt); }
                break;
            case Action::Confirm:
            case Action::Back:
                if (press) { app.closeOverlay(); }
                break;
            default: break;
        }
        return true;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        widgets::fill(area, theme::BG_CANVAS);
        const UiProfile profile = kit::profile();
        const float w = profile == UiProfile::FullHd ? 240.0f : profile == UiProfile::Wide ? 168.0f : 112.0f;
        const float gap = m.space[2];
        const float total = 5 * w + 4 * gap;
        const float left = std::floor(area.x + (area.w - total) / 2);
        const float title = widgets::lineHeight(theme::Font::Title), meta = widgets::lineHeight(theme::Font::Meta);
        const float arrow = m.font[(int)theme::Font::Body];
        const float box = std::floor(m.font[(int)theme::Font::FreqHero] * 1.6f);
        const float body = widgets::lineHeight(theme::Font::Body) + m.space[2];
        const float combined = widgets::lineHeight(theme::Font::Title) + m.space[2];
        const float height = title + meta + arrow + box + arrow + 4 * m.space[1] + body + combined;
        float y = std::floor(area.y + std::max(0.0f, (area.h - height) / 2));
        for (int i = 0; i < 5; i++) {
            const float x = left + i * (w + gap);
            const bool focus = i == column;
            float top = y;
            widgets::text({ x, top, w, title }, theme::Font::Title, focus ? theme::ACCENT : theme::TEXT, LETTERS[i],
                widgets::Align::Center);
            top += title;
            widgets::text({ x, top, w, meta }, theme::Font::Meta, theme::TEXT_MUTED, NAMES[i], widgets::Align::Center);
            top += meta + m.space[1];
            const float s = std::floor(arrow * 0.8f);
            if (focus && (!value[i] || *value[i] < 5)) {
                kit::triangle({ x + (w - s) / 2, top + (arrow - s) / 2, s, s * 0.7f }, kit::Dir::Up, theme::ACCENT);
            }
            top += arrow + m.space[1];
            const Rect cell{ x, top, w, box };
            widgets::row(cell, false, focus);
            widgets::text(cell, theme::Font::FreqHero, value[i] ? theme::TEXT : focus ? theme::TEXT_ON_FOCUS
                : theme::TEXT_MUTED, value[i] ? std::to_string(*value[i]) : std::string("\xE2\x80\x93"),
                widgets::Align::Center);
            top += box + m.space[1];
            if (focus && value[i]) {
                kit::triangle({ x + (w - s) / 2, top + (arrow - s) / 2, s, s * 0.7f }, kit::Dir::Down, theme::ACCENT);
            }
        }
        y += title + meta + arrow + box + arrow + 3 * m.space[1] + m.space[1];
        const std::string text = value[column]
            ? std::string(SUBJECT[column]) + " " + std::to_string(*value[column]) + " = " + meaning(column, *value[column])
            : std::string(SUBJECT[column]) + ": sem nota";
        widgets::text({ area.x, y, area.w, body }, theme::Font::Body, theme::TEXT, text, widgets::Align::Center);
        y += body;
        widgets::text({ area.x, y, area.w, combined }, theme::Font::Title, theme::USER, "SINPO " + sinpoText(value),
            widgets::Align::Center);
    }

    std::vector<Hint> hints() const override {
        return { { Action::Left, "Campo" }, { Action::Up, "Nota" }, { Action::Filter, "Limpar" },
            { Action::Confirm, "Concluir" }, { Action::Back, "Voltar" } };
    }

private:
    void set(Opt<int> next) {
        if (value[column] == next) { return; }
        value[column] = next;
        change(value);
    }

    AppContext& app;
    std::array<Opt<int>, 5> value;
    std::function<void(const std::array<Opt<int>, 5>&)> change;
    int column = 0;
};

}

std::unique_ptr<IScreen> createSinpo(AppContext& app, const std::array<Opt<int>, 5>& value,
    std::function<void(const std::array<Opt<int>, 5>&)> change) {
    return std::make_unique<Sinpo>(app, value, std::move(change));
}

}
