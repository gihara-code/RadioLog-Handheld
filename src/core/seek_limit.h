#pragma once

#include <algorithm>
#include <cmath>

// Busca segurada no Player (design-system 5.2): o botao preso varre no maximo
// um decimo da gravacao por segundo e para antes do fim; so um novo toque
// chega la. O toque curto continua valendo um passo exato.

namespace radiolog {

constexpr double SEEK_HELD_END_MARGIN_S = 5.0;

// elapsedS: tempo desde o passo anterior. durationS <= 0: desconhecida.
inline double heldSeekTarget(double positionS, double deltaS, double durationS, double elapsedS) {
    if (durationS <= 0) { return std::max(0.0, positionS + deltaS); }
    const double limit = durationS / 10.0 * std::max(0.0, elapsedS);
    double next = positionS + std::copysign(std::min(std::fabs(deltaS), limit), deltaS);
    if (deltaS > 0) { next = std::min(next, std::max(positionS, durationS - SEEK_HELD_END_MARGIN_S)); }
    return std::clamp(next, 0.0, durationS);
}

}
