#pragma once

#include "core/catalog.h"

#include <string>
#include <vector>

namespace radiolog {

struct Session {
    std::string sessionId;
    std::vector<size_t> items;      // indices em CatalogSnapshot::items, por part
    std::vector<int> missingParts;  // lacunas entre 1 e a maior part conhecida
    bool duplicateParts = false;
    bool hasActive = false;
    bool hasIncomplete = false;
    Opt<int64_t> startUtcMs;
    double knownDurationS = 0.0;    // soma das partes com duracao
    bool durationIsPartial = false; // alguma parte sem duracao ou ausente
};

// Mais recentes primeiro. session_id vazio: sessao de um item so. Partes
// finais apagadas nao sao detectaveis (o schema nao traz o total).
std::vector<Session> groupSessions(const CatalogSnapshot& catalog);

}
