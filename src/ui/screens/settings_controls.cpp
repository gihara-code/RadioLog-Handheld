#include "ui/kit.h"
#include "ui/screens/settings_parts.h"

#include <algorithm>
#include <cmath>
#include <chrono>

// Aparelho, trocas, remapeamento com captura e teste de controle.

namespace radiolog {

namespace {

constexpr int64_t CAPTURE_MS = 8000, TEST_IDLE_MS = 10000, TEST_HOLD_MS = 1000;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

constexpr Action REMAP[] = { Action::Confirm, Action::Back, Action::Filter, Action::Annotate, Action::Menu,
    Action::Alternate, Action::Previous, Action::Next, Action::SectionPrevious, Action::SectionNext };
constexpr int REMAP_COUNT = (int)(sizeof(REMAP) / sizeof(REMAP[0]));
enum { Device, SwapAB, SwapXY, FirstAction };
constexpr int Wizard = FirstAction + REMAP_COUNT, Test = Wizard + 1, Defaults = Wizard + 2, ROWS = Wizard + 3;

std::string position(Button button) {
    const bool xbox = kit::deviceProfile().xboxLayout;
    switch (button) {
        case Button::A: return xbox ? " (embaixo)" : " (direita)";
        case Button::B: return xbox ? " (direita)" : " (embaixo)";
        case Button::X: return xbox ? " (esquerda)" : " (cima)";
        case Button::Y: return xbox ? " (cima)" : " (esquerda)";
        default: return "";
    }
}

class ControlsSheet : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    explicit ControlsSheet(AppContext& app) : app(app) {}

    void enter(const Route&) override {}
    bool allowsGlobalCombos() const override { return mode == Mode::List; }

    bool wantsRepeat(Action action) const override {
        return mode == Mode::List && (action == Action::Up || action == Action::Down);
    }

    bool handle(const ActionEvent& event) override {
        if (mode != Mode::List) {
            lastInput = nowMs();
            return true;            // os botoes sao lidos direto em draw()
        }
        if (list.handle(event, ROWS, visible)) { return true; }
        if (event.modified) { return event.action != Action::Menu; }
        const bool sideways = event.action == Action::Left || event.action == Action::Right;
        if (sideways && event.phase == Phase::Press) {
            change((int)list.selected, event.action == Action::Right ? 1 : -1);
            return true;
        }
        if (event.phase != Phase::Press) { return true; }
        if (event.action != Action::Confirm) { return false; }
        const int row = (int)list.selected;
        if (row >= FirstAction && row < Wizard) {
            mode = Mode::Capture;
            target = REMAP[row - FirstAction];
            armed = false;
            collected.reset();
            deadline = nowMs() + CAPTURE_MS;
        }
        else if (row == Wizard) { app.openOverlay(createButtonWizard(app)); }
        else if (row == Test) {
            mode = Mode::Test;
            armed = false;
            lastInput = nowMs();
            backSince = 0;
        }
        else if (row == Defaults) {
            store(ControlConfig());
            app.toast("Controles restaurados", Tone::Ok);
        }
        else { change(row, 1); }
        return true;
    }

    int redrawAfterMs() const override { return mode == Mode::List ? -1 : 33; }

    void draw(const Rect& area, bool) override {
        if (mode == Mode::Test) {
            drawTest(area);
            return;
        }
        if (mode == Mode::Capture) { capture(); }
        const theme::Metrics& m = kit::metrics();
        Rect inner = kit::sheet(area, "Controles");
        const float gap = m.space[0], step = m.rowMenu + gap;
        visible = std::max<size_t>(1, (size_t)((inner.h + gap) / step));
        list.clamp(ROWS, visible);
        const float width = inner.w - m.scrollbar - m.space[1];
        const ControlConfig& config = kit::controls();
        for (size_t i = list.first; i < (size_t)ROWS && i < list.first + visible; i++) {
            const Rect row{ inner.x, inner.y + (i - list.first) * step, width, m.rowMenu };
            const bool focus = i == list.selected;
            const int r = (int)i;
            if (r == Device) {
                std::string name = kit::deviceProfile().name;
                if (config.profile == "auto") {
                    name = std::string(kit::deviceProfile().id) == "auto" ? "Automático"
                        : "Auto (" + name + ")";
                }
                widgets::menuRow(row, "Aparelho", name, focus, true, false);
            }
            else if (r == SwapAB) {
                widgets::menuRow(row, "Trocar A e B", config.swapAB ? "Sim" : "Não", focus, true, false);
            }
            else if (r == SwapXY) {
                widgets::menuRow(row, "Trocar X e Y", config.swapXY ? "Sim" : "Não", focus, true, false);
            }
            else if (r < Wizard) {
                const Action action = REMAP[r - FirstAction];
                const Button button = buttonFor(config, action);
                widgets::menuRow(row, actionLabel(action), std::string(buttonLabel(button)) + position(button), focus,
                    false, false);
            }
            else {
                widgets::menuRow(row, r == Wizard ? "Identificar A e X" : r == Test ? "Testar controle"
                    : "Restaurar padrões", "", focus, false, r != Defaults);
            }
        }
        widgets::scrollbar(inner, list.first, visible, ROWS);
        if (mode == Mode::Capture) {
            const float title = widgets::lineHeight(theme::Font::Title);
            const float body = widgets::lineHeight(theme::Font::Body);
            Rect box = kit::modal(2 * body + title + m.space[3]);
            widgets::text(kit::takeTop(box, body), theme::Font::Body, theme::TEXT_MUTED,
                armed ? "Aperte o botão para" : "Solte tudo e aperte o botão para", widgets::Align::Center);
            widgets::text(kit::takeTop(box, title), theme::Font::Title, theme::ACCENT, actionLabel(target),
                widgets::Align::Center);
            kit::takeTop(box, m.space[3]);
            const int64_t left = std::max<int64_t>(0, deadline - nowMs());
            widgets::text(kit::takeTop(box, body), theme::Font::Body, theme::TEXT_MUTED,
                "Cancela em " + std::to_string((left + 999) / 1000) + " s", widgets::Align::Center);
        }
    }

