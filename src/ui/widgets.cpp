#include "ui/widgets.h"

#include "core/format.h"
#include "ui/fonts_imgui.h"
#include "ui/kit.h"
#include "ui/widgets_frame.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

namespace radiolog {

namespace {

Layout frameLayout;
Rect frameScreen;

const theme::Metrics& m() { return *frameLayout.metrics; }
float pick(float compact, float wide, float fullHd) {
    return frameLayout.profile == UiProfile::FullHd ? fullHd
        : frameLayout.profile == UiProfile::Wide ? wide : compact;
}

ImU32 rgba(uint32_t c) { return IM_COL32((c >> 24) & 255, (c >> 16) & 255, (c >> 8) & 255, c & 255); }
ImDrawList* canvas() { return ImGui::GetBackgroundDrawList(); }
float snap(float v) { return std::floor(v + 0.5f); }
ImVec2 point(float x, float y) { return ImVec2(snap(x), snap(y)); }
float sizeOf(theme::Font font) { return m().font[(int)font]; }

float measure(float size, const std::string& s, size_t count = std::string::npos) {
    const char* begin = s.data();
    return fonts::face()->CalcTextSizeA(size, FLT_MAX, 0.0f, begin, begin + std::min(count, s.size())).x;
}

void put(float x, float y, float size, uint32_t color, const std::string& value) {
    canvas()->AddText(fonts::face(), size, point(x, y), rgba(color), value.data(), value.data() + value.size());
}

size_t nextChar(const std::string& s, size_t i) {
    i++;
    while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) { i++; }
    return std::min(i, s.size());
}

// Maior prefixo (em caracteres inteiros) que cabe em width.
size_t fit(const std::string& s, float size, float width) {
    std::vector<size_t> cuts{ 0 };
    for (size_t i = 0; i < s.size();) {
        i = nextChar(s, i);
        cuts.push_back(i);
    }
    size_t low = 0, high = cuts.size() - 1;
    while (low < high) {
        size_t mid = (low + high + 1) / 2;
        if (measure(size, s, cuts[mid]) <= width) { low = mid; }
        else { high = mid - 1; }
    }
    return cuts[low];
}

const std::string ELLIPSIS = "\xE2\x80\xA6";

float drawSized(const Rect& rect, float size, uint32_t color, const std::string& raw, widgets::Align align) {
    if (raw.empty() || rect.w <= 0) { return 0.0f; }
    std::string value = raw;
    for (char& c : value) {
        if (c == '\n' || c == '\r' || c == '\t') { c = ' '; }
    }
    float width = measure(size, value);
    if (width > rect.w + 0.5f) {
        value.resize(fit(value, size, std::max(0.0f, rect.w - measure(size, ELLIPSIS))));
        while (!value.empty() && value.back() == ' ') { value.pop_back(); }
        value += ELLIPSIS;
        width = measure(size, value);
    }
    float x = rect.x;
    if (align == widgets::Align::Center) { x += (rect.w - width) / 2; }
    else if (align == widgets::Align::Right) { x += rect.w - width; }
    put(x, rect.h > 0 ? rect.y + (rect.h - size) / 2 : rect.y, size, color, value);
    return width;
}

// extra (Hz) e unidade em corpo menor, na mesma linha de base.
struct FrequencyParts {
    std::string value, extra, unit;
    float size = 0, small = 0, width = 0;
};

constexpr float BASELINE = 0.79f;   // da fonte: topo ate a linha de base

FrequencyParts frequencyParts(Opt<double> hz, bool hero, float maxWidth) {
    FrequencyParts p;
    p.size = sizeOf(hero ? theme::Font::FreqHero : theme::Font::FreqRow);
    if (hz) {
        const FrequencyText text = formatFrequency(*hz);
        p.value = text.value;
        p.extra = text.extraHz;
        p.unit = " " + text.unit;
    }
    else {
        p.value = "\xE2\x80\x94";
    }
    p.small = hero ? std::floor(p.size * 0.6f + 0.5f) : (kit::profile() == UiProfile::FullHd ? 26.0f : 18.0f);
    const auto total = [&] { return measure(p.size, p.value) + measure(p.small, p.extra + p.unit); };
    p.width = total();
    if (maxWidth > 0 && p.width > maxWidth) {
        // Encolhe ate 60 % para caber.
        const float scale = std::max(0.6f, maxWidth / p.width);
        p.size = std::floor(p.size * scale);
        p.small = std::floor(p.small * scale);
        p.width = total();
    }
    return p;
}

void star(float cx, float cy, float r, uint32_t color, bool filled) {
    ImVec2 points[10];
    for (int i = 0; i < 10; i++) {
        const float a = -1.5707963f + i * 0.6283185f;
        const float radius = i % 2 ? r * 0.45f : r;
        points[i] = ImVec2(cx + std::cos(a) * radius, cy + std::sin(a) * radius);
    }
    if (filled) { canvas()->AddConcavePolyFilled(points, 10, rgba(color)); }
    else { canvas()->AddPolyline(points, 10, rgba(color), 1.0f, ImDrawFlags_Closed); }
}

}

