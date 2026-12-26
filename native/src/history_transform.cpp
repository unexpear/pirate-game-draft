#include "history_transform.hpp"
#include <bit>
#include <charconv>

namespace shipyard {
namespace {
// Fixed-width hexadecimal floats preserve exact handle positions and keep
// this a single whitespace-free token in a history record.
constexpr std::string_view hex="0123456789abcdef";
static_assert(sea::maxLayers<hex.size());
constexpr size_t boxSize=5*8,baseSize=4+2*boxSize,memberSize=1+boxSize;
constexpr float maxExtent=65536.f;

void append(std::string& out,const LayerBox& box) {
    for (float value:{box.x,box.y,box.w,box.h,box.angle}) {
        const auto bits=std::bit_cast<uint32_t>(value);
        for (int shift=28;shift>=0;shift-=4) out+=hex[(bits>>shift)&15];
    }
}

bool readBox(std::string_view& bytes,LayerBox& box) {
    if (bytes.size()<boxSize) return false;
    for (float* value:{&box.x,&box.y,&box.w,&box.h,&box.angle}) {
        uint32_t bits;
        const auto result=std::from_chars(bytes.data(),bytes.data()+8,bits,16);
        if (result.ec!=std::errc{} || result.ptr!=bytes.data()+8) return false;
        *value=std::bit_cast<float>(bits);
        bytes.remove_prefix(8);
    }
    return true;
}

bool validBox(const LayerBox& box,float limit,float minimum) {
    return std::abs(box.x)<=limit && std::abs(box.y)<=limit && std::abs(box.angle)<=maxExtent &&
           box.w>=minimum && box.w<=limit && box.h>=minimum && box.h<=limit;
}

bool validControls(const LayerTransform& edit) {
    // The union of widely separated rotated layers may exceed the limit
    // for an individual placement. The original members remain bounded.
    const float limit=edit.together() ? 4*maxExtent : maxExtent;
    if (!validBox(edit.initial,limit,LayerBox::minExtent) ||
        !validBox(edit.box,limit,LayerBox::minExtent/limit)) return false;
    if (!edit.together()) return true;
    LayerBounds bounds;
    int previous=-1;
    for (const auto& member:edit.members) {
        if (member.index<=previous || member.index>=sea::maxLayers ||
            !validBox(member.original,maxExtent,LayerBox::minExtent)) return false;
        bounds.include(member.original);
        previous=member.index;
    }
    return edit.initial==(edit.members.size()==1 ? edit.members.front().original : bounds.box());
}

template<int Rows>
bool restore(LayerTransform& edit,const sea::LayerStack<Rows>& stack) {
    const int count=int(stack.layers.size());
    if (count<1 || count>sea::maxLayers || stack.active<0 || stack.active>=count) return false;
    const auto bits=stack.mask();
    if ((std::popcount(bits)>1)!=edit.together()) return false;
    // openSelection requires a visible layer to *start* an edit. A frame
    // saved mid-edit may have every eye off, so reopen members individually.
    size_t index=0;
    for (int i=0;i<count;++i) {
        if (!(bits&(1u<<i)) || stack.locked(i)) continue;
        LayerTransform current;
        current.open(stack.layers[i]);
        if (!current.active()) continue;
        LayerBox expected=edit.box;
        if (edit.together()) {
            if (index>=edit.members.size() || edit.members[index].index!=i) return false;
            auto& member=edit.members[index++];
            member.source=std::move(current.source);
            expected=edit.memberBox(member);
        } else edit.source=std::move(current.source);
        // Layer::place rounds very small dimensions up before rasterizing.
        // Preserve the actual controls while comparing with that stored view.
        expected.w=std::max(expected.w,LayerBox::minExtent);
        expected.h=std::max(expected.h,LayerBox::minExtent);
        if (expected!=current.box) return false;
    }
    return edit.together() ? index==edit.members.size() : edit.source.width>0;
}
} // namespace

std::string encodeHistoryTransform(const LayerTransform& edit) {
    if (!edit.active()) return "-";
    if (edit.members.size()>sea::maxLayers || !validControls(edit)) return {};
    std::string bytes="T1";
    bytes+=edit.locked ? '1' : '0';
    bytes+=hex[edit.members.size()];
    append(bytes,edit.initial);
    append(bytes,edit.box);
    for (const auto& member:edit.members) {
        bytes+=hex[member.index];
        append(bytes,member.original);
    }
    return bytes;
}

bool decodeHistoryTransform(std::string_view bytes,const sea::Paint& paint,bool flag,int sail,
                            LayerTransform& edit) {
    if (bytes=="-") {
        edit={};
        return true;
    }
    if ((!flag && (sail<0 || sail>sea::jibIndex)) || bytes.size()<baseSize ||
        !bytes.starts_with("T1") || (bytes[2]!='0' && bytes[2]!='1')) return false;
    const auto count=hex.find(bytes[3]);
    if (count>sea::maxLayers || bytes.size()!=baseSize+count*memberSize) return false;
    LayerTransform next;
    next.locked=bytes[2]=='1';
    bytes.remove_prefix(4);
    if (!readBox(bytes,next.initial) || !readBox(bytes,next.box)) return false;
    next.members.resize(count);
    for (auto& member:next.members) {
        const auto index=hex.find(bytes.front());
        if (index>=sea::maxLayers) return false;
        member.index=int(index);
        bytes.remove_prefix(1);
        if (!readBox(bytes,member.original)) return false;
    }
    if (!validControls(next) || !(flag ? restore(next,paint.flag) : restore(next,paint.sails[sail]))) return false;
    // No press, grip or drag state survives a restore.
    edit=std::move(next);
    return true;
}

} // namespace shipyard
