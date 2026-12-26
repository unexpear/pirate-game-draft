#include "paint_session.hpp"
#include <bit>
#include <optional>

namespace shipyard {
namespace {
// A small fixed-size settings record precedes the selection. Use the same
// field order and range checks in both directions. No native struct padding,
// enum representation, cached previews or unused text buffers go on disk.
struct Fields {
    std::string_view input;
    std::string* output;

    bool word(uint32_t& n,uint32_t limit) {
        if (!output) n=0;
        for (unsigned shift=0;shift<32 && (limit>>shift);shift+=8) {
            if (output) output->push_back(char((n>>shift)&255));
            else {
                if (input.empty()) return false;
                n|=uint32_t(uint8_t(input.front()))<<shift;
                input.remove_prefix(1);
            }
        }
        return n<=limit;
    }

    template<class T>
    bool value(T& field,int low,int high) {
        const auto offset=static_cast<int64_t>(field)-low;
        if (output && (offset<0 || offset>high-low)) return false;
        auto n=uint32_t(offset);
        if (!word(n,unsigned(high-low))) return false;
        if (!output) field=static_cast<T>(int(n)+low);
        return true;
    }
    bool toggle(bool& field) {return value(field,0,1);}

    bool view(PaintView& camera) {
        auto& orbit=camera.orbit;
        for (auto* v:{&orbit.yaw,&orbit.elevation,&orbit.zoom,&camera.panX,&camera.panY}) {
            auto bits=std::bit_cast<uint32_t>(*v);
            if (!word(bits,UINT32_MAX)) return false;
            if (!output) *v=std::bit_cast<float>(bits);
        }
        return toggle(orbit.manual) && camera.valid();
    }

    template<size_t N>
    bool text(char (&buffer)[N]) {
        int count=int(std::find(buffer,buffer+N,'\0')-buffer);
        if (!value(count,0,N-1)) return false;
        if (output) output->append(buffer,count);
        else {
            if (input.size()<size_t(count)) return false;
            std::copy_n(input.begin(),count,buffer);
            std::fill(buffer+count,buffer+N,0);
            input.remove_prefix(count);
        }
        return std::all_of(buffer,buffer+count,[](unsigned char c){return c>=32 && c<=126;});
    }

    bool controls(PaintOptions& p) {
        auto& a=p.adjust;
        return value(p.mode,0,int(PaintMode::Text)) && value(p.tool,0,int(Brush::Retouch)) &&
            value(p.priorTool,0,int(Brush::Retouch)) && p.priorTool!=Brush::Pick &&
            value(p.ink,0,0xffffff) && value(p.alternate,0,0xffffff) &&
            value(p.radius,0,7) && value(p.diameter,1,120) &&
            value(p.preset,0,int(std::size(brushTips))-1) && value(p.opacity,1,100) &&
            toggle(p.grid) && toggle(p.mirror) && toggle(p.filled) &&
            value(p.tolerance,0,255) && toggle(p.contiguous) &&
            value(p.shape.kind,0,int(ShapeKind::Arrow)) && value(p.shape.sides,3,12) &&
            value(p.gradient.kind,0,int(GradientKind::Reflected)) && toggle(p.gradient.fade) &&
            value(p.retouchKind,0,int(RetouchKind::Sharpen)) && toggle(p.choosingSource) &&
            (!p.choosingSource || (p.mode==PaintMode::Draw && p.tool==Brush::Retouch &&
                                  p.retouchKind==RetouchKind::Clone)) &&
            text(p.letters.text) && value(p.letters.scale,1,5) &&
            value(p.letters.face,0,int(lettering::Face::Italic)) && value(p.letters.height,16,288) &&
            toggle(p.picker.open) && value(p.picker.previous,0,0xffffff) && text(p.picker.hex) &&
            toggle(p.adjusting) && toggle(p.showOriginal) && !(p.adjusting && p.picker.open) &&
            value(a.hue,-180,180) && value(a.saturation,-100,100) &&
            value(a.brightness,-100,100) && value(a.contrast,-100,100) &&
            toggle(a.grayscale) && toggle(a.invert) &&
            toggle(p.snap) && toggle(p.guides) && toggle(p.showOverhang) && value(p.overhangOpacity,5,85);
    }
};

// A mask and a clone anchor use the active layer's own texel coordinates.
// Check the target before allowing either to affect the restored painting.
struct Target {
    int cloth,layer,width,height;
    bool jib,editable;
    template<int Rows>
    Target(const sea::LayerStack<Rows>& stack,int index)
        : cloth(index),layer(stack.active),width(stack.current().width()),height(stack.current().height()),
          jib(index==sea::jibIndex),editable(stack.count()==1 && stack.editable()) {}

