#include "core/format.h"
#include "ui/screens/shared.h"

#include <algorithm>
#include <chrono>
#include <cmath>

// Detalhes em secoes. Separa o que veio do SDR++ (texto normal), o que o
// usuario anotou (ponto e cor USER) e o que nao foi registrado.

namespace radiolog {

namespace screens {

namespace {

int64_t clockMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Quebra em linhas pela largura; o excesso de uma palavra longa e cortado em
// caracteres inteiros.
std::vector<std::string> wrap(const std::string& value, theme::Font font, float width) {
    std::vector<std::string> lines;
    std::string line;
    auto fits = [&](const std::string& s) { return widgets::textWidth(font, s) <= width; };
    size_t pos = 0;
    while (pos < value.size()) {
        const char c = value[pos];
        if (c == '\n') {
            lines.push_back(line);
            line.clear();
            pos++;
            continue;
        }
        size_t end = value.find_first_of(" \n", pos + (c == ' ' ? 1 : 0));
        if (end == std::string::npos) { end = value.size(); }
        const std::string word = value.substr(pos, end - pos);
        pos = end;
        if (fits(line + word)) {
            line += word;
            continue;
        }
        if (!line.empty()) {
            lines.push_back(line);
            line.clear();
        }
        size_t start = word.find_first_not_of(' ');
        if (start == std::string::npos) { continue; }
        for (size_t i = start; i < word.size();) {
            size_t next = i + 1;
            while (next < word.size() && ((unsigned char)word[next] & 0xC0) == 0x80) { next++; }
            const std::string piece = word.substr(i, next - i);
            if (!line.empty() && !fits(line + piece)) {
                lines.push_back(line);
                line.clear();
            }
            line += piece;
            i = next;
        }
    }
    if (!line.empty()) { lines.push_back(line); }
    return lines;
}

std::string displayable(std::string value) {
    for (size_t at = 0; (at = value.find("\xE2\x86\x92", at)) != std::string::npos;) { value.replace(at, 3, "»"); }
    return value;
}

enum class Mark { Diamond, Square, Circle, Down, Up, Cross, Ring };

Mark markOf(const std::string& type, uint32_t& color) {
    color = theme::TEXT;
    if (type == "frequency_change" || type == "band_change") { color = theme::ACCENT; return Mark::Diamond; }
    if (type == "rds_change") { color = theme::USER; return Mark::Circle; }
    if (type == "signal_lost" || type == "audio_interrupted") { color = theme::WARN; return Mark::Down; }
    if (type == "signal_recovered" || type == "audio_resumed") { color = theme::GOOD; return Mark::Up; }
    if (type == "overload") { color = theme::BAD; return Mark::Cross; }
    for (const char* known : { "mode_change", "bandwidth_change", "gain_change", "agc_change", "squelch_change",
             "stereo_change", "bias_tee_change", "iq_sample_rate_change", "audio_sample_rate_change" }) {
        if (type == known) { return Mark::Square; }
    }
    color = theme::TEXT_MUTED;
    return Mark::Ring;
}

void drawMark(const Rect& box, const std::string& type) {
    uint32_t color = 0;
    const Mark mark = markOf(type, color);
    const float cx = box.x + box.w / 2, cy = box.y + box.h / 2, r = box.w / 2;
    switch (mark) {
        case Mark::Diamond:
            kit::triangle({ box.x, cy - r, box.w, r }, kit::Dir::Up, color);
            kit::triangle({ box.x, cy, box.w, r }, kit::Dir::Down, color);
            break;
        case Mark::Square: widgets::fill({ cx - r * 0.75f, cy - r * 0.75f, r * 1.5f, r * 1.5f }, color); break;
        case Mark::Circle: kit::dot(cx, cy, r * 0.85f, color); break;
        case Mark::Down: kit::triangle(box, kit::Dir::Down, color); break;
        case Mark::Up: kit::triangle(box, kit::Dir::Up, color); break;
        case Mark::Cross:
            kit::line(box.x, box.y, box.x + box.w, box.y + box.h, color, 2.5f);
            kit::line(box.x, box.y + box.h, box.x + box.w, box.y, color, 2.5f);
            break;
        case Mark::Ring: kit::stroke({ cx - r, cy - r, 2 * r, 2 * r }, color, r, 2.0f); break;
    }
}

DetailSection coreSection(Section section) {
    switch (section) {
        case Section::RadioFrequency: return DetailSection::RadioFrequency;
        case Section::Signal: return DetailSection::Signal;
        case Section::Rds: return DetailSection::Rds;
        case Section::SdrReceiver: return DetailSection::SdrReceiver;
        case Section::Equipment: return DetailSection::Equipment;
        case Section::Antenna: return DetailSection::Antenna;
        case Section::Location: return DetailSection::Location;
        case Section::Events: return DetailSection::Events;
        case Section::Session: return DetailSection::Session;
        default: return DetailSection::Recording;
    }
}

}

const char* sectionName(Section section) {
    static const char* NAMES[] = { "Gravação", "Suas anotações", "Radiofrequência", "Sinal", "RDS", "Receptor SDR",
        "Equipamento", "Antena", "Localização", "Eventos", "Sessão" };
    return NAMES[(int)section];
}

struct DetailsView::Loaded {
    std::string file;
    RecordingDetails details;
    Status status;
    WaveformPtr wave;
};

struct DetailsView::Block {
    enum class Kind { Pair, Text, Event, Part };
    Kind kind = Kind::Text;
    std::string label, value;
    uint32_t color = theme::TEXT;
    theme::Font font = theme::Font::Body;
    bool user = false;
    float height = 0;
    int index = 0;                  // evento
    const RecordingSummary* part = nullptr;
};

DetailsView::DetailsView(AppContext& app, const std::string& jobKey) : app(app), jobKey(jobKey) {}

const RecordingSummary* DetailsView::item() const { return kit::findItem(app.view, target); }

void DetailsView::show(const std::string& metadataFile, int delayMs) {
    if (metadataFile != target) {
        target = metadataFile;
        dueMs = clockMs() + delayMs;
    }
    delay = delayMs;
}

int DetailsView::redrawAfterMs() const {
    if (!dueMs) { return -1; }
    return (int)std::max<int64_t>(0, dueMs - clockMs());
}

void DetailsView::refresh() {
    const RecordingSummary* current = item();
    if (!current) { return; }
    const std::string key = target + "|" + std::to_string(current->audioMtimeNs) + "|"
        + std::to_string(current->audioBytes.value_or(0)) + "|" + std::to_string((int)current->state) + "|"
        + std::to_string(current->durationS.value_or(-1));
    if (key == wantedKey) {
        dueMs = 0;
        return;
    }
    if (clockMs() < dueMs) { return; }
    dueMs = 0;
    wantedKey = key;
    auto result = std::make_shared<Loaded>();
    result->file = target;
    const RecordingSummary summary = *current;
    AppContext* context = &app;
    const std::shared_ptr<uint64_t> counter = serial;
    const uint64_t request = ++*counter;
    std::shared_ptr<Loaded>* slot = &loaded;
    kit::postUrgent(app, jobKey, false,
        [context, result, summary](const std::atomic<bool>&) {
            result->status = context->catalog.loadDetails(summary, result->details);
            if (!summary.recordingId.empty() && summary.audioBytes) {
                result->wave = context->waveforms.load(
                    { summary.recordingId, *summary.audioBytes, summary.audioMtimeNs });
            }
        },
        // A tela vive enquanto o app vive; so o pedido mais recente vale.
        [context, result, counter, request, slot] {
            if (*counter != request) { return; }
            *slot = result;
            context->requestRedraw();
        });
}

bool DetailsView::selectable(Section section) const {
    return section == Section::Events || section == Section::Session;
}

std::string DetailsView::banner(uint32_t& color) const {
    const RecordingSummary* current = item();
    if (!current) { return {}; }
    color = theme::WARN;
    if (current->state == RecordingState::Active) {
        color = theme::REC;
        return "Gravação em andamento no SDR++";
    }
    if (current->warnings & WarnUnreadable) {
        color = theme::BAD;
        return "Arquivo de dados ilegível: só o que existe no disco é mostrado";
    }
    if (current->warnings & WarnAudioMissing) {
        color = theme::BAD;
        return "Áudio não encontrado; detalhes e anotações continuam disponíveis";
    }
    if (current->state == RecordingState::Incomplete) {
        return "Incompleta: " + (current->finalizationReason ? reasonLabel(*current->finalizationReason)
                                                             : std::string("motivo não informado"));
    }
    if (current->warnings & WarnDuplicateId) { return "Identificador repetido em outra gravação"; }
    if (current->warnings & WarnSizeMismatch) { return "Tamanho do áudio diferente do registrado"; }
    return {};
}

float DetailsView::bannerHeight(float width) const {
    uint32_t color = 0;
    const std::string text = banner(color);
    if (text.empty()) { return 0; }
    const theme::Metrics& m = kit::metrics();
    const size_t lines = std::min<size_t>(2, wrap(text, theme::Font::Meta, width - 2 * m.space[2]).size());
    return lines * widgets::lineHeight(theme::Font::Meta) + m.space[1];
}

void DetailsView::drawBanner(const Rect& rect) const {
    uint32_t color = 0;
    const std::string text = banner(color);
    if (text.empty()) { return; }
    const theme::Metrics& m = kit::metrics();
    widgets::fill(rect, theme::BG_ROW, m.radiusSm);
    widgets::fill({ rect.x, rect.y, m.focusBar, rect.h }, color);
    const Rect inner = kit::inset(rect, m.space[2], m.space[0]);
    const std::vector<std::string> lines = wrap(text, theme::Font::Meta, inner.w);
    const float height = widgets::lineHeight(theme::Font::Meta);
    for (size_t i = 0; i < lines.size() && i < 2; i++) {
        widgets::text({ inner.x, inner.y + i * height, inner.w, height }, theme::Font::Meta, theme::TEXT, lines[i]);
    }
}

void DetailsView::drawWave(const Rect& rect) const {
    const theme::Metrics& m = kit::metrics();
    widgets::fill(rect, theme::BG_ROW, m.radiusMd);
    const Rect inner = kit::inset(rect, m.space[1], m.space[1]);
    const Waveform* wave = loaded && loaded->file == target ? loaded->wave.get() : nullptr;
    const float middle = std::floor(inner.y + inner.h / 2);
    if (!wave || wave->ready <= 0) {
        const RecordingSummary* current = item();
        const char* text = current && !playable(*current) ? "Sem forma de onda" : "Onda gerada ao tocar";
        const float width = widgets::textWidth(theme::Font::Meta, text) + 2 * m.space[2];
        for (float x = inner.x; x < inner.x + inner.w; x += 6) {
            widgets::fill({ x, middle, 2, 2 }, theme::WAVE_IDLE);
        }
        widgets::fill({ inner.x + (inner.w - width) / 2, inner.y, width, inner.h }, theme::BG_ROW);
        widgets::text(inner, theme::Font::Meta, theme::TEXT_MUTED, text, widgets::Align::Center);
        return;
    }
    const bool full = kit::profile() == UiProfile::FullHd;
    const float bar = full ? 3 : 2, step = bar + (full ? 2 : 1);
    const int bars = (int)(inner.w / step);
    const int ready = std::min(wave->ready, (int)wave->bins.size());
    // Ganho so visual, ate o pico do arquivo e no maximo +24 dB.
    int peak = 1;
    for (int i = 0; i < ready; i++) {
        peak = std::max({ peak, std::abs((int)wave->bins[i].min), std::abs((int)wave->bins[i].max) });
    }
    const float gain = std::min(127.0f / peak, 15.85f) / 127.0f;
    const int total = wave->complete ? (int)wave->bins.size() : Waveform::BINS;
    for (int b = 0; b < bars; b++) {
        const int from = (int)((int64_t)b * total / bars);
        const int to = std::max(from + 1, (int)((int64_t)(b + 1) * total / bars));
        int low = 0, high = 0;
        for (int i = from; i < to && i < ready; i++) {
            low = std::min(low, (int)wave->bins[i].min);
            high = std::max(high, (int)wave->bins[i].max);
        }
        const float top = std::min(inner.h / 2, high * gain * inner.h / 2);
        const float bottom = std::min(inner.h / 2, -low * gain * inner.h / 2);
        widgets::fill({ inner.x + b * step, middle - std::max(1.0f, top), bar,
                          std::max(1.0f, top) + std::max(1.0f, bottom) }, theme::WAVE_IDLE);
    }
}

std::vector<DetailsView::Block> DetailsView::build(Section section, float width) const {
    std::vector<Block> out;
    const RecordingSummary* current = item();
    if (!current) { return out; }
    const theme::Metrics& m = kit::metrics();
    const float body = widgets::lineHeight(theme::Font::Body) + m.space[0];
    const float meta = widgets::lineHeight(theme::Font::Meta) + m.space[0] / 2;

    auto text = [&](const std::string& value, uint32_t color, theme::Font font) {
        for (const std::string& line : wrap(value, font, width)) {
            Block block;
            block.value = line;
            block.color = color;
            block.font = font;
            block.height = font == theme::Font::Meta ? meta : body;
            out.push_back(block);
        }
    };
    // Rotulo a esquerda e valor a direita; se nao couber, o valor desce.
    auto pair = [&](const std::string& label, const std::string& value, uint32_t color, bool user) {
        const float dotRoom = user ? 3 * m.space[1] : 0;
        const bool fitsRow = value.find('\n') == std::string::npos
            && widgets::textWidth(theme::Font::Body, label) + widgets::textWidth(theme::Font::Body, value)
                    + dotRoom + m.gap <= width;
        Block block;
        block.kind = Block::Kind::Pair;
        block.label = label;
        block.color = color;
        block.user = user;
        block.height = body;
        if (fitsRow) {
            block.value = value;
            out.push_back(block);
            return;
        }
        out.push_back(block);
        for (const std::string& line : wrap(value, theme::Font::Body, width - m.gap)) {
            Block more;
            more.kind = Block::Kind::Text;
            more.value = line;
            more.color = color;
            more.height = body;
            more.index = 1;         // recuado
            out.push_back(more);
        }
    };

    Opt<Annotation> notes;
    if (!current->recordingId.empty()) { notes = app.annotations.get(current->recordingId); }
    auto optional = [&](const char* label, const Opt<std::string>& value) {
        pair(label, value.value_or(TEXT_UNAVAILABLE), value ? theme::TEXT : theme::TEXT_MUTED, value.has_value());
    };

    if (section == Section::Notes) {
        Annotation a = notes.value_or(Annotation());
        optional("Emissora", a.station);
        optional("País", a.country);
        optional("Idioma", a.language);
        std::string sinpo;
        bool any = false;
        for (const Opt<int>& digit : a.sinpo) {
            sinpo += digit ? std::to_string(*digit) : "–";
            any = any || digit.has_value();
        }
        optional("SINPO", any ? Opt<std::string>(sinpo) : std::nullopt);
        optional("Avaliação",
            a.rating ? Opt<std::string>(std::to_string(*a.rating) + " de 5") : std::nullopt);
        std::string tags;
        for (const std::string& tag : a.tags) { tags += (tags.empty() ? "" : ", ") + tag; }
        optional("Etiquetas", tags.empty() ? Opt<std::string>() : Opt<std::string>(tags));
        optional("Comentário", a.comments);
        return out;
    }

    if (section == Section::Session) {
        std::vector<const RecordingSummary*> parts;
        if (!current->sessionId.empty()) {
            for (const RecordingSummary& other : app.view->items) {
                if (other.sessionId == current->sessionId) { parts.push_back(&other); }
            }
        }
        else { parts.push_back(current); }
        std::stable_sort(parts.begin(), parts.end(),
            [](const RecordingSummary* a, const RecordingSummary* b) { return a->part < b->part; });
        int expected = 1;
        for (const RecordingSummary* other : parts) {
            for (; expected < other->part && out.size() < 1000; expected++) {
                text("Parte " + std::to_string(expected) + " ausente", theme::WARN, theme::Font::Body);
            }
            expected = other->part + 1;
            Block block;
            block.kind = Block::Kind::Part;
            block.part = other;
            block.height = 2 * meta + m.space[1];
            out.push_back(block);
        }
        return out;
    }

    const bool ready = loaded && loaded->file == target;
    if (!ready) {
        text("Lendo os dados…", theme::TEXT_MUTED, theme::Font::Body);
        return out;
    }
    if (!loaded->status) {
        text(loaded->status.message, theme::BAD, theme::Font::Body);
        if (section == Section::Recording) {
            pair("Arquivo de dados", current->metadataFile, theme::TEXT, false);
            if (!current->audioFile.empty()) { pair("Arquivo de áudio", current->audioFile, theme::TEXT, false); }
            if (current->audioBytes) { pair("Tamanho", formatBytes(*current->audioBytes), theme::TEXT, false); }
        }
        return out;
    }
    const RecordingDetails& details = loaded->details;

    if (section == Section::Events) {
        for (size_t i = 0; i < details.events.size(); i++) {
            Block block;
            block.kind = Block::Kind::Event;
            block.index = (int)i;
            block.height = 2 * meta + m.space[1];
            out.push_back(block);
        }
        if (details.events.empty()) { text("Nenhum evento registrado.", theme::TEXT_MUTED, theme::Font::Body); }
        if (details.eventsTruncated) {
            text("Só os primeiros 500 eventos foram registrados.", theme::WARN, theme::Font::Meta);
        }
        return out;
    }

    const DetailSection wanted = coreSection(section);
    std::vector<const DetailField*> fields;
    bool any = false, hasRds = false, hasLocation = false;
    for (const DetailField& field : details.fields) {
        if (field.value && field.key.compare(0, 12, "station.rds.") == 0) { hasRds = true; }
        if (field.value && field.key.compare(0, 9, "location.") == 0) { hasLocation = true; }
        if (field.section != wanted) { continue; }
        fields.push_back(&field);
        any = any || field.value.has_value();
    }

    if (section == Section::Recording) {
        const EffectiveStation station = effectiveStation(*current, notes ? &*notes : nullptr);
        const bool user = station.origin == StationOrigin::User;
        pair("Emissora", station.name.empty() ? TEXT_UNAVAILABLE : station.name,
            station.name.empty() ? theme::TEXT_MUTED : theme::TEXT, user);
        if (user) {
            const std::string original = effectiveStation(*current, nullptr).name;
            if (!original.empty() && original != station.name) {
                text("Original: " + original, theme::TEXT_MUTED, theme::Font::Meta);
            }
        }
    }
    if (section == Section::Rds && !hasRds) {
        text("Sem dados RDS nesta gravação.", theme::TEXT_MUTED, theme::Font::Body);
    }
    if (section == Section::Location && !hasLocation) {
        text("Localização desativada nesta gravação.", theme::TEXT_MUTED, theme::Font::Body);
    }

    std::string missing;
    for (const DetailField* field : fields) {
        const std::string label = field->label + (field->fromStationFile ? " (estação)" : "");
        const Opt<std::string>* mine = nullptr;
        if (notes && field->key == "station.country") { mine = &notes->country; }
        if (notes && field->key == "station.language") { mine = &notes->language; }
        if (mine && *mine) {
            pair(label, **mine, theme::TEXT, true);
            if (field->value && *field->value != **mine) {
                text("Original: " + *field->value, theme::TEXT_MUTED, theme::Font::Meta);
            }
        }
        else if (field->value) {
            pair(label, *field->value, theme::TEXT, false);
        }
        else if (!(section == Section::Rds && !hasRds) && !(section == Section::Location && !hasLocation)) {
            missing += (missing.empty() ? "" : ", ") + label;
        }
    }
    if (!any && section != Section::Rds && section != Section::Location) {
        text("O SDR++ não registrou estes dados.", theme::TEXT_MUTED, theme::Font::Body);
    }
    else if (!missing.empty()) {
        text("Indisponíveis: " + missing, theme::TEXT_MUTED, theme::Font::Meta);
    }
    if (section == Section::Signal && any) {
        text("Níveis não calibrados: não compare entre receptores.", theme::TEXT_MUTED, theme::Font::Meta);
    }
    return out;
}

bool DetailsView::handle(const ActionEvent& event, Section section, Cursor& cursor) {
    if (event.modified) { return false; }
    const bool up = event.action == Action::Up, down = event.action == Action::Down;
    if (selectable(section)) {
        // cursor.limit = quantos itens focaveis no ultimo desenho.
        return cursor.list.handle(event, cursor.limit, cursor.page);
    }
    if (!up && !down) { return false; }
    if (event.phase == Phase::Release) { return true; }
    if (up && cursor.list.first > 0) { cursor.list.first--; }
    if (down && cursor.list.first < cursor.limit) { cursor.list.first++; }
    return true;
}

bool DetailsView::activate(Section section, const Cursor& cursor, std::string& openPart) {
    const RecordingSummary* current = item();
    if (!current || !selectable(section)) { return false; }
    if (section == Section::Events) {
        if (!loaded || loaded->file != target || cursor.list.selected >= loaded->details.events.size()) { return false; }
        const double position = std::max(0.0, loaded->details.events[cursor.list.selected].positionS - 2.0);
        if (openPlayer(app, *current)) {
            app.player.seekTo(position);
            app.player.play();
        }
        return true;
    }
    size_t index = 0;
    for (const Block& block : build(section, 1000)) {
        if (block.kind != Block::Kind::Part) { continue; }
        if (index++ == cursor.list.selected) {
            openPart = block.part->metadataFile;
            return true;
        }
    }
    return false;
}

void DetailsView::drawSwitcher(const Rect& rect, Section section, bool focused) {
    const theme::Metrics& m = kit::metrics();
    widgets::fill(rect, theme::BG_ROW, m.radiusMd);
    if (focused) { kit::stroke(rect, theme::ACCENT, m.radiusMd, 1.0f); }
    const float arrow = std::floor(m.font[(int)theme::Font::Meta] * 0.6f);
    const float cy = rect.y + (rect.h - arrow) / 2;
    kit::triangle({ rect.x + m.space[2], cy, arrow, arrow }, kit::Dir::Left, theme::ACCENT);
    kit::triangle({ rect.x + rect.w - m.space[2] - arrow, cy, arrow, arrow }, kit::Dir::Right, theme::ACCENT);
    const std::string count = std::to_string((int)section + 1) + "/" + std::to_string((int)Section::Count);
    const float countWidth = widgets::textWidth(theme::Font::Meta, count);
    const float end = rect.x + rect.w - m.space[2] - arrow - m.gap;
    widgets::text({ end - countWidth, rect.y, countWidth + 1, rect.h }, theme::Font::Meta, theme::TEXT_MUTED, count);
    const float x = rect.x + m.space[2] + arrow + m.gap;
    widgets::text({ x, rect.y, end - countWidth - m.gap - x, rect.h }, theme::Font::Body, theme::TEXT,
        sectionName(section));
}

void DetailsView::drawBody(const Rect& rect, Section section, Cursor& cursor, bool focused) {
    const theme::Metrics& m = kit::metrics();
    const float width = rect.w - m.scrollbar - m.space[1];
    const std::vector<Block> blocks = build(section, width);
    widgets::ListState& list = cursor.list;

    // Ultima rolagem possivel: a que deixa o fim visivel.
    size_t lastFirst = 0;
    {
        float sum = 0;
        for (size_t i = blocks.size(); i-- > 0;) {
            sum += blocks[i].height;
            if (sum > rect.h) {
                lastFirst = std::min(i + 1, blocks.size() - 1);
                break;
            }
        }
    }
    const bool select = selectable(section);
    size_t focusable = 0;
    for (const Block& block : blocks) {
        focusable += block.kind == Block::Kind::Event || block.kind == Block::Kind::Part;
    }
    if (select && focusable) {
        cursor.limit = focusable;
        list.selected = std::min(list.selected, focusable - 1);
        // Rola ate o item selecionado caber.
        size_t at = 0, index = 0;
        for (size_t i = 0; i < blocks.size(); i++) {
            if (blocks[i].kind != Block::Kind::Event && blocks[i].kind != Block::Kind::Part) { continue; }
            if (index++ == list.selected) {
                at = i;
                break;
            }
        }
        list.first = std::min(list.first, at);
        float sum = 0;
        for (size_t i = list.first; i <= at; i++) { sum += blocks[i].height; }
        while (sum > rect.h && list.first < at) { sum -= blocks[list.first++].height; }
        cursor.page = std::max<size_t>(1, (size_t)(rect.h / blocks[at].height));
    }
    else {
        cursor.limit = select ? 0 : lastFirst;
        list.first = std::min(list.first, lastFirst);
    }

    float y = rect.y;
    size_t index = 0;
    for (size_t i = 0; i < list.first && i < blocks.size(); i++) {
        index += blocks[i].kind == Block::Kind::Event || blocks[i].kind == Block::Kind::Part;
    }
    size_t drawn = 0;
    for (size_t i = list.first; i < blocks.size(); i++) {
        const Block& block = blocks[i];
        if (y + block.height > rect.y + rect.h + 0.5f) { break; }
        drawn++;
        const Rect row{ rect.x, y, width, block.height };
        y += block.height;
        if (block.kind == Block::Kind::Text) {
            const float indent = block.index == 1 && block.kind == Block::Kind::Text ? m.gap : 0;
            widgets::text({ row.x + indent, row.y, row.w - indent, row.h }, block.font, block.color, block.value);
            continue;
        }
        if (block.kind == Block::Kind::Pair) {
            const float labelWidth = widgets::text(row, theme::Font::Body, theme::TEXT_MUTED, block.label);
            const float valueWidth = block.value.empty() ? 0 : widgets::textWidth(theme::Font::Body, block.value);
            if (valueWidth > 0) {
                widgets::text(row, theme::Font::Body, block.color, block.value, widgets::Align::Right);
            }
            if (block.user) {
                const float x = valueWidth > 0 ? row.x + row.w - valueWidth - 2 * m.space[1] - m.space[0]
                                               : row.x + labelWidth + m.space[1];
                kit::userDot(x, row.y + row.h / 2);
            }
            continue;
        }
        const bool selected = index++ == list.selected;
        const Rect card{ row.x, row.y, row.w, row.h - m.space[0] };
        widgets::row(card, selected && !focused, selected && focused);
        const uint32_t muted = selected && focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED;
        Rect inner = kit::inset(card, m.space[2], 0);
        Rect top = kit::takeTop(inner, inner.h / 2);
        if (block.kind == Block::Kind::Event) {
            const RecordingEvent& event = loaded->details.events[(size_t)block.index];
            // Coluna do tempo na medida do maior instante da lista.
            const float timeWidth = widgets::textWidth(theme::Font::Meta,
                formatDuration(loaded->details.events.back().positionS));
            widgets::text(top, theme::Font::Meta, theme::ACCENT, formatDuration(event.positionS));
            const float mark = std::floor(m.font[(int)theme::Font::Meta] * 0.7f);
            const float x = top.x + timeWidth + m.space[1];
            drawMark({ x, top.y + std::floor((top.h - mark) / 2), mark, mark }, event.type);
            const float textX = x + mark + m.space[1];
            widgets::text({ textX, top.y, top.x + top.w - textX, top.h }, theme::Font::Meta, theme::TEXT,
                eventTitle(event));
            widgets::text(inner, theme::Font::Meta, muted, displayable(eventDescription(event)));
        }
        else {
            const RecordingSummary& part = *block.part;
            const bool here = part.metadataFile == target;
            std::string title = "Parte " + std::to_string(part.part) + (here ? " · esta" : "");
            widgets::Chip kind = widgets::Chip::Neutral;
            const std::string chip = stateChip(part, kind);
            float room = top.w;
            if (!chip.empty()) {
                const float chipW = kit::chipWidth(chip, kind);
                widgets::chip(card.x + card.w - m.space[2] - chipW, card.y + (card.h - m.chip) / 2, chip, kind);
                room -= chipW + m.space[2];
            }
            widgets::text({ top.x, top.y, room, top.h }, theme::Font::Meta, here ? theme::ACCENT : theme::TEXT, title);
            std::string line = whenText(part);
            if (part.durationS) { line += (line.empty() ? "" : " · ") + formatDuration(*part.durationS); }
            widgets::text({ inner.x, inner.y, room, inner.h }, theme::Font::Meta, muted, line);
        }
    }
    widgets::scrollbar(rect, list.first, std::max<size_t>(1, drawn), blocks.size());
}

}

namespace {

using namespace screens;

class DetailsScreen : public ShellScreen {
public:
    explicit DetailsScreen(AppContext& app) : app(app), view(app, "details-screen") {}

