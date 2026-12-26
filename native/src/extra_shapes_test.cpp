#include "extra_shapes.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using enum ShapeKind;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    constexpr int w=64,h=36;
    constexpr uint32_t ink=0x124589,clear=sea::clearDye;
    const std::vector<uint32_t> base(w*h,clear);
    auto pixels=base;
    auto at=[&](int x,int y){return pixels[y*w+x];};
    auto draw=[&](ShapeSettings settings,int x0,int y0,int x1,int y1,bool filled=true,bool shift=false) {
        drawShape(pixels,base,w,h,settings,x0,y0,x1,y1,2,ink,filled,false,100,true,shift);
    };
    draw({Rounded},6,4,48,29,false);
    check(at(6,4)==clear && at(48,29)==clear && at(27,4)==ink && at(27,5)==ink &&
          at(27,6)==clear && at(6,15)==ink && at(27,18)==clear,
          "Rounded rectangle keeps its corners open and its outline inside the drag box");
    draw({Rounded},48,29,6,4);
    check(at(6,4)==clear && at(27,18)==ink && at(27,29)==ink && at(27,30)==clear,
          "A reverse drag fills only the rounded interior");
    draw({Triangle},4,3,44,30);
    const auto triangle=pixels;
    check(at(24,3)==ink && at(4,3)==clear && at(24,16)==ink && at(5,30)==ink,
          "Triangle has a centred tip and a flat base");
    draw({Polygon,3},44,30,4,3);
    check(pixels==triangle,"A three-sided polygon matches the triangle");
    draw({Polygon,4},16,2,46,32);
    check(at(31,2)==ink && at(16,17)==ink && at(31,32)==ink && at(46,17)==ink &&
          at(19,6)==clear && at(31,17)==ink,"Four sides make a diamond");
    draw({Star,5},16,2,46,32);
    const auto five=pixels;
    check(at(31,2)==ink && at(31,17)==ink && at(31,32)==clear,
          "The five-point star has a concave notch between the lower tips");
    draw({Star,8},16,2,46,32);
    check(at(31,32)==ink && pixels!=five,"Star tip count changes the silhouette");
    draw({Star,8},16,2,46,32,false);
    check(at(31,17)==clear && at(31,2)==ink,"Star outline surrounds an empty centre");
    draw({Polygon,6},44,10,59,11,true,true);
    const auto snapped=pixels;
    draw({Polygon,6},44,10,59,25,true,true);
    check(snapped==pixels && at(51,17)==ink,"Shift constrains radial shapes to a regular drag");
    draw({Rounded},39,29,63,31,true,true);
    check(at(42,35)==ink && at(46,32)==clear,"A snapped square stops at the short flag hem");

    draw({Arrow},4,17,53,17);
    const auto arrow=pixels;
    check(at(4,17)==ink && at(53,17)==ink && at(36,24)==ink && at(12,24)==clear,
          "Arrow points at the end of the drag");
    draw({Arrow},53,17,4,17);
    check(at(36,24)==clear && at(21,24)==ink,"Dragging backward reverses the arrowhead");
    draw({Arrow},4,17,53,25,true,true);
    check(arrow==pixels,"Shift snaps a shallow arrow to horizontal");
    draw({Arrow},4,3,24,34,true,true);
    const auto diagonal=pixels;
    draw({Arrow},4,3,35,34);
    check(pixels==diagonal,"Shift snaps a sloping arrow to 45 degrees");
    draw({Arrow},4,17,53,17,false);
    check(at(20,17)==clear && at(20,20)==ink,"Arrow outline respects the stroke width");

    bool crisp=true,smooth=true,point=true,mirrored=true;
    for (const auto kind:{Rounded,Triangle,Polygon,Star,Arrow}) {
        draw({kind},9,8,50,29);
        crisp&=std::all_of(pixels.begin(),pixels.end(),[](auto c){return c==ink || c==clear;});
        drawShape(pixels,base,w,h,{kind},9,8,50,29,1,ink,true,false,100,false,false);
        smooth&=std::any_of(pixels.begin(),pixels.end(),[](auto c){
            return c!=ink && c!=clear && (c&0xffffff)==ink;
        });
        draw({kind},63,35,63,35);
        point&=pixels.back()==ink && std::count(pixels.begin(),pixels.end(),ink)==1;
        drawShape(pixels,base,w,h,{kind},0,0,51,32,1,ink,true,true,40,false,false);
        for (int y=0;y<h;++y) for (int x=0;x<w/2;++x)
            mirrored&=at(x,y)==at(w-1-x,y) && (at(x,y)>>24)>=153;
    }
    check(crisp && smooth,"Pixel contours are crisp and continuous media have antialiased edges");
    check(point,"A tap at the hem leaves one texel");
    check(mirrored,"Mirrored edges match and a partially transparent overlap receives a single coat");
    constexpr uint32_t tint=0x80773388;
    auto backing=base;
    backing[17*w+32]=0x44336688;
    drawShape(pixels,backing,w,h,{Star},15,2,46,32,1,tint,true,true,50,false,false);
    check(at(32,17)==overDye(backing[17*w+32],tint,.5f) && at(0,0)==clear,
          "Redrawing starts from the original image and preserves source and destination alpha");
    drawShape(pixels,base,w,h,{Star},15,2,46,32,1,tint,true,true,0,false,false);
    check(pixels==base,"A zero-opacity preview returns to the drag's starting image");
    drawShape(pixels,base,w,h,{Star},-1,0,63,35,1,ink,true,false,100,true,false);
    drawShape(pixels,base,w,h+1,{Star},1,0,63,35,1,ink,true,false,100,true,false);
    check(pixels==base,"Off-cloth coordinates and a mismatched source are ignored safely");
    return failed ? 1 : 0;
}
