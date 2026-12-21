// Headless checks for the same CPU rasterizer used by a live layer drag.
#include "layer_raster.hpp"

#include <cstdio>
#include <limits>
#include <numbers>

int main() {
    using namespace sea;
    using namespace shipyard;
    int failures=0;
    auto check=[&](bool ok,const char* name) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",name);
        if (!ok) ++failures;
    };
    constexpr uint32_t red=0xff0000,green=0x00ff00,blue=0x0000ff;
    constexpr float turn=std::numbers::pi_v<float>/2;
    Painting<64> source,restored;
    Painting<36> flag;
    LayerRaster raster;
    auto pixel=[&](int x,int y){return flag.pixels()[y*flag.width()+x];};
    auto empty=[&](){
        return std::all_of(flag.pixels().begin(),flag.pixels().end(),[](auto c){return c==clearDye;});
    };

    source.stencilId=Stencil::Plain;
    raster.capture(source);
    raster.render(restored,raster.bounds);
    check(raster.bounds==LayerBox{256,256,512,512} && restored==source && !restored.painted(),
          "Identity restores the exact unpainted jib and its full canvas bounds");
    raster.render(flag,{10,10,8,8});
    check(pixel(9,9)==bareCloth && pixel(4,4)==clearDye,"Unpainted cloth uses the visible picture on transfer");

    source.solid(clearDye);
    auto& art=source.edit();
    art[20*512+10]=red;
    art[20*512+11]=green;
    art[21*512+10]=blue;
    art[21*512+11]=0xffff0000; // Invisible red must not bleed into blue.
    source.stencilId=Stencil::Wave;
    raster.capture(source);
    const auto snapshot=source;
    source.edit()[20*512+10]=0;
    raster.render(restored,raster.bounds);
    check(raster.width==512 && raster.height==512 && raster.bounds==LayerBox{11,21,2,2} &&
          restored==snapshot && restored.pixels().data()==snapshot.pixels().data(),
          "Tight bounds ignore hidden RGB and the original shared stencil survives later edits");

    raster.render(flag,{0,1,2,2});
    check(pixel(0,0)==green && pixel(1,0)==clearDye && pixel(511,0)==clearDye,
          "Whole-texel moves clip rows at the canvas edge without wrapping");
    raster.render(flag,{51,61,2,2,turn});
    check(pixel(50,60)==blue && pixel(51,60)==red && pixel(50,61)==clearDye &&
          pixel(51,61)==green && pixel(10,20)==clearDye,
          "A clockwise quarter turn maps the four corners exactly on a flag");
    raster.render(flag,{.5f,1,2,2});
    check(pixel(0,0)==0x808000 && pixel(1,0)==0x7f00ff00 && pixel(0,1)==0x7f0000ff &&
          pixel(1,1)==clearDye && pixel(511,0)==clearDye,
          "Half-texel clipping preserves feathered alpha, ignores hidden color and never wraps");
    raster.render(flag,{5.5f,5.5f,1,1});
    check(pixel(5,5)==0x40555555 && pixel(5,6)==clearDye,
          "Reduction weights hue by source alpha and opacity by the entire footprint");
    raster.render(flag,{2,2,4,4});
    check(pixel(0,0)==red && pixel(1,0)==0xbf4000 && pixel(2,0)==0x40bf00 &&
          pixel(3,0)==green && pixel(4,0)==clearDye,
          "Smooth enlargement interpolates the interior without fading solid outer edges");
    raster.render(flag,{520,281,2,2,turn*.5f});
    check(empty(),"An off-canvas preview clears the entire previous drawing");
    raster.render(flag,{3,3,0,3});
    check(empty(),"Zero width is safe while dragging a handle through the anchor");
    raster.render(flag,{3,3,2,3,std::numeric_limits<float>::quiet_NaN()});
    check(empty(),"Non-finite transformations produce no out-of-bounds samples");
    raster.render(restored,raster.bounds);
    check(restored==snapshot,"Returning a drag to its origin recovers the unfiltered source");

    flag.style=PaintStyle::Pixel;
    raster.render(flag,{62,34,4,4});
    check(pixel(60,32)==red && pixel(61,33)==red && pixel(62,32)==green &&
          pixel(60,35)==blue && (pixel(63,35)>>24)==255,
          "A smooth sail transferred to a Pixel flag uses nearest-neighbour sampling");
    Painting<36> tiny;
    tiny.style=PaintStyle::Pixel;
    tiny.solid(clearDye);
    tiny.edit()[0]=red;
    tiny.edit()[1]=green;
    raster.capture(tiny);
    flag.style=PaintStyle::Wash;
    raster.render(flag,{8,4,16,8});
    check(pixel(7,4)==red && pixel(8,4)==green && pixel(15,7)==green &&
          flag.style==PaintStyle::Wash && pixel(16,7)==clearDye,
          "Pixel-to-smooth transfers preserve crisp whole squares and destination medium");

    tiny.edit()[0]=clearDye;
    tiny.edit()[1]=0xfe0000ff;
    raster.capture(tiny);
    check(raster.bounds==LayerBox{1.5f,.5f,1,1},"Even the faintest visible pixel participates in the crop");
    tiny.edit()[1]=red;
    raster.capture(tiny);
    raster.render(flag,{10.5f,10.5f,1,1,turn*.5f});
    int sum=0;
    for (auto c:flag.pixels()) sum+=255-(c>>24);
    check(std::abs(sum-255)<=2 && (pixel(10,10)>>24)==44 && (pixel(9,10)>>24)<255 &&
          (pixel(10,9)&0xffffff)==red,
          "A diagonal one-pixel square retains its area and paints a smooth rim outside the centre");
    tiny.solid(clearDye);
    raster.capture(tiny);
    raster.render(flag,{10,10,50,30});
    check(raster.width==64 && raster.height==36 && raster.bounds==LayerBox{} && empty(),
          "An empty capture retains canvas size and discards the previous crop");

    tiny.edit()[64]=red;
    tiny.edit()[65]=0x7f00ff00;
    tiny.edit()[66]=blue;
    tiny.edit()[2*64+5]=green;
    raster.capture(tiny);
    flag.style=PaintStyle::Pixel;
    auto box=raster.bounds;
    auto edited=tiny;
    edited.edit()[65]=blue;
    check(raster.update(tiny,edited,box) && raster.expanded && box==raster.bounds,
          "A native-size edit retains source coordinates");
    raster.render(flag,box);
    check(flag==edited,"An edited source takes precedence over the captured original at identity");
    raster.capture(tiny);
    check(!raster.expanded,"A new capture discards previous expansion storage");

    box={1,2,6,2}; // Two columns clipped by the left hem.
    raster.render(flag,box);
    edited=flag;
    edited.edit()[64]=red;
    edited.edit()[2*64+3]=clearDye;
    edited.edit()[18*64+10]=blue;
    bool ok=raster.update(flag,edited,box);
    raster.render(flag,box);
    check(ok && flag==edited && raster.width==64 && raster.height==36 &&
          raster.bounds==LayerBox{6.5f,10,13,18},
          "A clipped layer grows around new ink while preserving its visible erasures");
    const auto retained=raster;
    const auto earlierBox=box;
    raster.render(flag,raster.bounds);
    check(pixel(0,1)==red && pixel(1,1)==0x7f00ff00 && pixel(2,1)==red &&
          pixel(5,2)==clearDye && pixel(12,18)==blue,
          "Moving the expanded layer back restores every hidden color and its original alpha");
    raster.render(flag,box);
    edited=flag;
    edited.edit()[35*64+63]=green;
    ok=raster.update(flag,edited,box);
    raster.render(flag,box);
    check(ok && flag==edited && retained.expanded!=raster.expanded,
          "Further expansion uses the packed stride and leaves the undo snapshot immutable");
    retained.render(flag,earlierBox);
    check(pixel(63,35)==clearDye && pixel(10,18)==blue,
          "An earlier snapshot still has its own unsampled backing");

    raster.capture(tiny);
    box={84,20,6,2};
    raster.render(flag,box);
    edited=flag;
    edited.edit()[3*64+2]=blue;
    ok=raster.update(flag,edited,box);
    raster.render(flag,box);
    check(ok && raster.bounds.x<0 && raster.bounds.y<0 && flag==edited,
          "A fully hidden layer accepts new paint beyond both original axes");
    raster.render(flag,raster.bounds);
    check(flag==tiny,"Previously hidden content survives painting far away from the crop");

    raster.capture(tiny);
    box={20,20,6,2,turn};
    raster.render(flag,box);
    edited=flag;
    edited.edit()[27*64+31]=0x7fda0044;
    edited.edit()[17*64+20]=green;
    ok=raster.update(flag,edited,box);
    raster.render(flag,box);
    check(ok && flag==edited && box.angle==turn,
          "Expanding a quarter-turned layer keeps the old and new marks in registration");

    raster.capture(tiny);
    box={20.5f,10.5f,3,1};
    flag.style=PaintStyle::Ink;
    raster.render(flag,box);
    edited=flag;
    edited.edit()[10*512+20]=red;
    ok=raster.update(flag,edited,box);
    raster.render(flag,box);
    check(ok && flag==edited,"A reduced brush edit reaches all source texels beneath the chosen pixel");
    raster.render(tiny,raster.bounds);
    check(tiny.pixels()[64]==red && tiny.pixels()[65]==0x7f00ff00 &&
          tiny.pixels()[66]==red && tiny.pixels()[2*64+3]==red,
          "The untouched original detail survives reduction and a new stroke");

    box={24,8,48,16};
    raster.render(flag,box);
    edited=flag;
    edited.edit()[1*512+1]=blue;
    ok=raster.update(flag,edited,box);
    raster.render(flag,box);
    check(ok && pixel(1,1)==blue && pixel(9,1)==0x7f00ff00,
          "A tiny mark between magnified centres reaches the nearest source texel");

    const auto originalStorage=raster.expanded;
    bool limited=true;
    for (const auto invalid : {LayerBox{0,0,.1f,.02f},LayerBox{0,0,.0001f,2},LayerBox{0,0,0,0}}) {
        box=invalid;
        edited=flag;
        edited.edit()[30*512+60]=blue;
        limited &= !raster.update(flag,edited,box) && box==invalid &&
                   raster.expanded==originalStorage;
    }
    check(limited,"Excessive area, side length and invalid scales fail without publishing a partial edit");
    return failures ? 1 : 0;
}
