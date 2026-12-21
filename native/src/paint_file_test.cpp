// No display required. Exercise the same SDL PNG codec and exclusive
// creation mode used by the shipwright in a private test directory.
#include "paint_png.hpp"
#include "layer_raster.hpp"
#include <cstdio>
#include <filesystem>

int main() {
    using namespace shipyard;
    namespace fs=std::filesystem;
    const auto dir="paint-check-"+std::to_string(SDL_GetTicksNS());
    if (!fs::create_directory(dir)) return 1;
    const auto sail=dir+"/sails.png", flag=dir+"/flag.png", sample=dir+"/sample.png";
    int failed=0;
    auto check=[&](bool ok,const char* label) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
        if (!ok) ++failed;
    };
    auto dimensions=[](const std::string& path,int width,int height) {
        png::Surface decoded(SDL_LoadPNG(path.c_str()),SDL_DestroySurface);
        return decoded && decoded->w==width && decoded->h==height;
    };
    sea::Paint art;
    art.sails[2].current()=stencil<64>(Pattern::Sunset);
    art.flag.current()=stencil<36>(Pattern::Cross);
    art.sails[2].current().edit().front()=0x010204;
    art.flag.current().edit().back()=0x2d78f2;
    std::string error;
    check(png::save(sail,art,false,2,error) && png::save(flag,art,true,2,error),"Export sails and flag to different files");
    check(!png::save(sail,art,true,2,error) && !error.empty(),"Refuse to overwrite a previous image");
    sea::Paint read;
    check(dimensions(sail,512,512) && png::load(sail,read,false,2,0,error) &&
          read.sails[2].current()==art.sails[2].current() && !read.flag.current().painted(),
          "All 512 x 512 Ink sail pixels survive export, with flag untouched");
    check(dimensions(flag,512,288) && png::load(flag,read,true,2,0,error) && read==art,
          "All 512 x 288 Ink flag pixels survive export, with sails untouched");
    {
        auto protectedArt=read;
        auto& layer=protectedArt.flag.selected();
        LayerRaster source;
        source.capture(layer.image);
        layer.place(source,{-200,32,512,288,0});
        layer.locked=true;
        const auto snapshot=protectedArt;
        check(layer.placement && !png::canImport(protectedArt,true,2,0) &&
              !png::load(sail,protectedArt,true,2,0,error) && !error.empty() && protectedArt==snapshot,
              "A locked flag keeps its off-cloth artwork and placement during import");
        layer.locked=false;
        check(png::load(flag,protectedArt,true,2,0,error) && !layer.placement && protectedArt==read,
              "Unlocking the flag allows an intentional PNG replacement");
    }

    // PNG stores RGB. Each destination keeps its chosen medium on import.
    auto roundTrip=[&](sea::PaintStyle sails,sea::PaintStyle colors,int width,int flagWidth) {
        sea::Paint source,copy;
        source.sails[2].current()=stencil<64>(Pattern::Cross,sails);
        source.flag.current()=stencil<36>(Pattern::Cross,colors);
        source.sails[2].current().edit().back()=0x8372de;
        source.flag.current().edit().front()=0x1d0d54;
        copy.sails[2].current().style=sails;
        copy.flag.current().style=colors;
        const bool ok=png::save(sample,source,false,2,error) && dimensions(sample,width,width) &&
            png::load(sample,copy,false,2,0,error) && copy.sails[2].current()==source.sails[2].current() && !copy.flag.current().painted() &&
            fs::remove(sample) && png::save(sample,source,true,2,error) &&
            dimensions(sample,flagWidth,flagWidth*9/16) && png::load(sample,copy,true,2,0,error) && copy==source;
        fs::remove(sample);
        return ok;
    };
    using sea::PaintStyle;
    check(roundTrip(PaintStyle::Pixel,PaintStyle::Pixel,64,64),
          "Pixel PNGs retain the 64 x 64 sail and 64 x 36 flag grids");
    check(roundTrip(PaintStyle::Wash,PaintStyle::Pixel,512,64),
          "A 512 x 512 Wash sail and 64 x 36 Pixel flag keep separate resolutions");
    check(roundTrip(PaintStyle::Pixel,PaintStyle::Bristle,64,512),
          "A 64 x 64 Pixel sail and 512 x 288 Bristle flag keep separate resolutions");

    const auto before=read;
    check(!png::load(sample,read,true,2,0,error) && read==before,"A missing image keeps the current drawing");
    const Uint8 oversized[]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R',0,1,0,0,0,1,0,0};
    check(SDL_SaveFile(sample.c_str(),oversized,sizeof(oversized)) &&
          !png::load(sample,read,false,2,0,error) && read==before,"Refuse oversized input before decoding");
    check(SDL_SaveFile(sample.c_str(),"bad",3) && !png::load(sample,read,true,2,0,error) &&
          read==before,"Malformed data cannot replace a design");

    png::Surface image(SDL_CreateSurface(2,1,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
    check(image && SDL_WriteSurfacePixel(image.get(),0,0,0,0,0,0) &&
          SDL_WriteSurfacePixel(image.get(),1,0,0x14,0xba,0x3a,0xff) &&
          SDL_SavePNG(image.get(),sample.c_str()) && png::load(sample,read,true,2,0,error) &&
          read.flag.current().pixels().front()==sea::clearDye && read.flag.current().pixels().back()==0x14ba3a &&
          read.sails[2].current()==before.sails[2].current(),"Fit a small image and leave transparent pixels clear");
    // Place the same translucent decal in a separate layer on the jib.
    // Other sails, the flag and the layers below the decal must survive.
    constexpr int jib=sea::jibIndex;
    auto& stack=read.sails[jib];
    stack.current().solid(0x493185);
    const auto base=stack.current();
    if (!stack.add()) return 1;
    stack.layers[0].locked=true;
    check(SDL_WriteSurfacePixel(image.get(),0,0,255,0,0,0) &&
          SDL_WriteSurfacePixel(image.get(),1,0,0,255,0,127) && SDL_SavePNG(image.get(),sample.c_str()) &&
          png::load(sample,read,false,jib,1,error) && stack.current().pixels().front()==sea::clearDye &&
          stack.current().pixels().back()==0x8000ff00 && stack.layers[0].image==base &&
          read.sails[0]==before.sails[0] && read.sails[2]==before.sails[2],
          "A translucent PNG replaces only the active jib layer above a locked base");
    const auto decal=stack.current();
    stack.select(0,false,true);
    check(stack.active==1 && !png::canImport(read,false,jib,1) && !png::load(sail,read,false,jib,1,error) &&
          error.starts_with("Select one") && stack.layers[0].image==base && stack.current()==decal,
          "A range selection rejects PNG replacement and explains how to select a target");
    stack.select(1);
    stack.layers[1].visible=false;
    check(!png::load(sail,read,false,jib,1,error) && stack.current()==decal,"A hidden layer rejects imports");
    stack.layers[1].visible=true;
    stack.layers[1].opacity=0;
    check(!png::load(sail,read,false,jib,1,error) && stack.current()==decal,"A zero-opacity layer rejects imports");
    stack.layers[1].opacity=50;
    check(!png::load(sail,read,false,jib,0,error) && !png::load(sail,read,false,-1,1,error) &&
          stack.layers[0].image==base && stack.current()==decal,"A stale layer or sail index rejects imports");
    stack.selected().locked=true;
    check(!png::canImport(read,false,jib,1) && !png::load(sail,read,false,jib,1,error) &&
          stack.current()==decal && stack.selected().locked,"A locked jib decal rejects PNG replacement");
    if (!stack.add()) return 1;
    stack.current().solid(0xace517);
    stack.layers[2].visible=false;
    stack.layers[1].group=stack.layers[2].group=1;
    stack.groups[1].locked=true;
    const auto compositePath=dir+"/jib.png";
    sea::Paint flattened;
    check(png::save(compositePath,read,false,jib,error) && png::load(compositePath,flattened,false,1,0,error) &&
          flattened.sails[1].current().pixels().front()==0x493185 &&
          flattened.sails[1].current().pixels().back()==overDye(0x493185,0x8000ff00,.5f) &&
          !flattened.sails[jib].current().painted() && !flattened.sails[2].current().painted(),
          "Jib export includes visible locked layers and loads on a different square sail");
    fs::remove(compositePath);
    stack.groups[1].visible=false;
    check(png::save(compositePath,read,false,jib,error) && png::load(compositePath,flattened,false,1,0,error) &&
          flattened.sails[1].current()==base && stack.layers[1].visible && stack.layers[1].image==decal,
          "Hiding a group removes it from PNG exports without changing its layers");
    fs::remove(compositePath);

    png::Surface border(SDL_CreateSurface(128,36,SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
    if (!border) return 1;
    for (int y=0;y<border->h;++y) for (int x=0;x<border->w;++x)
        if (!SDL_WriteSurfacePixel(border.get(),x,y,x%2?0:255,x%2?255:0,0,x%2?255:0)) return 1;
    read.flag.setStyle(PaintStyle::Pixel);
    const auto behind=read.flag.current();
    if (!read.flag.add()) return 1;
    read.flag.layers[0].group=read.flag.layers[1].group=1;
    check(!png::load(sail,read,true,0,1,error) && read.flag.layers[0].image==behind,
          "Importing into a whole group is blocked until a single layer is chosen");
    read.flag.select(1,false,false,true);
    auto& group=read.flag.groups[1];
    group.locked=true;
    const auto empty=read.flag.current();
    check(!png::canImport(read,true,0,1) && !png::load(sail,read,true,0,1,error) &&
          error.find("group")!=std::string::npos && read.flag.current()==empty,
          "A group lock prevents replacing a member even when selected alone");
    group.locked=false;
    group.visible=false;
    check(!png::canImport(read,true,0,1) && !png::load(sail,read,true,0,1,error) &&
          error.find("group")!=std::string::npos && read.flag.current()==empty,
          "A hidden group prevents importing into an individually visible member");
    group.visible=true;
    group.collapsed=true;
    check(SDL_SavePNG(border.get(),sample.c_str()) && png::load(sample,read,true,0,1,error) &&
          read.flag.layers[0].image==behind && read.flag.current().pixels().front()==0x7f00ff00 &&
          read.flag.current().pixels().back()==0x7f00ff00,
          "Shrinking transparent red beside opaque green produces half-opacity green without a red fringe");
    fs::remove(sail);
    fs::remove(flag);
    fs::remove(sample);
    fs::remove(dir);
    return failed ? 1 : 0;
}