    void enter(const Route& route) override {
        // Voltando de Anotacoes ou do Player, mantem a gravacao trocada com L1/L2.
        if (route.metadataFile == routed) { return; }
        routed = route.metadataFile;
        view.show(route.metadataFile, 0);
        section = Section::Recording;
        cursor = {};
    }

    std::string title() const override {
        const RecordingSummary* item = view.item();
        if (!item) { return "Detalhes"; }
        if (kit::profile() == UiProfile::Compact) { return "Detalhes"; }
        return "Detalhes · " + kit::itemTitle(*item);
    }

    std::string menuTarget() const override { return view.file(); }

    bool handle(const ActionEvent& event) override {
        if (view.handle(event, section, cursor)) { return true; }
        if (event.modified || event.phase == Phase::Release) { return false; }
        const int count = (int)Section::Count;
        switch (event.action) {
            case Action::Left:
            case Action::SectionPrevious:
                section = (Section)(((int)section + count - 1) % count);
                cursor = {};
                return true;
            case Action::Right:
            case Action::SectionNext:
                section = (Section)(((int)section + 1) % count);
                cursor = {};
                return true;
            case Action::Previous: move(-1); return true;
            case Action::Next: move(1); return true;
            default: break;
        }
        if (event.phase != Phase::Press) { return false; }
        const RecordingSummary* item = view.item();
        if (event.action == Action::Back) {
            routed.clear();
            return false;
        }
        if (!item) { return false; }
        if (event.action == Action::Annotate) {
            openAnnotations(app, *item);
            return true;
        }
        if (event.action == Action::Confirm) {
            std::string part;
            if (view.activate(section, cursor, part)) {
                if (!part.empty()) {
                    view.show(part, 0);
                    section = Section::Recording;
                    cursor = {};
                }
            }
            else { openPlayer(app, *item); }
            return true;
        }
        return false;
    }

