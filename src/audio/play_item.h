#pragma once

#include "audio/player.h"
#include "core/types.h"

#include <string>

namespace radiolog {

// A chave do Player e o metadataFile: recording_id falta nos ilegiveis e se
// repete em copias.
PlayItem playItem(const RecordingSummary& item, const std::string& folder);

}
