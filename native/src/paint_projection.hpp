// Pick the exact triangles that were submitted in the most recent paint view.
// Using reciprocal W here keeps brush placement correct in an oblique view.
#pragma once
#include "paint.hpp"
#include <limits>
#include <optional>

namespace shipyard {

// The preview must meet the cloth at every vertex along a folded hem.
inline constexpr int flagStrips=16, jibDivisions=10, sailColumns=8, sailRows=5;

struct PaintHit {
    int x=-1, y=-1, surface=-1;
    float scale=1, fx=0, fy=0;
};

struct ClothPoint {
    float x,y,invW,u,v;
};

struct PaintProjection {
    struct Triangle { ClothPoint a,b,c; int surface; bool flag; };
    std::vector<Triangle> triangles;

    // Transform handles can extend past a hem. Continue the selected cloth's
    // closest triangle there. Brush hits still stop at the edge.
    std::optional<ClothPoint> project(float u,float v,bool flag,int sail) const {
        return map<true>(u,v,flag,sail);
    }
    std::optional<ClothPoint> unproject(float x,float y,bool flag,int sail) const {
        return map<false>(x,y,flag,sail);
    }

    // Once a shape or selection has started, a single pointer event can
    // overshoot the hem. Clip its endpoint in the same UV space as the ink.
    // An in-bounds miss is occluded by another sheet and stays blocked.
    PaintHit dragEdge(float x,float y,bool flag,int density,int sail,int surface) const {
        if (surface<0 || (!flag && surface!=sail)) return {};
        const auto point=unproject(x,y,flag,sail);
        if (!point) return {};
        float u=point->u,v=point->v;
        if (!flag && sail==sea::jibIndex && u>v) u=v=.5f*u+.5f*v;
        else if (u>=0 && u<=1 && v>=0 && v<=1) return {};
        const int cols=sea::paintColumns*density,rows=(flag ? 36 : 64)*density;
        const float col=std::clamp(u,0.f,1.f)*cols,row=std::clamp(v,0.f,1.f)*rows;
        return {std::min(int(col),cols-1),std::min(int(row),rows-1),surface,1.f,
                std::clamp(col-.5f,0.f,float(cols-1)),std::clamp(row-.5f,0.f,float(rows-1))};
    }

    PaintHit hit(float x,float y,bool flag,int density=1,int sail=0) const {
        PaintHit result;
        if (!std::isfinite(x) || !std::isfinite(y)) return result;
        float nearest=0;
        for (const auto& [a,b,c,surface,isFlag] : triangles) {
            const float det=(b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y);
            if (std::abs(det)<0.00001f) continue;
            const float l=((b.y-c.y)*(x-c.x)+(c.x-b.x)*(y-c.y))/det;
            const float m=((c.y-a.y)*(x-c.x)+(a.x-c.x)*(y-c.y))/det;
            const float n=1-l-m;
            if (l<-0.00001f || m<-0.00001f || n<-0.00001f) continue;
            const float w=l*a.invW+m*b.invW+n*c.invW;
            if (!(w>nearest) || !std::isfinite(w)) continue;
            nearest=w;
            result={};
            // Every nearer piece of cloth blocks the brush, even when its
            // mast is outside the current edit target.
            if (isFlag!=flag || (!isFlag && surface!=sail)) continue;
            const float u=(l*a.u*a.invW+m*b.u*b.invW+n*c.u*c.invW)/w;
            const float v=(l*a.v*a.invW+m*b.v*b.invW+n*c.v*c.invW)/w;
            if (!std::isfinite(u) || !std::isfinite(v)) continue;
            const int rows=(flag ? 36 : 64)*density, cols=sea::paintColumns*density;
            result.fx=std::clamp(u*cols-0.5f,0.f,float(cols-1));
            result.fy=std::clamp(v*rows-0.5f,0.f,float(rows-1));
            result.x=std::clamp(int(u*cols),0,cols-1);
            result.y=std::clamp(int(v*rows),0,rows-1);
            result.surface=surface;
            const float texels=std::abs((b.u-a.u)*(c.v-a.v)-(b.v-a.v)*(c.u-a.u))*cols*rows;
            result.scale=std::sqrt(std::abs(det)/std::max(texels,1.0f));
        }
        return result;
    }

private:
    struct Point {
        double x,y;
        Point operator-(Point b) const { return {x-b.x,y-b.y}; }
        double squared() const { return x*x+y*y; }
        double cross(Point b) const { return x*b.y-y*b.x; }
        double edgeDistance2(Point a,Point b) const {
            const auto edge=b-a,offset=*this-a;
            const double t=std::clamp((offset.x*edge.x+offset.y*edge.y)/edge.squared(),0.,1.);
            return Point{offset.x-t*edge.x,offset.y-t*edge.y}.squared();
        }
    };
    struct Chart {
        Point a,b,c;
        double area() const { return (b-a).cross(c-a); }
        bool valid(double minimum) const {
            const double size=std::max({(b-a).squared(),(c-a).squared(),(b-c).squared()});
            const double det=area();
            return std::isfinite(det) && std::abs(det)>std::max(minimum,1e-6*size);
        }
    };

