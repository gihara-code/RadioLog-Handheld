#pragma once

#include "platform/input.h"

#include <cstdint>

// Passos das duas confirmacoes da exclusao (design-system 5.8), sem desenho:
// quem decide quando excluir e testavel no PC.

namespace radiolog {

class DeleteFlow {
public:
    static constexpr int64_t HOLD_MS = 2000;
    enum class Step { Planning, Confirm, Hold, Working, Failed };
    enum class Effect { None, Close, Execute, Retry };

    Step step = Step::Planning;
    bool confirmSelected = false;   // foco inicial sempre em Cancelar/Fechar
    bool retry = false;             // Failed: oferece "Tentar de novo"

    void planning();
    void planned(bool allowed);     // resposta do plano
    void fail(bool offerRetry);
    Effect handle(Action action, Phase phase, bool modified, int64_t nowMs);
    // Uma vez por quadro. buttonDown: o soltar pode se perder (suspensao).
    Effect tick(bool buttonDown, int64_t nowMs);
    bool holding() const { return step == Step::Hold && since >= 0; }
    float progress(int64_t nowMs) const;

private:
    int64_t since = -1;             // -1 = botao solto
};

}
