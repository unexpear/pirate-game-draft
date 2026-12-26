// Repeated previews sample the captured layer, never the previous preview.
#pragma once

#include "paint.hpp"
#include <variant>

namespace shipyard {

struct LayerBox {
    static constexpr float minExtent=1.f/8192;
    // Centre in texel coordinates, extents and clockwise rotation in radians.
    // Texel (i,j) is centred at (i+0.5,j+0.5).
    float x=0,y=0,w=0,h=0,angle=0;
    bool operator==(const LayerBox&) const=default;
};

// Axis-aligned bounds of painted texels on the current canvas.
template<int Rows> LayerBox inkBounds(const sea::Painting<Rows>& image,bool jib=false);

struct LayerRaster {
    int width=0,height=0; // Full captured canvas, before cropping.
    LayerBox bounds;      // Zero width and height indicate an empty layer.

    template<int Rows> void capture(const sea::Painting<Rows>& source);
    template<int Rows> void render(sea::Painting<Rows>& destination,const LayerBox& box) const;

    // Borrow the tight crop without flattening or copying the source.
    struct View { const uint32_t* pixels=nullptr; int stride=0; };
    View sourceView() const;

    template<int Rows> bool update(const sea::Painting<Rows>& before,const sea::Painting<Rows>& after,LayerBox& box);
    bool operator==(const LayerRaster& other) const;

    // Painting shares immutable storage until a tool writes to a copy.
    std::variant<sea::Painting<64>,sea::Painting<36>> original;
    // When more paint is added beyond the original rectangle, this
    // tightly packed image replaces the input pixels. Bounds stay in
    // the original coordinate system, even across the origin.
    std::shared_ptr<const std::vector<uint32_t>> expanded;
};

struct LayerPlacement {
    LayerRaster source;
    LayerBox box;
    bool operator==(const LayerPlacement&) const=default;
};

} // namespace shipyard