    std::vector<Hint> hints() const override {
        if (mode == Mode::Capture) { return {}; }
        if (mode == Mode::Test) { return { { Action::Back, "Segure 1 s para sair" } }; }
        const int row = (int)list.selected;
        if (row < FirstAction) { return { { Action::Left, "Mudar" }, { Action::Back, "Voltar" } }; }
        return { { Action::Confirm, row < Wizard ? "Remapear" : "Abrir" }, { Action::Back, "Voltar" } };
    }

private:
    enum class Mode { List, Capture, Test };

    void store(const ControlConfig& config) {
        app.settings.controlsJson = controlsToJson(config);
        app.saveSettings();
    }

    void change(int row, int direction) {
        ControlConfig config = kit::controls();
        if (row == Device) {
            static const char* const ids[] = { "auto", "rg35xxh", "r36s", "x55", "airx" };
            int index = 0;
            for (int i = 0; i < 5; i++) {
                if (config.profile == ids[i]) { index = i; }
            }
            config.profile = ids[(index + direction + 5) % 5];
        }
        else if (row == SwapAB) { config.swapAB = !config.swapAB; }
        else if (row == SwapXY) { config.swapXY = !config.swapXY; }
        else { return; }
        store(config);
    }

    // Junta o que foi apertado e decide quando tudo for solto.
    void capture() {
        const ButtonSet held = app.platform.physicalButtons();
        if (!armed) {
            armed = held.none();
        }
        else if (held.any()) {
            if (collected.none()) {
                for (int b = 0; b < BUTTON_COUNT; b++) {
                    if (held[b]) {
                        first = (Button)b;
                        break;
                    }
                }
            }
            collected |= held;
        }
        else if (collected.any()) {
            finishCapture();
            return;
        }
        if (nowMs() >= deadline) {
            mode = Mode::List;
            app.toast("Captura cancelada", Tone::Ok);
        }
    }

    void finishCapture() {
        mode = Mode::List;
        auto has = [&](Button b) { return collected[(size_t)b]; };
        if (has(Button::Up) || has(Button::Down) || has(Button::Left) || has(Button::Right)) {
            app.toast("O direcional não pode ser usado em outra função", Tone::Warn);
            return;
        }
        if (has(Button::Select) && has(Button::Start)) {
            app.toast("SELECT + START é reservado para sair", Tone::Warn);
            return;
        }
        if (has(Button::L1) && has(Button::R1)) {
            app.toast("L1 + R1 é reservado para restaurar", Tone::Warn);
            return;
        }
        ControlConfig config = kit::controls();
        const Button old = buttonFor(config, target);
        Opt<Action> other;
        for (Action action : REMAP) {
            if (action != target && buttonFor(config, action) == first) { other = action; }
        }
        const Status status = bindAction(config, target, first);
        if (!status) {
            app.toast(status.message, Tone::Warn);
            return;
        }
        store(config);
        if (other) {
            app.toast(std::string("Trocado: ") + actionLabel(*other) + " ficou em " + buttonLabel(old), Tone::Ok);
        }
    }

