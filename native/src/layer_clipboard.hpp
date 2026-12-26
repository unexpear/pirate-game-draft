// Keep the source at its original resolution through repeated pastes and
// handle drags. A layer clipboard contains no references to the source ship.
#pragma once
#include "layer_transform.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace shipyard {
struct CopiedLayer {
    LayerRaster raster;
    std::string name;
    int opacity=100;
    bool visible=true;
    bool locked=false;
    int group=0;
    LayerBox placement;

    template<int Rows>
    void capture(const sea::Layer<Rows>& layer) {
        LayerTransform edit;
        edit.open(layer);
        raster=std::move(edit.source);
        placement=edit.box;
        name=layer.name;
        opacity=layer.opacity;
        visible=layer.visible;
        locked=layer.locked;
        group=layer.group;
    }
};

// Keep the active copy directly accessible for single-layer transforms.
struct LayerClipboard : CopiedLayer {
    // A completely clear layer is still a valid copy with its own settings.
    bool ready() const { return raster.width>0 && raster.height>0; }
    int count() const { return ready() ? 1+int(others.size()) : 0; }

    template<int Rows>
    void copy(const sea::LayerStack<Rows>& stack,bool jib=false) {
        capture(stack.selected());
        others.clear();
        const auto mask=stack.mask();
        root=stack.selectedGroup();
        std::array<int,sea::maxLayers+1> direct{};
        for (int i=0;i<int(stack.layers.size());++i) {
            if (!(mask & (1u<<i))) continue;
            ++direct[stack.layers[i].group];
            if (i==stack.active) active=int(others.size());
            else others.emplace_back().capture(stack.layers[i]);
        }
        // An ancestor with just one child has the same layer mask. When
        // copying a folder, stop at the actual selected folder.
        sourceGroups={};
        for (int id=1;id<=sea::maxLayers;++id) {
            if (!stack.containsGroup(root,id)) continue;
            const auto all=stack.members(id);
            if (all && (mask & all)==all) sourceGroups[id]=stack.groups[id];
            // Preserve a partial flat selection without inventing a
            // parent for rows that only belong to its children.
            else if (direct[id]>1) sourceGroups[id].emplace();
        }
        // The native raster may have come from a different cloth or medium.
        clothWidth=stack.current().width();
        clothHeight=stack.current().height();
        fromJib=Rows==64 && jib;
    }

    template<int Rows>
    bool groupsFit(const sea::LayerStack<Rows>& stack) const {
        return groupMap(stack).has_value();
    }

    template<int Rows>
    bool paste(sea::LayerStack<Rows>& stack,bool jib,LayerBox& placed,bool replace=false) const {
        const int n=count();
        if (!n || (replace ? stack.hasLocks() : int(stack.layers.size())+n>sea::maxLayers)) return false;
        const auto mapping=replace ? groupMap(sea::LayerStack<Rows>{}) : groupMap(stack);
        if (!mapping) return false;
        const auto& groups=*mapping;

        // Fit once, even for invisible or off-hem layers. Repositioning
        // individual layers would destroy the spacing between them.
        LayerBounds bounds;
        for (int i=0;i<n;++i) bounds.include(entry(i).placement);
        const auto outer=n==1 ? placement : bounds.box();
        const auto& cloth=stack.current();
        const auto target=fit(outer,float(cloth.width()),float(cloth.height()),Rows==64 && jib);
        const float scale=outer.w>0 ? target.w/outer.w : 1.f;
        const float dx=target.x-outer.x*scale,dy=target.y-outer.y*scale;

        const int first=replace ? 0 : insertionIndex(stack);
        auto next=replace ? sea::LayerStack<Rows>{} : stack;
        if (replace) next.layers.resize(n);
        else next.layers.insert(next.layers.begin()+first,n,sea::Layer<Rows>{});
        for (int id=1;id<=sea::maxLayers;++id) if (groups[id]) {
            auto& folder=next.groups[groups[id]];
            folder=*sourceGroups[id];
            folder.parent=groups[folder.parent];
        }
        for (int i=0;i<n;++i) {
            const auto& item=entry(i);
            auto& layer=next.layers[first+i];
            layer.editorId=sea::nextLayerId();
            layer.image.style=cloth.style;
            layer.name=item.name;
            layer.opacity=item.opacity;
            layer.visible=item.visible;
            layer.locked=item.locked;
            layer.group=groups[item.group];
            auto box=item.placement;
            if (n==1) box=target;
            else if (box.w>0 && box.h>0)
                box={box.x*scale+dx,box.y*scale+dy,box.w*scale,box.h*scale,box.angle};
            layer.place(item.raster,box);
        }
        next.active=first+active;
        next.multi=n==1 ? 0 : uint16_t(((1u<<n)-1)<<first);
        next.focusGroup=groups[root];
        stack=std::move(next);
        placed=target;
        return true;
    }

private:
    std::vector<CopiedLayer> others;
    std::array<std::optional<sea::LayerGroup>,sea::maxLayers+1> sourceGroups;
    int active=0,root=0;
    int clothWidth=0,clothHeight=0;
    bool fromJib=false;

