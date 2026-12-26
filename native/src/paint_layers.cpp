#include "paint_tools.hpp"
#include "layer_transform.hpp"

namespace shipyard {
bool LayerRaster::operator==(const LayerRaster& other) const {
    if (width!=other.width || height!=other.height || bounds!=other.bounds) return false;
    if (!expanded || !other.expanded) return !expanded && !other.expanded && original==other.original;
    auto style=[](const auto& picture){return picture.style;};
    return std::visit(style,original)==std::visit(style,other.original) &&
           (expanded==other.expanded || *expanded==*other.expanded);
}
} // namespace shipyard

namespace sea {

template<int Rows>
bool Layer<Rows>::operator==(const Layer& other) const {
    // Moving a fully hidden layer still changes the saved plan and history.
    return locked==other.locked && group==other.group && visible==other.visible &&
           opacity==other.opacity && name==other.name && image==other.image &&
           (placement==other.placement || (placement && other.placement && *placement==*other.placement));
}

template<int Rows>
void Layer<Rows>::place(const shipyard::LayerRaster& source,const shipyard::LayerBox& requested) {
    // A thin member can shrink below the saved format's precision when
    // its group is scaled. Render and retain the same box, keeping the
    // centre, rotation and all representable dimensions intact.
    auto box=requested;
    if (box.w>0 && box.h>0) {
        box.w=std::max(box.w,shipyard::LayerBox::minExtent);
        box.h=std::max(box.h,shipyard::LayerBox::minExtent);
    }
    source.render(image,box);
    // The native, untransformed image already holds all the original data.
    const auto* native=std::get_if<Painting<Rows>>(&source.original);
    if (source.bounds.w==0 || (!source.expanded && native && image.style==native->style && box==source.bounds))
        placement.reset();
    else
        placement=std::make_shared<const shipyard::LayerPlacement>(shipyard::LayerPlacement{source,box});
}

template<int Rows>
bool Layer<Rows>::updateInk(const Painting<Rows>& before) {
    if (!placement || image==before) return true;
    // Only a deliberate paint edit changes the backing pixels. Everything
    // beyond the hem stays in its original resolution and coordinate space.
    auto next=*placement;
    if (!next.source.update(before,image,next.box)) {
        image=before;
        return false;
    }
    place(next.source,next.box);
    return true;
}

template struct Layer<36>;
template struct Layer<64>;

namespace {
template<int Rows>
void overlay(Painting<Rows>& dst,const Layer<Rows>& layer) {
    if (!layer.visible || layer.opacity==0) return;
    const auto& src=shipyard::picture(layer.image).pixels();
    auto& pixels=dst.edit();
    const float opacity=layer.opacity/100.f;
    for (size_t i=0;i<pixels.size();++i)
        pixels[i]=shipyard::overDye(pixels[i],src[i],opacity);
}

// Merge in cloth coordinates over the entire union, including ink beyond
// the texture. Tile the two inputs to avoid allocating oversized previews.
template<int Rows>
bool mergeExtended(Layer<Rows>& lower,const Layer<Rows>& upper) {
    shipyard::LayerTransform back,front;
    back.open(lower);
    front.open(upper);
    const int width=lower.image.width(),height=lower.image.height();
    int x0=0,y0=0,x1=width,y1=height;
    for (const auto* edit:{&back,&front}) {
        if (!edit->active()) continue;
        for (int x:{-1,1}) for (int y:{-1,1}) {
            const auto p=edit->point(float(x),float(y));
            x0=std::min(x0,int(std::floor(p.x)));
            y0=std::min(y0,int(std::floor(p.y)));
            x1=std::max(x1,int(std::ceil(p.x)));
            y1=std::max(y1,int(std::ceil(p.y)));
        }
    }
    const int w=x1-x0,h=y1-y0;
    if (w>8192 || h>8192 || w*h>4*1024*1024) return false;
    auto pixels=std::make_shared<std::vector<uint32_t>>(w*h,clearDye);
    auto draw=[&](const shipyard::LayerTransform& edit,float opacity) {
        if (!edit.active() || opacity==0) return;
        Painting<Rows> tile;
        tile.style=lower.image.style;
        for (int y=y0;y<y1;y+=height) for (int x=x0;x<x1;x+=width) {
            auto b=edit.box;
            b.x-=x;
            b.y-=y;
            edit.source.render(tile,b);
            const auto& src=shipyard::picture(tile).pixels();
            for (int j=0;j<std::min(height,y1-y);++j) {
                auto* row=pixels->data()+(y-y0+j)*w+(x-x0);
                for (int i=0;i<std::min(width,x1-x);++i)
                    row[i]=shipyard::overDye(row[i],src[j*width+i],opacity);
            }
        }
    };
    draw(back,lower.opacity/100.f);
    draw(front,upper.opacity/100.f);
    shipyard::LayerRaster raster;
    Painting<Rows> reference;
    reference.style=lower.image.style;
    raster.original=reference;
    raster.width=width;
    raster.height=height;
    raster.bounds={x0+w*.5f,y0+h*.5f,float(w),float(h)};
    raster.expanded=std::move(pixels);
    lower.place(raster,raster.bounds);
    lower.opacity=100;
    return true;
}

template<int Rows>
bool overhang(const Layer<Rows>& layer) {
    if (!layer.placement) return false;
    shipyard::LayerTransform edit;
    edit.box=layer.placement->box;
    return edit.clipped(float(layer.image.width()),float(layer.image.height()),false);
}
}

template<int Rows>
uint16_t LayerStack<Rows>::groupPath(int id) const {
    uint16_t bits=0;
    while (id>0 && id<=maxLayers && !(bits&(1u<<id))) {
        bits|=1u<<id;
        id=groups[id].parent;
    }
    return bits;
}

template<int Rows>
int LayerStack<Rows>::commonGroup(int a,int b) const {
    auto common=groupPath(a)&groupPath(b);
    if (!common) return 0;
    while (!(common&(1u<<a))) a=groups[a].parent;
    return a;
}

template<int Rows>
bool LayerStack<Rows>::groupVisible(int id) const {
    for (auto path=groupPath(id);path;path&=path-1)
        if (!groups[std::countr_zero(path)].visible) return false;
    return true;
}

template<int Rows>
bool LayerStack<Rows>::groupLocked(int id) const {
    for (auto path=groupPath(id);path;path&=path-1)
        if (groups[std::countr_zero(path)].locked) return true;
    return false;
}

template<int Rows>
uint16_t LayerStack<Rows>::mask() const {
    const uint16_t focus=uint16_t(1u<<active);
    if (multi & focus) return multi & ((1u<<layers.size())-1);
    if (focusGroup && containsGroup(focusGroup,selected().group)) return members(focusGroup);
    return selected().group ? members(selected().group) : focus;
}

template<int Rows>
uint16_t LayerStack<Rows>::members(int group) const {
    if (!group) return 0;
    uint16_t bits=0;
    for (int i=0;i<int(layers.size());++i)
        if (containsGroup(group,layers[i].group)) bits|=1u<<i;
    return bits;
}

template<int Rows>
void LayerStack<Rows>::select(int index,bool toggle,bool range,bool single) {
    if (index<0 || index>=int(layers.size())) return;
    const uint16_t bit=1u<<index;
    if (range) {
        // Keep the initial row as anchor for subsequent Shift clicks.
        uint16_t span=0;
        for (int i=std::min(index,active);i<=std::max(index,active);++i) span|=1u<<i;
        multi=toggle ? mask()|span : span;
    } else if (toggle) {
        const uint16_t next=mask()^bit;
        if (!next) return;
        multi=next;
        if (next&bit) active=index;
        else if (index==active) active=std::countr_zero(next);
    } else {
        active=index;
        multi=single ? bit : 0;
    }
    focusGroup=0;
}

template<int Rows>
void LayerStack<Rows>::selectGroup(int id,bool toggle) {
    const auto bits=members(id);
    if (!bits) return;
    if (toggle) {
        const auto current=mask();
        const uint16_t next=(current&bits)==bits ? current&~bits : current|bits;
        if (!next) return;
        multi=next;
        if (next&bits) active=std::bit_width(bits)-1;
        else if (!(next&(1u<<active))) active=std::bit_width(next)-1;
        focusGroup=next==bits ? id : 0;
    } else {
        multi=0;
        focusGroup=id;
        active=std::bit_width(bits)-1;
    }
}

template<int Rows>
int LayerStack<Rows>::selectedGroup() const {
    if (!selected().group) return 0;
    const auto bits=mask();
    if (focusGroup && members(focusGroup)==bits) return focusGroup;
    if (!multi) return selected().group;
    int match=0;
    for (int id=selected().group;id;id=groups[id].parent) {
        if (members(id)==bits) match=id;
    }
    return match;
}

template<int Rows>
bool LayerStack<Rows>::canTransform() const {
    const auto bits=mask();
    for (int i=0;i<int(layers.size());++i)
        if ((bits&(1u<<i)) && !locked(i) && visible(i) && layers[i].opacity) return true;
    return false;
}

template<int Rows>
int LayerStack<Rows>::freeGroup() const {
    for (int id=1;id<=maxLayers;++id) if (!members(id)) return id;
    return 0;
}

template<int Rows>
void LayerStack<Rows>::pruneGroups() {
    // A single remaining member keeps its folder, name and settings.
    for (int id=1;id<=maxLayers;++id) if (!members(id)) groups[id]={};
}

template<int Rows>
bool LayerStack<Rows>::grouped() const {
    return selectedGroup()!=0;
}

template<int Rows>
bool LayerStack<Rows>::canRegroup() const {
    const auto bits=mask();
    for (int i=0;i<int(layers.size());++i)
        if ((bits&(1u<<i)) && groupLocked(layers[i].group)) return false;
    return true;
}

// Treat each fully selected branch as one unit. A partial selection can
// still lift individual layers out of their current folders.
template<int Rows>
int LayerStack<Rows>::selectedBranch(int layer,uint16_t bits) const {
    if (focusGroup && members(focusGroup)==bits) return focusGroup;
    if (!multi) return selected().group;
    int branch=0;
    for (int id=layers[layer].group;id;id=groups[id].parent) {
        if (members(id)&~bits) break;
        branch=id;
    }
    return branch;
}

template<int Rows>
bool LayerStack<Rows>::groupSelection() {
    const int id=freeGroup();
    if (!id || (count()<2 && !grouped()) || !canRegroup()) return false;
    const auto bits=mask();
    std::array<int,maxLayers> branches{};
    int parent=-1;
    for (int i=0;i<int(layers.size());++i) if (bits&(1u<<i)) {
        const int branch=branches[i]=selectedBranch(i,bits);
        const int current=branch ? groups[branch].parent : layers[i].group;
        parent=parent<0 ? current : commonGroup(parent,current);
    }
    groups[id]={};
    groups[id].parent=parent;
    for (int i=0;i<int(layers.size());++i) if (bits&(1u<<i)) {
        if (branches[i]) groups[branches[i]].parent=id;
        else layers[i].group=id;
    }
    multi=0;
    focusGroup=id;
    return true;
}

template<int Rows>
bool LayerStack<Rows>::ungroupSelection() {
    if (!canRegroup()) return false;
    const auto bits=mask();
    uint16_t remove=0;
    for (int i=0;i<int(layers.size());++i) if (bits&(1u<<i)) {
        const int branch=selectedBranch(i,bits);
        const int id=branch ? branch : layers[i].group;
        if (id) remove|=1u<<id;
    }
    if (!remove) return false;
    // Promote direct children only, preserving all lower folders and art.
    auto promote=[&](int& id) {
        while (id && (remove&(1u<<id))) id=groups[id].parent;
    };
    for (auto& layer:layers) promote(layer.group);
    for (auto& group:groups) promote(group.parent);
    multi=focusGroup=0;
    pruneGroups();
    return true;
}

template<int Rows>
const Painting<Rows>& LayerStack<Rows>::composite() const {
    if (layers.size()==1 && visible(0) && layers[0].opacity==100 && !current().painted())
        return shipyard::picture(current());
    // Keep an immutable snapshot. Unchanged pictures in the stack, history
    // and renderer share the same pixel storage until the next edit.
    const auto hidden=hiddenGroups();
    if (cache && cache->hidden==hidden && cache->source==layers) return cache->result;
    auto next=std::make_shared<Cache>();
    next->source=layers;
    next->hidden=hidden;
    next->result.style=current().style;
    next->result.solid(bareCloth);
    for (int i=0;i<int(layers.size());++i) if (visible(i)) overlay(next->result,layers[i]);
    cache=std::move(next);
    return cache->result;
}

template<int Rows>
bool LayerStack<Rows>::add(bool duplicate) {
    if (layers.size()>=maxLayers) return false;
    Layer<Rows> layer;
    if (duplicate) {
        layer=layers[active];
        layer.editorId=nextLayerId();
        layer.group=0;
        layer.name=layer.name.substr(0,19)+" copy";
    } else {
        int number=2;
        do {
            layer.name="Layer "+std::to_string(number++);
        } while (std::any_of(layers.begin(),layers.end(),[&](const auto& other) {
            return other.name==layer.name;
        }));
        layer.image.style=current().style;
        layer.image.solid(clearDye);
    }
    int root=selected().group;
    while (groups[root].parent) root=groups[root].parent;
    const int above=root ? int(std::bit_width(members(root))) : active+1;
    layers.insert(layers.begin()+above,std::move(layer));
    active=above;
    multi=focusGroup=0;
    return true;
}

template<int Rows>
bool LayerStack<Rows>::remove() {
    if (layers.size()==1 || locked(active)) return false;
    layers.erase(layers.begin()+active);
    if (active>0) --active;
    multi=focusGroup=0;
    pruneGroups();
    return true;
}

template<int Rows>
bool LayerStack<Rows>::drop(int from,int gap,int group,bool wholeGroup) {
    if (from<0 || from>=int(layers.size())) return false;
    if (wholeGroup) return dropGroup(layers[from].group,gap,group);
    return relocate(from,0,gap,group);
}

template<int Rows>
bool LayerStack<Rows>::dropGroup(int id,int gap,int parent) {
    const auto bits=members(id);
    if (!bits || containsGroup(id,parent)) return false;
    return relocate(std::countr_zero(bits),id,gap,parent);
}

template<int Rows>
bool LayerStack<Rows>::relocate(int from,int source,int gap,int group) {
    const int count=int(layers.size());
    if (gap<0 || gap>count || group<0 || group>maxLayers) return false;
    if (group && (groupLocked(group) || !members(group))) return false;
    const uint16_t moving=source ? members(source) : uint16_t(1u<<from);
    for (int i=0;i<count;++i) if ((moving&(1u<<i)) && locked(i)) return false;

    // Remove the source before interpreting the destination. This handles
    // both drag directions and collects older non-contiguous group members
    // in their original stacking order when dragging a header.
    std::vector<Layer<Rows>> rest,block;
    rest.reserve(count);
    int insert=0;
    for (int i=0;i<count;++i) {
        if (moving&(1u<<i)) block.push_back(layers[i]);
        else {
            rest.push_back(layers[i]);
            if (i<gap) ++insert;
        }
    }
    const int below=insert ? rest[insert-1].group : 0;
    const int above=insert<int(rest.size()) ? rest[insert].group : 0;
    // A gap inside a subtree is not a destination outside that subtree.
    // When moving the only child of a wrapper, the original gap can
    // remain valid even though there are no other members on either side.
    if (!containsGroup(commonGroup(below,above),group)) return false;
    if (group && !containsGroup(group,below) && !containsGroup(group,above)) {
        if ((members(group)&~moving) || gap<std::countr_zero(moving) || gap>int(std::bit_width(moving))) return false;
    }
    if (!source) block.front().group=group;
    rest.insert(rest.begin()+insert,block.begin(),block.end());
    if (rest==layers && (!source || groups[source].parent==group)) return false;
    if (source) groups[source].parent=group;
    layers=std::move(rest);
    active=insert+int(block.size())-1;
    focusGroup=source;
    multi=source ? 0 : uint16_t(1u<<active);
    if (group) groups[group].collapsed=false;
    pruneGroups();
    return true;
}

template<int Rows>
bool LayerStack<Rows>::move(int direction) {
    const int to=active+direction;
    if (to<0 || to>=int(layers.size()) || to==active || locked(active) || locked(to)) return false;
    int group=layers[to].group;
    const int common=commonGroup(group,selected().group);
    if (group!=common) {
        while (groups[group].parent!=common) group=groups[group].parent;
        const auto bits=members(group);
        return drop(active,direction>0 ? int(std::bit_width(bits)) : std::countr_zero(bits),common);
    }
    return drop(active,to+(direction>0),common);
}

template<int Rows>
bool LayerStack<Rows>::mergeDown() {
    if (!active || locked(active) || locked(active-1) || !visible(active) || !visible(active-1)) return false;
    auto& lower=layers[active-1];
    if (overhang(lower) || overhang(selected())) {
        if (!mergeExtended(lower,selected())) return false;
        lower.editorId=nextLayerId();
        return remove();
    }
    // No backing cloth here. Any clear regions still reveal lower layers.
    Painting<Rows> combined;
    combined.style=current().style;
    combined.solid(clearDye);
    overlay(combined,lower);
    overlay(combined,layers[active]);
    lower.image=std::move(combined);
    lower.placement.reset();
    lower.opacity=100;
    // A merge creates new artwork. Both original layers and any lifted
    // pixels still belong to the pre-merge history frame.
    lower.editorId=nextLayerId();
    return remove();
}

template<int Rows>
void LayerStack<Rows>::clear() {
    if (locked(active)) return;
    selected().placement.reset();
    current().solid(clearDye);
}

template<int Rows>
void LayerStack<Rows>::setStyle(PaintStyle style) {
    if (hasLocks()) return;
    for (auto& layer:layers) {
        if (layer.image.style==style) continue;
        if (layer.image.scale()!=paintScale(style)) layer.editorId=nextLayerId();
        if (!layer.placement) {
            shipyard::changeStyle(layer.image,style);
            continue;
        }
        const auto& placement=*layer.placement;
        const float factor=float(paintScale(style))/layer.image.scale();
        auto b=placement.box;
        b.x*=factor;
        b.y*=factor;
        b.w*=factor;
        b.h*=factor;
        layer.image.style=style;
        layer.place(placement.source,b);
    }
}

template struct LayerStack<36>;
template struct LayerStack<64>;

void Paint::copyToAll(int source,int mastCount) {
    if (mastCount<1 || mastCount>jibIndex) return;
    if (source!=jibIndex && (source<0 || source>=mastCount)) return;
    for (int i=0;i<=jibIndex;++i)
        if (i!=source && (i<mastCount || i==jibIndex) && !sails[i].hasLocks()) {
            sails[i]=sails[source];
            for (auto& layer:sails[i].layers) layer.editorId=nextLayerId();
            sails[i].multi=sails[i].focusGroup=0;
        }
}

void Paint::insertSail(int at,int count) {
    if (at<0 || at>count || count>=jibIndex) return;
    for (int i=count;i>at;--i) sails[i]=std::move(sails[i-1]);
    sails[at]={};
}

void Paint::removeSail(int at,int count) {
    if (at<0 || at>=count || count>jibIndex) return;
    for (int i=at;i<count-1;++i) sails[i]=std::move(sails[i+1]);
    sails[count-1]={};
}

void Paint::moveSail(int from,int to) {
    if (std::min(from,to)<0 || std::max(from,to)>=jibIndex) return;
    const int step=from<to ? 1 : -1;
    while (from!=to) {
        std::swap(sails[from],sails[from+step]);
        from+=step;
    }
}

} // namespace sea
