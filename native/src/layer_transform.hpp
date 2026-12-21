// Geometry lives in continuous cloth texels. Only the UI projects handles
// into screen space, so folding the sail or moving the camera keeps the edit.
#pragma once
#include "layer_raster.hpp"
#include <numbers>

namespace shipyard {
struct LayerPoint {
    float x=0,y=0;
    LayerPoint operator+(LayerPoint p) const { return {x+p.x,y+p.y}; }
    LayerPoint operator-(LayerPoint p) const { return {x-p.x,y-p.y}; }
    LayerPoint turn(float angle) const {
        const float c=std::cos(angle),s=std::sin(angle);
        return {c*x-s*y,s*x+c*y};
    }
};

struct LayerBounds {
    void include(const LayerBox& b) {
        if (b.w<=0 || b.h<=0) return;
        const float c=std::abs(std::cos(b.angle)),s=std::abs(std::sin(b.angle));
        const float dx=(b.w*c+b.h*s)*.5f,dy=(b.w*s+b.h*c)*.5f;
        left=std::min(left,b.x-dx);
        right=std::max(right,b.x+dx);
        top=std::min(top,b.y-dy);
        bottom=std::max(bottom,b.y+dy);
    }
    LayerBox box() const {
        if (right<=left || bottom<=top) return {};
        return {(left+right)*.5f,(top+bottom)*.5f,right-left,bottom-top};
    }
private:
    float left=INFINITY,top=INFINITY,right=-INFINITY,bottom=-INFINITY;
};

struct LayerGrip {
    int x=0,y=0; // -1 and +1 for opposite edges, both zero for a move.
    bool rotate=false;
    bool corner() const {return x && y;}
    bool operator==(const LayerGrip&) const=default;
};

struct LayerTransform {
    static constexpr float pi=std::numbers::pi_v<float>;
    LayerRaster source;
    LayerBox initial,box;
    bool locked=true,dragging=false;
    LayerGrip grip;
    LayerPoint press;
    LayerBox start;
    struct Member {
        int index;
        LayerRaster source;
        LayerBox original;
    };
    std::vector<Member> members;
    bool together() const {return !members.empty();}

