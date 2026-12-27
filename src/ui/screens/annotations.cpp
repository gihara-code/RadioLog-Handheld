#include "core/format.h"
#include "ui/kit.h"
#include "ui/screens/annotations_shared.h"
#include "ui/selector.h"
#include "ui/sinpo.h"

#include <algorithm>
#include <cmath>

// Anotacoes (design-system 5.4). Cada mudanca e salva na hora.

namespace radiolog {

namespace {

enum Field { Station, Country, Language, SinpoField, Rating, Tags, Comments, FIELD_COUNT };
const char* const LABELS[FIELD_COUNT] = { "Emissora", "País", "Idioma", "SINPO", "Avaliação", "Etiquetas",
    "Comentário" };

struct Original {
    std::vector<DetailField> fields;

    Opt<std::string> get(const char* key) const {
        for (const DetailField& field : fields) {
            if (field.key == key) { return field.value; }
        }
        return std::nullopt;
    }
};

class AnnotationsScreen : public ShellScreen {
public:
    explicit AnnotationsScreen(AppContext& app) : app(app), original(std::make_shared<Original>()) {}

    std::string menuTarget() const override { return file; }

    void enter(const Route& route) override {
        if (!route.metadataFile.empty() && route.metadataFile != entered) {
            file = entered = route.metadataFile;
            list = {};
            undo.reset();
        }
        else if (!route.metadataFile.empty()) {
            file = route.metadataFile;
        }
    }

    void leave() override {
        undo.reset();
        entered.clear();
    }

    bool handle(const ActionEvent& event) override {
        const RecordingSummary* item = kit::findItem(app.view, file);
        if (!item || item->recordingId.empty()) { return false; }
        const bool failed = !kit::annotationError().empty();
        const size_t total = FIELD_COUNT + (failed ? 1 : 0);
        if (event.action == Action::Up || event.action == Action::Down) {
            const size_t before = list.selected;
            list.handle(event, total, visible);
            if (list.selected != before) { undo.reset(); }
            return true;
        }
        if (event.modified) { return false; }
        const int field = (int)list.selected - (failed ? 1 : 0);
        if (event.action == Action::Left || event.action == Action::Right) {
            if (event.phase != Phase::Release && field == Rating) {
                Annotation a = read(*item);
                const int now = a.rating.value_or(0);
                const int next = std::clamp(now + (event.action == Action::Right ? 1 : -1), 0, 5);
                a.rating = next ? Opt<int>(next) : Opt<int>();
                if (next != now) { write(a); }
            }
            return true;
        }
        if (event.phase != Phase::Press) { return false; }
        switch (event.action) {
            case Action::Confirm:
                if (field < 0) { kit::saveAnnotations(app); }
                else { edit(*item, field); }
                return true;
            case Action::Filter:
                if (field >= 0) { clearOrUndo(*item, field); }
                return true;
            case Action::Annotate:
                repeatLast(*item);
                return true;
            case Action::Previous:
            case Action::Next:
                neighbour(event.action == Action::Next ? 1 : -1);
                return true;
            default:
                return false;
        }
    }

    std::vector<Hint> hints() const override {
        const RecordingSummary* item = kit::findItem(app.view, file);
        if (!item || item->recordingId.empty()) { return { { Action::Back, "Voltar" } }; }
        const bool failed = !kit::annotationError().empty();
        const int field = (int)list.selected - (failed ? 1 : 0);
        if (field < 0) { return { { Action::Confirm, "Tentar de novo" }, { Action::Back, "Voltar" } }; }
        std::vector<Hint> out{ { Action::Confirm, field == Rating ? "Mudar" : "Editar" } };
        out.push_back({ Action::Filter, undo && undo->field == field ? "Desfazer" : "Limpar" });
        out.push_back({ Action::Annotate, "Repetir última" });
        out.push_back({ Action::Back, "Voltar" });
        return out;
    }

