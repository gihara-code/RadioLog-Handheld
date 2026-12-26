#include "core/format.h"
#include "ui/kit.h"

#include <algorithm>
#include <chrono>

// Exclusao em duas confirmacoes (design-system 5.8). O passo 2 exige segurar o
// botao de filtro (X), para que apertos repetidos de A nunca excluam.

namespace radiolog {

namespace {

constexpr int64_t HOLD_MS = 2000;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

enum class Step { Planning, Confirm, Hold, Working, Failed };

// Vive mais que o dialogo: as respostas dos trabalhos caem aqui.
struct State {
    Step step = Step::Planning;
    bool open = true;
    DeletePlan plan;
    DeleteResult result;
    bool retry = false;             // Failed: oferece "Tentar de novo"
    bool confirmSelected = false;   // passo 1: foco inicial em Cancelar
};

class DeleteDialog : public ShellScreen {
public:
    DeleteDialog(AppContext& app, const std::string& metadataFile)
        : app(app), file(metadataFile), state(std::make_shared<State>()) {}

    ~DeleteDialog() override { state->open = false; }

    void enter(const Route&) override { plan(false); }
    void leave() override { state->open = false; }

    bool allowsGlobalCombos() const override { return false; }
    bool wantsRepeat(Action) const override { return false; }

    bool handle(const ActionEvent& event) override {
        if (event.action == Action::Filter) {
            if (state->step == Step::Hold) {
                if (event.phase == Phase::Press && !event.modified) { holdSince = nowMs(); }
                else if (event.phase == Phase::Release) { holdSince = 0; }
            }
            return true;
        }
        if (event.phase != Phase::Press || event.modified) { return true; }
        switch (state->step) {
            case Step::Planning:
                if (event.action == Action::Back) { app.closeOverlay(); }
                break;
            case Step::Confirm:
                if (event.action == Action::Left) { state->confirmSelected = false; }
                else if (event.action == Action::Right) { state->confirmSelected = true; }
                else if (event.action == Action::Back) { app.closeOverlay(); }
                else if (event.action == Action::Confirm) {
                    if (state->confirmSelected) {
                        state->step = Step::Hold;
                        holdSince = 0;
                    }
                    else { app.closeOverlay(); }
                }
                break;
            case Step::Hold:
                if (event.action == Action::Back) { app.closeOverlay(); }
                break;
            case Step::Working:
                break;              // nada interrompe a exclusao
            case Step::Failed:
                if (state->retry && (event.action == Action::Left || event.action == Action::Right)) {
                    state->confirmSelected = event.action == Action::Right;
                }
                else if (event.action == Action::Back) { app.closeOverlay(); }
                else if (event.action == Action::Confirm) {
                    if (state->retry && state->confirmSelected) { plan(true); }
                    else { app.closeOverlay(); }
                }
                break;
        }
        return true;
    }

    int redrawAfterMs() const override { return state->step == Step::Hold && holdSince ? 33 : -1; }

