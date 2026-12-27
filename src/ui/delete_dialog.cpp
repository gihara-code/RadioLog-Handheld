#include "core/format.h"
#include "platform/input_delete_flow.h"
#include "ui/kit.h"

#include <algorithm>
#include <chrono>

// Exclusao em duas confirmacoes (design-system 5.8). O passo 2 exige segurar o
// botao de filtro (X), para que apertos repetidos de A nunca excluam.

namespace radiolog {

namespace {

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

using Step = DeleteFlow::Step;

// Vive mais que o dialogo: as respostas dos trabalhos caem aqui.
struct State {
    DeleteFlow flow;
    bool open = true;
    DeletePlan plan;
    DeleteResult result;
};

class DeleteDialog : public ShellScreen {
public:
    DeleteDialog(AppContext& app, const std::string& metadataFile)
        : app(app), file(metadataFile), state(std::make_shared<State>()) {}

    ~DeleteDialog() override { state->open = false; }

    void enter(const Route&) override { plan(false); }
    void leave() override {
        state->open = false;
        if (state->flow.step == Step::Planning) { app.worker.cancel("delete-plan"); }
    }

    bool allowsGlobalCombos() const override { return false; }
    bool wantsRepeat(Action) const override { return false; }

    bool handle(const ActionEvent& event) override {
        apply(state->flow.handle(event.action, event.phase, event.modified, nowMs()));
        return true;
    }

    int redrawAfterMs() const override { return state->flow.holding() ? 33 : -1; }

    void draw(const Rect&, bool) override {
        const int64_t now = nowMs();
        const float held = state->flow.progress(now);
        if (state->flow.holding()) {
            // O soltar pode se perder (foco, suspensao): confere o botao.
            const Button button = buttonFor(kit::controls(), Action::Filter);
            const bool down = button != Button::None && app.platform.physicalButtons()[(size_t)button];
            apply(state->flow.tick(down, now));
        }
        const theme::Metrics& m = kit::metrics();
        const float title = widgets::lineHeight(theme::Font::Title) + m.space[1];
        const float body = widgets::lineHeight(theme::Font::Body) + m.space[0];
        const float meta = widgets::lineHeight(theme::Font::Meta) + m.space[0];
        const float buttons = m.rowMenu;
        const RecordingSummary& item = state->plan.item;
        const std::string what = describe();

        switch (state->flow.step) {
            case Step::Planning:
            case Step::Working: {
                Rect inner = kit::modal(title + body);
                line(inner, theme::Font::Title, theme::TEXT,
                    state->flow.step == Step::Working ? "Excluindo…" : "Conferindo a gravação…", title);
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
                if (state->flow.retry) { choices(kit::takeBottom(inner, buttons), "Fechar", "Tentar de novo", false); }
                else {
                    Rect row = kit::takeBottom(inner, buttons);
                    kit::button({ row.x + row.w / 4, row.y, row.w / 2, row.h }, "Fechar", true);
                }
                break;
            }
        }
    }

    std::vector<Hint> hints() const override {
        switch (state->flow.step) {
            case Step::Confirm:
                return { { Action::Left, "Escolher" }, { Action::Confirm, "Confirmar" }, { Action::Back, "Cancelar" } };
            case Step::Hold:
                return { { Action::Filter, "Segure 2 s para excluir" }, { Action::Back, "Cancelar" } };
            case Step::Working:
                return {};
            case Step::Failed:
                if (state->flow.retry) {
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
        if (item.part > 1) { out += " \xC2\xB7 parte " + partLabel(item.part); }
        const Annotation* none = nullptr;
        const Opt<Annotation> notes = app.annotations.get(item.recordingId);
        const EffectiveStation station = effectiveStation(item, notes ? &*notes : none);
        if (!station.name.empty()) { out = station.name + " \xC2\xB7 " + out; }
        return out;
    }

    void choices(const Rect& row, const std::string& cancel, const std::string& confirm, bool danger) {
        const float gap = kit::metrics().gap, w = (row.w - gap) / 2;
        kit::button({ row.x, row.y, w, row.h }, cancel, !state->flow.confirmSelected);
        const Rect right{ row.x + w + gap, row.y, w, row.h };
        kit::button(right, confirm, state->flow.confirmSelected, danger && state->flow.confirmSelected);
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
        return status.state != PlayState::Stopped
            && status.key == state->plan.item.metadataFile;
    }

    void apply(DeleteFlow::Effect effect) {
        switch (effect) {
            case DeleteFlow::Effect::Close: app.closeOverlay(); break;
            case DeleteFlow::Effect::Execute: execute(); break;
            case DeleteFlow::Effect::Retry: plan(true); break;
            case DeleteFlow::Effect::None: break;
        }
    }

    void plan(bool recover) {
        const RecordingSummary* item = kit::findItem(app.view, file);
        state->flow.planning();
        if (!item) {
            fail("A gravação não está mais na pasta.", false);
            return;
        }
        const RecordingSummary copy = *item;
        const std::string folder = app.view->folder;
        const bool active = app.view->activeRecordingPresent || !app.view->complete;
        AppContext* context = &app;
        std::shared_ptr<State> shared = state;
        // O plano e do trabalho; State so e tocado na thread principal (draw o le).
        auto planned = std::make_shared<DeletePlan>();
        kit::postUrgent(app, "delete-plan", false,
            [context, planned, copy, folder, recover, active](const std::atomic<bool>& cancel) {
                if (recover) { (void)context->deletion.recover(folder, active); }
                *planned = context->deletion.plan(folder, copy, &cancel);
            },
            [context, shared, planned] {
                if (!shared->open) { return; }
                shared->plan = *planned;
                shared->flow.planned(shared->plan.allowed());
                if (!shared->plan.allowed()) { shared->result.message = shared->plan.blockMessage; }
                context->requestRedraw();
            });
    }

    void fail(const std::string& message, bool retry) {
        state->flow.fail(retry);
        state->result.message = message;
    }

    void execute() {
        if (isPlaying()) { app.player.stop(); }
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
                        context->toast("Excluída \xC2\xB7 " + formatBytes(plan.bytesFreed) + " liberados", Tone::Ok);
                        if (shared->open) { context->closeOverlay(); }
                        kit::forgetItem(name);
                        return;
                    }
                    shared->flow.fail(result->outcome != DeleteOutcome::Blocked);
                    context->requestRedraw();
                });
        });
    }

    AppContext& app;
    const std::string file;
    std::shared_ptr<State> state;
};

}

std::unique_ptr<IScreen> createDeleteDialog(AppContext& app, const std::string& metadataFile) {
    return std::make_unique<DeleteDialog>(app, metadataFile);
}

}
