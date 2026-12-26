#include "paint_effects.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* message) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",message);
        if (!ok) ++failed;
    };
    constexpr uint32_t red=0xff0000,green=0x00ff00,blue=0x0000ff,purple=0x800080;
    const std::vector<uint32_t> base(9*7,clearDye);
    std::vector<uint32_t> pixels;
    Gradient linear;
    linear.draw(pixels,base,9,7,6,3,2,3,red,blue,100);
    check(pixels[0]==blue && pixels[2]==blue && pixels[4]==purple && pixels[6]==red &&
          pixels.back()==red,"A reverse linear gradient clamps both ends and interpolates RGB");
    linear.draw(pixels,base,9,7,0,0,4,4,red,blue,100);
    check(pixels[4]==purple && pixels[4*9]==purple && pixels[2*9+2]==purple && pixels[4*9+4]==blue,
          "Diagonal gradients project each pixel onto the drag direction");
    Gradient{GradientKind::Radial}.draw(pixels,base,9,7,4,3,8,3,red,blue,100);
    check(pixels[3*9+4]==red && pixels[3*9+2]==purple && pixels[5*9+4]==purple && pixels[0]==blue,
          "Radial gradients use distance from the center and clamp beyond the radius");
    Gradient{GradientKind::Reflected}.draw(pixels,base,9,7,4,3,8,3,red,blue,100);
    check(pixels[4]==red && pixels[2]==purple && pixels[6]==purple && pixels[0]==blue,
          "A reflected gradient repeats the ramp on either side of its axis");
    Gradient{GradientKind::Linear,true}.draw(pixels,base,9,7,0,0,8,0,red,blue,100);
    check(pixels[0]==red && pixels[4]==0x7fff0000 && pixels[8]==clearDye,
          "Fade reduces coverage without mixing a second pigment into a transparent edge");
    const std::vector<uint32_t> ground(9*7,blue);
    linear.draw(pixels,ground,9,7,0,0,8,0,red,green,50);
    linear.draw(pixels,ground,9,7,0,0,0,6,red,green,50);
    check(pixels[0]==purple && pixels[8]==purple && pixels.back()==0x008080,
          "New previews composite once at the requested opacity over the original artwork");
    linear.draw(pixels,ground,9,7,1,2,1,2,red,green,100);
    check(pixels==ground,"Dragging back to the gradient start clears the preview");

    check(ColorAdjust{.hue=120}.map(red)==green && ColorAdjust{.hue=-120}.map(red)==blue &&
          ColorAdjust{.hue=120}.map(0x7f0000ff)==0x7fff0000,
          "Hue wraps in both directions and preserves partial coverage");
    check(ColorAdjust{.saturation=-100}.map(0x801020)==0x808080 &&
          ColorAdjust{.saturation=100}.map(0x804040)==0x800000 &&
          ColorAdjust{.grayscale=true}.map(red)==0x363636,
          "Saturation preserves value while grayscale uses luminance");
    check(ColorAdjust{.contrast=-100}.map(0x123456)==0x808080 &&
          ColorAdjust{.brightness=100}.map(0x123456)==0xffffff &&
          ColorAdjust{.brightness=-100}.map(0x123456)==0,
          "Brightness clips to the channel range and minimum contrast gives neutral gray");
    const ColorAdjust invert{.invert=true};
    check(invert.map(0x80123456)==0x80edcba9 && invert.map(0xff123456)==0xff123456,
          "Invert preserves transparency and leaves fully hidden colors intact");

    Painting<64> sail;
    sail.style=PaintStyle::Pixel;
    sail.solid(green);
    Selection oval;
    oval.shape=SelectionShape::Ellipse;
    oval.press(2,2);
    oval.drag(sail,6,6);
    const auto before=sail;
    invert.apply(sail,oval,true);
    check(sail.pixels()[4*64+4]==0xff00ff && sail.pixels()[4*64+2]==0xff00ff &&
          sail.pixels()[4*64+5]==green && sail.pixels()[6*64+2]==green,
          "Adjustments respect the intersection of the oval selection and the jib");
    sail=before;
    linear.draw(sail.edit(),before.pixels(),64,64,0,0,8,0,red,blue,100);
    restrictPaint(sail,before,oval,true);
    check(sail.pixels()[4*64+4]==purple && sail.pixels()[4*64+2]==0xbf0040 &&
          sail.pixels()[4*64+5]==green && sail.pixels()[6*64+2]==green && before.pixels()[4*64+4]==green,
          "Clipping keeps the unclipped gradient endpoints and preserves the original image");

    Painting<36> flag;
    ColorAdjust{}.apply(flag,{},false);
    check(!flag.painted(),"Neutral color settings keep the default flag unpainted");
    const auto stock=flag;
    paintStroke(flag,Brush::Pencil,0,0,0,0,0,red,false,false);
    restrictPaint(flag,stock,oval,false);
    check(flag==stock && !flag.painted(),"An excluded dab restores the unpainted stock flag");
    const auto linked=stencil<36>(Pattern::Cross,PaintStyle::Pixel);
    flag=linked;
    flag.edit()[0]^=0xffffff;
    restrictPaint(flag,linked,oval,false);
    check(flag==linked && flag.stencilId==Pattern::Cross,
          "A fully clipped stroke keeps the editable stencil link");

    const auto allowed=oval.clothMask(64,36);
    check(Selection{}.clothMask(64,36).empty() && allowed.size()==64*36 && !allowed[2*64+2] && allowed[2*64+4],
          "A bucket mask uses cloth coordinates and an inactive selection imposes no limits");
    auto fill=[](auto& cloth,int x,int y,BucketOptions options,bool mirror=false,int opacity=100) {
        paintStroke(cloth,Brush::Fill,x,y,x,y,0,red,mirror,false,0,opacity,{},options);
    };
    flag.solid(blue);
    for (int y=2;y<=6;++y) flag.edit()[y*64+4]=green;
    const auto divided=flag;
    fill(flag,3,4,{.allowed=allowed});
    check(flag.pixels()[4*64+2]==red && flag.pixels()[4*64+5]==blue && flag.pixels()[4*64+1]==blue,
          "A contiguous bucket cannot travel outside the oval and re-enter on the far side");
    flag=divided;
    fill(flag,2,2,{.contiguous=false,.allowed=allowed});
    check(flag==divided,"A bucket click in an excluded corner leaves all islands untouched");
    fill(flag,3,4,{.contiguous=false,.allowed=allowed});
    check(flag.pixels()[4*64+5]==red && flag.pixels()[4*64+4]==green && flag.pixels()[2*64+2]==blue,
          "Global fill reaches both selected islands without coloring excluded pixels");
    sail=before;
    fill(sail,0,0,{.jib=true});
    check(sail.pixels()[63*64+63]==red && sail.pixels()[62*64+63]==green,
          "A jib bucket reaches the diagonal and skips the hidden half");
    flag.solid(blue);
    flag.edit()[0]=10;
    flag.edit()[1]=20;
    flag.edit()[2]=21;
    flag.edit()[64]=0x0b00000a;
    fill(flag,0,0,{.tolerance=10});
    check(flag.pixels()[0]==red && flag.pixels()[1]==red && flag.pixels()[2]==21 &&
          flag.pixels()[64]==0x0b00000a,"Bucket tolerance compares color and alpha to the initial seed");
    flag.solid(10);
    flag.edit()[32]=20;
    flag.edit()[33]=30;
    fill(flag,31,0,{.tolerance=10},true,50);
    check(flag.pixels()[31]==0x800005 && flag.pixels()[32]==0x80000a && flag.pixels()[33]==0x80000f,
          "Mirrored tolerant buckets include both seed ranges and coat their overlap just once");
    return failed ? 1 : 0;
}
