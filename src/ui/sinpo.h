#pragma once

#include "ui/kit.h"

#include <array>
#include <functional>
#include <memory>

namespace radiolog {

// Editor SINPO; change e chamado a cada mudanca (salva na hora).
std::unique_ptr<IScreen> createSinpo(AppContext& app, const std::array<Opt<int>, 5>& value,
    std::function<void(const std::array<Opt<int>, 5>&)> change);

}