    void draw(const Rect&, bool) override {
        float held = 0;
        if (state->step == Step::Hold && holdSince) {
            // O soltar pode se perder (foco, suspensao): confere o botao.
            const Button button = buttonFor(kit::controls(), Action::Filter);
            if (button == Button::None || !app.platform.physicalButtons()[(size_t)button]) { holdSince = 0; }
            else {
                held = std::min(1.0f, (float)(nowMs() - holdSince) / HOLD_MS);
                if (held >= 1.0f) {
                    holdSince = 0;
                    execute();
                }
            }
        }
        const theme::Metrics& m = kit::metrics();
        const float title = widgets::lineHeight(theme::Font::Title) + m.space[1];
        const float body = widgets::lineHeight(theme::Font::Body) + m.space[0];
        const float meta = widgets::lineHeight(theme::Font::Meta) + m.space[0];
        const float buttons = m.rowMenu;
        const RecordingSummary& item = state->plan.item;
        const std::string what = describe();

        switch (state->step) {
            case Step::Planning:
            case Step::Working: {
                Rect inner = kit::modal(title + body);
                line(inner, theme::Font::Title, theme::TEXT,
                    state->step == Step::Working ? "Excluindo…" : "Conferindo a gravação…", title);
                line(inner, theme::Font::Body, theme::TEXT_MUTED, what, body);
                break;
            }
            case Step::Confirm: {
                const bool playing = isPlaying();
                Rect inner = kit::modal(title + body + meta * (playing ? 5 : 4) + m.space[2] + buttons);
                line(inner, theme::Font::Title, theme::TEXT, "Excluir esta gravação?", title);
                line(inner, theme::Font::Body, theme::TEXT, what, body);
                line(inner, theme::Font::Meta, theme::TEXT_MUTED, facts(), meta);
                line(inner, theme::Font::Meta, theme::TEXT_MUTED,
                    item.audioFile.empty() ? item.metadataFile : item.audioFile, meta);
                line(inner, theme::Font::Meta, theme::TEXT_MUTED,
                    std::string(item.audioFile.empty() ? "Só o JSON" : "Áudio e JSON") + " \xC2\xB7 libera "
                        + formatBytes(state->plan.bytesFreed), meta);
                line(inner, theme::Font::Meta, theme::TEXT_MUTED, "Suas anotações serão mantidas.", meta);
                if (playing) { line(inner, theme::Font::Meta, theme::WARN, "A reprodução será interrompida.", meta); }
                choices(kit::takeBottom(inner, buttons), "Cancelar", "Excluir…", true);
                break;
            }
            case Step::Hold: {
                const float bar = meta;
                Rect inner = kit::modal(title + body + meta + bar + m.space[2] + meta);
                line(inner, theme::Font::Title, theme::TEXT, "Excluir definitivamente?", title);
                line(inner, theme::Font::Body, theme::TEXT, what, body);
                line(inner, theme::Font::Meta, theme::TEXT_MUTED, "Não é possível desfazer.", meta);
                kit::takeTop(inner, m.space[2]);
                widgets::progress(kit::takeTop(inner, bar), held);
                holdInstruction(kit::takeTop(inner, meta));
                break;
            }
            case Step::Failed: {
                const float text = 3 * widgets::lineHeight(theme::Font::Body) + m.space[2];
                Rect inner = kit::modal(title + body + text + buttons);
                line(inner, theme::Font::Title, theme::TEXT, "Não foi possível excluir", title);
                line(inner, theme::Font::Body, theme::TEXT, what, body);
                kit::paragraph(kit::takeTop(inner, text), theme::Font::Body, theme::TEXT_MUTED, state->result.message, 3);
                if (state->retry) { choices(kit::takeBottom(inner, buttons), "Fechar", "Tentar de novo", false); }
                else {
                    Rect row = kit::takeBottom(inner, buttons);
                    kit::button({ row.x + row.w / 4, row.y, row.w / 2, row.h }, "Fechar", true);
                }
                break;
            }
        }
    }

    std::vector<Hint> hints() const override {
        switch (state->step) {
            case Step::Confirm:
                return { { Action::Left, "Escolher" }, { Action::Confirm, "Confirmar" }, { Action::Back, "Cancelar" } };
            case Step::Hold:
                return { { Action::Filter, "Segure 2 s para excluir" }, { Action::Back, "Cancelar" } };
            case Step::Working:
                return {};
            case Step::Failed:
                if (state->retry) {
                    return { { Action::Left, "Escolher" }, { Action::Confirm, "Confirmar" }, { Action::Back, "Fechar" } };
                }
                return { { Action::Confirm, "Fechar" } };
            default:
                return { { Action::Back, "Cancelar" } };
        }
    }

private:
    static void line(Rect& inner, theme::Font font, uint32_t color, const std::string& value, float height) {
        widgets::text(kit::takeTop(inner, height), font, color, value);
    }

    std::string describe() const {
        const RecordingSummary* item = kit::findItem(app.view, file);
        const RecordingSummary& shown = state->plan.item.metadataFile.empty() && item ? *item : state->plan.item;
        return shown.metadataFile.empty() ? file : kit::itemTitle(shown);
    }

    std::string facts() const {
        const RecordingSummary& item = state->plan.item;
        std::string out = item.durationS ? formatDuration(*item.durationS) : std::string("Duração não informada");
        if (item.part > 1) { out += " \xC2\xB7 parte " + std::to_string(item.part); }
        const Annotation* none = nullptr;
        const Opt<Annotation> notes = app.annotations.get(item.recordingId);
        const EffectiveStation station = effectiveStation(item, notes ? &*notes : none);
        if (!station.name.empty()) { out = station.name + " \xC2\xB7 " + out; }
        return out;
    }

    void choices(const Rect& row, const std::string& cancel, const std::string& confirm, bool danger) {
        const float gap = kit::metrics().gap, w = (row.w - gap) / 2;
        kit::button({ row.x, row.y, w, row.h }, cancel, !state->confirmSelected);
        const Rect right{ row.x + w + gap, row.y, w, row.h };
        kit::button(right, confirm, state->confirmSelected, danger && state->confirmSelected);
    }

