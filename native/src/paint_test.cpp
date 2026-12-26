// No graphics dependency. Exercise the same picker, raster tools and file
// codec used by the workbench and the live ship.
#include "paint_tools.hpp"
#include "selection.hpp"
#include "dye.hpp"
#include "paint_projection.hpp"
#include <cstdio>

int main() {
    using namespace sea;
    using namespace shipyard;
    int failures=0;
    auto check=[&](bool ok,const char* label) {
        std::printf("%s: %s\n",ok ? "PASS":"FAIL",label);
        if (!ok) ++failures;
    };
    uint32_t dye=0;
    check(parseHex("#00C3fA",dye) && dye==0xc3fa && parseHex("c03",dye) && dye==0xcc0033 &&
          parseHex("0b0120",dye) && dye==0xb0120,"Full, shorthand and pasted hex values preserve every channel");
    check(!parseHex("g00",dye) && !parseHex("#FF00FF00",dye) && !parseHex("#0",dye) &&
          !parseHex("1x3",dye) && dye==0xb0120,"Invalid hex leaves the selected color intact");
    int x=52,y=12;
    constrainShape(Brush::Line,2,10,x,y,36);
    check(x==52 && y==10,"Shift aligns a nearly horizontal line");
    x=20; y=34;
    constrainShape(Brush::Line,1,20,x,y,36);
    check(x==16 && y==35,"Shift clips a diagonal at the bottom of a flag");
    x=11; y=18;
    constrainShape(Brush::Oval,20,21,x,y,36);
    check(x==11 && y==12,"Shift keeps both axes equal on a reverse drag");
    Painting<36> strip;
    strip.style=PaintStyle::Pixel;
    strip.solid(0);
    const auto base=strip.pixels();
    paintStroke(strip,Brush::Paint,5,8,35,8,3,0xffffff,true,false,0,50,base);
    paintStroke(strip,Brush::Paint,35,8,38,8,3,0xffffff,true,false,0,50,base);
    check(strip.pixels()[8*64+31]==0x808080 && strip.pixels()[8*64+35]==0x808080 &&
          strip.pixels()[8*64+5]==0x808080,"Round brush opacity is uniform through overlapping samples and mirror joins");
    Paint art,copy;
    auto& canvas=art.sails[0].current();
    auto& pennant=art.flag.current();
    check(decodePaint("I0:-.I0:-",copy) && copy==art,
          "New unpainted ships retain the stock Ink design");
    for (int i=0;i<jibIndex;++i) art.sails[i].setStyle(PaintStyle::Pixel);
    art.flag.setStyle(PaintStyle::Pixel);
    check(decodePaint("-.-",copy) && copy==art,"Unpainted legacy ships retain the stock Pixel design");
    constexpr uint32_t red=0xff1024, navy=0x103278;
    paintStroke(canvas,Brush::Pencil,0,0,63,63,3,red,false,false);
    bool complete=true;
    for (int i=0; i<64; ++i) complete &= canvas.pixels()[i*65]==red;
    check(complete && !pennant.painted() && canvas.pixels()[4]!=red,
          "A quick pencil drag draws every sample and leaves the flag untouched");
    const auto sail=canvas;
    pennant.solid(0);
    paintStroke(pennant,Brush::Paint,0,0,4,4,3,red,true,false);
    check(canvas==sail && pennant.pixels()[0]==red && pennant.pixels()[63]==red &&
          pennant.pixels()[4*64+62]==red && pennant.pixels()[10]==0,"A mirrored brush clips cleanly at the edges");
    paintStroke(pennant,Brush::Erase,0,0,1,0,0,red,false,false);
    check(pennant.pixels()[0]==clearDye && pennant.pixels()[63]==red,"An eraser lifts dye down to bare cloth");
    pennant.solid(0);
    paintStroke(pennant,Brush::Box,38,22,10,6,0,red,false,false);
    paintStroke(pennant,Brush::Fill,20,15,20,15,0,navy,false,false);
    check(pennant.pixels()[20*64+13]==navy && pennant.pixels()[6*64+20]==red && pennant.pixels()[20]==0,
          "Bucket stops at the inside of a reverse-dragged outline");
    paintStroke(pennant,Brush::Oval,12,8,36,20,0,red,false,true);
    check(pennant.pixels()[14*64+24]==red && pennant.pixels()[8*64+12]==navy,"A filled ellipse respects both axes");
    paintStroke(pennant,Brush::Line,5,5,5,5,1,red,false,false);
    check(pennant.pixels()[5*64+4]==red,"A zero-length line stamps a single dot");
    const auto text=encodePaint(art);
    check(decodePaint(text,copy) && copy==art,"Truecolor drawings survive a save and reload");
    auto bad=text;
    bad[text.size()/2]='!';
    check(!decodePaint(bad,copy) && !decodePaint(text+"X",copy) &&
          !decodePaint(text.substr(0,text.size()-4),copy) && copy==art,
          "Malformed or truncated drawings leave both active designs intact");
    canvas={};
    canvas.style=PaintStyle::Pixel;
    check(decodePaint(encodePaint(art),copy) && copy==art,"The flag can be saved alone");
    pennant={};
    pennant.style=PaintStyle::Pixel;
    canvas=stencil<64>(Pattern::Sunset,PaintStyle::Pixel);
    check(decodePaint(encodePaint(art),copy) && copy==art,"The sails can be saved alone");

    // Move, copy and transform a six-pixel block with an asymmetric mark.
    Selection selection;
    canvas.solid(navy);
    canvas.edit()[10*64+10]=red;
    selection.press(12,11);
    selection.drag(canvas,10,10);
    check(selection.x==10 && selection.y==10 && selection.w==3 && selection.h==2,
          "Reverse selection drag uses inclusive bounds");
    selection.apply(canvas,SelectAction::Copy);
    selection.press(10,10);
    selection.drag(canvas,22,23);
    selection.drag(canvas,50,40);
    check(canvas.pixels()[10*64+10]==clearDye && canvas.pixels()[23*64+22]==navy &&
          canvas.pixels()[40*64+50]==red,"Moving a selection leaves no trail across the original artwork");
    selection.apply(canvas,SelectAction::FlipH);
    selection.apply(canvas,SelectAction::FlipV);
    check(canvas.pixels()[41*64+52]==red,"Flip horizontal and vertical reflect selected pixels");
    selection.apply(canvas,SelectAction::Rotate);
    check(selection.w==2 && selection.h==3 && canvas.pixels()[42*64+50]==red,
          "Clockwise rotation preserves the mark and swaps rectangle dimensions");
    selection.dismiss();
    pennant.solid(0);
    selection.apply(pennant,SelectAction::Paste);
    check(selection.w==3 && selection.h==2 && pennant.pixels()[selection.y*64+selection.x]==red,
          "A copied sail mark can be placed on the separate flag");
    selection.apply(pennant,SelectAction::Delete);
    check(!selection.active() && std::all_of(pennant.pixels().begin(),pennant.pixels().end(),[](auto c){return c==0;}),
          "Deleting a floating paste restores the image behind it");
    selection.apply(canvas,SelectAction::All);
    selection.apply(canvas,SelectAction::Cut);
    selection.apply(pennant,SelectAction::Paste);
    check(selection.w==36 && selection.h==36 && canvas.pixels()[0]==clearDye,
          "Oversized clipboard data is reduced to fit the flag without cropping");
    selection.press(selection.x,selection.y);
    selection.drag(pennant,63,35);
    check(selection.x==28 && selection.y==0 && pennant.pixels().size()==64*36,
          "Moving an oversized paste respects all four edges");
    selection.apply(pennant,SelectAction::All);
    selection.apply(pennant,SelectAction::Rotate);
    check(selection.w==20 && selection.h==36 && pennant.pixels().size()==64*36,
          "A rotated wide flag is contained within its original canvas");

    selection.dismiss();
    canvas.solid(navy);
    canvas.edit()[10*64+10]=red;
    canvas.edit()[10*64+11]=bareCloth;
    const auto intact=canvas;
    selection.press(10,10);
    selection.drag(canvas,13,12);
    selection.resize(canvas,1,1);
    selection.resize(canvas,4,3);
    check(canvas==intact,"Shrinking then expanding a patch recovers its original detail");
    selection.setTransparent(canvas,true);
    selection.press(10,10);
    selection.drag(canvas,30,30);
    check(canvas.pixels()[30*64+30]==red && canvas.pixels()[30*64+31]==navy,
          "Transparent movement preserves the backing under bare cloth");
    selection.resize(canvas,8,6);
    selection.apply(canvas,SelectAction::Copy);
    selection.dismiss();
    pennant.solid(0);
    selection.apply(pennant,SelectAction::Paste);
    const int corner=selection.y*64+selection.x;
    check(selection.w==8 && selection.h==6 && pennant.pixels()[corner+1]==red && pennant.pixels()[corner+2]==0,
          "Copy preserves the resized dimensions and transparent paste keeps the flag background");
    selection.setTransparent(pennant,false);
    check(pennant.pixels()[corner+2]==bareCloth,"Turning transparency off restores the unpainted pixels");
    selection.resize(pennant,0,1000);
    check(selection.w==1 && selection.h==36 && selection.y==0,"A resized flag selection is clipped to the canvas dimensions");
    selection.apply(pennant,SelectAction::Rotate);
    selection.resize(pennant,6,8);
    check(pennant.pixels()[selection.y*64+selection.x+5]==red,"A rotated reduced patch retains detail when enlarged");

    PaintProjection screen;
    screen.triangles.push_back({{0,0,1,0,0},{64,0,1,1,0},{0,64,1,0,1},0,false});
    auto hit=screen.hit(8,15,false);
    check(hit.x==8 && hit.y==15 && screen.hit(60,60,false).surface<0,
          "Flat canvas picks the exact texel and ignores the background");
    screen.triangles.push_back({{0,0,2,0,0},{64,0,4,1,0},{0,64,2,0,1},1,true});
    hit=screen.hit(16,16,true);
    check(hit.surface==1 && hit.x==25 && hit.y==7 && screen.hit(16,16,false).surface<0,
          "Perspective-correct picking follows the nearer flag and protects the sail behind it");
    check(screen.hit(64,0,true).x==63 && screen.hit(0,64,true).y==35,
          "The cloth corners remain inside the last pixel");
    const auto fine=screen.hit(16,16,true,8);
    check(fine.x==204 && fine.y==57 && std::abs(fine.fx-204.3f)<.001f &&
          std::abs(fine.fy-57.1f)<.001f && std::abs(fine.scale*8-hit.scale)<.001f &&
          screen.hit(16,16,false,8).surface<0,
          "Smooth brush coordinates track the nearer folded cloth with subpixel precision");
    check(screen.hit(64,0,true,8).fx==511 && screen.hit(0,64,true,8).fy==287,
          "The flag hem clips to the last high-resolution texel");
    x=440; y=287;
    constrainShape(Brush::Oval,190,250,x,y,288,512);
    check(x==227 && y==287,"Snapped circles on a full-size flag stop at the bottom hem");

    auto original=stencil<64>(Pattern::Kraken,PaintStyle::Ink);
    auto edited=original;
    check(edited.pixels().data()==original.pixels().data(),"Undo snapshots share untouched artwork");
    paintStroke(edited,Brush::Pencil,511,511,511,511,0,red,false,false);
    check(edited.stencilId==Pattern::Original && edited.pixels().back()==red &&
          original.stencilId==Pattern::Kraken && original.pixels().back()!=red,
          "A stroke at the far corner detaches the drawing and preserves the undo snapshot");
    const auto marked=edited;
    changeStyle(edited,PaintStyle::Wash);
    check(edited.style==PaintStyle::Wash && edited.pixels()==marked.pixels(),
          "Changing brush medium keeps a custom painting intact");
    auto preset=original;
    changeStyle(preset,PaintStyle::Wash);
    check(preset==stencil<64>(Pattern::Kraken,PaintStyle::Wash) && preset.pixels()!=original.pixels(),
          "An untouched stencil is rendered anew in the chosen medium");
    const auto washed=preset;
    changeStyle(preset,PaintStyle::Bristle);
    check(preset.pixels()!=washed.pixels() && preset.pixels()!=original.pixels() &&
          preset.width()==512 && preset.height()==512,"Bristle, Ink and Wash yield distinct full-size stencils");
    changeStyle(preset,PaintStyle::Ink);
    check(preset==original,"Returning a stencil to Ink recovers the exact illustration");
    auto custom=pennant;
    changeStyle(custom,PaintStyle::Bristle);
    check(custom.width()==512 && custom.height()==288 &&
          custom.pixels()[(selection.y*8+7)*512+(selection.x+5)*8+7]==red,
          "Changing to a smooth medium expands edited Pixel art in complete blocks");
    changeStyle(custom,PaintStyle::Pixel);
    check(custom==pennant,"A hand-painted flag survives conversion to Bristle and back");
    Painting<36> hairline;
    hairline.solid(0);
    hairline.edit().back()=0xffffff;
    changeStyle(hairline,PaintStyle::Pixel);
    check(hairline.pixels().back()==0x040404 && hairline.pixels().front()==0,
          "Pixel conversion averages a single bright texel into its own cell");

    Selection patch;
    pennant.solid(navy);
    pennant.edit().back()=red;
    patch.press(62,35);
    patch.drag(pennant,63,35);
    patch.apply(pennant,SelectAction::Copy);
    patch.dismiss();
    patch.apply(edited,SelectAction::Paste);
    patch.press(patch.x,patch.y);
    patch.drag(edited,511,511);
    check(patch.x==496 && patch.y==504 && patch.w==16 && patch.h==8 &&
          edited.pixels().back()==red && edited.pixels()[512*512-9]==navy,
          "Pixel flag artwork pastes at the same relative scale and clips at the sail corner");
    patch.apply(edited,SelectAction::Copy);
    patch.dismiss();
    patch.apply(pennant,SelectAction::Paste);
    check(patch.w==2 && patch.h==1 && pennant.pixels()[patch.y*64+patch.x+1]==red,
          "Pasting from a high-resolution sail back to Pixel restores the original dimensions");

    auto close=[](float a,float b){return std::abs(a-b)<.0001f;};
    const auto onFlag=screen.project(.4f,.2f,true,0);
    const auto uvFlag=screen.unproject(16,16,true,0);
    const auto behind=screen.unproject(16,16,false,0);
    check(onFlag && close(onFlag->x,16) && close(onFlag->y,16) && close(onFlag->invW,2.5f) &&
          uvFlag && close(uvFlag->u,.4f) && close(uvFlag->v,.2f) && close(uvFlag->invW,2.5f),
          "Continuous transforms invert perspective across the flag");
    check(behind && close(behind->u,.25f) && close(behind->v,.25f) && screen.hit(16,16,false).surface<0 &&
          !screen.project(.5f,.5f,false,3) && !screen.unproject(16,16,false,3),
          "A handle tracks only its chosen sail while brush hits respect occluders");
    const auto hem=screen.unproject(64,0,true,0);
    check(hem && hem->u==1 && hem->v==0 && !screen.project(2,0,true,0) && !screen.unproject(-64,0,true,0),
          "Edges retain exact normalized coordinates and extrapolation stops at the eye plane");

    PaintProjection jib;
    jib.triangles.push_back({{10,5,1,0,0},{10,85,1,0,1},{130,85,1,1,1},jibIndex,false});
    const auto cornerPoint=jib.project(1,0,false,jibIndex);
    const auto outside=jib.unproject(-20,125,false,jibIndex);
    check(cornerPoint && close(cornerPoint->x,130) && close(cornerPoint->y,5) &&
          jib.hit(130,5,false,8,jibIndex).surface<0 && outside && close(outside->u,-.25f) && close(outside->v,1.5f),
          "A rectangular transform can reach the missing corner of a triangular jib and move beyond it");
    const auto diagonal=jib.dragEdge(130,5,false,8,jibIndex,jibIndex);
    const auto jibCorner=jib.dragEdge(-20,125,false,8,jibIndex,jibIndex);
    const auto flagHem=screen.dragEdge(0,85,true,8,0,1);
    check(diagonal.x==256 && diagonal.y==256 && jibCorner.x==0 && jibCorner.y==511 &&
          flagHem.surface==1 && flagHem.x==0 && flagHem.y==287 && flagHem.fy==287,
          "Overshooting an active drag clips to the jib diagonal or the full-resolution flag hem");
    check(screen.dragEdge(16,16,false,8,0,0).surface<0 && screen.dragEdge(0,85,true,8,0,-1).surface<0,
          "An overshoot cannot start a stroke or bypass a nearer piece of cloth");

    PaintProjection folded;
    folded.triangles.push_back({{0,0,1,0,0},{100,0,1,.5f,0},{100,100,1,.5f,1},1,false});
    folded.triangles.push_back({{100,0,1,.5f,0},{250,0,1,1,0},{250,100,1,1,1},1,false});
    const auto outer=folded.project(1.2f,.5f,false,1);
    const auto back=folded.unproject(310,50,false,1);
    check(outer && back && close(outer->x,310) && close(back->u,1.2f) && close(back->v,.5f),
          "Off-cloth handles extend the nearest edge's local slope");
    folded.triangles.push_back({{0,0,2,.5f,0},{100,0,2,1,0},{100,100,2,1,1},1,false});
    const auto fold=folded.unproject(80,40,false,1);
    check(fold && close(fold->u,.9f) && close(fold->invW,2),
          "Overlapping folds choose the nearest part of the selected cloth");

    PaintProjection unusable;
    const float nan=std::numeric_limits<float>::quiet_NaN();
    unusable.triangles.push_back({{0,0,1,0,0},{1,1,1,0,1},{2,2,1,1,1},0,false});
    unusable.triangles.push_back({{0,0,1,0,0},{1,0,0,0,1},{2,2,1,1,1},0,false});
    unusable.triangles.push_back({{0,0,1,0,0},{1,0,1,0,1},{2,2,1,nan,1},0,false});
    check(!unusable.project(.5f,.5f,false,0) && !unusable.unproject(.5f,.5f,false,0) &&
          !screen.project(nan,.5f,false,0) && !screen.unproject(16,nan,true,0),
          "Nonfinite or edge-on geometry cannot produce a transform");
    return failures==0 ? 0 : 1;
}
