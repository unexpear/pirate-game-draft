#include "layer_memory.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
        if (!ok) ++failed;
    };
    sea::Painting<36> flag;
    flag.style=sea::PaintStyle::Pixel;
    flag.solid(0x075881);
    flag.edit()[7*64+6]=0xee5511;
    LayerMemory memory,loaded;
    memory.source={63,35};
    auto& area=memory.selection;
    area.shape=SelectionShape::Ellipse;
    area.press(flag,3,4);
    area.drag(flag,9,10);
    area.press(flag,6,7);
    area.drag(flag,24,13);
    const auto bytes=memory.encode(64,36,false);
    if (bytes.empty() || !loaded.decode(bytes,64,36,false)) return 1;
    check(loaded.source==memory.source && loaded.selection.mask()==area.mask() &&
          loaded.selection.stamp().floating && loaded.encode(64,36,false)==bytes,
          "A floating ellipse and a clone sample in the last flag texel round-trip");
    check(loaded.pixelCost()==64*36+49+25,
          "The decoded budget includes the background, lifted image and both masks");

    auto reject=[&](std::string_view bad) {return !loaded.decode(bad,64,36,false);};
    bool intact=true;
    for (size_t i=0;i<bytes.size();++i) intact&=reject(std::string_view(bytes).substr(0,i));
    auto bad=bytes;
    bad[3]=0;
    intact&=reject(bad);
    bad[3]=65;
    check(intact && reject(bad) && reject(bytes+"!") && !loaded.decode(bytes,64,64,false) &&
          !loaded.decode(bytes,512,288,false) && loaded.encode(64,36,false)==bytes,
          "Partial samples, impossible bounds and truncated data leave the previous memory intact");
    area.apply(flag,SelectAction::Copy);
    check(memory.encode(64,36,false).empty() && reject(bytes.substr(0,7)+area.encodeState(64,36,false)),
          "A layer cannot save or import the shared clipboard");
    loaded.selection.press(flag,24,13);
    loaded.selection.drag(flag,41,22);
    check(flag.pixels()[13*64+24]==0x075881 && flag.pixels()[22*64+41]==0xee5511,
          "Moving a restored patch reveals the original background");

    LayerMemory jib;
    jib.source={511,511};
    const auto anchor=jib.encode(512,512,true);
    check(!anchor.empty() && loaded.decode(anchor,512,512,true) && loaded.source==jib.source &&
          !loaded.selection.active() && !loaded.pixelCost(),"A clone source alone survives at full resolution");
    jib.source={511,510};
    bad=anchor;
    bad[5]=char(255);
    bad[6]=1;
    check(jib.encode(512,512,true).empty() && !loaded.decode(bad,512,512,true),
          "The clone source cannot extend beyond the triangular hem");
    jib.source={-1,-1};
    bad=anchor;
    std::fill_n(bad.begin()+3,4,0);
    check(jib.empty() && jib.encode(512,512,true).empty() && !loaded.decode(bad,512,512,true),
          "Empty entries are omitted and rejected on import");
    jib.selection.transparent=true;
    check(loaded.decode(jib.encode(512,512,true),512,512,true) && loaded.selection.transparent,
          "An idle transparency setting is retained");
    return failed ? 1 : 0;
}
