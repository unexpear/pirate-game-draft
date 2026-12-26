#include "draft_panel.hpp"
#include "editor_path.hpp"
#include "ship_mesh.h"
#include "yard_ui.hpp"
#include <SDL3/SDL_timer.h>
#include <imgui.h>

#include <chrono>
#include <ctime>

namespace shipyard {
namespace {
using Entry=SaveSlots::Entry;

EditorDraft snapshot(const Workbench& yard,bool withHistory=false) {
    EditorDraft state{yard.refit.shape,yard.build,yard.planning,yard.brushes.flag,yard.sailDown,
                      yard.flagDown,yard.closeView,int(yard.tool),yard.brushes.sail,yard.mast,yard.rib,
                      yard.board,yard.brushes.transform,yard.brushes.view,{},{},{}};
    // Only copy the full stacks when writing. Mouse motion can update the
    // current design many times between two checkpoints.
    if (withHistory) {
        state.painter=yard.brushes.session();
        // The layer list can hide or lock the active layer after drawing
        // this frame. Match the cleanup the painter performs next frame.
        const auto& art=state.plan.paint;
        auto single=[](const auto& stack){return stack.count()==1 && stack.editable();};
        if (!(state.flag ? single(art.flag) : single(art.sails[state.sail]))) {
            auto& painter=*state.painter;
            painter.selection.dismiss();
            painter.source={-1,-1};
            painter.options.choosingSource=painter.options.adjusting=painter.options.picker.open=false;
        }
        state.undo=yard.undo;
        state.redo=yard.redo;
    }
    return state;
}

bool sameSelection(const sea::Paint& a,const sea::Paint& b) {
    auto same=[](const auto& x,const auto& y) {
        return x.active==y.active && x.multi==y.multi && x.focusGroup==y.focusGroup;
    };
    if (!same(a.flag,b.flag)) return false;
    for (int i=0;i<=sea::jibIndex;++i) if (!same(a.sails[i],b.sails[i])) return false;
    return true;
}

std::string label(const EditorDraft& draft) {
    if (!draft.planning) return std::to_string(draft.build.placed)+" / "+std::to_string(draft.build.total())+" fitted";
    if (draft.tool==int(Tool::Paint)) return draft.flag ? "Paint / Flag" :
        std::string("Paint / ")+PaintTools::sailName(draft.sail);
    constexpr const char* tabs[]={"Hull","Ribs","Planks","Masts"};
    return std::string(tabs[draft.tool])+" / "+std::to_string(int(draft.plan.length*100))+" cm";
}

DraftWrite writeDraft(SaveSlots& slots,int slot,const EditorDraft& draft) {
    try {
        bool shortened=false;
        const auto bytes=slot ? draft.encode() : draft.encodeRecovery(shortened);
        if (bytes.empty()) return DraftWrite::Invalid;
        if (slots.write(slot,shortened ? "Short history" : label(draft),bytes))
            return shortened ? DraftWrite::ShortHistory : DraftWrite::Saved;
    } catch (const std::exception&) {
        // Keep the current document available if saving exhausts memory.
    }
    return DraftWrite::Failed;
}

std::string stamp(const Entry& entry,bool seconds=false) {
    const std::time_t time=entry.timestamp;
    char date[32]{};
    if (const auto* local=std::localtime(&time)) std::strftime(date,sizeof date,seconds ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d %H:%M",local);
    return date;
}
} // namespace

DraftPanel::DraftPanel():slots(editorPath("drafts")) {}

void DraftPanel::begin(const Workbench& yard) {
    finish(true);
    observed=snapshot(yard);
    observedPainter=yard.brushes.stamp();
    loading.reset();
    dirty=edited=show=older=seekPending=false;
    observedRevision=yard.historyRevision;
    observedRedo=yard.redo.size();
    autosave=DraftWrite::Saved;
    retry=0;
    active=overwrite=0;
    status.clear();
    refresh();
}

bool DraftPanel::refresh() {
    if (slots.list(entries)) return true;
    entries.clear();
    status="Drafts unavailable";
    return false;
}

const Entry* DraftPanel::latest(int slot) const {
    for (const auto& item:entries) if (item.slot==slot) return &item;
    return nullptr;
}

void DraftPanel::check(const Workbench& yard) {
    const auto& build=yard.build;
    const auto& lastBuild=observed.build;
    const auto& transform=yard.brushes.transform;
    const auto painter=yard.brushes.stamp();
    // Picking a clone source, changing settings or outlining pixels can
    // be the very first edit. No paint or undo entry is required.
    const bool painterChanged=painter!=observedPainter ||
        ((edited || yard.painting()) && !sameSelection(observed.plan.paint,yard.refit.shape.paint));
    const bool content=observedRevision!=yard.historyRevision ||
        observed.plan!=yard.refit.shape || lastBuild.tradition!=build.tradition ||
        lastBuild.placed!=build.placed || lastBuild.order!=build.order || lastBuild.history!=build.history;
    if (!content && !painterChanged && (!edited ||
        (yard.planning==observed.planning && int(yard.tool)==observed.tool && yard.rib==observed.rib &&
         yard.mast==observed.mast && yard.brushes.flag==observed.flag && yard.brushes.sail==observed.sail &&
         yard.sailDown==observed.sailDown && yard.flagDown==observed.flagDown && yard.closeView==observed.closeView &&
         yard.board==observed.board &&
         transform.initial==observed.transform.initial && transform.box==observed.transform.box &&
         transform.locked==observed.transform.locked))) return;
    // A cursor change can leave the same visible pixels. Checkpoint it
    // promptly so recovery still knows which edits can be redone.
    if (observedRedo!=yard.redo.size()) seekPending=true;
    observedRevision=yard.historyRevision;
    observedRedo=yard.redo.size();
    observed=snapshot(yard);
    observedPainter=painter;
    status="Unsaved edits";
    last=SDL_GetTicks();
    if (!dirty) first=last;
    dirty=edited=true;
}

// Render and edit on the main thread. The writer owns a copy-on-write
// snapshot. Edits made during the write queue the next snapshot.
void DraftPanel::finish(bool wait) {
    if (!writing.valid() || (!wait && writing.wait_for(std::chrono::seconds(0))!=std::future_status::ready)) return;
    autosave=writing.get();
    if (autosave==DraftWrite::Saved || autosave==DraftWrite::ShortHistory) {
        retry=0;
        status=dirty ? "Unsaved edits" : autosave==DraftWrite::ShortHistory ? "Shorter history" : "Autosaved";
        refresh();
    } else {
        status="Autosave failed";
        dirty=true;
        retry=SDL_GetTicks()+5000;
    }
}

void DraftPanel::tick(const Workbench& yard,bool immediate) {
    finish(false);
    check(yard);
    const auto now=SDL_GetTicks();
    if (!dirty || writing.valid() || (!immediate && (now<retry || (!seekPending && now-last<1500 && now-first<12000)))) return;
    try {
        writing=std::async(std::launch::async,[store=slots,draft=snapshot(yard,true)]() mutable {
            return writeDraft(store,0,draft);
        });
        dirty=seekPending=false;
    } catch (const std::exception&) {
        autosave=DraftWrite::Failed;
        status="Autosave failed";
        retry=now+5000;
    }
}

bool DraftPanel::flush(const Workbench& yard) {
    finish(true);
    tick(yard,true);
    finish(true);
    return !dirty;
}

bool DraftPanel::save(const Workbench& yard,int slot) {
    finish(true);
    const auto draft=snapshot(yard,true);
    const auto result=writeDraft(slots,slot,draft);
    if (result!=DraftWrite::Saved) {
        status=result==DraftWrite::Invalid ? "Encoding failed" : "Save failed";
        return false;
    }
    active=slot;
    edited=true;
    status="Saved in slot "+std::to_string(slot);
    refresh();
    return true;
}

void DraftPanel::quickSave(const Workbench& yard) {
    if (active) { save(yard,active); return; }
    if (!refresh()) return;
    for (int slot=1;slot<=SaveSlots::manualCount;++slot)
        if (!latest(slot)) { save(yard,slot); return; }
    show=true;
    status="Choose a save slot";
}

bool DraftPanel::load(Workbench& yard,const sea::ShipConfig& cfg,const sea::Ship& ship,Entry requested) {
    // Never change the workbench until an entire draft is verified and decoded.
    EditorDraft draft;
    for (const auto& item:entries) {
        if (item.slot!=requested.slot || item.generation>requested.generation) continue;
        std::string bytes;
        if (!slots.read(item,bytes) || !draft.decode(bytes)) continue;
        auto next=yard.refit;
        next.shape=draft.plan;
        int placed=0;
        next.reshape(cfg,ship,placed);
        if (draft.build.total()!=int(next.hull.pieces.size())) continue;
        yard.refit=std::move(next);
        yard.build=std::move(draft.build);
        yard.planning=draft.planning;
        yard.tool=Tool(draft.tool);
        yard.mast=draft.mast;
        yard.rib=draft.rib;
        yard.sailDown=draft.sailDown;
        yard.flagDown=draft.flagDown;
        yard.closeView=draft.closeView;
        if (draft.painter) yard.brushes.restoreSession(std::move(*draft.painter));
        else yard.brushes.restoreSession({});
        yard.brushes.sail=draft.sail;
        yard.brushes.flag=draft.flag;
        yard.walk=yard.placing=yard.draggingEdit=false;
        yard.walker={};
        yard.board=draft.board;
        yard.brushes.view=draft.paintView;
        if (yard.painting() && draft.transform.active()) {
            yard.brushes.mode=PaintMode::Draw;
            yard.brushes.transform=std::move(draft.transform);
        }
        yard.files={};
        yard.grip=-1;
        yard.historyRequest=0;
        yard.undo=std::move(draft.undo);
        yard.redo=std::move(draft.redo);
        observedRevision=++yard.historyRevision;
        observedRedo=yard.redo.size();
        yard.message="";
        ship_mesh::clearPaint();
        active=item.slot;
        status=item.generation!=requested.generation ? "Recovered backup" :
               active ? "Loaded slot "+std::to_string(active) : "Resumed autosave";
        observed=snapshot(yard);
        observedPainter=yard.brushes.stamp();
        dirty=seekPending=false;
        edited=true;
        autosave=DraftWrite::Saved;
        retry=0;
        return true;
    }
    status="Load failed";
    return false;
}

const char* DraftPanel::errorHint() const {
    if (autosave==DraftWrite::Invalid)
        return "Could not encode the draft. Save groups separately or undo the last change.";
    return "Check free space and write access to the drafts folder.";
}

bool DraftPanel::panel(Workbench& yard,const sea::ShipConfig& cfg,const sea::Ship& ship) {
    using namespace ImGui;
    constexpr const char* title="Editor drafts";
    if (Button("Save  [Ctrl+S]")) quickSave(yard);
    if (IsItemHovered()) SetTooltip("Save the design, progress, painting tools, selections and undo/redo history.");
    SameLine();
    if (Button("Drafts") || show) {
        show=false;
        overwrite=0;
        older=false;
        loading.reset();
        flush(yard);
        refresh();
        OpenPopup(title);
    }
    SameLine();
    const bool shortened=autosave==DraftWrite::ShortHistory;
    const bool failed=autosave!=DraftWrite::Saved && !shortened;
    if (!edited && status.empty() && latest(0)) {
        if (Button("Resume autosave",{-1,0})) return load(yard,cfg,ship,*latest(0));
        if (IsItemHovered()) SetTooltip("%s   %s",stamp(*latest(0),true).c_str(),latest(0)->label.c_str());
    } else {
        const auto* text=writing.valid() ? "Saving..." : failed ? "Autosave failed" :
                         status.empty() ? "Autosave on" : status.c_str();
        TextColored(failed || shortened || status.ends_with("failed") ? ImVec4(1,.55f,.43f,1) : ImVec4(.5f,.93f,.79f,1),"%s",text);
    }

    const auto size=GetIO().DisplaySize;
    SetNextWindowPos({size.x/2,size.y/2},ImGuiCond_Always,{.5f,.5f});
    int extra=0;
    if (older) for (const auto& entry:entries) if (latest(entry.slot)!=&entry) ++extra;
    SetNextWindowSize({std::min(640.f,size.x-22),std::min(325.f+30*extra,size.y-22)});
    bool visible=true,restored=false;
    if (!BeginPopupModal(title,&visible,ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings)) return false;
    TextWrapped("Save your ship, artwork, undo and redo history. Loading a draft leaves your voyage unchanged.");
    Separator();
    int saveSlot=0;
    std::optional<Entry> choice;
    if (BeginTable("##slots",4,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchProp)) {
        TableSetupColumn("Draft",ImGuiTableColumnFlags_WidthFixed,100);
        TableSetupColumn("Last edit",ImGuiTableColumnFlags_WidthStretch);
        TableSetupColumn("Save",ImGuiTableColumnFlags_WidthFixed,68);
        TableSetupColumn("Load",ImGuiTableColumnFlags_WidthFixed,68);
        for (int slot=0;slot<=SaveSlots::manualCount;++slot) {
            const auto* newest=latest(slot);
            auto row=[&](const Entry* item) {
                TableNextRow();
                TableNextColumn();
                PushID(slot);
                PushID(item ? item->generation : 0);
                AlignTextToFramePadding();
                if (item!=newest) TextDisabled("Earlier");
                else if (!slot) TextColored({.98f,.79f,.45f,1},"Autosave");
                else Text("Slot %d%s",slot,slot==active ? " *" : "");
                TableNextColumn();
                if (item) {
                    Text("%s  %s",stamp(*item).c_str(),item->label.c_str());
                    if (IsItemHovered()) SetTooltip("%s    %s",stamp(*item,true).c_str(),item->label.c_str());
                }
                else TextDisabled("Empty");
                TableNextColumn();
                if (slot && item==newest && Button("Save",{-1,0})) saveSlot=slot;
                TableNextColumn();
                if (item && Button("Load",{-1,0})) choice=*item;
                PopID();
                PopID();
            };
            row(newest);
            if (older) for (const auto& item:entries)
                if (item.slot==slot && &item!=newest) row(&item);
        }
        EndTable();
    }
    if (saveSlot) {
        loading.reset();
        if (latest(saveSlot)) overwrite=saveSlot;
        else { save(yard,saveSlot); overwrite=0; }
    }
    if (choice) { loading=choice; overwrite=0; }
    Separator();
    if (loading || overwrite) {
        if (loading && failed) TextColored({1,.55f,.43f,1},"Autosave failed. Discard unsaved edits and load?");
        else if (loading) TextWrapped("Replace the open design and history with this draft?");
        else Text("Replace the draft in slot %d?",overwrite);
        if (Button("Confirm")) {
            if (loading) {
                // The user must see a failed-save warning before discarding edits.
                const bool warned=failed;
                if (flush(yard) || warned) restored=load(yard,cfg,ship,*loading);
            }
            else save(yard,overwrite);
            overwrite=0;
            loading.reset();
        }
        SameLine();
        if (Button("Cancel")) { loading.reset(); overwrite=0; }
    } else {
        Checkbox("Show earlier copies",&older);
        SameLine();
        if (Button("Close",{-1,0})) visible=false;
        TextDisabled("Current history   %zu undo   /   %zu redo",yard.undo.size(),yard.redo.size());
        if (active) { SameLine(); TextDisabled("Ctrl+S saves to slot %d.",active); }
        if (!status.empty()) TextUnformatted(status.c_str());
        if (failed) TextWrapped("%s",errorHint());
        if (shortened) TextWrapped("Autosave kept the design and a shorter history. The full history is still open.");
    }
    if (restored || !visible || IsKeyPressed(ImGuiKey_Escape)) CloseCurrentPopup();
    EndPopup();
    return restored;
}
} // namespace shipyard
