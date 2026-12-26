#include "paint_ui.hpp"
#include "ship_mesh.h"
#include "imgui_bgfx.h"
#include <imgui.h>
#include <cstdio>
#include <cstring>

namespace shipyard {
namespace {
constexpr ImU32 gold=IM_COL32(250,203,122,255), navy=IM_COL32(8,27,33,255);
constexpr ImU32 mint=IM_COL32(123,234,211,255);
void checkerboard(ImVec2 pos,int h) {
    auto* d=ImGui::GetWindowDrawList();
    for (int y=0;y<h;y+=4) for (int x=0;x<32;x+=4)
        d->AddRectFilled({pos.x+x,pos.y+y},{pos.x+x+4,pos.y+std::min(h,y+4)},
                         (x+y)%8 ? IM_COL32(84,104,109,255) : IM_COL32(49,71,77,255));
}

// The eye is independent of row selection. A reference layer can blink on
// and off without interrupting a drag, transform or rectangular selection.
void layerEye(bool& visible,int opacity,const char* name,float row) {
    using namespace ImGui;
    constexpr float size=30;
    const auto pos=GetCursorScreenPos();
    if (InvisibleButton("##show",{size,row},ImGuiButtonFlags_EnableNav)) visible=!visible;
    const bool hover=IsItemHovered();
    if (hover) {
        SetMouseCursor(ImGuiMouseCursor_Hand);
        SetTooltip("%s %s%s",visible ? "Hide" : "Show",name,
                   opacity==0 ? "\nRaise opacity to see this layer." : "");
    }
    const bool highlight=hover || IsItemFocused();
    const float x=pos.x+size/2,y=pos.y+row/2;
    const ImVec2 lo(pos.x,y-size/2),hi(pos.x+size,y+size/2);
    const auto bg=visible ? IM_COL32(17,67,70,255) : navy;
    const auto ink=GetColorU32(highlight ? gold : visible ? IM_COL32(128,230,202,255) : IM_COL32(165,188,194,255));
    auto* d=GetWindowDrawList();
    d->AddRectFilled(lo,hi,bg,5);
    if (highlight) d->AddRect(lo,hi,gold,5,1.5f);
    for (int dir:{-1,1})
        d->AddBezierCubic({x-10,y},{x-4,y+dir*8},{x+4,y+dir*8},{x+10,y},ink,1.7f);
    if (visible) d->AddCircleFilled({x,y},3,ink);
    else {
        const ImVec2 a(x-9,y+9),b(x+9,y-9);
        d->AddLine(a,b,bg,5);
        d->AddLine(a,b,GetColorU32(gold),2);
    }
}

bool layerLock(bool& locked,const char* name,float row) {
    using namespace ImGui;
    const auto pos=GetCursorScreenPos();
    const bool click=InvisibleButton("##lock",{26,row},ImGuiButtonFlags_EnableNav);
    if (click) locked=!locked;
    const bool hover=IsItemHovered();
    if (hover) {
        SetMouseCursor(ImGuiMouseCursor_Hand);
        SetTooltip("%s %s",locked ? "Unlock" : "Lock",name);
    }
    auto* d=GetWindowDrawList();
    const float x=pos.x+13,y=pos.y+row*.5f;
    const auto ink=GetColorU32(locked || hover ? gold : IM_COL32(149,187,193,255));
    if (locked || hover) d->AddRectFilled({x-13,y-15},{x+13,y+15},navy,4);
    const float shackle=locked ? x : x+4;
    d->AddBezierCubic({shackle-4,y-1},{shackle-4,y-12},{shackle+4,y-12},
                      {shackle+4,y-(locked ? 1 : 5)},ink,2);
    d->AddRectFilled({x-7,y-1},{x+7,y+9},ink,2);
    d->AddCircleFilled({x,y+3},1.7f,navy);
    d->AddLine({x,y+3},{x,y+6},navy,1.5f);
    return click;
}

// Carry the row and exact header ID during a drag. Keep list order fixed
// until release so a cancelled drag cannot change the artwork or history.
struct LayerDrag { int cloth,from,folder; };
constexpr const char* payloadType="SEA_PAINT_ROW";

void dragSource(int cloth,int from,int folder,bool locked) {
    using namespace ImGui;
    if (locked || !BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip)) return;
    const LayerDrag drag{cloth,from,folder};
    SetDragDropPayload(payloadType,&drag,sizeof drag,ImGuiCond_Once);
    EndDragDropSource();
}

struct Drop {
    int from=-1,gap=0,group=0;
    int folder=0;
};

template<int Rows>
struct LayerRows {
    PaintTools& tools;
    const sea::Paint& art;
    sea::LayerStack<Rows>& stack;
    int cloth;
    uint64_t& previousLayer;
    Drop pending{};
    bool rename=false;
    float step=12;
    static constexpr float height=38;
    static constexpr float headerHeight=32;
    static constexpr float spacing=3;

