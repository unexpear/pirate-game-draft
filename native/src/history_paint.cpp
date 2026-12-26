#include "history_paint.hpp"
#include "layer_raster.hpp"

#include <cstring>
#include <optional>
#include <type_traits>
#include <unordered_map>

namespace shipyard {
namespace {
constexpr std::string_view magic="HPA1";
constexpr std::string_view layerMagic="HPA2";
constexpr size_t maxBytes=256u*1024*1024;
constexpr size_t maxLayerMemory=4u*1024*1024+1024;
constexpr size_t maxFrames=65;
constexpr int slots=(sea::jibIndex+2)*sea::maxLayers;
using Pixels=std::vector<uint32_t>;
using Expanded=std::shared_ptr<const Pixels>;

struct Invalid {};
void require(bool ok) { if (!ok) throw Invalid{}; }

// Read and write the same layout with the same validation. Every integer
// has a fixed byte width and little-endian order. Pixel buffers account
// against a separate 512 MiB limit, including regenerated previews.
struct Stream {
    bool loading;
    std::string_view input;
    std::string output;
    size_t pixelsLeft=128u*1024*1024;
    void claim(size_t count) {
        require(count<=pixelsLeft);
        pixelsLeft-=count;
    }
    void append(const char* p,size_t size) {
        require(size<=maxBytes-output.size());
        output.append(p,size);
    }
    std::string_view take(size_t size) {
        require(size<=input.size());
        const auto data=input.substr(0,size);
        input.remove_prefix(size);
        return data;
    }
    uint32_t number(uint32_t value,unsigned width=1) {
        if (loading) {
            const auto data=take(width);
            value=0;
            for (unsigned i=0;i<width;++i) value|=uint32_t(uint8_t(data[i]))<<(8*i);
        } else {
            require(width==4 || value<(1u<<(8*width)));
            require(width<=maxBytes-output.size());
            for (unsigned i=0;i<width;++i) output+=char((value>>(8*i))&255);
        }
        return value;
    }
    void name(std::string& value) {
        require(value.size()<=24);
        const size_t length=number(uint32_t(value.size()));
        require(length<=24);
        if (loading) value=take(length);
        else append(value.data(),length);
        for (unsigned char c:value) require(c>=32 && c<=126);
    }
    void box(LayerBox& b) {
        for (float* p:{&b.x,&b.y,&b.w,&b.h,&b.angle})
            *p=std::bit_cast<float>(number(std::bit_cast<uint32_t>(*p),4));
        require(std::abs(b.x)<=65536 && std::abs(b.y)<=65536 && std::abs(b.angle)<=65536 &&
                b.w>=LayerBox::minExtent && b.w<=65536 && b.h>=LayerBox::minExtent && b.h<=65536);
    }
};

// Each run stores its length and a two-bit operation. Long unchanged and
// solid regions take one or two words. Busy regions use literal pixels.
enum Run : uint32_t { Keep, Solid, Literal };

void writePixels(Stream& io,const Pixels& pixels,const Pixels* base) {
    auto unchanged=[&](size_t i){return base && pixels[i]==(*base)[i];};
    auto solid=[&](size_t i) {
        return i+2<pixels.size() && pixels[i]==pixels[i+1] && pixels[i]==pixels[i+2];
    };
    for (size_t start=0;start<pixels.size();) {
        size_t end=start+1;
        Run op=Literal;
        if (unchanged(start)) {
            op=Keep;
            while (end<pixels.size() && unchanged(end)) ++end;
        } else if (solid(start)) {
            op=Solid;
            while (end<pixels.size() && pixels[end]==pixels[start]) ++end;
        } else {
            while (end<pixels.size() && !unchanged(end) && !solid(end)) ++end;
        }
        io.number((uint32_t(end-start)<<2)|op,4);
        if (op==Solid) io.number(pixels[start],4);
        if (op==Literal) {
            if constexpr (std::endian::native==std::endian::little)
                io.append(reinterpret_cast<const char*>(pixels.data()+start),(end-start)*4);
            else for (size_t i=start;i<end;++i) io.number(pixels[i],4);
        }
        start=end;
    }
}

void readPixels(Stream& io,Pixels& pixels,const Pixels* base) {
    for (size_t i=0;i<pixels.size();) {
        const uint32_t run=io.number(0,4);
        const size_t count=run>>2;
        require(count && count<=pixels.size()-i);
        auto* dst=pixels.data()+i;
        switch (run&3) {
            case Keep:
                require(base!=nullptr);
                std::copy_n(base->data()+i,count,dst);
                break;
            case Solid:
                std::fill_n(dst,count,io.number(0,4));
                break;
            case Literal:
                if constexpr (std::endian::native==std::endian::little)
                    std::memcpy(dst,io.take(count*4).data(),count*4);
                else for (size_t j=0;j<count;++j) dst[j]=io.number(0,4);
                break;
            default: throw Invalid{};
        }
        i+=count;
    }
}

template<int Rows> const Pixels& pixelsOf(const sea::Painting<Rows>& image) { return image.pixels(); }
const Pixels& pixelsOf(const Expanded& image) { return *image; }

// Array IDs start at one. Only the next consecutive ID defines new data,
// so references can never point forward. Remember earlier definitions
// across all rows, including after layers are moved, copied or deleted.
template<class Image>
struct ImagePool {
    std::unordered_map<const Pixels*,unsigned> ids;
    std::vector<Image> records;
    std::array<unsigned,slots> previous{};

