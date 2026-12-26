#pragma once

#include "ui/kit.h"

#include <memory>

// Folhas abertas pela tela de Configuracoes.

namespace radiolog {

std::unique_ptr<IScreen> createFolderPicker(AppContext& app);
std::unique_ptr<IScreen> createControlsSheet(AppContext& app);
// "Aperte o botao com a letra A / X" (design-system 6.2): define as trocas.
std::unique_ptr<IScreen> createButtonWizard(AppContext& app);

}
