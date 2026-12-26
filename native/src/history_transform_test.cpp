#include "history_transform.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    sea::Paint art,frame;
    auto& flag=art.flag;
    auto& image=flag.selected().image;
    image.solid(sea::clearDye);
    std::fill_n(image.edit().begin()+14*512+17,5,0x17bcbc);
    const auto original=image;
    LayerTransform edit,restored;
    edit.openSelection(flag);
    edit.locked=false;
    edit.grab({1,-1},edit.point(1,-1));
    edit.box={-600.5f,317.75f,122,26.25f,.76f};
    edit.place(flag);
    flag.selected().opacity=0;
    const auto single=encodeHistoryTransform(edit);
    check(!single.empty() && sea::decodePaint(sea::encodePaint(art),frame) &&
          decodeHistoryTransform(single,frame,true,0,restored) &&
          restored.initial==edit.initial && restored.box==edit.box &&
          restored.source==edit.source && !restored.locked && !restored.dragging &&
          restored.grip==LayerGrip{} && restored.start==LayerBox{},
          "Invisible artwork beyond the flag restores exactly without resuming a drag");
    restored.grab({},restored.point(0,0));
    restored.drag(restored.press+LayerPoint{700,-200},false,2048);
    restored.place(frame.flag);
    check(frame.flag.selected().placement && frame.flag.selected().placement->box==restored.box &&
          restored.box.x==99.5f,"The next drag uses the restored position");
    restored.box=restored.initial;
    restored.place(frame.flag);
    check(!frame.flag.selected().placement && frame.flag.current()==original,
          "Revert recovers every original flag pixel");
    const auto inactive=encodeHistoryTransform({});
    check(!inactive.empty() && decodeHistoryTransform(inactive,frame,true,0,restored) &&
          !restored.active() && !restored.dragging,"An inactive frame clears the transform");

    constexpr int sail=sea::jibIndex;
    auto& stack=art.sails[sail];
    stack.layers.resize(5);
    for (int i=0;i<5;++i) {
        auto& layer=stack.layers[i];
        layer.group=i==4 ? 0 : (i==1 ? 2 : 1);
        layer.image.solid(sea::clearDye);
        if (i!=3) std::fill_n(layer.image.edit().begin()+512*300+50*i,16,0x6688ce + i);
    }
    stack.groups[2].parent=1;
    stack.groups[2].locked=true;
    stack.layers[2].visible=false;
    LayerRaster raster;
    raster.capture(stack.layers[0].image);
    stack.layers[0].place(raster,{51.125f,380,40,11,.1234f});
    stack.selectGroup(1);
    const auto initial=stack;
    edit.openSelection(stack);
    edit.grab({1,1},edit.point(1,1));
    edit.drag(edit.press+LayerPoint{39.25f,-4.75f},false,2048);
    edit.turn(.864f);
    edit.box.x=-420;
    edit.place(stack);
    stack.groups[1].visible=false;
    const auto group=encodeHistoryTransform(edit);
    check(sea::decodePaint(sea::encodePaint(art),frame),"The transformed group saves with its paint frame");
    auto& target=frame.sails[sail];
    target.selectGroup(1);
    check(!group.empty() && decodeHistoryTransform(group,frame,false,sail,restored) &&
          restored.members.size()==2 && restored.locked && !restored.dragging &&
          restored.members[0].index==0 && restored.members[1].index==2 &&
          restored.members[0].source==edit.members[0].source &&
          restored.members[1].source==edit.members[1].source &&
          encodeHistoryTransform(restored)==group,
          "Hidden group restores its movable members, skipping empty, pinned and unrelated rows");
    auto reject=[&](const std::string& bytes,int index=sea::jibIndex) {
        return !decodeHistoryTransform(bytes,frame,false,index,restored) &&
               encodeHistoryTransform(restored)==group;
    };
    check(reject("") && reject("T2"+group.substr(2)) && reject(group+"0") &&
          reject(group.substr(0,group.size()-1)) && reject(group,-1) && reject(group,sail+1),
          "Bad version, length and cloth indices leave the destination unchanged");
    auto corrupt=[&](size_t pos,std::string_view value) {
        return reject(std::string(group).replace(pos,value.size(),value));
    };
    check(corrupt(2,"2") && corrupt(3,"f") && corrupt(4,"7fc00000") && corrupt(12,"7f800000") &&
          corrupt(44,"x") && corrupt(60,"00000000") && corrupt(84,"c") &&
          corrupt(84,"1") && corrupt(125,"0"),
          "Malformed controls, nonfinite geometry and invalid member lists fail atomically");
    target.layers[2].locked=true;
    check(reject(group),"A mismatched lock set cannot reassign member artwork");
    target.layers[2].locked=false;
    target.groups[1].visible=true;
    restored.box=restored.initial;
    restored.place(target);
    check(target==initial,"Revert restores the original rotation, placement and nested group");
    check(!decodeHistoryTransform(group,frame,false,sail,restored),
          "A stale token fails when the frame placement differs");
    target.layers[2].locked=true;
    edit.openSelection(target);
    edit.box.h=LayerBox::minExtent/2;
    edit.box.w=edit.initial.w*edit.box.h/edit.initial.h;
    edit.place(target);
    check(decodeHistoryTransform(encodeHistoryTransform(edit),frame,false,sail,restored) &&
          restored.members.size()==1 && restored.box==edit.box && restored.initial==edit.initial,
          "A single movable member retains controls below the raster placement threshold");
    return failed ? 1 : 0;
}
