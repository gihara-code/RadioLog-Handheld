#include "ui/wave_view.h"

#include "core/fs_util.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>

namespace radiolog {

struct WaveView::Shared {
    std::mutex mutex;
    WaveformPtr waveform;
    bool failed = false;
};

namespace {

enum class Shape { Diamond, Square, Circle, Down, Up, Cross, Ring };

struct Style {
    Shape shape;
    uint32_t color;
    int severity;                   // para a cor do grupo
};

Style styleOf(const std::string& type) {
    if (type == "frequency_change" || type == "band_change") { return { Shape::Diamond, theme::ACCENT, 1 }; }
    if (type == "rds_change") { return { Shape::Circle, theme::USER, 0 }; }
    if (type == "signal_lost" || type == "audio_interrupted") { return { Shape::Down, theme::WARN, 2 }; }
    if (type == "signal_recovered" || type == "audio_resumed") { return { Shape::Up, theme::GOOD, 0 }; }
    if (type == "overload") { return { Shape::Cross, theme::BAD, 3 }; }
    static const char* const squares[] = { "mode_change", "bandwidth_change", "gain_change", "agc_change",
        "capture_gain", "squelch_change", "stereo_change", "bias_tee_change", "iq_sample_rate_change", "audio_sample_rate_change" };
    for (const char* name : squares) {
        if (type == name) { return { Shape::Square, theme::TEXT, 0 }; }
    }
    return { Shape::Ring, theme::TEXT_MUTED, 0 };
}

uint32_t alpha(uint32_t color, float factor) {
    return (color & 0xFFFFFF00u) | (uint32_t)((color & 0xFF) * factor);
}

}

void drawEventMarker(float cx, float cy, float size, const std::string& type) {
    const Style style = styleOf(type);
    const float r = size / 2;
    const Rect box{ cx - r, cy - r, size, size };
    switch (style.shape) {
        case Shape::Diamond:
            kit::triangle({ box.x, box.y, size, r + 0.5f }, kit::Dir::Up, style.color);
            kit::triangle({ box.x, cy, size, r }, kit::Dir::Down, style.color);
            break;
        case Shape::Square:
            widgets::fill({ box.x + size * 0.08f, box.y + size * 0.08f, size * 0.84f, size * 0.84f }, style.color);
            break;
        case Shape::Circle: kit::dot(cx, cy, r, style.color); break;
        case Shape::Down: kit::triangle(box, kit::Dir::Down, style.color); break;
        case Shape::Up: kit::triangle(box, kit::Dir::Up, style.color); break;
        case Shape::Cross: {
            const float t = std::max(2.0f, size * 0.18f);
            kit::line(cx - r, cy - r, cx + r, cy + r, style.color, t);
            kit::line(cx - r, cy + r, cx + r, cy - r, style.color, t);
            break;
        }
        case Shape::Ring:
            kit::stroke(box, style.color, r, std::max(2.0f, size * 0.16f));
            break;
    }
}

WaveView::WaveView() : shared(std::make_shared<Shared>()) {}

void WaveView::reset() {
    key.clear();
    shared = std::make_shared<Shared>();
    bars.clear();
    built = nullptr;
}

void WaveView::request(AppContext& app, const std::string& folder, const RecordingSummary& item) {
    const uint64_t size = item.audioBytes ? *item.audioBytes : 0;
    const std::string wanted = folder + '/' + item.audioFile + '/' + std::to_string(size) + '/'
        + std::to_string(item.audioMtimeNs);
    if (wanted == key) { return; }
    reset();
    key = wanted;
    if (item.audioFile.empty() || item.state == RecordingState::Active) { return; }

    app.waveformJobs.cancel(WAVE_JOB);
    const std::string path = joinPath(folder, item.audioFile);
    const WaveformKey cacheKey{ item.recordingId, size, item.audioMtimeNs };
    const Opt<double> duration = item.durationS;
    std::shared_ptr<Shared> state = shared;
    WaveformCache* cache = &app.waveforms;
    Player* player = &app.player;
    IPlatform* platform = &app.platform;
    app.waveformJobs.post(WAVE_JOB, false, [=](const std::atomic<bool>& cancel) {
        auto publish = [&](WaveformPtr waveform) {
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->waveform = std::move(waveform);
            }
            platform->wake();
        };
        if (WaveformPtr cached = cache->load(cacheKey)) {
            publish(cached);
            return;
        }
        const WaveformPtr result = buildWaveform(path, duration, cancel,
            [player] { return player->bufferHealthy(); }, publish);
        if (result) {
            cache->store(cacheKey, *result);
            platform->wake();           // miniaturas abertas se atualizam
        }
        else if (!cancel) {
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->failed = true;
            }
            platform->wake();
        }
    });
}

