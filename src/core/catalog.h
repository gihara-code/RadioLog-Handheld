#pragma once

#include "core/fs_util.h"
#include "core/types.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace radiolog {

// Imutavel depois de publicado: a UI guarda o shared_ptr sem lock.
struct CatalogSnapshot {
    std::string folder;
    uint64_t generation = 0;
    // Por metadataFile. Inclui JSON ilegivel (WarnUnreadable, audio pelo nome).
    std::vector<RecordingSummary> items;
    int orphanAudioFiles = 0;            // audio sem JSON
    bool folderAvailable = true;
    bool activeRecordingPresent = false;
    bool complete = false;               // false enquanto a 1a varredura corre
};
using CatalogPtr = std::shared_ptr<const CatalogSnapshot>;

struct ScanStats {
    int listed = 0;
    int parsed = 0;                 // JSON realmente relidos
    int reused = 0;                 // aproveitados do cache
    double seconds = 0.0;
};

// scan() roda em uma thread de fundo (uma por vez); snapshot() em qualquer uma.
class Catalog {
public:
    explicit Catalog(std::string cacheDir);
    ~Catalog();

    // Publica o cache em disco da pasta (se houver) e troca de pasta.
    void open(const std::string& folder);
    CatalogPtr snapshot() const;

    // readdir + stat; rele so JSON com tamanho, mtime ou inode diferentes.
    // Publica parciais (a cada ~250 ms) na primeira varredura. onPublish roda
    // na thread de fundo: deve so acordar a UI.
    ScanStats scan(const std::atomic<bool>& cancel, const std::function<void()>& onPublish);

    // Le o JSON completo agora (fonte da verdade), sem passar pelo cache.
    Status loadDetails(const RecordingSummary& item, RecordingDetails& out) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
