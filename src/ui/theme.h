#pragma once

#include <cstdint>

// Tokens de docs/design-system.md, secao 2, que e a autoridade: mudancas
// comecam la. Cores em 0xRRGGBBAA.

namespace radiolog::theme {

constexpr uint32_t BG_CANVAS = 0x0F1319FF;
constexpr uint32_t BG_BAR = 0x141920FF;
constexpr uint32_t BG_ROW = 0x1F252DFF;
constexpr uint32_t BG_RAISED = 0x2C3743FF;
constexpr uint32_t BG_FOCUS = 0x1A5874FF;
constexpr uint32_t BG_SCRIM = 0x000000B3;
constexpr uint32_t LINE = 0x2D3742FF;
constexpr uint32_t TEXT = 0xECF1F6FF;
constexpr uint32_t TEXT_MUTED = 0xA3AFBCFF;
constexpr uint32_t TEXT_ON_FOCUS = 0xC9D4DEFF;
constexpr uint32_t ACCENT = 0x48D9FFFF;
constexpr uint32_t ACCENT_INK = 0x06161EFF;
constexpr uint32_t GOOD = 0x60DE80FF;
constexpr uint32_t WARN = 0xFFC040FF;
constexpr uint32_t WARN_INK = 0x281A00FF;
constexpr uint32_t BAD = 0xFF8585FF;
constexpr uint32_t REC = 0xC82424FF;
constexpr uint32_t USER = 0xD9A6FFFF;
constexpr uint32_t STAR = 0xFFD24AFF;
constexpr uint32_t WAVE_IDLE = 0x6F8699FF;

enum class Font { Meta, Body, Title, FreqRow, FreqHero, Count };

struct Metrics {
    float font[(int)Font::Count];
    float topBar, footer, margin, gap;
    float space[4];
    float rowList, rowMenu;
    float radiusSm, radiusMd, radiusLg;
    float focusBorder, focusBar, scrollbar, chip;
};

constexpr Metrics COMPACT = { { 18, 20, 22, 26, 56 }, 40, 36, 12, 8, { 4, 8, 12, 16 }, 62, 46, 4, 6, 10, 2, 4, 4, 24 };
constexpr Metrics WIDE = { { 22, 24, 28, 30, 64 }, 48, 44, 16, 16, { 5, 10, 15, 20 }, 73, 54, 5, 8, 12, 2, 5, 5, 29 };
constexpr Metrics FULL_HD = { { 32, 36, 42, 42, 96 }, 72, 66, 24, 24, { 8, 16, 24, 32 }, 98, 80, 8, 12, 18, 3, 8, 8, 42 };

}
