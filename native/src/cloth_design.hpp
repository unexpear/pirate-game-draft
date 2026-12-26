// A reusable folder of artwork. Its library name and destination ship
// are independent of the design itself.
#pragma once
#include "layer_clipboard.hpp"

namespace shipyard {

struct ClothDesign {
    enum class Cut { Sail,Jib,Flag };
    Cut cut=Cut::Sail;
    sea::Paint paint;
    int root=0;

    bool capture(const sea::Paint& art,bool flag,int sail);
    std::string encode() const;
    bool decode(std::string_view bytes);
    LayerClipboard clipboard() const;
};

} // namespace shipyard
