// Individual layer copies are independent of the rectangular selection
// clipboard. These tests exercise placement without a graphics device.
#include "layer_clipboard.hpp"

#include <cstdio>

int main() {
    using namespace sea;
    using namespace shipyard;
    int failures=0;
    auto check=[&](bool ok,const char* description) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",description);
        if (!ok) ++failures;
    };
    auto near=[](float a,float b){return std::abs(a-b)<.001f;};
    constexpr uint32_t blue=0x7f1234cd,red=0xf3421f;
    Paint art;
    auto& a=art.sails[0];
    auto& b=art.sails[1];
    auto& jib=art.sails[jibIndex];
    auto& flag=art.flag;
    LayerClipboard clip;
    LayerBox box{11,14,4,5,0};
    auto original=box;
    check(!clip.ready() && !clip.paste(a,false,box) && box==original && a.layers.size()==1,
          "An unused clipboard leaves the existing artwork and handles intact");

    a.setStyle(PaintStyle::Pixel);
    a.current().solid(0x103050);
    if (!a.add()) return 1;
    a.layers[1].name="Red & blue";
    a.layers[1].visible=false;
    a.layers[1].opacity=72;
    a.current().edit()[4*64+49]=blue;
    a.current().edit()[5*64+51]=red;
    const auto source=a.layers[1];
    clip.copy(a);
    check(clip.ready() && clip.name==source.name && clip.raster.bounds==LayerBox{50.5f,5,3,2,0},
          "Copy captures the tight bounds of a hidden layer including translucent ink");
    a.clear();
    a.layers[1].name="Changed";
    b.setStyle(PaintStyle::Pixel);
    b.current().solid(0x345678);
    if (!b.add()) return 1;
    b.current().solid(0x378ad7);
    b.active=0;
    const auto previous=b;
    check(clip.paste(b,false,box) && b.active==1 && b.layers.size()==3 && b.layers[1]==source &&
          b.layers.front()==previous.layers.front() && b.layers.back()==previous.layers.back() &&
          box==clip.raster.bounds && b.composite()==previous.composite(),
          "Paste inserts the original hidden layer directly above the active layer with opacity and name");
    b.current().edit()[4*64+49]=red;
    check(clip.paste(a,false,box) && a.layers[2]==source && a.layers[1].image.pixels()[4*64+49]==clearDye &&
          b.current().pixels()[4*64+49]==red,
          "Changes at the source and destination cannot alter a repeated paste");

    auto& large=art.sails[2];
    large.setStyle(PaintStyle::Wash);
    check(clip.paste(large,false,box) && box==LayerBox{404,40,24,16,0} &&
          large.current().style==PaintStyle::Wash && large.current().pixels()[44*512+412]==red,
          "A Pixel mark keeps its position when transferred to a 512-wide Wash sail");
    flag.setStyle(PaintStyle::Pixel);
    check(clip.paste(flag,false,box) && near(box.w,3) && near(box.h,2) &&
          std::abs(box.x-32)<=.5f && near(box.y,18) &&
          std::count(flag.current().pixels().begin(),flag.current().pixels().end(),blue)==1,
          "A small decal stays sharp at the centre of the wider flag");
    auto inJib=[&] {
        return box.x-box.w/2>=0 && box.y+box.h/2<=jib.current().height() &&
               box.x+box.w/2<=box.y-box.h/2;
    };
    check(clip.paste(jib,true,box) && inJib() && near(box.w,24) && near(box.h,16),
          "A mark formerly outside the cut of the jib moves inside without stretching");

    a.current().solid(red);
    clip.copy(a);
    check(clip.paste(flag,false,box) && box==LayerBox{32,18,36,36,0} &&
          flag.current().pixels()[18*64+32]==red && flag.current().pixels().front()==clearDye,
          "A full square sail fits between the flag hems with transparent side margins");
    check(clip.paste(jib,true,box) && inJib() && near(box.w,box.h) && box.w>200 &&
          jib.current().pixels()[350*512+150]==red,
          "A full square fills the usable area of the triangular jib");
    flag.clear();
    flag.current().solid(blue);
    clip.copy(flag);
    check(clip.paste(a,false,box) && box==LayerBox{32,32,64,36,0} &&
          a.current().pixels()[32*64+32]==blue && a.current().pixels().front()==clearDye,
          "A full flag fits the square sail without changing aspect ratio");
    check(clip.paste(jib,true,box) && inJib() && near(box.w/box.h,64.f/36),
          "A wide flag fits within the jib diagonal at its original aspect ratio");

    a.clear();
    a.current().edit()[55*64+5]=blue;
    clip.copy(a);
    jib.setStyle(PaintStyle::Pixel);
    check(clip.paste(jib,true,box) && box==clip.raster.bounds && jib.current()==a.current(),
          "Artwork already inside the jib cut keeps its alignment");
    large.clear();
    large.current().edit().back()=blue;
    clip.copy(large);
    check(clip.paste(a,false,box) && box==LayerBox{63.5f,63.5f,1,1,0} &&
          a.current().pixels().back()==blue,"A single Wash texel at the hem survives conversion to Pixel");
    large.current().edit()[large.current().size()-2]=red;
    clip.copy(large);
    check(clip.paste(a,false,box) && box==LayerBox{63,63.5f,2,1,0} &&
          a.current().pixels()[a.current().size()-2]==red && a.current().pixels().back()==blue,
          "A fine two-color line keeps its proportions at the Pixel hem");
    clip.copy(art.sails[3]);
    check(clip.paste(art.sails[3],false,box) && art.sails[3].current()==sea::Painting<64>{},
          "A same-size copy of the original sail keeps its procedural design");
    a.clear();
    a.layers[a.active].opacity=0;
    a.layers[a.active].name.clear();
    clip.copy(a);
    check(clip.ready() && clip.paste(b,false,box) && box==LayerBox{} && b.layers[b.active]==a.layers[a.active],
          "An empty transparent layer still carries its name and opacity");
    while (b.layers.size()<maxLayers) if (!b.add()) return 1;
    const auto full=b;
    box=original;
    check(!clip.paste(b,false,box) && b==full && b.active==full.active && box==original,
          "A full stack rejects paste without changing the selected layer or handles");

    LayerRaster native;
    native.capture(source.image);
    const LayerBox outside{-40,12,24,14,.61f};
    a.selected().place(native,outside);
    clip.copy(a);
    const auto hidden=a.selected();
    a.clear();
    LayerStack<64> square;
    square.setStyle(PaintStyle::Pixel);
    check(std::all_of(hidden.image.pixels().begin(),hidden.image.pixels().end(),
                      [](uint32_t p){return p==clearDye;}) &&
          clip.paste(square,false,box) && box==outside && square.selected()==hidden &&
          square.selected().placement && square.selected().placement->source==native,
          "Copying a fully hidden sail layer preserves its complete artwork and exact placement");
    clip.copy(square);
    check(clip.paste(large,false,box) && box==LayerBox{-320,96,192,112,outside.angle} &&
          large.selected().placement && large.selected().placement->source==native,
          "Changing density scales the retained placement without clipping its source");
    square.selected().place(clip.raster,clip.raster.bounds);
    check(square.current()==source.image,"Returning the pasted layer to native size recovers both original marks");

    LayerTransform edit;
    const auto fitted=[&](const auto& target,bool triangle) {
        edit.box=box;
        const auto& layer=target.selected();
        return layer.placement && layer.placement->source==native && layer.placement->box==box &&
               box.angle==outside.angle && near(box.w/box.h,outside.w/outside.h) &&
               !edit.clipped(layer.image.width(),layer.image.height(),triangle) &&
               std::any_of(layer.image.pixels().begin(),layer.image.pixels().end(),
                           [](uint32_t p){return p!=clearDye;});
    };
    check(clip.paste(jib,true,box) && fitted(jib,true),
          "Pasting a rotated off-hem square layer fits its full source inside the jib");
    jib.selected().place(native,outside);
    clip.copy(jib,true);
    check(clip.paste(square,false,box) && fitted(square,false) && near(box.x,32) && near(box.y,32),
          "Jib artwork hidden past a hem is recentered on a square sail");

    const LayerBox oversized{60,28,96,56,outside.angle};
    square.selected().place(native,oversized);
    clip.copy(square);
    check(clip.paste(flag,false,box) && fitted(flag,false) && near(box.x,32) && near(box.y,18) &&
          box.w<oversized.w,"A rotated layer shrinks to fit the flag without baking in its crop");
    const LayerBox overFlag{60,15,24,14,outside.angle};
    flag.selected().place(native,overFlag);
    clip.copy(flag);
    const auto partial=flag.selected();
    check(clip.paste(flag,false,box) && box==overFlag && flag.selected()==partial &&
          flag.selected().placement && flag.selected().placement->source==native,
          "A flag-to-flag paste retains the current crop even when the original was a square sail");
    clip.copy(flag);
    check(clip.paste(jib,true,box) && fitted(jib,true),
          "A second transfer fits the complete rotated flag design on the jib");
    large.clear();
    large.current().edit().back()=blue;
    native.capture(large.current());
    large.selected().place(native,{600,120,1,1,.78f});
    clip.copy(large);
    check(clip.paste(flag,false,box) && near(box.angle,.78f) &&
          std::count(flag.current().pixels().begin(),flag.current().pixels().end(),blue)==1,
          "A rotated off-cloth point remains visible when fitted onto a Pixel flag");
    return failures ? 1 : 0;
}