    void transfer(Stream& io,Image& image,size_t count,int slot) {
        const auto next=unsigned(records.size()+1);
        const Pixels* base=nullptr;
        if (const auto prior=previous[slot]) {
            const auto& p=pixelsOf(records[prior-1]);
            if (p.size()==count) base=&p;
        }
        unsigned id=0;
        if (!io.loading) {
            const auto& p=pixelsOf(image);
            require(p.size()==count);
            auto [it,fresh]=ids.emplace(&p,next);
            if (fresh && base && *base==p) it->second=previous[slot];
            id=it->second;
        }
        id=io.number(id,2);
        require(id && id<=next);
        if (id<next) {
            const auto& shared=records[id-1];
            require(pixelsOf(shared).size()==count);
            if (io.loading) image=shared;
        } else {
            io.claim(count);
            if (!io.loading) writePixels(io,pixelsOf(image),base);
            else if constexpr (std::is_same_v<Image,Expanded>) {
                auto pixels=std::make_shared<Pixels>(count);
                readPixels(io,*pixels,base);
                image=std::move(pixels);
            } else readPixels(io,image.edit(),base);
            records.push_back(image);
        }
        previous[slot]=id;
    }
};

template<int Rows>
struct Pool {
    ImagePool<sea::Painting<Rows>> images;
    std::unordered_map<const LayerPlacement*,unsigned> ids;
    std::vector<sea::Layer<Rows>> placements;
};

// A layer keeps its identity when a row moves or a sail changes position.
// Assign local IDs in frame order, starting at one. The first occurrence
// owns the only copy of the outline, lifted pixels and clone sample. This
// also omits memories orphaned by a shortened history or a discarded redo.
struct LayerPool {
    struct Entry {
        uint64_t key;
        int cut;
        unsigned lastFrame;
    };
    const LayerMemories* source;
    LayerMemories restored;
    std::unordered_map<uint64_t,unsigned> ids;
    std::vector<Entry> entries;
    unsigned frame=0;

    explicit LayerPool(const LayerMemories* memories=nullptr):source(memories) {}

