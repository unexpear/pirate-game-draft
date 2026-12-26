// Compact brush tips for cloth with mouse input. The named tips use the
// public-domain (.myb) base values for hardness, opaque, elliptical_dab_ratio,
// elliptical_dab_angle, offset_by_random and radius_by_random from
// https://github.com/mypaint/mypaint-brushes/tree/08da4a48a4b63f2e0f3303942d7c21da8479ea9f/brushes
// MyPaint development team (classic), David Revoy (deevad). CC0-1.0.
// This renderer samples the footprints in cloth pixels. No pressure curves,
// smudge engine, scripts or preview art from MyPaint are distributed.
#pragma once
#include "paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace shipyard {
enum class Brush { Pencil, Paint, Erase, Fill, Pick, Line, Box, Oval, Gradient, Shape, Retouch };
struct BrushTip {
    const char* name;
    float hardness, opacity, ratio, degrees, scatter, variation;
};
inline constexpr BrushTip brushTips[]={
    {"Round",1,1,1,0,0,0},
    {"Calligraphy",.74f,1,5.46f,45.92f,0,0},     // classic/calligraphy
    {"Marker",1,1,10,113.08f,0,0},              // classic/marker_fat
    {"Dry brush",.2f,.8f,1,90,0,.1f},           // classic/dry_brush
    {"Ink blot",.28f,1,1,90,.17f,.63f},         // classic/ink_blot
    {"Charcoal",.2f,.4f,1,90,1.6f,0},           // classic/charcoal
    {"Airbrush",.48f,.52f,1,90,0,0},            // deevad/airbrush
    {"Chalk",.67f,.2f,1,90,2,0},                // deevad/chalk
    {"Spray",.43f,1,1,90,2,.28f}                // deevad/spray
};

// Straight RGB with transparency in the high byte. Work with the actual
// contribution of each coat before converting back to straight RGB. This
// keeps a soft red edge red when drawn on a completely clear layer.
inline uint32_t overDye(uint32_t base,uint32_t color,float opacity) {
    const auto srcT=color>>24,dstT=base>>24;
    if (!(opacity>0) || srcT==255) return base;
    if (opacity>=1 && (srcT==0 || dstT==255)) return color;
    const float source=(255-srcT)*std::min(opacity,1.f);
    const float behind=(255-dstT)*(1-source/255);
    const float total=source+behind;
    const auto alpha=uint32_t(std::round(total));
    if (!alpha) return sea::clearDye;
    uint32_t rgb=(255-alpha)<<24;
    for (int shift : {0,8,16}) {
        const float lo=float((base>>shift)&255),hi=float((color>>shift)&255);
        rgb|=uint32_t(std::round((lo*behind+hi*source)/total))<<shift;
    }
    return rgb;
}

inline uint32_t eraseDye(uint32_t base,float opacity) {
    if (!(opacity>0)) return base;
    if (opacity>=1) return sea::clearDye;
    const auto alpha=uint32_t(std::round((255-(base>>24))*(1-opacity)));
    return alpha ? ((255-alpha)<<24)|(base&0xffffff) : sea::clearDye;
}

// Stamp each crossed pixel once, with deterministic grain so the same
// stroke looks identical on the two halves of a mirrored design.
template<class Plot>
void brushDab(const BrushTip& tip,int radius,int x,int y,Plot plot) {
    const float angle=tip.degrees*std::numbers::pi_v<float>/180;
    const float c=std::cos(angle),s=std::sin(angle);
    uint32_t state=(x+1)*31153u+(y+1)*17389u;
    auto noise=[&]() {
        state=state*1664525u+1013904223u;
        return float(state>>8)*(2.0f/16777216.0f)-1;
    };
    const int dots=tip.scatter>=1 ? 4+radius : 1;
    const float size=radius+.5f;
    for (int j=0;j<dots;++j) {
        const float major=std::max(.7f,size*(1+tip.variation*noise())/(dots>1 ? 3.f : 1.f));
        const float minor=std::max(.75f,major/tip.ratio);
        const int cx=x+int(std::round(noise()*size*tip.scatter*.5f));
        const int cy=y+int(std::round(noise()*size*tip.scatter*.5f));
        const int extent=int(std::ceil(major));
        for (int dx=-extent;dx<=extent;++dx) for (int dy=-extent;dy<=extent;++dy) {
            const float a=(dx*c+dy*s)/major,b=(dy*c-dx*s)/minor;
            const float d=std::sqrt(a*a+b*b);
            if (d>=1) continue;
            const float falloff=d<=tip.hardness ? 1 : (1-d)/(1-tip.hardness);
            plot(cx+dx,cy+dy,falloff*tip.opacity);
        }
    }
}
} // namespace shipyard
