#include "design_library.hpp"
#include "editor_path.hpp"
#include "paint_ui.hpp"
#include "ship_mesh.h"
#include "imgui_bgfx.h"
#include <imgui.h>
#include <cstdio>

namespace shipyard {
namespace {
constexpr int pennant=sea::jibIndex+1;
constexpr const char* dialog="Design library";
const ImVec4 gold(.98f,.79f,.45f,1);
const char* clothName(int index) {
    return index==pennant ? "Flag" : PaintTools::sailName(index);
}

int printable(ImGuiInputTextCallbackData* input) {
    return input->EventChar<32 || input->EventChar>126;
}
} // namespace

DesignLibrary::DesignLibrary():store(editorPath("designs")) {}

void DesignLibrary::refresh() {
    if (!store.list(names)) {
        names.clear();
        notice="Could not read the local design library.";
    }
}

void DesignLibrary::choose(const std::string& item) {
    selected=item;
    confirm=Confirm::None;
    notice.clear();
    std::snprintf(name,sizeof name,"%s",selected.c_str());
    std::string bytes;
    if (!store.read(item,bytes) || !design.decode(bytes)) {
        design={};
        notice="Could not read this design. The cloth is unchanged.";
    }
}

void DesignLibrary::suggest(std::string title) {
    selected.clear();
    confirm=Confirm::None;
    focus=true;
    if (!store.validName(title)) title="New design";
    auto candidate=title;
    for (int i=2;std::binary_search(names.begin(),names.end(),candidate);++i) {
        const auto suffix=" "+std::to_string(i);
        candidate=title.substr(0,sizeof name-1-suffix.size())+suffix;
    }
    std::snprintf(name,sizeof name,"%s",candidate.c_str());
}

void DesignLibrary::preview() const {
    using namespace ImGui;
    const bool flag=design.cut==ClothDesign::Cut::Flag;
    const int sail=design.cut==ClothDesign::Cut::Jib ? sea::jibIndex : 0;
    auto summary=[&](const auto& stack) {
        int groups=0;
        for (int i=1;i<=sea::maxLayers;++i) if (stack.members(i)) ++groups;
        Text("%s   /   %zu layer%s   /   %d group%s",flag ? "Flag" : sail ? "Jib" : "Sail",
             stack.layers.size(),stack.layers.size()==1 ? "" : "s",groups,groups==1 ? "" : "s");
    };
    if (flag) summary(design.paint.flag);
    else summary(design.paint.sails[sail]);
    const float h=std::clamp(GetIO().DisplaySize.y-365.f,80.f,174.f);
    const float w=flag ? h*64/36 : h;
    const float margin=(GetContentRegionAvail().x-w)*.5f;
    const auto origin=GetCursorScreenPos();
    const ImVec2 a(origin.x+margin,origin.y),b(a.x+w,a.y+h);
    auto* draw=GetWindowDrawList();
    draw->AddRectFilled(origin,{origin.x+GetContentRegionAvail().x,origin.y+h},IM_COL32(11,31,42,255),4);
    draw->AddImage(imgui_bgfx::imageId(ship_mesh::designThumbnail(design.paint,flag,sail)),a,b);
    Dummy({w,h});
}

bool DesignLibrary::place(PaintTools& tools,sea::Paint& art,bool replace) {
    auto copy=design.clipboard();
    LayerBox box;
    const bool flag=target==pennant;
    const auto previous=flag ? tools.layerTarget(art.flag) : tools.layerTarget(art.sails[target]);
    const bool ok=flag ? copy.paste(art.flag,false,box,replace) :
                         copy.paste(art.sails[target],target==sea::jibIndex,box,replace);
    if (!ok) {
        notice="No room for this group. Try another cloth.";
        return false;
    }
    tools.switchCloth(target);
    if (flag) tools.changeLayer(previous,art.flag);
    else tools.changeLayer(previous,art.sails[target]);
    tools.mode=PaintMode::Draw;
    ship_mesh::clearPaint();
    if (flag) tools.transform.openSelection(art.flag);
    else tools.transform.openSelection(art.sails[target]);
    return true;
}

bool DesignLibrary::panel(PaintTools& tools,sea::Paint& art,int mastCount) {
    using namespace ImGui;
    auto open=[&] {
        notice.clear();
        confirm=Confirm::None;
        focus=false;
        refresh();
        target=tools.flag ? pennant : tools.sail;
        OpenPopup(dialog);
    };
    if (Button(dialog)) {
        open();
        if (!names.empty()) choose(std::binary_search(names.begin(),names.end(),selected) ? selected : names.front());
        else { design={}; selected.clear(); }
    }
    SameLine();
    const auto group=tools.flag ? art.flag.selectedGroup() : art.sails[tools.sail].selectedGroup();
    BeginDisabled(!group);
    if (Button("Save group")) {
        open();
        if (design.capture(art,tools.flag,tools.sail))
            suggest(tools.flag ? art.flag.groupName(group) : art.sails[tools.sail].groupName(group));
        else { design={}; notice="Select a complete group first."; }
    }
    EndDisabled();
    if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        SetTooltip("Select a group header, or group selected layers with Ctrl+G.\nSave a reusable, editable copy for any ship.");
    SameLine();
    if (Button("Import design",{-1,0})) { open(); design={}; selected.clear(); files.open(); }

    if (auto result=files.poll()) {
        using Kind=DesignFiles::Result::Kind;
        if (result->kind!=Kind::Cancelled) {
            if (!IsPopupOpen(dialog)) open();
            notice=result->message;
            if (result->kind==Kind::Imported) {
                if (design.decode(result->bytes)) suggest(result->name);
                else notice="Invalid design. Choose an editable .saildesign file.";
            } else if (result->kind==Kind::Error) byPath=true;
        }
    }
    const auto size=GetIO().DisplaySize;
    SetNextWindowPos({size.x/2,size.y/2},ImGuiCond_Always,{.5f,.5f});
    SetNextWindowSize({std::min(674.f,size.x-22),std::min(522.f,size.y-22)});
    bool visible=true,placed=false;
    if (!BeginPopupModal(dialog,&visible,ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings)) return false;
    BeginDisabled(files.busy());
    const float listWidth=GetContentRegionAvail().x*.35f;
    BeginGroup();
    TextColored(gold,"SAVED DESIGNS");
    const float listHeight=std::clamp(size.y-260.f,185.f,311.f);
    if (BeginChild("##designs",{listWidth,listHeight},ImGuiChildFlags_Borders)) {
        if (names.empty()) TextWrapped("Select a group on the cloth and use Save group, or import a .saildesign file.");
        for (const auto& item:names) {
            PushID(item.c_str());
            const auto start=GetCursorScreenPos();
            if (Selectable("##item",selected==item,0,{0,GetFrameHeight()})) choose(item);
            if (IsItemHovered()) SetTooltip("%s",item.c_str());
            GetWindowDrawList()->AddText({start.x+3,start.y+GetStyle().FramePadding.y},GetColorU32(ImGuiCol_Text),item.c_str());
            PopID();
        }
    }
    EndChild();
    BeginDisabled(selected.empty());
    if (Button("Delete design",{listWidth,0})) confirm=Confirm::Delete;
    EndDisabled();
    EndGroup();
    SameLine(0,14);
    BeginGroup();
    if (design.root) {
        TextColored(gold,"%s",selected.empty() ? "NEW DESIGN" : "DESIGN PREVIEW");
        preview();
        SetNextItemWidth(-1);
        if (focus) { SetKeyboardFocusHere(); focus=false; }
        const bool enter=InputTextWithHint("##name","Design name",name,sizeof name,
            ImGuiInputTextFlags_CallbackCharFilter|ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_EnterReturnsTrue,printable);
        if (IsItemEdited()) { confirm=Confirm::None; notice.clear(); }
        const bool valid=store.validName(name);
        const bool exists=std::binary_search(names.begin(),names.end(),name);
        const bool canSave=valid && selected!=name;
        BeginDisabled(!canSave);
        if (Button(exists ? "Update library" : "Save to library",{-1,0}) || (enter && canSave)) {
            if (exists) confirm=Confirm::Overwrite;
            else if (store.save(name,design.encode())) {
                selected=name;
                refresh();
                notice="Saved. You can use this design on any ship.";
            } else notice="Could not save. Check the name and available disk space.";
        }
        EndDisabled();
        if (!valid) TextDisabled("Use a name without spaces at either end.");
        Separator();
        SetNextItemWidth(110);
        if (BeginCombo("##target",clothName(target))) {
            for (int i=0;i<=pennant;++i) {
                if (i>=mastCount && i<sea::jibIndex) continue;
                if (Selectable(clothName(i),target==i)) { target=i; confirm=Confirm::None; }
            }
            EndCombo();
        }
        auto fits=[&](const auto& from,const auto& to) {
            int groups=0;
            for (int i=1;i<=sea::maxLayers;++i) groups+=bool(from.members(i))+bool(to.members(i));
            return from.layers.size()+to.layers.size()<=sea::maxLayers && groups<=sea::maxLayers;
        };
        auto room=[&](const auto& to) {
            if (design.cut==ClothDesign::Cut::Flag) return fits(design.paint.flag,to);
            return fits(design.paint.sails[design.cut==ClothDesign::Cut::Jib ? sea::jibIndex : 0],to);
        };
        const bool available=target==pennant ? room(art.flag) : room(art.sails[target]);
        const bool locked=target==pennant ? art.flag.hasLocks() : art.sails[target].hasLocks();
        SameLine();
        BeginDisabled(!available && locked);
        if (Button(available ? "Place editable copy" : "Replace cloth artwork",{-1,0})) {
            if (available) placed=place(tools,art,false);
            else confirm=Confirm::Replace;
        }
        EndDisabled();
        if (!available) TextWrapped("%s",locked ? "No room. Unlock the cloth or choose another." : "No room to add all layers and groups.");
    } else {
        Dummy({1,24});
        TextColored(gold,"EDITABLE ARTWORK");
        PushTextWrapPos(GetCursorPosX()+GetContentRegionAvail().x-10);
        TextUnformatted("Use a saved group on a sail, jib or flag. Each copy keeps its layers, folders and original artwork.");
        Spacing();
        TextUnformatted("Drop a .saildesign file here to preview it before placing or saving it.");
        PopTextWrapPos();
    }
    EndGroup();
    Separator();
    if (confirm!=Confirm::None) {
        if (confirm==Confirm::Delete) Text("Delete \"%s\" from the library?",selected.c_str());
        if (confirm==Confirm::Overwrite) Text("Overwrite \"%s\" in the library?",name);
        if (confirm==Confirm::Replace) Text("Replace all artwork on %s?",clothName(target));
        if (Button("Confirm")) {
            if (confirm==Confirm::Replace) placed=place(tools,art,true);
            if (confirm==Confirm::Delete) {
                if (store.erase(selected)) { selected.clear(); design={}; notice="Design deleted."; }
                else notice="Could not delete this design.";
            }
            if (confirm==Confirm::Overwrite) {
                if (store.save(name,design.encode(),true)) { selected=name; notice="Design updated."; }
                else notice="Could not update this design.";
            }
            refresh();
            confirm=Confirm::None;
        }
        SameLine();
        if (Button("Cancel")) confirm=Confirm::None;
    } else {
        if (Button("Import file")) files.open();
        SameLine();
        BeginDisabled(!design.root);
        if (Button("Export file")) files.save(name,design.encode());
        EndDisabled();
        SameLine();
        Checkbox("Use file path",&byPath);
        SameLine();
        if (Button("Close",{-1,0})) visible=false;
        if (byPath) {
            SetNextItemWidth(-264);
            InputTextWithHint("##path","Full file path (.saildesign)",path,sizeof path);
            SameLine();
            BeginDisabled(!path[0]);
            if (Button("Read file")) files.drop(path);
            SameLine();
            BeginDisabled(!design.root);
            if (Button("Write new file",{-1,0})) files.saveNew(path,design.encode());
            EndDisabled();
            EndDisabled();
        }
        if (files.busy()) TextDisabled("Waiting for the file picker...");
        else if (!notice.empty()) TextWrapped("%s",notice.c_str());
        else TextDisabled("Share editable .saildesign files. PNG exports are flat.");
    }
    EndDisabled();
    if (placed || !visible || (!files.busy() && !GetIO().WantTextInput && IsKeyPressed(ImGuiKey_Escape))) {
        design={};
        CloseCurrentPopup();
    }
    EndPopup();
    return placed;
}
} // namespace shipyard