    void reset() {
        tools.changeLayer(previousLayer,stack);
        previousLayer=tools.layerTarget(stack);
        ship_mesh::clearPaint();
    }
    void refreshVisibility() {
        if (tools.layerTarget(stack)==previousLayer) return;
        tools.changeLayer(previousLayer,stack,true);
        previousLayer=tools.layerTarget(stack);
        ship_mesh::clearPaint();
    }
    void refreshLock(uint16_t affected) {
        if (!(affected&stack.mask())) return;
        const bool resume=tools.transform.active();
        reset();
        if (resume) tools.transform.openSelection(stack);
    }
    bool dragging(LayerDrag& drag) const {
        const auto* payload=ImGui::GetDragDropPayload();
        if (!payload || !payload->IsDataType(payloadType) || payload->DataSize!=sizeof drag) return false;
        std::memcpy(&drag,payload->Data,sizeof drag);
        return drag.cloth==cloth && drag.from>=0 && drag.from<int(stack.layers.size());
    }

    static void insertionLine(float x,float right,float y,ImU32 ink) {
        auto* d=ImGui::GetWindowDrawList();
        d->AddLine({x,y},{right,y},ink,3);
        d->AddCircleFilled({x+3,y},4,ink);
    }

    // Group centers accept children. The outer edges put the source
    // beside the group, using its parent as the destination.
    enum class Exit { None, Up, Root };
    void target(int i,int header,Exit exit=Exit::None) {
        using namespace ImGui;
        LayerDrag drag;
        if (!dragging(drag) || !BeginDragDropTarget()) return;
        const auto* payload=AcceptDragDropPayload(payloadType,ImGuiDragDropFlags_AcceptPeekOnly);
        if (payload) {
            const auto lo=GetItemRectMin(),hi=GetItemRectMax();
            const float f=(GetIO().MousePos.y-lo.y)/(hi.y-lo.y);
            const bool outside=exit!=Exit::None;
            const bool join=header && !outside && f>.22f && (!stack.groups[header].collapsed || f<.78f);
            const bool above=f<.5f;
            int gap=i+int(above),dest=stack.layers[i].group;
            int sibling=header;
            if (outside) {
                int parent=header;
                if (exit==Exit::Root)
                    while (stack.groups[parent].parent) parent=stack.groups[parent].parent;
                dest=stack.groups[parent].parent;
                gap=std::countr_zero(stack.members(parent));
            } else if (join) {
                gap=i+1;
                dest=header;
            } else if (header) {
                dest=stack.groups[header].parent;
                gap=above ? i+1 : std::countr_zero(stack.members(header));
            } else if (dest && f>.78f) {
                // At the bottom edge of the last row, allow a sibling
                // drop below an expanded folder without first folding it.
                const int from=drag.folder ? stack.groups[drag.folder].parent : stack.layers[drag.from].group;
                const int shared=stack.commonGroup(from,dest);
                while (dest!=shared && std::countr_zero(stack.members(dest))==i) {
                    sibling=dest;
                    dest=stack.groups[dest].parent;
                }
            }
            const bool cycle=drag.folder && stack.containsGroup(drag.folder,dest);
            const bool blocked=cycle || stack.groupLocked(dest);
            const auto ink=blocked ? IM_COL32(255,146,128,255) : mint;
            if (join || outside) GetWindowDrawList()->AddRect(lo,hi,ink,4,2.5f);
            else insertionLine(lo.x+indentWidth(dest),hi.x,above ? lo.y+1 : hi.y-2,ink);
            const bool left=lo.x>GetIO().DisplaySize.x*.5f;
            SetNextWindowPos({left ? lo.x-12 : hi.x+12,(lo.y+hi.y)*.5f},
                             ImGuiCond_Always,{left ? 1.f : 0.f,.5f});
            if (BeginTooltip()) {
                TextColored({.98f,.79f,.45f,1},"%s",drag.folder ? stack.groupName(drag.folder).c_str() :
                            stack.layers[drag.from].name.c_str());
                if (cycle) TextUnformatted("Choose a destination outside this group.");
                else if (blocked) TextUnformatted("Unlock the destination group first.");
                else if (outside || join) {
                    if (dest) Text("Into %s",stack.groupName(dest).c_str());
                    else TextUnformatted("Move to top level");
                } else {
                    Text("%s %s",above ? "Above" : "Below",sibling ? stack.groupName(sibling).c_str() :
                         stack.layers[i].name.c_str());
                    if (dest) Text("In %s",stack.groupName(dest).c_str());
                }
                EndTooltip();
            }
            if (!blocked && payload->IsDelivery()) pending={drag.from,gap,dest,drag.folder};
        }
        EndDragDropTarget();
    }

