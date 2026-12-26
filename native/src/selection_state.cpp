#include "selection.hpp"

namespace shipyard {
namespace {
constexpr std::string_view signature="SEL1";
constexpr int inkScale=sea::paintScale(sea::PaintStyle::Ink);
constexpr int maxSide=sea::paintColumns*inkScale;
// At most three full RGBA images, three packed masks and run headers.
constexpr size_t maxBytes=4*1024*1024;

bool validCloth(int columns,int rows,bool jib) {
    for (int scale:{1,inkScale})
        if (columns==sea::paintColumns*scale && (rows==columns || (!jib && rows==36*scale)))
            return true;
    return false;
}

bool validMask(const std::vector<uint8_t>& mask,int count) {
    if (mask.empty()) return true; // Solid rectangle.
    if (mask.size()!=size_t(count)) return false;
    int selected=0;
    for (auto bit:mask) {
        if (bit>1) return false;
        selected+=bit;
    }
    return selected>0 && selected<count;
}

bool validPatch(const Selection::Patch& patch,int limit) {
    if (patch.empty()) return !patch.w && !patch.h && patch.mask.empty();
    if (patch.w<=0 || patch.h<=0 || patch.w>limit || patch.h>limit) return false;
    const int count=patch.w*patch.h;
    if (patch.pixels.size()!=size_t(count) || !validMask(patch.mask,count)) return false;
    if (!patch.mask.empty()) for (int i=0;i<count;++i)
        if (!patch.mask[i] && patch.pixels[i]!=sea::clearDye) return false;
    return true;
}

struct Writer {
    std::string bytes{signature};
    void put(uint32_t value,int width=1) {
        for (int i=0;i<width;++i) bytes+=char((value>>(8*i))&255);
    }
    void mask(const std::vector<uint8_t>& bits) {
        put(!bits.empty());
        for (size_t i=0;i<bits.size();i+=8) {
            unsigned pack=0;
            for (size_t j=0;j<8 && i+j<bits.size();++j) pack|=bits[i+j]<<j;
            put(pack);
        }
    }
    // Each little-endian 16-bit header contains a repeat flag and a
    // positive length. Raw runs keep detailed art close to its RGBA size.
    void pixels(const std::vector<uint32_t>& data) {
        auto solid=[&](size_t i) {
            return i+2<data.size() && data[i]==data[i+1] && data[i]==data[i+2];
        };
        for (size_t i=0;i<data.size();) {
            const bool repeat=solid(i);
            const size_t limit=std::min(data.size(),i+32767);
            size_t end=i+1;
            while (end<limit && (repeat ? data[end]==data[i] : !solid(end))) ++end;
            put(uint32_t(end-i)|(repeat ? 0x8000 : 0),2);
            if (repeat) put(data[i],4);
            else for (size_t j=i;j<end;++j) put(data[j],4);
            i=end;
        }
    }
    void patch(const Selection::Patch& p) {
        put(p.w,2);
        put(p.h,2);
        mask(p.mask);
        pixels(p.pixels);
    }
};

struct Reader {
    std::string_view bytes;
    bool ok=true;
    uint32_t get(size_t width=1) {
        if (bytes.size()<width) {ok=false; return 0;}
        uint32_t n=0;
        for (size_t i=0;i<width;++i) n|=uint32_t(uint8_t(bytes[i]))<<(8*i);
        bytes.remove_prefix(width);
        return n;
    }
    bool mask(std::vector<uint8_t>& bits,size_t count) {
        const auto present=get();
        if (!present) return ok;
        if (present!=1 || !count || bytes.size()<(count+7)/8) return false;
        bits.resize(count);
        for (size_t i=0;i<count;i+=8) {
            auto pack=get();
            for (size_t j=0;j<8 && i+j<count;++j,pack>>=1) bits[i+j]=pack&1;
            if (pack) return false; // Nonzero padding.
        }
        return true;
    }
    bool pixels(std::vector<uint32_t>& data,size_t count) {
        while (data.size()<count) {
            const auto run=get(2);
            const size_t n=run&0x7fff;
            const bool repeat=run&0x8000;
            if (!n || n>count-data.size() || bytes.size()<(repeat ? 4 : n*4)) return false;
            if (repeat) data.insert(data.end(),n,get(4));
            else for (size_t i=0;i<n;++i) data.push_back(get(4));
        }
        return ok;
    }
    bool patch(Selection::Patch& p,int limit) {
        p.w=int(get(2));
        p.h=int(get(2));
        if (!ok || p.w>limit || p.h>limit || (!p.w)!=(!p.h)) return false;
        return mask(p.mask,p.w*p.h) && pixels(p.pixels,p.w*p.h);
    }
};
} // namespace

bool Selection::validState(int columns,int rows,bool jib) const {
    if (!validCloth(columns,rows,jib) || shape<SelectionShape::Rectangle || shape>SelectionShape::Wand ||
        tolerance<0 || tolerance>255 || (clipboardScale!=1 && clipboardScale!=inkScale) ||
        !validPatch(clipboard,sea::paintColumns*clipboardScale) || !validPatch(floating,maxSide)) return false;
    if (!active()) return !w && !h && bits.empty() && floating.empty() && background.empty();
    if (x<0 || y<0 || w>columns || h>rows || x>columns-w || y>rows-h ||
        !validMask(bits,w*h) || background.size()!=(floating.empty() ? 0u : size_t(columns*rows))) return false;

    // A lifted or pasted patch retains the original resolution. Its current
    // projection must match the editable outline, even when shrunk to 1 px.
    for (int j=0;j<h;++j) for (int i=0;i<w;++i) {
        const bool selected=contains(x+i,y+j);
        if (selected && jib && x+i>y+j) return false;
        if (floating.empty()) continue;
        bool inside=floating.mask.empty();
        if (!inside) sample(i,j,false,&inside);
        if (inside!=selected) return false;
    }
    return true;
}

std::string Selection::encodeState(int columns,int rows,bool jib) const {
    if (!validState(columns,rows,jib)) return {};
    Writer out;
    out.put(columns,2);
    out.put(rows,2);
    out.put(jib | (contiguous<<1) | (transparent<<2));
    out.put(uint32_t(shape));
    out.put(tolerance);
    out.put(clipboardScale);
    out.put(active()?x:0,2);
    out.put(active()?y:0,2);
    out.put(w,2);
    out.put(h,2);
    out.mask(bits);
    out.patch(clipboard);
    out.patch(floating);
    out.pixels(background);
    if (out.bytes.size()>maxBytes) return {};
    return std::move(out.bytes);
}

bool Selection::decodeState(std::string_view bytes,int columns,int rows,bool jib) {
    if (!validCloth(columns,rows,jib) || bytes.size()>maxBytes || !bytes.starts_with(signature)) return false;
    Reader in{bytes.substr(signature.size())};
    if (in.get(2)!=unsigned(columns) || in.get(2)!=unsigned(rows)) return false;
    const auto flags=in.get();
    if (flags>7 || bool(flags&1)!=jib) return false;
    Selection next;
    next.triangular=jib;
    next.contiguous=flags&2;
    next.transparent=flags&4;
    next.shape=SelectionShape(in.get());
    next.tolerance=int(in.get());
    next.clipboardScale=int(in.get());
    next.x=int(in.get(2));
    next.y=int(in.get(2));
    next.w=int(in.get(2));
    next.h=int(in.get(2));
    if (!in.ok || next.shape>SelectionShape::Wand || (next.clipboardScale!=1 && next.clipboardScale!=inkScale) ||
        next.w>columns || next.h>rows || next.x>columns-next.w || next.y>rows-next.h ||
        (!next.active() && (next.x || next.y || next.w || next.h)) ||
        !in.mask(next.bits,next.w*next.h) || !in.patch(next.clipboard,sea::paintColumns*next.clipboardScale) ||
        !in.patch(next.floating,maxSide) || (!next.floating.empty() && !in.pixels(next.background,columns*rows)) ||
        !in.bytes.empty() || !next.validState(columns,rows,jib)) return false;
    // Keep mouse tracking released. Subsequent gestures start from the
    // restored outline, with fresh generations for the editor's caches.
    next.revision=revision+1;
    next.clipboardRevision=clipboardRevision+1;
    *this=std::move(next);
    return true;
}
} // namespace shipyard
