#pragma once

#include "core/types.h"

#include <string>
#include <vector>

// recordings.jsonl, compartilhado com o SDR++. O SDR++ so anexa linhas (sem
// lock) e o reescreve na propria partida. Protocolo em docs/decisions.md, D7.

namespace radiolog {

constexpr const char* INDEX_FILE = "recordings.jsonl";

struct IndexEntry {
    std::string recordingId;
    std::string metadataFile;
    std::string audioFile;
};

struct IndexReadResult {
    bool exists = false;
    std::vector<IndexEntry> entries; // recording_id repetido: vale a ultima
    int invalidLines = 0;
};

IndexReadResult readIndex(const std::string& folder);

enum class IndexUpdate { Updated, NothingToDo, Deferred, Failed };

// Retira as linhas em que recording_id E metadata_file coincidem; as demais
// ficam byte a byte iguais, inclusive as invalidas. Deferred se
// activeRecordingPresent ou se o arquivo mudou em todas as tentativas:
// tentar de novo depois; a linha que sobra e inofensiva.
IndexUpdate removeIndexEntry(const std::string& folder, const IndexEntry& entry, bool activeRecordingPresent);

// Mesmo formato, ordem e chaves de tools/recordings/recordings.py rebuild.
// So por pedido explicito do usuario e sem gravacao ativa.
IndexUpdate rebuildIndex(const std::string& folder);

}