    void drawTest(const Rect& area) {
        const theme::Metrics& m = kit::metrics();
        const ButtonSet held = app.platform.physicalButtons();
        const kit::Sticks& s = kit::sticks();
        const int64_t now = nowMs();
        if (!armed) { armed = held.none(); }
        const ButtonSet shown = armed ? held : ButtonSet();
        if (held.any() || s.leftX || s.leftY || s.rightX || s.rightY) { lastInput = now; }
        const Button back = buttonFor(kit::controls(), Action::Back);
        if (armed && back != Button::None && held[(size_t)back]) {
            if (!backSince) { backSince = now; }
        }
        else { backSince = 0; }
        if ((backSince && now - backSince >= TEST_HOLD_MS) || now - lastInput >= TEST_IDLE_MS) { mode = Mode::List; }

        widgets::fill(area, theme::BG_CANVAS);
        const float u = std::floor(std::min(area.w / 16.0f, area.h / 9.5f));
        const float x0 = std::floor(area.x + (area.w - 15 * u) / 2);
        const float y0 = std::floor(area.y + (area.h - 8 * u) / 2);
        auto key = [&](Button b, float x, float y, float w, float h) {
            const Rect r{ x0 + x * u, y0 + y * u, w * u - m.space[0], h * u - m.space[0] };
            const bool on = shown[(size_t)b];
            widgets::fill(r, on ? theme::ACCENT : theme::BG_ROW, m.radiusMd);
            kit::stroke(r, on ? theme::TEXT : theme::LINE, m.radiusMd, on ? 2.0f : 1.0f);
            const bool arrow = b == Button::Up || b == Button::Down || b == Button::Left || b == Button::Right;
            const uint32_t ink = on ? theme::ACCENT_INK : theme::TEXT;
            if (arrow) {
                const float a = std::floor(r.h * 0.4f);
                const kit::Dir dir = b == Button::Up ? kit::Dir::Up : b == Button::Down ? kit::Dir::Down
                    : b == Button::Left ? kit::Dir::Left : kit::Dir::Right;
                kit::triangle({ r.x + (r.w - a) / 2, r.y + (r.h - a) / 2, a, a }, dir, ink);
            }
            else { widgets::text(r, theme::Font::Meta, ink, buttonLabel(b), widgets::Align::Center); }
        };
        key(Button::L2, 0, 0, 3, 0.9f);
        key(Button::L1, 0, 1, 3, 0.9f);
        key(Button::R2, 12, 0, 3, 0.9f);
        key(Button::R1, 12, 1, 3, 0.9f);
        key(Button::Up, 1, 2.3f, 1, 1);
        key(Button::Left, 0, 3.3f, 1, 1);
        key(Button::Right, 2, 3.3f, 1, 1);
        key(Button::Down, 1, 4.3f, 1, 1);
        // Posicao das letras conforme o aparelho.
        const bool xbox = kit::deviceProfile().xboxLayout;
        const Button east = xbox ? Button::B : Button::A, south = xbox ? Button::A : Button::B;
        const Button north = xbox ? Button::Y : Button::X, west = xbox ? Button::X : Button::Y;
        key(north, 13, 2.3f, 1, 1);
        key(west, 12, 3.3f, 1, 1);
        key(east, 14, 3.3f, 1, 1);
        key(south, 13, 4.3f, 1, 1);
        key(Button::Select, 5, 3.3f, 2.4f, 0.9f);
        key(Button::Start, 7.6f, 3.3f, 2.4f, 0.9f);
        auto stick = [&](Button click, float x, float y, float ax, float ay) {
            const float cx = x0 + x * u, cy = y0 + y * u, r = 1.1f * u;
            const bool on = shown[(size_t)click];
            kit::dot(cx, cy, r, theme::BG_ROW);
            kit::stroke({ cx - r, cy - r, 2 * r, 2 * r }, on ? theme::ACCENT : theme::LINE, r, on ? 3.0f : 1.0f);
            kit::dot(cx + ax * r * 0.6f, cy + ay * r * 0.6f, r * 0.35f, ax || ay || on ? theme::ACCENT
                : theme::WAVE_IDLE);
        };
        stick(Button::L3, 4, 6.3f, s.leftX, s.leftY);
        stick(Button::R3, 11, 6.3f, s.rightX, s.rightY);
        widgets::text({ area.x, y0, area.w, widgets::lineHeight(theme::Font::Title) }, theme::Font::Title,
            theme::TEXT, "Testar controle", widgets::Align::Center);
        widgets::text({ area.x, y0 + u * 1.2f, area.w, widgets::lineHeight(theme::Font::Meta) }, theme::Font::Meta,
            theme::TEXT_MUTED, "Sai após 10 s sem uso", widgets::Align::Center);
        if (backSince) {
            widgets::progress({ x0 + 5 * u, y0 + 4.6f * u, 5 * u, u * 0.4f },
                (float)(now - backSince) / TEST_HOLD_MS);
        }
        if (mode == Mode::List) { app.requestRedraw(); }
    }

    AppContext& app;
    widgets::ListState list;
    size_t visible = 1;
    Mode mode = Mode::List;
    Action target = Action::Confirm;
    bool armed = false;             // tudo foi solto desde a abertura
    ButtonSet collected;
    Button first = Button::None;
    int64_t deadline = 0, lastInput = 0, backSince = 0;
};

}

std::unique_ptr<IScreen> createControlsSheet(AppContext& app) { return std::make_unique<ControlsSheet>(app); }

}
