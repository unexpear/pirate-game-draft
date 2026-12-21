// PNGs replace one layer on import and capture all visible layers on export.
// No renderer or open window is required.
#pragma once

#include "paint_tools.hpp"
#include <SDL3/SDL.h>
#include <memory>

namespace shipyard::png {
using Surface=std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)>;

template<int Rows>
void sample(const SDL_Surface& image,sea::Painting<Rows>& design) {
    const int cols=design.width(),rows=design.height();
    // Filter with premultiplied alpha so clear margins around a mark
    // cannot bleed their hidden color into a layer below it.
    auto& cells=design.edit();
    for (int row=0;row<rows;++row) for (int col=0;col<cols;++col) {
        const int x0=col*image.w/cols, x1=std::max(x0+1,(col+1)*image.w/cols);
        const int y0=row*image.h/rows, y1=std::max(y0+1,(row+1)*image.h/rows);
        DyeAverage area;
        for (int y=y0;y<y1;++y) {
            auto pixel=static_cast<const Uint8*>(image.pixels)+y*image.pitch+4*x0;
            for (int x=x0;x<x1;++x,pixel+=4) {
                area.add(((255u-pixel[3])<<24)|(uint32_t(pixel[0])<<16)|
                         (uint32_t(pixel[1])<<8)|pixel[2]);
            }
        }
        cells[row*cols+col]=area.result();
    }
}

struct ImportIssue {
    const char* status="";
    const char* detail=nullptr;
};

// Recheck these conditions when a drop or a native dialog completes.
inline ImportIssue importIssue(const sea::Paint& art,bool flag,int sail,int layer) {
    const ImportIssue missing{"canceled","Import canceled because the selected layer changed."};
    auto check=[&](const auto& stack)->ImportIssue {
        if (layer<0 || layer>=int(stack.layers.size()) || stack.active!=layer) return missing;
        if (stack.count()!=1) return {"select one","Select one layer to replace with a PNG."};
        if (stack.locked(layer)) {
            if (!stack.selected().locked) return {"locked","Unlock this layer's group before importing a PNG."};
            return {"locked","Unlock this layer or select another before importing a PNG."};
        }
        if (!stack.visible(layer) && stack.selected().visible)
            return {"hidden","Show this layer's group before importing a PNG."};
        if (!stack.editable()) return {"hidden","Choose a visible layer with opacity above zero."};
        return {};
    };
    if (flag) return check(art.flag);
    if (sail<0 || sail>sea::jibIndex) return missing;
    return check(art.sails[sail]);
}

inline bool canImport(const sea::Paint& art,bool flag,int sail,int layer) {
    return !importIssue(art,flag,sail,layer).detail;
}

inline bool load(const std::string& path,sea::Paint& art,bool flag,int sail,int layer,std::string& error) {
    if (const auto issue=importIssue(art,flag,sail,layer); issue.detail) {
        error=issue.detail;
        return false;
    }
    // Bound the input and decoded dimensions before allocating pixel data.
    std::unique_ptr<SDL_IOStream,decltype(&SDL_CloseIO)> in(SDL_IOFromFile(path.c_str(),"rb"),SDL_CloseIO);
    if (!in) { error="Could not open the image."; return false; }
    const auto size=SDL_GetIOSize(in.get());
    if (size<0 || size>32*1024*1024) { error="Choose a PNG under 32 MiB."; return false; }
    constexpr Uint8 pngHeader[]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    Uint8 bytes[sizeof(pngHeader)]{};
    Uint32 w=0,h=0;
    if (SDL_ReadIO(in.get(),bytes,sizeof(bytes))!=sizeof(bytes) ||
        SDL_memcmp(bytes,pngHeader,sizeof(bytes))!=0 ||
        !SDL_ReadU32BE(in.get(),&w) || !SDL_ReadU32BE(in.get(),&h) ||
        !w || !h || SDL_SeekIO(in.get(),0,SDL_IO_SEEK_SET)<0) {
        error="Choose a valid PNG image.";
        return false;
    }
    if (w>8192 || h>8192 || w*h>4096*4096) {
        error="Choose an image up to 16 megapixels, at most 8192 pixels on either axis.";
        return false;
    }
    Surface image(SDL_LoadPNG_IO(in.get(),false),SDL_DestroySurface);
    if (!image || image->w!=int(w) || image->h!=int(h)) {
        error="The PNG could not be decoded.";
        return false;
    }
    if (image->format!=SDL_PIXELFORMAT_RGBA32)
        image.reset(SDL_ConvertSurface(image.get(),SDL_PIXELFORMAT_RGBA32));
    if (!image) { error="Could not convert the PNG to RGB."; return false; }
    auto replace=[&](auto& stack) {
        stack.selected().placement.reset();
        sample(*image,stack.current());
    };
    if (flag) replace(art.flag);
    else replace(art.sails[sail]);
    error.clear();
    return true;
}

template<int Rows>
Surface raster(const sea::Painting<Rows>& design) {
    Surface image(SDL_CreateSurface(design.width(),design.height(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
    if (!image) return image;
    const auto& cells=picture(design).pixels();
    for (int y=0;y<design.height();++y) {
        auto pixel=static_cast<Uint8*>(image->pixels)+image->pitch*y;
        for (int x=0;x<design.width();++x,pixel+=4) {
            const auto rgb=cells[y*design.width()+x];
            pixel[0]=Uint8(rgb>>16);
            pixel[1]=Uint8(rgb>>8);
            pixel[2]=Uint8(rgb);
            pixel[3]=255;
        }
    }
    return image;
}

inline bool save(const std::string& path,const sea::Paint& art,bool flag,int sail,std::string& error) {
    if (!flag && (sail<0 || sail>sea::jibIndex)) { error="Choose an available sail."; return false; }
    auto image=flag ? raster(art.flag.composite()) : raster(art.sails[sail].composite());
    if (!image) { error="Could not prepare the PNG."; return false; }
    // Exclusive creation also protects files if a picker skipped its
    // overwrite prompt or the .png suffix was appended after selection.
    auto out=SDL_IOFromFile(path.c_str(),"wbx");
    if (!out) {
        error=SDL_GetPathInfo(path.c_str(),nullptr) ? "This file exists. Choose a new PNG name."
                                                    : "Could not create the file in this folder.";
        return false;
    }
    if (!SDL_SavePNG_IO(image.get(),out,true)) {
        SDL_RemovePath(path.c_str());
        error="Could not write the PNG.";
        return false;
    }
    error.clear();
    return true;
}
} // namespace shipyard::png
