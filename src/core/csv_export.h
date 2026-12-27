#pragma once

#include "core/annotations.h"
#include "core/catalog.h"

#include <atomic>
#include <functional>
#include <string>

namespace radiolog {

// Localizacao do receptor (location.* e manual.locality do JSON) no CSV.
// Ask: se algum item tiver, nada e criado e o resultado pede a escolha.
enum class CsvLocation { Ask, Include, Omit };

struct CsvResult {
    bool needsLocationChoice = false;
    Status status;
    std::string fileName;           // radiolog_export_AAAAMMDD_HHMMSS[_n].csv
    int rows = 0;
    int skipped = 0;                // JSON sumiu ou ficou ilegivel durante a exportacao
};

// Na pasta das gravacoes, temporario + rename, nunca sobrescreve. RFC 4180,
// UTF-8 sem BOM, virgula, CRLF, ponto decimal, unidade no nome da coluna,
// ausente = campo vazio. Colunas em docs/interfaces.md. Bloqueia: JobQueue.
CsvResult exportCsv(const CatalogSnapshot& catalog, const Catalog& source, const AnnotationStore& annotations,
    const std::vector<size_t>& items, const std::atomic<bool>& cancel, const std::function<void(int done)>& progress,
    bool includeDeleted = false,    // acrescenta as anotacoes de gravacoes excluidas
    CsvLocation location = CsvLocation::Ask);

std::string csvField(const std::string& value);

}
