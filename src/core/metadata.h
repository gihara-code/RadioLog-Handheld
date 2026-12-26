#pragma once

#include "core/types.h"

#include <string>

// Leitura do sidecar "sdrpp-handheld.recording" 1.x. Nunca lanca excecao.

namespace radiolog {

enum class ParseResult {
    Ok,
    NotARecording,                  // JSON valido de outro schema: ignorar em silencio
    Corrupt,                        // JSON invalido ou sem recording_id
    UnsupportedVersion,             // versao maior diferente de 1: so recordingId, se houver
};

// metadataFile e o nome real no disco. Preenche tudo que so depende do JSON;
// audioFile sai como declarado e os campos de stat ficam vazios (Catalog os
// resolve). Tipos errados contam como null + WarnMissingFields.
ParseResult parseSummary(const std::string& json, const std::string& metadataFile, RecordingSummary& out);
// Campos conhecidos na ordem das telas, inclusive os indisponiveis.
ParseResult parseDetails(const std::string& json, const RecordingSummary& summary, RecordingDetails& out);

// ISO 8601 com "Z", com ou sem milissegundos.
Opt<int64_t> parseUtc(const std::string& text);

}
