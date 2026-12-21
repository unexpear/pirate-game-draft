#include "layer_clipboard.hpp"
#include <cstdio>

int main() {
    using namespace sea;
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    auto near=[](float a,float b){return std::abs(a-b)<.001f;};
    LayerClipboard clip;
    LayerBox placed;
    check(!clip.ready() && clip.count()==0,"The clipboard starts without a selection");

    // Two interleaved groups, an unselected row and an empty overlay.
    LayerStack<64> sail;
    sail.layers.resize(6);
    for (int i=0;i<6;++i) {
        auto& layer=sail.layers[i];
        layer.image.style=PaintStyle::Pixel;
        layer.image.solid(clearDye);
        layer.name="Mark "+std::to_string(i);
        if (i==4) continue;
        auto& pixels=layer.image.edit();
        for (int y=12;y<20;++y) for (int x=20;x<32;++x)
            pixels[y*64+x]=0x23a57c+i;
    }
    sail.layers[0].group=sail.layers[3].group=1;
    sail.layers[2].group=sail.layers[5].group=2;
    sail.groups[1]={"Compass",false,false,true};
    sail.groups[2]={"Rays",true,true,false};
    sail.layers[0].visible=false;
    sail.layers[0].locked=true;
    sail.layers[2].opacity=57;
    sail.layers[4].opacity=0;
    LayerRaster ink;
    ink.capture(sail.layers[0].image);
    sail.layers[0].place(ink,{-22,13,26,15,.44f});
    ink.capture(sail.layers[3].image);
    sail.layers[3].place(ink,{51,46,36,18,-.7f});
    ink.capture(sail.layers[5].image);
    sail.layers[5].place(ink,{72,24,22,12,0});
    sail.active=3;
    sail.multi=0b111101;
    clip.copy(sail);
    check(clip.count()==5 && clip.name==sail.selected().name &&
          clip.raster==sail.selected().placement->source,"Copy retains the active member of a sparse selection");
    const auto original=sail;
    sail.groups[1]={"Replaced"};
    sail.groups[2].locked=false;
    sail.layers[2].image.solid(0);
    sail.layers[0].name="Changed";
    sail.clear();

    LayerStack<64> target;
    target.setStyle(PaintStyle::Pixel);
    for (int i=0;i<4;++i) if (!target.add()) return 1;
    target.layers[0].group=target.layers[1].group=1;
    target.layers[2].group=target.layers[3].group=2;
    target.groups[1]={"Hull"};
    target.groups[2]={"Trim"};
    target.select(0);
    const auto before=target;
    if (!clip.paste(target,false,placed)) return 1;
    check(target.active==4 && target.multi==0b1111100 && target.count()==5 &&
          target.layers[0]==before.layers[0] && target.layers[1]==before.layers[1] &&
          std::equal(before.layers.begin()+2,before.layers.end(),target.layers.begin()+7),
          "Paste inserts above the destination group and selects exactly the new rows");
    const int first=target.layers[2].group,second=target.layers[3].group;
    check(first>2 && second>2 && first!=second && first==target.layers[4].group &&
          second==target.layers[6].group && !target.layers[5].group,
          "Each copied group gets its own unused ID while independent rows stay independent");
    check(target.groups[first]==original.groups[1] && target.groups[second]==original.groups[2] &&
          target.groups[1]==before.groups[1] && target.groups[2]==before.groups[2] &&
          !target.visible(4) && target.layers[4].visible && target.locked(3) && !target.layers[3].locked,
          "Group names, visibility, locks and collapse state survive remapping without changing member settings");
    constexpr int order[]={0,2,3,4,5};
    bool exact=true;
    for (int i=0;i<5;++i) {
        auto expected=original.layers[order[i]];
        expected.group=target.layers[2+i].group;
        exact&=target.layers[2+i]==expected;
    }
    check(exact && target.layers[2].locked && !target.layers[2].visible && target.layers[3].opacity==57,
          "Matching sails preserve order, off-hem sources, settings and empty layers after source edits");
    const auto full=target;
    placed={1,2,3,4,.5f};
    const auto unchanged=placed;
    check(!clip.paste(target,false,placed) && target==full && target.groups==full.groups && target.active==full.active &&
          target.multi==full.multi && placed==unchanged && clip.count()==5,
          "Insufficient space leaves every layer, selection and handle untouched");

    auto fitted=[&](const auto& stack,bool jib,int start=1) {
        LayerBounds bounds;
        float scale=0,dx=0,dy=0;
        for (int i=0;i<5;++i) {
            LayerTransform src,dst;
            src.open(original.layers[order[i]]);
            dst.open(stack.layers[start+i]);
            if (!src.active()) {
                if (dst.active()) return false;
                continue;
            }
            const auto& a=src.box;
            const auto& b=dst.box;
            if (!i) {
                scale=b.w/a.w;
                dx=b.x-scale*a.x;
                dy=b.y-scale*a.y;
            }
            if (!dst.active() || dst.source!=src.source || b.angle!=a.angle ||
                dst.clipped(stack.current().width(),stack.current().height(),jib) ||
                !near(b.w,scale*a.w) || !near(b.h,scale*a.h) ||
                !near(b.x,scale*a.x+dx) || !near(b.y,scale*a.y+dy)) return false;
            bounds.include(b);
        }
        const auto box=bounds.box();
        return scale>0 && (jib || (near(box.x,stack.current().width()/2.f) &&
                                   near(box.y,stack.current().height()/2.f)));
    };
    LayerStack<36> flag;
    if (!clip.paste(flag,false,placed)) return 1;
    check(flag.multi==0b111110 && flag.active==3 && fitted(flag,false),
          "Fitting a sail to a flag scales every rotated source and offset together, including hidden ink");
    clip.copy(flag);
    LayerStack<64> jib;
    jib.setStyle(PaintStyle::Pixel);
    check(clip.paste(jib,true,placed) && fitted(jib,true),
          "A second transfer to the Pixel jib keeps all original sources and fits the triangular cut");
    check(jib.groups[jib.layers[1].group]==original.groups[1] && jib.groups[jib.layers[2].group]==original.groups[2],
          "Copying folders from a sail through a flag to a jib preserves both sets of group settings");
    LayerStack<64> square;
    check(clip.paste(square,false,placed) && fitted(square,false),
          "Reusing the flag selection on a square sail preserves the entire arrangement");

    flag.select(1);
    clip.copy(flag);
    check(clip.count()==2 && clip.paste(flag,false,placed) && flag.grouped() && flag.count()==2 &&
          flag.selected().group!=flag.layers[1].group && flag.selected().locked,
          "Copying a group onto the same flag creates an independent group with its locks");
    flag.select(1,false,false,true);
    clip.copy(flag);
    const auto folder=flag.layers[1].group;
    check(clip.count()==1 && clip.paste(flag,false,placed) && !flag.multi &&
          !flag.selected().group && flag.selected().locked && flag.selected().name==clip.name,
          "Copying only one member clears the previous selection and leaves the new layer independent");
    check(flag.active==4 && flag.layers[1].group==folder && flag.layers[3].group==folder &&
          flag.groups[folder]==original.groups[1],"A single paste above an isolated member keeps its group intact");

    LayerStack<36> singleton;
    singleton.selected().group=1;
    singleton.groups[1]={"North star",false,true,true};
    clip.copy(singleton);
    LayerStack<64> grouped;
    grouped.layers.resize(4);
    grouped.layers[0].group=grouped.layers[1].group=1;
    grouped.groups[1]={"Existing"};
    grouped.select(0);
    check(clip.count()==1 && clip.paste(grouped,false,placed) && grouped.active==2 &&
          grouped.selected().group>1 && grouped.groups[grouped.selected().group]==singleton.groups[1] &&
          grouped.groups[1].name=="Existing" && grouped.layers[1].group==1,
          "A named one-layer folder keeps its identity and pastes above the entire destination group");

    singleton.select(0);
    if (!singleton.add()) return 1;
    singleton.multi=3;
    clip.copy(singleton);
    grouped.select(0,false,false,true);
    check(clip.count()==2 && clip.paste(grouped,false,placed) && grouped.multi==0b1100 &&
          grouped.layers[0].group==1 && grouped.layers[1].group==1,
          "Pasting several rows above one selected child also leaves the existing folder together");

    LayerStack<36> blank;
    blank.clear();
    if (!blank.add()) return 1;
    blank.multi=3;
    clip.copy(blank);
    while (target.layers.size()<maxLayers-2) if (!target.add()) return 1;
    check(clip.count()==2 && clip.paste(target,false,placed) && target.layers.size()==maxLayers &&
          target.count()==2 && placed==LayerBox{} && !inkBounds(target.current()).w,
          "An all-empty selection fills the final two slots without inventing artwork");

    // The top folder contains just one child. They select the same five
    // rows, but copying the child's header should leave the parent behind.
    auto family=original;
    family.groups[1].parent=family.groups[2].parent=9;
    family.layers[4].group=9;
    family.groups[9]={"Badge",true,false,true,3};
    family.groups[3]={"Heraldry",false,true,false};
    family.selectGroup(3);
    clip.copy(family);
    LayerStack<36> banner;
    banner.layers.resize(4);
    banner.layers[0].group=2;
    banner.layers[1].group=banner.layers[2].group=9;
    banner.layers[3].name="Border";
    banner.groups[2]={"Detail",true,false,false,9};
    banner.groups[9]={"Trim",true,false,false,1};
    banner.groups[1]={"Existing"};
    banner.select(0,false,false,true);
    const auto existing=banner;
    if (!clip.paste(banner,false,placed)) return 1;
    const int rose=banner.layers[3].group,rays=banner.layers[4].group,badge=banner.layers[6].group;
    const int top=banner.groups[badge].parent;
    check(banner.multi==0b11111000 && banner.focusGroup==top && banner.selectedGroup()==top &&
          top && banner.groups[top]==family.groups[3] && banner.groups[badge].name=="Badge" &&
          banner.groups[badge].collapsed && banner.groups[rose].parent==badge &&
          banner.groups[rays].parent==badge && !banner.groups[rose].visible && banner.groups[rays].locked &&
          banner.layers[5].group==rose && banner.layers[7].group==rays,
          "A parent with no direct layers retains its children, settings and selection on the flag");
    check(std::equal(existing.layers.begin(),existing.layers.begin()+3,banner.layers.begin()) &&
          banner.layers.back()==existing.layers.back() && banner.groups[1]==existing.groups[1] &&
          banner.groups[2]==existing.groups[2] && banner.groups[9]==existing.groups[9] && fitted(banner,false,3),
          "A nested destination receives the fitted artwork above its entire family without reusing its IDs");

    banner.selectGroup(badge);
    clip.copy(banner);
    LayerStack<64> triangle;
    triangle.setStyle(PaintStyle::Pixel);
    if (!clip.paste(triangle,true,placed)) return 1;
    const int emblem=triangle.layers[4].group;
    check(emblem && triangle.focusGroup==emblem && triangle.selectedGroup()==emblem &&
          triangle.groups[emblem].name=="Badge" && !triangle.groups[emblem].parent &&
          triangle.groups[triangle.layers[1].group].parent==emblem &&
          triangle.groups[triangle.layers[2].group].parent==emblem && fitted(triangle,true),
          "Copying only the inner folder to the jib omits its identical-mask parent and keeps the rotated sources");

    // One layer can occupy nearly every folder slot through its ancestors.
    auto chain=[](int n) {
        LayerStack<64> stack;
        stack.selected().group=1;
        for (int i=1;i<n;++i) stack.groups[i].parent=i+1;
        stack.selectGroup(n);
        return stack;
    };
    auto crowded=chain(maxLayers-2);
    const auto untouched=crowded;
    placed=unchanged;
    check(!clip.groupsFit(crowded) && !clip.paste(crowded,false,placed) && crowded==untouched &&
          crowded.focusGroup==untouched.focusGroup && crowded.active==untouched.active &&
          crowded.multi==untouched.multi && placed==unchanged,
          "Running out of folder IDs leaves the artwork, selection and handles untouched despite spare layer slots");
    auto exactFit=chain(maxLayers-3);
    check(clip.groupsFit(exactFit) && clip.paste(exactFit,false,placed) && exactFit.freeGroup()==0 &&
          exactFit.selectedGroup()>maxLayers-3 && exactFit.count()==5,
          "A subtree can use the last three folder IDs without reserving its former ancestor");

    family.focusGroup=0;
    family.active=0;
    family.multi=0b001011;
    clip.copy(family);
    auto lastSlot=chain(maxLayers-1);
    check(clip.groupsFit(lastSlot) && clip.paste(lastSlot,false,placed) && !lastSlot.focusGroup &&
          lastSlot.layers[1].group==maxLayers && !lastSlot.layers[2].group &&
          lastSlot.layers[3].group==maxLayers && lastSlot.groups[maxLayers]==original.groups[1],
          "A full child plus an unrelated row copies just that child without inventing partial ancestors");

    LayerStack<36> partial;
    partial.layers.resize(3);
    for (auto& layer:partial.layers) layer.group=5;
    partial.groups[5]={"Crew",false,true,true};
    partial.multi=3;
    clip.copy(partial);
    LayerStack<64> pair;
    check(clip.paste(pair,false,placed) && !pair.focusGroup && pair.layers[1].group &&
          pair.layers[1].group==pair.layers[2].group && pair.groups[pair.layers[1].group]==LayerGroup{},
          "A partial flat group still pastes as a fresh group of the directly selected members");
    return failed ? 1 : 0;
}
