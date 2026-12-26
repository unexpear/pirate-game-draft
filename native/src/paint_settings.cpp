#include "paint_ui.hpp"
#include "ship_mesh.h"
#include <imgui.h>
#include <type_traits>

namespace shipyard {
namespace {
ImU32 dyeColor(uint32_t rgb,int a=255) {
    return IM_COL32((rgb>>16)&255,(rgb>>8)&255,rgb&255,a);
}
}

// The preview only substitutes the layer used for rendering. Applying
// commits one brush edit, leaving the original intact throughout the dialog.
bool PaintTools::adjustmentPanel(sea::Paint& paint) {
    using namespace ImGui;
    const auto corner=GetWindowPos();
    SetNextWindowPos({corner.x+9,corner.y+50},ImGuiCond_Appearing);
    SetNextWindowSize({418,0});
    bool open=true;
    // Keep the actual colours visible while the dialog owns the input.
    PushStyleColor(ImGuiCol_ModalWindowDimBg,IM_COL32(0,0,0,0));
    const bool visible=BeginPopupModal("Adjust colors",&open,ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings);
    PopStyleColor();
    adjusting=visible;
    if (!visible) {
        proof.reset();
        return false;
    }
    TextColored({.98f,.79f,.45f,1},"%s   /   %s",flag ? "Flag" : sailName(sail),
                selection.active() ? "Selection" : "Active layer");
    bool changed=false;
    auto slider=[&](const char* label,int& value,int limit) {
        SetNextItemWidth(-105);
        changed|=SliderInt(label,&value,-limit,limit,"%+d",ImGuiSliderFlags_AlwaysClamp);
    };
    BeginDisabled(adjust.grayscale);
    slider("Hue",adjust.hue,180);
    slider("Saturation",adjust.saturation,100);
    EndDisabled();
    slider("Brightness",adjust.brightness,100);
    slider("Contrast",adjust.contrast,100);
    changed|=Checkbox("Grayscale",&adjust.grayscale);
    SameLine();
    changed|=Checkbox("Invert",&adjust.invert);
    SameLine();
    Checkbox("Before",&showOriginal);
    Separator();
    const float button=std::floor((GetContentRegionAvail().x-2*GetStyle().ItemSpacing.x)/3);
    if (Button("Reset",{button,27})) { adjust={}; changed=true; showOriginal=false; }
    SameLine();
    const bool cancel=Button("Cancel",{button,27}) || !open || IsKeyPressed(ImGuiKey_Escape,false);
    SameLine();
    const bool apply=Button("Apply",{-1,27});
    if (changed || !proof) {
        proof=paint;
        if (flag) adjust.apply(proof->flag.current(),selection,false);
        else adjust.apply(proof->sails[sail].current(),selection,sail==sea::jibIndex);
    }
    if (apply || cancel) {
        if (apply && !cancel) {
            selection.freeze();
            if (flag) paint.flag.current()=proof->flag.current();
            else paint.sails[sail].current()=proof->sails[sail].current();
        }
        proof.reset();
        CloseCurrentPopup();
        adjusting=showOriginal=false;
    } else if (!showOriginal) ship_mesh::paintPreview(*proof);
    EndPopup();
    return true;
}

void PaintTools::toolSettings(float width,bool pixel) {
    using namespace ImGui;
    auto combo=[&](const char* id,auto& current,const char* options,float size) {
        SetNextItemWidth(size);
        int index=int(current);
        if (!Combo(id,&index,options)) return false;
        current=std::decay_t<decltype(current)>(index);
        return true;
    };
    auto regionOptions=[&](int& range,bool& joined) {
        SetNextItemWidth(width-148);
        SliderInt("##tolerance",&range,0,255,"Tolerance   %d",ImGuiSliderFlags_AlwaysClamp);
        if (IsItemHovered()) SetTooltip("Maximum color and opacity difference from the pixel you click.");
        SameLine();
        Checkbox("Contiguous",&joined);
        if (IsItemHovered()) SetTooltip("Turn off to match the color everywhere on this layer.");
    };
    if (mode==PaintMode::Select) {
        auto next=selection.shape;
        if (combo("##selectShape",next,"Rectangle\0Ellipse\0Lasso\0Magic wand\0",width-209))
            chooseSelection(next);
        if (IsItemHovered()) SetTooltip("Mix shapes with Shift to add or Ctrl to subtract. Choose a brush to paint inside.");
        SameLine();
        if (Button("All",{51,0})) action=SelectAction::All;
        SameLine();
        if (Button("Invert",{69,0})) action=SelectAction::Invert;
        if (IsItemHovered()) SetTooltip("Swap selected and unselected pixels [Ctrl+Shift+I].");
        SameLine();
        if (Button("Done",{-1,0})) action=SelectAction::Done;
        if (IsItemHovered()) SetTooltip("Deselect [Ctrl+D]. To paint inside the outline, choose a brush instead.");
        if (selection.shape==SelectionShape::Wand) regionOptions(selection.tolerance,selection.contiguous);
        return;
    }
    if (mode!=PaintMode::Draw) return;
    if (tool==Brush::Retouch) {
        if (combo("##retouch",retouchKind,"Clone stamp\0Blur\0Smudge\0Sharpen\0",width-206))
            choosingSource=false;
    } else if (tool==Brush::Shape) {
        combo("##shape",shape.kind,"Rounded rectangle\0Triangle\0Polygon\0Star\0Arrow\0",width-206);
    } else if (tool==Brush::Gradient) {
        combo("##gradient",gradient.kind,"Linear\0Radial\0Reflected\0",width-206);
    } else if (tool==Brush::Fill) {
        Checkbox("Mirror",&mirror);
    } else {
        // The brush tip chooser is drawn alongside the brush samples.
        return;
    }
    SameLine();
    SetNextItemWidth(-73);
    SliderInt("Opacity",&opacity,1,100,"%d%%",ImGuiSliderFlags_AlwaysClamp);
    if (tool==Brush::Fill) {
        regionOptions(tolerance,contiguous);
        return;
    }
    if (tool==Brush::Gradient) {
        const auto a=GetCursorScreenPos();
        const float w=width-155;
        InvisibleButton("##ramp",{w,GetFrameHeight()});
        const auto b=GetItemRectMax();
        auto* draw=GetWindowDrawList();
        if (gradient.fade) {
            for (float x=a.x;x<b.x;x+=7) for (float y=a.y;y<b.y;y+=7) {
                const bool bright=(int((x-a.x)/7)+int((y-a.y)/7))%2;
                draw->AddRectFilled({x,y},{std::min(b.x,x+7),std::min(b.y,y+7)},
                    bright ? IM_COL32(96,116,120,255) : IM_COL32(56,78,85,255));
            }
        }
        const auto left=dyeColor(ink),right=gradient.fade ? dyeColor(ink,0) : dyeColor(alternate);
        draw->AddRectFilledMultiColor(a,b,left,right,right,left);
        if (IsItemHovered()) SetTooltip("Right-click a swatch for the end color. X swaps the two colors.");
        SameLine();
        Checkbox("Fade to clear",&gradient.fade);
        return;
    }
    const bool polygon=tool==Brush::Shape && (shape.kind==ShapeKind::Polygon || shape.kind==ShapeKind::Star);
    if (polygon) {
        SetNextItemWidth(-1);
        SliderInt("##points",&shape.sides,3,12,shape.kind==ShapeKind::Star ? "%d points" : "%d sides",ImGuiSliderFlags_AlwaysClamp);
    }
    const bool clone=tool==Brush::Retouch && retouchKind==RetouchKind::Clone;
    SetNextItemWidth(width-(clone ? 265 : 237));
    int size=pixel ? radius*2+1 : diameter;
    BeginDisabled(tool==Brush::Shape && filled);
    if (SliderInt("Size",&size,1,pixel ? 15 : 120,"%d px",ImGuiSliderFlags_AlwaysClamp)) {
        if (pixel) radius=size/2; else diameter=size;
    }
    EndDisabled();
    SameLine();
    Checkbox("Mirror",&mirror);
    if (tool==Brush::Shape) { SameLine(); Checkbox("Filled",&filled); }
    if (clone) {
        SameLine();
        if (Button(choosingSource?"Cancel":"Set source",{-1,0})) choosingSource=!choosingSource;
    }
}
} // namespace shipyard
