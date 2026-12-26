#include "paint_ui.hpp"
#include "paint_projection.hpp"
#include "layer_overhang.hpp"
#include "imgui_bgfx.h"
#include "ship_mesh.h"
#include <imgui.h>
#include <optional>

namespace shipyard {
namespace {
constexpr ImU32 gold=IM_COL32(255,206,116,255), dark=IM_COL32(7,27,35,255);
constexpr ImU32 mint=IM_COL32(104,246,212,255);
constexpr ImU32 rose=IM_COL32(255,154,204,255);
constexpr float degrees=180.f/LayerTransform::pi;
ImU32 guideColor(int layer) {return layer<0 ? mint : rose;}

float distance(ImVec2 a,ImVec2 b) {return std::hypot(a.x-b.x,a.y-b.y);}

// Sample the same cloth projection for input and drawing. Input uses the
// frame under the pointer. Drawing waits for this frame's camera and eyes.
struct Handles {
    const PaintTools& tools;
    int width,height;
    struct Marker { LayerGrip grip; ImVec2 pos; };
    std::array<Marker,10> markers;
    int count=0;
    std::optional<ImVec2> rotationStem;

    std::optional<ImVec2> project(float u,float v) const {
        auto point=ship_mesh::paintProjection().project(u,v,tools.flag,tools.sail);
        if (!point || std::abs(point->x)>1e5f || std::abs(point->y)>1e5f) return {};
        return ImVec2(point->x,point->y);
    }
    std::optional<ImVec2> screen(float x,float y) const {
        const auto q=tools.transform.point(x,y);
        return project(q.x/width,q.y/height);
    }
    Handles(const PaintTools& owner,int w,int h):tools(owner),width(w),height(h) {
        const auto center=screen(0,0);
        if (!center) return;
        markers[count++]={{},*center};
        for (int i:{-1,0,1}) for (int j:{-1,0,1}) {
            if (!i && !j) continue;
            if (tools.transform.together() && (!i || !j)) continue;
            auto at=screen(float(i),float(j));
            if (!at) continue;
            // Even a single painted dot needs a usable corner and move target.
            const float span=distance(*at,*center);
            if (span<16) {
                if (!i || !j || span<.001f) continue;
                at=ImVec2(center->x+18*(at->x-center->x)/span,center->y+18*(at->y-center->y)/span);
            }
            markers[count++]={{i,j},*at};
        }
        if (auto top=screen(0,-1)) {
            const float span=distance(*top,*center);
            if (span>.001f) {
                const float length=std::max(30.f,48-span);
                ImVec2 ring(top->x+length*(top->x-center->x)/span,top->y+length*(top->y-center->y)/span);
                rotationStem=top;
                markers[count++]={{0,0,true},ring};
            }
        }
    }

