#include "dye.hpp"
#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace shipyard {
namespace {
ImVec4 color(uint32_t rgb) {
    return {float(rgb>>16)/255.f,float((rgb>>8)&255)/255.f,float(rgb&255)/255.f,1};
}
void hueRing(ImDrawList* d, ImVec2 p) {
    for (int i=0;i<36;++i) {
        const float angle=i*6.2831853f/36;
        const ImVec2 q{p.x+7*std::cos(angle),p.y+7*std::sin(angle)};
        d->AddCircleFilled(q,2.1f,ImColor::HSV(float(i)/36,.84f,1.f),8);
    }
}
} // namespace

bool DyePicker::panel(uint32_t& ink,float width) {
    using namespace ImGui;
    bool sample=false;
    const auto a=GetCursorScreenPos();
    if (Button("##openDye",{width,26})) {
        previous=ink;
        sync(ink);
        OpenPopup("Choose dye");
    }
    auto* d=GetWindowDrawList();
    d->AddRectFilled({a.x+5,a.y+4},{a.x+25,a.y+22},GetColorU32(color(ink)),2);
    char label[12];
    std::snprintf(label,sizeof(label),"#%06X",unsigned(ink));
    d->AddText({a.x+30,a.y+5},GetColorU32(ImGuiCol_Text),label);
    hueRing(d,{a.x+width-14,a.y+13});
    if (IsItemHovered()) SetTooltip("Color wheel, RGB and hex code");
    // Place it over the toolbox so the user can compare against the cloth.
    SetNextWindowPos({std::max(4.f,a.x-12),std::max(4.f,a.y-318)},ImGuiCond_Appearing);
    PushStyleColor(ImGuiCol_PopupBg,ImVec4(.03f,.105f,.136f,1));
    open=BeginPopup("Choose dye");
    PopStyleColor();
    if (!open) return false;
    TextColored({1,.8f,.49f,1},"COLOR WHEEL");
    SameLine(0,15);
    TextDisabled("Hue on ring, shade inside");
    const auto dye=color(ink);
    float rgb[]{dye.x,dye.y,dye.z};
    SetNextItemWidth(216);
    if (ColorPicker3("##wheel",rgb,ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoInputs |
                     ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoSidePreview |
                     ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoLabel)) {
        ink=0;
        for (float v:rgb) ink=(ink<<8)|uint32_t(std::lround(std::clamp(v,0.f,1.f)*255));
        sync(ink);
    }
    SameLine(0,14);
    BeginGroup();
    TextDisabled("Before");
    SameLine(82);
    TextDisabled("Now");
    constexpr auto flags=ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop;
    if (ColorButton("##previous",color(previous),flags,{78,34})) {
        ink=previous;
        sync(ink);
    }
    if (IsItemHovered()) SetTooltip("Restore the starting color");
    SameLine();
    ColorButton("##current",color(ink),flags,{78,34});
    const char* labels[]={"R","G","B"};
    for (int i=0;i<3;++i) {
        const int shift=8*(2-i);
        int value=(ink>>shift)&255;
        SetNextItemWidth(142);
        if (SliderInt(labels[i],&value,0,255,"%d",ImGuiSliderFlags_AlwaysClamp)) {
            ink=(ink&~(255u<<shift))|(uint32_t(value)<<shift);
            sync(ink);
        }
        if (IsItemHovered(ImGuiHoveredFlags_DelayNormal)) SetTooltip("Ctrl-click to type a value from 0 to 255.");
    }
    TextDisabled("Hex color");
    SetNextItemWidth(108);
    auto printable=[](ImGuiInputTextCallbackData* data) {
        return data->EventChar>=32 && data->EventChar<=126 ? 0 : 1;
    };
    InputText("##code",hex,sizeof(hex),ImGuiInputTextFlags_AutoSelectAll |
              ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CallbackCharFilter,printable);
    const bool valid=parseHex(hex,ink);
    const bool submit=valid && IsItemDeactivated() && IsKeyPressed(ImGuiKey_Enter);
    SameLine();
    BeginDisabled(!valid);
    if (Button("Copy",{48,0})) { sync(ink); SetClipboardText(hex); }
    EndDisabled();
    if (!valid) TextColored({1,.65f,.46f,1},"Use #RGB or #RRGGBB");
    EndGroup();
    Separator();
    if (Button("Eyedropper",{139,28})) { sample=true; open=false; }
    SameLine();
    if (Button("Cancel",{103,28}) || IsKeyPressed(ImGuiKey_Escape,false)) {
        ink=previous;
        open=false;
    }
    SameLine();
    BeginDisabled(!valid);
    if (Button("Done",{141,28}) || submit) open=false;
    EndDisabled();
    if (!open) CloseCurrentPopup();
    EndPopup();
    return sample;
}
} // namespace shipyard
