#include "editor_draft.hpp"
#include "lofting.hpp"
#include "paint_ui.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
        if (!ok) ++failed;
    };
    EditorDraft draft;
    draft.tool=4;
    draft.mast=1;
    auto& plan=draft.plan;
    threeMaster(plan);
    PaintTools tools;
    auto capture=[&] {
        return EditorEdit{plan,draft.build.tradition,draft.rib,draft.mast,draft.board,
                          tools.sail,tools.flag,tools.transform};
    };
    auto seek=[&](auto& from,auto& to) {
        if (from.empty()) return false;
        auto state=std::move(from.back());
        from.pop_back();
        to.push_back(capture());
        to.back().sails=tools.reconcile(plan,state.plan,false,state.sails);
        plan=std::move(state.plan);
        draft.build.start(makeShipFromConfig(plan),state.method);
        draft.mast=state.mast;
        tools.switchCloth(state.flag ? flagIndex : state.sail);
        if (state.flag) tools.sail=state.sail;
        return true;
    };
    auto reopen=[&] {
        draft.sail=tools.sail;
        draft.flag=tools.flag;
        draft.paintView=tools.view;
        draft.painter=tools.session();
        const auto bytes=draft.encode();
        bool shortened=false;
        check(bytes.starts_with("ED4 ") && draft.encodeRecovery(shortened)==bytes && !shortened,
              "Manual save and autosave preserve the same complete sail history");
        EditorDraft loaded;
        if (bytes.empty()) { std::puts("FAIL: Could not encode the draft history"); return false; }
        if (!loaded.decode(bytes) || !loaded.painter) { std::puts("FAIL: Could not reopen the draft"); return false; }
        if (loaded.encode()!=bytes) { std::puts("FAIL: Draft changed on reload"); return false; }
        draft=std::move(loaded);
        tools=PaintTools{};
        tools.sail=draft.sail;
        tools.flag=draft.flag;
        tools.view=draft.paintView;
        tools.restoreSession(std::move(*draft.painter));
        return true;
    };

    // Paste a shaped patch with a contrasting background onto the middle sail.
    for (int i=0;i<3;++i) plan.paint.sails[i].setStyle(PaintStyle::Pixel);
    auto& area=tools.selection;
    auto& source=plan.paint.sails[0].current();
    source.solid(0xff8800);
    tools.chooseSelection(SelectionShape::Ellipse);
    area.press(source,5,5);
    area.drag(source,15,15);
    area.apply(source,SelectAction::Copy);
    area.freeze();
    tools.switchCloth(2);
    tools.retouch.setSource(3,4);
    tools.switchCloth(1);
    auto& middle=plan.paint.sails[1].current();
    middle.solid(0x123456);
    area.apply(middle,SelectAction::Paste);
    const auto mask=area.clothMask(64,64);
    const int x=area.x+5,y=area.y+5;
    tools.retouch.setSource(23,16);
    tools.view.scroll(5,610,380,1280,720,149);
    tools.view.pan(-32,45,1280,720,149);
    tools.view.orbit.drag(52,17);
    const auto view=tools.view;

    draft.undo.push_back(capture());
    plan.paint.removeSail(1,3);
    plan.masts.erase(plan.masts.begin()+1);
    draft.undo.back().sails=tools.reconcile(draft.undo.back().plan,plan);
    check(tools.sail==1 && tools.retouch.anchor()==std::pair{3,4} && !area.active(),
          "The surviving sail slides into the gap with its own sample");
    tools.retouch.setSource(12,22);
    auto& survivor=plan.paint.sails[1].current();
    area.press(survivor,2,2);
    area.drag(survivor,6,6);
    area.apply(survivor,SelectAction::Copy);
    area.freeze();
    const auto copied=area.clipboard.pixels;
    draft.sail=tools.sail;
    draft.paintView=tools.view;
    draft.painter=tools.session();
    const auto original=draft.encode();
    const auto& removal=draft.undo.back();
    const auto& saved=removal.sails.removed[1];
    if (!saved || original.empty()) return 1;
    const auto record=saved->encodeSail(removal.plan.paint,1);
    const auto start=original.find("1\n"+std::to_string(record.size())+"\n"+record);
    if (start==original.npos) return 1;
    auto reject=[&](size_t offset,char value) {
        auto damaged=original;
        damaged[offset]=value;
        return !draft.decode(damaged) && draft.encode()==original;
    };
    check(reject(start,'0') && reject(start,'4') && reject(start+2,'0') &&
          reject(original.find(record,start),char(2)) && reject(original.find(record,start)+1,char(3)),
          "Invalid gaps, lengths, sail numbers and layer bindings leave the current draft intact");
    if (!reopen() || !seek(draft.undo,draft.redo)) return 1;
    check(tools.sail==1 && tools.view==view && tools.retouch.anchor()==std::pair{23,16} &&
          area.stamp().floating && area.clothMask(64,64)==mask && area.clipboard.pixels==copied,
          "Undo after loading restores the removed sail and keeps the latest clipboard");

    // View and clone changes leave the redo branch intact.
    tools.retouch.setSource(42,18);
    tools.view.pan(70,-14,1280,720,149);
    const auto revised=tools.view;
    tools.switchCloth(2);
    check(tools.retouch.anchor()==std::pair{12,22} && area.contains(4,4),
          "Undo carries the survivor's latest outline and sample back to its mast");
    tools.switchCloth(flagIndex);
    tools.retouch.setSource(11,9);
    if (!reopen() || !seek(draft.redo,draft.undo)) return 1;
    check(plan.masts.size()==2 && tools.retouch.anchor()==std::pair{12,22},
          "Redo after loading removes the parked sail and keeps the survivor");
    if (!reopen() || !seek(draft.undo,draft.redo)) return 1;
    check(tools.flag && tools.retouch.anchor()==std::pair{11,9},"Undo preserves the flag's sample");
    tools.switchCloth(1);
    check(tools.view==revised && tools.retouch.anchor()==std::pair{42,18} &&
          area.clothMask(64,64)==mask && area.stamp().floating,
          "The next undo restores the state at the most recent removal");

    auto& restored=plan.paint.sails[1].current();
    area.press(restored,x,y);
    area.drag(restored,10,10);
    check(restored.pixels()[y*64+x]==0x123456 && restored.pixels()[10*64+10]==0xff8800,
          "The restored patch still moves without leaving paint behind");
    auto old=plan;
    plan.paint.removeSail(1,3);
    plan.masts.erase(plan.masts.begin()+1);
    tools.reconcile(old,plan);
    old=plan;
    if (placeMast(plan,-1,7.5,.01,false)!=1) return 1;
    tools.reconcile(old,plan);
    tools.switchCloth(1);
    check(!area.active() && !tools.retouch.hasSource() && tools.view==PaintView{},
          "A newly built sail at the same position starts clean");

    // Two successive removals at slot zero refer to different sails.
    // Keep an unrelated edit between them and save with both branches open.
    tools.resetCloths();
    draft.undo.clear();
    draft.redo.clear();
    for (int i=0;i<3;++i) {
        tools.switchCloth(i);
        tools.retouch.setSource(5+i,11+i);
    }
    tools.switchCloth(flagIndex);
    tools.retouch.setSource(2,3);
    auto removeFirst=[&] {
        draft.undo.push_back(capture());
        auto& frame=draft.undo.back();
        plan.paint.removeSail(0,int(plan.masts.size()));
        plan.masts.erase(plan.masts.begin());
        frame.sails=tools.reconcile(frame.plan,plan);
        draft.build.start(makeShipFromConfig(plan),frame.method);
    };
    removeFirst();
    draft.undo.push_back(capture());
    plan.cargoMass+=50;
    removeFirst();
    if (!reopen() || !seek(draft.undo,draft.redo) || !reopen() ||
        !seek(draft.undo,draft.redo) || !seek(draft.undo,draft.redo)) return 1;
    bool independent=tools.flag && tools.retouch.anchor()==std::pair{2,3};
    for (int i=0;i<3;++i) {
        tools.switchCloth(i);
        independent&=tools.retouch.anchor()==std::pair{5+i,11+i};
    }
    check(independent,"Consecutive removals at the same index recover the correct individual sails");
    tools.switchCloth(0);
    auto& stack=plan.paint.sails[0];
    auto row=tools.layerTarget(stack);
    stack.add();
    tools.changeLayer(row,stack);
    tools.retouch.setSource(21,15);
    draft.redo.clear();
    removeFirst();
    if (!reopen() || !seek(draft.undo,draft.redo)) return 1;
    check(tools.retouch.anchor()==std::pair{21,15},"The restored sail returns to its active layer");
    row=tools.layerTarget(stack);
    stack.select(0);
    tools.changeLayer(row,stack);
    check(tools.retouch.anchor()==std::pair{5,11},"Removed sails retain their inactive layers' samples too");
    return failed ? 1 : 0;
}
