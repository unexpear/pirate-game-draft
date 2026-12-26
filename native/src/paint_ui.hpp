#pragma once
#include "paint_session.hpp"
#include "layer_clipboard.hpp"
#include "layer_alignment.hpp"
#include "ink.hpp"
#include <optional>

namespace sea {struct ShipConfig;}

namespace shipyard {
enum class LayerAction { None, Copy, Paste, Transform, Recover, Finish, Revert, Group, Ungroup };

struct PaintTools : PaintOptions {
    LayerClipboard clipboard;
    LayerTransform transform;
    LayerAlignment alignment;
    std::optional<LayerGrip> hotGrip;
    LayerAction layerAction=LayerAction::None;
    bool layerCopied=false;
    const char* layerNotice="";
    SelectAction action=SelectAction::None;
    Selection selection;
    SelectionDrag selecting;
    InkStroke stroke;
    RetouchStroke retouch;
    std::optional<sea::Paint> proof;
    float fx=0,fy=0;
    int sail=0;
    bool naming=false;
    bool flag=false, resumePopup=false;
    PaintView view;
    ClothMemories parked{};
    LayerMemories layerMemories;
    uint64_t parkedRevision=0;
    int clothIndex() const {return flag ? flagIndex : sail;}
    template<int Rows> static uint64_t layerTarget(const sea::LayerStack<Rows>& stack) {
        return stack.count()==1 && stack.editable() ? stack.selected().editorId : 0;
    }
    template<int Rows> void changeLayer(uint64_t previous,const sea::LayerStack<Rows>& stack,
                                        bool keepTransform=false) {
        changeLayer(previous,layerTarget(stack),keepTransform);
    }
    bool switchCloth(int target);
    void resetCloths();
    void copyToSails(sea::Paint& paint,int mastCount);
    SailChange reconcile(const sea::ShipConfig& before,const sea::ShipConfig& after,
                         bool keepOrder=false,const SailChange& returning={});
    void adjustSize(const sea::Paint& art,int step) {
        if ((flag ? art.flag.current().style : art.sails[sail].current().style)==PaintStyle::Pixel)
            radius=std::clamp(radius+step,0,7);
        else diameter=std::clamp(diameter+step*(diameter>20 ? 4 : 1),1,120);
    }
    int startX=-1, startY=-1, lastX=-1, lastY=-1;
    std::vector<uint32_t> under;
    int surface=-1, hoverX=-1, hoverY=-1;
    void release() {
        startX=lastX=surface=hoverX=hoverY=-1;
        under.clear();
        selecting.end();
        retouch.end();
    }
    // A lifted patch becomes a paint mask when switching drawing tools.
    void switchMode(PaintMode next) {
        release();
        selection.freeze();
        choosingSource=false;
        mode=next;
    }
    void chooseTool(Brush next) {
        if (next==Brush::Pick && tool!=Brush::Pick) priorTool=tool;
        switchMode(PaintMode::Draw);
        tool=next;
    }
    void chooseSelection(SelectionShape next) {
        switchMode(PaintMode::Select);
        selection.shape=next;
    }
    void pause() {
        release();
        choosingSource=false;
        adjusting=showOriginal=resumePopup=false;
        picker.open=false;
        proof.reset();
        action=SelectAction::None;
        transform={};
        alignment={};
        hotGrip.reset();
        layerAction=LayerAction::None;
        layerNotice="";
    }
    void cancel() {
        pause();
        selection.dismiss();
        retouch.reset();
    }
    PainterStamp stamp() const {return {*this,retouch.anchor(),selection.stamp(),view,parkedRevision};}
    PaintSession session() const {return {*this,retouch.anchor(),selection,parked,layerMemories};}
    void restoreSession(PaintSession session) {
        cancel();
        static_cast<PaintOptions&>(*this)=session.options;
        selection=std::move(session.selection);
        parked=std::move(session.parked);
        layerMemories=std::move(session.layerMemories);
        parkedRevision=0;
        retouch.setSource(session.source.first,session.source.second);
        resumePopup=adjusting || picker.open;
        // A draft with a copied pixel patch should paste that patch next.
        // Keep the independent layer clipboard for cross-ship copying.
        layerCopied=selection.clipboard.empty() && clipboard.ready();
        naming=false;
    }
    void applyLayerAction(sea::Paint& paint);
    void transformPanel(sea::Paint& paint);
    void drawTransform(const sea::Paint& paint,float left,float right) const;
    void panel(sea::Paint& paint);
    bool adjustmentPanel(sea::Paint& paint);
    void toolSettings(float width,bool pixel);
    void layers(sea::Paint& paint,int mastCount);
    static const char* sailName(int index) {
        constexpr const char* names[]={"Sail 1","Sail 2","Sail 3","Sail 4","Jib"};
        return names[index];
    }
private:
    void changeLayer(uint64_t previous,uint64_t next,bool keepTransform);
    void storeRegion(uint64_t id,Selection& area,std::pair<int,int> source);
    void takeRegion(uint64_t id,Selection& area,std::pair<int,int>& source);
    void park();
    void resume();
};
}
