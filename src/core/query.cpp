#include "core/query.h"

#include "core/format.h"

#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <map>
#include <set>

namespace radiolog {

bool Query::hasFilters() const {
    return !text.empty() || !bands.empty() || !modes.empty() || !stations.empty() || !states.empty()
        || fromUtcMs || toUtcMs || minRating || onlyUnrated || onlyProblems || onlyMultipart;
}

EffectiveStation effectiveStation(const RecordingSummary& item, const Annotation* annotation) {
    auto trimmed = [](const Opt<std::string>& value) {
        if (!value) { return std::string(); }
        size_t first = value->find_first_not_of(" \t\r\n");
        if (first == std::string::npos) { return std::string(); }
        return value->substr(first, value->find_last_not_of(" \t\r\n") - first + 1);
    };
    std::string name;
    if (annotation && !(name = trimmed(annotation->station)).empty()) { return { name, StationOrigin::User }; }
    if (!(name = trimmed(item.memoryName)).empty()) { return { name, StationOrigin::Memory }; }
    if (!(name = trimmed(item.stationName)).empty()) { return { name, StationOrigin::Rds }; }
    return {};
}

namespace {

    // "7355 7.355": kHz e MHz, como o usuario costuma digitar.
    std::string frequencyWords(double hz) {
        if (!(hz >= 0 && hz < 1e12)) { return {}; }
        long long total = std::llround(hz);
        long long khz = total / 1000, rest = total % 1000;
        auto three = [](long long value) {
            std::string out = std::to_string(value);
            return std::string(3 - std::min<size_t>(3, out.size()), '0') + out;
        };
        std::string mhz = std::to_string(khz / 1000) + "." + three(khz % 1000);
        std::string kilo = std::to_string(khz);
        if (rest) {
            mhz += three(rest);
            kilo += "." + three(rest);
        }
        return kilo + "\n" + mhz;
    }

    std::vector<std::string> searchTerms(const std::string& text) {
        std::string folded = foldText(text);
        // "7,355" vale como "7.355".
        for (size_t i = 1; i + 1 < folded.size(); ++i) {
            auto digit = [](char c) { return c >= '0' && c <= '9'; };
            if (folded[i] == ',' && digit(folded[i - 1]) && digit(folded[i + 1])) { folded[i] = '.'; }
        }
        std::vector<std::string> terms;
        size_t at = 0;
        while ((at = folded.find_first_not_of(" \t\n", at)) != std::string::npos) {
            size_t end = folded.find_first_of(" \t\n", at);
            if (end == std::string::npos) { end = folded.size(); }
            terms.push_back(folded.substr(at, end - at));
            at = end;
        }
        return terms;
    }

    struct Row {
        size_t index = 0;
        bool missing = false;
        double number = 0.0;
        std::string text;
    };