    bool row(Fields& fields) const {
        int index=layer;
        return fields.value(index,0,sea::maxLayers-1) && index==layer;
    }
    bool anchor(Fields& fields,std::pair<int,int>& source) const {
        auto& [x,y]=source;
        return fields.value(x,-1,width-1) && fields.value(y,-1,height-1) &&
               (x<0)==(y<0) && (!jib || x<=y) && (editable || x<0);
    }
    bool transfer(Fields& fields,PaintOptions& options,std::pair<int,int>& source) const {
        int id=cloth;
        return fields.value(id,0,flagIndex) && id==cloth && row(fields) &&
               fields.controls(options) && anchor(fields,source) &&
               (editable || (!options.adjusting && !options.picker.open && !options.choosingSource));
    }
    bool parked(Fields& fields,PaintView& view,std::pair<int,int>& source,int& size) const {
        return row(fields) && fields.view(view) && anchor(fields,source) &&
               fields.value(size,0,4*1024*1024) && size>0;
    }
};

std::optional<Target> target(const sea::Paint& art,int id) {
    if (id<0 || id>flagIndex) return {};
    auto get=[id](const auto& stack)->std::optional<Target> {
        if (stack.layers.size()>sea::maxLayers || stack.active<0 || stack.active>=int(stack.layers.size())) return {};
        return Target(stack,id);
    };
    return id==flagIndex ? get(art.flag) : get(art.sails[id]);
}

// History and inactive cloths use the same record. The clipboard and
// current tool belong to the active session and cannot travel in a record.
bool writeMemory(Fields& stream,const sea::Paint& art,int id,const ClothMemory& memory) {
    const auto slot=target(art,id);
    const auto& area=memory.selection;
    if (!slot || memory.empty() || !area.clipboard.empty() || (area.active() && !slot->editable)) return false;
    auto view=memory.view;
    auto point=memory.source;
    const auto region=area.encodeState(slot->width,slot->height,slot->jib);
    int size=int(region.size());
    if (!stream.value(id,0,flagIndex) || !slot->parked(stream,view,point,size)) return false;
    *stream.output+=region;
    return true;
}

bool readMemory(Fields& stream,const sea::Paint& art,int id,ClothMemory& memory) {
    const auto slot=target(art,id);
    auto& area=memory.selection;
    int size=0;
    if (!slot || !slot->parked(stream,memory.view,memory.source,size) || size_t(size)>stream.input.size() ||
        !area.decodeState(stream.input.substr(0,size),slot->width,slot->height,slot->jib) ||
        !area.clipboard.empty() || (area.active() && !slot->editable) || memory.empty()) return false;
    stream.input.remove_prefix(size);
    return true;
}
} // namespace

std::string ClothMemory::encodeSail(const sea::Paint& art,int sail) const {
    std::string bytes;
    Fields stream{{},&bytes};
    if (sail<0 || sail>=sea::jibIndex || !writeMemory(stream,art,sail,*this)) return {};
    return bytes;
}

bool ClothMemory::decodeSail(std::string_view bytes,const sea::Paint& art,int sail) {
    Fields stream{bytes,nullptr};
    int id=0;
    ClothMemory next;
    if (sail<0 || sail>=sea::jibIndex || !stream.value(id,0,flagIndex) || id!=sail ||
        !readMemory(stream,art,id,next) || !stream.input.empty()) return false;
    *this=std::move(next);
    return true;
}

std::string PaintSession::encode(const sea::Paint& art,bool flag,int sail) const {
    if (sail<0 || sail>sea::jibIndex) return {};
    const auto dest=target(art,flag ? flagIndex : sail);
    if (!dest || !parked[dest->cloth].empty() || (selection.active() && !dest->editable)) return {};
    // PS2 prefixes the original PS1 body with a count and a sparse list
    // of parked cloths. Only the active record owns tools and a clipboard.
    int count=0;
    for (const auto& memory:parked) if (!memory.empty()) ++count;
    std::string bytes=count ? "PS2" : "PS1";
    Fields stream{{},&bytes};
    if (count && !stream.value(count,0,clothCount-1)) return {};
    for (int id=0;id<clothCount;++id)
        if (!parked[id].empty() && !writeMemory(stream,art,id,parked[id])) return {};
    auto controls=options;
    auto anchor=source;
    if (!dest->transfer(stream,controls,anchor)) return {};
    const auto mask=selection.encodeState(dest->width,dest->height,dest->jib);
    if (mask.empty()) return {};
    bytes+=mask;
    return bytes;
}

bool PaintSession::decode(std::string_view bytes,const sea::Paint& art,bool flag,int sail) {
    if (sail<0 || sail>sea::jibIndex) return false;
    const auto dest=target(art,flag ? flagIndex : sail);
    const bool multiple=bytes.starts_with("PS2");
    if (!dest || (!multiple && !bytes.starts_with("PS1"))) return false;
    Fields stream{bytes.substr(3),nullptr};
    PaintSession next;
    int count=0,previous=-1;
    if (multiple && (!stream.value(count,0,clothCount-1) || !count)) return false;
    for (int i=0;i<count;++i) {
        int id=0;
        // Strict slot order rejects duplicates and prevents overwriting
        // either a decoded memory or the current cloth's live state.
        if (!stream.value(id,0,flagIndex) || id<=previous || id==dest->cloth) return false;
        previous=id;
        if (!readMemory(stream,art,id,next.parked[id])) return false;
    }
    if (!dest->transfer(stream,next.options,next.source) ||
        !next.selection.decodeState(stream.input,dest->width,dest->height,dest->jib) ||
        (next.selection.active() && !dest->editable)) return false;
    *this=std::move(next);
    return true;
}

} // namespace shipyard
