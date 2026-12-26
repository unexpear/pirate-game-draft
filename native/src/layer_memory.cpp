#include "layer_memory.hpp"

namespace shipyard {
namespace {
constexpr std::string_view signature="LM1";

bool validSource(std::pair<int,int> source,int width,int height,bool jib) {
    const auto [x,y]=source;
    return (x==-1 && y==-1) || (x>=0 && x<width && y>=0 && y<height && (!jib || x<=y));
}
} // namespace

std::string LayerMemory::encode(int width,int height,bool jib) const {
    if (empty() || !selection.clipboard.empty() || !validSource(source,width,height,jib)) return {};
    auto bytes=selection.encodeState(width,height,jib);
    if (bytes.empty()) return {};
    // Store each coordinate plus one as a little-endian word. A pair of
    // zeroes means no clone source, leaving (0,0) available for sampling.
    std::string header{signature};
    for (int n:{source.first+1,source.second+1}) {
        header+=char(n&255);
        header+=char(n>>8);
    }
    bytes.insert(0,header);
    return bytes;
}

bool LayerMemory::decode(std::string_view bytes,int width,int height,bool jib) {
    if (!bytes.starts_with(signature) || bytes.size()<signature.size()+4) return false;
    bytes.remove_prefix(signature.size());
    auto coordinate=[&](size_t i) {
        return (uint8_t(bytes[i]) | (uint8_t(bytes[i+1])<<8))-1;
    };
    LayerMemory next;
    next.source={coordinate(0),coordinate(2)};
    if (!validSource(next.source,width,height,jib) ||
        !next.selection.decodeState(bytes.substr(4),width,height,jib) ||
        !next.selection.clipboard.empty() || next.empty()) return false;
    *this=std::move(next);
    return true;
}

} // namespace shipyard
