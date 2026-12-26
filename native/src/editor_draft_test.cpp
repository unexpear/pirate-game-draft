#include "editor_draft.hpp"
#include "layer_transform.hpp"
#include <cstdio>
#include <limits>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    EditorDraft draft,loaded;
    auto& plan=draft.plan;
    draft.sail=3;
    draft.mast=-5;
    draft.rib=500;
    const auto stock=draft.encode();
    check(!stock.empty() && loaded.decode(stock) && !loaded.build.order.empty() &&
          loaded.build.order==buildOrder(makeShipFromConfig(plan),draft.build.tradition) &&
          loaded.encode()==stock && loaded.sail==0 && loaded.mast==0 &&
          loaded.rib==int(ribLayout(plan).size())-2 && draft.rib==500,
          "A blank draft rebuilds its starter order and clamps stale choices without changing the editor");

    // Resize a one-texel stripe to width 1, then shrink it again as part
    // of a full-sail group. Its height would be 1/262144 of a texel.
    EditorDraft small;
    auto& layers=small.plan.paint.sails[0];
    layers.current().solid(bareCloth);
    if (!layers.add()) return 1;
    std::fill_n(layers.current().edit().begin(),512,0x993311);
    const auto stripe=layers.current();
    LayerTransform edit;
    edit.openSelection(layers);
    edit.box={128,128,1,1.f/512,.2f};
    edit.place(layers);
    layers.multi=3;
    edit.openSelection(layers);
    edit.box={256,256,1,1,0};
    edit.place(layers);
    const auto& fine=layers.selected().placement;
    check(fine && fine->box==LayerBox{255.75f,255.75f,1.f/512,LayerBox::minExtent,.2f} &&
          loaded.decode(small.encode()) && loaded.plan.paint==small.plan.paint,
          "A twice-shrunk stripe retains its centre, rotation and width through a draft save");
    layers.setStyle(PaintStyle::Pixel);
    check(loaded.decode(small.encode()) && loaded.plan.paint==small.plan.paint &&
          loaded.plan.paint.sails[0].selected().placement &&
          std::get<Painting<64>>(loaded.plan.paint.sails[0].selected().placement->source.original)==stripe,
          "Changing density after shrinking a group keeps the full-resolution stripe recoverable");

    plan.name="Red \"Dawn\" \\ II";
    plan.cargoMass=1621.875;
    plan.hasHelm=false;
    plan.ribs=ribLayout(plan);
    plan.masts={{.41,7,5},{.68,8,6}};
    draft.planning=false;
    draft.tool=4;
    draft.sail=jibIndex;
    draft.flag=true;
    draft.sailDown=draft.flagDown=true;
    draft.closeView=false;
    draft.mast=1;
    draft.rib=3;
    auto& first=plan.paint.sails[0];
    first.layers.resize(2);
    first.layers[0].group=first.layers[1].group=1;
    first.groups[1]={"Star",true,false,true,2};
    first.groups[2]={"Emblem",false,true,false};
    first.selectGroup(2);
    first.multi=3;
    first.active=0;
    Painting<36> source;
    source.style=PaintStyle::Pixel;
    source.solid(clearDye);
    source.edit()[2]=0xc82e37;
    source.edit()[1000]=0x74255266;
    LayerRaster input;
    input.capture(source);
    first.selected().place(input,{-40,64,110,82,.6f});
    for (int i=1;i<=jibIndex;++i) {
        auto& stack=plan.paint.sails[i];
        stack.add();
        stack.multi=i%2 ? 2 : 3;
        stack.current().edit()[i]=0x552222+i;
    }
    plan.paint.flag.add();
    plan.paint.flag.multi=3;
    plan.paint.flag.current()=source;
    plan.paint.flag.layers.front().image.style=PaintStyle::Pixel;

    const auto ship=makeShipFromConfig(plan);
    auto& build=draft.build;
    build.start(ship,BuildTradition::English);
    build.finishStep(ship);
    if (build.choices(ship)<2 || !build.fit(ship,build.placed+1)) return 1;
    build.finishStep(ship);
    if (!build.fit(ship,build.placed,true)) return 1;
    const auto saved=draft.encode();
    if (saved.empty() || !loaded.decode(saved)) return 1;
    check(loaded.plan==plan && loaded.plan.name==plan.name && loaded.plan.cargoMass==plan.cargoMass &&
          loaded.encode()==saved && saved.find("\nST10 ")!=std::string::npos,
          "The full blueprint, quoted name, cargo and equipment round trip deterministically");
    check(!loaded.planning && loaded.flag && loaded.sailDown && loaded.flagDown && !loaded.closeView &&
          loaded.tool==4 && loaded.mast==1 && loaded.rib==3 && loaded.sail==jibIndex,
          "Draft restores tool, construction mode, both cloth views and selected rib, mast and jib");
    const auto& restored=loaded.plan.paint;
    bool selections=true;
    for (int i=0;i<=jibIndex;++i)
        selections&=restored.sails[i].multi==plan.paint.sails[i].multi &&
                    restored.sails[i].active==plan.paint.sails[i].active;
    check(selections && restored.flag.multi==3 && restored.sails[0].selectedGroup()==2 &&
          restored.sails[0].focusGroup==2 && restored.sails[0].selected().placement &&
          restored.sails[0].selected().placement->source==input,
          "Every cloth selection, nested folder focus and hidden layer source survives a draft save");
    check(loaded.build.placed==build.placed && loaded.build.order==build.order &&
          loaded.build.history==build.history && loaded.build.tradition==build.tradition &&
          loaded.build.order!=buildOrder(ship,build.tradition),
          "The installation order and undo history retain out-of-order ribs and paired planks");
    loaded.build.undo();
    check(loaded.build.placed==build.history.back() &&
          int(loaded.build.assembled(ship).pieces.size())==build.history.back(),
          "Undo after restoration removes one complete installation");
    if (!loaded.decode(saved)) return 1;
    auto reject=[&](std::string_view text){return !loaded.decode(text) && loaded.encode()==saved;};
    check(reject("") && reject("ED2"+saved.substr(3)) && reject(saved.substr(0,saved.size()-1)) &&
          reject(saved+"x") && reject(saved.substr(0,saved.find('\n'))),
          "Unknown versions, trailing bytes and truncated saves leave the current editor intact");

    // Use a single-token name so individual metadata fields can be replaced.
    draft.plan.name="Example";
    const auto wire=draft.encode();
    auto damaged=[&](int field,std::string bad) {
        auto bytes=wire;
        size_t offset=0;
        while (field-->0) offset=bytes.find(' ',offset)+1;
        const auto end=bytes.find_first_of(" \n",offset);
        bytes.replace(offset,end-offset,bad);
        return reject(bytes);
    };
    check(damaged(2,"2") && damaged(7,"5") && damaged(8,"3") && damaged(9,"2") && damaged(10,"0") &&
          damaged(13,"-123") && damaged(13,"inf"),"Invalid modes, choices and cargo are rejected");
    check(damaged(15,"12") && damaged(16,"2") && damaged(16,"4096") && damaged(26,"-1"),
          "Stale folder references and selection bits cannot be loaded");
    check(damaged(27,"-1") && damaged(28,"99999999") && damaged(29,"-1") &&
          damaged(30,std::to_string(build.order[0])) && damaged(29,std::to_string(build.total())),
          "Construction order must be a complete permutation of actual pieces");
    check(damaged(29+build.total(),"99999999") && damaged(31+build.total(),"0") &&
          damaged(30+build.total(),std::to_string(build.placed)),
          "Invalid history counts, duplicates and entries beyond the placed pieces are rejected");
    draft.plan.cargoMass=std::numeric_limits<double>::quiet_NaN();
    check(draft.encode().empty(),"Invalid cargo is never written");
    draft.plan.cargoMass=0;
    build.order[1]=build.order[0];
    check(draft.encode().empty(),"Duplicate pieces cannot be saved");
    return failed ? 1 : 0;
}