    void draw(const Rect& area, bool) override {
        const theme::Metrics& m = kit::metrics();
        const RecordingSummary* item = kit::findItem(app.view, file);
        if (!item) {
            widgets::message(area, "Nada para anotar", "A gravação não está mais na pasta.");
            return;
        }
        if (item->recordingId.empty()) {
            widgets::message(area, "Sem identificador",
                "O arquivo de dados está ilegível: não dá para anotar.");
            return;
        }
        load(*item);
        const UiProfile profile = kit::profile();
        Rect inner = kit::inset(area, m.margin, m.space[1]);
        Rect context{}, session{};
        if (kit::narrowed(area)) {
            // So o formulario.
        }
        else if (profile == UiProfile::Wide) {
            context = inner;
            context.w = std::floor((inner.w - m.gap) * 0.45f);
            context.x = inner.x + inner.w - context.w;
            inner.w -= context.w + m.gap;
        }
        else if (profile == UiProfile::FullHd) {
            context = { inner.x + 880 + m.gap, inner.y, 500, inner.h };
            session = { context.x + context.w + m.gap, inner.y, inner.x + inner.w - (context.x + context.w + m.gap),
                inner.h };
            inner.w = 880;
        }
        drawForm(inner, *item);
        if (context.w > 0) { drawOriginal(context, *item); }
        if (session.w > 0) { drawSession(session, *item); }
    }

private:
    struct Undo {
        int field = 0;
        Annotation before;
    };

    Annotation read(const RecordingSummary& item) const {
        Opt<Annotation> a = app.annotations.get(item.recordingId);
        if (a) { return *a; }
        Annotation fresh;
        fresh.recordingId = item.recordingId;
        return fresh;
    }

    void write(const Annotation& annotation) {
        const Status status = app.annotations.put(annotation);
        if (!status) { app.toast(status.message, Tone::Error); }
        app.requestRedraw();
    }

    // Aplica change sobre a anotacao atual do item (que pode ter saido da tela).
    void change(const std::string& id, const std::function<void(Annotation&)>& apply) {
        Annotation a = app.annotations.get(id).value_or(Annotation{});
        a.recordingId = id;
        apply(a);
        write(a);
    }

    static std::string value(const Annotation& a, int field) {
        switch (field) {
            case Station: return a.station.value_or("");
            case Country: return a.country.value_or("");
            case Language: return a.language.value_or("");
            case SinpoField: return hasSinpo(a.sinpo) ? sinpoText(a.sinpo) : std::string();
            case Tags: return joinTags(a.tags);
            case Comments: return a.comments.value_or("");
            default: return "";
        }
    }

    void edit(const RecordingSummary& item, int field) {
        undo.reset();
        const std::string id = item.recordingId;
        const Annotation a = read(item);
        if (field == Station || field == Country || field == Language || field == Tags) {
            SelectorOptions options;
            options.title = LABELS[field];
            options.field = field == Station ? SuggestionField::Station : field == Country ? SuggestionField::Country
                : field == Language ? SuggestionField::Language : SuggestionField::Tag;
            if (field == Tags) {
                options.multiple = true;
                options.selected = a.tags;
            }
            else if (!value(a, field).empty()) {
                options.selected = { value(a, field) };
            }
            if (field == Station) {
                if (item.memoryName) { options.context.push_back({ *item.memoryName, "Memória" }); }
                if (item.stationName) { options.context.push_back({ *item.stationName, "RDS" }); }
            }
            if (field == Country) {
                options.catalog = &countryNames();
                if (auto c = original->get("station.country")) { options.context.push_back({ *c, "SDR++" }); }
            }
            if (field == Language) {
                options.catalog = &languageNames();
                if (auto c = original->get("station.language")) { options.context.push_back({ *c, "SDR++" }); }
            }
            options.apply = [this, id, field](const std::vector<std::string>& chosen) {
                change(id, [&](Annotation& out) {
                    const Opt<std::string> one = chosen.empty() ? Opt<std::string>() : Opt<std::string>(chosen.front());
                    if (field == Station) { out.station = one; }
                    else if (field == Country) { out.country = one; }
                    else if (field == Language) { out.language = one; }
                    else { out.tags = chosen; }
                });
            };
            app.openOverlay(createSelector(app, std::move(options)));
        }
        else if (field == SinpoField) {
            app.openOverlay(createSinpo(app, a.sinpo, [this, id](const std::array<Opt<int>, 5>& sinpo) {
                change(id, [&](Annotation& out) { out.sinpo = sinpo; });
            }));
        }
        else if (field == Comments) {
            app.editText("Comentário", a.comments.value_or(""), [this, id](Opt<std::string> text) {
                if (!text) { return; }
                change(id, [&](Annotation& out) {
                    out.comments = text->empty() ? Opt<std::string>() : *text;
                });
            });
        }
        else if (field == Rating) {
            Annotation next = a;
            next.rating = !a.rating ? Opt<int>(1) : *a.rating < 5 ? Opt<int>(*a.rating + 1) : Opt<int>();
            write(next);
        }
    }