    template<bool toScreen>
    std::optional<ClothPoint> map(float x,float y,bool flag,int sail) const {
        if (!std::isfinite(x) || !std::isfinite(y)) return {};
        std::optional<ClothPoint> result;
        double nearest=std::numeric_limits<double>::infinity();
        const Point p{x,y};
        for (const auto& [a,b,c,surface,isFlag] : triangles) {
            if (flag!=isFlag || (!flag && surface!=sail)) continue;
            if (!(a.invW>0 && b.invW>0 && c.invW>0) ||
                !std::isfinite(a.invW) || !std::isfinite(b.invW) || !std::isfinite(c.invW)) continue;
            const Chart uv{{a.u,a.v},{b.u,b.v},{c.u,c.v}};
            const Chart screen{{a.x,a.y},{b.x,b.y},{c.x,c.y}};
            if (!screen.valid(1e-5) || !uv.valid(1e-12)) continue;
            const auto& from=toScreen ? uv : screen;
            const auto& to=toScreen ? screen : uv;
            const double det=from.area();
            const double l=(from.b-p).cross(from.c-p)/det;
            const double m=(from.c-p).cross(from.a-p)/det;
            const double n=1-l-m;
            double distance=0;
            if (std::min({l,m,n}) < -1e-8) {
                if (nearest==0) continue;
                distance=std::min({p.edgeDistance2(from.a,from.b),p.edgeDistance2(from.b,from.c),
                                   p.edgeDistance2(from.c,from.a)});
                if (distance>nearest) continue;
            }

            // Screen barycentrics use reciprocal W. Material barycentrics
            // use W to undo that division. Reject crossings of the eye plane.
            const double wa=toScreen ? l/a.invW : l*a.invW;
            const double wb=toScreen ? m/b.invW : m*b.invW;
            const double wc=toScreen ? n/c.invW : n*c.invW;
            const double sum=wa+wb+wc;
            if (sum<=1e-7*(std::abs(wa)+std::abs(wb)+std::abs(wc))) continue;
            const double depth=toScreen ? 1/sum : sum;
            if (distance==nearest && result && depth<=result->invW) continue;
            const double tx=(wa*to.a.x+wb*to.b.x+wc*to.c.x)/sum;
            const double ty=(wa*to.a.y+wb*to.b.y+wc*to.c.y)/sum;
            if (std::max({std::abs(tx),std::abs(ty),depth})>std::numeric_limits<float>::max() ||
                float(depth)<=0) continue;
            nearest=distance;
            result=toScreen ? ClothPoint{float(tx),float(ty),float(depth),x,y}
                            : ClothPoint{x,y,float(depth),float(tx),float(ty)};
        }
        return result;
    }
};

} // namespace shipyard