    template<int Rows>
    void transfer(Stream& io,sea::Layer<Rows>& layer,int cloth) {
        auto& key=layer.editorId;
        require(key!=0);
        const unsigned next=unsigned(entries.size()+1);
        unsigned id=0;
        if (!io.loading) id=ids.emplace(key,next).first->second;
        id=io.number(id,2);
        require(id && id<=next);
        const int cut=cloth<sea::jibIndex ? 0 : cloth;
        if (id<next) {
            auto& entry=entries[id-1];
            require(entry.cut==cut && entry.lastFrame!=frame);
            entry.lastFrame=frame;
            if (io.loading) key=entry.key;
            return;
        }
        entries.push_back({key,cut,frame});
        const int width=layer.image.width(),height=layer.image.height();
        const bool jib=cloth==sea::jibIndex;
        if (io.loading) {
            const size_t size=io.number(0,4);
            if (!size) return;
            require(size<=maxLayerMemory);
            auto memory=std::make_shared<LayerMemory>();
            require(memory->decode(io.take(size),width,height,jib));
            io.claim(memory->pixelCost());
            require(restored.emplace(key,std::move(memory)).second);
        } else {
            const auto found=source->find(key);
            if (found==source->end()) {
                io.number(0,4);
                return;
            }
            const auto& memory=found->second;
            require(memory!=nullptr);
            io.claim(memory->pixelCost());
            const auto bytes=memory->encode(width,height,jib);
            require(!bytes.empty() && bytes.size()<=maxLayerMemory);
            io.number(uint32_t(bytes.size()),4);
            io.append(bytes.data(),bytes.size());
        }
    }
};

struct Archive {
    Stream io;
    Pool<64> sails;
    Pool<36> flags;
    ImagePool<Expanded> expanded;
    std::optional<LayerPool> layers;

    explicit Archive(const LayerMemories* memories):io{false,{},std::string(memories ? layerMagic : magic)} {
        if (memories) layers.emplace(memories);
    }
    explicit Archive(std::string_view bytes):io{true,bytes.substr(magic.size()),{}} {
        if (bytes.starts_with(layerMagic)) layers.emplace();
    }

    template<int Rows> auto& pool() {
        if constexpr (Rows==64) return sails;
        else return flags;
    }
    sea::PaintStyle medium(sea::PaintStyle value) {
        const auto style=io.number(unsigned(value));
        require(style<=unsigned(sea::PaintStyle::Pixel));
        return sea::PaintStyle(style);
    }
    template<int Rows>
    void image(sea::Painting<Rows>& art,int slot,bool reference=false) {
        const auto style=art.style;
        const auto stencil=io.number(unsigned(art.stencilId));
        require(stencil<=unsigned(sea::Stencil::Plain));
        const auto painted=io.number(art.painted());
        require(painted<=1);
        if (painted) pool<Rows>().images.transfer(io,art,art.size(),slot);
        else require(art.pixels().empty() && (reference || stencil==unsigned(sea::Stencil::Original) ||
                                             stencil==unsigned(sea::Stencil::Plain)));
        // Pixel storage can be shared by different finishes and stencils.
        art.style=style;
        art.stencilId=sea::Stencil(stencil);
    }

    template<int Rows>
    void artwork(sea::Layer<Rows>& layer,int slot) {
        auto& p=pool<Rows>();
        const unsigned next=unsigned(p.placements.size()+1);
        unsigned id=0;
        if (!io.loading && layer.placement)
            id=p.ids.emplace(layer.placement.get(),next).first->second;
        id=io.number(id,2);
        require(id<=next);
        if (!id) return image(layer.image,slot);
        if (id<next) {
            const auto& saved=p.placements[id-1];
            require(layer.image.style==saved.image.style);
            layer.image=saved.image;
            layer.placement=saved.placement;
            return;
        }

        LayerPlacement placed;
        if (!io.loading) placed=*layer.placement;
        auto& source=placed.source;
        io.box(placed.box);
        io.box(source.bounds);
        const auto& crop=source.bounds;
        require(crop.angle==0 && crop.w<=8192 && crop.h<=8192 &&
                crop.w==std::floor(crop.w) && crop.h==std::floor(crop.h) &&
                int(crop.w)*int(crop.h)<=4*1024*1024);
        const auto grown=io.number(source.expanded!=nullptr);
        const auto flag=io.number(unsigned(source.original.index()));
        require(grown<=1 && flag<=1);
        if (io.loading && flag) source.original.emplace<sea::Painting<36>>();
        std::visit([&](auto& original) {
            original.style=medium(original.style);
            image(original,slot,grown!=0);
            if (!io.loading) require(source.width==original.width() && source.height==original.height());
            source.width=original.width();
            source.height=original.height();
        },source.original);
        if (grown) expanded.transfer(io,source.expanded,size_t(crop.w)*size_t(crop.h),slot);
        require(source.sourceView().pixels!=nullptr);
        io.claim(layer.image.size());
        if (io.loading) {
            source.render(layer.image,placed.box);
            layer.placement=std::make_shared<const LayerPlacement>(std::move(placed));
        }
        p.placements.push_back(layer);
    }

