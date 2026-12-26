// Native file pickers can complete on a worker thread. Only the yard thread
// edits the plan, so a successful import is a single undoable action.
#pragma once
#include "paint.hpp"
#include <memory>

namespace shipyard {
struct PaintRequest;

struct PaintFiles {
    void drop(const char* path,bool flag,int sail,int layer);
    void cancelImport();
    bool panel(sea::Paint& art,bool flag,int sail);
private:
    std::shared_ptr<PaintRequest> request;
    std::string status, detail;
    std::string_view lastIssue;
    bool problem=false;
    int lastTarget=-1,lastLayer=-1;
};
} // namespace shipyard
