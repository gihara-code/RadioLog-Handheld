#include "core/session.h"

#include <algorithm>
#include <unordered_map>

namespace radiolog {

namespace {
    // Uma "part" absurda em um JSON adulterado nao pode gerar uma lista enorme.
    constexpr size_t MAX_MISSING = 1000;
}

std::vector<Session> groupSessions(const CatalogSnapshot& catalog) {
    std::vector<Session> out;
    std::unordered_map<std::string, size_t> byId;
    for (size_t i = 0; i < catalog.items.size(); ++i) {
        const std::string& id = catalog.items[i].sessionId;
        size_t at = out.size();
        if (!id.empty()) {
            auto found = byId.emplace(id, at);
            at = found.first->second;
        }
        if (at == out.size()) {
            out.emplace_back();
            out.back().sessionId = id;
        }
        out[at].items.push_back(i);
    }

    for (Session& session : out) {
        std::sort(session.items.begin(), session.items.end(), [&](size_t a, size_t b) {
            const RecordingSummary& x = catalog.items[a];
            const RecordingSummary& y = catalog.items[b];
            if (x.part != y.part) { return partOrder(x.part) < partOrder(y.part); }
            if (x.startUtcMs != y.startUtcMs) { return x.startUtcMs < y.startUtcMs; }
            return x.metadataFile < y.metadataFile;
        });
        int expected = 1;
        int previous = 0;
        for (size_t index : session.items) {
            const RecordingSummary& item = catalog.items[index];
            // Sem sessao ou ilegivel: nao ha numero de parte confiavel.
            if (!session.sessionId.empty() && item.part > 0) {
                for (; expected < item.part && session.missingParts.size() < MAX_MISSING; ++expected) {
                    session.missingParts.push_back(expected);
                }
                if (item.part == previous) { session.duplicateParts = true; }
                previous = item.part;
                expected = item.part + 1;
            }
            if (item.state == RecordingState::Active) { session.hasActive = true; }
            if (item.state == RecordingState::Incomplete) { session.hasIncomplete = true; }
            if (item.startUtcMs && (!session.startUtcMs || *item.startUtcMs < *session.startUtcMs)) {
                session.startUtcMs = item.startUtcMs;
            }
            if (item.durationS) { session.knownDurationS += *item.durationS; }
            else { session.durationIsPartial = true; }
        }
        if (!session.missingParts.empty()) { session.durationIsPartial = true; }
    }

    std::stable_sort(out.begin(), out.end(), [&](const Session& a, const Session& b) {
        if (a.startUtcMs != b.startUtcMs) {
            if (!a.startUtcMs) { return false; }
            if (!b.startUtcMs) { return true; }
            return *a.startUtcMs > *b.startUtcMs;
        }
        return catalog.items[a.items.front()].metadataFile < catalog.items[b.items.front()].metadataFile;
    });
    return out;
}

}