    void draw(const auto& stack) const;
    void guides(ImDrawList* d) const;
};

// Match a small pointer movement on screen, even on a folded flag. Limit
// the pull on foreshortened cloth and when viewing the whole rig.
LayerPoint snapRadius(const PaintTools& tools,const ClothPoint& p,int width,int height) {
    auto reach=[&](float u,float v,float span) {
        const auto q=ship_mesh::paintProjection().project(u,v,tools.flag,tools.sail);
        if (!q) return 0.f;
        const float step=std::hypot(q->x-p.x,q->y-p.y);
        return step>0 ? std::min(7.f/step,std::max(1.f,span*.025f)) : 0.f;
    };
    return {reach(p.u+1.f/width,p.v,float(width)),reach(p.u,p.v+1.f/height,float(height))};
}

template<int Rows>
void transformInput(PaintTools& tools,const sea::LayerStack<Rows>& stack,bool jib) {
    using namespace ImGui;
    const int width=stack.current().width(),height=stack.current().height();
    auto& edit=tools.transform;
    const auto& mesh=ship_mesh::paintProjection();
    const auto& io=GetIO();
    const auto mouse=io.MousePos;
    const auto cursor=mesh.unproject(mouse.x,mouse.y,tools.flag,tools.sail);
    const LayerPoint p=cursor ? LayerPoint{cursor->u*width,cursor->v*height} : LayerPoint{};
    const bool navigating=IsMouseDown(ImGuiMouseButton_Right) || IsMouseDown(ImGuiMouseButton_Middle);
    const bool available=cursor && !io.WantCaptureMouse && !navigating;
    tools.hoverX=tools.hoverY=-1;
    if (edit.dragging) {
        if (cursor && !navigating && (IsMouseDown(0) || IsMouseReleased(0))) {
            if (edit.grip==LayerGrip{})
                tools.alignment.drag(edit,p,io.KeyShift,tools.snap && !io.KeyAlt,snapRadius(tools,*cursor,width,height));
            else edit.drag(p,io.KeyShift,4.f*width);
        }
        if (!IsMouseDown(0)) edit.dragging=false;
    }
    auto& hot=tools.hotGrip;
    hot.reset();
    if (edit.dragging) hot=edit.grip;
    else if (available) {
        const auto hit=mesh.hit(mouse.x,mouse.y,tools.flag,width/sea::paintColumns,tools.sail);
        if (hit.surface>=0) {
            tools.hoverX=hit.x;
            tools.hoverY=hit.y;
        }
        // Continue a drag on the hidden part of the layer as well. Only
        // actual cloth hits can set the brush coordinates above.
        const bool beyond=p.x<0 || p.y<0 || p.x>=width || p.y>=height ||
                          (!tools.flag && tools.sail==sea::jibIndex && p.x>p.y);
        if ((hit.surface>=0 || beyond) && edit.contains(p)) hot=LayerGrip{};
        const Handles handles(tools,width,height);
        float closest=11;
        for (int i=0;i<handles.count;++i) {
            const float dist=distance(mouse,handles.markers[i].pos);
            if (dist<closest) { closest=dist; hot=handles.markers[i].grip; }
        }
        if (hot && IsMouseClicked(0)) {
            edit.grab(*hot,p);
            if (*hot==LayerGrip{}) tools.alignment.begin(edit,stack,jib);
        }
    }
    if (hot) {
        if (hot->rotate) SetMouseCursor(ImGuiMouseCursor_Hand);
        else if (hot->corner()) SetMouseCursor(hot->x==hot->y ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
        else if (hot->x) SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        else if (hot->y) SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        else SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
}

void Handles::guides(ImDrawList* d) const {
    const auto& a=tools.alignment;
    const bool jib=!tools.flag && tools.sail==sea::jibIndex;
    // Split the strokes along the folds. The two quiet center lines
    // brighten on contact. All strokes stop at the actual hem.
    auto stroke=[&](LayerPoint from,LayerPoint to,ImU32 ink,bool active) {
        auto prev=project(from.x,from.y);
        const int steps=jib ? 40 : 32;
        for (int i=1;i<=steps;++i) {
            const float f=float(i)/steps;
            const auto p=project(std::lerp(from.x,to.x,f),std::lerp(from.y,to.y,f));
            if (p && prev && (active || i%2)) {
                d->AddLine(*prev,*p,active ? dark : IM_COL32(7,27,35,115),active ? 3.5f : 2.5f);
                d->AddLine(*prev,*p,active ? ink : IM_COL32(169,255,239,180),active ? 1.8f : 1.f);
            }
            prev=p;
        }
    };
    auto axis=[&](bool vertical,float mid,const std::optional<LayerAlignment::Guide>& match) {
        const auto line=[&](float at,ImU32 ink,bool active) {
            const float t=std::clamp(at/(vertical ? width : height),0.f,1.f);
            if (vertical) stroke({t,jib ? t : 0},{t,1},ink,active);
            else stroke({0,t},{jib ? t : 1,t},ink,active);
        };
        if (!match || std::abs(match->at-mid)>1) line(mid,mint,false);
        if (match) line(match->at,guideColor(match->layer),true);
    };
    axis(true,a.center.x,a.x);
    axis(false,a.center.y,a.y);
    if (a.diagonal) stroke({0,0},{1,1},mint,true);
}

// Pin the names to the space between the panels, even while panning.
void guideLabels(const PaintTools& tools,const auto& stack,float left,float right) {
    const auto& a=tools.alignment;
    const auto cloth=tools.flag ? "Flag" : PaintTools::sailName(tools.sail);
    struct Tag { std::string text; ImU32 color; float width; };
    std::array<Tag,2> tags;
    int count=0;
    float total=0;
    auto tag=[&](int layer,const char* prefix,const char* label) {
        const auto name=layer<0 ? cloth : stack.layers[layer].name.c_str();
        auto& t=tags[count++];
        t.text=std::string(prefix)+name+"  "+label;
        t.color=guideColor(layer);
        t.width=ImGui::CalcTextSize(t.text.c_str()).x+20;
        total+=t.width;
    };
    if (a.x && a.y && !a.x->edge && !a.y->edge && a.x->layer==a.y->layer)
        tag(a.x->layer,"","centered");
    else {
        if (a.x) tag(a.x->layer,"X   ",a.x->edge<0 ? "left" : a.x->edge>0 ? "right" : "center");
        if (a.y) tag(a.y->layer,"Y   ",a.y->edge<0 ? "top" : a.y->edge>0 ? "bottom" : "center");
        if (a.diagonal) tag(-1,"","diagonal");
    }
    if (!count) return;
    auto* d=ImGui::GetBackgroundDrawList();
    if (count==2) total+=8;
    const bool wrap=total>right-left-12;
    float pos=std::round((left+right-total)/2),top=20;
    for (int i=0;i<count;++i) {
        const auto& t=tags[i];
        if (wrap) pos=std::round((left+right-t.width)/2);
        const ImVec2 lo(pos,top),hi(pos+t.width,top+ImGui::GetFontSize()+10);
        d->AddRectFilled(lo,hi,dark,5);
        d->AddRect(lo,hi,t.color,5);
        d->AddText({pos+10,top+5},t.color,t.text.c_str());
        if (wrap) top=hi.y+4;
        else pos=hi.x+8;
    }
}

void Handles::draw(const auto& stack) const {
    using namespace ImGui;
    const auto& edit=tools.transform;
    const auto& hot=tools.hotGrip;
    auto* d=GetBackgroundDrawList();
    const bool jib=!tools.flag && tools.sail==sea::jibIndex;
    auto preview=[&](int index,const LayerRaster& source,const LayerBox& box) {
        const auto& layer=stack.layers[index];
        if (!stack.visible(index) || stack.locked(index) || !layer.opacity) return;
        LayerTransform item;
        item.box=box;
        if (!item.clipped(float(width),float(height),jib)) return;
        const auto texture=ship_mesh::layerPreviewTexture(source,layer.image.style==PaintStyle::Pixel,index);
        if (texture!=UINT16_MAX) {
            const int alpha=(255*layer.opacity*tools.overhangOpacity+5000)/10000;
            const auto color=IM_COL32(255,255,255,alpha);
            d->PushTexture(imgui_bgfx::imageId(texture));
            layerOverhang(item,width,height,jib,[&](const overhang::Polygon& tile) {
                std::array<ImVec2,9> pos;
                for (int i=0;i<tile.size;++i) {
                    const auto p=project(tile.points[i].u,tile.points[i].v);
                    if (!p) return;
                    pos[i]=*p;
                }
                const int n=3*(tile.size-2);
                d->PrimReserve(n,n);
                for (int i=2;i<tile.size;++i) for (int j:{0,i-1,i})
                    d->PrimVtx(pos[j],{tile.points[j].s,tile.points[j].t},color);
            });
            d->PopTexture();
        }
    };
    if (tools.showOverhang) {
        if (!edit.together()) preview(stack.active,edit.source,edit.box);
        else for (const auto& item:edit.members) preview(item.index,item.source,edit.memberBox(item));
    }
    if (tools.guides && edit.dragging && edit.grip==LayerGrip{}) guides(d);
    if (!count) return;
    auto line=[&](ImVec2 a,ImVec2 b) {
        d->AddLine(a,b,dark,3.5f);
        d->AddLine(a,b,gold,1.5f);
    };
    for (int side:{-1,1}) {
        for (bool vertical:{false,true}) {
            std::optional<ImVec2> previous;
            for (int i=0;i<=16;++i) {
                const float t=i/8.f-1;
                auto next=vertical ? screen(float(side),t) : screen(t,float(side));
                if (previous && next) line(*previous,*next);
                previous=next;
            }
        }
    }

    if (rotationStem) line(*rotationStem,markers[count-1].pos);
    for (int i=0;i<count;++i) {
        const auto [grip,at]=markers[i];
        const auto color=hot==grip ? mint : gold;
        if (grip.rotate) {
            d->AddCircleFilled(at,10,dark);
            d->AddCircle(at,7,color,24,3);
            d->AddCircleFilled(at,1.8f,color);
        } else if (!grip.x && !grip.y) {
            d->AddCircleFilled(at,7,dark);
            d->AddLine({at.x-4,at.y},{at.x+4,at.y},color,2);
            d->AddLine({at.x,at.y-4},{at.x,at.y+4},color,2);
        } else {
            const float r=grip.corner() ? 6.f : 4.5f;
            const ImVec2 a(at.x-r,at.y-r),b(at.x+r,at.y+r);
            d->AddRectFilled(a,b,color,2);
            d->AddRect(a,b,dark,2,2.f);
        }
    }
}

template<int Rows>
void placeLayers(PaintTools& tools,sea::LayerStack<Rows>& stack) {
    // Group members may each have a lifted patch. Once their pixels move,
    // keep the cloth-space masks but retire the pre-move backing images.
    for (const auto& member:tools.transform.members) {
        if (stack.locked(member.index)) continue;
        auto saved=tools.layerMemories.find(stack.layers[member.index].editorId);
        if (saved==tools.layerMemories.end() || !saved->second->selection.stamp().floating) continue;
        auto region=std::make_shared<LayerMemory>(*saved->second);
        region->selection.freeze();
        saved->second=std::move(region);
        ++tools.parkedRevision;
    }
    tools.transform.place(stack);
}

template<int Rows>
void transformControls(PaintTools& tools,sea::LayerStack<Rows>& stack) {
    using namespace ImGui;
    auto& edit=tools.transform;
    auto& box=edit.box;
    const auto before=box;
    auto& image=stack.current();
    const bool jib=!tools.flag && tools.sail==sea::jibIndex;
    const auto w=float(image.width()),h=float(image.height());
    const bool editable=edit.visible(stack);
    if (editable) transformInput(tools,stack,jib);
    else {
        edit.dragging=false;
        tools.hotGrip.reset();
        tools.hoverX=tools.hoverY=-1;
    }
    const float avail=GetContentRegionAvail().x, gap=GetStyle().ItemSpacing.x;
    const float third=std::floor((avail-2*gap)/3);
    const float cell=edit.together() ? third : std::floor((avail-3*gap)/4);
    Separator();
    TextColored({.98f,.79f,.45f,1},"TRANSFORM   %s",tools.flag ? "Flag" : PaintTools::sailName(tools.sail));
    if (edit.together()) {
        Text("%d selected   %d moving",stack.count(),int(edit.members.size()));
        TextWrapped("Drag to move. Pull a corner to scale together. Locked layers stay in place.");
    } else {
        TextUnformatted(stack.selected().name.c_str());
        TextWrapped("Drag inside to move. Pull a corner to resize or a side to stretch.");
    }
    TextWrapped("Drag the round handle to rotate. Hold Shift to snap to 15 degrees.");
    Separator();
    BeginDisabled(!editable);
    const float maxSize=4*w;
    SetNextItemWidth(third);
    float sx=box.w,sy=box.h;
    if (DragFloat("##sizeX",&sx,1.f,1,maxSize,"W   %.0f px",ImGuiSliderFlags_AlwaysClamp)) {
        if (edit.locked) {
            sx=std::min(sx,maxSize*box.w/box.h);
            box.h*=sx/box.w;
        }
        box.w=sx;
    }
    SameLine();
    SetNextItemWidth(third);
    if (DragFloat("##sizeY",&sy,1.f,1,maxSize,"H   %.0f px",ImGuiSliderFlags_AlwaysClamp)) {
        if (edit.locked) {
            sy=std::min(sy,maxSize*box.h/box.w);
            box.w*=sy/box.h;
        }
        box.h=sy;
    }
    SameLine();
    if (edit.together()) TextDisabled("Fixed ratio");
    else {
        Checkbox("Lock ratio",&edit.locked);
        if (IsItemHovered()) SetTooltip("Hold Shift while dragging a corner to toggle this temporarily.\nSide handles always stretch a single axis.");
    }

    if (Button("-90",{58,0})) edit.turn(box.angle-LayerTransform::pi/2);
    SameLine();
    SetNextItemWidth(avail-116-2*gap);
    float angle=box.angle*degrees;
    if (SliderFloat("##rotation",&angle,-180.f,180.f,"%.1f degrees",ImGuiSliderFlags_AlwaysClamp))
        edit.turn(angle/degrees);
    SameLine();
    if (Button("+90",{-1,0})) edit.turn(box.angle+LayerTransform::pi/2);
    if (Button("Center",{cell,0})) edit.center(w,h,jib,false);
    SameLine();
    if (Button("Fit",{cell,0})) edit.center(w,h,jib,true);
    if (IsItemHovered()) SetTooltip("Scale to fit the entire design on the cloth.");
    if (!edit.together()) {
        SameLine();
        if (Button("Original",{cell,0})) edit.original(w,h);
        if (IsItemHovered()) SetTooltip("Restore this design's original scale, angle and position.");
    }
    SameLine();
    if (Button("Reset",{-1,0})) box=edit.initial;
    if (IsItemHovered()) SetTooltip("Return to the placement at the start of this edit.");
    EndDisabled();
    Checkbox("Show past edges",&tools.showOverhang);
    if (IsItemHovered()) SetTooltip("Preview the part of this layer beyond the hem while transforming.");
    SameLine();
    BeginDisabled(!tools.showOverhang);
    SetNextItemWidth(-1);
    SliderInt("##overhang",&tools.overhangOpacity,5,85,"Preview   %d%%",ImGuiSliderFlags_AlwaysClamp);
    if (IsItemHovered()) SetTooltip("Change the preview opacity. The paint on the cloth stays the same.");
    EndDisabled();
    Checkbox("Snap",&tools.snap);
    if (IsItemHovered()) SetTooltip("Align with the cloth and visible layers while moving. Hold Alt to move freely.");
    SameLine(0,18);
    Checkbox("Guides",&tools.guides);
    if (IsItemHovered()) SetTooltip("Show cloth center lines and alignment guides during a move.");
    SameLine(0,18);
    if (tools.snap && !GetIO().KeyAlt) TextDisabled("Hold Alt to move freely");
    else TextColored({.4f,.96f,.83f,1},"Free move");
    Checkbox("Grid",&tools.grid);
    ship_mesh::paintGrid(tools.grid);
    SameLine(0,18);
    if (!editable && edit.together()) TextColored({1,.75f,.46f,1},"Show and unlock a moving layer.");
    else if (!editable && stack.locked(stack.active))
        TextColored({1,.75f,.46f,1},"%s",stack.selected().locked ? "Unlock the layer to resume." : "Unlock its group to resume.");
    else if (!editable && !stack.visible(stack.active))
        TextColored({1,.75f,.46f,1},"%s",stack.selected().visible ? "Show its group to resume." : "Hidden. Click its eye to resume.");
    else if (!editable) TextColored({1,.75f,.46f,1},"Raise layer opacity to resume.");
    else if (edit.clipped(w,h,jib)) TextColored({1,.75f,.46f,1},"Off-cloth artwork is kept");
    else TextDisabled("X %.0f   Y %.0f",box.x,box.y);
    PushStyleColor(ImGuiCol_Button,ImVec4(.11f,.47f,.46f,1));
    if (Button("Done  [Enter]",{(avail-gap)/2,30})) tools.layerAction=LayerAction::Finish;
    PopStyleColor();
    SameLine();
    if (Button("Cancel  [Esc]",{-1,30})) tools.layerAction=LayerAction::Revert;
    if (box!=before) placeLayers(tools,stack);
}
} // namespace

void PaintTools::drawTransform(const sea::Paint& paint,float left,float right) const {
    if (!transform.active()) return;
    auto draw=[&](const auto& stack) {
        if (!transform.visible(stack)) return;
        const auto& image=stack.current();
        Handles(*this,image.width(),image.height()).draw(stack);
        if (guides && transform.dragging && transform.grip==LayerGrip{}) guideLabels(*this,stack,left,right);
    };
    if (flag) draw(paint.flag);
    else draw(paint.sails[sail]);
}

void PaintTools::applyLayerAction(sea::Paint& paint) {
    if (layerAction==LayerAction::None) return;
    const auto command=layerAction;
    layerAction=LayerAction::None;
    layerNotice="";
    auto apply=[&](auto& stack) {
        const auto previous=layerTarget(stack);
        if (command==LayerAction::Group || command==LayerAction::Ungroup) {
            if (!stack.canRegroup()) { layerNotice="Unlock the group first."; return; }
            if (command==LayerAction::Group && stack.count()<2 && !stack.grouped()) {
                layerNotice="Select layers or a group.";
                return;
            }
            if (command==LayerAction::Group && !stack.freeGroup()) { layerNotice="Group limit reached."; return; }
            const bool changed=command==LayerAction::Group ? stack.groupSelection() : stack.ungroupSelection();
            if (changed) {
                changeLayer(previous,stack);
                ship_mesh::clearPaint();
            } else layerNotice=command==LayerAction::Group ? "Cannot group this selection." : "No group selected.";
            return;
        }
        if (command==LayerAction::Copy) {
            clipboard.copy(stack,!flag && sail==sea::jibIndex);
            layerCopied=true;
            return;
        }
        if (command==LayerAction::Revert || command==LayerAction::Finish ||
            (command==LayerAction::Transform && transform.active())) {
            if (command==LayerAction::Revert && transform.active()) {
                transform.box=transform.initial;
                placeLayers(*this,stack);
            }
            pause();
            return;
        }
        if (command==LayerAction::Paste) {
            if (!clipboard.ready()) {layerNotice="Copy a layer first."; return;}
            LayerBox placed;
            if (!clipboard.paste(stack,!flag && sail==sea::jibIndex,placed)) {
                layerNotice=clipboard.groupsFit(stack) ? "Layer limit reached." : "Group limit reached.";
                return;
            }
            changeLayer(previous,stack);
            mode=PaintMode::Draw;
            ship_mesh::clearPaint();
            transform.openSelection(stack);
        } else if ((command==LayerAction::Transform || command==LayerAction::Recover) && stack.canTransform()) {
            if (!transform.active()) {
                pause();
                switchMode(PaintMode::Draw);
                transform.openSelection(stack);
                if (!transform.active()) {layerNotice="No unlocked artwork."; return;}
                ship_mesh::clearPaint();
            }
            if (command==LayerAction::Recover) {
                transform.recover(float(stack.current().width()),float(stack.current().height()),
                                  !flag && sail==sea::jibIndex);
                placeLayers(*this,stack);
            }
        }
    };
    if (flag) apply(paint.flag);
    else apply(paint.sails[sail]);
}

void PaintTools::transformPanel(sea::Paint& paint) {
    action=SelectAction::None;
    if (flag) transformControls(*this,paint.flag);
    else transformControls(*this,paint.sails[sail]);
    applyLayerAction(paint);
}
} // namespace shipyard
