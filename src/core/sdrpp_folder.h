#pragma once

#include <string>

// Acha a pasta das gravacoes na configuracao do SDR++ Handheld. So leitura.

namespace radiolog {

// RADIOLOG_PORTS_DIR ou /storage/roms/ports.
std::string sdrppPortsDir();

// Le <ports>/sdrpp*/conf/config.json. Com varias instalacoes vale a de
// configuracao gravada por ultimo. Sem "handheldRecording.directory" absoluto
// a instalacao usa o padrao do SDR++ (fallback). Nenhuma legivel: fallback.
std::string detectSdrppFolder(const std::string& portsDir, const std::string& fallback);

}
