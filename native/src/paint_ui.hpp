#pragma once
#include "selection.hpp"
#include "layer_clipboard.hpp"
#include "layer_alignment.hpp"
#include "lettering.hpp"
#include "ink.hpp"
#include "dye.hpp"
#include <optional>

namespace shipyard {
enum class LayerAction { None, Copy, Paste, Transform, Recover, Finish, Revert, Group, Ungroup };

struct PaintTools {
    LayerClipboard clipboard;
    LayerTransform transform;
    LayerAlignment alignment;
    bool snap=true, guides=true;
    std::optional<LayerGrip> hotGrip;
    bool showOverhang=true;
    int overhangOpacity=50;
    LayerAction layerAction=LayerAction::None;
    bool layerCopied=false;
    const char* layerNotice="";
    PaintMode mode=PaintMode::Draw;
    SelectAction action=SelectAction::None;
    Selection selection;
    Lettering letters;
    InkStroke stroke;
    DyePicker picker;
    Brush priorTool=Brush::Paint;
    float fx=0,fy=0;
    int sail=0;
    bool naming=false;
    bool flag=false, grid=false, mirror=false, filled=false;
    Brush tool=Brush::Paint;
    int radius=1, diameter=18, preset=0, opacity=100;
    void adjustSize(const sea::Paint& art,int step) {
        if ((flag ? art.flag.current().style : art.sails[sail].current().style)==PaintStyle::Pixel)
            radius=std::clamp(radius+step,0,7);
        else diameter=std::clamp(diameter+step*(diameter>20 ? 4 : 1),1,120);
    }
    uint32_t ink=0xba2837, alternate=sea::bareCloth;
    int startX=-1, startY=-1, lastX=-1, lastY=-1;
    std::vector<uint32_t> under;
    int surface=-1, hoverX=-1, hoverY=-1;
    void release() { startX=lastX=surface=hoverX=hoverY=-1; under.clear(); }
    void cancel() {
        release();
        selection.dismiss();
        action=SelectAction::None;
        transform={};
        alignment={};
        hotGrip.reset();
        layerAction=LayerAction::None;
        layerNotice="";
    }
    void applyLayerAction(sea::Paint& paint);
    void transformPanel(sea::Paint& paint);
    void drawTransform(const sea::Paint& paint,float left,float right) const;
    void panel(sea::Paint& paint);
    void layers(sea::Paint& paint,int mastCount);
    static const char* sailName(int index) {
        constexpr const char* names[]={"Sail 1","Sail 2","Sail 3","Sail 4","Jib"};
        return names[index];
    }
};
}
