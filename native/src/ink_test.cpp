// Exercise the smooth painter without a GPU, window or shader compilation.
#include "ink.hpp"
#include "selection.hpp"
#include <cstdio>

int main() {
    using namespace shipyard;
    using sea::PaintStyle;
    int failed=0;
    auto check=[&](bool ok,const char* name) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",name);
        if (!ok) ++failed;
    };
    constexpr int w=512,h=288;
    constexpr uint32_t white=0xffffff;
    const std::vector<uint32_t> blank(w*h,0);
    auto art=blank;
    InkStroke stroke;
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Pencil,0,9.25f,511,9.25f,50,white,false,false,0,100);
    bool clean=true;
    for (int x=0;x<w;++x)
        clean &= art[8*w+x]==0 && art[9*w+x]==0xbfbfbf && art[10*w+x]==0x404040 && art[11*w+x]==0;
    check(clean,"Subpixel pencil positions share coverage across neighbouring pixels");
    art=blank;
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Paint,0,0,511,287,12,white,false,false,0,100);
    bool continuous=true;
    for (int x=0;x<w;++x)
        continuous &= art[int(std::round(x*287.f/511))*w+x]==white;
    check(continuous,"One fast drag covers a full flag diagonal with no missing samples");

    art=blank;
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Paint,30,70,350,70,23,white,true,false,0,50);
    stroke.line(art,PaintStyle::Ink,Brush::Paint,350,70,105,70,23,white,true,false,0,50);
    check(art[70*w+150]==0x808080 && art[70*w+255]==0x808080 && art[70*w+476]==0x808080,
          "Mirror joins and retracing preserve one coat of opacity");
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Paint,150,70,150,70,23,white,false,false,0,50);
    check(art[70*w+150]==0xc0c0c0,"A separate press adds a second coat");
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Bristle,Brush::Erase,150,70,150,70,20,0,false,false,8,100);
    check(art[70*w+150]==sea::clearDye && art[70*w+151]==sea::clearDye,
          "Eraser opens the active layer even with a textured tip selected");

    constexpr uint32_t red=0xff0000,blue=0x0000ff,halfRed=0x7fff0000,halfBlue=0x7f0000ff;
    check(overDye(sea::clearDye,red,.5f)==halfRed && overDye(blue,halfRed,1)==0x80007f &&
          overDye(halfBlue,halfRed,1)==0x3faa0055 && overDye(halfBlue,sea::clearDye,1)==halfBlue,
          "Source over keeps straight color through clear, opaque and translucent backgrounds");
    check(eraseDye(halfRed,.5f)==0xbfff0000 && eraseDye(red,1)==sea::clearDye &&
          eraseDye(halfBlue,0)==halfBlue,"Partial erasure changes only the alpha of existing marks");
    art.assign(w*h,sea::clearDye);
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Pencil,0,9.25f,511,9.25f,1,red,false,false,0,100);
    check(art[9*w]==0x40ff0000 && art[10*w]==0xbfff0000 && art[11*w]==sea::clearDye,
          "Feathered edges store coverage rather than mixing with a canvas color");
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Erase,1,10,300,10,3,blue,true,false,0,50);
    check(art[10*w+255]==0xdfff0000 && art[10*w+256]==0xdfff0000,
          "Overlapping mirrored erasers reduce layer opacity once per drag");

    sea::Painting<64> jib;
    jib.stencilId=Pattern::Plain;
    const auto& cloth=picture(jib);
    check(cloth.pixels().size()==512*512 && cloth.stencilId==Pattern::Plain &&
          std::all_of(cloth.pixels().begin(),cloth.pixels().end(),[](auto c){return c==sea::bareCloth;}) &&
          picture(jib).pixels().data()==cloth.pixels().data(),"The blank jib reuses its own plain cloth");
    sea::Painting<36> layer;
    layer.solid(sea::clearDye);
    layer.edit().front()=red;
    changeStyle(layer,PaintStyle::Pixel);
    check(layer.pixels()[0]==0xfbff0000 && layer.pixels()[1]==sea::clearDye,
          "A one-texel line reduced onto a clear layer keeps its full pigment color");
    layer.solid(sea::clearDye);
    paintStroke(layer,Brush::Paint,0,0,40,0,2,red,true,false,0,50);
    paintStroke(layer,Brush::Erase,0,0,40,0,2,0,true,false,0,50);
    check(layer.pixels()[32]==0xbfff0000 && layer.pixels()[63]==0xbfff0000,
          "Pixel brushes and erasers keep fractional alpha across mirror joins");
    layer.solid(sea::clearDye);
    for (int y=0;y<layer.height();++y)
        std::fill_n(layer.edit().begin()+64*y+32,32,halfRed);
    paintStroke(layer,Brush::Fill,4,1,4,1,0,red,true,false,0,50);
    check(layer.pixels()[0]==halfRed && layer.pixels()[63]==0x3fff0000,
          "A mirrored fill cannot flood back into a newly matching adjacent region");
    layer.solid(sea::clearDye);
    layer.edit()[0]=halfRed;
    layer.edit()[10]=halfBlue;
    layer.edit()[11]=blue;
    Selection patch;
    patch.press(0,0);
    patch.drag(layer,1,0);
    patch.press(0,0);
    patch.drag(layer,10,0);
    check(layer.pixels()[0]==sea::clearDye && layer.pixels()[10]==0x3faa0055 && layer.pixels()[11]==blue,
          "Lifting and moving a translucent selection reveals the layer below and blends the destination");
    patch.resize(layer,1,1);
    check(layer.pixels()[11]==0x4000bf && layer.pixels()[10]==halfBlue,
          "Reducing a transparent selection blends by coverage and leaves no dark fringe");
    patch.apply(layer,SelectAction::Delete);
    check(layer.pixels()[11]==blue && layer.pixels()[0]==sea::clearDye,
          "Deleting a floating selection preserves the artwork behind it");

    art=blank;
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Ink,Brush::Box,210,150,62,37,8,white,false,false,0,100);
    check(art[37*w+62]==white && art[50*w+100]==0 && art[36*w+62]==0,
          "Reverse-dragged rectangles retain their exact outside bounds");
    stroke.line(art,PaintStyle::Ink,Brush::Oval,50,50,150,100,4,white,false,false,0,100);
    check(art[75*w+100]==0 && art[50*w+100]==white && art[37*w+62]==0 &&
          std::any_of(art.begin(),art.end(),[](auto c){return c && c<white;}),
          "An ellipse has an open centre, feathered outline and clean preview");
    stroke.line(art,PaintStyle::Ink,Brush::Oval,150,100,50,50,4,white,false,true,0,100);
    check(art[75*w+100]==white && art[50*w+50]==0,"Filled ellipses respect both axes");
    stroke.line(art,PaintStyle::Ink,Brush::Line,511,287,511,287,9,white,true,false,0,100);
    check(art.back()==white && art[(h-1)*w]==white && art.front()==0 && art[75*w+100]==0,
          "Single dots clip at the hem and mirror to the opposite corner");

    constexpr int tw=128,th=48;
    std::vector<std::vector<uint32_t>> results;
    bool mirrored=true, visible=true, distinct=true;
    for (auto style:{PaintStyle::Ink,PaintStyle::Wash,PaintStyle::Bristle}) {
        for (int tip=0;tip<int(std::size(brushTips));++tip) {
            std::vector<uint32_t> patch(tw*th);
            stroke.start(patch,tw,th);
            stroke.line(patch,style,Brush::Paint,1,7,55,24,24,white,true,false,tip,90);
            for (int y=0;y<th;++y) for (int x=0;x<tw/2;++x)
                mirrored &= patch[y*tw+x]==patch[y*tw+tw-1-x];
            visible &= std::count_if(patch.begin(),patch.end(),[](auto c){return c>0;})>100;
            distinct &= std::find(results.begin(),results.end(),patch)==results.end();
            results.push_back(std::move(patch));
        }
    }
    check(mirrored && visible,"All 27 brush and medium combinations mirror grain and deposit visible dye");
    check(distinct,"Each brush and medium combination has its own footprint");
    art=blank;
    stroke.start(art,w,h);
    bool marked=true;
    for (int x=1;x<w;x+=4) {
        stroke.line(art,PaintStyle::Ink,Brush::Paint,float(x),2,float(x),2,1,white,false,false,8,100);
        marked &= art[2*w+x]!=0;
    }
    check(marked,"Even single-pixel spray taps register on the cloth");
    art=blank;
    stroke.start(art,w,h);
    stroke.line(art,PaintStyle::Wash,Brush::Paint,40,65,400,65,44,white,false,false,0,100);
    auto wash=art;
    art=blank;
    stroke.start(art,w,h);
    for (int i=40;i<400;i+=30)
        stroke.line(art,PaintStyle::Wash,Brush::Paint,float(i),65,float(i+30),65,44,white,false,false,0,100);
    int rim=0,body=0;
    for (int x=45;x<395;++x) {
        rim+=art[45*w+x]&255;
        body+=art[65*w+x]&255;
    }
    check(art==wash && rim>body,"Watercolor pools only at the outer rim, independent of input sampling");
    return failed ? 1 : 0;
}