    template<int Rows>
    void stack(sea::LayerStack<Rows>& stack,int index) {
        const auto count=io.number(unsigned(stack.layers.size()));
        require(count && count<=sea::maxLayers);
        if (io.loading) stack.layers.resize(count);
        const auto style=medium(stack.layers.front().image.style);
        stack.active=int(io.number(stack.active));
        stack.multi=uint16_t(io.number(stack.multi,2));
        stack.focusGroup=int(io.number(stack.focusGroup));
        require(unsigned(stack.active)<count && stack.focusGroup<=sea::maxLayers);
        require(!stack.multi || (!(stack.multi>>count) && (stack.multi&(1u<<stack.active))));
        require(stack.groups[0]==sea::LayerGroup{});
        for (int id=1;id<=sea::maxLayers;++id) {
            auto& group=stack.groups[id];
            const auto bits=io.number((group.visible?1:0)|(group.locked?2:0)|(group.collapsed?4:0));
            require(bits<8);
            group.visible=bits&1;
            group.locked=bits&2;
            group.collapsed=bits&4;
            group.parent=int(io.number(group.parent));
            require(group.parent<=sea::maxLayers);
            io.name(group.name);
        }
        uint16_t used=0;
        for (unsigned i=0;i<count;++i) {
            auto& layer=stack.layers[i];
            const auto bits=io.number((layer.visible?1:0)|(layer.locked?2:0));
            require(bits<4);
            layer.visible=bits&1;
            layer.locked=bits&2;
            layer.opacity=int(io.number(layer.opacity));
            layer.group=int(io.number(layer.group));
            require(layer.opacity<=100 && layer.group<=sea::maxLayers);
            io.name(layer.name);
            uint16_t path=0;
            for (int id=layer.group;id;id=stack.groups[id].parent) {
                require(!(path&(1u<<id)));
                path|=1u<<id;
            }
            used|=path;
            require(io.loading || layer.image.style==style);
            layer.image.style=style;
            artwork(layer,index*sea::maxLayers+int(i));
            if (layers) layers->transfer(io,layer,index);
        }
        for (int id=1;id<=sea::maxLayers;++id)
            require((used&(1u<<id)) || stack.groups[id]==sea::LayerGroup{});
        if (stack.focusGroup)
            require(stack.containsGroup(stack.focusGroup,stack.selected().group) &&
                    stack.mask()==stack.members(stack.focusGroup));
    }
    void frame(sea::Paint& paint) {
        if (layers) ++layers->frame;
        for (int i=0;i<=sea::jibIndex;++i) stack(paint.sails[i],i);
        stack(paint.flag,sea::jibIndex+1);
    }
};
} // namespace

std::string encodeHistoryPaint(const std::vector<const sea::Paint*>& frames,const LayerMemories* memories) {
    if (frames.empty() || frames.size()>maxFrames) return {};
    try {
        Archive archive(memories);
        archive.io.number(unsigned(frames.size()));
        for (auto* frame:frames) {
            require(frame!=nullptr);
            auto copy=*frame;
            archive.frame(copy);
        }
        return std::move(archive.io.output);
    } catch (const Invalid&) { return {}; }
}

bool decodeHistoryPaint(std::string_view bytes,const std::vector<sea::Paint*>& frames,LayerMemories* memories) {
    if ((!bytes.starts_with(magic) && !bytes.starts_with(layerMagic)) ||
        bytes.size()>maxBytes || frames.empty() || frames.size()>maxFrames)
        return false;
    try {
        Archive archive(bytes);
        require(archive.io.number(0)==frames.size());
        std::vector<sea::Paint> parsed(frames.size());
        for (size_t i=0;i<frames.size();++i) {
            require(frames[i] && std::find(frames.begin(),frames.begin()+i,frames[i])==frames.begin()+i);
            archive.frame(parsed[i]);
        }
        require(archive.io.input.empty());
        for (size_t i=0;i<frames.size();++i) *frames[i]=std::move(parsed[i]);
        if (memories) {
            if (archive.layers) *memories=std::move(archive.layers->restored);
            else memories->clear();
        }
        return true;
    } catch (const Invalid&) { return false; }
}
} // namespace shipyard
