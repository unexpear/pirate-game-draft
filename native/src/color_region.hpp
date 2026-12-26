// Region matching shared by the wand and bucket. Compare against the original
// seed throughout so a gentle ramp cannot leak beyond the chosen tolerance.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace shipyard {
inline std::vector<uint8_t> colorRegion(const std::vector<uint32_t>& pixels,int width,int height,
                                        int x,int y,int tolerance,bool contiguous,bool jib,
                                        std::span<const uint8_t> allowed={}) {
    if (width<=0 || height<=0 || pixels.size()!=size_t(width)*height) return {};
    std::vector<uint8_t> mask(pixels.size());
    if (x<0 || x>=width || y<0 || y>=height || (jib && x>y)) return mask;
    if (!allowed.empty() && (allowed.size()!=pixels.size() || !allowed[y*width+x])) return mask;
    const auto seed=pixels[y*width+x];
    tolerance=std::clamp(tolerance,0,255);
    auto matches=[&](int index) {
        if (!allowed.empty() && !allowed[index]) return false;
        const auto color=pixels[index];
        if (!tolerance) return color==seed;
        for (int shift=0;shift<32;shift+=8)
            if (std::abs(int(color>>shift&255)-int(seed>>shift&255))>tolerance) return false;
        return true;
    };
    if (!contiguous) {
        for (int row=0;row<height;++row) {
            const int end=jib ? std::min(width,row+1) : width;
            for (int col=0;col<end;++col) mask[row*width+col]=matches(row*width+col);
        }
        return mask;
    }
    std::vector<int> pending;
    auto visit=[&](int col,int row) {
        if (col<0 || row<0 || col>=width || row>=height || (jib && col>row)) return;
        const int i=row*width+col;
        if (mask[i] || !matches(i)) return;
        mask[i]=1;
        pending.push_back(i);
    };
    visit(x,y);
    while (!pending.empty()) {
        const int i=pending.back(),col=i%width,row=i/width;
        pending.pop_back();
        visit(col-1,row);
        visit(col+1,row);
        visit(col,row-1);
        visit(col,row+1);
    }
    return mask;
}
} // namespace shipyard
