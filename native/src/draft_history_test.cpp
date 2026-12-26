#include "editor_draft.hpp"
#include "history_transform.hpp"
#include "save_slots.hpp"

#include <chrono>
#include <cstdio>

namespace {
using namespace shipyard;
EditorEdit capture(const EditorDraft& draft) {
    return {draft.plan,draft.build.tradition,draft.rib,draft.mast,draft.board,
            draft.sail,draft.flag,draft.transform};
}
bool matches(const EditorEdit& a,const EditorEdit& b) {
    return a.plan==b.plan && a.method==b.method && a.rib==b.rib && a.mast==b.mast &&
           a.board==b.board && a.sail==b.sail && a.flag==b.flag &&
           encodeHistoryTransform(a.transform)==encodeHistoryTransform(b.transform);
}
} // namespace

int main() {
    using namespace shipyard;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    EditorDraft draft;
    draft.tool=4;
    draft.rib=2;
    auto& plan=draft.plan;
    plan.masts={{.41,7,5},{.68,8,6}};
    draft.sail=draft.mast=1;
    auto& sail=plan.paint.sails[1];
    sail.current().solid(0x0088cc);
    const auto legacy=draft.encode();
    check(legacy.starts_with("ED1 "),"Existing single-state drafts remain readable");
    draft.undo.push_back(capture(draft));
    plan.width=5;
    draft.board={1,2,-1};
    draft.build.tradition=sea::BuildTradition::Viking;
    draft.flag=draft.flagDown=true;
    auto& flag=plan.paint.flag;
    flag.layers.resize(3);
    for (int i=0;i<3;++i) {
        auto& layer=flag.layers[i];
        layer.name="Part "+std::to_string(i);
        layer.group=i<2 ? 1 : 2;
        layer.image.solid(sea::clearDye);
        std::fill_n(layer.image.edit().begin()+512*40+60*i,20,0x660011+i);
    }
    flag.groups[1]={"Stars",true,false,false,2};
    flag.groups[2]={"Sky",true,false,true};
    flag.layers.back().locked=true;
    flag.selectGroup(2);
    draft.transform.openSelection(flag);
    if (draft.transform.members.size()!=2) return 1;
    draft.undo.push_back(capture(draft));
    draft.transform.box.x=-120;
    draft.transform.turn(.425f);
    draft.transform.dragging=true;
    draft.transform.place(flag);
    draft.paintView.orbit.drag(24,10);
    draft.paintView.scroll(11,540,230,1280,720,149);
    draft.paintView.pan(21,-16,1280,720,149);
    for (int i=0;i<2;++i) {
        auto later=capture(draft);
        later.transform.box.y+=float(30-10*i);
        later.transform.place(later.plan.paint.flag);
        later.plan.paint.sails[1].current().edit()[0]=0x1177+i;
        draft.redo.push_back(std::move(later));
    }
    draft.build.start(sea::makeShipFromConfig(plan),draft.build.tradition);
    draft.build.finishStep(sea::makeShipFromConfig(plan));
    auto bytes=draft.encode();
    EditorDraft loaded;
    if (bytes.empty() || !loaded.decode(bytes)) {
        std::puts("FAIL: Editor history did not round trip");
        return 1;
    }
    check(bytes.starts_with("ED2 2 2 ") && loaded.undo.size()==2 && loaded.redo.size()==2 &&
          loaded.plan==plan && loaded.build.order==draft.build.order &&
          loaded.build.history==draft.build.history && loaded.build.placed==draft.build.placed,
          "A draft with both branches keeps the current work and construction log");
    check(loaded.paintView==draft.paintView && loaded.board==draft.board && loaded.flagDown &&
          loaded.plan.paint.flag.focusGroup==2 && !loaded.transform.dragging &&
          loaded.transform.box==draft.transform.box && loaded.transform.initial==draft.transform.initial,
          "Pan, zoom, selected group and transform handles resume without an active drag");
    check(matches(draft.undo[0],loaded.undo[0]) && matches(draft.undo[1],loaded.undo[1]) &&
          matches(draft.redo[0],loaded.redo[0]) && matches(draft.redo[1],loaded.redo[1]),
          "Both stacks keep the original order, target cloth, board and build method");
    auto next=loaded.redo.back();
    next.transform.box=next.transform.initial;
    next.transform.place(next.plan.paint.flag);
    check(next.plan.paint.flag==draft.undo.back().plan.paint.flag,
          "A restored redo frame can revert a transformed group back across the hem");
    auto baseline=loaded.encode();
    auto rejects=[&](std::string body) { return !loaded.decode(body) && loaded.encode()==baseline; };
    check(rejects(bytes.substr(0,bytes.size()-1)) && rejects(bytes+"!") &&
          rejects("ED2 65 0 "+bytes.substr(8)) && rejects("ED2 64 1 "+bytes.substr(8)) &&
          rejects("ED2 2 2 0 0 0 0 0 0"+bytes.substr(bytes.find('\n'))),
          "A truncated archive, invalid view or excess steps cannot replace an open draft");
    auto bad=bytes;
    bad.at(bad.find(" T1")+2)='9';
    check(rejects(bad),"A damaged transform fails without losing the current history");
    check(loaded.decode(legacy) && loaded.undo.empty() && loaded.redo.empty() &&
          !loaded.transform.active() && loaded.paintView==PaintView{} && loaded.sail==1,
          "A legacy load clears any previous session's history and camera");

    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("history-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(dir)) return 1;
    SaveSlots slots(dir);
    std::vector<SaveSlots::Entry> entries;
    bool ok=slots.write(0,"Autosave",bytes) && slots.write(1,"Manual",bytes) &&
            slots.list(entries) && entries.size()==2;
    for (const auto& entry:entries) {
        std::string data;
        EditorDraft restored;
        ok=ok && slots.read(entry,data) && restored.decode(data) &&
           restored.undo.size()==2 && restored.redo.size()==2 &&
           matches(restored.undo.back(),draft.undo.back()) && matches(restored.redo.back(),draft.redo.back());
    }
    fs::remove_all(dir);
    check(ok,"Manual and automatic files independently recover both directions");

    bool shortened=true;
    check(draft.encodeRecovery(shortened)==bytes && !shortened,
          "An ordinary autosave keeps every undo and redo step");
    auto oversized=draft;
    oversized.undo.front().plan.name.assign(2*1024*1024+1,'A');
    const auto rescue=oversized.encodeRecovery(shortened);
    check(oversized.encode().empty() && shortened && loaded.decode(rescue) &&
          loaded.plan==draft.plan && loaded.undo.size()==1 && loaded.redo.size()==1 &&
          matches(loaded.undo.back(),draft.undo.back()) && matches(loaded.redo.back(),draft.redo.back()) &&
          oversized.undo.size()==2 && oversized.redo.size()==2,
          "An oversized old record cannot block recovery or shorten the live stacks");
    draft.undo.assign(EditorDraft::historyLimit-draft.redo.size(),capture(draft));
    const auto full=draft.encode();
    check(!full.empty() && loaded.decode(full) && loaded.undo.size()+loaded.redo.size()==EditorDraft::historyLimit,
          "A full 64-step history survives recovery");
    draft.undo.push_back(capture(draft));
    check(draft.encode().empty(),"Invalid over-limit history is never silently truncated");
    return failed ? 1 : 0;
}
