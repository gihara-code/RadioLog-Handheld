#pragma once

#include "core/types.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

// Anotacoes do usuario, chave recording_id, em <data>/annotations.jsonl
// (registro por linha, a ultima vale). Nunca toca nos JSON do SDR++.

namespace radiolog {

struct Annotation {
    std::string recordingId;
    Opt<std::string> station;
    Opt<std::string> country;
    Opt<std::string> language;
    std::array<Opt<int>, 5> sinpo;  // S, I, N, P, O; cada um 1..5 e opcional
    Opt<int> rating;                // 1..5
    std::vector<std::string> tags;  // sem repeticao, ordem do usuario
    Opt<std::string> comments;
    int64_t updatedUtcMs = 0;

    // Preenchidos ao excluir a gravacao: a anotacao fica e continua legivel.
    Opt<int64_t> deletedUtcMs;
    Opt<std::string> deletedAudioFile;
    Opt<int64_t> deletedStartUtcMs;
    Opt<double> deletedFrequencyHz;
    Opt<std::string> deletedMode;

    bool empty() const;             // nenhum campo do usuario preenchido
};

enum class SuggestionField { Station, Country, Language, Tag };

struct Suggestion {
    std::string value;
    int uses = 0;
    int64_t lastUsedUtcMs = 0;
    bool favorite = false;
};

// Seguro entre threads. put() so muda a memoria; flush() grava e pode
// bloquear: chamar pela JobQueue logo depois de cada put().
class AnnotationStore {
public:
    explicit AnnotationStore(std::string dataDir);
    ~AnnotationStore();

    // Linhas ruins sao ignoradas e contadas; na compactacao vao para
    // annotations.rejected.jsonl em vez de sumir. Campos desconhecidos de
    // versoes futuras sao preservados.
    Status load(int* invalidLines = nullptr);

    Opt<Annotation> get(const std::string& recordingId) const;
    // Valida faixas (1..5), remove espacos e campos vazios. Falha sem mudar nada.
    Status put(const Annotation& annotation);
    // Anexa os pendentes com fsync; compacta (atomico, com .bak) quando as
    // linhas obsoletas passam das vivas. Em falha seguem pendentes.
    Status flush();
    bool dirty() const;

    // So se houver anotacao: marca deleted* com os dados do item.
    void markDeleted(const RecordingSummary& item, int64_t nowUtcMs);
    // O mesmo recording_id voltou (backup restaurado): limpa deleted*.
    void reattach(const std::vector<std::string>& presentIds);
    std::vector<Annotation> deletedOnes() const;

    // "Repetir ultima": a anotacao alterada mais recentemente, menos a dada.
    Opt<Annotation> latest(const std::string& exceptRecordingId) const;

    // Favoritos, depois mais usados, depois alfabetico.
    std::vector<Suggestion> suggestions(SuggestionField field) const;
    void setFavorite(SuggestionField field, const std::string& value, bool favorite);

    // Muda a cada put/markDeleted/reattach: invalida a consulta da UI.
    uint64_t generation() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
