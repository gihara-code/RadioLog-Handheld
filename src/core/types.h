#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Tipos comuns do catalogo. std::nullopt = "indisponivel no JSON": nunca
// trocar por zero, texto vazio ou estimativa.

namespace radiolog {

template <typename T>
using Opt = std::optional<T>;

enum class RecordingState { Active, Complete, Incomplete, Unknown };
enum class AudioFormat { Unknown, Wav, Mp3, Flac };

// Problemas toleraveis de um item; combinaveis (mascara de bits).
enum ItemWarning : uint32_t {
    WarnNone = 0,
    WarnAudioMissing = 1u << 0,     // audio_file nao existe na pasta
    WarnAudioNameGuessed = 1u << 1, // audio achado pelo nome do JSON, nao por audio_file
    WarnSizeMismatch = 1u << 2,     // state complete e tamanho diferente de size_bytes
    WarnDuplicateId = 1u << 3,      // recording_id repetido em outro JSON
    WarnMissingFields = 1u << 4,    // faltam campos obrigatorios do schema
    WarnUnsafeName = 1u << 5,       // audio_file com separador de caminho: ignorado
    WarnActiveStale = 1u << 6,      // "recording" sem atualizacao recente: so informativo
    WarnUnreadable = 1u << 7,       // JSON corrompido ou versao incompativel ("SEM DADOS")
};

// O que a lista, os filtros e as sessoes precisam; o resto vem de
// RecordingDetails, lido do JSON sob demanda.
// Chave de um item na UI: metadataFile (unico na pasta). recordingId pode estar
// vazio (WarnUnreadable) e, em copias, repetido.
struct RecordingSummary {
    std::string recordingId;
    std::string sessionId;
    int part = 0;                   // 0 = o JSON nao informa
    RecordingState state = RecordingState::Unknown;
    Opt<std::string> finalizationReason;

    std::string metadataFile;       // nome real no disco, relativo a pasta
    std::string audioFile;          // nome real resolvido, "" se ausente
    AudioFormat format = AudioFormat::Unknown;
    Opt<uint64_t> audioBytes;       // stat do arquivo, nao size_bytes
    int64_t audioMtimeNs = 0;

    Opt<int64_t> startUtcMs;        // epoch
    Opt<int> utcOffsetMinutes;
    Opt<double> durationS;

    Opt<double> frequencyHz;
    Opt<std::string> band;          // como no JSON; "NO BAND" vira nullopt
    Opt<std::string> mode;
    Opt<std::string> stationName;   // station.name (RDS PS)
    Opt<std::string> memoryName;    // station.memory_name

    uint32_t warnings = WarnNone;
    Opt<uint64_t> declaredBytes;    // size_bytes do JSON
};

// Ordem das partes: as desconhecidas vao para o fim.
inline int partOrder(int part) { return part > 0 ? part : 0x7fffffff; }
inline std::string partLabel(int part) { return part > 0 ? std::to_string(part) : std::string("?"); }

struct RecordingEvent {
    std::string type;               // tipos desconhecidos sao mantidos
    double positionS = 0.0;         // desde o inicio do arquivo de audio
    Opt<int64_t> utcMs;
    // Campos extras (from_hz, ps, snr_db...) em ordem, ja como texto cru.
    std::vector<std::pair<std::string, std::string>> fields;
};

enum class DetailSection {
    Recording, RadioFrequency, Signal, Rds, SdrReceiver, Equipment, Antenna,
    Location, Events, Session
};

struct DetailField {
    DetailSection section;
    std::string key;                // caminho no JSON, ex. "signal.snr_mean"
    std::string label;              // pt-BR
    Opt<std::string> value;         // para a tela, com unidade; nullopt = null no JSON
    Opt<std::string> raw;           // para o CSV: texto ou numero com ponto, sem unidade
    bool fromStationFile = false;   // secao manual.* do JSON: sufixo "(estação)"
};

struct RecordingDetails {
    RecordingSummary summary;
    std::vector<DetailField> fields;
    std::vector<RecordingEvent> events;
    bool eventsTruncated = false;
    Opt<double> prerollS;           // audio.preroll_recorded_s
};

struct Status {
    bool ok = true;
    std::string message;            // pt-BR, pronto para a UI
    static Status success() { return {}; }
    static Status failure(std::string text) { return { false, std::move(text) }; }
    explicit operator bool() const { return ok; }
};

}
