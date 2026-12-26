#pragma once
#include "cloth_design.hpp"
#include "design_files.hpp"
#include "design_store.hpp"

namespace shipyard {
struct PaintTools;

struct DesignLibrary {
    DesignLibrary();
    DesignFiles files;
    bool panel(PaintTools& tools,sea::Paint& art,int mastCount);
private:
    enum class Confirm { None,Overwrite,Delete,Replace };
    DesignStore store;
    std::vector<std::string> names;
    ClothDesign design;
    std::string selected,notice;
    char name[33]{},path[1024]{};
    int target=0;
    bool focus=false,byPath=false;
    Confirm confirm=Confirm::None;

    void refresh();
    void choose(const std::string& item);
    void suggest(std::string title);
    void preview() const;
    bool place(PaintTools& tools,sea::Paint& art,bool replace);
};
} // namespace shipyard
