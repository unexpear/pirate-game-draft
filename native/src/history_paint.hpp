#pragma once
#include "layer_memory.hpp"
#include "paint.hpp"

namespace shipyard {

// Current paint followed by the undo and redo snapshots in caller order.
// The draft owns that ordering. This codec preserves shared pixel storage
// and editor selections without changing the standalone plan format.
// Supply the editor's layer memories to retain identities across the whole
// history, including layers that exist only on the undo or redo branch.
std::string encodeHistoryPaint(const std::vector<const sea::Paint*>& frames,
                               const LayerMemories* memories=nullptr);
bool decodeHistoryPaint(std::string_view bytes,const std::vector<sea::Paint*>& frames,
                        LayerMemories* memories=nullptr);

} // namespace shipyard