    void clearOrUndo(const RecordingSummary& item, int field) {
        if (undo && undo->field == field) {
            const Annotation before = undo->before;
            undo.reset();
            write(before);
            return;
        }
        const Annotation before = read(item);
        Annotation after = before;
        switch (field) {
            case Station: after.station.reset(); break;
            case Country: after.country.reset(); break;
            case Language: after.language.reset(); break;
            case SinpoField: after.sinpo = {}; break;
            case Rating: after.rating.reset(); break;
            case Tags: after.tags.clear(); break;
            case Comments: after.comments.reset(); break;
        }
        if (field == Rating ? !before.rating : value(before, field).empty()) { return; }
        write(after);
        undo = Undo{ field, before };
        const Button button = buttonFor(kit::controls(), Action::Filter);
        app.toast(std::string("Campo limpo: ") + LABELS[field] + " \xC2\xB7 " + buttonLabel(button) + " desfaz", Tone::Ok);
    }

    // Copia emissora, pais e idioma da ultima anotada, so nos campos vazios.
    void repeatLast(const RecordingSummary& item) {
        const Opt<Annotation> last = app.annotations.latest(item.recordingId);
        Annotation a = read(item);
        std::string copied;
        auto copy = [&](Opt<std::string>& to, const Opt<std::string>& from, const char* label) {
            if (to || !from) { return; }
            to = from;
            copied += (copied.empty() ? "" : ", ") + std::string(label);
        };
        if (last) {
            copy(a.station, last->station, "emissora");
            copy(a.country, last->country, "país");
            copy(a.language, last->language, "idioma");
        }
        if (copied.empty()) {
            app.toast("Nada para copiar", Tone::Warn);
            return;
        }
        undo.reset();
        write(a);
        app.toast("Copiado: " + copied, Tone::Ok);
    }

    void neighbour(int direction) {
        const int total = (int)app.results.size();
        int index = -1;
        for (int i = 0; i < total; i++) {
            if (app.view->items[app.results[i]].metadataFile == file) { index = i; }
        }
        for (int i = index + direction; index >= 0 && i >= 0 && i < total; i += direction) {
            const RecordingSummary& other = app.view->items[app.results[i]];
            if (!other.recordingId.empty()) {
                file = other.metadataFile;
                undo.reset();
                return;
            }
        }
        app.toast(direction > 0 ? "Não há próxima gravação" : "Não há gravação anterior", Tone::Warn);
    }

    void load(const RecordingSummary& item) {
        const std::string key = item.metadataFile;
        if (key == dataKey) { return; }
        dataKey = key;
        original = std::make_shared<Original>();
        auto result = std::make_shared<Original>();
        std::shared_ptr<Original> holder = original;
        AppContext* context = &app;
        const RecordingSummary copy = item;
        kit::postUrgent(app, "annotations-details", false,
            [context, result, copy](const std::atomic<bool>&) {
                RecordingDetails details;
                if (context->catalog.loadDetails(copy, details)) { result->fields = std::move(details.fields); }
            },
            [context, holder, result] {
                *holder = *result;
                context->requestRedraw();
            });
    }

