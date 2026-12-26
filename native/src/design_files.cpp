#include "design_files.hpp"
#include "design_io.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <utility>

namespace shipyard {
struct DesignRequest {
    std::atomic<bool> ready=false;
    enum class Mode { Open, Save, SaveNew };
    Mode mode=Mode::Open;
    std::string suggestion,bytes,path,error;
};

namespace {
using Ticket=std::shared_ptr<DesignRequest>;
using Result=DesignFiles::Result;
using Kind=Result::Kind;
constexpr std::string_view extension=".saildesign";
constexpr SDL_DialogFileFilter filter{"Sail and flag design","saildesign"};

bool prepareSave(Ticket& request,std::string&& bytes,DesignRequest::Mode mode) {
    if (request) return false;
    request=std::make_shared<DesignRequest>();
    if (bytes.empty() || bytes.size()>design_io::maxBytes) {
        request->error="The design is empty or too large to export.";
        request->ready=true;
        return false;
    }
    request->mode=mode;
    request->bytes=std::move(bytes);
    return true;
}

std::string printable(std::string_view source) {
    std::string name;
    for (unsigned char c:source) {
        if (c<32 || c>126) c=' ';
        if (name.empty() && c==' ') continue;
        name+=char(c);
        if (name.size()==32) break;
    }
    while (!name.empty() && name.back()==' ') name.pop_back();
    return name.empty() ? "Imported design" : name;
}

std::string stem(const std::string& path) {
    std::string_view file(path);
    const auto slash=file.find_last_of("/\\");
    if (slash!=file.npos) file.remove_prefix(slash+1);
    return printable(file.substr(0,file.rfind('.')));
}

// Sanitize the suggestion only. A user-chosen path keeps its UTF-8 spelling.
std::string filename(std::string_view source) {
    auto name=printable(source);
    if (DesignFiles::matches(name.c_str())) name.resize(name.size()-extension.size());
    for (auto& c:name) if (std::string_view("<>:\"/\\|?*").find(c)!=std::string_view::npos) c='_';
    name.erase(0,name.find_first_not_of(" ."));
    name.erase(name.find_last_not_of(" .")+1);
    // Device names are reserved even with a file extension on Windows.
    auto first=name.substr(0,name.find('.'));
    for (char& c:first) c=char(SDL_toupper(c));
    if (name.empty() || first=="CON" || first=="PRN" || first=="AUX" || first=="NUL" ||
        (first.size()==4 && (first.starts_with("COM") || first.starts_with("LPT")) &&
         first.back()>='0' && first.back()<='9')) name="Design";
    name+=extension;
    return name;
}

// SDL owns the paths until this callback returns. The callback may finish
// on a worker after the painter closes, so it never touches the UI or disk.
void SDLCALL chosen(void* data,const char* const* paths,int) {
    std::unique_ptr<Ticket> ticket(static_cast<Ticket*>(data));
    auto& r=**ticket;
    if (!paths) r.error="Could not open the file picker.";
    else if (*paths) r.path=*paths;
    r.ready.store(true,std::memory_order_release);
}
} // namespace

bool DesignFiles::matches(const char* path) {
    if (!path) return false;
    const auto size=SDL_strlen(path);
    return size>=extension.size() && SDL_strcasecmp(path+size-extension.size(),extension.data())==0;
}

void DesignFiles::open() {
    if (busy()) return;
    request=std::make_shared<DesignRequest>();
    SDL_ShowOpenFileDialog(chosen,new Ticket(request),SDL_GetKeyboardFocus(),&filter,1,nullptr,false);
}

void DesignFiles::save(std::string_view name,std::string bytes) {
    if (!prepareSave(request,std::move(bytes),DesignRequest::Mode::Save)) return;
    request->suggestion=filename(name);
    SDL_ShowSaveFileDialog(chosen,new Ticket(request),SDL_GetKeyboardFocus(),&filter,1,request->suggestion.c_str());
}

void DesignFiles::saveNew(const char* path,std::string bytes) {
    if (!prepareSave(request,std::move(bytes),DesignRequest::Mode::SaveNew)) return;
    if (path) request->path=path;
    const auto leaf=std::string_view(request->path).substr(request->path.find_last_of("/\\")+1);
    if (leaf.find_first_not_of(" .\t")==leaf.npos) request->error="Enter a filename for the design.";
    request->ready=true;
}

void DesignFiles::drop(const char* path) {
    if (busy() || !path || !*path) return;
    request=std::make_shared<DesignRequest>();
    request->path=path;
    request->ready=true;
}

std::optional<DesignFiles::Result> DesignFiles::poll() {
    if (!request || !request->ready.load(std::memory_order_acquire)) return std::nullopt;
    auto r=std::move(request);
    if (!r->error.empty()) return Result{Kind::Error,{},{},std::move(r->error)};
    if (r->path.empty()) return Result{Kind::Cancelled,{},{},{}};
    try {
        const bool saving=r->mode!=DesignRequest::Mode::Open;
        const bool exact=matches(r->path.c_str());
        if (saving && !exact) r->path+=extension;
        const std::filesystem::path file(std::u8string(r->path.begin(),r->path.end()));
        if (saving) {
            // Only the exact path chosen in the save dialog may be replaced.
            const bool replace=exact && r->mode==DesignRequest::Mode::Save;
            if (!design_io::write(file,r->bytes,replace,design_io::maxBytes,true))
                return Result{Kind::Error,{},{},"Could not save the design. Choose a new filename or folder."};
            return Result{Kind::Exported,stem(r->path),{},"Design exported."};
        }
        if (!design_io::read(file,r->bytes))
            return Result{Kind::Error,{},{},"Choose a readable, nonempty design within the size limit."};
        return Result{Kind::Imported,stem(r->path),std::move(r->bytes),{}};
    } catch (const std::filesystem::filesystem_error&) {
        return Result{Kind::Error,{},{},"Could not use this filename."};
    }
}
} // namespace shipyard
