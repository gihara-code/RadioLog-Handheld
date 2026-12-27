#include "core/format.h"
#include "core/library_index.h"
#include "ui/kit.h"
#include "ui/screens/settings_parts.h"

#include <algorithm>
#include <cmath>
#include <chrono>

// Configuracoes (design-system 5.7).

namespace radiolog {

namespace {

constexpr int SEEK_STEPS[] = { 1, 5, 10, 30, 60, 300 };
constexpr int64_t CONFIRM_MS = 10000;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

enum Row { Folder, Size, Controls, Step, Sequence, Motion, Storage, About, ROW_COUNT };

const char* profileName(UiProfile profile) {
    switch (profile) {
        case UiProfile::Compact: return "Compacto";
        case UiProfile::Wide: return "Amplo";
        case UiProfile::FullHd: return "Full HD";
        default: return "Automático";
    }
}

std::string controlsName() {
    const DeviceProfile& profile = kit::deviceProfile();
    if (kit::controls().profile == "auto") {
        return std::string(profile.id) == "auto" ? "Automático" : std::string("Automático \xC2\xB7 ") + profile.name;
    }
    return profile.name;
}

// Tamanho novo so vale se confirmado em 10 s.
class SizeConfirm : public ShellScreen {
public:
    SizeConfirm(AppContext& app, UiProfile previous) : app(app), previous(previous), until(nowMs() + CONFIRM_MS) {}

    void enter(const Route&) override {}
    void leave() override {
        if (kept) { return; }
        app.settings.uiProfile = previous;
        app.saveSettings();
    }
    bool allowsGlobalCombos() const override { return false; }
    int redrawAfterMs() const override { return 200; }

    bool handle(const ActionEvent& event) override {
        if (event.phase != Phase::Press || event.modified) { return true; }
        if (event.action == Action::Left) { keep = false; }
        else if (event.action == Action::Right) { keep = true; }
        else if (event.action == Action::Back) { app.closeOverlay(); }
        else if (event.action == Action::Confirm) {
            kept = keep;
            app.closeOverlay();
        }
        return true;
    }

    void draw(const Rect&, bool) override {
        const theme::Metrics& m = kit::metrics();
        const int64_t left = until - nowMs();
        if (left <= 0 && !closing) {
            closing = true;
            app.closeOverlay();
            app.toast("Tamanho anterior restaurado", Tone::Ok);
            return;
        }
        const float title = widgets::lineHeight(theme::Font::Title);
        const float body = widgets::lineHeight(theme::Font::Body);
        Rect inner = kit::modal(title + body + 2 * m.space[2] + m.rowMenu);
        widgets::text(kit::takeTop(inner, title), theme::Font::Title, theme::TEXT, "Manter este tamanho?");
        kit::takeTop(inner, m.space[1]);
        widgets::text(kit::takeTop(inner, body), theme::Font::Body, theme::TEXT_MUTED,
            "Volta ao anterior em " + std::to_string(std::max<int64_t>(1, (left + 999) / 1000)) + " s");
        const Rect buttons = kit::takeBottom(inner, m.rowMenu);
        const float w = (buttons.w - m.gap) / 2;
        kit::button({ buttons.x, buttons.y, w, buttons.h }, "Voltar", !keep);
        kit::button({ buttons.x + w + m.gap, buttons.y, w, buttons.h }, "Manter", keep);
    }

    std::vector<Hint> hints() const override {
        return { { Action::Left, "Escolher" }, { Action::Confirm, "Confirmar" }, { Action::Back, "Desfazer" } };
    }

private:
    AppContext& app;
    const UiProfile previous;
    const int64_t until;
    bool keep = true, kept = false, closing = false;
};

class StorageSheet : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    explicit StorageSheet(AppContext& app) : app(app), bytes(std::make_shared<Opt<uint64_t>>()) {}

    void enter(const Route&) override {
        deleted = app.annotations.deletedOnes().size();
        measure(false);
    }