    // O que o SDR++ registrou sobre o campo focado.
    std::string hintFor(const RecordingSummary& item, int field) const {
        std::string out;
        auto add = [&](const std::string& label, const Opt<std::string>& value) {
            if (value) { out += (out.empty() ? "" : " \xC2\xB7 ") + label + ": " + *value; }
        };
        switch (field) {
            case Station:
                add("Memória", item.memoryName);
                add("RDS", item.stationName);
                break;
            case Country: add("Do SDR++", original->get("station.country")); break;
            case Language: add("Do SDR++", original->get("station.language")); break;
            case SinpoField: add("SNR médio", original->get("signal.snr_mean")); break;
            case Rating: return "Esquerda e direita mudam as estrelas.";
            default: break;
        }
        return out;
    }

    void drawForm(Rect area, const RecordingSummary& item) {
        const theme::Metrics& m = kit::metrics();
        const std::string& error = kit::annotationError();
        const bool failed = !error.empty();
        const size_t total = FIELD_COUNT + (failed ? 1 : 0);
        const Annotation a = read(item);
        const Rect note = kit::takeBottom(area, widgets::lineHeight(theme::Font::Meta) + m.space[1]);
        const float gap = m.space[0];
        const float step = m.rowMenu + gap;
        visible = std::max<size_t>(1, (size_t)((area.h + gap) / step));
        list.clamp(total, visible);
        const float width = area.w - (total > visible ? m.scrollbar + m.space[1] : 0);
        const float labelW = widgets::textWidth(theme::Font::Body, "Comentário") + m.space[3] * 2;
        for (size_t i = list.first; i < total && i < list.first + visible; i++) {
            const Rect row{ area.x, area.y + (i - list.first) * step, width, m.rowMenu };
            const bool focus = i == list.selected;
            const int field = (int)i - (failed ? 1 : 0);
            widgets::row(row, false, focus);
            Rect inner = kit::inset(row, m.space[2], 0);
            if (field < 0) {
                widgets::fill(kit::inset(row, m.space[1], m.space[1]), theme::REC, m.radiusSm);
                widgets::text(kit::inset(row, m.space[3], 0), theme::Font::Body, 0xFFFFFFFF,
                    "Anotação não salva: " + error);
                continue;
            }
            widgets::text({ inner.x, inner.y, labelW, inner.h }, theme::Font::Body,
                focus ? theme::TEXT : theme::TEXT_MUTED, LABELS[field]);
            Rect val{ inner.x + labelW, inner.y, inner.w - labelW, inner.h };
            const uint32_t muted = focus ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED;
            if (field == Rating) {
                const float s = std::floor(m.font[(int)theme::Font::Meta] * 0.6f);
                const float cy = val.y + val.h / 2;
                if (focus) { kit::triangle({ val.x, cy - s / 2, s, s }, kit::Dir::Left, muted); }
                const float x = val.x + s + m.space[2];
                const float starsW = starsWidth();
                if (a.rating) {
                    widgets::stars({ x, val.y, starsW, val.h }, a.rating);
                    kit::userDot(x + starsW + m.space[2], cy);
                }
                else {
                    widgets::text({ x, val.y, val.x + val.w - x, val.h }, theme::Font::Body, muted, TEXT_UNAVAILABLE);
                }
                if (focus) {
                    const float right = x + std::max(starsW, widgets::textWidth(theme::Font::Body, TEXT_UNAVAILABLE))
                        + m.space[3] + m.space[1];
                    kit::triangle({ right, cy - s / 2, s, s }, kit::Dir::Right, muted);
                }
                continue;
            }
            // Seta de "abre".
            const float arrow = std::floor(m.font[(int)theme::Font::Meta] * 0.6f);
            const float cx = val.x + val.w - arrow / 2, cy = val.y + val.h / 2;
            kit::line(cx - arrow / 4, cy - arrow / 2, cx + arrow / 4, cy, muted, 2.0f);
            kit::line(cx + arrow / 4, cy, cx - arrow / 4, cy + arrow / 2, muted, 2.0f);
            val.w -= arrow + m.space[2];
            const std::string text = value(a, field);
            if (text.empty()) {
                widgets::text(val, theme::Font::Body, muted, TEXT_UNAVAILABLE);
            }
            else {
                kit::userDot(val.x, cy);
                val.x += m.space[3];
                val.w -= m.space[3];
                widgets::text(val, theme::Font::Body, theme::TEXT, text);
            }
        }
        widgets::scrollbar(area, list.first, visible, total);
        const int field = (int)list.selected - (failed ? 1 : 0);
        const std::string hint = field >= 0 ? hintFor(item, field) : std::string();
        widgets::text(note, theme::Font::Meta, theme::TEXT_MUTED, hint.empty() ? "Salvo automaticamente." : hint);
    }