    void holdInstruction(const Rect& row) {
        const float gap = kit::metrics().space[1];
        const Button button = buttonFor(kit::controls(), Action::Filter);
        const float key = kit::keyWidth(button);
        const float before = widgets::textWidth(theme::Font::Meta, "Segure");
        float x = row.x;
        widgets::text({ x, row.y, before + 2, row.h }, theme::Font::Meta, theme::TEXT, "Segure");
        x += before + gap;
        widgets::keyGlyph({ x, row.y, key, row.h }, button, kit::deviceProfile());
        x += key + gap;
        widgets::text({ x, row.y, row.x + row.w - x, row.h }, theme::Font::Meta, theme::TEXT, "por 2 s");
    }

    bool isPlaying() const {
        const PlayerStatus status = app.player.status();
        return status.state != PlayState::Stopped && !state->plan.item.recordingId.empty()
            && status.recordingId == state->plan.item.recordingId;
    }

    void plan(bool recover) {
        const RecordingSummary* item = kit::findItem(app.view, file);
        state->step = Step::Planning;
        state->confirmSelected = false;
        if (!item) {
            fail("A gravação não está mais na pasta.", false);
            return;
        }
        const RecordingSummary copy = *item;
        const std::string folder = app.view->folder;
        const bool active = app.view->activeRecordingPresent || !app.view->complete;
        AppContext* context = &app;
        std::shared_ptr<State> shared = state;
        kit::postUrgent(app, "delete-plan", false,
            [context, shared, copy, folder, recover, active](const std::atomic<bool>&) {
                if (recover) { (void)context->deletion.recover(folder, active); }
                const DeletePlan plan = context->deletion.plan(folder, copy);
                shared->plan = plan; // lido pela UI so depois, em done
            },
            [context, shared] {
                if (!shared->open) { return; }
                if (shared->plan.allowed()) { shared->step = Step::Confirm; }
                else {
                    shared->step = Step::Failed;
                    shared->retry = false;
                    shared->result.message = shared->plan.blockMessage;
                }
                context->requestRedraw();
            });
    }

    void fail(const std::string& message, bool retry) {
        state->step = Step::Failed;
        state->retry = retry;
        state->confirmSelected = false;
        state->result.message = message;
    }

    void execute() {
        if (isPlaying()) { app.player.stop(); }
        state->step = Step::Working;
        app.requestRedraw();

        app.waveformJobs.cancel(WAVE_JOB);
        AppContext* context = &app;
        std::shared_ptr<State> shared = state;
        const std::string name = file;
        // Fila em ordem: quando este vazio termina, a onda ja soltou o arquivo.
        app.waveformJobs.post("", false, [](const std::atomic<bool>&) {}, [context, shared, name] {
            auto result = std::make_shared<DeleteResult>();
            const DeletePlan plan = shared->plan;
            kit::postUrgent(*context, "delete", true,
                [context, result, plan](const std::atomic<bool>&) {
                    *result = context->deletion.execute(plan);
                    if (result->outcome == DeleteOutcome::Deleted
                        || result->outcome == DeleteOutcome::DeletedIndexPending) {
                        context->waveforms.remove(plan.item.recordingId);
                    }
                },
                [context, shared, result, plan, name] {
                    shared->result = *result;
                    context->requestScan();
                    const bool deleted = result->outcome == DeleteOutcome::Deleted
                        || result->outcome == DeleteOutcome::DeletedIndexPending;
                    if (deleted) {
                        context->toast("Excluída \xC2\xB7 " + formatBytes(plan.bytesFreed) + " liberados", false);
                        if (shared->open) { context->closeOverlay(); }
                        kit::forgetItem(name);
                        return;
                    }
                    shared->step = Step::Failed;
                    shared->confirmSelected = false;
                    shared->retry = result->outcome != DeleteOutcome::Blocked;
                    if (result->outcome == DeleteOutcome::Blocked) {
                        shared->result.message = "A gravação mudou e não foi excluída. " + result->message;
                    }
                    context->requestRedraw();
                });
        });
    }

    AppContext& app;
    const std::string file;
    std::shared_ptr<State> state;
    int64_t holdSince = 0;
};

}

std::unique_ptr<IScreen> createDeleteDialog(AppContext& app, const std::string& metadataFile) {
    return std::make_unique<DeleteDialog>(app, metadataFile);
}

}
