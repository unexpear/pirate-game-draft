#include "editor_draft.hpp"
#include "paint_ui.hpp"
#include <cstdio>
#include <cstring>

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };

    EditorDraft draft;
    draft.tool=4;
    draft.flag=draft.flagDown=true;
    auto& art=draft.plan.paint;
    art.flag.setStyle(sea::PaintStyle::Pixel);
    auto& flag=art.flag.current();
    flag.solid(0x103040);
    flag.edit()[3*64+55]=0xbacdee;
    PaintTools tools;
    tools.flag=true;
    const auto fresh=tools.stamp();
    tools.cancel();
    check(tools.stamp()==fresh,"Clearing idle tools is not an edit");
    tools.chooseTool(Brush::Retouch);
    tools.retouch.setSource(55,3);
    const auto anchored=tools.stamp();
    tools.retouch.begin(flag.edit(),64,36,RetouchKind::Clone,8,9,1,100,true,false);
    tools.retouch.drag(flag.edit(),24,12);
    check(tools.retouch.sourceX()==71 && anchored==tools.stamp() &&
          tools.session().source==std::pair{55,3},
          "An out-of-bounds moving crosshair never replaces the saved clone anchor");
    tools.release();
    tools.selection.shape=SelectionShape::Ellipse;
    tools.selection.tolerance=91;
    tools.selection.contiguous=false;
    tools.selection.transparent=true;
    tools.selection.press(flag,8,7);
    tools.selection.drag(flag,25,17);
    tools.selection.apply(flag,SelectAction::Copy);
    tools.chooseTool(Brush::Shape);
    tools.chooseTool(Brush::Pick);
    tools.radius=7;
    tools.diameter=120;
    tools.opacity=35;
    tools.preset=int(std::size(brushTips))-1;
    tools.ink=0xf15c21;
    tools.alternate=0x010203;
    tools.filled=tools.mirror=tools.grid=true;
    tools.snap=tools.guides=tools.showOverhang=false;
    tools.overhangOpacity=85;
    tools.shape={ShapeKind::Star,12};
    tools.gradient={GradientKind::Reflected,true};
    tools.tolerance=200;
    tools.contiguous=false;
    tools.retouchKind=RetouchKind::Smudge;
    tools.letters.scale=5;
    tools.letters.height=288;
    tools.letters.face=lettering::Face::Italic;
    std::strcpy(tools.letters.text," A\"B\\C!?  ");
    tools.adjust={-180,-12,99,20,true,false};
    tools.adjusting=tools.showOriginal=true;
    draft.painter=tools.session();
    const auto bytes=draft.encode();
    EditorDraft loaded;
    if (!bytes.starts_with("ED3 0 0 ") || !loaded.decode(bytes) || !loaded.painter) {
        std::puts("FAIL: No-history painter session did not load");
        return 1;
    }
    check(loaded.encode()==bytes && loaded.flag && loaded.flagDown && loaded.undo.empty() &&
          loaded.plan.paint==art && loaded.painter->options==draft.painter->options,
          "An editor-only save includes color, brush, shape, gradient, text, view and adjustment settings");
    PaintTools resumed;
    resumed.action=SelectAction::Delete;
    resumed.surface=2;
    resumed.proof.emplace();
    resumed.retouch.setSource(1,1);
    resumed.restoreSession(*loaded.painter);
    check(resumed.surface==-1 && resumed.action==SelectAction::None && !resumed.proof &&
          resumed.resumePopup && resumed.adjusting && resumed.showOriginal &&
          resumed.priorTool==Brush::Shape && resumed.tool==Brush::Pick &&
          resumed.retouch.sourceX()==55 && resumed.retouch.sourceY()==3,
          "Restore opens the preview and releases all in-flight pointer and keyboard actions");
    check(resumed.selection.mask()==tools.selection.mask() && !resumed.selection.contains(8,7) &&
          resumed.selection.contains(14,10) && resumed.selection.tolerance==91 && resumed.selection.transparent &&
          !resumed.selection.contiguous && resumed.selection.clipboard.pixels==tools.selection.clipboard.pixels,
          "A selection serving as a paint mask keeps its exact shape, options and pixel clipboard");
    resumed.adjusting=resumed.showOriginal=false;
    resumed.chooseTool(Brush::Retouch);
    auto cloned=loaded.plan.paint.flag.current();
    resumed.retouch.begin(cloned.edit(),64,36,RetouchKind::Clone,14,10,1,100,true,false);
    check(cloned.pixels()[10*64+14]==0xbacdee,"The next clone uses the original sampled texel");
    for (int i=0;i<=int(Brush::Retouch);++i) {
        tools.chooseTool(Brush(i));
        tools.adjusting=tools.showOriginal=false;
        tools.retouchKind=RetouchKind::Clone;
        tools.choosingSource=tools.tool==Brush::Retouch;
        auto current=tools.session();
        PaintSession out;
        check(out.decode(current.encode(art,true,0),art,true,0) && out.options==current.options,
              "Drawing tool and its settings round-trip");
    }
    tools.switchMode(PaintMode::Text);
    tools.picker.open=true;
    tools.picker.previous=0x031b42;
    std::strcpy(tools.picker.hex,"#F1");
    draft.painter=tools.session();
    draft.undo.push_back({draft.plan,draft.build.tradition,1,0,{},0,true,{}});
    draft.redo=draft.undo;
    draft.redo.back().plan.paint.flag.current().edit()[0]=0;
    bool shortened=true;
    const auto archive=draft.encodeRecovery(shortened);
    check(!shortened && loaded.decode(archive) && loaded.painter &&
          loaded.painter->options==draft.painter->options && loaded.undo.size()==1 && loaded.redo.size()==1 &&
          loaded.redo.back().plan.paint.flag.current().pixels()[0]==0,
          "An incomplete hex entry, text tool and both history branches survive recovery");
    auto oversized=draft;
    oversized.undo.resize(EditorDraft::historyLimit);
    const auto rescue=oversized.encodeRecovery(shortened);
    check(shortened && loaded.decode(rescue) && loaded.painter && loaded.painter->options==draft.painter->options &&
          loaded.painter->selection.mask()==tools.selection.mask(),"Shortening a large recovery preserves the painter");

    auto saved=loaded.encode();
    auto reject=[&](std::string bad) {return !loaded.decode(bad) && loaded.encode()==saved;};
    auto corrupt=archive;
    const auto header=corrupt.find('\n');
    if (header==std::string::npos) return 1;
    corrupt[header+1]='?';
    check(reject(corrupt) && reject(archive+"x") && reject(archive.substr(0,header+5)) &&
          reject(archive.substr(0,archive.rfind(' ',header))+" 999999999"+archive.substr(header)),
          "A malformed or partial painter session cannot replace a valid draft");
    const auto session=draft.painter->encode(art,true,0);
    PaintSession receiver;
    bool truncated=true;
    for (size_t i=0;i<session.size();++i)
        if (receiver.decode(std::string_view(session).substr(0,i),art,true,0)) truncated=false;
    auto locked=art;
    locked.flag.selected().locked=true;
    check(truncated && !receiver.decode(session,art,false,0) && !receiver.decode(session,locked,true,0),
          "Truncated data, another cloth and locked recipients are rejected");
    auto invalid=*draft.painter;
    invalid.options.preset=int(std::size(brushTips));
    check(invalid.encode(art,true,0).empty(),"Bad brush tip indices cannot reach the UI");
    invalid=*draft.painter;
    invalid.source={0,36};
    check(invalid.encode(art,true,0).empty(),"A clone anchor must fit the active flag resolution");
    invalid.selection.dismiss();
    invalid.source={245,244};
    check(invalid.encode(art,false,sea::jibIndex).empty(),"A jib anchor cannot lie outside the diagonal");
    invalid.source={245,245};
    check(!invalid.encode(art,false,sea::jibIndex).empty(),"The diagonal itself is a valid clone target");
    draft.painter.reset();
    check(loaded.decode(draft.encode()) && !loaded.painter && !loaded.undo.empty(),
          "An earlier history draft clears painter state and keeps the saved undo stack");
    draft.undo.clear();
    draft.redo.clear();
    check(loaded.decode(draft.encode()) && !loaded.painter && loaded.undo.empty(),
          "A single-state draft still opens without carrying over another draft's tools");

    sea::Paint rig;
    auto& stack=rig.sails[1];
    stack.layers.resize(2);
    stack.active=1;
    stack.setStyle(sea::PaintStyle::Pixel);
    auto& cloth=stack.current();
    cloth.solid(0x458ace);
    ClothMemory removed,restored;
    removed.view.scroll(5,598,345,1280,720,149);
    removed.view.pan(60,-30,1280,720,149);
    removed.view.orbit.drag(32,12);
    removed.source={63,42};
    auto& area=removed.selection;
    area.shape=SelectionShape::Ellipse;
    area.press(cloth,6,7);
    area.drag(cloth,24,19);
    area.press(cloth,15,13);
    area.drag(cloth,37,31);
    const auto record=removed.encodeSail(rig,1);
    check(!record.empty() && restored.decodeSail(record,rig,1) && restored.encodeSail(rig,1)==record &&
          restored.view==removed.view && restored.source==removed.source &&
          restored.selection.stamp().floating && restored.selection.mask()==area.mask(),
          "A removed sail stores the exact view, clone point and floating selection");
    auto wrong=rig;
    wrong.sails[1].active=0;
    bool guarded=!restored.decodeSail(record,wrong,1);
    wrong=rig;
    wrong.sails[1].selected().locked=true;
    guarded=guarded && !restored.decodeSail(record,wrong,1);
    wrong=rig;
    wrong.sails[1].setStyle(sea::PaintStyle::Ink);
    check(guarded && !restored.decodeSail(record,wrong,1) && !restored.decodeSail(record,rig,0) &&
          !restored.decodeSail(record+"x",rig,1) && !restored.decodeSail(record.substr(1),rig,1) &&
          restored.encodeSail(rig,1)==record,
          "Truncated or misdirected records cannot overwrite a recovered sail");
    removed.source={64,42};
    check(removed.encodeSail(rig,1).empty() && ClothMemory{}.encodeSail(rig,1).empty() &&
          restored.encodeSail(rig,sea::jibIndex).empty() && restored.encodeSail(rig,flagIndex).empty(),
          "Only a square sail with valid state can own a removal record");
    removed.source={-1,-1};
    area.apply(cloth,SelectAction::Copy);
    check(!area.clipboard.empty() && removed.encodeSail(rig,1).empty(),
          "Removal records never contain the shared clipboard");
    return failed ? 1 : 0;
}