    bool handle(const ActionEvent& event) override {
        if (list.handle(event, 3, 3)) { return true; }
        if (event.phase != Phase::Press || event.modified) { return event.action != Action::Menu; }
        if (event.action != Action::Confirm) { return false; }
        if (list.selected == 0) {
            measure(true);
            app.toast("Ondas em cache apagadas", Tone::Ok);
        }
        else if (list.selected == 1) {
            app.requestScan();
            app.toast("Atualizando a biblioteca", Tone::Ok);
        }
        else { rebuild(); }
        return true;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        Rect inner = kit::sheet(area, "Armazenamento e cache");
        const float line = widgets::lineHeight(theme::Font::Body) + m.space[0];
        auto row = [&](const std::string& label, const std::string& value) {
            const Rect r = kit::takeTop(inner, line);
            widgets::text(r, theme::Font::Body, theme::TEXT_MUTED, label);
            widgets::text(r, theme::Font::Body, theme::TEXT, value, widgets::Align::Right);
        };
        uint64_t audio = 0;
        size_t count = 0;
        if (app.view) {
            count = app.view->items.size();
            for (const RecordingSummary& item : app.view->items) { audio += item.audioBytes.value_or(0); }
        }
        row("Gravações", std::to_string(count));
        row("Áudio na pasta", formatBytes(audio));
        row("Anotações de excluídas", std::to_string(deleted));
        row("Formas de onda em cache", *bytes ? formatBytes(**bytes) : std::string("Calculando…"));
        kit::takeTop(inner, m.space[2]);
        widgets::menuRow(kit::takeTop(inner, m.rowMenu), "Apagar formas de onda", "", list.selected == 0, false, false);
        kit::takeTop(inner, m.space[0]);
        widgets::menuRow(kit::takeTop(inner, m.rowMenu), "Atualizar biblioteca", "", list.selected == 1, false, false);
        kit::takeTop(inner, m.space[0]);
        widgets::menuRow(kit::takeTop(inner, m.rowMenu), "Reconstruir índice", "", list.selected == 2, false, false);
        kit::takeTop(inner, m.space[2]);
        kit::paragraph(inner, theme::Font::Meta, theme::TEXT_MUTED,
            "Apagar o cache não remove gravações nem anotações: a onda é refeita ao abrir.", 3);
    }

    std::vector<Hint> hints() const override {
        return { { Action::Confirm, "Abrir" }, { Action::Back, "Voltar" } };
    }

private:
    // recordings.jsonl refeito a partir dos JSON, so sem gravacao ativa.
    void rebuild() {
        if (!app.view || !app.view->complete || !app.view->folderAvailable) {
            app.toast("Aguarde a biblioteca terminar de carregar", Tone::Warn);
            return;
        }
        if (app.view->activeRecordingPresent) {
            app.toast("Há uma gravação em andamento", Tone::Warn);
            return;
        }
        auto result = std::make_shared<IndexUpdate>(IndexUpdate::Failed);
        const std::string folder = app.view->folder;
        AppContext* context = &app;
        kit::postUrgent(app, "rebuild-index", true,
            [result, folder](const std::atomic<bool>&) { *result = rebuildIndex(folder); },
            [context, result] {
                switch (*result) {
                    case IndexUpdate::Updated: context->toast("Índice reconstruído", Tone::Ok); break;
                    case IndexUpdate::NothingToDo: context->toast("O índice já estava em dia", Tone::Ok); break;
                    case IndexUpdate::Deferred: context->toast("Índice em uso; tente de novo", Tone::Warn); break;
                    case IndexUpdate::Failed: context->toast("Não foi possível gravar o índice", Tone::Error); break;
                }
            });
    }

    void measure(bool clear) {
        auto result = std::make_shared<uint64_t>(0);
        std::shared_ptr<Opt<uint64_t>> holder = bytes;
        AppContext* context = &app;
        if (clear) { app.waveformJobs.cancel(WAVE_JOB); }
        app.waveformJobs.post("wave-cache", false,
            [context, result, clear](const std::atomic<bool>&) {
                if (clear) { context->waveforms.clear(); }
                *result = context->waveforms.bytes();
            },
            [context, holder, result] {
                *holder = *result;
                context->requestRedraw();
            });
    }

    AppContext& app;
    std::shared_ptr<Opt<uint64_t>> bytes;
    widgets::ListState list;
    size_t deleted = 0;
};

class AboutSheet : public ShellScreen {
public:
    bool usesSheet() const override { return true; }
    void enter(const Route&) override {}

    bool handle(const ActionEvent& event) override {
        if (event.phase != Phase::Release && event.action == Action::Up && first > 0) { first--; }
        if (event.phase != Phase::Release && event.action == Action::Down && first < last) { first++; }
        return event.action != Action::Back && event.action != Action::Menu;
    }

