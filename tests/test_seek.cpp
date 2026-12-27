#include <doctest.h>

#include "core/seek_limit.h"

using radiolog::heldSeekTarget;

namespace {

// Aperto e repeticoes com os tempos de platform/input.cpp; step em segundos.
double hold(double position, double step, double duration, double holdS) {
    position = std::min(position + step, duration);
    double last = 0;
    for (double t = 0.32; t <= holdS; t += t >= 1.5 ? 0.048 : 0.095) {
        const double factor = t < 1.5 ? 1 : t < 4 ? 3 : 6;
        position = heldSeekTarget(position, step * factor, duration, t - last);
        last = t;
    }
    return position;
}

}

TEST_CASE("R2-01: tres segundos segurados nao atravessam 15 minutos") {
    const double at = hold(5, 10, 900, 3);
    CHECK(at > 60);
    CHECK(at < 300);
}

TEST_CASE("R2-01: segurar para 5 s antes do fim") {
    CHECK(hold(5, 10, 900, 20) == doctest::Approx(895));
    CHECK(hold(5, 300, 900, 20) == doctest::Approx(895));
}

TEST_CASE("R2-01: varrer tudo leva pelo menos 10 s com qualquer passo") {
    for (double step : { 1.0, 10.0, 60.0, 300.0 }) { CHECK(hold(0, step, 3600, 9) < 3595); }
}

TEST_CASE("R2-01: ja perto do fim, segurar nao volta nem avanca") {
    CHECK(heldSeekTarget(898, 10, 900, 1) == doctest::Approx(898));
    CHECK(heldSeekTarget(3, 10, 4, 1) == doctest::Approx(3));
}

TEST_CASE("R2-01: para tras para no zero; duracao desconhecida nao limita") {
    CHECK(heldSeekTarget(5, -10, 900, 1) == doctest::Approx(0));
    CHECK(heldSeekTarget(500, -600, 900, 0.1) == doctest::Approx(491));
    CHECK(heldSeekTarget(50, 10, 0, 0.1) == doctest::Approx(60));
}
