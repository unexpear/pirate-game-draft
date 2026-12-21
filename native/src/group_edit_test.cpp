#include "layer_alignment.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    auto near=[](float a,float b){return std::abs(a-b)<.001f;};
    sea::Paint paint;
    auto& stack=paint.sails[1];
    stack.layers.resize(4);
    for (int i=0;i<4;++i) {
        auto& layer=stack.layers[i];
        layer.image.solid(sea::clearDye);
        layer.name=std::to_string(i);
        auto& pixels=layer.image.edit();
        for (int y=60;y<80;++y)
            std::fill_n(pixels.begin()+512*y+50+100*i,20,0x41b6c3+i);
    }
    auto original=stack;
    stack.select(2,true);
    check(stack.mask()==5 && stack.active==2 && stack==original,"Ctrl selects disjoint rows without dirtying the plan");
    stack.select(2,true);
    check(stack.mask()==1 && stack.active==0,"Removing the active row preserves an active selection");
    stack.select(2,false,true);
    check(stack.mask()==7 && stack.groupSelection() && stack.grouped(),"Range selection becomes a saved group");
    stack.select(3);
    stack.select(1);
    check(stack.mask()==7 && stack.layers[3]==original.layers[3],"Clicking any member recalls the whole group");
    stack.select(0,false,false,true);
    check(stack.mask()==1 && stack.selected().group,"A single member can be edited without ungrouping");
    stack.select(1);
    auto& fixed=stack.layers[1];
    fixed.locked=true;
    stack.layers[2].visible=false;
    const auto grouped=stack;
    LayerTransform edit;
    edit.openSelection(stack);
    check(edit.active() && edit.members.size()==2 && edit.box==LayerBox{160,70,220,20,0},
          "Common bounds include hidden artwork and exclude locked artwork");
    LayerAlignment guides;
    // The locked layer has an edge exactly beside a moving member's
    // center. Isolate that reference for the next check.
    fixed.visible=false;
    guides.begin(edit,stack,false);
    edit.grab({},edit.point(0,0));
    guides.drag(edit,{63,190},false,true,{7,7});
    check(!guides.x && near(edit.box.x,63),"The selection does not snap to its own members");
    fixed.visible=true;
    guides.begin(edit,stack,false);
    guides.drag(edit,{163,120},false,true,{7,7});
    check(guides.x && guides.x->layer==1 && near(edit.box.x,160),"Locked reference art remains a snap target");
    edit.place(stack);
    check(stack.layers[0].placement && stack.layers[2].placement &&
          stack.layers[0].placement->box==LayerBox{60,120,20,20,0} &&
          stack.layers[2].placement->box==LayerBox{260,120,20,20,0} &&
          fixed==grouped.layers[1] && stack.layers[3]==grouped.layers[3],
          "A group drag moves hidden companions while leaving locked and unrelated artwork alone");
    edit.turn(edit.pi/2);
    edit.place(stack);
    const auto first=stack.layers[0].placement;
    const auto last=stack.layers[2].placement;
    check(first && last && near(first->box.x,160) && near(last->box.x,160) &&
          near(first->box.y,20) && near(last->box.y,220) && near(last->box.angle,edit.pi/2),
          "Every layer turns around the shared pivot");
    const auto anchor=edit.point(-1,-1);
    edit.grab({1,1},edit.point(1,1));
    edit.drag(edit.press+LayerPoint{-20,220},true,2048);
    edit.place(stack);
    const auto a=edit.memberBox(edit.members.front()),b=edit.memberBox(edit.members.back());
    check(near(a.w,40) && near(b.h,40) && near(b.y-a.y,400) &&
          near(anchor.x,edit.point(-1,-1).x) && near(anchor.y,edit.point(-1,-1).y),
          "Uniform corner resize scales the spacing and pins the opposite corner");
    edit.box.x=-700;
    edit.place(stack);
    LayerTransform reopened;
    reopened.openSelection(stack);
    check(reopened.members.size()==2 && reopened.members[0].source==edit.members[0].source &&
          reopened.members[1].source==edit.members[1].source,"Both originals survive completely beyond the hem");
    edit.box=edit.initial;
    edit.place(stack);
    check(stack==grouped,"Cancel restores original pixels and per-layer state exactly");
    stack.clear();
    stack.setStyle(sea::PaintStyle::Pixel);
    check(!stack.editable() && !stack.remove() && !stack.mergeDown() && !stack.move(1) &&
          stack==grouped,"A lock blocks destructive edits and medium changes");
    paint.copyToAll(0,2);
    check(stack==grouped,"Whole-sail replacement respects destination locks");
    stack.select(2);
    stack.selected().visible=true;
    check(!stack.mergeDown() && !stack.move(-1),"A lock also blocks merging or swapping from above");
    check(stack.ungroupSelection() && stack.mask()==4 && fixed.locked && !fixed.group &&
          !stack.layers[0].group && !stack.layers[2].group,"Ungroup preserves individual locks");

    // Three levels, each with a direct layer, and a fourth unrelated layer.
    auto tree=original;
    for (int i=0;i<3;++i) tree.layers[i].group=i+1;
    tree.groups[2].parent=1;
    tree.groups[3].parent=2;
    tree.groups[2].collapsed=true;
    tree.selectGroup(1);
    const auto saved=tree;
    auto placed=[&](int i,float x,float y,float size=20,float angle=0) {
        const auto& p=tree.layers[i].placement;
        return p && near(p->box.x,x) && near(p->box.y,y) && near(p->box.w,size) &&
               near(p->box.h,size) && near(p->box.angle,angle);
    };
    edit.openSelection(tree);
    check(tree.selectedGroup()==1 && tree.mask()==7 && edit.members.size()==3 &&
          edit.box==LayerBox{160,70,220,20,0} && edit.visible(tree),
          "Selecting a parent includes each descendant once, even in a collapsed subgroup");
    edit.grab({},edit.point(0,0));
    edit.drag(edit.press+LayerPoint{15,120},false,2048);
    edit.place(tree);
    check(placed(0,75,190) && placed(1,175,190) && placed(2,275,190) &&
          tree.groups==saved.groups && tree.layers[3]==saved.layers[3],
          "Dragging the parent preserves spacing, nested groups and unrelated artwork");
    edit.turn(edit.pi/2);
    edit.place(tree);
    check(placed(0,175,90,20,edit.pi/2) && placed(1,175,190,20,edit.pi/2) &&
          placed(2,175,290,20,edit.pi/2),"All levels rotate about one parent pivot");
    edit.grab({1,1},edit.point(1,1));
    edit.drag(edit.press+LayerPoint{-20,220},false,2048);
    edit.place(tree);
    check(placed(0,165,100,40,edit.pi/2) && placed(1,165,300,40,edit.pi/2) &&
          placed(2,165,500,40,edit.pi/2),"Resizing a rotated parent scales each descendant exactly once");
    edit.box=edit.initial;
    edit.place(tree);
    check(tree==saved,"Cancel restores the entire collapsed tree");

    tree.selectGroup(2);
    edit.openSelection(tree);
    edit.box.x+=20;
    edit.place(tree);
    check(tree.selectedGroup()==2 && tree.mask()==6 && edit.members.size()==2 &&
          placed(1,180,70) && placed(2,280,70) && tree.layers[0]==saved.layers[0] &&
          tree.layers[3]==saved.layers[3],"A subgroup transform leaves its parent artwork in place");
    tree.groups[1].locked=true;
    edit.box.y+=100;
    edit.place(tree);
    check(!edit.visible(tree) && !tree.canTransform() && placed(1,180,70) && placed(2,280,70),
          "Locking an ancestor prevents further placement through an open subgroup transform");
    tree.selectGroup(3);
    edit.openSelection(tree);
    check(!edit.active(),"A deep descendant cannot bypass a parent lock with a single-layer transform");

    tree=saved;
    tree.groups[2].locked=true;
    edit.openSelection(tree);
    guides.begin(edit,tree,false);
    edit.grab({},edit.point(0,0));
    guides.drag(edit,{263,160},false,true,{4,4});
    edit.place(tree);
    check(edit.members.size()==1 && guides.x && guides.x->layer==2 && placed(0,260,160) &&
          tree.layers[1]==saved.layers[1] && tree.layers[2]==saved.layers[2],
          "The visible contents of a locked subtree stay fixed and remain snap targets");
    tree.groups[2].visible=false;
    guides.begin(edit,tree,false);
    guides.drag(edit,{263,160},false,true,{4,4});
    check(!guides.x && near(edit.box.x,263),"A hidden subtree supplies no snap guides");
    tree.groups[2].locked=false;
    tree.selectGroup(3);
    edit.openSelection(tree);
    check(!edit.active(),"A hidden ancestor suppresses a descendant transform");
    tree.selectGroup(1);
    edit.openSelection(tree);
    edit.box.y+=40;
    edit.place(tree);
    check(placed(0,260,200) && placed(1,160,110) && placed(2,260,110) && !tree.visible(2),
          "Moving a visible parent carries hidden descendants without revealing them");

    // Clicking a direct member recalls its folder. Wrapping that folder must
    // preserve nested artwork even when the two headers select identical rows.
    tree=saved;
    tree.select(0);
    const int wrapper=tree.freeGroup();
    check(tree.groupSelection() && tree.selectedGroup()==wrapper && tree.groups[1].parent==wrapper &&
          tree.groups[2].parent==1 && tree.groups[3].parent==2 && tree.layers==saved.layers,
          "Grouping from a parent member wraps the whole branch without flattening its children");
    edit.openSelection(tree);
    check(edit.members.size()==3 && edit.box==LayerBox{160,70,220,20,0} &&
          tree.ungroupSelection() && tree==saved,
          "The outer header transforms each mark once and ungrouping removes only that folder");
    tree.select(0);
    check(tree.ungroupSelection() && !tree.layers[0].group && !tree.groups[2].parent &&
          tree.groups[3].parent==2 && tree.members(2)==6,
          "Ungrouping from a direct member promotes its child without dismantling the subtree");
    return failed ? 1 : 0;
}
