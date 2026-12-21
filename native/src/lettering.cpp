#include "lettering.hpp"
#include <imgui.h>

namespace shipyard {

void Lettering::panel(sea::PaintStyle style) {
    using namespace ImGui;
    // The same filter covers typing and pasted names. Spaces and every
    // printable ASCII punctuation mark have a representation on cloth.
    auto filter=[](ImGuiInputTextCallbackData* data) {
        return data->EventChar>=32 && data->EventChar<=126 ? 0 : 1;
    };
    TextUnformatted("Text");
    SameLine();
    SetNextItemWidth(142);
    InputTextWithHint("##letters","Up to 10",text,sizeof(text),ImGuiInputTextFlags_CharsUppercase |
                      ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_AutoSelectAll,filter);
    if (IsItemHovered()) SetTooltip("Up to 10 letters, numbers or symbols. Stamp each line separately.");
    SameLine();
    if (style!=sea::PaintStyle::Pixel) {
        SetNextItemWidth(103);
        int choice=int(face);
        if (Combo("##typeface",&choice,"Serif\0Round\0Italic\0")) face=lettering::Face(choice);
        SameLine();
        SetNextItemWidth(-1);
        const int limit=maxHeight();
        height=std::clamp(height,16,limit);
        SliderInt("##letterheight",&height,16,limit,"%d px",ImGuiSliderFlags_AlwaysClamp);
        if (IsItemHovered()) SetTooltip("Letter height. Shorter names have room for larger letters.");
        return;
    }
    const int limit=maxScale();
    scale=std::clamp(scale,1,limit);
    SetNextItemWidth(-54);
    BeginDisabled(limit==1);
    SliderInt("Scale",&scale,1,limit,"%dx",ImGuiSliderFlags_AlwaysClamp);
    EndDisabled();
    if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        SetTooltip("Shorter names have room for larger letters.");
}

} // namespace shipyard
