#include "paint_ui.hpp"
#include "paint_projection.hpp"
#include "ship_mesh.h"
#include "imgui_bgfx.h"

#include <imgui.h>
#include <cstdio>

namespace shipyard {
namespace {
constexpr ImU32 gold=IM_COL32(250,203,122,255), navy=IM_COL32(8,27,33,255);
constexpr uint32_t palette[]{
    sea::bareCloth,0xffffff,0x12101b,0x483435,0x0b4146,0x129884,0x96ddc3,0x4f913a,
    0x162952,0x2e72b8,0x8ac9ec,0x81478e,0xba2837,0xe7543e,0xed882b,0xffcf59
};
ImU32 swatch(uint32_t rgb) {
    return IM_COL32(rgb>>16,(rgb>>8)&255,rgb&255,255);
}

// Small previews from the actual tools. Cache once so opening the brush
// dropdown doesn't repeat all the grain and distance calculations.
void strokeSample(ImVec2 origin,PaintStyle style,int preset) {
    using namespace ImGui;
    static std::array<std::array<std::vector<uint32_t>,std::size(brushTips)>,4> samples;
    auto& pixels=samples[int(style)][preset];
    constexpr uint32_t bg=0x122737;
    if (pixels.empty()) {
        if (style==PaintStyle::Pixel) {
            sea::Painting<36> sample;
            sample.style=style;
            sample.solid(bg);
            paintStroke(sample,Brush::Paint,6,20,56,14,4,sea::bareCloth,false,false,preset);
            pixels=sample.pixels();
        } else {
            pixels.assign(64*36,bg);
            InkStroke stroke;
            stroke.start(pixels,64,36);
            auto y=[](int x){return 17+3*std::sin((x-6)*.12f);};
            for (int x=8;x<=56;x+=2)
                stroke.line(pixels,style,Brush::Paint,x-2,y(x-2),x,y(x),9,sea::bareCloth,false,false,preset,100);
        }
    }
    auto* d=GetWindowDrawList();
    for (int y=7;y<28;++y) for (int x=0;x<64;) {
        const auto c=pixels[y*64+x];
        int end=x+1;
        while (end<64 && pixels[y*64+end]==c) ++end;
        if (c!=bg) d->AddRectFilled({origin.x+x,origin.y+y-7},{origin.x+end,origin.y+y-6},swatch(c));
        x=end;
    }
}

template<int Rows>
void drawOnShip(PaintTools& tools,sea::LayerStack<Rows>& stack) {
    auto& cloth=stack.current();
    using namespace ImGui;
    const auto& io=GetIO();
    if (!IsMouseDown(ImGuiMouseButton_Left)) tools.release();
    tools.hoverX=tools.hoverY=-1;
    if (io.WantCaptureMouse || IsMouseDown(ImGuiMouseButton_Right)) {
        tools.lastX=-1;
        return;
    }

    const auto hit=ship_mesh::paintHit(io.MousePos.x,io.MousePos.y,tools.flag,cloth.scale(),tools.sail);
    if (hit.surface<0 || (tools.surface>=0 && hit.surface!=tools.surface)) {
        tools.lastX=-1;
        return;
    }
    tools.hoverX=hit.x;
    tools.hoverY=hit.y;
    SetMouseCursor(ImGuiMouseCursor_None);
    auto* d=GetForegroundDrawList();
    const bool press=IsMouseClicked(ImGuiMouseButton_Left);
    const bool dropper=tools.mode==PaintMode::Draw && tools.tool==Brush::Pick;
    if (dropper || (io.KeyAlt && tools.surface<0)) {
        // Sample unlit color, not the darkened RGB of a fold or a grid line.
        const uint32_t picked=stack.composite().pixels()[hit.y*cloth.width()+hit.x];
        d->AddCircleFilled(io.MousePos,11,swatch(picked));
        d->AddCircle(io.MousePos,12,navy,24,4);
        d->AddCircle(io.MousePos,12,IM_COL32_WHITE,24,1.5f);
        d->AddCircle(io.MousePos,1.8f,navy,12,1.5f);
        const float bx=io.MousePos.x+118<io.DisplaySize.x ? io.MousePos.x+19 : io.MousePos.x-110;
        const float by=std::max(io.MousePos.y-30,3.f);
        d->AddRectFilled({bx,by},{bx+91,by+27},navy,4);
        char code[12];
        std::snprintf(code,sizeof(code),"#%06X",unsigned(picked));
        d->AddText({bx+10,by+5},IM_COL32_WHITE,code);
        if (press) {
            tools.ink=picked;
            if (dropper) tools.tool=tools.priorTool;
        }
        return;
    }
    if (tools.mode==PaintMode::Select) {
        if (press) {
            tools.surface=hit.surface;
            tools.selection.press(hit.x,hit.y);
        }
        if (tools.surface>=0) tools.selection.drag(cloth,hit.x,hit.y);
        SetMouseCursor(tools.selection.contains(hit.x,hit.y) ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Arrow);
        return;
    }
    if (tools.mode==PaintMode::Text) {
        if (tools.letters.blank()) return;
        if (press) {
            tools.surface=hit.surface;
            tools.under=picture(cloth).pixels();
        }
        if (tools.surface>=0) {
            cloth.edit()=tools.under;
            tools.letters.stamp(cloth,hit.x,hit.y,tools.ink);
        } else {
            // Hovering must not dirty a drawing or consume undo history.
            auto proof=picture(cloth);
            tools.letters.stamp(proof,hit.x,hit.y,tools.ink);
            sea::Paint image;
            if constexpr (Rows==36) {
                image.flag=stack;
                image.flag.current()=std::move(proof);
            } else {
                image.sails[tools.sail]=stack;
                image.sails[tools.sail].current()=std::move(proof);
            }
            ship_mesh::paintPreview(std::move(image));
        }
        return;
    }
    const auto brush=tools.tool;
    const bool pixel=cloth.style==PaintStyle::Pixel;
    const float diameter=(brush==Brush::Fill || brush==Brush::Pencil) ? 1 :
                         pixel ? tools.radius*2+1 : tools.diameter;
    const float r=std::max(5.f,diameter*.5f*hit.scale);
    const auto color=brush==Brush::Erase ? sea::bareCloth : tools.ink;
    d->AddCircle(io.MousePos,r,navy,32,4);
    d->AddCircle(io.MousePos,r,IM_COL32_WHITE,32,1);
    d->AddCircleFilled(io.MousePos,2,swatch(color));
    const bool shape=brush==Brush::Line || brush==Brush::Box || brush==Brush::Oval;
    if (press) {
        tools.surface=hit.surface;
        tools.startX=tools.lastX=hit.x;
        tools.startY=tools.lastY=hit.y;
        tools.fx=hit.fx;
        tools.fy=hit.fy;
        if (!pixel && brush!=Brush::Fill)
            tools.stroke.start(picture(cloth).pixels(),cloth.width(),cloth.height());
        else if (shape || tools.opacity<100) tools.under=picture(cloth).pixels();
    } else if (tools.surface<0 || brush==Brush::Fill) return;

    int endX=hit.x,endY=hit.y;
    if (shape && io.KeyShift)
        constrainShape(brush,tools.startX,tools.startY,endX,endY,cloth.height(),cloth.width());
    if (pixel || brush==Brush::Fill) {
        const int x=tools.lastX<0 ? hit.x : tools.lastX;
        const int y=tools.lastX<0 ? hit.y : tools.lastY;
        if (!shape && !press && x==hit.x && y==hit.y) return;
        if (shape) cloth.edit()=tools.under;
        paintStroke(cloth,brush,shape ? tools.startX : x,shape ? tools.startY : y,endX,endY,
                    tools.radius,tools.ink,tools.mirror,tools.filled,tools.preset,tools.opacity,tools.under);
    } else {
        if (!shape && !press && tools.fx==hit.fx && tools.fy==hit.fy) return;
        if (!cloth.painted()) cloth=picture(cloth);
        const bool snap=shape && io.KeyShift;
        const bool restart=!shape && tools.lastX<0;
        tools.stroke.line(cloth.edit(),cloth.style,brush,
                          snap ? tools.startX : restart ? hit.fx : tools.fx,
                          snap ? tools.startY : restart ? hit.fy : tools.fy,
                          snap ? endX : hit.fx,snap ? endY : hit.fy,
                          diameter,tools.ink,tools.mirror,tools.filled,tools.preset,tools.opacity);
        if (!shape) { tools.fx=hit.fx; tools.fy=hit.fy; }
    }
    tools.lastX=hit.x;
    tools.lastY=hit.y;
}
// A multi-selection has its own tools. Brush strokes and imported images
// require an explicit single row so the receiving layer is unambiguous.
void selectionPanel(PaintTools& tools,auto& stack) {
    using namespace ImGui;
    const auto bits=stack.mask();
    const int n=stack.count();
    int locks=0;
    for (int i=0;i<int(stack.layers.size());++i)
        if ((bits&(1u<<i)) && stack.locked(i)) ++locks;
    Separator();
    const int group=stack.selectedGroup();
    if (group) TextColored({.98f,.79f,.45f,1},"%s    %d layers",stack.groupName(group).c_str(),n);
    else TextColored({.98f,.79f,.45f,1},"%d LAYERS SELECTED",n);
    if (stack.groupLocked(group))
        TextColored({1,.75f,.46f,1},"Unlock the group to edit its layers.");
    else if (locks) TextColored({1,.75f,.46f,1},"%d locked    Locked layers stay in place.",locks);
    if (!stack.groupVisible(group))
        TextColored({1,.75f,.46f,1},"Use the group eye to show its layers.");
    TextWrapped("Move, turn or scale these layers together. Copy them to any sail or flag to keep their spacing.");
    BeginDisabled(!stack.canTransform());
    PushStyleColor(ImGuiCol_Button,ImVec4(.11f,.47f,.46f,1));
    if (Button("Transform selection    [Ctrl+T]",{-1,32})) tools.layerAction=LayerAction::Transform;
    PopStyleColor();
    EndDisabled();
    const auto half=std::floor((GetContentRegionAvail().x-GetStyle().ItemSpacing.x)/2);
    BeginDisabled(!stack.canRegroup());
    if (Button(stack.grouped() ? "Ungroup" : "Group   [Ctrl+G]",{half,0}))
        tools.layerAction=stack.grouped() ? LayerAction::Ungroup : LayerAction::Group;
    EndDisabled();
    SameLine();
    if (Button("Copy layers  [Ctrl+C]",{-1,0})) tools.layerAction=LayerAction::Copy;
    const std::string editLabel="Edit only   "+stack.selected().name+"###single";
    if (Button(editLabel.c_str(),{-1,0})) {
        stack.select(stack.active,false,false,true);
        tools.cancel();
    }
    if (IsItemHovered()) SetTooltip("Keep the group together and work on %s.",stack.selected().name.c_str());
    Separator();
    TextDisabled("Ctrl + click    Add or remove one row");
    TextDisabled("Shift + click   Select a range");
    TextDisabled("Alt + click     Edit a single member");
    TextDisabled("Drop a header on another to nest it.");
    if (tools.layerNotice[0]) TextColored({1,.75f,.46f,1},"%s",tools.layerNotice);
    else if (tools.clipboard.count()>1) TextDisabled("Copied   %d layers",tools.clipboard.count());
    else if (tools.clipboard.ready()) TextDisabled("Copied   %.24s",tools.clipboard.name.c_str());
    Checkbox("Grid",&tools.grid);
    ship_mesh::paintGrid(tools.grid);
}
} // namespace

void PaintTools::panel(sea::Paint& paint) {
    using namespace ImGui;
    applyLayerAction(paint);
    if (transform.active()) {
        transformPanel(paint);
        return;
    }
    if ((flag ? paint.flag.count() : paint.sails[sail].count())>1) {
        action=SelectAction::None;
        if (flag) selectionPanel(*this,paint.flag);
        else selectionPanel(*this,paint.sails[sail]);
        applyLayerAction(paint);
        return;
    }
    const float w=GetContentRegionAvail().x;
    constexpr const char* names[]={"Pencil","Brush","Eraser","Bucket","Eyedropper","Line","Rectangle","Ellipse"};
    PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,5});
    const auto buttonWidth=std::floor((w-12)/4);
    PushStyleVar(ImGuiStyleVar_FramePadding,{2,5});
    auto& canvas=paint.sails[sail];
    const bool editable=flag ? paint.flag.editable() : canvas.editable();
    const bool styleLocked=flag ? paint.flag.hasLocks() : canvas.hasLocks();
    if (!editable) cancel();
    BeginDisabled(!editable);
    auto style=flag ? paint.flag.current().style : canvas.current().style;
    constexpr const char* media[]={"Ink","Watercolor","Bristle","Pixel"};
    constexpr const char* help[]={
        "Smooth, solid ink with clean edges.",
        "Soft watercolor with pigment pooling around the edges.",
        "Dry brush with visible bristle marks.",
        "64 pixels across. Switching to Pixel reduces detail. Undo restores the original."};
    BeginDisabled(styleLocked);
    for (int i=0;i<4;++i) {
        if (i) SameLine();
        const auto origin=GetCursorScreenPos();
        const bool selected=style==PaintStyle(i);
        const bool choose=InvisibleButton(media[i],{buttonWidth,46});
        auto* draw=GetWindowDrawList();
        draw->AddRectFilled(origin,{origin.x+buttonWidth,origin.y+46},GetColorU32(
            IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_FrameBg),4);
        strokeSample({origin.x+(buttonWidth-64)/2,origin.y+2},PaintStyle(i),0);
        draw->AddText({origin.x+(buttonWidth-CalcTextSize(media[i]).x)/2,origin.y+25},
                      selected ? gold : IM_COL32_WHITE,media[i]);
        if (selected) draw->AddRect(origin,{origin.x+buttonWidth,origin.y+46},gold,4,1.5f);
        if (IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
            SetTooltip("%s",styleLocked ? "Unlock all layers before changing the cloth medium." : help[i]);
        if (choose && !selected) {
            cancel();
            style=PaintStyle(i);
            if (flag) paint.flag.setStyle(style); else canvas.setStyle(style);
        }
    }
    EndDisabled();
    // Brush, lettering and selection tools operate on a cloth-sized view.
    // Commit only changed texels back into a transformed source.
    const auto beforeSail=canvas.current();
    const auto beforeFlag=paint.flag.current();
    auto replaceLayer=[&] {
        cancel();
        if (flag) paint.flag.selected().placement.reset();
        else canvas.selected().placement.reset();
    };
    const bool pixel=style==PaintStyle::Pixel;
    const int cols=flag ? paint.flag.current().width() : canvas.current().width();
    const int rows=flag ? paint.flag.current().height() : canvas.current().height();
    auto chooseTool=[&](Brush next) {
        cancel();
        if (next==Brush::Pick && tool!=Brush::Pick) priorTool=tool;
        mode=PaintMode::Draw;
        tool=next;
    };
    for (int i=0; i<8; ++i) {
        if (i%4) SameLine();
        const bool active=mode==PaintMode::Draw && tool==Brush(i);
        if (active) PushStyleColor(ImGuiCol_Button,ImVec4(0.12f,0.51f,0.47f,1));
        if (Button(names[i],{buttonWidth,28})) chooseTool(Brush(i));
        if (Brush(i)==Brush::Pick && IsItemHovered()) SetTooltip("Sample the dye under the pointer, or Alt-click with any tool.");
        if (active) PopStyleColor();
    }
    auto toggle=[&](PaintMode value,const char* label) {
        const bool on=mode==value;
        if (on) PushStyleColor(ImGuiCol_Button,ImVec4(0.12f,0.51f,0.47f,1));
        if (Button(label,{std::floor((w-16)/5),26})) {
            cancel();
            mode=on ? PaintMode::Draw : value;
        }
        if (on) PopStyleColor();
    };
    auto command=[&](SelectAction use,const char* label,bool enabled=true,int count=5) {
        BeginDisabled(!enabled);
        if (Button(label,{std::floor((w-4*(count-1))/count),26})) action=use;
        EndDisabled();
    };
    toggle(PaintMode::Select,"Select");
    SameLine();
    toggle(PaintMode::Text,"Text");
    SameLine();
    command(SelectAction::Copy,"Copy",selection.active());
    SameLine();
    command(SelectAction::Cut,"Cut",selection.active());
    SameLine();
    command(SelectAction::Paste,"Paste",!selection.clipboard.empty());
    if (action==SelectAction::All || (action==SelectAction::Paste && !selection.clipboard.empty()))
        mode=PaintMode::Select;
    if (mode==PaintMode::Select) {
        command(SelectAction::All,"All",true,6);
        SameLine();
        command(SelectAction::FlipH,"Flip H",selection.active(),6);
        SameLine();
        command(SelectAction::FlipV,"Flip V",selection.active(),6);
        SameLine();
        command(SelectAction::Rotate,"Rotate",selection.active(),6);
        SameLine();
        command(SelectAction::Delete,"Delete",selection.active(),6);
        SameLine();
        command(SelectAction::Done,"Done",true,6);
        if (selection.active() && (action==SelectAction::Copy || action==SelectAction::Cut)) layerCopied=false;
        if (flag) selection.apply(paint.flag.current(),action); else selection.apply(canvas.current(),action);
        if (action==SelectAction::Done) mode=PaintMode::Draw;
    }
    action=SelectAction::None;
    PopStyleVar();
    if (mode==PaintMode::Text) letters.panel(style);
    if (mode==PaintMode::Select) {
        BeginDisabled(!selection.active());
        int width=std::max(1,selection.w),height=std::max(1,selection.h);
        const auto length=std::floor((w-144)/2);
        SetNextItemWidth(length);
        const bool resizeX=SliderInt("##width",&width,1,cols,"W  %d px",ImGuiSliderFlags_AlwaysClamp);
        SameLine();
        SetNextItemWidth(length);
        const bool resizeY=SliderInt("##height",&height,1,rows,"H  %d px",ImGuiSliderFlags_AlwaysClamp);
        if (resizeX || resizeY) {
            if (flag) selection.resize(paint.flag.current(),width,height); else selection.resize(canvas.current(),width,height);
        }
        EndDisabled();
        SameLine();
        bool transparent=selection.transparent;
        if (Checkbox("Transparent",&transparent)) {
            if (flag) selection.setTransparent(paint.flag.current(),transparent);
            else selection.setTransparent(canvas.current(),transparent);
        }
        if (IsItemHovered()) SetTooltip("Skip bare cloth when moving or pasting a design.");
    }
    if (mode==PaintMode::Draw) {
        SetNextItemWidth(w-216);
        if (BeginCombo("##tip",brushTips[preset].name,ImGuiComboFlags_HeightLarge)) {
            for (int i=0;i<int(std::size(brushTips));++i) {
                auto a=GetCursorScreenPos();
                if (Selectable(brushTips[i].name,i==preset,0,{0,20})) {
                    preset=i;
                    tool=Brush::Paint;
                    if (i>0) { radius=std::max(radius,3); diameter=std::max(diameter,18); }
                }
                strokeSample({a.x+w-296,a.y},style,i);
            }
            EndCombo();
        }
        if (IsItemHovered()) SetTooltip("Brush tips adapted from MyPaint Brushes (CC0).");
        SameLine();
        SetNextItemWidth(-73);
        SliderInt("Opacity",&opacity,1,100,"%d%%",ImGuiSliderFlags_AlwaysClamp);
        SetNextItemWidth(w-237);
        int size=pixel ? radius*2+1 : diameter;
        BeginDisabled(tool==Brush::Pencil || tool==Brush::Pick || tool==Brush::Fill);
        if (SliderInt("Size",&size,1,pixel ? 15 : 120,"%d px",ImGuiSliderFlags_AlwaysClamp)) {
            if (pixel) radius=size/2; else diameter=size;
        }
        EndDisabled();
        SameLine();
        Checkbox("Mirror",&mirror);
        SameLine();
        BeginDisabled(tool!=Brush::Box && tool!=Brush::Oval);
        Checkbox("Filled",&filled);
        EndDisabled();
    }

    const float side=std::floor((w-60)/16);
    for (int i=0; i<16; ++i) {
        if (i) SameLine();
        PushID(i);
        const auto a=GetCursorScreenPos();
        if (InvisibleButton("dye",{side,side})) ink=palette[i];
        if (IsItemClicked(ImGuiMouseButton_Right)) alternate=palette[i];
        if (IsItemHovered(ImGuiHoveredFlags_DelayNormal)) SetTooltip("Left click for ink. Right click for the second color.");
        auto* d=GetWindowDrawList();
        d->AddRectFilled(a,{a.x+side,a.y+side},swatch(palette[i]),2);
        if (ink==palette[i] || IsItemHovered()) {
            d->AddRect({a.x-1,a.y-1},{a.x+side+1,a.y+side+1},gold,2,2);
            if (ink==palette[i]) {
                const auto mid=ImVec2(a.x+side/2,a.y+side/2);
                d->AddCircleFilled(mid,4,navy);
                d->AddCircleFilled(mid,2,IM_COL32_WHITE);
            }
        }
        PopID();
    }
    if (picker.panel(ink,w-280)) chooseTool(Brush::Pick);
    SameLine();
    const auto second=GetCursorScreenPos();
    if (Button("  X##swap",{41,26})) std::swap(ink,alternate);
    GetWindowDrawList()->AddRectFilled({second.x+4,second.y+5},{second.x+19,second.y+21},swatch(alternate),2);
    if (IsItemHovered()) SetTooltip("Swap colors [X]. Right click a swatch to set the second color.");
    SameLine();
    Checkbox("Grid",&grid);
    ship_mesh::paintGrid(grid);
    SameLine();
    if (Button("Solid")) {
        replaceLayer();
        if (flag) paint.flag.current().solid(ink); else canvas.current().solid(ink);
    }
    if (IsItemHovered()) SetTooltip("Cover this layer with the selected color.");
    SameLine();
    if (Button("Original")) {
        replaceLayer();
        if (flag) { paint.flag.current()={}; paint.flag.current().style=style; }
        else {
            canvas.current()={};
            canvas.current().style=style;
            if (sail==sea::jibIndex) canvas.current().stencilId=Pattern::Plain;
        }
    }
    if (IsItemHovered()) SetTooltip("Restore the ship's original design on this layer.");
    constexpr Pattern patterns[]={Pattern::Kraken,Pattern::Skull,Pattern::Sunset,Pattern::Wave,
                                 Pattern::Rose,Pattern::Compass,Pattern::Cross};
    constexpr const char* designs[]={"Kraken","Skull","Sunset","Wave","Rose","Compass","Cross"};
    const float tile=std::floor((w-24)/7);
    for (int i=0;i<7;++i) {
        if (i) SameLine();
        const auto a=GetCursorScreenPos();
        if (InvisibleButton(designs[i],{tile,tile})) {
            replaceLayer();
            if (flag) paint.flag.current()=stencil<36>(patterns[i],style);
            else canvas.current()=stencil<64>(patterns[i],style);
        }
        auto* draw=GetWindowDrawList();
        draw->AddImageRounded(imgui_bgfx::imageId(ship_mesh::motifThumbnail(patterns[i],style)),a,
                              {a.x+tile,a.y+tile},{0,0},{1,1},IM_COL32_WHITE,4);
        if (IsItemHovered() || (flag ? paint.flag.current().stencilId : canvas.current().stencilId)==patterns[i])
            draw->AddRect(a,{a.x+tile,a.y+tile},gold,4,2.f);
        if (IsItemHovered()) SetTooltip("Replace this layer with %s in %s",designs[i],media[int(style)]);
    }

    EndDisabled();
    if (editable) {
        if (flag) drawOnShip(*this,paint.flag); else drawOnShip(*this,canvas);
        if (!(flag ? paint.flag.selected().updateInk(beforeFlag) : canvas.selected().updateInk(beforeSail))) {
            cancel();
            layerNotice="Use a new layer for this mark.";
        }
    }
    if (!editable) {
        auto reason=[](const auto& stack) {
            const auto& layer=stack.selected();
            if (stack.groupLocked(layer.group)) return "Unlock the group to edit this layer.";
            if (layer.locked) return "Click the padlock to edit this layer.";
            if (!stack.groupVisible(layer.group)) return "Click the group eye to show this layer.";
            if (!layer.visible) return "Click the crossed eye to show this layer.";
            return "Raise layer opacity to paint.";
        };
        TextColored({1,.75f,.46f,1},"%s",flag ? reason(paint.flag) : reason(canvas));
    }
    else if (mode==PaintMode::Select) {
        if (selection.active()) {
            ship_mesh::paintSelection(selection.x,selection.y,selection.w,selection.h);
            TextColored({0.5f,0.93f,0.79f,1},"%d x %d    Drag inside to move.",selection.w,selection.h);
        } else TextDisabled("Drag across the cloth to select.");
    } else if (mode==PaintMode::Text) TextDisabled("Click to stamp. Drag to position.");
    else if (tool==Brush::Pick) TextDisabled("Click a dye color to sample its hex code.");
    else if (tool==Brush::Line) TextDisabled("Hold Shift to snap to 45 degrees.");
    else if (tool==Brush::Oval || tool==Brush::Box) TextDisabled(tool==Brush::Oval ?
        "Hold Shift for a circle." : "Hold Shift for a square.");
    else TextColored({0.5f,0.93f,0.79f,1},"Painting %s  /  %s",flag ? "Flag" : sailName(sail),
                     (flag ? paint.flag.layers[paint.flag.active].name : canvas.layers[canvas.active].name).c_str());
    PopStyleVar();
}

} // namespace shipyard