    void draw(const Rect& area, bool focused) override {
        const theme::Metrics& m = kit::metrics();
        const RecordingSummary* item = view.item();
        if (!item) {
            widgets::message(area, "Gravação não encontrada", "Ela pode ter sido excluída ou movida.");
            return;
        }
        view.refresh();
        const bool compact = kit::profile() == UiProfile::Compact;
        Rect content = kit::inset(area, m.margin, m.space[1]);
        if (!compact) {
            Rect index = content;
            index.w = kit::profile() == UiProfile::FullHd ? 460 : 300;
            content.x += index.w + m.gap;
            content.w -= index.w + m.gap;
            drawIndex(index);
            widgets::panel(content, "", focused);
            content = kit::inset(content, m.gap, m.space[2]);
            content.w = std::min(content.w, kit::profile() == UiProfile::FullHd ? 1100.0f : 760.0f);
        }

        // Cabecalho: frequencia em destaque e emissora.
        const float headerHeight = widgets::lineHeight(theme::Font::FreqRow) + m.space[0];
        Rect header = kit::takeTop(content, headerHeight);
        const float freq = std::min(header.w * 0.55f, kit::frequencyWidth(item->frequencyHz, false));
        kit::frequency({ header.x, header.y, freq + 1, header.h }, item->frequencyHz, false, widgets::Align::Left);
        Opt<Annotation> notes;
        if (!item->recordingId.empty()) { notes = app.annotations.get(item->recordingId); }
        const EffectiveStation station = effectiveStation(*item, notes ? &*notes : nullptr);
        std::string line = item->mode.value_or("");
        const std::string when = whenText(*item);
        if (!when.empty()) { line += (line.empty() ? "" : " · ") + when; }
        widgets::text({ header.x + freq + m.gap, header.y, header.w - freq - m.gap, header.h }, theme::Font::Meta,
            theme::TEXT_MUTED, line, widgets::Align::Right);
        Rect name = kit::takeTop(content, widgets::lineHeight(theme::Font::Body));
        const float used = widgets::text({ name.x, name.y, name.w - 4 * m.space[1], name.h }, theme::Font::Body,
            station.name.empty() ? theme::TEXT_MUTED : theme::TEXT,
            station.name.empty() ? "Sem emissora" : station.name);
        if (station.origin == StationOrigin::User) { kit::userDot(name.x + used + m.space[1], name.y + name.h / 2); }
        kit::takeTop(content, m.space[1]);

        const float banner = view.bannerHeight(content.w);
        if (banner > 0) {
            view.drawBanner(kit::takeTop(content, banner));
            kit::takeTop(content, m.space[1]);
        }
        if (compact) {
            view.drawSwitcher(kit::takeTop(content, m.rowMenu * 0.85f), section, focused);
        }
        else {
            widgets::text(kit::takeTop(content, widgets::lineHeight(theme::Font::Title)), theme::Font::Title,
                theme::ACCENT, sectionName(section));
            widgets::fill(kit::takeTop(content, 1), theme::LINE);
        }
        kit::takeTop(content, m.space[1]);
        view.drawBody(content, section, cursor, focused);
    }

