#include "history_paint.hpp"
#include "layer_raster.hpp"

#include <cstdio>
#include <limits>

namespace {
bool exact(const sea::Paint& a,const sea::Paint& b) {
    auto selection=[](const auto& x,const auto& y) {
        return x.active==y.active && x.multi==y.multi && x.focusGroup==y.focusGroup;
    };
    for (int i=0;i<=sea::jibIndex;++i) if (!selection(a.sails[i],b.sails[i])) return false;
    return selection(a.flag,b.flag) && a==b;
}
}

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    Paint a,b;
    check(decodeHistoryPaint(encodeHistoryPaint({&a}),{&b}) && exact(a,b),
          "Procedural originals and a plain jib need no painted image");
    auto& sail=a.sails[0];
    sail.layers.resize(3);
    sail.layers[0].group=sail.layers[2].group=1;
    sail.groups[1]={"Compass",true,false,true,3};
    sail.groups[3]={"Border",false,true,false,12};
    sail.groups[12]={"Upper sail",true,false,true};
    sail.layers[0].name="Hidden shade";
    sail.layers[0].visible=false;
    sail.layers[0].locked=true;
    sail.layers[1].image.solid(clearDye);
    sail.layers[1].image.edit()[815]=0x60123456;
    sail.layers[2].opacity=43;
    sail.selectGroup(3);
    a.flag.layers.resize(3);
    a.flag.active=1;
    a.flag.multi=6;
    for (auto& l:a.flag.layers) l.image.style=PaintStyle::Pixel;
    a.flag.current().solid(0x628daf);
    a.flag.current().stencilId=Stencil::Wave;
    LayerRaster source;
    source.capture(a.flag.current());
    sail.selected().place(source,{-11.5f,243.25f,80,44,.35f});
    source.bounds={-25.5f,11.75f,3,2};
    source.expanded=std::make_shared<const std::vector<uint32_t>>(
        std::initializer_list<uint32_t>{0x345671,clearDye,0xff112233,0x1433aa,0x459800,0x81addc19});
    a.sails[2].selected().place(source,{614,33,12.5f,16,-.3f});
    Paint prior=a;
    prior.sails[0].selected().place(a.sails[0].selected().placement->source,{286,80,34,20,.1f});
    prior.sails[0].select(1);
    prior.flag.select(2);
    prior.sails[2].selected().place(source,{194,32,12.5f,16,-.3f});
    Paint older=prior;
    older.sails[2].selected().opacity=72;
    older.flag.current().solid(0x79b531);
    const auto packed=encodeHistoryPaint({&a,&prior,&older});
    Paint c,d;
    if (!decodeHistoryPaint(packed,{&b,&c,&d})) return 1;
    check(exact(a,b) && exact(prior,c) && exact(older,d) &&
          encodeHistoryPaint({&b,&c,&d})==packed,
          "Nested groups, layer switches, masks and off-cloth artwork round-trip exactly");
    const auto& left=b.sails[2].selected().placement;
    const auto& right=c.sails[2].selected().placement;
    check(left && right && left->source.expanded==right->source.expanded &&
          right==d.sails[2].selected().placement && right->source.expanded!=source.expanded &&
          std::get<Painting<36>>(left->source.original).pixels()==a.flag.current().pixels(),
          "Retained placements reuse expanded sources across moves and previews across metadata edits");
    const auto& fromFlag=std::get<Painting<36>>(b.sails[0].selected().placement->source.original);
    check(fromFlag.pixels().data()==b.flag.current().pixels().data() &&
          b.flag.current().pixels().data()==c.flag.layers[1].image.pixels().data(),
          "One captured original can be shared by a flag, a transformed sail and another frame");
    b.flag.current().edit()[0]=0xf68fca;
    check(exact(prior,c) && fromFlag.pixels()[0]==0x628daf,
          "A new brush stroke cannot mutate another frame or the retained source");

    const auto before=b;
    auto rejects=[&](std::string_view bytes) {
        return !decodeHistoryPaint(bytes,{&b,&c,&d}) && exact(before,b) && exact(prior,c) && exact(older,d);
    };
    check(rejects(packed+"x") && rejects(packed.substr(0,packed.size()-1)) &&
          rejects(packed.substr(1)) && !decodeHistoryPaint(packed,{&b,&c}) &&
          !decodeHistoryPaint(packed,{&b,&b,&b}) && !decodeHistoryPaint(packed,{&b,nullptr,&d}),
          "Incomplete or mismatched history cannot replace any destination");
    auto invalid=a;
    invalid.sails[0].groups[12].parent=1;
    check(encodeHistoryPaint({&invalid}).empty(),"Cyclic nested groups are rejected");
    invalid=a;
    invalid.flag.multi=1;
    check(encodeHistoryPaint({&invalid}).empty(),"A range excluding its own active row is rejected");
    invalid=a;
    auto broken=*invalid.sails[2].selected().placement;
    broken.box.angle=std::numeric_limits<float>::quiet_NaN();
    invalid.sails[2].selected().placement=std::make_shared<const LayerPlacement>(broken);
    check(encodeHistoryPaint({&invalid}).empty(),"Nonfinite retained transforms are rejected");
    check(encodeHistoryPaint({}).empty() && encodeHistoryPaint({nullptr}).empty() &&
          encodeHistoryPaint(std::vector<const Paint*>(66,&a)).empty(),"Only histories of one through 65 frames are valid");

    // A fresh solid image has a two-byte pool ID, a run word and a color.
    // Corrupt the record independently of the enclosing draft checksum.
    Paint sample;
    sample.sails[0].current().solid(0xabcdef01);
    const auto solid=encodeHistoryPaint({&sample});
    const auto color=solid.find("\x01\xef\xcd\xab");
    if (color==solid.npos || color<6) return 1;
    auto corrupt=[&](size_t distance,unsigned char value) {
        auto bad=solid;
        bad[color-distance]=char(value);
        return !decodeHistoryPaint(bad,{&b}) && exact(before,b);
    };
    check(corrupt(6,0) && corrupt(6,2) && corrupt(4,0) && corrupt(4,3) &&
          corrupt(2,0) && corrupt(2,17),
          "Missing bases, invalid IDs, unknown operations and invalid run lengths are rejected");

    // One dense 512 by 512 image changes by one pixel per step. The other
    // full-size layer is unchanged throughout the entire undo/redo ring.
    std::vector<Paint> frames(65),loaded(65);
    auto& dense=frames[0].sails[0];
    auto& pixels=dense.current().edit();
    for (size_t i=0;i<pixels.size();++i) pixels[i]=uint32_t(i)*2654435761u;
    dense.layers.push_back(dense.layers[0]);
    for (size_t i=1;i<frames.size();++i) {
        frames[i]=frames[i-1];
        frames[i].sails[0].current().edit()[i*3989]^=0x7ab8bc;
    }
    std::vector<const Paint*> src;
    std::vector<Paint*> dst;
    for (size_t i=0;i<frames.size();++i) {
        src.push_back(&frames[i]);
        dst.push_back(&loaded[i]);
    }
    const auto bytes=encodeHistoryPaint(src);
    check(!bytes.empty() && bytes.size()<pixels.size()*4+65536,
          "Sixty-four small edits add less than 64 KiB to one dense image");
    if (!decodeHistoryPaint(bytes,dst)) return 1;
    bool match=true;
    for (size_t i=0;i<frames.size();++i)
        match&=exact(frames[i],loaded[i]) && loaded[i].sails[0].layers[1].image.pixels().data()==
                                             loaded[0].sails[0].current().pixels().data();
    check(match,"All 65 snapshots share their unchanged pixels and recover each small edit");

    Paint intact;
    auto& stack=intact.sails[0];
    stack.current().solid(0x754321);
    if (!stack.add(true)) return 1;
    stack.layers[1].name=stack.layers[0].name;
    Paint gone=intact;
    gone.sails[0].remove();
    gone.moveSail(0,2);
    auto upper=std::make_shared<LayerMemory>(),lower=std::make_shared<LayerMemory>();
    upper->source={65,117};
    upper->selection.press(stack.current(),75,55);
    upper->selection.drag(stack.current(),101,159);
    lower->source={9,12};
    LayerMemories memories{{stack.layers[1].editorId,upper},{stack.layers[0].editorId,lower},
                           {sample.flag.selected().editorId,lower}};
    const auto editor=encodeHistoryPaint({&gone,&intact,&intact},&memories);
    LayerMemories restored;
    Paint now,then,again;
    if (!editor.starts_with("HPA2") || !decodeHistoryPaint(editor,{&now,&then,&again},&restored)) return 1;
    const auto kept=now.sails[2].selected().editorId,removed=then.sails[0].selected().editorId;
    check(kept!=removed && kept==then.sails[0].layers[0].editorId &&
          removed==again.sails[0].selected().editorId && removed!=stack.selected().editorId &&
          restored.size()==2 && restored.contains(kept) && restored.contains(removed) &&
          restored.at(kept)->source==lower->source && restored.at(removed)->source==upper->source &&
          restored.at(removed)->selection.contains(90,60) &&
          encodeHistoryPaint({&now,&then,&again},&restored)==editor,
          "Identical layers keep separate samples through deletion and mast moves without saving orphan memories");
    const auto previous=restored;
    const auto at=editor.find("LM1");
    if (at==editor.npos || at<6) return 1;
    auto malformed=[&](size_t index) {
        auto damaged=editor;
        damaged[index]=char(255);
        return !decodeHistoryPaint(damaged,{&now,&then,&again},&restored) &&
               now.sails[2].selected().editorId==kept && then.sails[0].selected().editorId==removed &&
               restored==previous;
    };
    check(malformed(at-6) && malformed(at-1) && malformed(at+4) && malformed(editor.size()-1),
          "Malformed layer references and samples preserve the previous paint and memories");
    auto duplicate=intact;
    duplicate.sails[0].layers[1].editorId=duplicate.sails[0].layers[0].editorId;
    auto wrongCut=intact;
    std::swap(wrongCut.sails[0].selected().editorId,wrongCut.sails[jibIndex].selected().editorId);
    check(encodeHistoryPaint({&duplicate},&memories).empty() &&
          encodeHistoryPaint({&intact,&wrongCut},&memories).empty(),
          "Layer identities cannot repeat in one frame or cross the jib diagonal");
    check(decodeHistoryPaint(solid,{&now},&restored) && restored.empty() && exact(now,sample),
          "Opening older history clears the previous editor's layer memories");
    return failed ? 1 : 0;
}
