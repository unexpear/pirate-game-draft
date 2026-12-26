// Draft-only painter state. Keep settings separate from a live stroke,
// GPU previews and ImGui input so recovery never simulates a mouse press.
#pragma once
#include "dye.hpp"
#include "extra_shapes.hpp"
#include "lettering.hpp"
#include "layer_memory.hpp"
#include "paint_effects.hpp"
#include "paint_view.hpp"
#include "retouch.hpp"
#include <memory>

namespace shipyard {

struct PaintOptions {
    PaintMode mode=PaintMode::Draw;
    Brush tool=Brush::Paint, priorTool=Brush::Paint;
    uint32_t ink=0xba2837, alternate=sea::bareCloth;
    int radius=1, diameter=18, preset=0, opacity=100;
    bool grid=false, mirror=false, filled=false;
    int tolerance=0;
    bool contiguous=true;
    ShapeSettings shape;
    Gradient gradient;
    RetouchKind retouchKind=RetouchKind::Clone;
    bool choosingSource=false;
    Lettering letters;
    DyePicker picker;
    ColorAdjust adjust;
    bool adjusting=false, showOriginal=false;
    bool snap=true, guides=true, showOverhang=true;
    int overhangOpacity=50;
    bool operator==(const PaintOptions&) const=default;
};

inline constexpr int flagIndex=sea::jibIndex+1, clothCount=flagIndex+1;

// The live cloth's slot is empty. All other slots hold only the state
// tied to that fabric. The toolbox and clipboard travel with the painter.
struct ClothMemory {
    PaintView view;
    std::pair<int,int> source{-1,-1};
    Selection selection;
    bool empty() const {
        return view==PaintView{} && source==std::pair{-1,-1} && !selection.active() &&
               !selection.transparent && selection.clipboard.empty();
    }
    void clearRegion() {
        source={-1,-1};
        selection.dismiss();
    }
    // A removed sail travels with the history frame that still owns its artwork.
    std::string encodeSail(const sea::Paint& art,int sail) const;
    bool decodeSail(std::string_view bytes,const sea::Paint& art,int sail);
};
using ClothMemories=std::array<ClothMemory,clothCount>;

// Only a change in mast count needs this record. The index identifies the
// gap on both undo and redo. Keep just the disappearing sails, sharing
// their immutable pixels with any autosave already in progress.
struct SailChange {
    int at=-1;
    std::array<std::shared_ptr<const ClothMemory>,sea::jibIndex> removed{};
    bool empty() const {
        return at==-1 && std::none_of(removed.begin(),removed.end(),[](const auto& p){return bool(p);});
    }
};

struct PaintSession {
    PaintOptions options;
    std::pair<int,int> source{-1,-1};
    Selection selection;
    ClothMemories parked{};
    // Inactive and deleted rows are bound to their artwork by the history
    // archive. The small session record holds just the visible targets.
    LayerMemories layerMemories{};

    std::string encode(const sea::Paint& art,bool flag,int sail) const;
    bool decode(std::string_view bytes,const sea::Paint& art,bool flag,int sail);
};

// Small enough to compare each frame, even with a full-size floating patch.
struct PainterStamp {
    PaintOptions options;
    std::pair<int,int> source{-1,-1};
    Selection::Stamp selection;
    PaintView view;
    uint64_t parkedRevision=0;
    bool operator==(const PainterStamp&) const=default;
};

} // namespace shipyard
