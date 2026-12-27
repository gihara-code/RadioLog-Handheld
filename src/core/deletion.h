#pragma once

#include "core/annotations.h"
#include "core/catalog.h"

#include <atomic>
#include <string>
#include <vector>

// Exclusao de UMA gravacao, em duas fases com diario (docs/decisions.md, D8).

namespace radiolog {

enum class DeleteBlock {
    None,
    ActiveRecording,                // state recording, mesmo se WarnActiveStale
    RecentlyModified,               // audio mudou ha menos de 15 s
    ChangedOnDisk,                  // JSON nao e mais o que o usuario confirmou
    Unreadable,                     // corrompido ou versao incompativel
    SharedAudio,                    // outro JSON aponta para o mesmo audio
    NotRegularFile,
    Missing,
    ReadOnly,
};

struct DeletePlan {
    DeleteBlock block = DeleteBlock::None;
    std::string blockMessage;       // pt-BR
    RecordingSummary item;
    std::string folder;
    uint64_t bytesFreed = 0;        // audio + JSON
    // Identidade vista na confirmacao; execute() exige a mesma.
    // O JSON e comparado pelo conteudo (em FAT o inode muda sozinho).
    std::string metadataBytes;
    uint64_t metadataSize = 0, audioSize = 0, audioInode = 0;
    int64_t metadataMtimeNs = 0, audioMtimeNs = 0;
    bool allowed() const { return block == DeleteBlock::None; }
};

enum class DeleteOutcome {
    Deleted,
    DeletedIndexPending,            // arquivos fora; JSONL sera ajustado depois
    Blocked,                        // nada mudou
    RolledBack,                     // falhou e foi desfeito
    NeedsRecovery,                  // falhou no meio; recover() resolve
};

struct DeleteResult {
    DeleteOutcome outcome = DeleteOutcome::Blocked;
    std::string message;            // pt-BR
};

class DeletionService {
public:
    // Diario em <data>/delete-journal.json.
    // Com o catalogo, so os JSON que mudaram desde a varredura sao relidos.
    DeletionService(std::string dataDir, AnnotationStore& annotations, const Catalog* catalog = nullptr);

    // Rele o JSON do disco; usado para montar as duas confirmacoes.
    DeletePlan plan(const std::string& folder, const RecordingSummary& item,
        const std::atomic<bool>* cancel = nullptr) const;
    // Repete todas as verificacoes imediatamente antes. O chamador ja parou o
    // Player e a forma de onda deste item. Bloqueia: JobQueue.
    DeleteResult execute(const DeletePlan& plan);

    // Na partida e a cada varredura: desfaz ou conclui o que ficou pela metade,
    // nesta e em outras pastas acessiveis, e tenta de novo as linhas pendentes
    // do JSONL. Falha = o que continua pendente, com o caminho da pasta.
    // activeRecordingPresent refere-se a "folder"; nas outras o JSONL espera.
    Status recover(const std::string& folder, bool activeRecordingPresent);

    // So testes: falha simulada no passo n (1..). 0 desliga.
    void setFailurePoint(int step);
    // So testes: compara inode como em disco FAT.
    void assumeUnstableInodes() { unstableInodes = true; }
    // So testes: quantos outros JSON foram abertos pela ultima conferencia.
    int documentsRead() const { return lastRead; }

private:
    std::string dataDir;
    AnnotationStore& annotations;
    const Catalog* catalog;
    int failurePoint = 0;
    bool unstableInodes = false;
    mutable std::atomic<int> lastRead { 0 };
};

}