    std::vector<Hint> hints() const override {
        std::vector<Hint> out;
        const RecordingSummary* item = view.item();
        if (section == Section::Events) { out.push_back({ Action::Confirm, "Tocar daqui" }); }
        else if (section == Section::Session) { out.push_back({ Action::Confirm, "Ver parte" }); }
        else if (item && playable(*item)) { out.push_back({ Action::Confirm, "Tocar" }); }
        if (item && !item->recordingId.empty()) { out.push_back({ Action::Annotate, "Anotar" }); }
        out.push_back({ Action::SectionPrevious, "Seção" });
        out.push_back({ Action::Back, "Voltar" });
        return out;
    }

private:
    // L1/L2: gravacao anterior/proxima na ordem e no filtro da lista.
    void move(int delta) {
        if (!app.view) { return; }
        for (size_t i = 0; i < app.results.size(); i++) {
            if (app.view->items[app.results[i]].metadataFile != view.file()) { continue; }
            if ((delta < 0 && i == 0) || (delta > 0 && i + 1 == app.results.size())) { return; }
            view.show(app.view->items[app.results[i + delta]].metadataFile, 0);
            cursor = {};
            return;
        }
    }

    void drawIndex(const Rect& rect) {
        const theme::Metrics& m = kit::metrics();
        const int count = (int)Section::Count;
        const float step = std::min(m.rowMenu + m.space[0], std::floor(rect.h / count));
        for (int i = 0; i < count; i++) {
            const Rect row{ rect.x, rect.y + i * step, rect.w, step - m.space[0] };
            const bool current = i == (int)section;
            widgets::row(row, current, false);
            if (current) { widgets::fill({ row.x, row.y, m.focusBar, row.h }, theme::ACCENT, m.radiusSm); }
            widgets::text(kit::inset(row, m.space[3], 0), theme::Font::Body,
                current ? theme::TEXT : theme::TEXT_MUTED, sectionName((Section)i));
        }
    }

    AppContext& app;
    DetailsView view;
    DetailsView::Cursor cursor;
    Section section = Section::Recording;
    std::string routed;
};

}

std::unique_ptr<IScreen> createDetailsScreen(AppContext& app) { return std::make_unique<DetailsScreen>(app); }

}
