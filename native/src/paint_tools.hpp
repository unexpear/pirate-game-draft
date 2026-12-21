// Raster tools shared by the regular and enlarged painting surfaces.
#pragma once
#include "paint.hpp"
#include "brush_presets.hpp"
#include "cloth_art.hpp"
#include <span>

namespace shipyard {

using Pattern=sea::Stencil;
using sea::PaintStyle;

// Keep the anchor fixed. A snapped diagonal or square that reaches a hem
// must stop on both axes together, even on the shorter flag canvas.
inline void constrainShape(Brush tool,int x0,int y0,int& x,int& y,int rows,int columns=sea::paintColumns) {
    const int w=std::abs(x-x0),h=std::abs(y-y0);
    if (tool==Brush::Line) {
        constexpr float diagonal=0.41421356f; // tan(22.5 degrees)
        if (h<=diagonal*w) { y=y0; return; }
        if (w<=diagonal*h) { x=x0; return; }
    }
    const bool left=x<x0 || (x==x0 && x0>=columns/2);
    const bool up=y<y0 || (y==y0 && y0>=rows/2);
    const int size=std::min({std::max(w,h),left ? x0 : columns-1-x0,up ? y0 : rows-1-y0});
    x=x0+(left ? -size : size);
    y=y0+(up ? -size : size);
}

template<int Rows>
sea::Painting<Rows> stencil(Pattern pattern,PaintStyle style=PaintStyle::Ink,bool thumbnail=false) {
    sea::Painting<Rows> result;
    // Render toolbox tiles at their display resolution. Their finish
    // matches the selected medium even when the swatch itself is tiny.
    result.style=thumbnail ? PaintStyle::Pixel : style;
    if (pattern==Pattern::Plain) {
        result.solid(sea::bareCloth);
        result.stencilId=pattern;
        return result;
    }
    if (pattern==Pattern::Original && Rows==36) {
        result.solid(0x0b4146);
        return result;
    }
    auto& rgb=result.edit();
    if (style!=PaintStyle::Pixel || pattern>=Pattern::Cross) {
        constexpr Motif designs[]={Motif::Compass,Motif::Skull,Motif::Sunset,Motif::Cross,
                                   Motif::Compass,Motif::Kraken,Motif::Wave,Motif::Rose};
        static_assert(std::size(designs)==size_t(Pattern::Rose)+1);
        const auto motif=designs[int(pattern)];
        drawMotif(rgb,result.width(),result.height(),motif,style);
        result.stencilId=pattern;
        return result;
    }
    // An editable raster version of the starting compass and plain pennant.
    constexpr int w=sea::paintColumns;
    constexpr int scale=Rows==64 ? 4 : 2;
    constexpr std::array<std::string_view,12> skull{
        "   ######   ","  ########  "," ########## "," ########## ",
        " ##  ##  ## "," #    #   # "," ##  ##  ## "," ####  #### ",
        "  ###  ###  ","    ####    ","   # ## #   ","   # ## #   "
    };
    for (int y=0; y<Rows; ++y) for (int x=0; x<w; ++x) {
        auto& c=rgb[y*w+x];
        const int dx=std::abs(2*x+1-w), dy=std::abs(2*y+1-Rows);
        switch (pattern) {
        case Pattern::Original: {
            const int r2=dx*dx+dy*dy;
            if (Rows!=64 || (dy>=55 && dy<=61) || (r2>=25*25 && r2<=29*29) ||
                std::max(dx,dy)+3*std::min(dx,dy)<=46) c=0x0b4146;
            break;
        }
        case Pattern::Skull: {
            const int sx=x-(w-12*scale)/2, sy=y-(Rows-12*scale)/2;
            c=0x171724;
            if (std::abs(dy*w-dx*Rows)<=4*w) c=0xb7253e;
            if (sx>=0 && sy>=0 && sx<12*scale && sy<12*scale) {
                const auto row=skull[sy/scale];
                if (row[sx/scale]=='#') c=0xfff3d7;
                else if (dx<9*scale) c=0x171724;
            }
            break;
        }
        case Pattern::Sunset: {
            constexpr uint32_t sky[]={0x231b46,0x46276b,0x802e65,0xb53653,0xe95741,0xfc9143};
            c=sky[std::min(5,y*10/Rows)];
            if (dx*dx+(2*y-Rows)*(2*y-Rows)<Rows*Rows/4) c=0xffda77;
            if (y>=Rows*3/5) {
                c=(y%5<2 ? 0x13587a:0x192f58);
                if (dx<((Rows-y)/2+y%7)*2 && y%4==1) c=0xffad58;
            }
            break;
        }
        default: break;
        }
    }
    result.stencilId=pattern;
    return result;
}

// Generating the original artwork is independent of the camera and folds.
template<int Rows>
const sea::Painting<Rows>& picture(const sea::Painting<Rows>& cloth) {
    if (cloth.painted()) return cloth;
    static std::array<sea::Painting<Rows>,4> originals,blanks;
    const bool plain=cloth.stencilId==Pattern::Plain;
    auto& art=(plain ? blanks : originals)[int(cloth.style)];
    if (!art.painted()) art=stencil<Rows>(plain ? Pattern::Plain : Pattern::Original,cloth.style);
    return art;
}

// Filter in premultiplied space. Transparent pixels contribute area but
// no pigment, so reducing a pale line over a clear layer preserves its hue.
struct DyeAverage {
    uint64_t red=0,green=0,blue=0,alpha=0;
    uint32_t area=0;
    void add(uint32_t color,uint32_t weight=1) {
        area+=weight;
        const uint64_t a=(255-(color>>24))*weight;
        alpha+=a;
        red+=((color>>16)&255)*a;
        green+=((color>>8)&255)*a;
        blue+=(color&255)*a;
    }
    uint32_t result() const {
        const auto opacity=area ? uint32_t((alpha+area/2)/area) : 0;
        if (!opacity) return sea::clearDye;
        return ((255-opacity)<<24)|(uint32_t((red+alpha/2)/alpha)<<16)|
               (uint32_t((green+alpha/2)/alpha)<<8)|uint32_t((blue+alpha/2)/alpha);
    }
};

template<int Rows>
void changeStyle(sea::Painting<Rows>& cloth,PaintStyle style) {
    if (cloth.style==style) return;
    if (!cloth.painted()) { cloth.style=style; return; }
    auto preset=cloth.stencilId;
    if (cloth.style==PaintStyle::Pixel && preset==Pattern::Original) {
        // ST4 has no stencil metadata. Only recut exact stock artwork.
        for (auto candidate : {Pattern::Skull,Pattern::Sunset,Pattern::Cross,Pattern::Original}) {
            if (cloth.pixels()!=stencil<Rows>(candidate,PaintStyle::Pixel).pixels()) continue;
            if (candidate==Pattern::Original) { cloth={}; cloth.style=style; return; }
            preset=candidate;
            break;
        }
    }
    if (preset!=Pattern::Original) {
        cloth=stencil<Rows>(preset,style);
        return;
    }
    if (cloth.scale()==sea::paintScale(style)) { cloth.style=style; return; }
    // Preserve hand-drawn marks. Pixel art scales by whole squares. Average
    // every source pixel on reduction so narrow lines are still represented.
    auto old=cloth;
    cloth.style=style;
    auto& dst=cloth.edit();
    const auto& src=old.pixels();
    const int step=std::max(1,old.scale()/cloth.scale());
    for (int y=0;y<cloth.height();++y) for (int x=0;x<cloth.width();++x) {
        const int start=(y*old.scale()/cloth.scale())*old.width()+x*old.scale()/cloth.scale();
        if (step==1) { dst[y*cloth.width()+x]=src[start]; continue; }
        DyeAverage sample;
        for (int j=0;j<step;++j) for (int i=0;i<step;++i)
            sample.add(src[start+j*old.width()+i]);
        dst[y*cloth.width()+x]=sample.result();
    }
}

// A shape is redrawn over the pre-drag image on every move. Freehand strokes
// instead join successive mouse samples so quick movements leave no gaps.
template<int Rows>
void paintStroke(sea::Painting<Rows>& cloth, Brush tool, int x0,int y0,int x1,int y1,
                 int radius, uint32_t ink, bool mirror, bool filled, int preset=0, int opacity=100,
                 std::span<const uint32_t> under={}) {
    const int w=cloth.width(), h=cloth.height();
    auto inside=[=](int x,int y) {return x>=0 && y>=0 && x<w && y<h;};
    if (!inside(x0,y0) || !inside(x1,y1) || tool==Brush::Pick || opacity<=0 ||
        (tool!=Brush::Erase && (ink>>24)==255)) return;
    if (!cloth.painted()) cloth=picture(cloth);
    auto& cells=cloth.edit();
    radius=tool==Brush::Pencil ? 0 : std::clamp(radius,0,7);
    const auto alpha=std::clamp(opacity,0,100)/100.f;
    // One coat per drag, including wide overlapping dabs and mirrored
    // centre lines. Textured tips accumulate pigment according to grain.
    const bool oneCoat=(alpha<1 || (ink>>24)!=0) && (tool!=Brush::Paint || preset==0) && tool!=Brush::Fill;
    std::vector<uint32_t> base;
    if (oneCoat && under.size()!=cells.size()) {
        base=cells;
        under=base;
    }
    auto put=[&](int x,int y,float coverage=1.f) {
        if (!inside(x,y)) return;
        auto blend=[&](int at) {
            auto& pixel=cells[at];
            const auto prior=oneCoat ? under[at] : pixel;
            pixel=tool==Brush::Erase ? eraseDye(prior,alpha*coverage) : overDye(prior,ink,alpha*coverage);
        };
        blend(y*w+x);
        if (mirror) blend(y*w+w-1-x);
    };

    if (tool==Brush::Fill) {
        // The first fill may change a region to the exact old color of
        // the reflected target. Keep the second pass out of that region.
        std::vector<uint8_t> visited(mirror ? w*h : 0);
        auto flood=[&](int sx) {
            const uint32_t old=cells[y1*w+sx];
            const auto dye=overDye(old,ink,alpha);
            if (old==dye) return;
            std::vector<int> queue(w*h);
            int tail=0;
            auto visit=[&](int x,int y) {
                if (!inside(x,y) || cells[y*w+x]!=old || (mirror && visited[y*w+x])) return;
                if (mirror) visited[y*w+x]=1;
                cells[y*w+x]=dye;
                queue[tail++]=y*w+x;
            };
            visit(sx,y1);
            for (int i=0; i<tail; ++i) {
                const int x=queue[i]%w,y=queue[i]/w;
                visit(x+1,y); visit(x-1,y); visit(x,y+1); visit(x,y-1);
            }
        };
        flood(x1);
        if (mirror && !visited[y1*w+w-1-x1]) flood(w-1-x1);
        return;
    }
    if (tool==Brush::Box || tool==Brush::Oval) {
        if (x0>x1) std::swap(x0,x1);
        if (y0>y1) std::swap(y0,y1);
        const int width=2*radius+1;
        for (int y=y0; y<=y1; ++y) for (int x=x0; x<=x1; ++x) {
            auto within=[&](int inset) {
                const int64_t a=x1-x0+1-2*inset,b=y1-y0+1-2*inset;
                const int dx=2*x-x0-x1,dy=2*y-y0-y1;
                if (a<=0 || b<=0) return false;
                if (tool==Brush::Box) return std::abs(dx)<a && std::abs(dy)<b;
                return dx*dx*b*b+dy*dy*a*a<=a*a*b*b;
            };
            if (within(0) && (filled || !within(width))) put(x,y);
        }
        return;
    }
    const int steps=std::max({1,std::abs(x1-x0),std::abs(y1-y0)});
    for (int i=(x0==x1 && y0==y1)?steps:0; i<=steps; ++i) {
        const int cx=x0+int(std::round((x1-x0)*i/double(steps)));
        const int cy=y0+int(std::round((y1-y0)*i/double(steps)));
        if (tool==Brush::Paint && preset>0 && preset<int(std::size(brushTips))) {
            brushDab(brushTips[preset],radius,cx,cy,put);
            continue;
        }
        for (int dx=-radius; dx<=radius; ++dx) for (int dy=-radius; dy<=radius; ++dy)
            if (dx*dx+dy*dy<=radius*radius+radius/2) put(cx+dx,cy+dy);
    }
}

} // namespace shipyard
