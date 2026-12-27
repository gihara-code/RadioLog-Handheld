#pragma once

#include <json.hpp>

#include <string>

namespace radiolog {

// Um so leitor para catalogo, CSV e exclusao. Sem excecao. Bytes invalidos
// (ruido de RDS) viram U+FFFD em vez de perder o arquivo.
bool parseJsonTolerant(const std::string& text, nlohmann::json& out);

}