namespace widgets {

float textWidth(theme::Font font, const std::string& value) { return measure(sizeOf(font), value); }

float lineHeight(theme::Font font) { return snap(sizeOf(font) * 1.25f); }

float text(const Rect& rect, theme::Font font, uint32_t color, const std::string& value, Align align) {
    return drawSized(rect, sizeOf(font), color, value, align);
}

void fill(const Rect& rect, uint32_t color, float radius) {
    if (rect.w <= 0 || rect.h <= 0) { return; }
    canvas()->AddRectFilled(point(rect.x, rect.y), point(rect.x + rect.w, rect.y + rect.h), rgba(color), radius);
}

void focusFrame(const Rect& rect) {
    fill({ rect.x, rect.y, m().focusBar, rect.h }, theme::ACCENT, m().radiusSm);
    kit::stroke(rect, theme::ACCENT, m().radiusMd, m().focusBorder);
}

void row(const Rect& rect, bool selected, bool focused) {
    fill(rect, focused ? theme::BG_FOCUS : selected ? theme::BG_RAISED : theme::BG_ROW, m().radiusMd);
    if (focused) { focusFrame(rect); }
    else if (selected) { kit::stroke(rect, theme::WAVE_IDLE, m().radiusMd, 1.0f); }
}

float chip(float x, float y, const std::string& value, Chip kind) {
    const float width = kit::chipWidth(value, kind);
    const Rect box{ x, y, width, m().chip };
    const float size = sizeOf(theme::Font::Meta);
    uint32_t ink = theme::TEXT;
    switch (kind) {
        case Chip::Neutral:
            fill(box, theme::BG_RAISED, m().radiusSm);
            break;
        case Chip::Warning:
            fill(box, theme::WARN, m().radiusSm);
            ink = theme::WARN_INK;
            break;
        case Chip::Recording:
            fill(box, theme::REC, m().radiusSm);
            ink = 0xFFFFFFFF;
            break;
        case Chip::Error:
        case Chip::User:
            // Fundo proprio: o texto continua legivel sobre a linha focada.
            fill(box, theme::BG_CANVAS, m().radiusSm);
            ink = kind == Chip::Error ? theme::BAD : theme::USER;
            kit::stroke(box, ink, m().radiusSm, 1.0f);
            break;
    }
    float textX = x + m().space[1];
    if (kind == Chip::Recording) {
        const float r = snap(size * 0.22f);
        kit::dot(textX + r, y + box.h / 2, r, ink);
        textX += 2 * r + m().space[0];
    }
    put(textX, y + (box.h - size) / 2, size, ink, kind == Chip::Warning ? "! " + value : value);
    return width;
}

void keyGlyph(const Rect& rect, Button button, const DeviceProfile& profile) {
    const float size = sizeOf(theme::Font::Meta);
    const float cy = rect.y + rect.h / 2;
    if (button == Button::A || button == Button::B || button == Button::X || button == Button::Y) {
        // Pontos: direita, embaixo, cima, esquerda.
        const bool xbox = profile.xboxLayout;
        const int position = button == Button::A ? (xbox ? 1 : 0)
            : button == Button::B ? (xbox ? 0 : 1)
            : button == Button::X ? (xbox ? 3 : 2)
            : (xbox ? 2 : 3);
        const float cx = rect.x + size / 2, off = size * 0.32f, r = size * 0.17f;
        const ImVec2 at[4] = { { cx + off, cy }, { cx, cy + off }, { cx, cy - off }, { cx - off, cy } };
        for (int i = 0; i < 4; i++) {
            if (i == position) { canvas()->AddCircleFilled(at[i], r + 0.5f, rgba(theme::ACCENT)); }
            else { canvas()->AddCircle(at[i], r, rgba(theme::WAVE_IDLE), 0, 1.0f); }
        }
        put(rect.x + size + m().space[0], cy - size / 2, size, theme::ACCENT, buttonLabel(button));
        return;
    }
    const float h = snap(size * 1.2f);
    const Rect box{ rect.x, cy - h / 2, kit::keyWidth(button), h };
    kit::stroke(box, theme::ACCENT, m().radiusSm, 1.0f);
    if (button == Button::Up || button == Button::Down || button == Button::Left || button == Button::Right) {
        const float s = snap(h * 0.5f);
        const kit::Dir dir = button == Button::Up ? kit::Dir::Up : button == Button::Down ? kit::Dir::Down
            : button == Button::Left ? kit::Dir::Left : kit::Dir::Right;
        kit::triangle({ box.x + (box.w - s) / 2, cy - s / 2, s, s }, dir, theme::ACCENT);
        return;
    }
    drawSized(box, size, theme::ACCENT, buttonLabel(button), Align::Center);
}

void menuRow(const Rect& rect, const std::string& label, const std::string& value, bool focused, bool adjustable,
    bool opens, bool enabled, bool danger) {
    row(rect, false, focused);
    const float pad = m().space[2], arrow = snap(sizeOf(theme::Font::Meta) * 0.6f), gap = m().space[1];
    Rect inner = kit::inset(rect, pad, 0);
    const uint32_t muted = focused ? theme::TEXT_ON_FOCUS : theme::TEXT_MUTED;
    const float cy = inner.y + inner.h / 2;
    if (opens && enabled) {
        const float cx = inner.x + inner.w - arrow / 2;
        kit::line(cx - arrow / 4, cy - arrow / 2, cx + arrow / 4, cy, muted, 2.0f);
        kit::line(cx + arrow / 4, cy, cx - arrow / 4, cy + arrow / 2, muted, 2.0f);
        inner.w -= arrow + gap;
    }
    float used = 0;
    if (enabled && (!value.empty() || adjustable)) {
        const float arrows = adjustable ? 2 * (arrow + gap) : 0;
        const float room = std::max(inner.w * 0.4f, inner.w - textWidth(theme::Font::Body, label) - pad) - arrows;
        const float width = std::min(textWidth(theme::Font::Body, value), room);
        used = width + arrows;
        float x = inner.x + inner.w - used;
        if (adjustable) {
            kit::triangle({ x, cy - arrow / 2, arrow, arrow }, kit::Dir::Left, muted);
            x += arrow + gap;
        }
        text({ x, inner.y, width + 1, inner.h }, theme::Font::Body, focused ? theme::TEXT : theme::ACCENT, value);
        if (adjustable) {
            kit::triangle({ x + width + gap, cy - arrow / 2, arrow, arrow }, kit::Dir::Right, muted);
        }
    }
    text({ inner.x, inner.y, inner.w - (used > 0 ? used + pad : 0), inner.h }, theme::Font::Body,
        !enabled ? muted : danger && !focused ? theme::BAD : theme::TEXT, label);
}

void panel(const Rect& rect, const std::string& title, bool focused) {
    fill(rect, theme::BG_CANVAS, m().radiusLg);
    kit::stroke(rect, focused ? theme::ACCENT : theme::LINE, m().radiusLg, 1.0f);
    if (title.empty()) { return; }
    text({ rect.x + m().gap, rect.y + m().space[1], rect.w - 2 * m().gap, lineHeight(theme::Font::Body) },
        theme::Font::Body, focused ? theme::ACCENT : theme::TEXT_MUTED, title);
}

void frequency(const Rect& rect, Opt<double> hz, bool hero) { kit::frequency(rect, hz, hero, Align::Left); }

void stars(const Rect& rect, Opt<int> rating) {
    if (!rating) { return; }
    const float size = snap(sizeOf(theme::Font::Meta) * 0.78f), gap = m().space[0] / 2;
    const float cy = rect.h > 0 ? rect.y + rect.h / 2 : rect.y + size / 2;
    for (int i = 0; i < 5; i++) {
        const float cx = rect.x + size / 2 + i * (size + gap);
        if (cx + size / 2 > rect.x + rect.w + 0.5f) { break; }
        const bool filled = i < *rating;
        star(cx, cy, size / 2, filled ? theme::STAR : theme::WAVE_IDLE, filled);
    }
}

void progress(const Rect& rect, float fraction) {
    const float h = std::min(rect.h, pick(6, 8, 12));
    const Rect track{ rect.x, rect.y + (rect.h - h) / 2, rect.w, h };
    fill(track, theme::BG_RAISED, h / 2);
    const float f = std::clamp(fraction, 0.0f, 1.0f);
    if (f > 0) { fill({ track.x, track.y, std::max(h, track.w * f), h }, theme::ACCENT, h / 2); }
}

void scrollbar(const Rect& rect, size_t first, size_t visible, size_t total) {
    if (total <= visible || !visible || rect.h <= 0) { return; }
    const float h = std::max(std::min(24.0f, rect.h), rect.h * visible / total);
    const float range = (float)(total - visible);
    const float y = rect.y + (rect.h - h) * std::min((float)first, range) / range;
    const float w = m().scrollbar;
    fill({ rect.x + rect.w - w, y, w, h }, theme::WAVE_IDLE, w / 2);
}

void message(const Rect& rect, const std::string& title, const std::string& body, Icon kind) {
    const float icon = pick(48, 58, 86), gap = m().space[3];
    const float titleH = lineHeight(theme::Font::Title), bodyH = 2 * lineHeight(theme::Font::Body);
    float y = rect.y + std::max(0.0f, (rect.h - icon - titleH - bodyH - 2 * gap) / 2);
    const float cx = rect.x + rect.w / 2, cy = y + icon / 2;
    const uint32_t ink = kind == Icon::Warn ? theme::WARN : theme::WAVE_IDLE;
    const float r = icon / 2;
    if (kind == Icon::Folder) {
        kit::stroke({ cx - r, cy - r * 0.45f, icon, r * 1.25f }, ink, m().radiusSm, 2.0f);
        fill({ cx - r, cy - r * 0.75f, icon * 0.42f, r * 0.3f }, ink, m().radiusSm);
    }
    else if (kind == Icon::Funnel) {
        const ImVec2 points[6] = { point(cx - r, cy - r * 0.8f), point(cx + r, cy - r * 0.8f),
            point(cx + r * 0.22f, cy + r * 0.05f), point(cx + r * 0.22f, cy + r * 0.8f),
            point(cx - r * 0.22f, cy + r * 0.55f), point(cx - r * 0.22f, cy + r * 0.05f) };
        canvas()->AddPolyline(points, 6, rgba(ink), 2.0f, ImDrawFlags_Closed);
    }
    else {
        canvas()->AddCircle(point(cx, cy), r, rgba(ink), 0, 2.0f);
        // "!" para problema; "i" para o resto.
        const bool warn = kind == Icon::Warn;
        fill({ cx - icon / 24, cy - icon * (warn ? 0.24f : 0.06f), icon / 12, icon * 0.3f }, ink);
        kit::dot(cx, cy + icon * (warn ? 0.2f : -0.2f), icon / 18, ink);
    }
    y += icon + gap;
    const Rect wide = kit::inset(rect, m().margin, 0);
    text({ wide.x, y, wide.w, titleH }, theme::Font::Title, theme::TEXT, title, Align::Center);
    y += titleH + gap;
    kit::paragraph({ wide.x, y, wide.w, bodyH }, theme::Font::Body, theme::TEXT_MUTED, body, 2, Align::Center);
}

bool ListState::handle(const ActionEvent& event, size_t total, size_t visible) {
    if (event.modified) { return false; }
    const bool up = event.action == Action::Up, down = event.action == Action::Down;
    const bool pageUp = event.action == Action::Previous, pageDown = event.action == Action::Next;
    if (!up && !down && !pageUp && !pageDown) { return false; }
    if (event.phase == Phase::Release) { return true; }
    if (total == 0) {
        selected = first = 0;
        return true;
    }
    const bool press = event.phase == Phase::Press;
    const size_t page = std::max<size_t>(1, visible);
    if (up) {
        if (selected > 0) { selected--; }
        else if (press) { selected = total - 1; }
    }
    else if (down) {
        if (selected + 1 < total) { selected++; }
        else if (press) { selected = 0; }
    }
    else if (pageUp) {
        selected -= std::min(selected, page);
    }
    else {
        selected = std::min(total - 1, selected + page);
    }
    clamp(total, visible);
    return true;
}

void ListState::clamp(size_t total, size_t visible) {
    if (total == 0) {
        selected = first = 0;
        return;
    }
    selected = std::min(selected, total - 1);
    const size_t page = std::max<size_t>(1, visible);
    if (selected < first) { first = selected; }
    if (selected >= first + page) { first = selected - page + 1; }
    first = std::min(first, total > page ? total - page : 0);
}

}

