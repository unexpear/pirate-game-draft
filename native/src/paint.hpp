// Artwork moves between the plan, the live ship, the renderer and undo
// history. Keep their snapshots shared until a tool touches the pixels.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace shipyard { struct LayerPlacement; struct LayerRaster; struct LayerBox; }

namespace sea {

constexpr int paintColumns=64;
constexpr int jibIndex=4, maxLayers=12;
constexpr size_t maxPlanSize=100*1024*1024;
// A zero high byte keeps every legacy RGB color opaque. The high byte
// counts transparency, up to 255 for an empty overlay.
constexpr uint32_t clearDye=0xff000000u;
constexpr uint32_t bareCloth=0xf2e6c2;
enum class Stencil { Original, Skull, Sunset, Cross, Compass, Kraken, Wave, Rose, Plain };
enum class PaintStyle { Ink, Wash, Bristle, Pixel };
constexpr int paintScale(PaintStyle style) { return style==PaintStyle::Pixel ? 1 : 8; }

template<int Rows>
struct Painting {
    PaintStyle style=PaintStyle::Ink;
    // An untouched stencil can be recut in another medium. Drawing even
    // one stroke removes that link so changing tools preserves custom art.
    Stencil stencilId=Stencil::Original;
    int scale() const { return paintScale(style); }
    int width() const { return paintColumns*scale(); }
    int height() const { return Rows*scale(); }
    int size() const { return width()*height(); }
    bool painted() const { return storage && int(storage->size())==size(); }
    bool operator==(const Painting& other) const {
        return style==other.style && stencilId==other.stencilId &&
               (storage==other.storage || pixels()==other.pixels());
    }
    const std::vector<uint32_t>& pixels() const {
        static const std::vector<uint32_t> empty;
        return storage ? *storage : empty;
    }
    std::vector<uint32_t>& edit() {
        stencilId=Stencil::Original;
        if (!painted()) storage=std::make_shared<std::vector<uint32_t>>(size(),bareCloth);
        else if (!storage.unique()) storage=std::make_shared<std::vector<uint32_t>>(*storage);
        return *storage;
    }
    void solid(uint32_t rgb) {
        stencilId=Stencil::Original;
        storage=std::make_shared<std::vector<uint32_t>>(size(),rgb);
    }
private:
    std::shared_ptr<std::vector<uint32_t>> storage;
};

// Editor identity follows a row through moves and undo, independently of
// its name, position or pixels. The plan and exported art omit this field.
inline uint64_t nextLayerId() {
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1,std::memory_order_relaxed);
}

template<int Rows>
struct Layer {
    Painting<Rows> image;
    std::string name="Base";
    bool visible=true;
    int opacity=100;
    bool locked=false;
    int group=0; // Local to this cloth. Zero means independent.
    // image is the cloth-sized view. The source survives even when that
    // view contains no visible ink at all.
    std::shared_ptr<const shipyard::LayerPlacement> placement;
    uint64_t editorId=nextLayerId();
    bool operator==(const Layer& other) const;
    void place(const shipyard::LayerRaster& source,const shipyard::LayerBox& box);
    bool updateInk(const Painting<Rows>& before);
};

struct LayerGroup {
    std::string name;
    bool visible=true, locked=false, collapsed=false;
    int parent=0;
    bool operator==(const LayerGroup&) const=default;
};

template<int Rows>
struct LayerStack {
    std::vector<Layer<Rows>> layers{Layer<Rows>{}};
    std::array<LayerGroup,maxLayers+1> groups{};
    int active=0;
    // A temporary selection overrides the group of the active row.
    // Selection alone never dirties the plan.
    uint16_t multi=0;
    // A parent and its only child can select exactly the same pixels.
    // Remember which header was picked for naming, grouping and copying.
    int focusGroup=0;
    uint16_t mask() const;
    int count() const { return std::popcount(mask()); }
    void select(int index,bool toggle=false,bool range=false,bool single=false);
    void selectGroup(int id,bool toggle=false);
    int selectedGroup() const;
    int freeGroup() const;
    uint16_t groupPath(int id) const;
    bool containsGroup(int ancestor,int id) const {
        return !ancestor || (ancestor>0 && ancestor<=maxLayers && (groupPath(id)&(1u<<ancestor)));
    }
    int commonGroup(int a,int b) const;
    uint16_t members(int group) const;
    std::string groupName(int id) const {
        return groups[id].name.empty() ? "Group "+std::to_string(id) : groups[id].name;
    }
    bool groupVisible(int id) const;
    bool groupLocked(int id) const;
    bool visible(int i) const { return layers[i].visible && groupVisible(layers[i].group); }
    bool locked(int i) const { return layers[i].locked || groupLocked(layers[i].group); }
    uint16_t hiddenGroups() const {
        uint16_t hidden=0;
        for (int id=1;id<=maxLayers;++id) if (!groupVisible(id)) hidden|=1u<<id;
        return hidden;
    }
    bool grouped() const;
    bool groupSelection();
    bool ungroupSelection();
    bool hasLocks() const {
        for (int i=0;i<int(layers.size());++i) if (locked(i)) return true;
        return false;
    }
    bool canRegroup() const;
    // The insertion gap is measured in the original bottom-to-top stack.
    bool drop(int from,int gap,int group,bool wholeGroup=false);
    bool dropGroup(int id,int gap,int parent);
    bool canTransform() const;
    Layer<Rows>& selected() { return layers[active]; }
    const Layer<Rows>& selected() const { return layers[active]; }
    Painting<Rows>& current() { return selected().image; }
    const Painting<Rows>& current() const { return selected().image; }
    bool editable() const { return !locked(active) && visible(active) && selected().opacity>0; }
    bool operator==(const LayerStack& other) const { return layers==other.layers && groups==other.groups; }
    const Painting<Rows>& composite() const;
    bool add(bool duplicate=false);
    bool remove();
    bool move(int direction);
    bool mergeDown();
    void clear();
    void setStyle(PaintStyle style);
private:
    int selectedBranch(int layer,uint16_t bits) const;
    bool relocate(int from,int source,int gap,int parent);
    void pruneGroups();
    struct Cache {
        std::vector<Layer<Rows>> source;
        uint16_t hidden=0;
        Painting<Rows> result;
    };
    mutable std::shared_ptr<const Cache> cache;
};

struct Paint {
    std::array<LayerStack<64>,jibIndex+1> sails;
    LayerStack<36> flag;
    Paint() { sails[jibIndex].current().stencilId=Stencil::Plain; }
    bool operator==(const Paint&) const = default;
    void copyToAll(int source,int mastCount);
    void insertSail(int at,int count);
    void removeSail(int at,int count);
    void moveSail(int from,int to);
};

std::string encodePaint(const Paint& paint);
bool decodePaint(std::string_view text,Paint& dest);

} // namespace sea
