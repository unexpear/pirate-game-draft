// Runs without opening a desktop picker or touching the user's library.
#include "design_files.hpp"
#include "design_io.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>

int main() {
    using namespace shipyard;
    using Kind=DesignFiles::Result::Kind;
    namespace fs=std::filesystem;
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/("design-files-"+std::to_string(nonce));
    if (!fs::create_directory(root)) return 1;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    DesignFiles files;
    auto utf8=[](const fs::path& path) {
        const auto u8=path.u8string();
        return std::string(u8.begin(),u8.end());
    };
    auto drop=[&](const fs::path& path) {files.drop(utf8(path).c_str());};
    check(DesignFiles::matches("flag.SailDesign") && DesignFiles::matches("/tmp/flag.saildesign") &&
          !DesignFiles::matches(nullptr) && !DesignFiles::matches("") && !DesignFiles::matches("saildesign") &&
          !DesignFiles::matches("folder.saildesign/flag.png") && !DesignFiles::matches("flag.saildesign.tmp"),
          "Only a complete, case-insensitive design extension routes drops to the design library");
    files.drop(nullptr);
    files.drop("");
    check(!files.busy() && !files.poll(),"Empty drops leave the picker idle");
    const auto file=root/"  Star.1  .SAILDESIGN";
    const std::string payload("A\0\r\n\xffZ",6);
    std::string bytes="before";
    check(design_io::write(file,payload) && !design_io::write(file,"different") &&
          design_io::read(file,bytes) && bytes==payload,"A duplicate export cannot overwrite binary artwork");
    drop(file);
    drop(root/"missing.saildesign");
    files.open();
    const bool busy=files.busy();
    auto reply=files.poll();
    check(busy && reply && reply->kind==Kind::Imported && reply->bytes==payload && reply->name=="Star.1" &&
          !files.busy() && !files.poll(),"A pending drop keeps its copied path and returns the artwork once");
    const auto manual=root/"Sea Rose.saildesign";
    std::string snapshot=payload;
    files.saveNew(utf8(root/"Sea Rose").c_str(),snapshot);
    snapshot="changed";
    drop(file);
    check(files.busy() && !fs::exists(manual),"Typed export waits for polling and ignores competing drops");
    reply=files.poll();
    check(reply && reply->kind==Kind::Exported && reply->name=="Sea Rose" &&
          design_io::read(manual,bytes) && bytes==payload,"A typed path gets a suffix and the original snapshot");
    for (const auto& target:{root/"Sea Rose",manual}) {
        files.saveNew(utf8(target).c_str(),"changed");
        reply=files.poll();
        check(reply && reply->kind==Kind::Error && !reply->message.empty() &&
              design_io::read(manual,bytes) && bytes==payload,
              "Typed export protects an existing design with or without the typed suffix");
    }
    const auto mixed=root/"Horizon.SAILDESIGN";
    files.saveNew(utf8(mixed).c_str(),payload);
    reply=files.poll();
    check(reply && reply->kind==Kind::Exported && design_io::read(mixed,bytes) && bytes==payload,
          "A manually entered mixed-case suffix stays unchanged");
    files.saveNew(nullptr,payload);
    reply=files.poll();
    check(reply && reply->kind==Kind::Error && !files.busy(),"An empty path gives a filename prompt");
    for (const auto& path:{root/u8"雪.saildesign",root/".saildesign"}) {
        if (!design_io::write(path,payload)) return 1;
        drop(path);
        reply=files.poll();
        check(reply && reply->kind==Kind::Imported && reply->name=="Imported design" && reply->bytes==payload,
              "An empty printable filename stem gets a reusable default");
    }
    const auto longFile=root/(std::string(48,'A')+".saildesign");
    if (!design_io::write(longFile,payload)) return 1;
    drop(longFile);
    reply=files.poll();
    check(reply && reply->name==std::string(32,'A'),"The imported name fits the library name field");
    files.save("Empty",{});
    reply=files.poll();
    check(reply && reply->kind==Kind::Error && !reply->message.empty() && !files.busy(),
          "An empty export fails before opening a picker");

    const auto huge=root/"huge.saildesign",empty=root/"empty.saildesign";
    std::ofstream(empty).close();
    std::ofstream(huge).close();
    fs::resize_file(huge,design_io::maxBytes+1);
    for (const auto& bad:{huge,empty,root,root/"missing.saildesign"}) {
        drop(bad);
        reply=files.poll();
        check(reply && reply->kind==Kind::Error && reply->bytes.empty() && !files.busy(),
              "A missing, empty, oversized or non-file drop cannot enter the library");
    }
    check(design_io::readPrefix(file,bytes,3,payload.size()) && bytes==payload.substr(0,3) &&
          !design_io::readPrefix(file,bytes,3,payload.size()-1) && bytes==payload.substr(0,3),
          "Header reads enforce the whole file limit and preserve output on failure");
    check(!design_io::write(file,payload,true,payload.size()-1) && design_io::read(file,bytes) && bytes==payload &&
          design_io::write(file,"updated",true,7,true) && design_io::read(file,bytes,7) && bytes=="updated",
          "Durable replacement accepts the byte limit and refuses oversized snapshots");
    std::error_code ec;
    const auto link=root/"alias.saildesign";
    fs::create_symlink(file,link,ec);
    if (!ec) {
        check(!design_io::read(link,bytes) && !design_io::write(link,"new",true) &&
              fs::is_symlink(link) && design_io::read(file,bytes) && bytes=="updated",
              "A symbolic link cannot redirect an import or replacement");
    }
    for (const auto& entry:fs::directory_iterator(root))
        if (entry.path().extension()==".tmp") check(false,"Staging files are removed");
    fs::remove_all(root);
    return failed ? 1 : 0;
}
