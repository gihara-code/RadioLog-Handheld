#pragma once

#include "core/annotations.h"
#include "core/catalog.h"

#include <string>
#include <vector>

namespace radiolog {

enum class SortKey { Date, Frequency, Band, Mode, Station, Duration, Rating, State };

struct Query {
    std::string text;               // sem acento/caixa: emissora, arquivo, etiqueta, comentario, frequencia
    std::vector<std::string> bands; // vazio = todas
    std::vector<std::string> modes;
    std::vector<std::string> stations;
    std::vector<RecordingState> states;
    Opt<int64_t> fromUtcMs;         // inclusivo
    Opt<int64_t> toUtcMs;           // exclusivo
    Opt<int> minRating;             // sem avaliacao nao passa
    bool onlyUnrated = false;
    bool onlyProblems = false;      // qualquer aviso exceto WarnActiveStale
    bool onlyMultipart = false;     // sessoes com mais de uma parte
    SortKey sort = SortKey::Date;
    bool descending = true;

    bool hasFilters() const;
};

// Emissora exibida: anotacao > station.memory_name > station.name (RDS).
enum class StationOrigin { None, User, Memory, Rds };
struct EffectiveStation {
    std::string name;
    StationOrigin origin = StationOrigin::None;
};
EffectiveStation effectiveStation(const RecordingSummary& item, const Annotation* annotation);

// Indices em catalog.items. Valores ausentes sempre no fim; empate por data e
// recording_id. Alvo: chamada so quando consulta/catalogo/anotacoes mudam.
std::vector<size_t> runQuery(const CatalogSnapshot& catalog, const AnnotationStore& annotations, const Query& query);

struct FacetValue {
    std::string value;
    int count = 0;
};
struct Facets {
    std::vector<FacetValue> bands, modes, stations;
};
Facets collectFacets(const CatalogSnapshot& catalog, const AnnotationStore& annotations);

}
