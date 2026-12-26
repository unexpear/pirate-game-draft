#include "selection.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using namespace sea;
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        if (!ok) ++failed;
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
    };
    constexpr uint32_t red=0xb01824,blue=0x124090,gold=0xeaaf27;
    const std::vector<uint32_t> strip={red,red+4,red+8,blue,red,0x10b01824};
    auto matches=[&](int tolerance,bool contiguous) {
        return colorRegion(strip,6,1,0,0,tolerance,contiguous,false);
    };
    check(matches(0,false)==std::vector<uint8_t>{1,0,0,0,1,0} &&
          matches(6,true)==std::vector<uint8_t>{1,1,0,0,0,0} &&
          matches(16,false)==std::vector<uint8_t>{1,1,1,0,1,1},
          "The wand compares RGBA to the original seed and can include separate islands");
    const std::vector<uint8_t> allowed={1,1,0,1,1,0};
    check(colorRegion(strip,6,1,0,0,255,true,false,allowed)==std::vector<uint8_t>{1,1,0,0,0,0} &&
          colorRegion(strip,6,1,0,0,255,false,false,allowed)==allowed &&
          colorRegion(strip,6,1,2,0,255,false,false,allowed)==std::vector<uint8_t>(6),
          "A fill mask blocks expansion through gaps and rejects an excluded seed");
    check(colorRegion(strip,0,1,0,0,0,true,false).empty() &&
          colorRegion(strip,6,1,7,0,255,false,false)==std::vector<uint8_t>(6),
          "Missing dimensions and out-of-bounds seeds are safe");

    Painting<64> sail;
    sail.style=PaintStyle::Pixel;
    sail.solid(blue);
    for (int y=10;y<15;++y) for (int x=10;x<15;++x)
        if (x==10 || x==14 || y==10 || y==14) sail.edit()[64*y+x]=red;
    sail.edit()[64*15+15]=red;
    const auto original=sail;
    Selection s;
    s.shape=SelectionShape::Wand;
    s.press(sail,10,10);
    s.drag(sail,16,15);
    check(s.x==10 && s.y==10 && s.w==5 && s.h==5 && !s.rectangular() &&
          std::count(s.mask().begin(),s.mask().end(),1)==16 && !s.contains(12,12) &&
          !s.contains(15,15) && sail==original,"Four-way wand selection leaves holes and diagonal islands outside");
    const auto revision=s.revision;
    s.apply(sail,SelectAction::Copy);
    s.press(sail,10,10);
    s.drag(sail,23,30);
    s.drag(sail,30,30);
    check(s.revision>revision && s.contains(34,34) && !s.contains(32,32) &&
          sail.pixels()[10*64+10]==clearDye && sail.pixels()[12*64+12]==blue &&
          sail.pixels()[30*64+30]==red && sail.pixels()[30*64+23]==blue &&
          sail.pixels()[32*64+32]==blue,"Dragging the ring preserves both holes and leaves no trail");
    s.resize(sail,1,1);
    s.resize(sail,5,5);
    check(s.contains(s.x,s.y) && !s.contains(s.x+2,s.y+2) &&
          sail.pixels()[s.y*64+s.x]==red,"Reducing and enlarging keep the original color and mask");

    Painting<36> flag;
    flag.solid(gold);
    s.apply(flag,SelectAction::Paste);
    check(s.w==40 && s.h==40 && s.contains(s.x,s.y) && !s.contains(s.x+20,s.y+20) &&
          flag.pixels()[s.y*512+s.x]==red && flag.pixels()[(s.y+20)*512+s.x+20]==gold,
          "Copy and paste scale the ring and its empty center onto the smooth flag");
    s.apply(flag,SelectAction::Delete);
    check(std::all_of(flag.pixels().begin(),flag.pixels().end(),[](auto c){return c==gold;}),
          "Deleting a masked paste restores the whole backing image");

    sail=original;
    s.contiguous=false;
    s.press(sail,14,14);
    s.apply(sail,SelectAction::Cut);
    check(!s.active() && sail.pixels()[15*64+15]==clearDye && sail.pixels()[12*64+12]==blue,
          "Cutting by color removes all matching islands without clearing adjacent ink");
    s.apply(sail,SelectAction::Paste);
    s.apply(sail,SelectAction::FlipH);
    check(s.contains(s.x,s.y+5) && !s.contains(s.x+5,s.y+5) &&
          sail.pixels()[(s.y+5)*64+s.x]==red,"Flipping moves the diagonal island and its mask together");
    s.apply(sail,SelectAction::Rotate);
    check(s.contains(s.x,s.y) && !s.contains(s.x,s.y+5) && sail.pixels()[s.y*64+s.x]==red,
          "Quarter turns rotate the mask and paint around the same point");
    s.freeze();
    sail.edit()[64*s.y+s.x]=gold;
    s.apply(sail,SelectAction::Copy);
    check(s.clipboard.pixels[0]==gold && !s.clipboard.mask[1],
          "Freezing a floating selection preserves its outline for newly painted pixels");

    s.dismiss();
    s.shape=SelectionShape::Lasso;
    sail.solid(gold);
    s.press(sail,2,2);
    s.drag(sail,11,2);
    s.drag(sail,11,5);
    s.drag(sail,5,5);
    s.drag(sail,5,11);
    s.drag(sail,2,11);
    check(s.contains(3,4) && s.contains(4,10) && s.contains(11,2) &&
          !s.contains(9,9) && s.w==10 && s.h==10,
          "The live lasso closes a concave path and includes its one-pixel outline");
    s.apply(sail,SelectAction::Delete);
    check(sail.pixels()[9*64+3]==clearDye && sail.pixels()[9*64+9]==gold,
          "Lasso deletion leaves the concave cutout alone");
    s.press(sail,63,0);
    s.drag(sail,0,63);
    check(s.contains(30,33) && !s.contains(30,32) && s.contains(63,0),
          "Two lasso points form an unbroken thin diagonal at opposite corners");
    s.apply(sail,SelectAction::Paste);
    const auto pasted=s.revision;
    s.drag(sail,22,22);
    check(s.revision==pasted,"A keyboard paste ends a live lasso before the next pointer sample");

    s.dismiss();
    s.shape=SelectionShape::Ellipse;
    s.press(sail,16,15);
    s.drag(sail,10,11);
    check(s.contains(13,13) && s.contains(16,13) && !s.contains(10,11) && !s.contains(16,15),
          "A reverse ellipse drag keeps the center and excludes the corners");
    const auto oval=s.mask();
    s.apply(sail,SelectAction::Invert);
    check(s.contains(10,11) && !s.contains(13,13) && s.contains(63,63),"Invert affects the entire cloth");
    s.apply(sail,SelectAction::Invert);
    check(s.x==10 && s.y==11 && s.mask()==oval,"Inverting twice restores the exact oval outline");
    s.apply(sail,SelectAction::All,true);
    check(s.contains(10,10) && !s.contains(11,10) && s.contains(63,63),
          "Select all on the jib respects the diagonal hem");
    s.apply(sail,SelectAction::Invert,true);
    check(!s.active(),"Inverting the full jib leaves no hidden selection");
    s.shape=SelectionShape::Wand;
    s.tolerance=255;
    s.contiguous=true;
    s.press(sail,0,0,true);
    check(std::count(s.mask().begin(),s.mask().end(),1)==64*65/2,
          "A high-tolerance wand still stops at the edge of the jib");
    s.apply(sail,SelectAction::Copy,true);
    s.apply(sail,SelectAction::Delete,true);
    check(sail.pixels()[63]==gold && sail.pixels().back()==clearDye,
          "Clearing a jib region never touches hidden ink beyond the cut");
    s.apply(sail,SelectAction::Paste,true);
    check(s.w==64 && s.h==64 && s.contains(63,63) && !s.contains(63,62),
          "A triangular clipboard fits a second jib at full scale");

    flag.style=PaintStyle::Pixel;
    flag.solid(red);
    s.apply(flag,SelectAction::All);
    s.apply(flag,SelectAction::Copy);
    sail.solid(blue);
    s.apply(sail,SelectAction::Paste,true);
    s.press(sail,s.x,s.y,true);
    s.drag(sail,60,61);
    bool visible=true;
    for (int y=0;y<64;++y) for (int x=0;x<64;++x)
        visible&=sail.pixels()[y*64+x]==(s.contains(x,y) ? red : blue) && (x<=y || !s.contains(x,y));
    check(visible && s.rectangular() && s.w>s.h && s.w+s.h<=65,
          "A wide flag patch stays fully visible even when dragged against the sloping hem");

    SelectionDrag gesture;
    Selection region;
    flag.edit()[14*64+28]=blue;
    const auto plain=flag;
    gesture.press(region,flag,0,0,false,false,false);
    gesture.drag(region,flag,10,10);
    gesture.end();
    region.shape=SelectionShape::Wand;
    gesture.press(region,flag,28,14,false,true,false);
    gesture.end();
    check(region.contains(0,0) && region.contains(28,14) && !region.contains(14,10),
          "Shift adds disconnected wand results to an existing rectangle");
    region.shape=SelectionShape::Ellipse;
    gesture.press(region,flag,2,2,false,false,true);
    gesture.drag(region,flag,10,10);
    gesture.drag(region,flag,6,6);
    gesture.end();
    check(region.contains(2,2) && !region.contains(4,4) && region.contains(8,8) &&
          region.contains(28,14) && flag==plain,
          "A shrinking subtraction restores pixels and cuts an oval hole without moving the artwork");
    region.shape=SelectionShape::Rectangle;
    gesture.press(region,flag,0,0,false,false,true);
    gesture.drag(region,flag,63,35);
    check(!region.active(),"Subtracting everything temporarily removes the outline");
    gesture.drag(region,flag,10,10);
    gesture.end();
    check(region.rectangular() && region.w==1 && region.h==1 && region.contains(28,14),
          "The drag can still shrink back to a single selected texel");
    gesture.press(region,flag,28,14,false,false,false);
    gesture.drag(region,flag,29,15);
    check(flag.pixels()[15*64+29]==blue && flag.pixels()[14*64+28]==clearDye,
          "A normal drag moves the combined result");
    return failed ? 1 : 0;
}
