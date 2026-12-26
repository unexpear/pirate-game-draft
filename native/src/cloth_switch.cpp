#include "paint_ui.hpp"
#include "ship_model.hpp"

namespace shipyard {

void PaintTools::storeRegion(uint64_t id,Selection& area,std::pair<int,int> source) {
    if (id && (area.active() || area.transparent || source.first>=0)) {
        auto state=std::make_shared<LayerMemory>();
        state->source=source;
        area.swapRegion(state->selection);
        layerMemories[id]=std::move(state);
    } else {
        if (id) layerMemories.erase(id);
        area.dismiss();
        area.transparent=false;
    }
}

void PaintTools::takeRegion(uint64_t id,Selection& area,std::pair<int,int>& source) {
    source={-1,-1};
    const auto found=layerMemories.find(id);
    if (found==layerMemories.end()) return;
    // An in-flight autosave may still own this immutable snapshot.
    auto region=found->second->selection;
    area.swapRegion(region);
    source=found->second->source;
    layerMemories.erase(found);
}

void PaintTools::changeLayer(uint64_t previous,uint64_t next,bool keepTransform) {
    if (keepTransform && transform.active()) release();
    else pause();
    if (previous==next) return;
    storeRegion(previous,selection,retouch.anchor());
    std::pair<int,int> source;
    takeRegion(next,selection,source);
    retouch.setSource(source.first,source.second);
    if (selection.stamp().floating) mode=PaintMode::Select;
    ++parkedRevision;
}

void PaintTools::park() {
    auto& saved=parked[clothIndex()];
    saved.view=view;
    saved.source=retouch.anchor();
    selection.swapRegion(saved.selection);
    if (!saved.empty()) ++parkedRevision;
    cancel();
}

void PaintTools::resume() {
    auto& saved=parked[clothIndex()];
    if (!saved.empty()) ++parkedRevision;
    view=saved.view;
    retouch.setSource(saved.source.first,saved.source.second);
    selection.swapRegion(saved.selection);
    saved={};
    // A floating patch still owns the original background. Finish placing
    // it before painting, just as when the patch was first pasted.
    if (selection.stamp().floating) mode=PaintMode::Select;
}

bool PaintTools::switchCloth(int target) {
    if (target<0 || target>=clothCount || target==clothIndex()) return false;
    park();
    flag=target==flagIndex;
    if (!flag) sail=target;
    resume();
    return true;
}

void PaintTools::resetCloths() {
    cancel();
    sail=0;
    flag=false;
    selection.transparent=false;
    view={};
    parked={};
    layerMemories.clear();
    ++parkedRevision;
}

void PaintTools::copyToSails(sea::Paint& paint,int mastCount) {
    if (flag || mastCount<1 || mastCount>sea::jibIndex ||
        (sail!=sea::jibIndex && (sail<0 || sail>=mastCount))) return;
    // Replaced layers cannot reuse a floating patch's previous backing.
    // Keep each camera and leave the source and locked recipients alone.
    for (int i=0;i<=sea::jibIndex;++i) {
        if (i==sail || (i>=mastCount && i!=sea::jibIndex) || paint.sails[i].hasLocks()) continue;
        storeRegion(layerTarget(paint.sails[i]),parked[i].selection,parked[i].source);
        parked[i].clearRegion();
    }
    ++parkedRevision;
    paint.copyToAll(sail,mastCount);
}

namespace {
// Insertions and removals leave the other masts in order. Record the gap
// even if the new or removed sail has never been painted. On the return
// trip it may have acquired a selection, and the next undo must find it.
int gapIndex(const std::vector<sea::Mast>& shorter,const std::vector<sea::Mast>& longer,
             bool keepOrder,const SailChange& returning) {
    const int end=int(shorter.size());
    if (returning.at>=0 && returning.at<=end) return returning.at;
    if (keepOrder || longer.size()!=shorter.size()+1) return end;
    auto [left,right]=std::mismatch(shorter.begin(),shorter.end(),longer.begin());
    return std::equal(left,shorter.end(),right+1) ? int(left-shorter.begin()) : end;
}
} // namespace

SailChange PaintTools::reconcile(const sea::ShipConfig& before,const sea::ShipConfig& after,
                                 bool keepOrder,const SailChange& returning) {
    const auto oldRig=sea::mastLayout(before),rig=sea::mastLayout(after);
    const int previous=int(oldRig.size()),count=int(rig.size());
    if (previous>sea::jibIndex || count>sea::jibIndex) return {};
    park();
    SailChange outgoing;
    keepOrder=keepOrder || before.ribs!=after.ribs;
    std::array<int,sea::jibIndex> from;
    from.fill(-1);
    if (previous>count) {
        const int at=outgoing.at=gapIndex(rig,oldRig,keepOrder,returning);
        for (int i=at;i<at+previous-count;++i)
            if (!parked[i].empty())
                outgoing.removed[i]=std::make_shared<const ClothMemory>(std::move(parked[i]));
        for (int i=0;i<count;++i) from[i]=i<at ? i : i+previous-count;
    } else if (previous<count) {
        const int at=outgoing.at=gapIndex(oldRig,rig,keepOrder,returning);
        for (int j=0;j<previous;++j) from[j<at ? j : j+count-previous]=j;
    } else {
        // A single dragged mast can cross other masts. A balance change
        // or whole-rig preset preserves the order of the artwork.
        std::array<bool,sea::jibIndex> used{};
        int same=0;
        for (int i=0;i<count && !keepOrder;++i) for (int j=0;j<previous;++j) {
            if (used[j] || rig[i]!=oldRig[j]) continue;
            from[i]=j;
            used[j]=true;
            if (i!=j && before.paint.sails[j]!=after.paint.sails[i]) keepOrder=true;
            ++same;
            break;
        }
        if (keepOrder || same!=count-1) {
            for (int i=0;i<count;++i) from[i]=i;
        } else {
            auto moved=std::find(from.begin(),from.end(),-1);
            *moved=int(std::find(used.begin(),used.end(),false)-used.begin());
        }
    }
    auto preserve=[&](ClothMemory& saved,const auto& oldStack,const auto& stack) {
        const auto outgoingId=layerTarget(oldStack),incomingId=layerTarget(stack);
        if (outgoingId!=incomingId)
            storeRegion(outgoingId,saved.selection,saved.source);
        // A floating patch owns a copy of the underlying pixels. Never
        // apply it to an earlier drawing, even if the layer name matches.
        for (const auto& layer:stack.layers) {
            if (layer.editorId!=incomingId && !layerMemories.contains(layer.editorId)) continue;
            const auto prior=std::find_if(oldStack.layers.begin(),oldStack.layers.end(),
                [&](const auto& item){return item.editorId==layer.editorId;});
            if (prior==oldStack.layers.end() || prior->image==layer.image) continue;
            layerMemories.erase(layer.editorId);
            if (layer.editorId==incomingId) saved.clearRegion();
        }
        if (outgoingId!=incomingId)
            takeRegion(incomingId,saved.selection,saved.source);
    };
    auto old=std::move(parked);
    parked={};
    int nextSail=sail==sea::jibIndex ? sail : std::clamp(sail,0,std::max(0,count-1));
    for (int i=0;i<count;++i) {
        const int j=from[i];
        if (j<0) {
            if (returning.removed[i]) parked[i]=*returning.removed[i];
            continue;
        }
        if (sail==j) nextSail=i;
        parked[i]=std::move(old[j]);
        preserve(parked[i],before.paint.sails[j],after.paint.sails[i]);
    }
    sail=nextSail;
    parked[sea::jibIndex]=std::move(old[sea::jibIndex]);
    parked[flagIndex]=std::move(old[flagIndex]);
    preserve(parked[sea::jibIndex],before.paint.sails[sea::jibIndex],after.paint.sails[sea::jibIndex]);
    preserve(parked[flagIndex],before.paint.flag,after.paint.flag);
    ++parkedRevision;
    resume();
    return outgoing;
}

} // namespace shipyard
