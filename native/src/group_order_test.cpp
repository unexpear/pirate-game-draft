#include "layer_transform.hpp"
#include <cstdio>

int main() {
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };

    Paint art;
    auto& stack=art.sails[1];
    stack.layers.resize(5);
    for (int i=0;i<5;++i) {
        auto& layer=stack.layers[i];
        layer.name=char('A'+i);
        layer.image.style=PaintStyle::Pixel;
        layer.image.solid(0x112230+i);
    }
    auto order=[&] {
        std::string names;
        for (auto& layer:stack.layers) names+=layer.name;
        return names;
    };
    auto color=[&] { return stack.composite().pixels().front(); };
    stack.select(3);
    stack.select(4,true);
    check(stack.groupSelection() && stack.mask()==0b11000,"Group the top two rows");
    auto& group=stack.groups[1];
    group.name="Gulls";
    group.collapsed=true;
    check(color()==0x112234 && stack.canTransform(),"Collapse affects only the list");
    stack.layers[3].visible=false;
    stack.layers[3].locked=true;
    group.visible=false;
    check(color()==0x112232 && !stack.canTransform() && !stack.editable(),
          "Hiding a group invalidates its composite and removes its handles");
    group.visible=true;
    check(color()==0x112234 && !stack.visible(3) && stack.visible(4),
          "Showing a group restores the member eyes");
    check(!stack.drop(4,0,0,true),"A locked child pins its group during reordering");
    shipyard::LayerTransform pending;
    pending.openSelection(stack);
    group.locked=true;
    const auto protectedStack=stack;
    pending.box.x+=12;
    pending.place(stack);
    check(pending.active() && !pending.visible(stack) && stack==protectedStack,
          "Locking a group protects it from an existing transform");
    stack.clear();
    stack.setStyle(PaintStyle::Ink);
    art.copyToAll(0,2);
    check(stack.locked(4) && !stack.editable() && !stack.canTransform() && !stack.ungroupSelection() &&
          !stack.remove() && !stack.drop(4,0,0) && !stack.drop(0,5,1) && stack==protectedStack,
          "A group lock protects paint, membership, order and whole-cloth replacement");
    group.locked=false;
    check(!stack.locked(4) && stack.locked(3) && stack.editable(),"Unlock restores the member locks");
    stack.layers[3].locked=false;
    stack.layers[3].visible=true;
    const auto start=stack;
    check(!stack.drop(3,4,1) && !stack.drop(0,4,0) && !stack.drop(1,5,2) &&
          !stack.drop(-1,0,0) && !stack.drop(1,6,0) && !stack.drop(3,2,1,true) && stack==start,
          "Reject empty destinations, split groups, invalid gaps, self-nesting and unchanged drops");
    check(stack.drop(1,5,1) && order()=="ACDEB" && stack.members(1)==0b11100 &&
          !group.collapsed && stack.mask()==0b10000 && color()==0x112231,
          "Dropping onto a folded group opens it and selects the new member");
    check(stack.drop(4,2,1) && order()=="ACBDE" && color()==0x112234,
          "An internal drop changes the draw order in both directions");
    check(stack.drop(3,2,0) && order()=="ACDBE" && stack.members(1)==0b11000 &&
          stack.selected().group==0 && stack.active==2,"Move a middle member out of a group");
    group.collapsed=true;
    check(stack.drop(4,0,0,true) && order()=="BEACD" && stack.mask()==3 && stack.grouped() &&
          group.name=="Gulls" && group.collapsed && color()==0x112233,
          "Dragging a folded group preserves internal order, selection and settings");
    check(stack.drop(0,5,0) && order()=="EACDB" && group.name=="Gulls" && stack.members(1)==1,
          "Keep a single remaining member and its group name");
    check(stack.drop(0,1,0) && !stack.members(1) && group==LayerGroup{} && stack.freeGroup()==1,
          "Leaving the last member outside the group releases its settings");
    stack=start;
    stack.layers[0].group=2;
    stack.layers[1].group=2;
    stack.groups[2].name="Waves";
    const auto separate=stack;
    check(stack.drop(3,1,2) && order()=="ADBCE" && stack.members(2)==7 &&
          group.name=="Gulls" && stack.groups[2].name=="Waves",
          "Move directly between named groups without renaming either one");
    stack=separate;
    stack.groups[2].collapsed=true;
    check(stack.dropGroup(1,2,2) && order()=="ABDEC" && stack.members(2)==15 &&
          stack.members(1)==12 && stack.selectedGroup()==1 && stack.mask()==12 &&
          group.parent==2 && group.collapsed && !stack.groups[2].collapsed,
          "Dropping a folded group into a folded parent opens only the parent");
    const auto nested=stack;
    check(!stack.dropGroup(2,3,1) && !stack.dropGroup(1,2,1) &&
          !stack.dropGroup(0,0,2) && !stack.dropGroup(1,3,maxLayers+1) &&
          !stack.drop(4,3,2) && stack==nested && stack.selectedGroup()==1,
          "Cycles and drops splitting a subgroup leave both selection and artwork unchanged");
    stack.selectGroup(2);
    check(stack.mask()==15 && stack.groupSelection() && stack.selectedGroup()==3 &&
          stack.members(3)==15 && stack.groups[2].parent==3 && group.parent==2,
          "New parent wraps the full branch without changing its children");
    stack.groups[3].name="Crest";
    const auto threeLevels=stack;
    check(stack.dropGroup(1,0,3) && order()=="DEABC" && group.parent==3 &&
          stack.groups[2].parent==3 && stack.members(2)==12 && stack.members(3)==15,
          "Up one level makes a subgroup a sibling inside its grandparent");
    stack=threeLevels;
    check(stack.dropGroup(1,0,0) && order()=="DEABC" && !group.parent &&
          stack.members(3)==12 && stack.groups[2].parent==3,
          "Move a nested folder all the way out in one step");
    stack=threeLevels;
    check(stack.dropGroup(3,5,0) && order()=="CABDE" && stack.mask()==30 && stack.selectedGroup()==3 &&
          stack.groups==threeLevels.groups && color()==0x112234,
          "Reordering an ancestor with no direct layers preserves its entire branch");
    stack.groups[3].visible=false;
    check(color()==0x112232 && !stack.visible(4) && !stack.visible(1),
          "A hidden ancestor hides both direct and indirect descendants");
    check(stack.dropGroup(1,5,0) && color()==0x112234 && order()=="CABDE" && stack.visible(4),
          "Reparenting without changing the draw order still refreshes the cloth");
    stack=threeLevels;
    stack.groups[3].locked=true;
    stack.selectGroup(1);
    const auto pinned=stack;
    check(stack.locked(3) && !stack.dropGroup(1,0,0) && !stack.dropGroup(2,5,0) &&
          !stack.drop(4,4,1) && !stack.ungroupSelection() && stack==pinned,
          "A parent lock prevents moving a branch in or out and ungrouping it");
    stack=threeLevels;
    stack.selectGroup(2);
    check(stack.ungroupSelection() && group.parent==3 && stack.layers[0].group==3 &&
          stack.groups[2]==LayerGroup{} && stack.members(3)==15 && order()=="ABDEC",
          "Removing an intermediate folder promotes only its direct children");
    stack=separate;
    stack.selectGroup(1);
    stack.selectGroup(2,true);
    check(stack.mask()==27 && stack.groupSelection() && group.parent==3 &&
          stack.groups[2].parent==3 && order()=="ABCDE" && stack.mask()==27,
          "Ctrl-clicking two headers makes a parent and keeps interleaved art in place");
    check(stack.dropGroup(3,5,0) && order()=="CABDE" && stack.members(3)==30,
          "Dragging an interleaved parent gathers each descendant once");
    stack.selectGroup(1);
    while (stack.freeGroup()) {
        if (!stack.groupSelection()) return 1;
    }
    const auto full=stack;
    check(!stack.groupSelection() && stack==full && stack.members(3)==30,
          "Exhausting folder IDs leaves the whole tree intact");
    stack=threeLevels;
    stack.selectGroup(1);
    check(stack.add() && stack.active==4 && !stack.selected().group && !stack.focusGroup &&
          stack.members(3)==15,"New layers land outside the entire nested family");
    stack=start;
    stack.layers[1].group=1;
    check(stack.drop(4,0,0,true) && order()=="BDEAC" && stack.mask()==7,
          "A header drag gathers interleaved legacy members without reversing them");

    auto& flag=art.flag;
    flag.add();
    flag.add();
    shipyard::LayerTransform edit;
    edit.open(flag.layers[0]);
    edit.box.x=-120;
    flag.layers[0].place(edit.source,edit.box);
    const auto retained=flag.layers[0].placement;
    check(retained && flag.drop(0,3,0) && flag.active==2 && flag.selected().placement==retained &&
          flag.move(-1) && flag.active==1 && flag.selected().placement==retained,
          "Flag row and button moves retain the original off-cloth artwork");
    return failed ? 1 : 0;
}
