#pragma once

#include "core/types.h"
#include "imgui.h"

#include <string>

// Interno do shell: fonte Roboto.

namespace radiolog::fonts {

// Depois de IPlatform::open (contexto criado). O atlas e dinamico: cada tamanho
// e assado sob demanda, 1:1.
Status load(const std::string& resourceDir);
ImFont* face();

}
