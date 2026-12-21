#include "construction.hpp"
#include "layer_raster.hpp"

#include <cstdio>

int main() {
    using namespace sea;
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };

    // A plan written before groups existed, with six unnamed base layers.
    const std::string legacy="7:IBAABBPA-IBAABBPA-IBAABBPA-IBAABBPA-IBAIBBPA-IBAABBPA-";
    Paint old;
    old.flag.selected().locked=true;
    old.sails[0].selected().group=1;
    check(decodePaint(legacy,old) && encodePaint(old)==legacy &&
          !old.flag.selected().locked && !old.sails[0].selected().group,
          "ST7 resets prior groups and locks and re-encodes byte for byte");
    auto st6=legacy;
    st6.front()='6';
    check(decodePaint(st6,old) && encodePaint(old)==legacy,"ST6 layers remain unlocked and independent");

    ShipConfig plan,loaded;
    auto method=BuildTradition::English;
    const auto plain=blueprint(plan,method);
    auto& flag=plan.paint.flag;
    flag.selected().locked=true;
    const auto locked=blueprint(plan,method);
    check(plain.starts_with("ST7 ") && locked.starts_with("ST8 ") && readBlueprint(locked,loaded,method) &&
          loaded.paint.flag.selected().locked && !loaded.paint.flag.selected().group,
          "A lock on the flag alone upgrades the plan");
    check(deserialize(serialize(makeShipFromConfig(plan))).paint.flag.selected().locked,
          "A lock on untouched cloth survives launch and ship serialization");
    flag.selected().locked=false;
    check(blueprint(plan,method)==plain,"Removing the last lock restores the original ST7 file");

    auto& sail=plan.paint.sails[0];
    sail.layers.resize(3);
    sail.active=2;
    sail.layers[0].group=sail.layers[2].group=maxLayers;
    check(encodePaint(plan.paint).starts_with("8:"),"A group alone upgrades the artwork");
    sail.layers[0].locked=true;
    sail.layers[1].visible=false;
    sail.layers[1].locked=true;
    sail.layers[1].opacity=0;
    sail.layers[2].name="Compass rose";
    sail.layers[2].opacity=47;

    Painting<36> mark;
    mark.style=PaintStyle::Pixel;
    mark.solid(clearDye);
    mark.edit().front()=0x660a3fc2;
    mark.edit().back()=0xfde270;
    LayerRaster source;
    source.capture(mark);
    sail.layers[2].place(source,{-15.25f,78.75f,121,60,.7f});
    flag.layers.resize(2);
    flag.layers[0].group=flag.layers[1].group=maxLayers;
    flag.layers[0].visible=false;
    flag.layers[1].locked=true;
    source.bounds={-2.5f,1.5f,3,1};
    source.expanded=std::make_shared<const std::vector<uint32_t>>(
        std::initializer_list<uint32_t>{0xcaf168,clearDye,0x56123456});
    flag.layers[1].place(source,{-100,29,6,2,-.2f});
    plan.paint.sails[jibIndex].selected().locked=true;

    // Temporarily select a different pair without changing the saved group.
    sail.multi=0b110;
    const auto text=blueprint(plan,BuildTradition::Viking);
    if (!text.starts_with("ST8 ") || !readBlueprint(text,loaded,method)) return 1;
    check(method==BuildTradition::Viking && loaded.paint==plan.paint && loaded.paint.sails[0].active==2 &&
          blueprint(loaded,method)==text,"ST8 preserves visibility, lock, group, opacity and active layer together");
    check(sail.mask()==0b110 && loaded.paint.sails[0].multi==0 && loaded.paint.sails[0].mask()==0b101 &&
          loaded.paint.flag.mask()==0b11,"Selection masks restore per cloth from saved groups");
    const auto& restored=loaded.paint.flag.layers[1];
    check(restored.locked && restored.group==maxLayers && restored.placement &&
          restored.placement->source==source && loaded.paint.sails[0].selected().placement &&
          loaded.paint.sails[0].selected().image==sail.selected().image,
          "Ordinary and expanded sources retain transparency and off-cloth transforms");
    check(deserialize(serialize(makeShipFromConfig(plan))).paint==plan.paint,
          "Ship serialization keeps independent groups on the flag and sail");

    const auto art=text.rfind(' ')+1;
    auto rejects=[&](std::string bad) {
        return !readBlueprint(bad,loaded,method) && blueprint(loaded,method)==text;
    };
    auto bad=text;
    bad[2]='7';
    check(rejects(bad),"Blueprint and artwork versions must agree");
    bad[art]='7';
    check(rejects(bad),"ST7 rejects lock and group bits in a visibility digit");
    bad=text;
    // Paint version, stack style/count/active, stencil, then layer flags.
    bad[art+6]='0'; // base-85 value 52, group 13
    check(rejects(bad) && rejects(text.substr(0,art+6)) && rejects(text.substr(0,text.size()-1)),
          "Invalid groups and truncated records leave the current design intact");

    // A folded group with no custom name still uses its local display name.
    auto& pennant=flag.groups[maxLayers];
    pennant.collapsed=true;
    const auto collapsed=blueprint(plan,method);
    check(collapsed.starts_with("ST9 ") && readBlueprint(collapsed,loaded,method) &&
          loaded.paint.flag.groups[maxLayers]==pennant && loaded.paint.flag.groupName(maxLayers)=="Group 12" &&
          loaded.paint.sails[0].groups[maxLayers]==LayerGroup{},
          "Collapse alone upgrades the plan and stays local to one cloth");
    pennant={};
    check(blueprint(plan,method)==text && readBlueprint(text,loaded,method) &&
          loaded.paint.flag.groups[maxLayers]==LayerGroup{} && loaded.paint.sails[0].layers==sail.layers,
          "ST8 resets group settings and preserves interleaved members in their original order");

    // The group IDs appear in reverse order and alternate down the stack.
    sail.layers.emplace_back();
    sail.layers[1].group=sail.layers[3].group=2;
    sail.groups[2]={std::string(24,'~'),true,false,true};
    sail.groups[maxLayers]={"Compass : North / South",false,true,false};
    pennant.name="~";
    const auto named=blueprint(plan,method);
    if (!named.starts_with("ST9 ") || !readBlueprint(named,loaded,method)) return 1;
    auto& reopened=loaded.paint.sails[0];
    check(loaded.paint==plan.paint && reopened.active==2 && reopened.mask()==0b0101 &&
          blueprint(loaded,method)==named && deserialize(serialize(makeShipFromConfig(plan))).paint==plan.paint,
          "ST9 keeps names, stacking order, group flags and retained sources through saves and launch");
    check(!reopened.visible(2) && reopened.locked(2) && reopened.layers[2].visible && !reopened.layers[2].locked &&
          !reopened.visible(1) && reopened.locked(1) && reopened.visible(3) && !reopened.locked(3),
          "Group visibility and locks leave each member's own switches intact");

    // The final flag group has a one-character name. Its record occupies
    // four digits for flags, length, and the two digits of the character.
    auto invalidRecord=[&](std::string_view suffix) {
        auto damaged=named.substr(0,named.size()-4);
        damaged+=suffix;
        return !readBlueprint(damaged,loaded,method) && blueprint(loaded,method)==named;
    };
    check(invalidRecord("IBBp") && invalidRecord("BZBp") && invalidRecord("BBAA") &&
          invalidRecord("BBBq") && invalidRecord("BBB") && invalidRecord(""),
          "Bad group flags, invalid ASCII, oversized and truncated names cannot replace a saved plan");
    pennant.name=std::string(25,'a');
    check(encodePaint(plan.paint).empty(),"Group names stop at 24 characters");
    pennant.name="north\nsouth";
    check(encodePaint(plan.paint).empty(),"Group names accept printable ASCII only");
    pennant={};

    // Two interleaved folders share a parent, which itself sits inside an
    // outer folder. Neither ancestor has any layers directly assigned to it.
    sail.groups[2].parent=sail.groups[maxLayers].parent=7;
    sail.groups[7]={"Details",true,false,true,4};
    sail.groups[4]={"Full design",false,true,false};
    sail.multi=0;
    sail.focusGroup=4;
    flag.layers[0].group=flag.layers[1].group=1;
    flag.groups[1].parent=2;
    flag.groups[2].parent=3;
    const auto nested=blueprint(plan,method);
    const auto artwork=nested.rfind(' ')+1;
    if (!nested.starts_with("ST10 ") || nested.substr(artwork,3)!="10:" ||
        !readBlueprint(" \t"+nested+"\r\n",loaded,method)) return 1;
    check(loaded.paint==plan.paint && loaded.paint.sails[0].focusGroup==0 &&
          loaded.paint.sails[0].active==2 && loaded.paint.sails[0].groups[7]==sail.groups[7] &&
          blueprint(loaded,method)==nested && deserialize(serialize(makeShipFromConfig(plan))).paint==plan.paint,
          "ST10 keeps three-level folders, interleaved layers and placements while clearing temporary focus");
    auto refuse=[&](std::string damaged) {
        return !readBlueprint(damaged,loaded,method) && blueprint(loaded,method)==nested;
    };
    check(refuse("ST11"+nested.substr(4)) && refuse("ST010"+nested.substr(4)) &&
          refuse("ST9"+nested.substr(4)) && refuse("ST5"+nested.substr(4)) &&
          refuse(nested.substr(0,artwork)+"9:"+nested.substr(artwork+3)),
          "Unknown, padded and mismatched versions leave the prior plan intact");

    // Flag groups 1 -> 2 -> 3 have a two-digit mask and one parent,
    // one visibility digit and a zero-length name per group.
    const std::string tail="AHCBADBAABA";
    if (!nested.ends_with(tail)) return 1;
    auto invalidTree=[&](std::string_view suffix) {
        auto damaged=nested.substr(0,nested.size()-tail.size());
        damaged+=suffix;
        return refuse(damaged);
    };
    check(invalidTree("AHBBADBAABA") && invalidTree("AHCBADBABBA") && invalidTree("AHCBADBANBA"),
          "Self-parenting, cyclic and out-of-range parent IDs are rejected");
    check(invalidTree("AGDBAABA") && invalidTree("ADCBADBA") && invalidTree("AHCBAABAABA") &&
          invalidTree("}}CBADBAABA") && invalidTree("AHCBADBAAB"),
          "Missing, orphaned, oversized and truncated group records are rejected");
    flag.groups[3].parent=-1;
    check(encodePaint(plan.paint).empty(),"Negative parent IDs cannot be saved");
    flag.groups[3].parent=1;
    check(encodePaint(plan.paint).empty(),"A three-folder cycle cannot be saved");
    flag.groups[3].parent=maxLayers+1;
    check(encodePaint(plan.paint).empty(),"Oversized parent IDs cannot be saved");
    flag.groups[3].parent=0;
    flag.groups[4].parent=3;
    check(encodePaint(plan.paint).empty(),"An unattached child folder cannot be saved");
    flag.groups[4]={};
    for (int id=3;id<maxLayers;++id) flag.groups[id].parent=id+1;
    Paint deepest;
    check(decodePaint(encodePaint(plan.paint),deepest) && deepest==plan.paint,
          "All available group slots can form one chain");

    flag.layers[1].group=-1;
    check(blueprint(plan,method).empty(),"Negative group IDs cannot be written");
    flag.layers[1].group=maxLayers+1;
    check(blueprint(plan,method).empty(),"Oversized group IDs cannot be written");
    return failed ? 1 : 0;
}
