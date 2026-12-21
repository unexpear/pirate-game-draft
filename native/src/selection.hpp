// A selection is a rectangle in the cloth's texture space. Keep a clean
// backing image while the selection floats so dragging never leaves a trail.
#pragma once
#include "paint_tools.hpp"

namespace shipyard {
enum class PaintMode { Draw, Select, Text };
enum class SelectAction { None, All, Copy, Cut, Paste, Delete, FlipH, FlipV, Rotate, Done };

struct Selection {
    struct Patch {
        int w=0,h=0;
        std::vector<uint32_t> pixels;
        bool empty() const {return pixels.empty();}
    };
    int x=0,y=0,w=0,h=0;
    Patch clipboard;
    int clipboardScale=1;
    bool transparent=false;
    bool active() const {return w>0 && h>0;}
    bool contains(int cx,int cy) const {
        return cx>=x && cy>=y && cx<x+w && cy<y+h;
    }
    void dismiss() {
        w=h=0;
        floating={};
        background.clear();
    }

    void press(int cx,int cy) {
        moving=contains(cx,cy);
        if (moving) {
            anchorX=cx-x;
            anchorY=cy-y;
        } else {
            dismiss();
            x=anchorX=cx;
            y=anchorY=cy;
            w=h=1;
        }
    }

    template<int Rows>
    void drag(sea::Painting<Rows>& cloth,int cx,int cy) {
        if (!moving) {
            x=std::min(anchorX,cx);
            y=std::min(anchorY,cy);
            w=std::abs(anchorX-cx)+1;
            h=std::abs(anchorY-cy)+1;
            return;
        }
        const int nx=std::clamp(cx-anchorX,0,cloth.width()-w), ny=std::clamp(cy-anchorY,0,cloth.height()-h);
        if (nx==x && ny==y) return;
        lift(cloth);
        x=nx;
        y=ny;
        lay(cloth);
    }

    template<int Rows>
    void resize(sea::Painting<Rows>& cloth,int newWidth,int newHeight) {
        if (!active()) return;
        newWidth=std::clamp(newWidth,1,cloth.width());
        newHeight=std::clamp(newHeight,1,cloth.height());
        if (w==newWidth && h==newHeight) return;
        lift(cloth);
        x=std::clamp(x+w/2-newWidth/2,0,cloth.width()-newWidth);
        y=std::clamp(y+h/2-newHeight/2,0,cloth.height()-newHeight);
        w=newWidth;
        h=newHeight;
        lay(cloth);
    }

    template<int Rows>
    void setTransparent(sea::Painting<Rows>& cloth,bool enabled) {
        transparent=enabled;
        if (active() && !floating.empty()) lay(cloth);
    }

    template<int Rows>
    void apply(sea::Painting<Rows>& cloth,SelectAction action) {
        if (action==SelectAction::None) return;
        if (action==SelectAction::Done || action==SelectAction::All) {
            dismiss();
            if (action==SelectAction::All) {
                x=y=0;
                w=cloth.width();
                h=cloth.height();
            }
            return;
        }
        if (action==SelectAction::Paste) {
            if (clipboard.empty()) return;
            background=read(cloth);
            floating=clipboard;
            fit(cloth.width(),cloth.height(),
                std::max(1,floating.w*cloth.scale()/clipboardScale),
                std::max(1,floating.h*cloth.scale()/clipboardScale));
            x=(cloth.width()-w)/2;
            y=(cloth.height()-h)/2;
            lay(cloth);
            return;
        }
        if (!active()) return;
        lift(cloth);
        if (action==SelectAction::Copy || action==SelectAction::Cut) {
            clipboardScale=cloth.scale();
            clipboard={w,h,{}};
            clipboard.pixels.reserve(w*h);
            for (int j=0; j<h; ++j) for (int i=0; i<w; ++i)
                clipboard.pixels.push_back(sample(i,j));
        }
        if (action==SelectAction::Copy) return;
        if (action==SelectAction::Cut || action==SelectAction::Delete) {
            cloth.edit()=std::move(background);
            dismiss();
            return;
        }
        const bool turn=action==SelectAction::Rotate;
        const int sw=floating.w,sh=floating.h;
        Patch dst{turn?sh:sw,turn?sw:sh,{}};
        dst.pixels.resize(sw*sh);
        for (int j=0; j<sh; ++j) for (int i=0; i<sw; ++i) {
            int dx=turn ? sh-1-j : action==SelectAction::FlipH ? sw-1-i : i;
            int dy=turn ? i : action==SelectAction::FlipV ? sh-1-j : j;
            dst.pixels[dy*dst.w+dx]=floating.pixels[j*sw+i];
        }
        const int midX=x+w/2,midY=y+h/2;
        floating=std::move(dst);
        if (turn) fit(cloth.width(),cloth.height(),h,w);
        x=std::clamp(midX-w/2,0,cloth.width()-w);
        y=std::clamp(midY-h/2,0,cloth.height()-h);
        lay(cloth);
    }

private:
    bool moving=false;
    int anchorX=0,anchorY=0;
    Patch floating;
    std::vector<uint32_t> background;

