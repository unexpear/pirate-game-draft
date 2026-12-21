#include "layer_raster.hpp"
#include "paint_tools.hpp"

namespace shipyard {
namespace {

constexpr int maxSide=8192, maxArea=4*1024*1024;

bool valid(const LayerBox& box) {
    return box.w>0 && box.h>0 && std::isfinite(box.x) && std::isfinite(box.y) &&
           std::isfinite(box.w) && std::isfinite(box.h) && std::isfinite(box.angle);
}

struct Rotation {
    double c,s;
    explicit Rotation(double angle): c(std::cos(angle)),s(std::sin(angle)) {
        // Keep the forward and inverse mappings exact at quarter turns.
        if (std::min(std::abs(c),std::abs(s))<1e-6) {
            c=std::round(c);
            s=std::round(s);
        }
    }
};

// A transformed pixel is a unit square in the box's local frame. Clip
// that square to the artwork at the four edges, retaining fractional
// coverage even if the centre of the pixel is just outside the image.
double coverage(double x,double y,double halfW,double halfH,double c,double s) {
    const double margin=.5*(std::abs(c)+std::abs(s));
    if (std::abs(x)>=halfW+margin || std::abs(y)>=halfH+margin) return 0;
    if (std::abs(x)<=halfW-margin && std::abs(y)<=halfH-margin) return 1;
    if (c==0 || s==0) {
        const double w=std::min(.5,halfW-x)-std::max(-.5,-halfW-x);
        const double h=std::min(.5,halfH-y)-std::max(-.5,-halfH-y);
        return w*h;
    }
    struct Point { double x,y; };
    const double a=.5*(c+s), b=.5*(c-s);
    // Four clipping planes can introduce at most four more vertices.
    Point poly[8]={{-a,-b},{b,-a},{a,b},{-b,a}}, next[8];
    int count=4;
    auto clip=[&](auto distance) {
        if (!count) return;
        int n=0;
        auto prev=poly[count-1];
        double d=distance(prev);
        for (int i=0;i<count;++i) {
            const auto now=poly[i];
            const double e=distance(now);
            if ((d>=0)!=(e>=0)) {
                const double t=d/(d-e);
                next[n++]={std::lerp(prev.x,now.x,t),std::lerp(prev.y,now.y,t)};
            }
            if (e>=0) next[n++]=now;
            d=e;
            prev=now;
        }
        count=n;
        std::copy_n(next,count,poly);
    };
    clip([&](Point p){return halfW+x+p.x;});
    clip([&](Point p){return halfW-x-p.x;});
    clip([&](Point p){return halfH+y+p.y;});
    clip([&](Point p){return halfH-y-p.y;});
    double twiceArea=0;
    for (int i=0,j=count-1;i<count;j=i++)
        twiceArea+=poly[j].x*poly[i].y-poly[i].x*poly[j].y;
    return std::clamp(.5*twiceArea,0.,1.);
}

// A one-texel footprint gives bilinear interpolation when enlarging
// smooth artwork. Pixel artwork retains its square edges. On reduction,
// integrate every covered texel so fine lines don't vanish.
struct Footprint {
    double lo,hi;
    int first,end;
    Footprint(double centre,double size,int extent,bool smooth) {
        centre=std::clamp(centre,0.,double(extent));
        if (smooth && size<1) {
            centre=std::clamp(centre,.5,extent-.5);
            size=1;
        }
        lo=std::max(0.,centre-size/2);
        hi=std::min(double(extent),centre+size/2);
        first=int(std::floor(lo));
        end=int(std::ceil(hi));
    }
    double weight(int index) const { return std::min(hi,index+1.)-std::max(lo,double(index)); }
};

uint32_t filtered(const uint32_t* input,int stride,const Footprint& u,const Footprint& v,double cover) {
    double red=0,green=0,blue=0,alpha=0;
    for (int row=v.first;row<v.end;++row) {
        const double wy=v.weight(row);
        for (int col=u.first;col<u.end;++col) {
            const uint32_t dye=input[row*stride+col];
            const double a=(255-(dye>>24))*wy*u.weight(col);
            alpha+=a;
            red+=((dye>>16)&255)*a;
            green+=((dye>>8)&255)*a;
            blue+=(dye&255)*a;
        }
    }
    if (alpha<=0) return sea::clearDye;
    // Weight colors by alpha first, then divide out coverage. Hidden RGB
    // in a transparent pixel can never stain an adjoining feathered edge.
    const double area=(u.hi-u.lo)*(v.hi-v.lo);
    const auto opacity=uint32_t(std::round(cover*alpha/area));
    if (!opacity) return sea::clearDye;
    return ((255-opacity)<<24)|(uint32_t(std::round(red/alpha))<<16)|
           (uint32_t(std::round(green/alpha))<<8)|uint32_t(std::round(blue/alpha));
}

} // namespace

// A captured crop is a window into the original canvas. After painting
// beyond its edges the source has its own stride and may start below zero.
LayerRaster::View LayerRaster::sourceView() const {
    const auto& b=bounds;
    if (!valid(b) || b.w>maxSide || b.h>maxSide || b.w*b.h>maxArea ||
        b.w!=std::floor(b.w) || b.h!=std::floor(b.h)) return {};
    if (expanded) {
        if (expanded->size()!=size_t(b.w)*int(b.h)) return {};
        return {expanded->data(),int(b.w)};
    }
    const float x=b.x-b.w*.5f, y=b.y-b.h*.5f;
    return std::visit([&](const auto& layer)->View {
        if (x<0 || y<0 || x+b.w>layer.width() || y+b.h>layer.height() ||
            layer.width()!=width || layer.height()!=height) return {};
        return {picture(layer).pixels().data()+int(y)*width+int(x),width};
    },original);
}

template<int Rows>
LayerBox inkBounds(const sea::Painting<Rows>& source,bool jib) {
    const int width=source.width(),height=source.height();
    int left=width,right=0,top=height,bottom=0;
    const auto& pixels=picture(source).pixels();
    for (int y=0;y<height;++y) {
        const auto* row=pixels.data()+y*width;
        int first=0,end=jib ? std::min(width,y+1) : width;
        while (first<end && (row[first]>>24)==255) ++first;
        if (first==end) continue;
        while ((row[end-1]>>24)==255) --end;
        left=std::min(left,first);
        right=std::max(right,end);
        top=std::min(top,y);
        bottom=y+1;
    }
    if (right<=left) return {};
    return {.5f*(left+right),.5f*(top+bottom),float(right-left),float(bottom-top)};
}

template<int Rows>
void LayerRaster::capture(const sea::Painting<Rows>& source) {
    expanded.reset();
    original=source;
    width=source.width();
    height=source.height();
    bounds=inkBounds(source);
}

template<int Rows>
void LayerRaster::render(sea::Painting<Rows>& destination,const LayerBox& box) const {
    if (!expanded && width && box==bounds) {
        const auto* same=std::get_if<sea::Painting<Rows>>(&original);
        if (same && same->style==destination.style) {
            destination=*same;
            return;
        }
    }
    destination.solid(sea::clearDye);
    const auto [input,stride]=sourceView();
    if (!input || !valid(box)) return;
    const int w=destination.width(), h=destination.height();
    const double hw=.5*box.w, hh=.5*box.h;
    const auto [c,s]=Rotation(box.angle);
    const double rx=std::abs(c)*hw+std::abs(s)*hh, ry=std::abs(c)*hh+std::abs(s)*hw;
    const int left=int(std::clamp(std::floor(box.x-rx),0.,double(w)));
    const int right=int(std::clamp(std::ceil(box.x+rx),0.,double(w)));
    const int top=int(std::clamp(std::floor(box.y-ry),0.,double(h)));
    const int bottom=int(std::clamp(std::ceil(box.y+ry),0.,double(h)));
    if (left==right || top==bottom) return;
    const double du=double(bounds.w)/box.w, dv=double(bounds.h)/box.h;
    const bool nearest=destination.style==PaintStyle::Pixel;
    const bool smooth=std::visit([](const auto& layer){return layer.style!=PaintStyle::Pixel;},original);
    auto& dst=destination.edit();
    // Moves are snapped to whole texels. Copy clipped runs directly to
    // keep even a full canvas responsive during a drag.
    const double x0=box.x-hw, y0=box.y-hh;
    if (c==1 && s==0 && du==1 && dv==1 && x0==std::floor(x0) && y0==std::floor(y0)) {
        for (int y=top;y<bottom;++y)
            std::copy_n(input+(y-int(y0))*stride+(left-int(x0)),right-left,dst.begin()+y*w+left);
        return;
    }
    for (int y=top;y<bottom;++y) for (int x=left;x<right;++x) {
        // Inverse transform avoids gaps and always samples the snapshot.
        const double dx=x+.5-box.x, dy=y+.5-box.y;
        const double px=c*dx+s*dy, py=c*dy-s*dx;
        const double u=(px+hw)*du, v=(py+hh)*dv;
        if (nearest) {
            if (u>=0 && v>=0 && u<bounds.w && v<bounds.h)
                dst[y*w+x]=input[int(v)*stride+int(u)];
            continue;
        }
        const double area=coverage(px,py,hw,hh,c,s);
        if (area>0) dst[y*w+x]=filtered(input,stride,Footprint(u,du,int(bounds.w),smooth),
                                       Footprint(v,dv,int(bounds.h),smooth),area);
    }
}

template<int Rows>
bool LayerRaster::update(const sea::Painting<Rows>& before,const sea::Painting<Rows>& after,LayerBox& box) {
    if (before.width()!=after.width() || before.height()!=after.height()) return false;
    const auto& old=picture(before).pixels();
    const auto& ink=picture(after).pixels();
    if (old.data()==ink.data() || old==ink) return true;
    const auto [input,stride]=sourceView();
    if (!input || !valid(box)) return false;
    const auto [c,s]=Rotation(box.angle);
    const int w=before.width(),h=before.height(),sw=int(bounds.w),sh=int(bounds.h);
    const double sx=double(box.w)/sw,sy=double(box.h)/sh;
    const double ru=.5*(std::abs(c)+std::abs(s))/sx,rv=.5*(std::abs(c)+std::abs(s))/sy;
    struct Point { double u,v; };
    auto inverse=[&](int x,int y) {
        const double dx=x+.5-box.x,dy=y+.5-box.y;
        return Point{sw*.5+(c*dx+s*dy)/sx,sh*.5+(c*dy-s*dx)/sy};
    };
    auto project=[&](int u,int v) {
        const double dx=(u+.5-sw*.5)*sx,dy=(v+.5-sh*.5)*sy;
        const double x=box.x+c*dx-s*dy,y=box.y+s*dx+c*dy;
        return x>=0 && x<w && y>=0 && y<h ? int(y)*w+int(x) : -1;
    };

    // Work relative to the old top left, not the original canvas origin.
    // A negative minimum means we need new storage above or to the left.
    double u0=sw,v0=sh,u1=0,v1=0;
    for (int at=0;at<w*h;++at) {
        if (old[at]==ink[at]) continue;
        const auto [u,v]=inverse(at%w,at/w);
        // Include all texel centres in the inverse footprint, as well
        // as the nearest texel if the footprint falls between centres.
        u0=std::min({u0,std::ceil(u-ru-.5),std::floor(u)});
        v0=std::min({v0,std::ceil(v-rv-.5),std::floor(v)});
        u1=std::max({u1,std::floor(u+ru-.5)+1,std::floor(u)+1});
        v1=std::max({v1,std::floor(v+rv-.5)+1,std::floor(v)+1});
    }
    const double left=std::min(0.,u0),top=std::min(0.,v0);
    const double widthNeeded=std::max(double(sw),u1)-left;
    const double heightNeeded=std::max(double(sh),v1)-top;
    if (widthNeeded>maxSide || heightNeeded>maxSide || widthNeeded*heightNeeded>maxArea) return false;
    const int nw=int(widthNeeded),nh=int(heightNeeded);
    const double du=left+.5*(nw-sw),dv=top+.5*(nh-sh);
    const LayerBox region{float(bounds.x+du),float(bounds.y+dv),float(nw),float(nh)};
    const LayerBox placed{float(box.x+c*du*sx-s*dv*sy),float(box.y+s*du*sx+c*dv*sy),
                          float(nw*sx),float(nh*sy),box.angle};
    if (!valid(region) || !valid(placed)) return false;

    auto pixels=std::make_shared<std::vector<uint32_t>>(nw*nh,sea::clearDye);
    auto offset=[&](int u,int v){return (v-int(top))*nw+u-int(left);};
    for (int j=0;j<sh;++j)
        std::copy_n(input+j*stride,sw,pixels->begin()+offset(0,j));

    // Sample only changed cloth pixels. This paints every original
    // texel beneath a reduced stroke, leaving clipped and unedited
    // regions bit-identical to the full-resolution source.
    std::vector<uint8_t> represented(w*h);
    for (int v=int(v0);v<int(v1);++v) for (int u=int(u0);u<int(u1);++u) {
        const int at=project(u,v);
        if (at<0 || old[at]==ink[at]) continue;
        (*pixels)[offset(u,v)]=ink[at];
        represented[at]=1;
    }
    // A fine mark on a magnified image may miss every source centre.
    // Use the closest representable texel, favouring a direct hit when
    // several cloth pixels compete. Never overwrite hidden artwork.
    for (int at=0;at<w*h;++at) {
        if (old[at]==ink[at] || represented[at]) continue;
        const auto [u,v]=inverse(at%w,at/w);
        const int i=int(std::floor(u)),j=int(std::floor(v));
        const int centre=project(i,j);
        if (centre>=0 && represented[centre]) continue;
        if (centre<0 && i>=0 && i<sw && j>=0 && j<sh &&
            (input[j*stride+i]>>24)!=255) return false;
        (*pixels)[offset(i,j)]=ink[at];
    }

    // Publish together only after all limits and visibility checks pass.
    expanded=std::move(pixels);
    bounds=region;
    box=placed;
    return true;
}

template LayerBox inkBounds(const sea::Painting<64>&,bool);
template LayerBox inkBounds(const sea::Painting<36>&,bool);
template void LayerRaster::capture(const sea::Painting<64>&);
template void LayerRaster::capture(const sea::Painting<36>&);
template void LayerRaster::render(sea::Painting<64>&,const LayerBox&) const;
template void LayerRaster::render(sea::Painting<36>&,const LayerBox&) const;
template bool LayerRaster::update(const sea::Painting<64>&,const sea::Painting<64>&,LayerBox&);
template bool LayerRaster::update(const sea::Painting<36>&,const sea::Painting<36>&,LayerBox&);

} // namespace shipyard
