#pragma once
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string_view>

namespace shipyard {
inline bool parseHex(std::string_view text,uint32_t& dye) {
    if (text.starts_with('#')) text.remove_prefix(1);
    if (text.size()!=3 && text.size()!=6) return false;
    uint32_t rgb{};
    const auto end=text.data()+text.size();
    const auto result=std::from_chars(text.data(),end,rgb,16);
    if (result.ec!=std::errc{} || result.ptr!=end) return false;
    if (text.size()==3) rgb=(((rgb&0xf00)<<8)|((rgb&0xf0)<<4)|(rgb&15))*17;
    dye=rgb;
    return true;
}

struct DyePicker {
    char hex[16]{};
    uint32_t previous=0;
    bool open=false;
    bool operator==(const DyePicker&) const=default;
    void sync(uint32_t rgb) { std::snprintf(hex,sizeof(hex),"#%06X",unsigned(rgb)); }
    bool panel(uint32_t& ink,float width);
};
}
