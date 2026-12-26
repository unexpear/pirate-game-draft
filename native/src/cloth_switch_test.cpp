#include "editor_draft.hpp"
#include "paint_ui.hpp"
#include "lofting.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* message) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",message);
        if (!ok) ++failed;
    };
    EditorDraft draft;
    draft.tool=4;
    auto& plan=draft.plan;
    threeMaster(plan);
    plan.masts.push_back({.76,8,4});
    auto& art=plan.paint;
    art.sails[2].setStyle(PaintStyle::Pixel);
    art.flag.setStyle(PaintStyle::Pixel);
    PaintTools tools;
    tools.chooseTool(Brush::Retouch);
    tools.ink=0x156827;
    tools.opacity=36;
    std::array<PaintView,clothCount> views;
    std::array<std::vector<uint8_t>,clothCount> masks;
    for (int i=0;i<clothCount;++i) {
        tools.switchCloth(i);
        check(!tools.selection.active() && !tools.retouch.hasSource() && tools.view==PaintView{},
              "A new cloth has an empty selection, no sample and a fitted view");
        tools.view.scroll(i+1,710,365,1280,720,149);
        tools.view.pan(10*i,-8*i,1280,720,149);
        tools.view.orbit.drag(22*i,4*i);
        views[i]=tools.view;
        tools.retouch.setSource(i+1,i+8);
        auto draw=[&](auto& layer) {
            auto& area=tools.selection;
            area.shape=SelectionShape::Ellipse;
            area.press(layer,2+i,15,i==jibIndex);
            area.drag(layer,12+i,25);
            masks[i]=area.clothMask(layer.width(),layer.height());
        };
        if (tools.flag) draw(art.flag.current());
        else draw(art.sails[i].current());
    }
    auto matches=[&](const PaintTools& p,int id) {
        const int width=p.flag ? art.flag.current().width() : art.sails[p.sail].current().width();
        const int height=p.flag ? art.flag.current().height() : art.sails[p.sail].current().height();
        return p.view==views[id] && p.retouch.anchor()==std::pair{id+1,id+8} &&
               p.selection.clothMask(width,height)==masks[id];
    };
    const auto last=tools.stamp();
    check(!tools.switchCloth(flagIndex) && !tools.switchCloth(-1) && !tools.switchCloth(clothCount) &&
          tools.stamp()==last,"Re-clicking the active cloth leaves its tools intact");
    for (int i:{2,0,flagIndex,3,1,jibIndex,0}) {
        tools.switchCloth(i);
        check(matches(tools,i) && tools.opacity==36 && tools.tool==Brush::Retouch && tools.ink==0x156827,
              "Each cloth restores its own view, selection and clone point with the shared brush");
    }
    tools.selection.apply(art.sails[0].current(),SelectAction::Copy);
    tools.selection.freeze();
    const auto copied=tools.selection.clipboard.pixels;
    tools.switchCloth(2);
    check(!copied.empty() && tools.selection.clipboard.pixels==copied && tools.selection.clipboardScale==8 &&
          tools.parked[0].selection.clipboard.empty(),"A single shared clipboard crosses resolutions");
    draft.sail=tools.sail;
    draft.paintView=tools.view;
    draft.painter=tools.session();
    const auto bytes=draft.encode();
    EditorDraft loaded;
    if (bytes.empty() || !loaded.decode(bytes) || !loaded.painter) {
        std::puts("FAIL: Six-cloth draft failed to load");
        return 1;
    }
    check(loaded.encode()==bytes,"All six cloths have a stable draft encoding");
    PaintTools restored;
    restored.sail=loaded.sail;
    restored.view=loaded.paintView;
    restored.restoreSession(*loaded.painter);
    bool complete=true;
    for (int i=0;i<clothCount;++i) {
        restored.switchCloth(i);
        complete&=matches(restored,i) && restored.selection.clipboard.pixels==copied;
    }
    check(complete,"The restored editor can visit every cloth with its original state and clipboard");
    restored.view={};
    restored.selection.dismiss();
    restored.retouch.reset();
    restored.switchCloth(0);
    check(matches(restored,0),"Fit and deselect affect only one cloth");
    restored.switchCloth(flagIndex);
    check(!restored.selection.active() && !restored.retouch.hasSource() && restored.view==PaintView{},
          "A cleared selection or anchor cannot reappear on a later visit");

    auto broken=bytes;
    const auto at=broken.find("PS2");
    if (at==broken.npos) return 1;
    auto reject=[&](std::string bad){return !loaded.decode(bad) && loaded.encode()==bytes;};
    broken[at+4]=char(draft.sail);
    check(reject(broken),"A parked record cannot overwrite the active cloth");
    broken=bytes;
    broken[at+5]=11;
    check(reject(broken),"A parked outline cannot be applied to a different layer");
    broken=bytes;
    std::fill_n(broken.begin()+at+6,4,char(255));
    check(reject(broken),"An invalid inactive camera is rejected atomically");
    broken=bytes;
    broken[at+3]=char(clothCount);
    check(reject(broken),"Excess cloth records are rejected");
    auto invalid=draft;
    invalid.plan.masts.pop_back();
    check(invalid.encode().empty(),"A draft cannot keep parked selections on nonexistent sails");

    PaintTools patch;
    auto& sail=art.sails[0].current();
    sail.solid(0xfdb654);
    patch.selection.press(sail,12,12);
    patch.selection.drag(sail,51,51);
    patch.selection.apply(sail,SelectAction::Copy);
    patch.switchCloth(flagIndex);
    auto& flag=art.flag.current();
    flag.solid(0x102837);
    patch.selection.apply(flag,SelectAction::Paste);
    const int x=patch.selection.x,y=patch.selection.y;
    patch.switchCloth(jibIndex);
    patch.chooseTool(Brush::Paint);
    PaintSession withPaste;
    const auto parkedPaste=patch.session().encode(art,false,jibIndex);
    if (parkedPaste.empty() || !withPaste.decode(parkedPaste,art,false,jibIndex)) {
        std::puts("FAIL: Could not restore a floating paste on an inactive flag");
        return 1;
    }
    patch.restoreSession(std::move(withPaste));
    patch.switchCloth(flagIndex);
    patch.selection.press(flag,x,y);
    patch.selection.drag(flag,1,1);
    check(patch.mode==PaintMode::Select && flag.pixels()[y*64+x]==0x102837 && flag.pixels()[65]==0xfdb654,
          "A parked paste still moves cleanly after switching tools and reopening the draft");

    tools.switchCloth(0);
    auto changed=plan;
    changed.paint.sails[1].current().solid(0x123456);
    tools.reconcile(plan,changed);
    tools.switchCloth(1);
    check(!tools.selection.active() && !tools.retouch.hasSource() && tools.view==views[1],
          "Undoing to different target artwork drops stale patches but retains the view");
    tools.switchCloth(0);
    check(matches(tools,0),"Unchanged artwork keeps its region during history navigation");
    tools.copyToSails(art,4);
    tools.switchCloth(jibIndex);
    check(!tools.selection.active() && !tools.retouch.hasSource() && tools.view==views[jibIndex],
          "Copy to all replaces the recipients' artwork without copying the source camera");
    tools.switchCloth(0);
    check(matches(tools,0),"Copy to all leaves the source selection untouched");

    ShipConfig original;
    threeMaster(original);
    PaintTools rig;
    rig.retouch.setSource(41,42);
    rig.view=views[0];
    auto moved=original;
    const int index=placeMast(moved,0,9.1,.01,false);
    rig.reconcile(original,moved);
    check(index==1 && rig.sail==1 && rig.view==views[0] && rig.retouch.sourceX()==41,
          "A moved mast carries its cloth memory when crossing another mast");
    auto added=moved;
    const int insert=placeMast(added,-1,5.4,.01,false);
    rig.reconcile(moved,added);
    check(insert==0 && rig.sail==2 && rig.retouch.sourceX()==41,
          "Inserting a mast shifts the original cloth state");
    rig.switchCloth(0);
    check(!rig.retouch.hasSource() && rig.view==PaintView{},"A new mast starts clean");
    rig.reconcile(added,moved);
    rig.switchCloth(1);
    check(rig.retouch.sourceX()==41 && rig.view==views[0],"Removing a mast shifts the surviving cloths back");
    rig.resetCloths();
    rig.switchCloth(1);
    check(!rig.retouch.hasSource() && rig.view==PaintView{},"Opening another ship clears parked cloth states");

    auto shortened=original;
    shortened.masts.erase(shortened.masts.begin());
    rig.view=views[1];
    rig.retouch.setSource(22,33);
    rig.reconcile(shortened,original,true);
    check(rig.sail==1 && rig.view==views[1] && rig.retouch.anchor()==std::pair{22,33},
          "Loading the sample rig preserves artwork and views by sail number");

    auto spaced=original;
    spaced.masts={{.375,7,4},{.5,7,4},{.625,7,4}};
    auto shifted=spaced;
    for (auto& mast:shifted.masts) mast.u+=.125;
    rig.reconcile(spaced,shifted,true);
    check(rig.sail==1 && rig.view==views[1],"Shifting the whole rig keeps the views in order");
    // Dragging the last mast past the others can produce exactly the same
    // mast coordinates as a balance adjustment in the opposite direction.
    rig.reconcile(shifted,spaced);
    check(rig.sail==2 && rig.view==views[1],"Crossing identical masts still carries the original view");
    return failed ? 1 : 0;
}
