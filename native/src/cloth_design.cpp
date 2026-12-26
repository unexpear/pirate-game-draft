#include "cloth_design.hpp"

namespace shipyard {
namespace {
using Cut=ClothDesign::Cut;
constexpr std::string_view cuts="SJF";
// CD1:S:03: identifies a square sail with group 3 as its root. The paint
// record keeps its own version and never includes temporary UI selection.
constexpr std::string_view header="CD1:S:00:";
static_assert(sea::maxLayers<100);

int slot(Cut cut) {return cut==Cut::Jib ? sea::jibIndex : 0;}

template<int Rows>
bool validStack(const sea::LayerStack<Rows>& stack,int root) {
    const int count=int(stack.layers.size());
    if (count<1 || count>sea::maxLayers || stack.active<0 || stack.active>=count ||
        stack.groups[root].parent || stack.members(root)!=(1u<<count)-1) return false;
    // A folder without any descendant layers is stale metadata.
    for (int id=0;id<=sea::maxLayers;++id)
        if (stack.groups[id]!=sea::LayerGroup{} && !stack.members(id)) return false;
    return true;
}

bool valid(const ClothDesign& design) {
    if (size_t(design.cut)>=cuts.size() || design.root<1 || design.root>sea::maxLayers) return false;
    static const sea::Paint blank;
    const auto& paint=design.paint;
    if (design.cut==Cut::Flag)
        return paint.sails==blank.sails && validStack(paint.flag,design.root);
    const int target=slot(design.cut);
    for (int i=0;i<=sea::jibIndex;++i)
        if (i!=target && paint.sails[i]!=blank.sails[i]) return false;
    return paint.flag==blank.flag && validStack(paint.sails[target],design.root);
}

template<int Rows>
int extract(const sea::LayerStack<Rows>& src,sea::LayerStack<Rows>& dst) {
    const int count=int(src.layers.size());
    if (count<1 || count>sea::maxLayers || src.active<0 || src.active>=count) return 0;
    // Check the path before selectedGroup walks up it to match a multi-selection.
    int id=src.selected().group;
    for (int depth=0;id;++depth) {
        if (id<1 || id>sea::maxLayers || depth>=sea::maxLayers) return 0;
        id=src.groups[id].parent;
    }
    const int root=src.selectedGroup();
    if (!root) return 0;
    const auto mask=src.mask();
    if (mask!=src.members(root)) return 0;
    // Copy into a fresh stack so its composite cache cannot retain unrelated
    // layers. Keep every original raster, including ink outside the hems.
    dst.layers.clear();
    uint16_t used=0;
    for (int i=0;i<count;++i) if (mask & (1u<<i)) {
        if (i==src.active) dst.active=int(dst.layers.size());
        dst.layers.push_back(src.layers[i]);
        used|=src.groupPath(src.layers[i].group);
    }
    for (int group=1;group<=sea::maxLayers;++group)
        if ((used & (1u<<group)) && src.containsGroup(root,group)) dst.groups[group]=src.groups[group];
    dst.groups[root].parent=0;
    dst.focusGroup=root;
    return root;
}
} // namespace

bool ClothDesign::capture(const sea::Paint& art,bool flag,int sail) {
    if (!flag && (sail<0 || sail>sea::jibIndex)) return false;
    ClothDesign next;
    next.cut=flag ? Cut::Flag : sail==sea::jibIndex ? Cut::Jib : Cut::Sail;
    next.root=flag ? extract(art.flag,next.paint.flag)
                   : extract(art.sails[sail],next.paint.sails[slot(next.cut)]);
    if (!valid(next)) return false;
    *this=std::move(next);
    return true;
}

std::string ClothDesign::encode() const {
    if (!valid(*this)) return {};
    auto bytes=sea::encodePaint(paint);
    if (bytes.empty()) return {};
    bytes.insert(0,header);
    bytes[4]=cuts[size_t(cut)];
    bytes[6]=char('0'+root/10);
    bytes[7]=char('0'+root%10);
    return bytes;
}

bool ClothDesign::decode(std::string_view bytes) {
    if (bytes.size()<=header.size() || bytes.size()>sea::maxPlanSize+header.size() ||
        !bytes.starts_with("CD1:") || bytes[5]!=':' || bytes[8]!=':' ||
        bytes[6]<'0' || bytes[6]>'9' || bytes[7]<'0' || bytes[7]>'9') return false;
    const auto kind=cuts.find(bytes[4]);
    const int id=(bytes[6]-'0')*10+bytes[7]-'0';
    if (kind==cuts.npos || id<1 || id>sea::maxLayers) return false;
    ClothDesign next;
    next.cut=Cut(kind);
    next.root=id;
    if (!sea::decodePaint(bytes.substr(header.size()),next.paint) || !valid(next)) return false;
    if (next.cut==Cut::Flag) next.paint.flag.focusGroup=id;
    else next.paint.sails[slot(next.cut)].focusGroup=id;
    *this=std::move(next);
    return true;
}

LayerClipboard ClothDesign::clipboard() const {
    LayerClipboard result;
    if (!valid(*this)) return result;
    if (cut==Cut::Flag) result.copy(paint.flag);
    else result.copy(paint.sails[slot(cut)],cut==Cut::Jib);
    return result;
}

} // namespace shipyard
