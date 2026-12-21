// The painter keeps the original ink in texture coordinates (s,t). Clip it
// against the hem in cloth coordinates (u,v) before projecting onto the view.
#pragma once
#include "layer_transform.hpp"
#include "paint_projection.hpp"

namespace shipyard {

struct OverhangVertex { float u,v,s,t; };

namespace overhang {
// Clipping a convex quad by four tile edges and one jib diagonal can add
// at most five vertices. Keep the intermediate polygons on the stack.
struct Polygon {
    std::array<OverhangVertex,9> points{};
    int size=0;

    Polygon clip(auto distance) const {
        Polygon result;
        if (size<3) return result;
        auto a=points[size-1];
        float da=distance(a);
        for (int i=0;i<size;++i) {
            const auto b=points[i];
            const float db=distance(b);
            if ((da<0 && db>0) || (da>0 && db<0)) {
                const float f=da/(da-db);
                result.points[result.size++]={std::lerp(a.u,b.u,f),std::lerp(a.v,b.v,f),
                                              std::lerp(a.s,b.s,f),std::lerp(a.t,b.t,f)};
            }
            if (db>=0) result.points[result.size++]=b;
            a=b;
            da=db;
        }
        return result;
    }
};

// Split exactly at the hem and the folds along it. Limit subdivisions in
// the distance so a large layer far outside the view stays inexpensive.
inline void intervals(float lo,float hi,int steps,auto visit) {
    auto span=[&](float a,float b) {
        if (a>=b) return;
        const int n=std::clamp(int(std::ceil((b-a)*8)),1,6);
        for (int i=0;i<n;++i) visit(std::lerp(a,b,float(i)/n),std::lerp(a,b,float(i+1)/n),true);
    };
    span(lo,std::min(hi,0.f));
    for (int i=0;i<steps;++i) {
        const float a=float(i)/steps,b=float(i+1)/steps;
        if (lo<b && hi>a) visit(a,b,false);
    }
    span(std::max(1.f,lo),hi);
}
} // namespace overhang

inline void layerOverhang(const LayerTransform& edit,int width,int height,bool jib,auto emit) {
    using Vertex=OverhangVertex;
    overhang::Polygon layer;
    for (auto [s,t]:std::array<LayerPoint,4>{{{0,0},{1,0},{1,1},{0,1}}}) {
        const auto p=edit.point(2*s-1,2*t-1);
        layer.points[layer.size++]={p.x/width,p.y/height,s,t};
    }
    const auto bounds=[&](auto coord) {
        return std::minmax_element(layer.points.begin(),layer.points.begin()+layer.size,
            [&](Vertex a,Vertex b){return a.*coord < b.*coord;});
    };
    const auto [left,right]=bounds(&Vertex::u);
    const auto [top,bottom]=bounds(&Vertex::v);
    const int columns=jib ? jibDivisions : width!=height ? flagStrips : sailColumns;
    overhang::intervals(top->v,bottom->v,jib ? jibDivisions : sailRows,[&](float y0,float y1,bool outsideY) {
        auto row=layer.clip([&](Vertex p){return p.v-y0;}).clip([&](Vertex p){return y1-p.v;});
        if (row.size<3) return;
        overhang::intervals(left->u,right->u,columns,[&](float x0,float x1,bool outsideX) {
            const bool inside=!outsideX && !outsideY;
            if (inside && (!jib || x1<=y0)) return;
            auto tile=row.clip([&](Vertex p){return p.u-x0;}).clip([&](Vertex p){return x1-p.u;});
            if (inside && x0<y1) tile=tile.clip([](Vertex p){return p.u-p.v;});
            if (tile.size>=3) emit(tile);
        });
    });
}
} // namespace shipyard