    void draw(const Rect& area, bool) override {
        static const char* const lines[] = {
            ("RadioLog Handheld " RADIOLOG_VERSION),
            "Catálogo, player e anotações das gravações do SDR++ Handheld.",
            "Não altera as gravações (exceto ao excluir) e não usa a rede.",
            "",
            "Componentes e licenças",
            "RadioLog Handheld: GPL-3.0 (sem garantia)",
            "SDL2: zlib",
            "Dear ImGui: MIT",
            "nlohmann/json: MIT",
            "dr_wav, dr_mp3, dr_flac: domínio público ou MIT-0",
            "sonic (velocidade sem mudar o tom): Apache 2.0",
            "stb_image_write: domínio público ou MIT",
            "Roboto Medium: Apache 2.0",
            "",
            "Os textos completos e o código-fonte acompanham o pacote (pastas radiolog/licenses e radiolog/source).",
        };
        const theme::Metrics& m = kit::metrics();
        const Rect inner = kit::sheet(area, "Sobre e licenças");
        const float height = widgets::lineHeight(theme::Font::Meta) + m.space[0];
        const float width = inner.w - m.scrollbar - m.space[1];
        std::vector<std::pair<std::string, bool>> wrapped;     // linha, titulo
        for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
            std::vector<std::string> parts = kit::wrap(lines[i], theme::Font::Meta, width);
            if (parts.empty()) { parts.push_back({}); }
            for (const std::string& part : parts) { wrapped.emplace_back(part, i == 0 || i == 4); }
        }
        const size_t total = wrapped.size();
        const size_t visible = std::max<size_t>(1, (size_t)(inner.h / height));
        last = total > visible ? total - visible : 0;
        first = std::min(first, last);
        for (size_t i = first; i < total && i < first + visible; i++) {
            widgets::text({ inner.x, inner.y + (i - first) * height, width, height }, theme::Font::Meta,
                wrapped[i].second ? theme::ACCENT : theme::TEXT, wrapped[i].first);
        }
        widgets::scrollbar(inner, first, visible, total);
    }

    std::vector<Hint> hints() const override {
        return { { Action::Up, "Rolar" }, { Action::Back, "Voltar" } };
    }

private:
    size_t first = 0, last = 0;
};

class SettingsScreen : public ShellScreen {
public:
    explicit SettingsScreen(AppContext& app) : app(app) {}

    void enter(const Route&) override {}

    bool handle(const ActionEvent& event) override {
        if (list.handle(event, ROW_COUNT, visible)) { return true; }
        if (event.modified) { return false; }
        if ((event.action == Action::Left || event.action == Action::Right) && event.phase != Phase::Release) {
            adjust((int)list.selected, event.action == Action::Right ? 1 : -1, false);
            return true;
        }
        if (event.phase != Phase::Press || event.action != Action::Confirm) { return false; }
        switch (list.selected) {
            case Folder: app.openOverlay(createFolderPicker(app)); break;
            case Controls: app.openOverlay(createControlsSheet(app)); break;
            case Storage: app.openOverlay(std::make_unique<StorageSheet>(app)); break;
            case About: app.openOverlay(std::make_unique<AboutSheet>()); break;
            default: adjust((int)list.selected, 1, true); break;
        }
        return true;
    }

    bool wantsRepeat(Action action) const override { return action == Action::Up || action == Action::Down; }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        const UiProfile profile = kit::profile();
        const bool compact = profile == UiProfile::Compact;
        const float maxWidth = profile == UiProfile::FullHd ? 1320.0f : 880.0f;
        Rect inner = kit::inset(area, m.margin, compact ? m.space[0] : m.space[3]);
        if (inner.w > maxWidth) {
            inner.x += std::floor((inner.w - maxWidth) / 2);
            inner.w = maxWidth;
        }
        const float gap = m.space[0];
        const float step = m.rowMenu + gap;
        const Rect help = kit::takeBottom(inner, compact ? 0 : 2 * widgets::lineHeight(theme::Font::Meta) + gap);
        visible = std::max<size_t>(1, (size_t)((inner.h + gap) / step));
        list.clamp(ROW_COUNT, visible);
        const float width = inner.w - (ROW_COUNT > visible ? m.scrollbar + m.space[1] : 0);
        for (size_t i = list.first; i < ROW_COUNT && i < list.first + visible; i++) {
            const Rect row{ inner.x, inner.y + (i - list.first) * step, width, m.rowMenu };
            const bool focus = i == list.selected;
            const bool adjustable = i == Size || i == Step || i == Sequence || i == Motion;
            widgets::menuRow(row, label((int)i), value((int)i), focus, adjustable, !adjustable);
        }
        widgets::scrollbar(inner, list.first, visible, ROW_COUNT);
        if (help.h > 0) {
            kit::paragraph(help, theme::Font::Meta, theme::TEXT_MUTED, description((int)list.selected), 2);
        }
    }

    std::vector<Hint> hints() const override {
        const bool adjustable = list.selected == Size || list.selected == Step || list.selected == Sequence
            || list.selected == Motion;
        if (adjustable) { return { { Action::Left, "Mudar" }, { Action::Back, "Voltar" } }; }
        return { { Action::Confirm, "Abrir" }, { Action::Back, "Voltar" } };
    }