namespace kit {

void setFrame(const Layout& layout, const Rect& screen) {
    frameLayout = layout;
    frameScreen = screen;
}

const theme::Metrics& metrics() { return m(); }
UiProfile profile() { return frameLayout.profile; }
Rect screenRect() { return frameScreen; }

Rect inset(const Rect& r, float dx, float dy) { return { r.x + dx, r.y + dy, r.w - 2 * dx, r.h - 2 * dy }; }

Rect takeTop(Rect& r, float height) {
    const float h = std::min(height, r.h);
    Rect out{ r.x, r.y, r.w, h };
    r.y += h;
    r.h -= h;
    return out;
}

Rect takeBottom(Rect& r, float height) {
    const float h = std::min(height, r.h);
    Rect out{ r.x, r.y + r.h - h, r.w, h };
    r.h -= h;
    return out;
}

void pushClip(const Rect& r) {
    canvas()->PushClipRect(point(r.x, r.y), point(r.x + r.w, r.y + r.h), true);
}
void popClip() { canvas()->PopClipRect(); }

void stroke(const Rect& r, uint32_t color, float radius, float thickness) {
    if (r.w <= 0 || r.h <= 0) { return; }
    const float half = thickness / 2; // traco inteiro por dentro do retangulo
    canvas()->AddRect(ImVec2(snap(r.x) + half, snap(r.y) + half),
        ImVec2(snap(r.x + r.w) - half, snap(r.y + r.h) - half), rgba(color), radius, thickness);
}

void line(float x0, float y0, float x1, float y1, uint32_t color, float thickness) {
    canvas()->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), rgba(color), thickness);
}

