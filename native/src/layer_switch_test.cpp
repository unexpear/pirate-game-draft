#include "editor_draft.hpp"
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
    auto& plan=draft.plan;
    auto& sail=plan.paint.sails[0];
    auto& flag=plan.paint.flag;
    auto& jib=plan.paint.sails[jibIndex];
    PaintTools tools;
    auto& selection=tools.selection;
    auto change=[&](auto& stack,auto edit) {
        const auto previous=tools.layerTarget(stack);
        edit();
        tools.changeLayer(previous,stack);
    };
    auto select=[&](auto& stack,int index) {
        change(stack,[&]{stack.select(index,false,false,true);});
    };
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
        tools.switchCloth(state.flag ? flagIndex : state.sail);
        if (state.flag) tools.sail=state.sail;
        return true;
    };
    auto reopen=[&] {
        draft.flag=tools.flag;
        draft.sail=tools.sail;
        draft.paintView=tools.view;
        draft.painter=tools.session();
        const auto bytes=draft.encode();
        bool shortened=false;
        EditorDraft loaded;
        if (bytes.empty() || bytes!=draft.encodeRecovery(shortened) || shortened ||
            !loaded.decode(bytes) || !loaded.painter || loaded.encode()!=bytes) {
            std::puts("FAIL: Layer state did not round-trip through manual save and autosave");
            return false;
        }
        draft=std::move(loaded);
        tools=PaintTools{};
        tools.sail=draft.sail;
        tools.flag=draft.flag;
        tools.view=draft.paintView;
        tools.restoreSession(std::move(*draft.painter));
        return true;
    };

    // Two independent floating patches use different positions and backgrounds.
    sail.setStyle(PaintStyle::Pixel);
    sail.current().solid(0xee8800);
    tools.chooseSelection(SelectionShape::Ellipse);
    selection.press(sail.current(),5,5);
    selection.drag(sail.current(),15,15);
    selection.apply(sail.current(),SelectAction::Copy);
    selection.dismiss();
    auto paste=[&](uint32_t background,int p) {
        sail.current().solid(background);
        selection.apply(sail.current(),SelectAction::Paste);
        selection.press(sail.current(),selection.x+5,selection.y+5);
        selection.drag(sail.current(),p,p);
        tools.retouch.setSource(p,p+1);
        return selection.clothMask(64,64);
    };
    const auto lower=paste(0x123456,14);
    change(sail,[&]{sail.add();});
    check(!selection.active() && !tools.retouch.hasSource(),"New layers start without a mask or clone source");
    const auto upper=paste(0x456789,45);
    const auto first=tools.layerTarget(sail);
    change(sail,[&]{sail.add(true);});
    check(tools.layerTarget(sail)!=first && !selection.active() && !tools.retouch.hasSource(),
          "Duplicating artwork creates an independent layer");
    // Names and pixels on the two upper rows are identical.
    for (auto& layer:sail.layers) layer.name="Stripe";
    selection.press(sail.current(),2,2);
    selection.drag(sail.current(),8,8);
    selection.apply(sail.current(),SelectAction::Copy);
    selection.freeze();
    const auto copied=selection.clipboard.pixels;
    tools.retouch.setSource(9,2);
    select(sail,0);
    check(selection.stamp().floating && selection.clothMask(64,64)==lower &&
          tools.retouch.anchor()==std::pair{14,15},"Returning to the bottom row restores its patch and sample");
    change(sail,[&]{sail.move(1);});
    check(sail.active==1 && selection.clothMask(64,64)==lower,"The selection follows the row through a reorder");
    change(sail,[&]{sail.select(0,true);});
    check(sail.count()==2 && !selection.active() && !tools.retouch.hasSource(),
          "A multi-layer operation suspends individual masks and samples");
    select(sail,0);
    check(selection.stamp().floating && selection.clothMask(64,64)==upper &&
          tools.retouch.anchor()==std::pair{45,46},"A moved row retains its own mask and source");
    tools.view.scroll(5,700,330,1280,720,149);
    tools.view.pan(30,-18,1280,720,149);
    const auto view=tools.view;

    // Keep inactive layers on the two other cloth cuts while deleting a sail layer.
    tools.switchCloth(flagIndex);
    selection.press(flag.current(),40,20);
    selection.drag(flag.current(),60,35);
    tools.retouch.setSource(390,170);
    change(flag,[&]{flag.add();});
    tools.retouch.setSource(23,12);
    tools.switchCloth(jibIndex);
    selection.press(jib.current(),8,8,true);
    selection.drag(jib.current(),35,35);
    const auto clipped=selection.clothMask(jib.current().width(),jib.current().height());
    tools.retouch.setSource(19,29);
    change(jib,[&]{jib.add();});
    tools.switchCloth(0);

    select(sail,1);
    draft.undo.push_back(capture());
    change(sail,[&]{sail.remove();});
    check(sail.active==0 && selection.clothMask(64,64)==upper && tools.retouch.anchor()==std::pair{45,46},
          "Deletion activates the surviving layer's own state");
    select(sail,1);
    check(!selection.stamp().floating && selection.contains(5,5) && tools.retouch.anchor()==std::pair{9,2},
          "Reusing the deleted row number cannot reuse its mask or sample");
    tools.retouch.setSource(10,7);
    if (!reopen() || !seek(draft.undo,draft.redo)) return 1;
    check(sail.active==1 && selection.stamp().floating && selection.clothMask(64,64)==lower &&
          tools.retouch.anchor()==std::pair{14,15} && tools.view==view && selection.clipboard.pixels==copied,
          "Undo after reopening restores the deleted layer with the current cloth view and clipboard");
    tools.retouch.setSource(17,24);
    select(sail,2);
    check(selection.contains(5,5) && tools.retouch.anchor()==std::pair{10,7},
          "Undo preserves later sample changes on surviving rows with identical artwork");
    if (!reopen() || !seek(draft.redo,draft.undo) || !reopen() || !seek(draft.undo,draft.redo)) return 1;
    select(sail,1);
    check(selection.clothMask(64,64)==lower && tools.retouch.anchor()==std::pair{17,24},
          "Redo and another undo recover the updated state even when the deleted layer was inactive");
    auto movePatch=[&](int p,uint32_t background) {
        selection.press(sail.current(),p,p);
        selection.drag(sail.current(),30,30);
        return sail.current().pixels()[p*64+p]==background && sail.current().pixels()[30*64+30]==0xee8800;
    };
    check(movePatch(14,0x123456),"The recovered patch still moves without leaving a trail");
    select(sail,0);
    check(movePatch(45,0x456789),"The other floating layer still uses its own backing pixels");
    tools.switchCloth(flagIndex);
    check(tools.retouch.anchor()==std::pair{23,12} && !selection.active(),"The active flag layer keeps its own source");
    select(flag,0);
    check(selection.contains(50,27) && tools.retouch.anchor()==std::pair{390,170},
          "The inactive flag layer keeps its outline and high-resolution source");
    change(flag,[&]{flag.selected().visible=false;});
    check(!selection.active() && !tools.retouch.hasSource(),"Hidden rows suspend their paint settings");
    if (!reopen()) return 1;
    change(flag,[&]{flag.selected().visible=true;});
    check(selection.contains(50,27) && tools.retouch.anchor()==std::pair{390,170},
          "Showing a hidden row after recovery restores both settings");
    change(flag,[&]{flag.select(1,true);});
    change(flag,[&]{flag.groupSelection();});
    const int folder=flag.selectedGroup();
    if (!folder) return 1;
    select(flag,1);
    change(flag,[&]{flag.groups[folder].locked=true;});
    if (!reopen()) return 1;
    change(flag,[&]{flag.groups[folder].locked=false;});
    check(!selection.active() && tools.retouch.anchor()==std::pair{23,12},
          "Unlocking the parent restores the individual member's clone point");
    select(flag,0);
    check(selection.contains(50,27) && tools.retouch.anchor()==std::pair{390,170},
          "Regrouping and locking do not mix up sibling layers");
    tools.switchCloth(jibIndex);
    select(jib,0);
    check(selection.clothMask(jib.current().width(),jib.current().height())==clipped &&
          tools.retouch.anchor()==std::pair{19,29},"Inactive jib masks retain their diagonal clipping");
    return failed ? 1 : 0;
}