    void drawOriginal(const Rect& rect, const RecordingSummary& item) {
        const theme::Metrics& m = kit::metrics();
        widgets::panel(rect, "Registrado pelo SDR++", false);
        Rect inner = kit::panelContent(rect, "Registrado pelo SDR++");
        widgets::frequency(kit::takeTop(inner, m.font[(int)theme::Font::FreqRow] * 1.5f), item.frequencyHz, false);
        const float line = widgets::lineHeight(theme::Font::Meta) + m.space[1];
        auto row = [&](const std::string& label, const Opt<std::string>& value) {
            if (!value || value->empty() || inner.h < line) { return; }
            const Rect r = kit::takeTop(inner, line);
            widgets::text({ r.x, r.y, r.w * 0.4f, r.h }, theme::Font::Meta, theme::TEXT_MUTED, label);
            widgets::text({ r.x + r.w * 0.4f, r.y, r.w * 0.6f, r.h }, theme::Font::Meta, theme::TEXT, *value);
        };
        if (item.startUtcMs) {
            row("Início", formatDate(*item.startUtcMs, item.utcOffsetMinutes) + " "
                + formatTime(*item.startUtcMs, item.utcOffsetMinutes));
        }
        if (item.durationS) { row("Duração", formatDuration(*item.durationS)); }
        row("Modo", item.mode);
        row("Banda", item.band);
        row("Memória", item.memoryName);
        row("RDS (PS)", item.stationName);
        row("Radiotexto", original->get("station.rds.radiotext"));
        row("País", original->get("station.country"));
        row("Idioma", original->get("station.language"));
        row("SNR médio", original->get("signal.snr_mean"));
        row("Nível médio", original->get("signal.level_mean"));
    }

    void drawSession(const Rect& rect, const RecordingSummary& item) {
        const theme::Metrics& m = kit::metrics();
        widgets::panel(rect, "Sessão", false);
        Rect inner = kit::panelContent(rect, "Sessão");
        std::vector<const RecordingSummary*> parts;
        if (!item.sessionId.empty()) {
            for (const RecordingSummary& other : app.view->items) {
                if (other.sessionId == item.sessionId) { parts.push_back(&other); }
            }
        }
        if (parts.size() < 2) {
            widgets::text(kit::takeTop(inner, widgets::lineHeight(theme::Font::Meta)), theme::Font::Meta,
                theme::TEXT_MUTED, "Gravação sem outras partes.");
            return;
        }
        std::stable_sort(parts.begin(), parts.end(),
            [](const RecordingSummary* a, const RecordingSummary* b) { return partOrder(a->part) < partOrder(b->part); });
        for (const RecordingSummary* part : parts) {
            if (inner.h < m.rowMenu) { break; }
            const Rect row = kit::takeTop(inner, m.rowMenu);
            kit::takeTop(inner, m.space[0]);
            widgets::row(row, part == &item, false);
            const Rect text = kit::inset(row, m.space[2], 0);
            widgets::text(text, theme::Font::Meta, theme::TEXT, "Parte " + partLabel(part->part));
            const Opt<Annotation> notes = app.annotations.get(part->recordingId);
            const std::string right = std::string(notes && !notes->empty() ? "anotada \xC2\xB7 " : "")
                + (part->durationS ? formatDuration(*part->durationS) : std::string());
            widgets::text(text, theme::Font::Meta, theme::TEXT_MUTED, right, widgets::Align::Right);
        }
    }

    AppContext& app;
    std::string file, entered, dataKey;
    std::shared_ptr<Original> original;
    widgets::ListState list;
    size_t visible = 1;
    Opt<Undo> undo;
};

}

std::unique_ptr<IScreen> createAnnotationsScreen(AppContext& app) {
    return std::make_unique<AnnotationsScreen>(app);
}

}
