#include "paint_file.hpp"
#include "paint_png.hpp"
#include <imgui.h>
#include <atomic>

namespace shipyard {

struct PaintRequest {
    std::atomic<bool> ready=false;
    std::string path;
    int sail=0,layer=0;
    bool flag=false, saving=false, failed=false;
    sea::Paint snapshot;
};

namespace {
using Ticket=std::shared_ptr<PaintRequest>;

// SDL can call back from another thread, even after the yard has closed.
// The ticket owns the result independently. Publish only copied data.
void SDLCALL chosen(void* data,const char* const* paths,int) {
    std::unique_ptr<Ticket> ticket(static_cast<Ticket*>(data));
    auto& r=**ticket;
    if (!paths) r.failed=true;
    else if (*paths) r.path=*paths;
    r.ready.store(true,std::memory_order_release);
}

const char* filename(bool flag,int sail) {
    static constexpr const char* names[]{"sail-1.png","sail-2.png","sail-3.png","sail-4.png","jib.png"};
    static_assert(std::size(names)==sea::jibIndex+1);
    return flag ? "flag.png" : names[sail];
}

void choose(Ticket& pending,const sea::Paint& art,bool flag,int sail,int layer,bool saving) {
    static const SDL_DialogFileFilter pngFilter{"PNG image","png"};
    pending=std::make_shared<PaintRequest>();
    pending->flag=flag;
    pending->sail=sail;
    pending->layer=layer;
    pending->saving=saving;
    if (saving) pending->snapshot=art;
    auto* ticket=new Ticket(pending);
    auto* window=SDL_GetKeyboardFocus();
    if (saving) SDL_ShowSaveFileDialog(chosen,ticket,window,&pngFilter,1,filename(flag,sail));
    else SDL_ShowOpenFileDialog(chosen,ticket,window,&pngFilter,1,nullptr,false);
}
} // namespace

void PaintFiles::drop(const char* path,bool flag,int sail,int layer) {
    if (request || !path || !*path) return;
    request=std::make_shared<PaintRequest>();
    request->path=path;
    request->flag=flag;
    request->sail=sail;
    request->layer=layer;
    request->ready=true;
}

void PaintFiles::cancelImport() {
    // An export already owns a snapshot, so a change of target is safe.
    if (request && !request->saving) request.reset();
}

bool PaintFiles::panel(sea::Paint& art,bool flag,int sail) {
    using namespace ImGui;
    if (!flag && (sail<0 || sail>sea::jibIndex)) return false;
    const int target=flag ? sea::jibIndex+1 : sail;
    const int layer=flag ? art.flag.active : art.sails[sail].active;
    const auto issue=png::importIssue(art,flag,sail,layer);
    const bool writable=!issue.detail;
    const std::string_view reason=issue.detail ? issue.detail : "";
    if (target!=lastTarget || layer!=lastLayer || reason!=lastIssue) {
        status.clear();
        detail.clear();
        problem=false;
        lastTarget=target;
        lastLayer=layer;
        lastIssue=reason;
    }
    bool imported=false;
    auto transfer=[&](std::string path,bool saving,const sea::Paint& source,bool sourceFlag,int sourceSail) {
        if (saving && (path.size()<4 || SDL_strcasecmp(path.c_str()+path.size()-4,".png")!=0))
            path+=".png";
        std::string error;
        const bool ok=saving ? png::save(path,source,sourceFlag,sourceSail,error) :
                               png::load(path,art,flag,sail,layer,error);
        imported=ok && !saving;
        problem=!ok;
        status=ok ? (saving ? "saved" : "loaded") : "error";
        detail=ok ? path : error+"\n"+path;
    };
    bool local=false;
    // A pending import belongs to exactly one cloth and layer. The
    // callback retains its own ticket if we discard ours before it returns.
    if (request && !request->saving) {
        const bool moved=request->flag!=flag || (!flag && request->sail!=sail) || request->layer!=layer;
        if (moved || !writable) {
            request.reset();
            problem=true;
            status=moved ? "canceled" : issue.status;
            detail=moved ? "Import canceled because the selected layer changed." : issue.detail;
        }
    }
    if (request && request->ready.load(std::memory_order_acquire)) {
        const auto reply=std::move(request);
        if (reply->failed) local=reply->flag==flag && (flag || reply->sail==sail);
        else if (!reply->path.empty()) transfer(reply->path,reply->saving,reply->snapshot,reply->flag,reply->sail);
    }

    const int w=flag ? art.flag.current().width() : art.sails[sail].current().width();
    const int h=flag ? art.flag.current().height() : art.sails[sail].current().height();
    BeginDisabled(bool(request));
    BeginDisabled(!writable);
    if (Button("Import PNG")) choose(request,art,flag,sail,layer,false);
    if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        SetTooltip("%s",writable ? "Choose or drop a PNG to replace this layer. Clear areas reveal layers below." : issue.detail);
    EndDisabled();
    SameLine();
    if (Button("Export PNG")) choose(request,art,flag,sail,layer,true);
    if (IsItemHovered()) SetTooltip("Save the visible layers and cloth as a %d x %d PNG.",w,h);
    EndDisabled();
    SameLine();
    if (request) {
        if (Button("Cancel##file")) request.reset();
    } else {
        if (Button("...##png") || local) OpenPopup("Local PNG");
        if (IsItemHovered()) SetTooltip("Import or export in the ship plans folder.");
        SameLine();
        const auto dimensions=std::to_string(w)+"x"+std::to_string(h);
        TextColored(problem ? ImVec4(1,.55f,.43f,1) : ImVec4(.5f,.93f,.79f,1),"%s %s",
                    flag ? "Flag" : sail==sea::jibIndex ? "Jib" : "Sail",status.empty() ? dimensions.c_str() : status.c_str());
        if (IsItemHovered() && !detail.empty()) SetTooltip("%s",detail.c_str());
    }

    // A local route for machines without a desktop file picker.
    if (BeginPopup("Local PNG")) {
        auto* folder=SDL_GetPrefPath("CayoPerdido","SeaTrial");
        if (folder) {
            const std::string path=std::string(folder)+filename(flag,sail);
            TextUnformatted("Ship plans folder");
            PushTextWrapPos(GetCursorPosX()+340);
            TextWrapped("%s",folder);
            if (Button("Copy folder")) SDL_SetClipboardText(folder);
            SDL_free(folder);
            Separator();
            TextUnformatted(filename(flag,sail));
            BeginDisabled(!writable);
            if (Button("Import")) transfer(path,false,art,flag,sail);
            if (!writable && IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) SetTooltip("%s",issue.detail);
            EndDisabled();
            SameLine();
            if (Button("Export")) transfer(path,true,art,flag,sail);
            SameLine();
            if (Button("Close")) CloseCurrentPopup();
            if (detail.ends_with(path)) {
                if (problem) TextWrapped("%s",detail.c_str());
                else TextColored({.5f,.93f,.79f,1},"PNG %s",status.c_str());
            }
            PopTextWrapPos();
        } else TextUnformatted("Ship plans folder unavailable.");
        EndPopup();
    }
    return imported;
}
} // namespace shipyard