    float indentWidth(int parent) const {
        return step*std::popcount(stack.groupPath(parent));
    }
    void indent(int parent,float h) {
        using namespace ImGui;
        if (!parent) return;
        const auto p=GetCursorScreenPos();
        const auto w=indentWidth(parent);
        for (float x=step/2;x<w;x+=step)
            GetWindowDrawList()->AddLine({p.x+x,p.y-spacing},{p.x+x,p.y+h},
                x+step>=w ? IM_COL32(68,146,145,255) : IM_COL32(49,95,103,255),2);
        SetCursorPosX(GetCursorPosX()+w);
    }
    std::string path(int id) const {
        std::string label=stack.groupName(id);
        while ((id=stack.groups[id].parent)) label=stack.groupName(id)+" / "+label;
        return label;
    }
    int blockedBy(int id,bool lock) const {
        while (id && (lock ? !stack.groups[id].locked : stack.groups[id].visible))
            id=stack.groups[id].parent;
        return id;
    }

    void folder(int index,int id,bool reveal) {
        using namespace ImGui;
        auto& group=stack.groups[id];
        const auto bits=stack.members(id);
        const auto name=stack.groupName(id);
        auto* d=GetWindowDrawList();
        const bool selected=stack.selectedGroup()==id;
        const int inherited=blockedBy(group.parent,true);
        const int hidden=blockedBy(group.parent,false);
        bool pinned=false;
        for (int i=0;i<int(stack.layers.size());++i)
            if ((bits&(1u<<i)) && stack.locked(i)) pinned=true;

        BeginGroup();
        indent(group.parent,headerHeight);
        BeginDisabled(hidden!=0);
        layerEye(group.visible,100,name.c_str(),headerHeight);
        EndDisabled();
        refreshVisibility();
        if (hidden && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            SetTooltip("Hidden by %s",stack.groupName(hidden).c_str());
        SameLine(0,4);
        const auto p=GetCursorScreenPos();
        const float w=GetContentRegionAvail().x-30;
        const ImVec2 end(p.x+w,p.y+headerHeight);
        d->AddRectFilled(p,end,selected ? IM_COL32(18,90,89,255) : IM_COL32(24,57,68,255),4);
        if (selected) d->AddRect(p,end,gold,4,1.5f);
        else if ((stack.mask()&bits)==bits || (group.collapsed && (bits&stack.mask()))) d->AddRect(p,end,mint,4,1.5f);
        const float y=p.y+headerHeight*.5f;
        if (InvisibleButton("##fold",{24,headerHeight},ImGuiButtonFlags_EnableNav)) group.collapsed=!group.collapsed;
        const auto arrow=IsItemHovered() ? gold : mint;
        if (group.collapsed) d->AddTriangleFilled({p.x+9,y-5},{p.x+9,y+5},{p.x+16,y},arrow);
        else d->AddTriangleFilled({p.x+7,y-3},{p.x+17,y-3},{p.x+12,y+4},arrow);
        if (IsItemHovered()) SetTooltip("%s %s",group.collapsed ? "Expand" : "Collapse",name.c_str());
        SameLine(0,0);
        const bool click=InvisibleButton("##folder-name",{w-24,headerHeight},ImGuiButtonFlags_EnableNav);
        const bool editName=IsItemHovered() && IsMouseDoubleClicked(0);
        const bool toggle=IsItemClicked(ImGuiMouseButton_Right) || (click && GetIO().KeyCtrl);
        if (click || editName || toggle) {
            if (!selected || toggle) {
                stack.selectGroup(id,toggle);
                reset();
            }
            rename=editName && !group.locked && !inherited;
        }
        const auto number=std::to_string(std::popcount(bits));
        const float x=end.x-9-CalcTextSize(number.c_str()).x;
        d->AddText({x,y-GetFontSize()*.5f},gold,number.c_str());
        d->PushClipRect({p.x+24,p.y},{x-8,end.y},true);
        d->AddText({p.x+25,y-GetFontSize()*.5f},stack.groupVisible(id) ? IM_COL32_WHITE : gold,name.c_str());
        d->PopClipRect();
        if (reveal && (selected || (group.collapsed && (bits&(1u<<stack.active))))) SetScrollHereY(.5f);
        if (IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            SetTooltip("%s\n%s\n%s",path(id).c_str(),
                       stack.groupLocked(id) ? "Unlock to rename or add layers." : "Double-click to rename. Drop layers or groups here.",
                       pinned ? "Unlock all members to move this group." : "Ctrl-click to select groups. Drag a header to move it.");
        dragSource(cloth,index,id,pinned);
        SameLine(0,4);
        BeginDisabled(inherited!=0);
        if (layerLock(group.locked,name.c_str(),headerHeight)) refreshLock(bits);
        EndDisabled();
        if (inherited && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            SetTooltip("Locked by %s",stack.groupName(inherited).c_str());
        Dummy({1,spacing}); // Include the gap between rows in the drop target.
        EndGroup();
        target(index,id);
    }

    void member(int i,bool reveal) {
        using namespace ImGui;
        auto& layer=stack.layers[i];
        const int id=layer.group;
        const int inherited=blockedBy(id,true);
        const int hidden=blockedBy(id,false);
        auto* d=GetWindowDrawList();
        BeginGroup();
        indent(id,height);
        BeginDisabled(hidden);
        layerEye(layer.visible,layer.opacity,layer.name.c_str(),height);
        EndDisabled();
        refreshVisibility();
        if (hidden && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            SetTooltip("Hidden by %s",stack.groupName(hidden).c_str());
        SameLine(0,4);
        const ImVec2 pos=GetCursorScreenPos();
        const float width=std::max(GetContentRegionAvail().x-30,1.f);
        const bool click=InvisibleButton("##select",{width,height},ImGuiButtonFlags_EnableNav);
        const bool toggle=IsItemClicked(ImGuiMouseButton_Right);
        if (click || toggle) {
            const auto old=stack.mask();
            const int focus=stack.active;
            stack.select(i,toggle || GetIO().KeyCtrl,GetIO().KeyShift,GetIO().KeyAlt);
            if (old!=stack.mask() || focus!=stack.active) reset();
        }
        const bool active=stack.active==i;
        const bool included=stack.mask()&(1u<<i);
        const ImVec2 end(pos.x+width,pos.y+height);
        const auto bg=active ? IM_COL32(22,103,104,255) :
                      included ? IM_COL32(16,75,80,255) :
                              GetColorU32(IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_FrameBg);
        d->AddRectFilled(pos,end,bg,4);
        if (included) d->AddRect(pos,end,active ? gold : mint,4,1.5f);
        constexpr int h=Rows/2;
        const ImVec2 t(pos.x+4,pos.y+(height-h)*.5f);
        checkerboard(t,h);
        const auto handle=ship_mesh::layerThumbnail(art,tools.flag,tools.sail,i);
        d->AddImage(imgui_bgfx::imageId(handle),t,{t.x+32,t.y+h});
        char strength[8];
        std::snprintf(strength,sizeof(strength),"%d%%",layer.opacity);
        const char* status=stack.visible(i) ? strength : "Hidden";
        const float x=end.x-6-CalcTextSize(status).x;
        const float y=pos.y+2;
        d->AddText({x,y+17},stack.visible(i) && layer.opacity>0 ? GetColorU32(ImGuiCol_TextDisabled) : gold,status);
        d->PushClipRect({pos.x+42,pos.y},{end.x-4,end.y},true);
        d->AddText({pos.x+42,y},GetColorU32(ImGuiCol_Text),layer.name.c_str());
        d->PopClipRect();
        const bool locked=stack.locked(i);
        const char* state=locked ? "Locked" : active ? "Active" : "Selected";
        if ((locked || included) && x-pos.x-48>=CalcTextSize(state).x)
            d->AddText({pos.x+42,y+17},locked || active ? gold : mint,state);
        else if (locked || included)
            d->AddCircleFilled({pos.x+47,y+25},3.5f,locked || active ? gold : mint);
        if (active && reveal && !stack.grouped()) SetScrollHereY(.5f);
        if (IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            const auto saved=tools.layerMemories.find(layer.editorId);
            const bool mask=saved!=tools.layerMemories.end() && saved->second->selection.active();
            const bool sample=saved!=tools.layerMemories.end() && saved->second->source.first>=0;
            SetTooltip("%s%s\n%s\nCtrl-click to toggle. Shift selects a range. Alt-click edits one.",layer.name.c_str(),
                       mask && sample ? "   /   Saved selection and clone source" :
                       mask ? "   /   Saved selection" : sample ? "   /   Saved clone source" : "",
                       stack.locked(i) ? "Unlock before moving." : "Drag to reorder or drop on a group name to join.");
        }
        dragSource(cloth,i,0,stack.locked(i));
        SameLine(0,4);
        BeginDisabled(inherited);
        if (layerLock(layer.locked,layer.name.c_str(),height)) refreshLock(1u<<i);
        EndDisabled();
        if (inherited && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            SetTooltip("Locked by %s",stack.groupName(inherited).c_str());
        Dummy({1,spacing});
        EndGroup();
        target(i,0);
    }

    void list() {
        using namespace ImGui;
        const int count=int(stack.layers.size());
        struct Row { int layer,folder; };
        std::vector<Row> rows;
        uint16_t previous=0,folded=0;
        float content=0;
        // Walk the existing draw order, emitting the enclosing folders
        // from the root down. Interleaved older artwork stays in place.
        for (int i=count-1;i>=0;--i) {
            std::array<int,sea::maxLayers> chain{};
            int n=0;
            const int leaf=stack.layers[i].group;
            for (int id=leaf;id;id=stack.groups[id].parent) chain[n++]=id;
            if (n) step=std::min(step,54.f/n);
            const bool hidden=stack.groupPath(leaf)&folded;
            if (hidden) continue;
            while (n) {
                const int id=chain[--n];
                if (!(previous&(1u<<id))) {
                    rows.push_back({i,id});
                    content+=headerHeight+spacing;
                }
                if (stack.groups[id].collapsed) {
                    folded|=1u<<id;
                    break;
                }
            }
            previous=stack.groupPath(leaf);
            if (!(previous&folded)) {
                rows.push_back({i,0});
                content+=height+spacing;
            }
        }
        PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,0});
        if (BeginChild("##layer-list",{0,std::min(207.f,content)})) {
            const auto last=GetID("##last-active");
            const auto identity=[&] { return stack.active+(stack.selectedGroup()<<4); };
            const bool reveal=GetStateStorage()->GetInt(last,-1)!=identity();
            for (auto [i,id]:rows) {
                PushID(i);
                PushID(id);
                if (id) folder(i,id,reveal);
                else member(i,reveal);
                PopID();
                PopID();
            }
            GetStateStorage()->SetInt(last,identity());
            LayerDrag drag;
            if (dragging(drag) && GetScrollMaxY()>0) {
                const auto p=GetWindowPos(),sz=GetWindowSize(),mouse=GetMousePos();
                if (mouse.x>=p.x && mouse.x<=p.x+sz.x && mouse.y>=p.y && mouse.y<p.y+sz.y) {
                    const float edge=mouse.y-p.y;
                    const float dy=edge<11 ? -1 : edge>sz.y-11 ? 1 : 0;
                    if (dy) SetScrollY(GetScrollY()+dy*GetIO().DeltaTime*240);
                }
            }
        }
        EndChild();
        PopStyleVar();
        LayerDrag drag;
        if (dragging(drag)) {
            const int parent=drag.folder ? stack.groups[drag.folder].parent : stack.layers[drag.from].group;
            if (parent) {
                const bool nested=stack.groups[parent].parent!=0;
                Button(nested ? "Up one level" : "Drop here to move out",{nested ? 135.f : -1.f,26});
                target(drag.from,parent,Exit::Up);
                if (nested) {
                    SameLine();
                    Button("Top level",{-1,26});
                    target(drag.from,parent,Exit::Root);
                }
            }
        }
        if (pending.from>=0) {
            const bool moved=pending.folder ? stack.dropGroup(pending.folder,pending.gap,pending.group) :
                                              stack.drop(pending.from,pending.gap,pending.group);
            if (moved) reset();
        }
    }
};

void nameField(PaintTools& tools,std::string& value,const char* label,bool focus=false,const char* hint=nullptr) {
    using namespace ImGui;
    char text[25];
    std::snprintf(text,sizeof(text),"%s",value.c_str());
    auto ascii=[](ImGuiInputTextCallbackData* data) {return data->EventChar>=32 && data->EventChar<=126 ? 0 : 1;};
    SetNextItemWidth(-65);
    if (focus) SetKeyboardFocusHere();
    if (InputTextWithHint(label,hint,text,sizeof(text),ImGuiInputTextFlags_CallbackCharFilter |
                         ImGuiInputTextFlags_AutoSelectAll,ascii) && (text[0] || hint)) value=text;
    tools.naming|=IsItemActive();
}

template<int Rows>
void layerList(PaintTools& tools,const sea::Paint& art,sea::LayerStack<Rows>& stack) {
    using namespace ImGui;
    const int count=int(stack.layers.size());
    auto previous=tools.layerTarget(stack);
    const auto reset=[&] {
        tools.changeLayer(previous,stack);
        previous=tools.layerTarget(stack);
        ship_mesh::clearPaint();
    };
    const int target=tools.flag ? sea::jibIndex+1 : tools.sail;
    PushID(target);
    AlignTextToFramePadding();
    TextColored({.98f,.79f,.45f,1},"LAYERS  %2d / %d",count,sea::maxLayers);
    SameLine();
    const float gap=GetStyle().ItemSpacing.x;
    BeginDisabled(count<2);
    if (Button("All",{42,0})) {
        stack.focusGroup=0;
        stack.multi=uint16_t((1u<<count)-1);
        reset();
    }
    EndDisabled();
    if (IsItemHovered()) SetTooltip("Select all layers on this cloth.");
    SameLine();
    BeginDisabled(count==sea::maxLayers);
    if (Button("+ New",{-1,0})) { stack.add(); reset(); }
    EndDisabled();
    if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal))
        SetTooltip("%s",count==sea::maxLayers ? "Merge or delete a layer to make room." :
                                           "Add a transparent layer above this row or group.");

    const int total=int(stack.layers.size());
    LayerRows<Rows> rows{tools,art,stack,target,previous};
    rows.list();

    auto& selected=stack.layers[stack.active];
    const int n=stack.count();
    const bool many=n>1;
    const bool transforming=tools.transform.active();
    const bool locked=stack.locked(stack.active);
    if (const int id=stack.selectedGroup()) {
        auto& group=stack.groups[id];
        PushID(id);
        BeginDisabled(stack.groupLocked(id));
        nameField(tools,group.name,"Group",rows.rename,("Group "+std::to_string(id)).c_str());
        EndDisabled();
        PopID();
    }
    if (many) {
        TextColored({.53f,.93f,.85f,1},"%d selected",n);
        SameLine();
        if (Button("Edit active only",{-1,0})) {
            stack.select(stack.active,false,false,true);
            reset();
        }
    } else {
        BeginDisabled(locked);
        PushID(stack.active);
        nameField(tools,selected.name,"Name");
        SetNextItemWidth(-65);
        if (SliderInt("Opacity",&selected.opacity,0,100,"%d%%",ImGuiSliderFlags_AlwaysClamp))
            rows.refreshVisibility();
        PopID();
        EndDisabled();
    }

    auto button=[](const char* title,float width,bool enabled,const char* tip) {
        BeginDisabled(!enabled);
        const bool click=Button(title,{width,0});
        EndDisabled();
        if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal)) SetTooltip("%s",tip);
        return click;
    };
    const float avail=GetContentRegionAvail().x;
    if (many || selected.group) {
        const bool room=stack.freeGroup()!=0;
        if (button(stack.grouped() ? "New parent" : "Group",std::floor((avail-gap)/2),(many || stack.grouped()) && room && stack.canRegroup(),
                   room ? "Group the selection, keeping existing groups intact.  Ctrl+G" : "Group limit reached. Ungroup to make room."))
            tools.layerAction=LayerAction::Group;
        SameLine();
        bool grouped=false;
        for (int i=0;i<total;++i) if ((stack.mask()&(1u<<i)) && stack.layers[i].group) grouped=true;
        if (button("Ungroup",-1,grouped && stack.canRegroup(),"Remove one level and keep its contents.  Ctrl+Shift+G"))
            tools.layerAction=LayerAction::Ungroup;
    } else TextDisabled("Ctrl+click   Add to selection");
    if (transforming) PushStyleColor(ImGuiCol_Button,ImVec4(.11f,.47f,.46f,1));
    const auto bits=stack.mask();
    bool beyond=false;
    for (int i=0;i<total && !beyond;++i) {
        const auto& layer=stack.layers[i];
        if (!(bits&(1u<<i)) || stack.locked(i) || !layer.placement) continue;
        LayerTransform view;
        view.box=layer.placement->box;
        beyond=view.clipped(float(layer.image.width()),float(layer.image.height()),
                            !tools.flag && tools.sail==sea::jibIndex);
    }
    const char* transformLabel=transforming ? (beyond ? "Finish" : "Finish transform") :
                               many ? (beyond ? "Transform" : "Transform selection") : "Transform layer";
    if (button(transformLabel,beyond ? avail-107-gap : -1,
               transforming || stack.canTransform(),transforming ? "Keep this placement.  Enter" :
               "Move, turn or resize unlocked artwork.  Ctrl+T"))
        tools.layerAction=transforming ? LayerAction::Finish : LayerAction::Transform;
    if (transforming) PopStyleColor();
    if (beyond) {
        SameLine();
        if (button("Bring back",-1,stack.canTransform(),"Fit the selection including artwork beyond the hem."))
            tools.layerAction=LayerAction::Recover;
    }
    if (button(many ? "Copy layers" : "Copy layer",std::floor((avail-gap)/2),true,"Copy the selected layers and settings.  Ctrl+Shift+C"))
        tools.layerAction=LayerAction::Copy;
    SameLine();
    const int copied=tools.clipboard.count();
    const bool space=total+copied<=sea::maxLayers;
    const bool fits=tools.clipboard.groupsFit(stack);
    if (button(copied>1 ? "Paste layers" : "Paste layer",-1,space && fits && copied, !space ?
               "Make room for the entire selection." : !fits ? "Ungroup to make room for all copied groups." :
               "Paste on any sail or flag.  Ctrl+Shift+V"))
        tools.layerAction=LayerAction::Paste;
    if (tools.layerNotice[0]) TextColored({1,.75f,.46f,1},"%s",tools.layerNotice);
    else if (copied>1) TextDisabled("Copied   %d layers",copied);
    else if (tools.clipboard.ready()) {
        TextDisabled("Copied   %.18s",tools.clipboard.name.c_str());
        if (IsItemHovered()) SetTooltip("%s",tools.clipboard.name.c_str());
    }
    if (many) { PopID(); return; }
    const float side=std::floor((avail-2*gap-104)/2);
    if (button("Duplicate",104,total<sea::maxLayers,"Copy this layer and its settings.")) {
        stack.add(true);
        reset();
        PopID();
        return;
    }
    SameLine();
    if (button("Up",side,!locked && stack.active<total-1 && !stack.locked(stack.active+1),"Move above the next layer.")) {
        stack.move(1);
        reset();
        PopID();
        return;
    }
    SameLine();
    if (button("Down",-1,!locked && stack.active>0 && !stack.locked(stack.active-1),"Move below the previous layer.")) {
        stack.move(-1);
        reset();
        PopID();
        return;
    }
    const bool merge=stack.active>0 && !locked && !stack.locked(stack.active-1) &&
                     stack.visible(stack.active) && stack.visible(stack.active-1);
    if (button("Merge",side+8,merge,"Combine with the layer below. Both must be visible.")) {
        if (stack.mergeDown()) { reset(); PopID(); return; }
        else tools.layerNotice="Move layers closer to merge.";
    }
    SameLine();
    if (button("Clear",side+8,stack.editable(),"Erase this layer to transparency.")) {
        stack.clear();
        tools.cancel();
        ship_mesh::clearPaint();
    }
    SameLine();
    if (button("Delete",-1,!locked && stack.layers.size()>1,
               "Remove this layer. Undo restores its selection and clone source too.")) {
        stack.remove();
        reset();
    }
    PopID();
}
} // namespace

