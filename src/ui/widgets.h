#pragma once

#include "ui/screen.h"
#include "ui/theme.h"

#include <string>

// Pecas desenhadas com ImDrawList; nenhum widget padrao do ImGui aparece.
// Implementacao: WP5. WP6 e WP7 so usam.

namespace radiolog::widgets {

enum class Align { Left, Center, Right };

// Corta com reticencias em rect.w; devolve a largura usada.
float text(const Rect& rect, theme::Font font, uint32_t color, const std::string& value, Align align = Align::Left);
float textWidth(theme::Font font, const std::string& value);
float lineHeight(theme::Font font);
void fill(const Rect& rect, uint32_t color, float radius = 0.0f);
void focusFrame(const Rect& rect);  // contorno ACCENT, igual em todas as telas
void row(const Rect& rect, bool selected, bool focused);
enum class Chip { Neutral, Warning, Recording, Error, User };
float chip(float x, float y, const std::string& value, Chip kind); // devolve a largura
void keyGlyph(const Rect& rect, Button button, const DeviceProfile& profile);
// Linha de menu: rotulo, valor, setas se ajustavel, ">" se abre algo.
void menuRow(const Rect& rect, const std::string& label, const std::string& value, bool focused, bool adjustable, bool opens, bool enabled = true,
    bool danger = false);
void panel(const Rect& rect, const std::string& title, bool focused);
void frequency(const Rect& rect, Opt<double> hz, bool hero);
void stars(const Rect& rect, Opt<int> rating);
void progress(const Rect& rect, float fraction);
void scrollbar(const Rect& rect, size_t first, size_t visible, size_t total);
enum class Icon { Info, Folder, Funnel, Warn };
void message(const Rect& rect, const std::string& title, const std::string& body, Icon kind = Icon::Info);

// Lista virtualizada: selecao, rolagem e paginas; quem usa desenha so
// [first, first + visible).
struct ListState {
    size_t selected = 0;
    size_t first = 0;
    bool handle(const ActionEvent& event, size_t total, size_t visible);
    void clamp(size_t total, size_t visible);
};

}
