// The cloth is a viewport into a layer. Exercise the same commit, reopen,
// repaint and file paths as the editor, including completely invisible art.
#include "layer_clipboard.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool okay,const char* message) {
        std::printf("%s: %s\n",okay ? "PASS" : "FAIL",message);
        if (!okay) ++failed;
    };
    auto allClear=[](const auto& image) {
        return image.painted() && std::all_of(image.pixels().begin(),image.pixels().end(),
                                             [](auto color){return color==clearDye;});
    };
    auto restore=[](auto& layer) {
        LayerTransform edit;
        edit.open(layer);
        edit.original(float(layer.image.width()),float(layer.image.height()));
        layer.place(edit.source,edit.box);
    };
    Paint art;
    auto& sail=art.sails[0];
    sail.add();
    auto& ink=sail.current().edit();
    for (int y=43;y<401;++y) for (int x=61;x<366;++x)
        ink[y*512+x]=(uint32_t((3*x+7*y)%240)<<24) | uint32_t((x*17+y*47)*211);
    const auto start=art;
    const auto& reference=start.sails[0].current();
    LayerTransform move;
    move.open(sail.selected());
    const auto native=move.box;
    for (int i=0;i<16;++i) {
        LayerTransform edit;
        edit.open(sail.selected());
        edit.box={float(-52+i*41),float(i*16),float(i+6),float(i+3),i*.37f};
        sail.selected().place(edit.source,edit.box);
    }
    LayerTransform reopened;
    reopened.open(sail.selected());
    check(reopened.box==LayerBox{563,240,21,18,15*.37f} && allClear(sail.current()),
          "A layer can finish outside the sail with its original transform intact");
    const auto off=art;
    reopened.box.x+=25;
    sail.selected().place(reopened.source,reopened.box);
    check(art!=off && allClear(sail.current()),"Two off-cloth positions are distinct undo states");
    const auto saved=encodePaint(art);
    Paint loaded;
    check(decodePaint(saved,loaded) && loaded==art && encodePaint(loaded)==saved,
          "Completely masked artwork survives a save without an open transform");
    auto& recovered=loaded.sails[0];
    recovered.setStyle(PaintStyle::Pixel);
    recovered.setStyle(PaintStyle::Ink);
    restore(recovered.selected());
    check(recovered.current()==reference && !recovered.selected().placement,
          "After repeated rotations, reduction, reload and a medium switch every native texel returns");

    art.copyToAll(0,3);
    auto& second=art.sails[1];
    second.add(true);
    restore(second.selected());
    check(second.current()==reference && allClear(second.layers[1].image) && allClear(sail.current()),
          "Copies and duplicates share complete source detail and move independently");
    auto& jib=art.sails[jibIndex];
    LayerTransform jibEdit;
    jibEdit.open(jib.selected());
    jibEdit.recover(512,512,true);
    jib.selected().place(jibEdit.source,jibEdit.box);
    check(!jibEdit.clipped(512,512,true) && !allClear(jib.current()),
          "Bring back fits fully hidden rotated art inside a jib");
    restore(jib.selected());
    check(jib.current()==reference,"Fitting to the jib retains full native resolution");

    auto& flag=art.flag;
    flag.add();
    flag.current().solid(clearDye);
    auto& name=flag.current().edit();
    constexpr uint32_t gold=0xf7ca60,teal=0x103a55,red=0xb11323;
    name[130*512+100]=gold;
    name[130*512+350]=teal;
    const auto full=flag.current();
    move.open(flag.selected());
    move.box.x+=200;
    flag.selected().place(move.source,move.box);
    check(flag.current().pixels()[130*512+300]==gold &&
          std::count(flag.current().pixels().begin(),flag.current().pixels().end(),teal)==0,
          "The displayed flag masks only the part past the hem");
    const auto half=flag;
    auto before=flag.current();
    flag.current().edit()[140*512+220]=red;
    check(flag.selected().updateInk(before) && half.current().pixels()[140*512+220]==clearDye,
          "Painting a new stroke on the moved layer leaves the undo snapshot alone");
    check(decodePaint(encodePaint(art),loaded),"A new stroke and hidden detail save together");
    restore(loaded.flag.selected());
    auto expected=full;
    expected.edit()[140*512+20]=red;
    check(loaded.flag.current()==expected,"Painting beside an overhanging flag design preserves its hidden pixels exactly");
    flag=half;
    flag.add();
    flag.current().edit()[90*512+300]=red;
    const auto display=flag.composite();
    check(flag.mergeDown() && flag.composite().pixels()==display.pixels(),
          "Merge keeps the visible result unchanged");
    move.open(flag.selected());
    move.box.x-=200;
    flag.selected().place(move.source,move.box);
    check(flag.current().pixels()[130*512+100]==gold && flag.current().pixels()[130*512+350]==teal &&
          flag.current().pixels()[90*512+100]==red,"Merged layers retain off-cloth paint on both inputs");
    flag.clear();
    move.open(flag.selected());
    check(!move.active() && !flag.selected().placement,"Clear intentionally removes the entire layer's ink");
    move.open(sail.selected());
    move.box=native;
    sail.selected().place(move.source,move.box);
    check(sail.current()==reference,"Returning to the native box never resamples the original");
    return failed ? 1 : 0;
}