    const CopiedLayer& entry(int i) const {
        if (i==active) return *this;
        return others[i<active ? i : i-1];
    }

    // Reserve all IDs first. A parent may be referenced before any of
    // its children, or may have no layers of its own.
    template<int Rows>
    std::optional<std::array<int,sea::maxLayers+1>> groupMap(const sea::LayerStack<Rows>& stack) const {
        std::array<int,sea::maxLayers+1> ids{};
        int next=1;
        for (int id=1;id<=sea::maxLayers;++id) if (sourceGroups[id]) {
            while (next<=sea::maxLayers && stack.members(next)) ++next;
            if (next>sea::maxLayers) return std::nullopt;
            ids[id]=next++;
        }
        return ids;
    }

    // Even if only one row in a folder is selected, keep the entire
    // destination folder together. Legacy plans may interleave groups.
    template<int Rows>
    static int insertionIndex(const sea::LayerStack<Rows>& stack) {
        auto rows=stack.mask();
        for (int id=1;id<=sea::maxLayers;++id) {
            if (stack.groups[id].parent) continue;
            const auto members=stack.members(id);
            if (rows & members) rows|=members;
        }
        return std::bit_width(rows);
    }

    LayerBox fit(const LayerBox& b,float width,float height,bool jib) const {
        if (b.w<=0 || b.h<=0) return {};
        const float density=width/clothWidth;
        const bool sameCanvas=density*clothHeight==height;
        LayerTransform edit;
        auto& box=edit.box;
        box={b.x*density,b.y*density,b.w*density,b.h*density,b.angle};
        // Keep fine lines legible on Pixel cloth. Enlarge uniformly to
        // one texel of thickness where the length of the line allows it.
        if (count()==1 && density<1 && std::min(box.w,box.h)<1) {
            const float scale=std::min({1/std::min(box.w,box.h),width/box.w,height/box.h});
            box.w=std::max(1.f,box.w*scale);
            box.h=std::max(1.f,box.h*scale);
            if (!box.angle) {
                auto align=[](float p,float size,float extent) {
                    float edge=std::round(p-size/2);
                    if (p>=0 && p<extent) edge=std::clamp(edge,0.f,std::max(0.f,extent-size));
                    return edge+size/2;
                };
                box.x=align(box.x,box.w,width);
                box.y=align(box.y,box.h,height);
            }
        }
        // Matching cuts keep the exact placement, including deliberate
        // overhang. A square and a jib can also share an in-bounds mark.
        if (sameCanvas && (jib==fromJib || !edit.clipped(width,height,jib))) return box;

        // Fit the rotated footprint between the hems. Keep a small margin
        // at the jib diagonal, and never enlarge art just to fill a cloth.
        const auto [w,h]=edit.extent();
        const float fit=jib ? .92f*width/(w+h) : std::min(width/w,height/h);
        box.w*=std::min(fit,1.f);
        box.h*=std::min(fit,1.f);
        edit.center(width,height,jib,false);
        if (count()>1) return box;
        if (width==sea::paintColumns && box.angle && std::max(box.w,box.h)<=1) {
            box.x=std::floor(box.x)+.5f;
            box.y=std::floor(box.y)+.5f;
        } else if (!box.angle && (width==sea::paintColumns || (density==1 && fit>=1))) {
            box.x=std::round(box.x-box.w/2)+box.w/2;
            box.y=std::round(box.y-box.h/2)+box.h/2;
        }
        return box;
    }
};
} // namespace shipyard