void dot(float cx, float cy, float radius, uint32_t color) {
    canvas()->AddCircleFilled(ImVec2(cx, cy), radius, rgba(color));
}

void triangle(const Rect& b, Dir dir, uint32_t color) {
    const float x0 = b.x, y0 = b.y, x1 = b.x + b.w, y1 = b.y + b.h, cx = b.x + b.w / 2, cy = b.y + b.h / 2;
    ImVec2 a, c, d;
    switch (dir) {
        case Dir::Up: a = { cx, y0 }; c = { x1, y1 }; d = { x0, y1 }; break;
        case Dir::Down: a = { x0, y0 }; c = { x1, y0 }; d = { cx, y1 }; break;
        case Dir::Left: a = { x0, cy }; c = { x1, y0 }; d = { x1, y1 }; break;
        case Dir::Right: a = { x0, y0 }; c = { x1, cy }; d = { x0, y1 }; break;
    }
    canvas()->AddTriangleFilled(a, c, d, rgba(color));
}

void playIcon(const Rect& b, uint32_t color) { triangle(b, Dir::Right, color); }

void pauseIcon(const Rect& b, uint32_t color) {
    const float w = snap(b.w * 0.32f);
    widgets::fill({ b.x, b.y, w, b.h }, color);
    widgets::fill({ b.x + b.w - w, b.y, w, b.h }, color);
}