    template<int Rows>
    static auto read(const sea::Painting<Rows>& cloth) {
        return picture(cloth).pixels();
    }
    template<int Rows>
    void lift(const sea::Painting<Rows>& cloth) {
        if (!floating.empty()) return;
        background=read(cloth);
        floating={w,h,{}};
        floating.pixels.reserve(w*h);
        for (int j=0; j<h; ++j) for (int i=0; i<w; ++i) {
            auto& pixel=background[(y+j)*cloth.width()+x+i];
            floating.pixels.push_back(pixel);
            pixel=sea::clearDye;
        }
    }
    // Keep the lifted pixels at their original resolution. Repeated size
    // changes sample the source directly, even after a flip or turn.
    uint32_t sample(int i,int j,bool skipBare=false) const {
        const int sx=(2*i+1)*floating.w/(2*w);
        const int sy=(2*j+1)*floating.h/(2*h);
        auto readPixel=[&](int col,int row) {
            const auto color=floating.pixels[row*floating.w+col];
            return skipBare && color==sea::bareCloth ? sea::clearDye : color;
        };
        if (w>=floating.w && h>=floating.h) return readPixel(sx,sy);

        // Shrinking uses the covered area of every source pixel. Enlarge
        // on the other axis by nearest centre to preserve pixel artwork.
        const int x0=w<floating.w ? i*floating.w : sx*w;
        const int x1=w<floating.w ? (i+1)*floating.w : (sx+1)*w;
        const int y0=h<floating.h ? j*floating.h : sy*h;
        const int y1=h<floating.h ? (j+1)*floating.h : (sy+1)*h;
        DyeAverage average;
        for (int row=y0/h;row*h<y1;++row) {
            const int dy=std::min(y1,(row+1)*h)-std::max(y0,row*h);
            for (int col=x0/w;col*w<x1;++col) {
                const int dx=std::min(x1,(col+1)*w)-std::max(x0,col*w);
                average.add(readPixel(col,row),dx*dy);
            }
        }
        return average.result();
    }

    template<int Rows>
    void lay(sea::Painting<Rows>& cloth) const {
        auto& cells=cloth.edit();
        cells=background;
        for (int j=0; j<h; ++j) for (int i=0; i<w; ++i) {
            auto& pixel=cells[(y+j)*cloth.width()+x+i];
            pixel=overDye(pixel,sample(i,j,transparent),1);
        }
    }

    // Preserve aspect ratio when pasting a tall sail design onto a short
    // flag, or when a quarter-turn exceeds the available height.
    void fit(int columns,int rows,int width,int height) {
        const float factor=std::min({1.f,float(columns)/width,float(rows)/height});
        w=std::clamp(int(std::round(width*factor)),1,columns);
        h=std::clamp(int(std::round(height*factor)),1,rows);
    }
};
} // namespace shipyard
