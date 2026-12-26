#include "retouch.hpp"
#include "paint.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using enum RetouchKind;
    int failed=0;
    auto check=[&](bool ok,const char* message) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",message);
        if (!ok) ++failed;
    };
    constexpr int w=64,h=36;
    constexpr uint32_t red=0xff0000,blue=0x0000ff,white=0xffffff;
    std::vector<uint32_t> pixels(w*h);
    for (int i=0;i<w*h;++i) pixels[i]=uint32_t(i);
    RetouchStroke stroke;
    const auto original=pixels;
    check(!stroke.hasSource() && !stroke.begin(pixels,w,h,Clone,5,5,3,100,true,false) &&
          !stroke.drag(pixels,7,7) && pixels==original,"Clone requires a source before the first stroke");
    stroke.setSource(2,1);
    stroke.begin(pixels,w,h,Clone,3,1,1,100,true,false);
    stroke.drag(pixels,55,1);
    bool exact=stroke.sourceX()==54 && stroke.sourceY()==1;
    for (int x=3;x<=55;++x) exact&=pixels[w+x]==original[w+x-1];
    check(exact,"An overlapping clone stroke reads the frozen source and follows its original offset");
    stroke.drag(pixels,63,1);
    stroke.drag(pixels,0,1);
    check(stroke.sourceX()==-1 && pixels[w]==original[w] && pixels[2*w-1]==original[2*w-2],
          "Moving the source past the left hem skips missing pixels instead of wrapping to another row");
    stroke.end();
    check(stroke.sourceX()==2 && stroke.sourceY()==1 && !stroke.drag(pixels,20,20),
          "Releasing the stroke returns the marker to the chosen source");
    stroke.reset();
    check(!stroke.hasSource() && !stroke.begin(pixels,w,h,Clone,20,20,1,100,true,false),
          "Changing layers can discard the clone anchor");

    pixels=original;
    stroke.setSource(11,4);
    stroke.begin(pixels,w,h,Clone,18,7,5,100,true,true);
    check(pixels[7*w+17]==original[4*w+10] && pixels[7*w+46]==original[4*w+10] &&
          pixels[7*w+15]==original[7*w+15],"Mirroring clones a reversed copy at the opposite hem");
    pixels.assign(w*h,0);
    pixels[0]=white;
    stroke.setSource(0,0);
    stroke.begin(pixels,w,h,Clone,9,5,1,50,true,false);
    stroke.drag(pixels,10,5);
    stroke.drag(pixels,9,5);
    check(pixels[5*w+9]==0x808080,"A retraced clone stroke respects the original opacity");
    pixels.assign(w*h,sea::clearDye);
    pixels[1]=0x7fff0000;
    pixels[7]=blue;
    stroke.setSource(1,0);
    stroke.begin(pixels,w,h,Clone,6,0,1,100,true,false);
    stroke.drag(pixels,7,0);
    check(pixels[6]==0x7fff0000 && pixels[7]==blue,"Translucent clone edges stay red and clear samples leave paint alone");

    pixels.assign(w*h,sea::clearDye);
    pixels[4*w+4]=red;
    stroke.begin(pixels,w,h,Blur,4,4,5,100,true,false);
    check(pixels[4*w+4]==0xdbff0000 && pixels[4*w+5]==0xe7ff0000 && pixels[4*w+7]==sea::clearDye,
          "Blur softens alpha without tinting the pigment at an empty edge");
    pixels.assign(w*h,0);
    pixels[0]=white;
    stroke.begin(pixels,w,h,Blur,0,0,1,100,true,false);
    check(pixels[0]==0x4c4c4c && pixels[1]==0,"A hem clips the filter and renormalizes its remaining samples");
    pixels.assign(w*h,0x7f252525);
    pixels[4*w+4]=0x7f8a8a8a;
    stroke.begin(pixels,w,h,Sharpen,4,4,3,100,true,false);
    check((pixels[4*w+4]>>24)==127 && (pixels[4*w+4]&255)>138 && (pixels[4*w+5]&255)<37,
          "Sharpen boosts local contrast without thickening translucent paint");
    pixels.assign(w*h,0);
    pixels[4*w+4]=white;
    pixels[4*w+w-5]=red;
    stroke.begin(pixels,w,h,Blur,4,4,1,100,true,true);
    check(pixels[4*w+4]==0x242424 && pixels[4*w+w-5]==0x240000,
          "A mirrored blur filters each half independently");
    pixels.assign(w*h,0);
    pixels[4*w+4]=white;
    stroke.begin(pixels,w,h,Blur,4,4,3,100,false,false);
    check(pixels[5*w+5]!=0 && pixels[6*w+4]==0,"The smooth nib feathers the brush edge");
    pixels.assign(w*h,0);
    pixels[4*w+4]=white;
    stroke.begin(pixels,w,h,Blur,4,4,3,100,true,false);
    check(!pixels[5*w+5] && pixels[5*w+4],"The Pixel nib uses a crisp stepped footprint");

    pixels.assign(w*h,blue);
    pixels[6*w+3]=red;
    const auto start=pixels;
    check(!stroke.begin(pixels,w,h,Smudge,3,6,1,100,true,false) && pixels==start,
          "A stationary smudge leaves the artwork unchanged");
    stroke.drag(pixels,23,6);
    const auto fast=pixels;
    pixels=start;
    stroke.begin(pixels,w,h,Smudge,3,6,1,100,true,false);
    for (int x=4;x<=23;++x) stroke.drag(pixels,x,6);
    check(pixels==fast && (pixels[6*w+4]>>16)>(pixels[6*w+23]>>16) && pixels[6*w+23]!=blue,
          "A quick smudge and a slow smudge pull the same gradually mixing trail");
    const auto prior=pixels;
    stroke.drag(pixels,42,5,true);
    check(pixels==prior,"Reentering the cloth after a gap restarts pickup without a long streak");
    pixels.assign(w*h,sea::clearDye);
    pixels[8*w+7]=red;
    pixels[8*w+w-8]=blue;
    stroke.begin(pixels,w,h,Smudge,7,8,1,100,true,true);
    stroke.drag(pixels,8,8);
    check((pixels[8*w+8]&white)==red && (pixels[8*w+w-9]&white)==blue &&
          (pixels[8*w+8]>>24)>0 && (pixels[8*w+8]>>24)<255,
          "Mirrored smudges move pigment and coverage in opposing directions");

    constexpr int n=512;
    pixels.resize(n*n);
    for (int i=0;i<n*n;++i) pixels[i]=uint32_t(i)*2654435761u;
    const auto dense=pixels;
    stroke.begin(pixels,n,n,Smudge,101,123,120,82,false,true);
    stroke.drag(pixels,163,123);
    const auto oneEvent=pixels;
    pixels=dense;
    stroke.begin(pixels,n,n,Smudge,101,123,120,82,false,true);
    for (int x=102;x<=163;++x) stroke.drag(pixels,x,123);
    stroke.end();
    check(pixels!=dense && pixels==oneEvent,
          "Large mirrored smudges keep the last partial dab and pick up at a consistent spacing");
    pixels.assign(n*n,blue);
    for (int y=0;y<n;++y) std::fill_n(pixels.begin()+y*n,y+1,red);
    const auto jib=pixels;
    stroke.begin(pixels,n,n,Blur,0,0,12,100,false,false,true);
    stroke.drag(pixels,n-1,n-1);
    check(pixels==jib,"The diagonal jib edge excludes hidden dye from filter samples and brush output");
    stroke.setSource(10,3);
    check(!stroke.begin(pixels,n,n,Clone,5,6,5,100,false,false,true) &&
          !stroke.begin(pixels,n,n,Blur,-1,0,5,100,false,false) &&
          !stroke.begin(pixels,n,n,Blur,1,3,5,0,false,false) &&
          !stroke.begin(pixels,n,n-1,Blur,1,1,5,100,false,true) &&
          !stroke.drag(pixels,13,12) && pixels==jib,
          "Invalid input, a hidden source and a resized layer cannot leave stray marks");
    return failed ? 1 : 0;
}
