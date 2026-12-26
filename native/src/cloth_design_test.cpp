#include "cloth_design.hpp"
#include <cstdio>

int main() {
    using namespace sea;
    using namespace shipyard;
    using Cut=ClothDesign::Cut;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    Paint art;
    ClothDesign design,loaded;
    check(!design.capture(art,false,0) && design.encode().empty() && !design.clipboard().ready(),
          "A plain base layer cannot be exported as a folder");

    // A parent with only one child, two interleaved subfolders and unrelated rows.
    art.sails[0].current().solid(0xff8020);
    auto& flag=art.flag;
    flag.layers.resize(7);
    for (int i=0;i<7;++i) {
        auto& layer=flag.layers[i];
        layer.name="Mark "+std::to_string(i);
        layer.image.style=PaintStyle::Pixel;
        layer.image.solid(clearDye);
        layer.image.edit()[i*97]=0x70345678+i;
    }
    flag.layers[0].group=flag.layers[6].group=2;
    flag.groups[2]={"Other"};
    flag.layers[1].group=flag.layers[4].group=1;
    flag.layers[2].group=flag.layers[5].group=7;
    flag.groups[1]={"Rays",false,false,true,4};
    flag.groups[7]={"Compass",true,true,false,4};
    flag.groups[4]={"Details",true,false,true,12};
    flag.groups[12]={"Emblem",false,true,true,9};
    flag.groups[9]={"Omit this parent"};
    flag.layers[1].locked=true;
    flag.layers[4].visible=false;
    flag.layers[5].opacity=46;
    Painting<64> fine;
    fine.solid(clearDye);
    fine.edit()[2]=0x72f76511;
    fine.edit().back()=0x27aabb;
    LayerRaster ink;
    ink.capture(fine);
    flag.layers[2].place(ink,{-25.25f,18.75f,19,12,.6f});
    ink.bounds={-2.5f,1.5f,3,1};
    ink.expanded=std::make_shared<const std::vector<uint32_t>>(
        std::initializer_list<uint32_t>{0x7688cc,clearDye,0x41993377});
    flag.layers[5].place(ink,{25,11,9,3,-.3f});
    flag.selectGroup(12);
    flag.active=2;
    flag.multi=flag.members(12);
    if (!design.capture(art,true,0)) return 1;
    const auto& saved=design.paint.flag;
    check(design.cut==Cut::Flag && design.root==12 && design.paint.sails==Paint{}.sails &&
          saved.layers.size()==4 && saved.active==1 && !saved.multi && saved.focusGroup==12 &&
          saved.layers[0]==flag.layers[1] && saved.layers[1]==flag.layers[2] &&
          saved.layers[2]==flag.layers[4] && saved.layers[3]==flag.layers[5],
          "Only the selected folder survives with original order, locks, opacity and active member");
    check(saved.groups[1]==flag.groups[1] && saved.groups[7]==flag.groups[7] &&
          saved.groups[4]==flag.groups[4] && saved.groups[12]==LayerGroup{"Emblem",false,true,true} &&
          saved.groups[2]==LayerGroup{} && saved.groups[9]==LayerGroup{},
          "Export keeps descendants and drops an ancestor with exactly the same members");
    const auto bytes=design.encode();
    flag.layers[1].image.solid(0);
    flag.groups[4].name="Changed";
    check(bytes.starts_with("CD1:F:12:10:") && bytes==design.encode() && loaded.decode(bytes) &&
          loaded.encode()==bytes && loaded.paint==design.paint && loaded.paint.flag.focusGroup==12 &&
          loaded.paint.flag.active==1 && !loaded.paint.flag.multi,
          "A snapshot is independent of later edits and restores the active member and folder focus");
    auto clipboard=loaded.clipboard();
    LayerStack<64> sail;
    sail.selected().group=1;
    LayerBox placement;
    if (!clipboard.paste(sail,false,placement)) return 1;
    check(sail.count()==4 && sail.active==2 && sail.selectedGroup()!=1 &&
          sail.groups[sail.selectedGroup()].name=="Emblem" && sail.layers[1].group!=sail.layers[2].group &&
          sail.groups[sail.layers[1].group].parent==sail.groups[sail.layers[2].group].parent &&
          sail.layers[2].placement && sail.layers[2].placement->source==saved.layers[1].placement->source &&
          sail.layers[4].placement && sail.layers[4].placement->source==ink,
          "Flag artwork pastes onto a sail with separate siblings, native pixels and expanded off-hem sources");

    flag.selectGroup(4);
    check(loaded.capture(art,true,0) && loaded.root==4 && loaded.paint.flag.groups[4].parent==0 &&
          loaded.paint.flag.groups[12]==LayerGroup{},"Choosing a child header exports only its subtree");
    auto& single=art.sails[3];
    single.selected().group=1;
    check(loaded.capture(art,false,3) && loaded.cut==Cut::Sail && loaded.paint.sails[0]==single &&
          loaded.paint.sails[3]==LayerStack<64>{} && loaded.paint.flag==LayerStack<36>{} &&
          loaded.decode(loaded.encode()) && loaded.clipboard().count()==1,
          "An unnamed one-layer group from a later mast round trips in the square sail slot");
    auto& jib=art.sails[jibIndex];
    jib.selected().group=6;
    jib.groups[6]={"Stay"};
    check(loaded.capture(art,false,jibIndex) && loaded.cut==Cut::Jib && loaded.decode(loaded.encode()) &&
          loaded.paint.sails[jibIndex]==jib && loaded.paint.sails[0]==LayerStack<64>{},
          "Jib snapshots keep the triangular cut and its plain stock cloth");

    const auto prior=loaded.encode();
    flag.select(1,false,false,true);
    check(!loaded.capture(art,true,0) && !loaded.capture(art,false,-1) &&
          !loaded.capture(art,false,jibIndex+1) && loaded.encode()==prior,
          "A partial selection or invalid mast cannot replace the last good snapshot");
    auto reject=[&](std::string_view input) {return !loaded.decode(input) && loaded.encode()==prior;};
    const auto body=bytes.substr(9);
    check(reject("") && reject("CD2:F:12:"+body) && reject("CD1:Q:12:"+body) &&
          reject("CD1:S:12:"+body) && reject("CD1:F:00:"+body) && reject("CD1:F:13:"+body) &&
          reject("CD1:F:0x:"+body) && reject("CD1:F:04:"+body) && reject("CD1:F:09:"+body),
          "Wrong versions, cuts, malformed IDs, stale roots and nested roots are rejected atomically");
    check(reject(bytes.substr(0,8)) && reject(bytes.substr(0,bytes.size()-1)) && reject(bytes+"!") &&
          reject(bytes+std::string(maxPlanSize,'A')),"Truncated, trailing and oversized records leave the design intact");
    auto malformed=design;
    auto rejectsPaint=[&] {
        const auto payload=encodePaint(malformed.paint);
        return !payload.empty() && malformed.encode().empty() && reject("CD1:F:12:"+payload);
    };
    malformed.paint.sails[2].selected().locked=true;
    check(rejectsPaint(),"Imports exclude unrelated cloth");
    malformed=design;
    malformed.paint.flag.layers.emplace_back().image.style=PaintStyle::Pixel;
    check(rejectsPaint(),"Ungrouped layers beside the design are rejected");
    malformed.paint.flag.layers.back().group=3;
    check(rejectsPaint(),"Two root groups cannot replace a single saved design");
    malformed=design;
    malformed.paint.flag.groups[3].name="Unused";
    check(malformed.encode().empty(),"Unused group metadata cannot be exported");

    Paint full;
    auto& complete=full.sails[0];
    complete.layers.resize(maxLayers);
    for (int i=0;i<maxLayers;++i) {
        complete.layers[i].name="Stripe "+std::to_string(i);
        complete.layers[i].group=1;
        complete.layers[i].image.style=PaintStyle::Pixel;
        complete.layers[i].image.solid(0x482134+i);
    }
    complete.active=4;
    complete.groups[1]={"All stripes"};
    if (!loaded.capture(full,false,0) || !loaded.decode(loaded.encode())) return 1;
    auto replacement=loaded.clipboard();
    LayerStack<64> destination;
    destination.layers.resize(maxLayers);
    destination.setStyle(PaintStyle::Pixel);
    destination.layers[1].group=3;
    destination.groups[3]={"Prior artwork",false,true,true};
    const auto locked=destination;
    const auto oldBox=placement;
    check(!replacement.paste(destination,false,placement,true) && destination==locked && placement==oldBox,
          "A hidden locked folder protects the entire target from replacement");
    destination.groups[3].locked=false;
    destination.layers.back().locked=true;
    check(!replacement.paste(destination,false,placement,true) && destination.layers.back().locked,
          "An individually locked row also prevents replacement");
    destination.layers.back().locked=false;
    check(!replacement.paste(destination,false,placement) && replacement.paste(destination,false,placement,true) &&
          destination==complete && destination.active==4 && destination.count()==maxLayers &&
          destination.focusGroup==1 && destination.groups[3]==LayerGroup{},
          "Replacing a full stack with a twelve-layer design leaves no old rows or extra base layer");
    return failed ? 1 : 0;
}
