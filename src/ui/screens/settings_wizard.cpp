#include "ui/kit.h"
#include "ui/screens/settings_parts.h"

#include <chrono>

// Aparelho desconhecido: descobre se o mapeamento SDL veio com A/B ou X/Y
// invertidos. 8 s sem resposta = padroes.

namespace radiolog {

namespace {

constexpr int64_t WAIT_MS = 8000;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

class ButtonWizard : public ShellScreen {
public:
    explicit ButtonWizard(AppContext& app) : app(app) {}

    void enter(const Route&) override { deadline = nowMs() + WAIT_MS; }
    bool allowsGlobalCombos() const override { return false; }
    bool hidesToast() const override { return true; }
    bool wantsRepeat(Action) const override { return false; }
    bool handle(const ActionEvent&) override { return true; }
    int redrawAfterMs() const override { return 33; }
    std::vector<Hint> hints() const override { return {}; }

    void draw(const Rect&, bool) override {
        poll();
        if (done) { return; }
        const theme::Metrics& m = kit::metrics();
        const float body = widgets::lineHeight(theme::Font::Body);
        const float hero = widgets::lineHeight(theme::Font::FreqHero) * 1.2f;
        const float title = widgets::lineHeight(theme::Font::Title);
        const float meta = widgets::lineHeight(theme::Font::Meta);
        Rect box = kit::modal(title + meta + 2 * body + hero + 2 * m.space[3]);
        widgets::text(kit::takeTop(box, title), theme::Font::Title, theme::TEXT, "Vamos conferir os botões",
            widgets::Align::Center);
        widgets::text(kit::takeTop(box, meta), theme::Font::Meta, theme::TEXT_MUTED, step ? "2 de 2" : "1 de 2",
            widgets::Align::Center);
        kit::takeTop(box, m.space[3]);
        widgets::text(kit::takeTop(box, body), theme::Font::Body, theme::TEXT, "Aperte o botão com a letra",
            widgets::Align::Center);
        widgets::text(kit::takeTop(box, hero), theme::Font::FreqHero, theme::ACCENT, step ? "X" : "A",
            widgets::Align::Center);
        kit::takeTop(box, m.space[3]);
        const int64_t left = deadline - nowMs();
        widgets::text(kit::takeTop(box, body), theme::Font::Body, theme::TEXT_MUTED,
            "Usa o padrão em " + std::to_string(left > 0 ? (left + 999) / 1000 : 0) + " s", widgets::Align::Center);
    }

private:
    void poll() {
        if (done) { return; }
        if (nowMs() >= deadline) {
            finish(ControlConfig().swapAB, ControlConfig().swapXY, true);
            return;
        }
        const ButtonSet held = app.platform.physicalButtons();
        if (!armed) {
            armed = held.none();
            return;
        }
        const Button expected = step ? Button::X : Button::A, other = step ? Button::Y : Button::B;
        const bool direct = held[(size_t)expected], swapped = held[(size_t)other];
        if (direct == swapped) { return; }
        armed = false;
        if (step == 0) {
            swapAB = swapped;
            step = 1;
            deadline = nowMs() + WAIT_MS;
        }
        else { finish(swapAB, swapped, false); }
    }

    void finish(bool ab, bool xy, bool timedOut) {
        done = true;
        ControlConfig config = kit::controls();
        config.swapAB = ab;
        config.swapXY = xy;
        app.settings.controlsJson = controlsToJson(config);
        app.saveSettings();
        app.closeOverlay();
        if (timedOut) { app.toast("Padrão mantido. Ajuste em Configurações, Controles", Tone::Warn); }
        else { app.toast("Botões identificados", Tone::Ok); }
    }

    AppContext& app;
    int64_t deadline = 0;
    int step = 0;
    bool armed = false, swapAB = false, done = false;
};

}

std::unique_ptr<IScreen> createButtonWizard(AppContext& app) { return std::make_unique<ButtonWizard>(app); }

}
