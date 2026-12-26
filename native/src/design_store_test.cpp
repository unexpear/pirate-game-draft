#include "design_store.hpp"
#include "paint.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>

int main() {
    namespace fs=std::filesystem;
    using shipyard::DesignStore;
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/("design-test-"+std::to_string(nonce));
    if (!fs::create_directory(root)) return 1;
    const auto dir=root/"local"/"designs";
    const DesignStore store(dir);
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    std::vector<std::string> names{"previous"};
    std::string bytes="unchanged";
    check(store.list(names) && names.empty() && !store.read("Missing",bytes) &&
          bytes=="unchanged" && !store.erase("Missing"),"A missing library opens empty");
    const std::vector<std::string> invalid={""," leading","trailing ","A\nB",std::string("a\0b",3),
        "\x7f","\xff",std::string(33,'a')};
    check(std::all_of(invalid.begin(),invalid.end(),[&](auto& name) {
        return !DesignStore::validName(name) && !store.save(name,"data",true) &&
               !store.read(name,bytes) && !store.erase(name);
    }) && !store.save("Empty","") && !fs::exists(dir),"Invalid names and empty records never create files");

    const std::string payload("10:\0\n\xff",6);
    check(store.save("Blue Star",payload) && !store.save("Blue Star","other") &&
          store.read("Blue Star",bytes) && bytes==payload,"Opaque records survive a duplicate save attempt");
    check(store.save("Blue Star","new",true) && !store.save("Blue Star","",true) &&
          DesignStore(dir).read("Blue Star",bytes) && bytes=="new" &&
          std::distance(fs::directory_iterator(dir),fs::directory_iterator{})==1,
          "An explicit replacement survives reopening with no temporary files");
    const std::string longest(32,'~');
    check(store.save("../outside","dots") && store.save("CON","device") && store.save("blue star","lower") &&
          store.save(longest,"long") && !fs::exists(dir.parent_path()/"outside") &&
          store.read("../outside",bytes) && bytes=="dots" && store.read("Blue Star",bytes) && bytes=="new",
          "Punctuation, path separators and reserved names stay inside the library");
    const std::vector<std::string> expected={"../outside","Blue Star","CON","blue star",longest};
    for (auto file:{"README","other.saildesign","design-4.saildesign","design-5A.saildesign",
                    "design-00.saildesign","design-2041.saildesign","design-ff.saildesign",".design-1.tmp"})
        std::ofstream(dir/file)<<"untouched";
    fs::create_directory(dir/"design-44.saildesign");
    check(store.list(names) && names==expected && !store.erase("D") && !store.save("D","data",true),
          "Only canonical regular records appear in sorted order");
    const DesignStore blocked(dir/"README");
    check(!blocked.list(names) && names==expected && !blocked.save("A","data") &&
          !DesignStore({}).save("A","data"),"Unavailable paths leave the prior listing intact");

    std::error_code ec;
    fs::create_symlink(dir/"README",dir/"design-41.saildesign",ec);
    if (!ec) {
        check(!store.read("A",bytes) && !store.save("A","data",true) && !store.erase("A") &&
              store.list(names) && names==expected && fs::is_symlink(dir/"design-41.saildesign"),
              "A file link cannot redirect a design operation");
        fs::create_directory_symlink(dir,root/"alias",ec);
        if (!ec) {
            const DesignStore alias(root/"alias"/"");
            check(!alias.list(names) && !alias.save("alias","other") && !alias.read("CON",bytes) &&
                  !alias.erase("CON"),"A directory link is rejected even with a trailing slash");
        }
    }
    if (!store.save("A1","small")) return 1;
    fs::resize_file(dir/"design-4131.saildesign",sea::maxPlanSize+33);
    check(!store.read("A1",bytes) && bytes=="new" && store.erase("A1"),
          "An oversized record leaves the open design intact and can still be deleted");
    for (const auto& name:expected) if (!store.erase(name)) ++failed;
    check(store.list(names) && names.empty() && fs::file_size(dir/"README")==9,
          "Deleting designs leaves unrelated files alone");
    fs::remove_all(root);
    return failed ? 1 : 0;
}
