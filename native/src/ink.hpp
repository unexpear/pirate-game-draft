// Continuous cloth painting. All coordinates are in dye texture space,
// with integral positions at the centres of texels.
#pragma once

#include "brush_presets.hpp"
#include "paint.hpp"

#include <span>

namespace shipyard {
namespace brushMath {

inline float unit(float v) { return std::clamp(v,0.f,1.f); }
inline float ease(float t) { t=unit(t); return t*t*(3-2*t); }

// Stable grain in cloth space. Consecutive segments must see the same
// surface, including after the cloth has been taken off the mast.
inline float grain(int x,int y) {
    uint32_t h=uint32_t(x)*0x8da6b343u+uint32_t(y)*0xd8163841u+0xcb1ab31fu;
    h=(h^(h>>16))*0x7feb352du;
    h=(h^(h>>15))*0x846ca68bu;
    return float((h^(h>>16))>>8)/16777216.f;
}

inline float mottling(float x,float y) {
    const int ix=int(std::floor(x)), iy=int(std::floor(y));
    const float u=ease(x-ix), v=ease(y-iy);
    return std::lerp(std::lerp(grain(ix,iy),grain(ix+1,iy),u),
                     std::lerp(grain(ix,iy+1),grain(ix+1,iy+1),u),v);
}

// Signed distance (positive inside) from a point to an elliptical dab.
// Divide by the local gradient to keep the antialiasing one pixel wide,
// even on the long edges of a very thin calligraphy nib.
inline float ellipse(float x,float y,float a,float b) {
    if (a==b) return a-std::sqrt(x*x+y*y);
    const float u=x/a, v=y/b;
    const float r=std::sqrt(u*u+v*v);
    const float dx=u/a, dy=v/b;
    const float gradient=std::sqrt(dx*dx+dy*dy);
    const float d=gradient>0 ? (1-r)*r/gradient : std::min(a,b);
    return std::min({d,a-std::abs(x),b-std::abs(y)});
}

// One continuous sweep of the nib between pointer events. Project onto
// the segment in the nib's own scaled coordinates to handle angled tips.
struct Sweep {
    float a,b,c,s,dx,dy,weight;
    Sweep(float radius,float vx,float vy,const BrushTip& tip) {
        a=radius;
        b=std::max(0.5f,a/tip.ratio);
        const float angle=tip.ratio==1 ? 0 : tip.degrees*std::numbers::pi_v<float>/180;
        c=std::cos(angle);
        s=std::sin(angle);
        dx=vx*c+vy*s;
        dy=vy*c-vx*s;
        const float norm=dx*dx/(a*a)+dy*dy/(b*b);
        weight=norm>0 ? 1/norm : 0;
    }
    float distance(float x,float y) const {
        const float u=x*c+y*s, v=y*c-x*s;
        const float t=unit((u*dx/(a*a)+v*dy/(b*b))*weight);
        return ellipse(u-dx*t,v-dy*t,a,b);
    }
};

// Follow the direction of travel with individual fibres. The bare gaps
// persist for long runs while clumped pigment breaks up at shorter scales.
inline float fibres(float across,float along,float size) {
    const float lane=across/(0.85f+0.026f*size);
    const float tuft=mottling(lane*.34f,along*.019f);
    const float hair=mottling(lane+0.38f*tuft,along*.04f);
    return ease(1.65f*hair+.82f*tuft-.53f);
}

} // namespace brushMath

struct InkStroke {
    // Snapshot the cloth once per drag. Pigment is always composited
    // against this image to avoid darker knots at slow mouse speeds.
    void start(std::span<const uint32_t> original,int width,int height) {
        w=width;
        h=height;
        base.assign(original.begin(),original.end());
        coverage.assign(base.size(),0.f);
    }

