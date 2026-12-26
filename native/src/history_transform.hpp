#pragma once
#include "layer_transform.hpp"

namespace shipyard {

// A history frame owns the artwork and the cloth selection. This token
// stores only the controls needed to continue or cancel its transform.
std::string encodeHistoryTransform(const LayerTransform& edit);
bool decodeHistoryTransform(std::string_view bytes,const sea::Paint& paint,bool flag,int sail,
                            LayerTransform& edit);

} // namespace shipyard
