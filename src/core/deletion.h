#pragma once

#include "core/annotations.h"
#include "core/catalog.h"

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
    uint64_t metadataInode = 0, metadataSize = 0;
    int64_t metadataMtimeNs = 0;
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
    DeletionService(std::string dataDir, AnnotationStore& annotations);

    // Rele o JSON do disco; usado para montar as duas confirmacoes.
    DeletePlan plan(const std::string& folder, const RecordingSummary& item) const;
    // Repete todas as verificacoes imediatamente antes. O chamador ja parou o
    // Player e a forma de onda deste item. Bloqueia: JobQueue.
    DeleteResult execute(const DeletePlan& plan);

    // Na partida e a cada varredura: desfaz ou conclui o que ficou pela metade
    // e tenta de novo as linhas pendentes do JSONL.
    Status recover(const std::string& folder, bool activeRecordingPresent);

    // So testes: falha simulada no passo n (1..). 0 desliga.
    void setFailurePoint(int step);

private:
    std::string dataDir;
    AnnotationStore& annotations;
    int failurePoint = 0;
};

}