    // Pass the previous sample and the new sample for a freehand stroke.
    // For a shape, pass the fixed anchor and current pointer instead.
    void line(std::vector<uint32_t>& rgb,sea::PaintStyle style,Brush tool,
              float x0,float y0,float x1,float y1,float diameter,uint32_t color,
              bool mirror,bool filled,int preset,int opacity) {
        using namespace brushMath;
        if (w<=0 || h<=0 || size_t(w)*h!=rgb.size() || base.size()!=rgb.size() ||
            !std::isfinite(x0+y0+x1+y1+diameter) || tool==Brush::Fill || tool==Brush::Pick ||
            x0<0 || x0>=w || y0<0 || y0>=h || x1<0 || x1>=w || y1<0 || y1>=h) return;
        const bool area=tool==Brush::Box || tool==Brush::Oval;
        if (area || tool==Brush::Line) {
            rgb=base;
            std::fill(coverage.begin(),coverage.end(),0.f);
        }
        if (opacity<=0) return;
        if (tool==Brush::Pencil) diameter=1;
        if (tool!=Brush::Paint || preset<0 || preset>=int(std::size(brushTips))) preset=0;
        const auto& tip=brushTips[preset];
        const float radius=std::clamp(diameter*.5f,.5f,float(std::max(w,h)));
        const bool wash=style==sea::PaintStyle::Wash && tool!=Brush::Erase;
        const bool bristle=style==sea::PaintStyle::Bristle && tool!=Brush::Erase;
        const bool dry=bristle || preset==3;
        const float vx=x1-x0, vy=y1-y0;
        const float length=std::hypot(vx,vy);
        const float tx=area || length==0 ? 1 : vx/length, ty=area || length==0 ? 0 : vy/length;
        const float cx=(x0+x1)*.5f, cy=(y0+y1)*.5f;
        const float a=(std::abs(vx)+1)*.5f, b=(std::abs(vy)+1)*.5f;
        const float bleed=wash ? std::min(3.f,radius*.17f) : 0;
        const float spread=radius*(.34f*tip.scatter+.6f*tip.variation);
        const float pad=(area ? 0 : radius)+spread+bleed+1;
        const int left=int(std::max(0.f,std::min(x0,x1)-pad));
        const int right=int(std::min(float(w-1),std::max(x0,x1)+pad));
        const int top=int(std::max(0.f,std::min(y0,y1)-pad));
        const int bottom=int(std::min(float(h-1),std::max(y0,y1)+pad));
        const Sweep nib(radius,vx,vy,tip);
        const float strength=unit(opacity*.01f);
        for (int y=top; y<=bottom; ++y) for (int x=left; x<=right; ++x) {
            float d;
            if (area) {
                d=tool==Brush::Box ? std::min(a-std::abs(x-cx),b-std::abs(y-cy)) :
                                     ellipse(x-cx,y-cy,a,b);
                if (!filled) d=std::min(d,2*radius-d);
            } else d=nib.distance(x-x0,y-y0);
            if (d<=-.5f-spread-bleed) continue;
            float dye=tip.opacity;
            const float noise=grain(x,y);
            if (preset==4) {
                // An irregular wet edge with lobes of varying radius.
                const float scale=1/std::max(3.f,radius*.86f);
                d+=spread*(2*mottling(x*scale,y*scale)-1);
            } else if (tip.scatter>=1) {
                // Charcoal, chalk and spray have progressively sparser
                // particles over a wider footprint than a solid brush.
                const float falloff=unit((d+spread)/(radius+spread));
                // At the finest sizes a single particle may be the whole
                // footprint. Keep its centre so a tap always leaves a mark.
                const bool fine=radius<=2 && d>=radius-.71f;
                if (preset==8) {
                    if (!fine && noise>.38f*falloff) continue;
                    dye=.45f+.55f*grain(x+17,y);
                } else {
                    const float density=preset==5 ? .92f : .68f;
                    if (!fine && noise>density*(.35f+falloff)) continue;
                    dye*=2*falloff*(.35f+.9f*mottling(x*.24f,y*.24f));
                }
                if (fine) dye=std::max(dye,.5f);
                d+=spread;
            } else if (tip.hardness<1 && !dry) {
                const float feather=std::max(.5f,(1-tip.hardness)*nib.b);
                dye*=ease((d+.5f)/feather);
            }
            if (dry) {
                const float u=tx*(y-y0)-ty*(x-x0);
                const float fibresHere=fibres(u,tx*x+ty*y,bristle ? radius : .42f*radius);
                d-=std::min(.42f*radius,6.f)*(1-fibresHere);
                dye*=(.06f+.94f*fibresHere)*(.79f+.21f*noise);
                if (bristle && preset==3) dye*=.4f+.6f*noise;
            }
            float depth=0;
            if (wash) {
                // Granulation in the body and a darker drying rim. Track
                // penetration through the edge, not peak opacity, so the
                // rim disappears when another segment runs through it.
                const float pool=mottling(x*.0625f,y*.0625f);
                const float bloom=mottling(x*.27f,y*.27f);
                d+=bleed*(.9f*pool+.7f*bloom+.4f*noise-1);
                const float wet=ease((d+.5f+bleed*.35f)/(1+bleed*.7f));
                const float rim=1-ease((d-.7f)/(1+bleed*1.4f));
                dye*=wet*(.34f+.25f*pool+.12f*bloom+.10f*noise+.28f*rim);
                depth=d+bleed+1;
            } else {
                dye*=unit(d+.5f);
                depth=dye;
            }
            if (dye<=0) continue;
            auto deposit=[&](int at) {
                if (depth<=coverage[at]) return;
                coverage[at]=depth;
                const float alpha=unit(dye)*strength;
                rgb[at]=tool==Brush::Erase ? eraseDye(base[at],alpha) : overDye(base[at],color,alpha);
            };
            deposit(y*w+x);
            if (mirror) deposit(y*w+(w-1-x));
        }
    }

private:
    int w=0,h=0;
    std::vector<uint32_t> base;
    std::vector<float> coverage;
};

} // namespace shipyard
