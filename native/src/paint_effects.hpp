#pragma once
#include "selection.hpp"

namespace shipyard {

enum class GradientKind { Linear, Radial, Reflected };

// Apply a per-pixel edit only to the visible part of the active layer.
// A neutral edit should keep a rescalable stencil and leave undo alone.
template<int Rows,typename Operation>
void editRegion(sea::Painting<Rows>& cloth,const Selection& area,bool jib,Operation map) {
    const auto before=cloth;
    if (!cloth.painted()) cloth=picture(cloth);
    auto& pixels=cloth.edit();
    const int w=cloth.width();
    for (int y=0;y<cloth.height();++y) for (int x=0;x<(jib ? y+1 : w);++x)
        if (!area.active() || area.contains(x,y)) pixels[y*w+x]=map(pixels[y*w+x]);
    if (pixels==picture(before).pixels()) cloth=before;
}

struct Gradient {
    GradientKind kind=GradientKind::Linear;
    bool fade=false;
    bool operator==(const Gradient&) const=default;

    // The unclipped drag defines the endpoints, even when it starts
    // outside a selection. Resample the original on each mouse move.
    void draw(std::vector<uint32_t>& pixels,const std::vector<uint32_t>& base,
              int w,int h,int x0,int y0,int x1,int y1,uint32_t ink,uint32_t second,int opacity) const {
        if (w<=0 || h<=0 || size_t(w)*h!=base.size()) return;
        pixels=base;
        const float dx=float(x1-x0),dy=float(y1-y0);
        const float square=dx*dx+dy*dy;
        if (!square) return;
        const float alpha=.01f*std::clamp(opacity,0,100);
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            const float u=float(x-x0),v=float(y-y0);
            float t=(u*dx+v*dy)/square;
            if (kind==GradientKind::Radial) t=std::sqrt((u*u+v*v)/square);
            else if (kind==GradientKind::Reflected) t=std::abs(t);
            t=std::clamp(t,0.f,1.f);
            uint32_t color=ink;
            if (!fade) {
                color=0;
                for (int shift:{0,8,16}) {
                    const float a=float((ink>>shift)&255),b=float((second>>shift)&255);
                    color|=uint32_t(a+(b-a)*t+.5f)<<shift;
                }
            }
            pixels[y*w+x]=overDye(base[y*w+x],color,fade ? alpha*(1-t) : alpha);
        }
    }
};

struct ColorAdjust {
    int hue=0,saturation=0,brightness=0,contrast=0;
    bool grayscale=false,invert=false;
    bool operator==(const ColorAdjust&) const=default;

    // Hue is measured in degrees. Work in straight RGB and preserve
    // transparency, including the invisible ink along antialiased edges.
    uint32_t map(uint32_t pixel) const {
        if ((pixel>>24)==255) return pixel;
        float r=float((pixel>>16)&255),g=float((pixel>>8)&255),b=float(pixel&255);
        if (grayscale) r=g=b=.2126f*r+.7152f*g+.0722f*b;
        else if (hue || saturation) {
            const float hi=std::max({r,g,b}),lo=std::min({r,g,b}),chroma=hi-lo;
            if (chroma>0) {
                float sector=r==hi ? (g-b)/chroma : g==hi ? 2+(b-r)/chroma : 4+(r-g)/chroma;
                sector=std::fmod(sector+hue/60.f+6,6.f);
                const float range=std::clamp(chroma*(1+saturation*.01f),0.f,hi);
                auto channel=[&](float offset) {
                    const float k=std::fmod(sector+offset,6.f);
                    return hi-range*std::clamp(std::min(k,4-k),0.f,1.f);
                };
                r=channel(5); g=channel(3); b=channel(1);
            }
        }
        const float gain=contrast<0 ? (100+contrast)*.01f : 100.f/std::max(1,100-contrast);
        auto finish=[&](float c) {
            c=std::clamp((c-127.5f)*gain+127.5f+brightness*2.55f,0.f,255.f);
            return uint32_t((invert ? 255-c : c)+.5f);
        };
        return (pixel&0xff000000u)|(finish(r)<<16)|(finish(g)<<8)|finish(b);
    }

    template<int Rows> void apply(sea::Painting<Rows>& cloth,const Selection& area,bool jib) const {
        if (*this==ColorAdjust{}) return;
        editRegion(cloth,area,jib,[this](uint32_t p){return map(p);});
    }
};

// Brush engines can work in their native coordinates. Clip their result
// before committing the visible changes to any retained off-hem source.
template<int Rows>
void restrictPaint(sea::Painting<Rows>& after,const sea::Painting<Rows>& before,const Selection& area,bool jib) {
    if (!after.painted() || after==before) return;
    const int w=after.width(),h=after.height();
    const auto& original=picture(before).pixels();
    if (original.size()!=size_t(w*h)) return;
    if (area.active() || jib) {
        auto& pixels=after.edit();
        for (int y=0;y<h;++y) for (int x=0;x<w;++x)
            if ((jib && x>y) || (area.active() && !area.contains(x,y)))
                pixels[y*w+x]=original[y*w+x];
    }
    // In particular a click outside the mask must not consume an undo
    // step or lose the link to a rescalable stencil.
    if (after.pixels()==original) after=before;
}

} // namespace shipyard
