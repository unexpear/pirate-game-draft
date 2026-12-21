// Transient move guides in cloth texels. Only the resulting placement
// belongs to the layer, its saved plan and the undo history.
#pragma once
#include "layer_transform.hpp"
#include <optional>

namespace shipyard {

struct LayerAlignment {
    struct Guide {
        float at;
        int layer; // -1 is the cloth
        int edge;  // -1 near edge, 0 center, +1 far edge
    };
    std::optional<Guide> x,y;
    bool diagonal=false;
    LayerPoint center;

    // Other layers stay fixed throughout one grab. Measure the painted
    // part of each one once, including its rotation and the cut of the jib.
    template<int Rows>
    void begin(const LayerTransform& edit,const sea::LayerStack<Rows>& stack,bool triangle) {
        *this={};
        width=float(stack.current().width());
        height=float(stack.current().height());
        jib=triangle;
        auto centered=edit;
        centered.center(width,height,jib,false);
        center={centered.box.x,centered.box.y};
        const auto moving=stack.mask();
        for (int i=0;i<int(stack.layers.size());++i) {
            const auto& layer=stack.layers[i];
            if (((moving&(1u<<i)) && !stack.locked(i)) || !stack.visible(i) || !layer.opacity) continue;
            const auto b=inkBounds(layer.image,jib);
            if (!b.w || (b.w==width && b.h==height)) continue;
            targets.push_back({b,i});
        }
    }

    void drag(LayerTransform& edit,LayerPoint cursor,bool shift,bool snap,LayerPoint tolerance) {
        x.reset();
        y.reset();
        diagonal=false;
        if (!edit.dragging || edit.grip!=LayerGrip{} || !width) return;
        // Recompute from the initial grab, including when Alt is pressed
        // or released at a stationary pointer. Never accumulate corrections.
        edit.drag(cursor,shift,4*width);
        auto& box=edit.box;
        const auto delta=cursor-edit.press;
        const bool lockY=shift && std::abs(delta.x)>std::abs(delta.y);
        const bool lockX=shift && !lockY;
        const bool moving=box.x!=edit.start.x || box.y!=edit.start.y;
        const auto size=edit.extent();
        const bool whole=box.angle==0 && std::round(box.w)==box.w && std::round(box.h)==box.h;
        const bool attract=snap && moving;
        x=align(box.x,size.x,true,whole,attract && !lockX ? tolerance.x : 0);
        y=align(box.y,size.y,false,whole,attract && !lockY ? tolerance.y : 0);
        if (jib && !x && !y)
            alignDiagonal(edit,whole,lockX,lockY,attract ? tolerance : LayerPoint{});
    }

private:
    struct Target { LayerBox bounds; int layer; };
    std::vector<Target> targets;
    float width=0,height=0;
    bool jib=false;

    // Compare centers with centers and either outer edge with either
    // reference edge. Resolve X and Y independently, closest target first.
    std::optional<Guide> align(float& pos,float extent,bool horizontal,bool whole,float radius) const {
        std::optional<Guide> best;
        float destination=pos;
        const float half=extent*.5f;
        auto offer=[&](float at,int layer,int edge,int movingEdge) {
            float target=at-half*movingEdge;
            // Match Center's registration for an odd number of pixels.
            if (whole) target=std::round(target-half)+half;
            const float d=std::abs(target-pos);
            if (d>radius || (best && d>=std::abs(destination-pos))) return;
            best=Guide{at,layer,edge};
            destination=target;
        };
        offer(horizontal ? center.x : center.y,-1,0,0);
        if (!jib || horizontal) offer(0,-1,-1,-1);
        if (!jib || !horizontal) offer(horizontal ? width : height,-1,1,1);
        for (const auto& [b,id]:targets) {
            const float mid=horizontal ? b.x : b.y;
            const float span=horizontal ? b.w : b.h;
            offer(mid,id,0,0);
            for (int edge:{-1,1}) {
                const float at=mid+edge*span*.5f;
                offer(at,id,edge,edge);
                offer(at,id,edge,-edge);
            }
        }
        pos=destination;
        return best;
    }

    // The jib occupies x <= y. Touch the sloping hem with the outermost
    // corner, respecting the locked axis and whole-texel moves.
    void alignDiagonal(LayerTransform& edit,bool whole,bool lockX,bool lockY,LayerPoint radius) {
        LayerPoint corner=edit.point(-1,-1);
        for (int i:{-1,1}) for (int j:{-1,1}) {
            const auto p=edit.point(float(i),float(j));
            if (p.x-p.y>corner.x-corner.y) corner=p;
        }
        const float gap=corner.x-corner.y;
        float dx=lockX ? 0 : lockY ? -gap : -.5f*gap;
        if (whole) dx=std::round(dx);
        const float dy=dx+gap;
        if (corner.x+dx<0 || corner.x+dx>width ||
            std::abs(dx)>radius.x || std::abs(dy)>radius.y) return;
        edit.box.x+=dx;
        edit.box.y+=dy;
        diagonal=true;
    }
};
} // namespace shipyard
