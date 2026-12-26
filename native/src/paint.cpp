#include "paint.hpp"
#include "layer_raster.hpp"

#include <bit>
#include <limits>

namespace sea {
namespace {
// The first 64 characters are the original ST4 and ST5 RGB alphabet.
// Five base-85 digits hold a full 32-bit pixel, including transparency.
// The period marks a repeated pixel. Colons only occur in version tags.
constexpr std::string_view digits="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_#$%&()*+,/;<=>?@[]^{}";
static_assert(digits.size()==85);
// ST8 uses the visibility digit for three fields. Bits 0 and 1 store
// visibility and lock state. The remaining bits hold a stack-local group.
constexpr int maxLayerFlags=(maxLayers<<2)|3;
static_assert(maxLayerFlags < int(digits.size()));
constexpr std::string_view media="IWBP";
using shipyard::LayerBox;
using shipyard::LayerRaster;

// Cap aggregate source storage independently of file size. A solid region
// can encode millions of pixels in just a few bytes. Cloth-sized previews
// have a separate fixed bound of 72 canvases of at most 512 x 512 each.
struct Budget {
    size_t remaining=64*1024*1024;
    bool claim(size_t count) {
        if (count>remaining) return false;
        remaining-=count;
        return true;
    }
};

bool validBox(const LayerBox& b) {
    return std::abs(b.x)<=65536 && std::abs(b.y)<=65536 && std::abs(b.angle)<=65536 &&
           b.w>=LayerBox::minExtent && b.w<=65536 && b.h>=LayerBox::minExtent && b.h<=65536;
}

bool validCrop(const LayerBox& b) {
    return validBox(b) && b.angle==0 && b.w<=8192 && b.h<=8192 &&
           b.w==std::floor(b.w) && b.h==std::floor(b.h) && int(b.w)*int(b.h)<=4*1024*1024;
}
constexpr auto values=[] {
    std::array<uint8_t,256> table{};
    table.fill(255);
    for (size_t i=0;i<digits.size();++i) table[uint8_t(digits[i])]=uint8_t(i);
    return table;
}();

void writeNumber(std::string& out,uint32_t value,int width) {
    char buffer[5];
    for (int i=width-1;i>=0;--i) {
        buffer[i]=digits[value%85];
        value/=85;
    }
    out.append(buffer,width);
}

bool writeName(std::string& out,std::string_view name) {
    if (name.size()>24) return false;
    out+=digits[name.size()];
    for (unsigned char c:name) {
        if (c<32 || c>126) return false;
        writeNumber(out,c,2);
    }
    return true;
}

// Preserve fractional centres, scales and radians exactly over repeated
// saves, including negative coordinates outside the original canvas.
void writeBox(std::string& out,const LayerBox& box) {
    for (float value:{box.x,box.y,box.w,box.h,box.angle})
        writeNumber(out,std::bit_cast<uint32_t>(value),5);
}

bool writePixels(std::string& out,const std::vector<uint32_t>& pixels,Budget& budget) {
    if (!budget.claim(pixels.size())) return false;
    constexpr size_t maxRun=85*85*85-1;
    for (size_t i=0;i<pixels.size();) {
        if (out.size()>maxPlanSize-9) return false;
        const uint32_t color=pixels[i];
        size_t next=i+1;
        while (next<pixels.size() && next-i<maxRun && pixels[next]==color) ++next;
        if (next-i>1) {
            out+='.';
            writeNumber(out,uint32_t(next-i),3);
        }
        writeNumber(out,color,5);
        i=next;
    }
    return true;
}

template<int Rows>
bool writeImage(std::string& out,const Painting<Rows>& image,Budget& budget) {
    if (!image.painted()) {
        if (!image.pixels().empty() ||
            (image.stencilId!=Stencil::Original && image.stencilId!=Stencil::Plain)) return false;
        out+='-';
        return true;
    }
    out+='+';
    return writePixels(out,image.pixels(),budget);
}

// ST7 keeps one original per placed layer instead of also storing the
// clipped preview. R carries a full source. E carries a tightly packed
// expanded source plus its crop in the reference cloth's coordinates.
bool writePlacement(std::string& out,const shipyard::LayerPlacement& placement,Budget& budget) {
    const auto& source=placement.source;
    if (!validBox(placement.box)) return false;
    return std::visit([&](const auto& image) {
        if (source.width!=image.width() || source.height!=image.height() ||
            size_t(image.style)>=media.size()) return false;
        out+=source.expanded ? 'E' : 'R';
        out+=source.height==source.width ? 'S' : 'F';
        out+=media[size_t(image.style)];
        writeBox(out,placement.box);
        if (!source.expanded) return writeImage(out,image,budget);
        const auto& b=source.bounds;
        if (!validCrop(b) || source.expanded->size()!=size_t(b.w)*size_t(b.h)) return false;
        writeBox(out,b);
        return writePixels(out,*source.expanded,budget);
    },source.original);
}

template<int Rows>
int stackVersion(const LayerStack<Rows>& stack) {
    for (const auto& group:stack.groups) if (group.parent) return 10;
    int version=7;
    for (const auto& layer:stack.layers) {
        if (layer.locked || layer.group) version=8;
        if (layer.group>0 && layer.group<=maxLayers && stack.groups[layer.group]!=LayerGroup{}) return 9;
    }
    return version;
}

// A two-digit ST10 mask records every folder with a descendant layer.
// Bit zero denotes group 1. The zero parent denotes the root.
constexpr int allGroups=(1<<maxLayers)-1;
static_assert(allGroups < 85*85);
constexpr int groupBit(int id) { return 1<<(id-1); }

template<int Rows>
int referencedGroups(const LayerStack<Rows>& stack) {
    int used=0;
    for (const auto& layer:stack.layers) {
        int path=0;
        for (int id=layer.group;id;id=stack.groups[id].parent) {
            if (id<1 || id>maxLayers || (path&groupBit(id))) return -1;
            path|=groupBit(id);
        }
        used|=path;
    }
    return used;
}

// One style per stack guarantees a common resolution for every layer.
// Each layer has a source stencil, flags, opacity, length-prefixed
// name, then either a regular image (ST6 format) or a retained placement.
template<int Rows>
bool writeStack(std::string& out,const LayerStack<Rows>& stack,Budget& budget,int version) {
    const int count=int(stack.layers.size());
    if (count<1 || count>maxLayers || stack.active<0 || stack.active>=count) return false;
    const int used=referencedGroups(stack);
    if (used<0 || (version>=10 && stack.groups[0]!=LayerGroup{})) return false;
    const auto style=stack.layers.front().image.style;
    if (size_t(style)>=media.size()) return false;
    out+=media[size_t(style)];
    out+=digits[count];
    out+=digits[stack.active];
    for (const auto& layer:stack.layers) {
        const auto& image=layer.image;
        const auto id=layer.placement ? std::visit([](const auto& src){return src.stencilId;},
                                                    layer.placement->source.original) : image.stencilId;
        if (image.style!=style || size_t(id)>size_t(Stencil::Plain) ||
            layer.opacity<0 || layer.opacity>100) return false;
        out+=digits[size_t(id)];
        out+=digits[(layer.group<<2) | (layer.locked ? 2 : 0) | (layer.visible ? 1 : 0)];
        writeNumber(out,layer.opacity,2);
        if (!writeName(out,layer.name)) return false;
        if (layer.placement) {
            if (!writePlacement(out,*layer.placement,budget)) return false;
        } else if (!writeImage(out,image,budget)) return false;
    }
    // ST9 follows the unchanged layer records with one entry per used
    // group in ID order. ST10 adds the mask and the group's parent so a
    // folder holding only other folders retains its own name and controls.
    if (version>=10) writeNumber(out,used,2);
    if (version>=9) for (int id=1;id<=maxLayers;++id) {
        const auto& group=stack.groups[id];
        if (!(used&groupBit(id))) {
            if (version>=10 && group!=LayerGroup{}) return false;
            continue;
        }
        if (version>=10) out+=digits[group.parent];
        out+=digits[(group.visible ? 1 : 0) | (group.locked ? 2 : 0) | (group.collapsed ? 4 : 0)];
        if (!writeName(out,group.name)) return false;
    }
    return true;
}

struct Reader {
    std::string_view data;
    int version;
    Budget budget{};
    char take() {
        if (data.empty()) return 0;
        char c=data.front();
        data.remove_prefix(1);
        return c;
    }
    // Return a negative sentinel for incomplete fields, invalid digits,
    // and the unused codes above the highest representable pixel.
    int64_t number(int width=1) {
        int64_t value=0;
        for (int i=0;i<width;++i) {
            const int digit=values[uint8_t(take())];
            if (digit>=85) return -1;
            value=value*85+digit;
        }
        return value<=std::numeric_limits<uint32_t>::max() ? value : -1;
    }
    bool readName(std::string& name) {
        const int length=int(number());
        if (length<0 || length>24) return false;
        name.clear();
        for (int i=0;i<length;++i) {
            const int c=int(number(2));
            if (c<32 || c>126) return false;
            name+=char(c);
        }
        return true;
    }
    bool readBox(LayerBox& box) {
        for (float* value:{&box.x,&box.y,&box.w,&box.h,&box.angle}) {
            const auto bits=number(5);
            if (bits<0) return false;
            *value=std::bit_cast<float>(uint32_t(bits));
        }
        return validBox(box);
    }
    bool readPixels(std::vector<uint32_t>& pixels) {
        for (size_t i=0;i<pixels.size();) {
            int n=1;
            if (data.starts_with('.')) {
                take();
                n=int(number(3));
                if (n<2 || size_t(n)>pixels.size()-i) return false;
            }
            const int64_t color=number(5);
            if (color<0) return false;
            std::fill_n(pixels.begin()+i,n,uint32_t(color));
            i+=n;
        }
        return true;
    }
    template<int Rows>
    bool readImage(Painting<Rows>& image,Stencil id) {
        const char tag=take();
        if (tag=='-') {
            if (id!=Stencil::Original && id!=Stencil::Plain) return false;
        } else if (tag!='+' || !budget.claim(image.size()) || !readPixels(image.edit())) return false;
        image.stencilId=id;
        return true;
    }
    template<int Rows>
    bool readSource(LayerRaster& source,PaintStyle style,Stencil id,bool expanded) {
        Painting<Rows> original;
        original.style=style;
        if (!expanded) {
            if (!readImage(original,id)) return false;
            source.capture(original);
            return source.bounds.w>0 && source.bounds.h>0;
        }
        auto& b=source.bounds;
        if (!readBox(b) || !validCrop(b)) return false;
        const size_t count=size_t(b.w)*size_t(b.h);
        if (!budget.claim(count)) return false;
        auto pixels=std::make_shared<std::vector<uint32_t>>(count);
        if (!readPixels(*pixels)) return false;
        original.stencilId=id;
        source.original=original;
        source.width=original.width();
        source.height=original.height();
        source.expanded=std::move(pixels);
        return true;
    }
    template<int Rows>
    bool readPlacement(Layer<Rows>& layer,Stencil id) {
        const bool expanded=take()=='E';
        const char type=take();
        const auto medium=media.find(take());
        LayerBox box;
        if ((type!='S' && type!='F') || medium==media.npos || !readBox(box)) return false;
        LayerRaster source;
        if (type=='S' ? !readSource<64>(source,PaintStyle(medium),id,expanded)
                      : !readSource<36>(source,PaintStyle(medium),id,expanded)) return false;
        layer.place(source,box);
        return true;
    }
    template<int Rows>
    bool readStack(LayerStack<Rows>& stack) {
        const auto style=media.find(take());
        const int count=int(number()),active=int(number());
        if (style==media.npos || count<1 || count>maxLayers || active<0 || active>=count) return false;
        stack.active=active;
        stack.layers.resize(count);
        for (auto& layer:stack.layers) {
            const int id=int(number()),flags=int(number()),opacity=int(number(2));
            if (id<0 || id>int(Stencil::Plain) || flags<0 || flags>(version>=8 ? maxLayerFlags : 1) ||
                opacity<0 || opacity>100 || !readName(layer.name)) return false;
            layer.visible=(flags&1)!=0;
            layer.locked=(flags&2)!=0;
            layer.group=flags>>2;
            layer.opacity=opacity;
            auto& image=layer.image;
            image.style=PaintStyle(style);
            if (version>=7 && (data.starts_with('R') || data.starts_with('E'))) {
                if (!readPlacement(layer,Stencil(id))) return false;
            } else if (!readImage(image,Stencil(id))) return false;
        }
        if (version<9) return true;
        const int used=version>=10 ? int(number(2)) : referencedGroups(stack);
        if (used<0 || used>allGroups) return false;
        for (int id=1;id<=maxLayers;++id) {
            if (!(used&groupBit(id))) continue;
            auto& group=stack.groups[id];
            if (version>=10) {
                group.parent=int(number());
                if (group.parent<0 || group.parent>maxLayers) return false;
            }
            const int flags=int(number());
            if (flags<0 || flags>7 || !readName(group.name)) return false;
            group.visible=(flags&1)!=0;
            group.locked=(flags&2)!=0;
            group.collapsed=(flags&4)!=0;
        }
        // Parents may come after their children. Check the complete tree
        // for cycles, missing parents and records with no descendant layer.
        return version<10 || referencedGroups(stack)==used;
    }
};

// ST4 stored two bare RGB fields. ST5 prepended the medium and stencil
// to each one. Share the old square canvas until individual sails diverge.
bool readLegacy(std::string_view text,Paint& parsed) {
    const bool pixel=text.find(':')==text.npos;
    auto read=[&](std::string_view token,auto& cloth) {
        auto id=Stencil::Original;
        if (pixel) cloth.style=PaintStyle::Pixel;
        else {
            if (token.size()<4 || token[2]!=':' || token[1]<'0' || token[1]>'0'+int(Stencil::Rose)) return false;
            const size_t index=media.find(token[0]);
            if (index==media.npos) return false;
            cloth.style=PaintStyle(index);
            id=Stencil(token[1]-'0');
            token.remove_prefix(3);
        }
        if (token=="-") return id==Stencil::Original;
        if (token.size()!=size_t(cloth.size())*4) return false;
        auto& rgb=cloth.edit();
        for (auto& color:rgb) {
            uint32_t c=0;
            for (int digit=0;digit<4;++digit) {
                const auto v=values[uint8_t(token[digit])];
                if (v>=64) return false;
                c=(c<<6)|v;
            }
            color=c;
            token.remove_prefix(4);
        }
        cloth.stencilId=id;
        return true;
    };
    const size_t dot=text.find('.');
    if (dot==text.npos || !read(text.substr(0,dot),parsed.sails[0].current()) ||
        !read(text.substr(dot+1),parsed.flag.current())) return false;
    for (int i=1;i<jibIndex;++i) parsed.sails[i].current()=parsed.sails[0].current();
    return true;
}
} // namespace

std::string encodePaint(const Paint& paint) {
    // Emit the oldest layout that preserves every layer and group.
    int version=stackVersion(paint.flag);
    for (const auto& stack:paint.sails) version=std::max(version,stackVersion(stack));
    std::string text=std::to_string(version)+':';
    Budget budget;
    for (const auto& stack:paint.sails) if (!writeStack(text,stack,budget,version)) return {};
    if (!writeStack(text,paint.flag,budget,version) || text.size()>maxPlanSize) return {};
    return text;
}

bool decodePaint(std::string_view text,Paint& dest) {
    if (text.size()>maxPlanSize) return false;
    Paint parsed;
    const auto colon=text.find(':');
    const auto tag=text.substr(0,colon);
    if (colon!=text.npos && (tag=="10" || (tag.size()==1 && tag[0]>='6' && tag[0]<='9'))) {
        Reader reader{text.substr(colon+1),tag=="10" ? 10 : tag[0]-'0'};
        for (auto& stack:parsed.sails) if (!reader.readStack(stack)) return false;
        if (!reader.readStack(parsed.flag) || !reader.data.empty()) return false;
    } else if (!readLegacy(text,parsed)) return false;
    dest=std::move(parsed);
    return true;
}
} // namespace sea