void PaintTools::layers(sea::Paint& paint,int mastCount) {
    using namespace ImGui;
    auto* d=GetWindowDrawList();
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{5,5});
    TextColored({.98f,.79f,.45f,1},"%s",flag ? "Flag" : sailName(sail));
    SameLine(0,14);
    if (hoverX>=0) TextDisabled("X %3d   Y %3d",hoverX,hoverY);
    else TextDisabled("Select cloth");
    const auto w=std::floor((GetContentRegionAvail().x-5*(mastCount+1))/(mastCount+2));
    for (int i=0;i<mastCount+2;++i) {
        if (i) SameLine();
        const bool pennant=i==mastCount+1;
        const int id=i<mastCount ? i : sea::jibIndex;
        const bool active=pennant ? flag : !flag && id==sail;
        const auto p=GetCursorScreenPos();
        PushID(i);
        if (InvisibleButton("##cloth",{w,w+22}) && switchCloth(pennant ? flagIndex : id)) {
            ship_mesh::clearPaint();
        }
        const auto label=pennant ? "Flag" : id==sea::jibIndex ? "Jib" : sailName(id);
        if (IsItemHovered(ImGuiHoveredFlags_DelayNormal)) SetTooltip("%s",pennant ? "Masthead flag" : id==sea::jibIndex ?
            "Jib. Artwork is clipped to the triangle." : label);
        const auto edge=active ? gold : IsItemHovered() ? IM_COL32_WHITE : GetColorU32(ImGuiCol_Button);
        const ImVec2 end(p.x+w,p.y+w+22);
        d->AddRectFilled(p,end,navy,4);
        const float size=w-6, height=pennant ? size*36/64 : size;
        const ImVec2 origin(p.x+3,p.y+(w-height)/2);
        d->AddImage(imgui_bgfx::imageId(ship_mesh::clothThumbnail(paint,pennant,id)),
                    origin,{origin.x+size,origin.y+height});
        if (active && hoverX>=0 && hoverY>=0) {
            const float pitch=size/(flag ? paint.flag.current().width() : paint.sails[sail].current().width());
            const ImVec2 q{origin.x+(hoverX+.5f)*pitch,origin.y+(hoverY+.5f)*pitch};
            d->AddCircle(q,3,navy,16,3);
            d->AddCircle(q,3,gold,16,1.5f);
        }
        d->AddRect(p,end,edge,4,active ? 2.f : 1.f);
        const auto number=std::to_string(id+1);
        const char* shortName=w<60 && id<sea::jibIndex ? number.c_str() : label;
        d->AddText({p.x+(w-CalcTextSize(shortName).x)/2,p.y+w},active ? gold : IM_COL32_WHITE,shortName);
        PopID();
    }
    Separator();
    if (flag) layerList(*this,paint,paint.flag);
    else layerList(*this,paint,paint.sails[sail]);
    applyLayerAction(paint);
    PopStyleVar();
}

} // namespace shipyard