private:
    static const char* label(int row) {
        static const char* const labels[ROW_COUNT] = { "Pasta das gravações", "Tamanho da interface", "Controles",
            "Passo de busca", "Tocar partes em sequência", "Reduzir movimento", "Armazenamento e cache",
            "Sobre e licenças" };
        return labels[row];
    }

    static const char* description(int row) {
        static const char* const texts[ROW_COUNT] = {
            "Onde o SDR++ Handheld grava. As anotações não dependem desta pasta.",
            "Automático escolhe pela resolução da tela.",
            "Aparelho, trocas A/B e X/Y, remapeamento e teste dos botões.",
            "Quanto esquerda e direita avançam no Player. Segurar acelera.",
            "Ao terminar uma parte, segue para a próxima da mesma sessão.",
            "Desliga rolagem de textos longos e transições.",
            "Espaço usado pelas gravações e pelas formas de onda.",
            "Versão do aplicativo e componentes usados." };
        return texts[row];
    }

    std::string value(int row) const {
        const Settings& s = app.settings;
        switch (row) {
            case Folder: return (s.folderAuto ? "Auto: " : "") + s.recordingsFolder;
            case Size: return profileName(s.uiProfile);
            case Controls: return controlsName();
            case Step: return s.seekStepS >= 60 ? std::to_string(s.seekStepS / 60) + " min"
                : std::to_string(s.seekStepS) + " s";
            case Sequence: return s.autoPlayNextPart ? "Sim" : "Não";
            case Motion: return s.reduceMotion ? "Sim" : "Não";
            default: return "";
        }
    }

    void adjust(int row, int direction, bool wrap) {
        Settings& s = app.settings;
        if (row == Size) {
            const DisplaySize display = app.platform.display();
            std::vector<UiProfile> options{ UiProfile::Auto, UiProfile::Compact };
            if (display.width >= 1200) { options.push_back(UiProfile::Wide); }
            if (display.width >= 1800) { options.push_back(UiProfile::FullHd); }
            const int count = (int)options.size();
            int index = 0;
            for (int i = 0; i < count; i++) {
                if (options[i] == s.uiProfile) { index = i; }
            }
            int next = index + direction;
            if (wrap) { next = (next + count) % count; }
            if (next < 0 || next >= count) {
                if (direction > 0 && display.width < 1800) {
                    app.toast(display.width < 1200 ? "Amplo exige tela de 1200 px de largura"
                                                   : "Full HD exige tela de 1800 px de largura", Tone::Warn);
                }
                return;
            }
            const UiProfile previous = s.uiProfile;
            s.uiProfile = options[next];
            app.saveSettings();
            // So pede confirmacao se o desenho muda de fato.
            Settings before = s;
            before.uiProfile = previous;
            if (computeLayout(display, before).profile != computeLayout(display, s).profile) {
                app.openOverlay(std::make_unique<SizeConfirm>(app, previous));
            }
            return;
        }
        if (row == Step) {
            int index = 2;
            for (int i = 0; i < 6; i++) {
                if (SEEK_STEPS[i] == s.seekStepS) { index = i; }
            }
            const int next = wrap ? (index + 1) % 6 : std::clamp(index + direction, 0, 5);
            if (next == index) { return; }
            s.seekStepS = SEEK_STEPS[next];
        }
        else if (row == Sequence) { s.autoPlayNextPart = !s.autoPlayNextPart; }
        else if (row == Motion) { s.reduceMotion = !s.reduceMotion; }
        else { return; }
        app.saveSettings();
    }

    AppContext& app;
    widgets::ListState list;
    size_t visible = 1;
};

}

std::unique_ptr<IScreen> createSettingsScreen(AppContext& app) { return std::make_unique<SettingsScreen>(app); }

}
