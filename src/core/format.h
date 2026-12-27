#pragma once

#include "core/types.h"

#include <string>

// Texto pt-BR. Nenhuma funcao usa o locale do processo.

namespace radiolog {

constexpr const char* TEXT_UNAVAILABLE = "Não informado";

struct FrequencyText {
    std::string value;              // "7.355" (ponto, como no SDR++)
    std::string extraHz;            // ".500" se houver Hz alem do kHz, senao ""
    std::string unit;               // "MHz"; "kHz" abaixo de 1 MHz
};
FrequencyText formatFrequency(double hz);
std::string formatDuration(double seconds); // "9:21", "1:02:03"
std::string formatBytes(uint64_t bytes);    // "8,6 MB" (base 1024)
// Horario local do momento da gravacao, por utc_offset_minutes; sem offset,
// UTC com sufixo "UTC".
std::string formatDate(int64_t utcMs, Opt<int> offsetMinutes);
std::string formatTime(int64_t utcMs, Opt<int> offsetMinutes);
std::string formatNumber(double value, int decimals); // virgula decimal

// Banda do bandplan do SDR++ em pt-BR, so para a tela (o CSV fica cru).
// Nome desconhecido sai como veio.
std::string bandName(const std::string& band);

const char* stateLabel(RecordingState state);
std::string reasonLabel(const std::string& finalizationReason); // desconhecido: texto cru
std::string eventTitle(const RecordingEvent& event);
std::string eventDescription(const RecordingEvent& event);

// Nomes em pt-BR embutidos (ISO 3166 / 639), para os seletores.
const std::vector<std::string>& countryNames();
const std::vector<std::string>& languageNames();

// Minusculas sem acento latino, para pesquisa e ordenacao.
std::string foldText(const std::string& utf8);
// Troca bytes invalidos por U+FFFD (RDS com ruido).
std::string sanitizeUtf8(const std::string& bytes);

}
