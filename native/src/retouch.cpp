#include "retouch.hpp"
#include "brush_presets.hpp"

#include <limits>

namespace shipyard {
namespace {
// Interpolate coverage and premultiplied colour together. Sampling across
// clear texels must neither expose their hidden RGB nor darken coloured edges.
uint32_t mix(uint32_t a,uint32_t b,int weight) {
    if (a==b || !weight) return a;
    if (weight==256) return b;
    const auto left=(255-(a>>24))*(256-weight),right=(255-(b>>24))*weight;
    const auto sum=left+right,opacity=(sum+128)/256;
    if (!opacity) return sea::clearDye;
    uint32_t color=(255-opacity)<<24;
    for (int shift:{0,8,16}) {
        const auto value=left*((a>>shift)&255)+right*((b>>shift)&255);
        color|=((value+sum/2)/sum)<<shift;
    }
    return color;
}
} // namespace

void RetouchStroke::setSource(int x,int y) {
    end();
    anchorX=x;
    anchorY=y;
}

void RetouchStroke::end() {
    firstX=lastX=firstY=lastY=w=h=0;
    base.clear();
    filtered.clear();
    coverage.clear();
    tip.clear();
    pending.clear();
}

void RetouchStroke::reset() {
    setSource(-1,-1);
}

bool RetouchStroke::begin(std::vector<uint32_t>& pixels,int width,int height,RetouchKind tool,
                          int x,int y,int diameter,int opacity,bool pixel,bool mirror,bool jib) {
    end();
    if (width<=0 || height<=0 || width>std::numeric_limits<int>::max()/height ||
        width>std::numeric_limits<int>::max()/2 || height>std::numeric_limits<int>::max()/2 ||
        size_t(width)*height!=pixels.size() || diameter<=0 || opacity<=0) return false;
    w=width;
    h=height;
    kind=tool;
    triangular=jib;
    mirrored=mirror;
    if (!inside(x,y) || (kind==RetouchKind::Clone && !inside(anchorX,anchorY))) {
        end();
        return false;
    }
    firstX=lastX=x;
    firstY=lastY=y;
    if (kind!=RetouchKind::Smudge) {
        base=pixels;
        coverage.assign(base.size(),0);
        if (kind!=RetouchKind::Clone) filtered.resize(base.size());
    }

    // Precompute the footprint once per stroke. Use the same stepped disc
    // as the Pixel brush, or feather the outer edge on higher resolutions.
    diameter=std::min(diameter,120);
    spacing=pixel ? 1 : std::max(1,diameter/24);
    const int extent=diameter/2;
    const float radius=diameter*.5f;
    const float feather=std::max(1.f,radius*(kind==RetouchKind::Clone ? .18f : .65f));
    const float strength=std::min(opacity,100)*.01f;
    for (int j=-extent;j<=extent;++j) for (int i=-extent;i<=extent;++i) {
        const int d2=i*i+j*j;
        float amount=1;
        if (pixel) {
            if (d2>extent*extent+extent/2) continue;
        } else {
            const float t=std::clamp((radius+.5f-std::sqrt(float(d2)))/feather,0.f,1.f);
            amount=t*t*(3-2*t);
        }
        // Leave a little of the colour under the nib so a smudge keeps
        // picking up new pigment as it travels.
        if (kind==RetouchKind::Smudge) amount*=.9f;
        const int weight=int(std::round(256*amount*strength));
        if (weight) tip.push_back({i,j,weight});
    }
    return kind!=RetouchKind::Smudge && dab(pixels,x,y);
}

// A separable five-tap Gaussian sampled only where the stroke touches.
// Renormalize at the cloth boundary, including the diagonal of the jib.
uint32_t RetouchStroke::filter(int x,int y) const {
    constexpr int kernel[]{1,4,6,4,1};
    const auto original=base[y*w+x];
    int mass=0,alpha=0;
    int channels[3]{};
    for (int j=-2;j<=2;++j) for (int i=-2;i<=2;++i) {
        if (!inside(x+i,y+j)) continue;
        const auto pixel=base[(y+j)*w+x+i];
        const int weight=kernel[i+2]*kernel[j+2],a=(255-int(pixel>>24))*weight;
        mass+=weight;
        alpha+=a;
        for (int c=0;c<3;++c) channels[c]+=a*int((pixel>>(8*c))&255);
    }
    // Unsharp masking changes pigment only. It leaves layer opacity intact.
    const bool sharpen=kind==RetouchKind::Sharpen;
    const int opacity=sharpen ? 255-int(original>>24) : (alpha+mass/2)/mass;
    if (!opacity) return sea::clearDye;
    uint32_t result=uint32_t(255-opacity)<<24;
    for (int c=0;c<3;++c) {
        int value=(channels[c]+alpha/2)/alpha;
        if (sharpen) value=std::clamp(2*int((original>>(8*c))&255)-value,0,255);
        result|=uint32_t(value)<<(8*c);
    }
    return result;
}

bool RetouchStroke::dab(std::vector<uint32_t>& pixels,int cx,int cy,bool preview) {
    bool changed=false;
    pending.clear();
    for (const auto& tap:tip) {
        const int x=cx+tap.dx,y=cy+tap.dy;
        auto apply=[&](int dx,bool reflected) {
            if (!inside(dx,y)) return;
            const int at=y*w+dx;
            if (kind==RetouchKind::Smudge) {
                // Where mirrored dabs overlap, use the nearer nib just once.
                if (mirrored) {
                    const int otherDistance=std::abs(w-1-x-cx);
                    if (otherDistance<std::abs(tap.dx) || (otherDistance==std::abs(tap.dx) && reflected)) return;
                }
                const int sx=dx+(reflected ? cx-lastX : lastX-cx),sy=y+lastY-cy;
                if (!inside(sx,sy)) return;
                const auto color=mix(pixels[at],pixels[sy*w+sx],tap.weight);
                if (color!=pixels[at]) pending.push_back({at,color});
                return;
            }
            // Retracing a slow stroke has the same opacity as a fast drag.
            if (coverage[at]>=tap.weight) return;
            uint32_t color;
            if (kind==RetouchKind::Clone) {
                const int sx=x+anchorX-firstX,sy=y+anchorY-firstY;
                if (!inside(sx,sy)) return;
                const int from=sy*w+sx;
                if (from==at) return;
                color=overDye(base[at],base[from],tap.weight/256.f);
            } else {
                if (!coverage[at]) filtered[at]=filter(dx,y);
                color=mix(base[at],filtered[at],tap.weight);
            }
            coverage[at]=uint16_t(tap.weight);
            changed|=pixels[at]!=color;
            pixels[at]=color;
        };
        apply(x,false);
        if (mirrored) apply(w-1-x,true);
    }
    // A smudge picks up one entire dab before depositing it,
    // so results never depend on whether the loops visit left or right first.
    for (auto& change:pending) std::swap(pixels[change.at],change.color);
    changed|=!pending.empty();
    if (!preview) {
        pending.clear();
        lastX=cx;
        lastY=cy;
    }
    return changed;
}

bool RetouchStroke::drag(std::vector<uint32_t>& pixels,int x,int y,bool restart) {
    if (!inside(x,y) || pixels.size()!=size_t(w)*h) return false;
    if (restart) {
        pending.clear();
        lastX=x;
        lastY=y;
        return kind!=RetouchKind::Smudge && dab(pixels,x,y);
    }
    // Large, soft brushes can space dabs by several texels. Show a partial
    // smudge at the pointer, but remove this preview before the next pickup
    // so the amount of colour carried depends on distance, not event rate.
    bool changed=!pending.empty();
    for (const auto& change:pending) pixels[change.at]=change.color;
    pending.clear();
    const int x0=lastX,y0=lastY;
    const int dx=x-x0,dy=y-y0,steps=std::max(std::abs(dx),std::abs(dy));
    for (int i=spacing;i<=steps;i+=spacing)
        changed|=dab(pixels,x0+int(std::round(dx*double(i)/steps)),y0+int(std::round(dy*double(i)/steps)));
    if (steps%spacing) changed|=dab(pixels,x,y,kind==RetouchKind::Smudge);
    return changed;
}
} // namespace shipyard