    bool listed(const std::vector<std::string>& values, const std::string& value) {
        return values.empty() || std::find(values.begin(), values.end(), value) != values.end();
    }

}

std::vector<size_t> runQuery(const CatalogSnapshot& catalog, const AnnotationStore& annotations, const Query& query) {
    std::vector<std::string> terms = searchTerms(query.text);
    std::vector<Row> rows;
    rows.reserve(catalog.items.size());
    std::unordered_map<std::string, int> parts;
    if (query.onlyMultipart) {
        for (const RecordingSummary& item : catalog.items) {
            if (!item.sessionId.empty()) { parts[item.sessionId]++; }
        }
    }

    for (size_t i = 0; i < catalog.items.size(); ++i) {
        const RecordingSummary& item = catalog.items[i];
        Opt<Annotation> annotation;
        if (!item.recordingId.empty()) { annotation = annotations.get(item.recordingId); }
        const Annotation* note = annotation ? &*annotation : nullptr;
        EffectiveStation station = effectiveStation(item, note);

        // "" nas listas de filtro = sem banda (fora de faixa), sem modo ou sem emissora.
        if (!listed(query.bands, item.band.value_or(""))) { continue; }
        if (!listed(query.modes, item.mode.value_or(""))) { continue; }
        if (!listed(query.stations, station.name)) { continue; }
        if (!query.states.empty() && std::find(query.states.begin(), query.states.end(), item.state) == query.states.end()) { continue; }
        if ((query.fromUtcMs || query.toUtcMs) && !item.startUtcMs) { continue; }
        if (query.fromUtcMs && *item.startUtcMs < *query.fromUtcMs) { continue; }
        if (query.toUtcMs && *item.startUtcMs >= *query.toUtcMs) { continue; }
        Opt<int> rating = note ? note->rating : Opt<int>();
        if (query.minRating && (!rating || *rating < *query.minRating)) { continue; }
        if (query.onlyUnrated && rating) { continue; }
        if (query.onlyProblems && !(item.warnings & ~(uint32_t)WarnActiveStale)) { continue; }
        // Parte 2 em diante vale mesmo que as outras tenham sido apagadas.
        if (query.onlyMultipart && item.part < 2 && (item.sessionId.empty() || parts[item.sessionId] < 2)) { continue; }

        if (!terms.empty()) {
            std::string hay = station.name + "\n" + item.memoryName.value_or("") + "\n" + item.stationName.value_or("")
                + "\n" + item.audioFile + "\n" + item.metadataFile;
            if (note) {
                for (const auto& tag : note->tags) { hay += "\n" + tag; }
                hay += "\n" + note->comments.value_or("");
            }
            if (item.frequencyHz) { hay += "\n" + frequencyWords(*item.frequencyHz); }
            hay = foldText(hay);
            bool all = std::all_of(terms.begin(), terms.end(),
                [&](const std::string& term) { return hay.find(term) != std::string::npos; });
            if (!all) { continue; }
        }

        Row row;
        row.index = i;
        auto number = [&](bool present, double value) {
            row.missing = !present;
            row.number = present ? value : 0.0;
        };
        auto text = [&](const std::string& value) {
            row.missing = value.empty();
            if (!row.missing) { row.text = foldText(value); }
        };
        switch (query.sort) {
        case SortKey::Date: number(item.startUtcMs.has_value(), (double)item.startUtcMs.value_or(0)); break;
        case SortKey::Frequency: number(item.frequencyHz.has_value(), item.frequencyHz.value_or(0)); break;
        case SortKey::Band: text(item.band.value_or("")); break;
        case SortKey::Mode: text(item.mode.value_or("")); break;
        case SortKey::Station: text(station.name); break;
        case SortKey::Duration: number(item.durationS.has_value(), item.durationS.value_or(0)); break;
        case SortKey::Rating: number(rating.has_value(), rating.value_or(0)); break;
        case SortKey::State:
            number(item.state != RecordingState::Unknown,
                item.state == RecordingState::Active ? 3 : item.state == RecordingState::Incomplete ? 2 : 1);
            break;
        }
        rows.push_back(std::move(row));
    }

    bool descending = query.descending;
    bool byDate = query.sort == SortKey::Date;
    std::sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        if (a.missing != b.missing) { return b.missing; }
        if (!a.missing) {
            if (a.number != b.number) { return descending ? a.number > b.number : a.number < b.number; }
            if (a.text != b.text) { return descending ? a.text > b.text : a.text < b.text; }
        }
        const RecordingSummary& x = catalog.items[a.index];
        const RecordingSummary& y = catalog.items[b.index];
        // Empate: mais recentes primeiro (sem data no fim), depois o identificador.
        if (!byDate && x.startUtcMs != y.startUtcMs) { return x.startUtcMs > y.startUtcMs; }
        if (x.recordingId != y.recordingId) { return x.recordingId < y.recordingId; }
        return a.index < b.index;
    });

    std::vector<size_t> out;
    out.reserve(rows.size());
    for (const auto& row : rows) { out.push_back(row.index); }
    return out;
}

Facets collectFacets(const CatalogSnapshot& catalog, const AnnotationStore& annotations) {
    std::map<std::string, int> bands, modes, stations;
    for (const auto& item : catalog.items) {
        Opt<Annotation> annotation;
        if (!item.recordingId.empty()) { annotation = annotations.get(item.recordingId); }
        ++bands[item.band.value_or("")];
        ++modes[item.mode.value_or("")];
        ++stations[effectiveStation(item, annotation ? &*annotation : nullptr).name];
    }
    auto sorted = [](const std::map<std::string, int>& counts) {
        std::vector<std::pair<std::string, FacetValue>> keyed;
        for (const auto& entry : counts) { keyed.push_back({ foldText(entry.first), { entry.first, entry.second } }); }
        std::sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) {
            if (a.second.value.empty() != b.second.value.empty()) { return b.second.value.empty(); }
            if (a.first != b.first) { return a.first < b.first; }
            return a.second.value < b.second.value;
        });
        std::vector<FacetValue> out;
        for (auto& entry : keyed) { out.push_back(std::move(entry.second)); }
        return out;
    };
    return { sorted(bands), sorted(modes), sorted(stations) };
}

}