void userDot(float x, float centerY) {
    const float r = pick(3, 4, 5);
    dot(x + r, centerY, r, theme::USER);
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

float paragraph(const Rect& rect, theme::Font font, uint32_t color, const std::string& value, int maxLines,
    widgets::Align align) {
    const float size = sizeOf(font), height = widgets::lineHeight(font);
    size_t pos = 0;
    int lines = 0;
    while (pos < value.size() && lines < maxLines) {
        size_t end = value.find('\n', pos);
        if (end == std::string::npos) { end = value.size(); }
        const std::string rest = value.substr(pos, end - pos);
        size_t take = rest.size();
        if (measure(size, rest) > rect.w) {
            take = std::max(fit(rest, size, rect.w), nextChar(rest, 0));
            const size_t space = rest.rfind(' ', take);
            if (space != std::string::npos && space > 0) { take = space; }
        }
        const Rect row{ rect.x, rect.y + lines * height, rect.w, height };
        lines++;
        if (lines == maxLines && pos + take < value.size()) {
            // Ultima linha: o resto inteiro, cortado com reticencias.
            drawSized(row, size, color, value.substr(pos), align);
            break;
        }
        drawSized(row, size, color, rest.substr(0, take), align);
        pos += take;
        while (pos < value.size() && value[pos] == ' ') { pos++; }
        if (pos < value.size() && value[pos] == '\n') { pos++; }
    }
    return lines * height;
}

float frequencyWidth(Opt<double> hz, bool hero) { return frequencyParts(hz, hero, 0).width; }

void frequency(const Rect& rect, Opt<double> hz, bool hero, widgets::Align align) {
    const FrequencyParts p = frequencyParts(hz, hero, rect.w);
    float x = rect.x;
    if (align == widgets::Align::Center) { x += (rect.w - p.width) / 2; }
    else if (align == widgets::Align::Right) { x += rect.w - p.width; }
    const float y = rect.h > 0 ? rect.y + (rect.h - p.size) / 2 : rect.y;
    const std::string* parts[3] = { &p.value, &p.extra, &p.unit };
    const uint32_t colors[3] = { hz ? theme::TEXT : theme::TEXT_MUTED, theme::TEXT_MUTED, theme::ACCENT };
    for (int i = 0; i < 3; i++) {
        if (parts[i]->empty()) { continue; }
        const float size = i ? p.small : p.size;
        put(x, y + std::floor((p.size - size) * BASELINE), size, colors[i], *parts[i]);
        x += measure(size, *parts[i]);
    }
}

float chipWidth(const std::string& value, widgets::Chip kind) {
    const float size = sizeOf(theme::Font::Meta);
    float width = measure(size, kind == widgets::Chip::Warning ? "! " + value : value) + 2 * m().space[1];
    if (kind == widgets::Chip::Recording) { width += 2 * snap(size * 0.22f) + m().space[0]; }
    return snap(width);
}

float keyWidth(Button button) {
    const float size = sizeOf(theme::Font::Meta);
    const float text = measure(size, buttonLabel(button));
    switch (button) {
        case Button::A:
        case Button::B:
        case Button::X:
        case Button::Y:
            return snap(size + m().space[0] + text);
        case Button::Up:
        case Button::Down:
        case Button::Left:
        case Button::Right:
            return snap(size * 1.2f);
        default:
            return snap(std::max(size * 1.4f, text + 2 * m().space[0] + 2));
    }
}

float arrowsWidth() { return std::floor(sizeOf(theme::Font::Meta) * 2.0f); }

void arrowsGlyph(const Rect& rect, bool horizontal) {
    const float h = std::floor(sizeOf(theme::Font::Meta) * 1.2f), s = std::floor(h * 0.45f);
    const Rect box{ rect.x, rect.y + (rect.h - h) / 2, rect.w, h };
    stroke(box, theme::ACCENT, m().radiusSm, 1.0f);
    triangle({ box.x + box.w * 0.27f - s / 2, box.y + (h - s) / 2, s, s }, horizontal ? Dir::Left : Dir::Up,
        theme::ACCENT);
    triangle({ box.x + box.w * 0.73f - s / 2, box.y + (h - s) / 2, s, s }, horizontal ? Dir::Right : Dir::Down,
        theme::ACCENT);
}

void button(const Rect& rect, const std::string& label, bool focused, bool danger) {
    widgets::fill(rect, danger ? theme::REC : focused ? theme::BG_FOCUS : theme::BG_ROW, m().radiusMd);
    if (focused) {
        stroke(rect, theme::ACCENT, m().radiusMd, m().focusBorder);
        // Sobre o vermelho o contorno precisa de um segundo anel claro.
        if (danger) { stroke(inset(rect, m().focusBorder, m().focusBorder), 0xFFFFFFFF, m().radiusSm, 1.0f); }
    }
    widgets::text(inset(rect, m().space[1], 0), theme::Font::Body, danger ? 0xFFFFFFFF : theme::TEXT, label,
        widgets::Align::Center);
}

void textFit(const Rect& rect, theme::Font font, uint32_t color, const std::string& value) {
    float size = sizeOf(font);
    const float width = measure(size, value);
    if (width > rect.w) { size = std::floor(size * rect.w / width); }
    drawSized(rect, size, color, value, widgets::Align::Center);
}

float sheetWidth(const Rect& area) { return std::min(area.w, pick(552, 552, 760)); }

bool narrowed(const Rect& area) { return area.w < frameLayout.content.w - 1; }

Rect sheet(const Rect& area, const std::string& title) {
    Rect box = area;
    if (frameLayout.profile != UiProfile::Compact) {
        const float w = sheetWidth(area);
        box = { area.x + area.w - w, area.y, w, area.h };
        widgets::fill({ area.x, area.y, area.w - w, area.h }, 0x00000055);
        widgets::fill(box, theme::BG_BAR);
        line(box.x, box.y, box.x, box.y + box.h, theme::LINE, 1.0f);
    }
    else {
        widgets::fill(box, theme::BG_CANVAS);
    }
    Rect inner = inset(box, m().margin, m().space[1]);
    if (!title.empty()) {
        widgets::text(takeTop(inner, widgets::lineHeight(theme::Font::Title) + m().space[1]), theme::Font::Title,
            theme::TEXT, title);
    }
    return inner;
}

Rect modal(float contentHeight) {
    widgets::fill(frameScreen, theme::BG_SCRIM);
    const float w = std::min(frameScreen.w - 2 * m().margin, pick(592, 720, 1080));
    const float h = std::min(frameScreen.h - 2 * m().space[1], contentHeight + 2 * m().space[3]);
    const Rect box{ snap(frameScreen.x + (frameScreen.w - w) / 2), snap(frameScreen.y + (frameScreen.h - h) / 2), w, h };
    widgets::fill(box, theme::BG_BAR, m().radiusLg);
    stroke(box, theme::LINE, m().radiusLg, 1.0f);
    return inset(box, m().space[3], m().space[3]);
}

Rect panelContent(const Rect& rect, const std::string& title) {
    Rect inner = inset(rect, m().gap, m().space[1]);
    if (!title.empty()) { takeTop(inner, widgets::lineHeight(theme::Font::Body) + m().space[1]); }
    return inner;
}

const RecordingSummary* findItem(const CatalogPtr& view, const std::string& metadataFile) {
    if (!view || metadataFile.empty()) { return nullptr; }
    for (const RecordingSummary& item : view->items) {
        if (item.metadataFile == metadataFile) { return &item; }
    }
    return nullptr;
}

std::string itemTitle(const RecordingSummary& item) {
    std::string out;
    if (item.frequencyHz) {
        const FrequencyText f = formatFrequency(*item.frequencyHz);
        out = f.value + f.extraHz + " " + f.unit;
    }
    else {
        out = item.metadataFile;
    }
    if (item.startUtcMs) {
        out += " \xC2\xB7 " + formatDate(*item.startUtcMs, item.utcOffsetMinutes) + " "
            + formatTime(*item.startUtcMs, item.utcOffsetMinutes);
    }
    return out;
}

}
}
