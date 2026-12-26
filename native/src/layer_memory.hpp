#pragma once
#include "selection.hpp"
#include <memory>
#include <unordered_map>

namespace shipyard {

// A layer retains its own region and clone point. The clipboard remains
// shared across the entire paint session and the view belongs to the cloth.
struct LayerMemory {
    std::pair<int,int> source{-1,-1};
    Selection selection;

    bool empty() const {
        return source==std::pair{-1,-1} && !selection.active() &&
               !selection.transparent && selection.clipboard.empty();
    }
    size_t pixelCost() const { return selection.pixelCost(); }
    std::string encode(int width,int height,bool jib) const;
    bool decode(std::string_view bytes,int width,int height,bool jib);
};

using LayerMemories=std::unordered_map<uint64_t,std::shared_ptr<const LayerMemory>>;

} // namespace shipyard
