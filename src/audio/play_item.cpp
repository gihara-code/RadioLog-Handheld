#include "audio/play_item.h"

#include "core/fs_util.h"

namespace radiolog {

PlayItem playItem(const RecordingSummary& item, const std::string& folder) {
    return { item.metadataFile, joinPath(folder, item.audioFile), item.durationS };
}

}
