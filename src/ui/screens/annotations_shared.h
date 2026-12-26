#pragma once

#include "core/annotations.h"
#include "ui/kit.h"

#include <array>
#include <cmath>
#include <string>

// Textos de anotacao usados pelo Player e pela tela de Anotacoes.

namespace radiolog {

// "45344"; campo vazio vira travessao.
inline std::string sinpoText(const std::array<Opt<int>, 5>& sinpo) {
    std::string out;
    for (const Opt<int>& value : sinpo) {
        out += value ? std::to_string(*value) : std::string("\xE2\x80\x93");
    }
    return out;
}

inline bool hasSinpo(const std::array<Opt<int>, 5>& sinpo) {
    for (const Opt<int>& value : sinpo) {
        if (value) { return true; }
    }
    return false;
}

// Largura das 5 estrelas, com o mesmo arredondamento de widgets::stars.
inline float starsWidth() {
    const theme::Metrics& m = kit::metrics();
    return std::floor(m.font[(int)theme::Font::Meta] * 0.78f + 0.5f) * 5 + 2 * m.space[0] + 1;
}

inline std::string joinTags(const std::vector<std::string>& tags) {
    std::string out;
    for (const std::string& tag : tags) {
        out += (out.empty() ? "" : ", ") + tag;
    }
    return out;
}

}
