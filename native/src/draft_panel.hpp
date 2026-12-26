#pragma once
#include "editor_draft.hpp"
#include "save_slots.hpp"
#include <future>
#include <optional>

namespace shipyard {
struct Workbench;
enum class DraftWrite { Saved,ShortHistory,Invalid,Failed };

// Simply entering the yard leaves existing recovery files untouched.
class DraftPanel {
public:
    DraftPanel();
    void begin(const Workbench& yard);
    void tick(const Workbench& yard,bool immediate=false);
    bool flush(const Workbench& yard);
    void quickSave(const Workbench& yard);
    const char* errorHint() const;
    bool panel(Workbench& yard,const sea::ShipConfig& cfg,const sea::Ship& ship);
private:
    SaveSlots slots;
    std::vector<SaveSlots::Entry> entries;
    EditorDraft observed;
    PainterStamp observedPainter;
    std::future<DraftWrite> writing;
    DraftWrite autosave=DraftWrite::Saved;
    bool dirty=false,edited=false,show=false,older=false,seekPending=false;
    uint64_t observedRevision=0;
    size_t observedRedo=0;
    uint64_t first=0,last=0,retry=0;
    int active=0,overwrite=0;
    std::optional<SaveSlots::Entry> loading;
    std::string status;

    void check(const Workbench& yard);
    void finish(bool wait);
    bool refresh();
    bool save(const Workbench& yard,int slot);
    bool load(Workbench& yard,const sea::ShipConfig& cfg,const sea::Ship& ship,SaveSlots::Entry entry);
    const SaveSlots::Entry* latest(int slot) const;
};
} // namespace shipyard
