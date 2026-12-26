#include "save_slots.hpp"
#include "paint.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>

int main() {
    namespace fs=std::filesystem;
    using shipyard::SaveSlots;
    using Entry=SaveSlots::Entry;
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/("draft-test-"+std::to_string(nonce));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path,ec); }
    } cleanup{root};
    const auto dir=root/"editor"/"drafts";
    SaveSlots slots(dir);
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    auto path=[&](const Entry& e) {
        return dir/("draft-"+std::to_string(e.slot)+"-"+std::to_string(e.generation)+".save");
    };
    auto history=[&](int slot) {
        std::vector<Entry> entries;
        if (!SaveSlots(dir).list(entries)) ++failed;
        std::erase_if(entries,[&](const Entry& e){return e.slot!=slot;});
        return entries;
    };
    std::vector<Entry> entries(1);
    std::string data="current";
    check(slots.list(entries) && entries.empty() && !slots.write(-1,"bad","draft") &&
          !slots.write(4,"bad","draft") && !slots.write(1,"empty","") &&
          !slots.write(2,"bad\nname","draft") && !slots.write(1,std::string(129,'A'),"draft") &&
          !fs::exists(dir),"A missing library lists empty and invalid drafts create no files");
    const std::string binary("10:\0\xff\n",6);
    if (!slots.write(1,"Port flag",binary) || !slots.write(2,"Jib","jib") ||
        !slots.write(3,"Main sail","main") || !slots.list(entries) || entries.size()!=3) return 1;
    const auto first=entries.back();
    check(entries[0].slot==3 && entries[1].slot==2 && first.slot==1 &&
          entries[0].generation>entries[1].generation && entries[1].generation>first.generation &&
          first.timestamp>0 && first.label=="Port flag" && SaveSlots(dir).read(first,data) && data==binary,
          "Manual drafts reopen newest first with their exact binary payloads");
    Entry stale=first;
    stale.label="Wrong";
    check(!slots.read(stale,data) && data==binary,"A stale or edited label cannot select a different save");
    stale=first;
    ++stale.timestamp;
    check(!slots.read(stale,data) && data==binary,"Entry timestamps must match the file");

    if (!slots.write(1,"Second","second")) return 1;
    auto manual=history(1);
    if (manual.size()!=2) return 1;
    const auto broken=manual[0];
    {
        std::fstream file(path(broken),std::ios::in|std::ios::out|std::ios::binary);
        file.seekp(-1,std::ios::end);
        file.put('!');
    }
    check(history(1)==manual && !slots.read(broken,data) && data==binary &&
          slots.read(first,data) && data==binary,"Listing reads headers only and recovery can skip a damaged payload");
    if (!slots.write(1,"Third","third")) return 1;
    manual=history(1);
    check(manual.size()==2 && manual[1]==first && slots.read(manual[0],data) && data=="third" &&
          slots.read(first,data) && data==binary,"A damaged generation cannot evict the previous good copy");
    if (!slots.write(1,"Fourth","fourth")) return 1;
    manual=history(1);
    if (manual.size()!=2) return 1;
    check(!slots.read(first,data) && manual[0].label=="Fourth" && manual[1].label=="Third" &&
          history(2).size()==1 && history(3).size()==1,"Manual slots retain two generations independently");

    for (int i=1;i<=5;++i)
        if (!slots.write(0,"Autosave",std::to_string(i))) return 1;
    const auto automatic=history(0);
    if (automatic.size()!=3) return 1;
    check(slots.read(automatic[0],data) && data=="5" && slots.read(automatic[1],data) && data=="4" &&
          slots.read(automatic[2],data) && data=="3","Autosave keeps the last three complete drafts");

    // Neither an interrupted stage nor a renamed copy may appear as a save.
    fs::copy_file(path(automatic[2]),dir/".design-1.tmp");
    fs::copy_file(path(automatic[2]),dir/"draft-0-1000.save");
    std::ofstream(dir/"notes.save")<<"unrelated";
    check(history(0)==automatic,"Staging files, unrelated files and renamed copies are ignored");
    {
        std::fstream file(path(automatic[0]),std::ios::in|std::ios::out|std::ios::binary);
        file.seekp(56);
        file.put('!');
    }
    fs::resize_file(path(automatic[1]),fs::file_size(path(automatic[1]))-1);
    check(history(0)==std::vector<Entry>{automatic[2]} && !slots.read(automatic[0],data) &&
          !slots.read(automatic[1],data) && data=="3","Header corruption and partial payloads are hidden on startup");
    if (!slots.write(0,"Recovered","recovered")) return 1;
    const auto recovered=history(0);
    check(recovered.size()==2 && recovered[0].generation>automatic[0].generation &&
          slots.read(recovered[1],data) && data=="3","Recovery skips occupied damaged filenames and keeps the good fallback");

    fs::resize_file(path(manual[0]),SaveSlots::maxPayload+1);
    check(!slots.read(manual[0],data) && data=="3" && history(1)==std::vector<Entry>{manual[1]},
          "Oversized files are skipped before loading payload bytes");
    std::error_code ec;
    fs::create_directory_symlink(dir,root/"alias",ec);
    if (!ec) {
        SaveSlots alias(root/"alias"/"");
        check(!alias.list(entries) && !alias.read(manual[1],data) && !alias.write(1,"bad","bad"),
              "A symlink cannot redirect the draft directory");
        fs::rename(path(manual[1]),root/"moved");
        fs::create_symlink(root/"moved",path(manual[1]),ec);
        if (!ec) check(history(1).empty() && !slots.read(manual[1],data),
                       "Linked files cannot impersonate local drafts");
    }
    SaveSlots blocked(dir/"notes.save");
    check(!blocked.write(1,"Invalid","draft") && !blocked.list(entries) &&
          fs::file_size(dir/"notes.save")==9,"An unavailable folder leaves unrelated files intact");
    return failed ? 1 : 0;
}