    bool active() const {return initial.w>0 && initial.h>0;}
    void begin(const LayerRaster& raster,LayerBox placed) {
        members.clear();
        source=raster;
        box=initial=placed;
        dragging=false;
    }
    template<int Rows> void open(const sea::Layer<Rows>& layer) {
        members.clear();
        if (layer.placement) begin(layer.placement->source,layer.placement->box);
        else {
            source.capture(layer.image);
            box=initial=source.bounds;
            dragging=false;
        }
    }
    template<int Rows> void openSelection(const sea::LayerStack<Rows>& stack) {
        *this={};
        if (!stack.canTransform()) return;
        if (stack.count()==1) {
            open(stack.selected());
            return;
        }
        LayerBounds bounds;
        const auto bits=stack.mask();
        for (int i=0;i<int(stack.layers.size());++i) {
            const auto& layer=stack.layers[i];
            if (!(bits&(1u<<i)) || stack.locked(i)) continue;
            LayerTransform item;
            item.open(layer);
            if (!item.active()) continue;
            bounds.include(item.box);
            members.push_back({i,std::move(item.source),item.box});
        }
        initial=box=members.size()==1 ? members.front().original : bounds.box();
    }
    // A uniform scale and a rotation about one shared pivot keep even
    // previously rotated members representable by their own layer boxes.
    LayerBox memberBox(const Member& item) const {
        auto b=item.original;
        if (box==initial) return b;
        const float scale=box.w/initial.w,turnBy=box.angle-initial.angle;
        const auto p=LayerPoint{b.x-initial.x,b.y-initial.y}.turn(turnBy);
        b.x=box.x+p.x*scale;
        b.y=box.y+p.y*scale;
        b.w*=scale;
        b.h*=scale;
        if (turnBy) b.angle=std::remainder(b.angle+turnBy,2*pi);
        return b;
    }
    template<int Rows> bool visible(const sea::LayerStack<Rows>& stack) const {
        if (!together()) return stack.editable();
        for (const auto& item:members) {
            const int i=item.index;
            if (stack.visible(i) && stack.layers[i].opacity && !stack.locked(i)) return true;
        }
        return false;
    }
    template<int Rows> void place(sea::LayerStack<Rows>& stack) const {
        if (!together()) {
            if (!stack.locked(stack.active)) stack.selected().place(source,box);
            return;
        }
        for (const auto& item:members) {
            if (!stack.locked(item.index)) stack.layers[item.index].place(item.source,memberBox(item));
        }
    }
    // Restore exact source registration on the original cloth. Different
    // aspect ratios use the destination centre at the same pixel density.
    void original(float width,float height) {
        const float density=width/source.width;
        const auto& b=source.bounds;
        box={b.x*density,b.y*density,b.w*density,b.h*density,0};
        if (source.height*density!=height) center(width,height,false,false);
    }
    LayerPoint point(float x,float y) const {
        return LayerPoint{box.x,box.y}+LayerPoint{box.w*x*.5f,box.h*y*.5f}.turn(box.angle);
    }
    bool contains(LayerPoint p) const {
        const auto d=(p-LayerPoint{box.x,box.y}).turn(-box.angle);
        return std::abs(d.x)<=box.w*.5f && std::abs(d.y)<=box.h*.5f;
    }
    void turn(float radians) {box.angle=std::remainder(radians,2*pi);}
    LayerPoint extent() const {
        const float c=std::abs(std::cos(box.angle)),s=std::abs(std::sin(box.angle));
        return {box.w*c+box.h*s,box.w*s+box.h*c};
    }
    void center(float width,float height,bool jib,bool fit) {
        auto [w,h]=extent();
        if (fit) {
            const float scale=jib ? width/(w+h) : std::min(width/w,height/h);
            box.w*=scale;
            box.h*=scale;
            w*=scale;
            h*=scale;
        }
        if (jib && w+h>width+.001f) {
            box.x=width/3;
            box.y=height*2/3;
        } else if (jib) {
            const float gap=std::max(0.f,width-w-h)/(2+std::sqrt(2.f));
            box.x=w/2+gap;
            box.y=height-h/2-gap;
        } else {
            box.x=width/2;
            box.y=height/2;
        }
        // A half-pixel translation would soften odd-sized artwork.
        if (box.angle==0 && box.w==std::round(box.w) && box.h==std::round(box.h)) {
            box.x=std::round(box.x-box.w/2)+box.w/2;
            box.y=std::round(box.y-box.h/2)+box.h/2;
        }
    }
    void recover(float width,float height,bool jib) {
        center(width,height,jib,false);
        if (clipped(width,height,jib)) center(width,height,jib,true);
    }
    bool clipped(float width,float height,bool jib) const {
        for (int i:{-1,1}) for (int j:{-1,1}) {
            const auto p=point(float(i),float(j));
            if (p.x<-.001f || p.x>width+.001f || p.y<-.001f || p.y>height+.001f ||
                (jib && p.x>p.y+.001f)) return true;
        }
        return false;
    }
    void grab(LayerGrip handle,LayerPoint p) {
        grip=handle;
        dragging=true;
        press=p;
        start=box;
    }
    // Calculate every event from the start of this drag. The opposite
    // edge (or corner) stays fixed even on an already rotated layer.
    void drag(LayerPoint p,bool shift,float limit) {
        if (!dragging || !std::isfinite(p.x) || !std::isfinite(p.y)) return;
        box=start;
        if (p.x==press.x && p.y==press.y) return;
        if (grip.rotate) {
            auto angle=[&](LayerPoint a){return std::atan2(a.y-start.y,a.x-start.x);};
            float next=start.angle+angle(p)-angle(press);
            if (shift) next=std::round(next/(pi/12))*(pi/12);
            turn(next);
        } else if (!grip.x && !grip.y) {
            auto delta=p-press;
            if (shift) (std::abs(delta.x)>std::abs(delta.y) ? delta.y : delta.x)=0;
            box.x=std::clamp(start.x+std::round(delta.x),-limit,limit);
            box.y=std::clamp(start.y+std::round(delta.y),-limit,limit);
        } else {
            const auto d=(p-press).turn(-start.angle);
            const float dw=d.x*grip.x,dh=d.y*grip.y;
            if (grip.corner() && (together() || locked!=shift)) {
                const float scale=1+(dw*start.w+dh*start.h)/(start.w*start.w+start.h*start.h);
                const float factor=std::clamp(scale,1/std::max(start.w,start.h),limit/std::max(start.w,start.h));
                box.w=start.w*factor;
                box.h=start.h*factor;
            } else {
                if (grip.x) box.w=std::clamp(start.w+dw,1.f,limit);
                if (grip.y) box.h=std::clamp(start.h+dh,1.f,limit);
            }
            const auto shiftBy=LayerPoint{(box.w-start.w)*grip.x*.5f,(box.h-start.h)*grip.y*.5f}.turn(start.angle);
            box.x+=shiftBy.x;
            box.y+=shiftBy.y;
        }
    }
};
} // namespace shipyard