void WaveView::draw(const Rect& wave, const Rect& lane, const WaveParams& p) {
    const theme::Metrics& m = kit::metrics();
    WaveformPtr waveform;
    bool failed;
    {
        std::lock_guard<std::mutex> lock(shared->mutex);
        waveform = shared->waveform;
        failed = shared->failed;
    }
    widgets::fill(wave, theme::BG_ROW, m.radiusMd);

    const bool fullHd = kit::profile() == UiProfile::FullHd;
    const float barW = fullHd ? 3.0f : 2.0f, step = barW + (fullHd ? 2.0f : 1.0f);
    const Rect plot = kit::inset(wave, m.space[1], m.space[1]);
    const float mid = std::floor(plot.y + plot.h / 2);
    const int zoom = std::max(1, p.zoom);
    const double cursor = p.durationS > 0 ? std::clamp(p.positionS / p.durationS, 0.0, 1.0) : 0.0;
    const double span = 1.0 / zoom;
    // A janela acompanha o cursor por pagina.
    const double start = std::min(std::floor(cursor / span) * span, 1.0 - span);
    auto xOf = [&](double seconds) {
        return plot.x + (float)((seconds / p.durationS - start) * zoom * plot.w);
    };
    auto visible = [&](float x) { return x >= plot.x - 0.5f && x <= plot.x + plot.w + 0.5f; };

    if (p.durationS > 0 && p.prerollS > 0) {
        const float x0 = std::max(plot.x, xOf(0)), x1 = std::min(plot.x + plot.w, xOf(p.prerollS));
        if (x1 > x0) { widgets::fill({ x0, wave.y, x1 - x0, wave.h }, theme::BG_RAISED, m.radiusSm); }
    }

    // Intervalos sem sinal.
    std::vector<std::pair<double, double>> lost;
    if (p.events) {
        double since = -1;
        for (const RecordingEvent& event : *p.events) {
            if (event.type == "signal_lost" && since < 0) { since = event.positionS; }
            else if (event.type == "signal_recovered" && since >= 0) {
                lost.push_back({ since, event.positionS });
                since = -1;
            }
        }
        if (since >= 0) { lost.push_back({ since, 1e12 }); }
    }

    if (failed && !waveform) {
        const float line = widgets::lineHeight(theme::Font::Meta);
        widgets::text({ plot.x, mid - line - m.space[1], plot.w, line }, theme::Font::Meta, theme::TEXT_MUTED,
            "Onda indisponível", widgets::Align::Center);
        widgets::progress({ plot.x + m.gap, mid, plot.w - 2 * m.gap, 3.0f * m.space[1] }, (float)cursor);
    }
    else {
        const int count = std::max(1, (int)(plot.w / step));
        const int ready = waveform ? (waveform->complete ? Waveform::BINS : waveform->ready) : 0;
        if (built != waveform.get() || builtReady != ready || builtStart != start || builtZoom != zoom
            || (int)bars.size() != count) {
            built = waveform.get();
            builtReady = ready;
            builtStart = start;
            builtZoom = zoom;
            bars.assign(count, Bar{});
            int peak = 1;
            for (int i = 0; i < ready; i++) {
                peak = std::max({ peak, std::abs((int)waveform->bins[i].min), std::abs((int)waveform->bins[i].max) });
            }
            // Ganho so visual, ate +24 dB.
            const float gain = std::min(127.0f / peak, 15.85f) / 127.0f;
            for (int i = 0; i < count && ready > 0; i++) {
                const int from = std::min((int)((start + span * i / count) * Waveform::BINS), Waveform::BINS - 1);
                const int to = std::max(from + 1, (int)((start + span * (i + 1) / count) * Waveform::BINS));
                if (from >= ready) { continue; }
                int low = 0, high = 0;
                for (int k = from; k < to && k < ready; k++) {
                    low = std::min(low, (int)waveform->bins[k].min);
                    high = std::max(high, (int)waveform->bins[k].max);
                }
                bars[i] = { std::min(1.0f, -low * gain), std::min(1.0f, high * gain), true };
            }
        }
        const float half = plot.h / 2;
        const float width = count * step - (step - barW);
        const float left = std::floor(plot.x + (plot.w - width) / 2);
        for (int i = 0; i < (int)bars.size(); i++) {
            const float x = left + i * step;
            if (!bars[i].ready) {
                if (i % 2 == 0) { widgets::fill({ x, mid - 1, barW, 2 }, theme::WAVE_IDLE); }
                continue;
            }
            const double at = start + span * (i + 0.5) / count;
            uint32_t color = p.cursor && at <= cursor ? theme::ACCENT : theme::WAVE_IDLE;
            for (const auto& gap : lost) {
                if (at * p.durationS >= gap.first && at * p.durationS < gap.second) { color = alpha(color, 0.45f); }
            }
            const float up = std::max(1.0f, std::floor(bars[i].high * half));
            const float down = std::max(1.0f, std::floor(bars[i].low * half));
            widgets::fill({ x, mid - up, barW, up + down }, color);
        }
        if (!waveform || !waveform->complete) {
            const int percent = waveform ? waveform->ready * 100 / Waveform::BINS : 0;
            const std::string label = "Gerando onda " + std::to_string(percent) + " %";
            const float w = widgets::textWidth(theme::Font::Meta, label) + 2 * m.space[1];
            const float h = widgets::lineHeight(theme::Font::Meta);
            const Rect box{ plot.x + plot.w - w, plot.y, w, h };
            widgets::fill(box, theme::BG_RAISED, m.radiusSm);
            widgets::text(box, theme::Font::Meta, theme::TEXT, label, widgets::Align::Center);
        }
    }

    if (p.durationS <= 0) { return; }

    if (p.prerollS > 0) {
        const float x = std::floor(xOf(p.prerollS));
        if (visible(x)) {
            for (float y = wave.y; y < wave.y + wave.h; y += 8) { widgets::fill({ x, y, 1, 4 }, theme::TEXT); }
            const float h = widgets::lineHeight(theme::Font::Meta);
            widgets::text({ x + m.space[0], wave.y + wave.h - h - (zoom > 1 ? 6 + m.space[1] : 0), widgets::textWidth(theme::Font::Meta, "REC") + 2, h },
                theme::Font::Meta, theme::TEXT, "REC");
        }
    }

    // Marcadores, agrupando os que se sobrepoem.
    if (lane.h > 0 && p.events) {
        const float size = fullHd ? 20.0f : kit::profile() == UiProfile::Wide ? 14.0f : 12.0f;
        // Faixas fixas: os grupos nao se encadeiam nem se atropelam.
        const float bin = fullHd ? 40.0f : kit::profile() == UiProfile::Wide ? 28.0f : 24.0f;
        struct Group {
            float x = 0;
            int bin = 0, count = 0, severity = -1;
            const std::string* type = nullptr;
        };
        std::vector<Group> groups;
        for (const RecordingEvent& event : *p.events) {
            if (event.type == "preroll_request") { continue; }
            const double at = std::clamp(event.positionS, 0.0, p.durationS);
            float x = xOf(at);
            if (!visible(x)) { continue; }
            x = std::clamp(x, lane.x + size / 2, lane.x + lane.w - size / 2);
            const int severity = styleOf(event.type).severity;
            const int at_bin = (int)((x - lane.x) / bin);
            if (groups.empty() || at_bin != groups.back().bin) {
                groups.push_back({ x, at_bin, 1, severity, &event.type });
            }
            else {
                Group& g = groups.back();
                g.count++;
                g.severity = std::max(g.severity, severity);
            }
        }
        const float cy = std::floor(lane.y + lane.h / 2);
        for (const Group& g : groups) {
            const float left = lane.x + g.bin * bin;
            if (g.count == 1) {
                const float x = std::floor(std::clamp(g.x, left + size / 2, left + bin - size / 2));
                widgets::fill({ x, wave.y, 1, cy - size / 2 - wave.y }, alpha(styleOf(*g.type).color, 0.4f));
                drawEventMarker(x, cy, size, *g.type);
                continue;
            }
            const uint32_t tone = g.severity >= 3 ? theme::BAD : g.severity == 2 ? theme::WARN
                : g.severity == 1 ? theme::ACCENT : theme::TEXT_MUTED;
            const float h = std::min(lane.h, std::floor(m.font[(int)theme::Font::Meta] * 1.2f));
            const Rect pill{ left + 1, cy - h / 2, bin - 2, h };
            widgets::fill(pill, tone, h / 2);
            kit::textFit(kit::inset(pill, 2, 0), theme::Font::Meta, theme::ACCENT_INK,
                g.count > 99 ? "99+" : std::to_string(g.count));
        }
    }

    if (p.cursor) {
        const float w = fullHd ? 3.0f : 2.0f;
        const float x = std::floor(std::clamp(xOf(p.positionS), plot.x, plot.x + plot.w - w));
        widgets::fill({ x, wave.y, w, wave.h }, theme::TEXT);
        const float t = m.space[2];
        kit::triangle({ x + w / 2 - t / 2, wave.y, t, t * 0.7f }, kit::Dir::Down, theme::TEXT);
        if (!p.cursorLabel.empty()) {
            const float width = widgets::textWidth(theme::Font::Title, p.cursorLabel) + 2 * m.space[2];
            const float height = widgets::lineHeight(theme::Font::Title);
            // Ao lado do cursor, do lado que tiver espaco.
            float left = x + w + m.space[1];
            if (left + width > plot.x + plot.w) { left = x - m.space[1] - width; }
            const Rect box{ left, wave.y + m.space[2], width, height };
            widgets::fill(box, theme::BG_CANVAS, m.radiusSm);
            kit::stroke(box, theme::ACCENT, m.radiusSm, 1.0f);
            widgets::text(box, theme::Font::Title, theme::TEXT, p.cursorLabel, widgets::Align::Center);
        }
    }

    if (zoom > 1) {
        const Rect map{ plot.x, wave.y + wave.h - 6 - m.space[0] / 2, plot.w, 6 };
        widgets::fill(map, theme::BG_CANVAS, 3);
        widgets::fill({ map.x + (float)(start * map.w), map.y, std::max(6.0f, (float)(span * map.w)), map.h },
            theme::WAVE_IDLE, 3);
        widgets::fill({ map.x + (float)(cursor * map.w), map.y, 2, map.h }, theme::TEXT);
    }
}

}
