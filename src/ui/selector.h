#pragma once

#include "core/annotations.h"
#include "ui/kit.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Seletor de emissora, pais, idioma e etiquetas (design-system 5.4).

namespace radiolog {

struct SelectorOptions {
    std::string title;
    SuggestionField field = SuggestionField::Station;
    std::vector<std::string> selected;                          // valor(es) atual(is)
    std::vector<std::pair<std::string, std::string>> context;   // sugestao, origem ("RDS")
    const std::vector<std::string>* catalog = nullptr;          // lista ISO embutida
    bool multiple = false;                                      // etiquetas
    // Vazio = limpar. Chamado a cada mudanca; a escolha simples fecha o seletor.
    std::function<void(const std::vector<std::string>&)> apply;
};

std::unique_ptr<IScreen> createSelector(AppContext& app, SelectorOptions options);

}
