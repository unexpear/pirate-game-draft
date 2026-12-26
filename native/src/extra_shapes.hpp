// Drag shapes in cloth texels. Each integral coordinate is a pixel centre.
#pragma once
#include "paint_tools.hpp"

namespace shipyard {

enum class ShapeKind { Rounded, Triangle, Polygon, Star, Arrow };
struct ShapeSettings {
    ShapeKind kind=ShapeKind::Rounded;
    int sides=5;
    bool operator==(const ShapeSettings&) const=default;
};

namespace shapeDetail {
struct Point { float x,y; };
struct Polygon {
    std::array<Point,24> points{};
    int count=0;

    // Fit the tips to the drag rectangle. Equal scales retain the regular
    // shape, including the different width and height of an odd-sided figure.
    void radial(const ShapeSettings& settings,float cx,float cy,float w,float h,bool regular) {
        const bool star=settings.kind==ShapeKind::Star;
        const int sides=settings.kind==ShapeKind::Triangle ? 3 : std::clamp(settings.sides,3,12);
        const float inner=.55f*std::cos(std::numbers::pi_v<float>/sides);
        count=star ? sides*2 : sides;
        float right=0,bottom=0;
        for (int i=0;i<count;++i) {
            const double a=2*std::numbers::pi*i/count;
            const float r=star && i%2 ? inner : 1;
            points[i]={r*float(std::sin(a)),-r*float(std::cos(a))};
            right=std::max(right,points[i].x);
            bottom=std::max(bottom,points[i].y);
        }
        float sx=w/right,sy=2*h/(1+bottom);
        if (regular) sx=sy=std::min(sx,sy);
        for (int i=0;i<count;++i) {
            auto& p=points[i];
            p={cx+p.x*sx,cy+(p.y+(1-bottom)*.5f)*sy};
        }
    }

    void arrow(int x0,int y0,int x1,int y1) {
        const float dx=float(x1-x0),dy=float(y1-y0);
        const float length=std::hypot(dx,dy);
        const float u=dx/length,v=dy/length;
        const float neck=length*.63f,shaft=std::max(.5f,length*.08f),head=std::max(1.f,length*.21f);
        auto vertex=[&](float along,float across) {
            points[count++]={x0+u*along-v*across,y0+v*along+u*across};
        };
        vertex(-.5f,-shaft);
        vertex(neck,-shaft);
        vertex(neck,-head);
        vertex(length+.5f,0);
        vertex(neck,head);
        vertex(neck,shaft);
        vertex(-.5f,shaft);
    }

    // A horizontal ray determines inside/outside for concave shapes too.
    // Only pixels near an edge need a precise distance to that segment.
    int scan(int y,int left,int right,float band,std::vector<float>& distances,
             std::array<float,24>& crossings) const {
        std::fill(distances.begin()+left,distances.begin()+right+1,band*band);
        int n=0;
        for (int i=0,j=count-1;i<count;j=i++) {
            const auto a=points[j],b=points[i];
            if (y<std::min(a.y,b.y)-band || y>std::max(a.y,b.y)+band) continue;
            const float dx=b.x-a.x,dy=b.y-a.y;
            if ((a.y>y)!=(b.y>y)) crossings[n++]=a.x+(y-a.y)*dx/dy;
            const float norm=dx*dx+dy*dy;
            if (norm==0) continue;
            const int first=std::max(left,int(std::ceil(std::min(a.x,b.x)-band)));
            const int last=std::min(right,int(std::floor(std::max(a.x,b.x)+band)));
            for (int x=first;x<=last;++x) {
                const float t=std::clamp(((x-a.x)*dx+(y-a.y)*dy)/norm,0.f,1.f);
                const float u=x-a.x-t*dx,v=y-a.y-t*dy;
                distances[x]=std::min(distances[x],u*u+v*v);
            }
        }
        std::sort(crossings.begin(),crossings.begin()+n);
        return n;
    }
};
} // namespace shapeDetail

// Redraw over the pre-drag snapshot, including on a change of Shift state.
inline void drawShape(std::vector<uint32_t>& pixels,const std::vector<uint32_t>& base,
                      int width,int height,const ShapeSettings& settings,
                      int x0,int y0,int x1,int y1,int diameter,uint32_t ink,
                      bool filled,bool mirror,int opacity,bool pixel,bool shift) {
    if (width<=0 || height<=0 || size_t(width)*height!=base.size() ||
        std::min(x0,x1)<0 || std::max(x0,x1)>=width || std::min(y0,y1)<0 || std::max(y0,y1)>=height)
        return;
    pixels=base;
    if (opacity<=0 || (ink>>24)==255) return;
    const bool arrow=settings.kind==ShapeKind::Arrow;
    if (shift) constrainShape(arrow ? Brush::Line : Brush::Box,x0,y0,x1,y1,height,width);
    int left=std::min(x0,x1),right=std::max(x0,x1),top=std::min(y0,y1),bottom=std::max(y0,y1);
    const float cx=(x0+x1)*.5f,cy=(y0+y1)*.5f;
    const float w=(right-left+1)*.5f,h=(bottom-top+1)*.5f;
    const float corner=.36f*std::min(w,h);
    const float stroke=float(std::clamp(diameter,1,std::max(width,height)));
    const float strength=std::min(opacity,100)/100.f;
    shapeDetail::Polygon path;
    if (arrow && (x0!=x1 || y0!=y1)) {
        path.arrow(x0,y0,x1,y1);
        for (int i=0;i<path.count;++i) {
            const auto p=path.points[i];
            left=std::max(0,std::min(left,int(std::floor(p.x))));
            right=std::min(width-1,std::max(right,int(std::ceil(p.x))));
            top=std::max(0,std::min(top,int(std::floor(p.y))));
            bottom=std::min(height-1,std::max(bottom,int(std::ceil(p.y))));
        }
    } else if (!arrow && settings.kind!=ShapeKind::Rounded && (x0!=x1 || y0!=y1)) {
        path.radial(settings,cx,cy,w,h,shift);
    }
    std::vector<float> distances(width),coverage(width);
    std::array<float,24> crossings;
    for (int y=top;y<=bottom;++y) {
        const int n=path.count ? path.scan(y,left,right,filled ? .5f : stroke+.5f,distances,crossings) : 0;
        int edge=0;
        std::fill(coverage.begin(),coverage.end(),0);
        for (int x=left;x<=right;++x) {
            float d;
            if (path.count) {
                while (edge<n && crossings[edge]<=x) ++edge;
                d=std::sqrt(distances[x])*(edge%2 ? 1.f : -1.f);
            } else {
                const float u=std::abs(x-cx)-w+corner,v=std::abs(y-cy)-h+corner;
                d=corner-(u>0 && v>0 ? std::sqrt(u*u+v*v) : std::max(u,v));
            }
            if (!filled) d=std::min(d,stroke-d);
            const float alpha=pixel ? float(d>=0) : std::clamp(d+.5f,0.f,1.f);
            coverage[x]=std::max(coverage[x],alpha);
            if (mirror) coverage[width-1-x]=std::max(coverage[width-1-x],alpha);
        }
        // Mirrored strokes can overlap. Deposit just the stronger sample.
        for (int x=0;x<width;++x) if (coverage[x]>0) {
            const size_t at=size_t(y)*width+x;
            pixels[at]=overDye(base[at],ink,coverage[x]*strength);
        }
    }
}
} // namespace shipyard
