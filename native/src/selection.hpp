// A selection is a mask in the cloth's texture space. Keep a clean backing
// image while the selection floats so dragging never leaves a trail.
#pragma once
#include "color_region.hpp"
#include "paint_tools.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shipyard {
enum class PaintMode { Draw, Select, Text };
enum class SelectionShape { Rectangle, Ellipse, Lasso, Wand };
enum class SelectAction { None, All, Copy, Cut, Paste, Delete, FlipH, FlipV, Rotate, Done, Invert };

struct Selection {
    struct Patch {
        int w=0,h=0;
        std::vector<uint32_t> pixels;
        std::vector<uint8_t> mask;
        bool empty() const {return pixels.empty();}
    };
    int x=0,y=0,w=0,h=0;
    SelectionShape shape=SelectionShape::Rectangle;
    int tolerance=0;
    bool contiguous=true;
    uint64_t revision=0;
    Patch clipboard;
    int clipboardScale=1;
    bool transparent=false;
    std::string encodeState(int columns,int rows,bool jib) const;
    bool decodeState(std::string_view bytes,int columns,int rows,bool jib);

    // Autosave checks this every frame. Clipboard edits outlive dismissal,
    // while transient pointer tracking and a redundant dismiss do not count.
    struct Stamp {
        SelectionShape shape=SelectionShape::Rectangle;
        int tolerance=0;
        bool contiguous=true,transparent=false,floating=false;
        int x=0,y=0,w=0,h=0;
        uint64_t outline=0,clipboard=0;
        bool operator==(const Stamp&) const=default;
    };
    Stamp stamp() const {
        return {shape,tolerance,contiguous,transparent,!floating.empty(),
                active()?x:0,active()?y:0,w,h,active()?revision:0,clipboard.empty()?0:clipboardRevision};
    }
    bool active() const {return w>0 && h>0;}
    // History accounts for decoded storage in RGBA pixels, including
    // masks that occupy one byte per texel once unpacked.
    size_t pixelCost() const {
        const size_t masks=bits.size()+floating.mask.size()+clipboard.mask.size();
        return background.size()+floating.pixels.size()+clipboard.pixels.size()+
               (masks+sizeof(uint32_t)-1)/sizeof(uint32_t);
    }
    // An empty mask means every texel inside the rectangle is selected.
    const std::vector<uint8_t>& mask() const {return bits;}
    bool rectangular() const {return active() && bits.empty();}
    bool contains(int cx,int cy) const {
        return cx>=x && cy>=y && cx<x+w && cy<y+h &&
               (bits.empty() || bits[(cy-y)*w+cx-x]);
    }
    std::vector<uint8_t> clothMask(int columns,int rows) const {
        if (!active()) return {};
        std::vector<uint8_t> result(columns*rows);
        for (int j=y;j<std::min(y+h,rows);++j)
            for (int i=x;i<std::min(x+w,columns);++i) result[j*columns+i]=contains(i,j);
        return result;
    }
    void freeze() {
        tracking=moving=false;
        path.clear();
        floating={};
        background.clear();
    }
    void dismiss() {
        freeze();
        w=h=0;
        bits.clear();
        ++revision;
    }

    // A cloth owns its visible outline and any lifted pixels. The brush
    // settings and clipboard travel with the painter across cloth changes.
    void swapRegion(Selection& parked) noexcept {
        for (auto* area:{this,&parked}) {
            area->tracking=area->moving=false;
            area->anchorX=area->anchorY=0;
            area->path.clear();
        }
        if (this==&parked) return;
        std::swap(x,parked.x);
        std::swap(y,parked.y);
        std::swap(w,parked.w);
        std::swap(h,parked.h);
        std::swap(triangular,parked.triangular);
        // The next drag must composite bare cloth just as the last one did.
        std::swap(transparent,parked.transparent);
        bits.swap(parked.bits);
        std::swap(floating,parked.floating);
        background.swap(parked.background);
        // Equal bounds and generation numbers can still hide different masks.
        ++revision;
        ++parked.revision;
    }

    void press(int cx,int cy) {
        triangular=false;
        moving=contains(cx,cy);
        if (moving) {
            anchorX=cx-x;
            anchorY=cy-y;
        } else {
            dismiss();
            x=anchorX=cx;
            y=anchorY=cy;
            w=h=1;
            if (shape==SelectionShape::Lasso) path.push_back({cx,cy});
        }
        tracking=true;
    }

    template<int Rows>
    void press(const sea::Painting<Rows>& cloth,int cx,int cy,bool jib=false) {
        tracking=false;
        if (cx<0 || cy<0 || cx>=cloth.width() || cy>=cloth.height() || (jib && cx>cy)) return;
        press(cx,cy);
        triangular=jib;
        if (!moving && shape==SelectionShape::Wand)
            selectMask(colorRegion(picture(cloth).pixels(),cloth.width(),cloth.height(),
                                   cx,cy,tolerance,contiguous,jib),cloth.width(),cloth.height());
    }

    template<int Rows>
    void drag(sea::Painting<Rows>& cloth,int cx,int cy) {
        if (!active() || !tracking) return;
        cx=std::clamp(cx,0,cloth.width()-1);
        cy=std::clamp(cy,0,cloth.height()-1);
        if (triangular) cx=std::min(cx,cy);
        if (!moving) {
            if (shape==SelectionShape::Wand) return;
            if (shape==SelectionShape::Lasso) {
                trace(cx,cy);
                return;
            }
            if (x==std::min(anchorX,cx) && y==std::min(anchorY,cy) &&
                w==std::abs(anchorX-cx)+1 && h==std::abs(anchorY-cy)+1) return;
            x=std::min(anchorX,cx);
            y=std::min(anchorY,cy);
            w=std::abs(anchorX-cx)+1;
            h=std::abs(anchorY-cy)+1;
            bits.clear();
            const bool oval=shape==SelectionShape::Ellipse;
            if (oval || (triangular && x+w-1>y)) {
                bits.resize(w*h);
                for (int j=0;j<h;++j) for (int i=0;i<w;++i) {
                    const double u=double(2*i+1-w)/w,v=double(2*j+1-h)/h;
                    bits[j*w+i]=(!triangular || x+i<=y+j) && (!oval || u*u+v*v<=1);
                }
            }
            changed();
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
        tracking=false;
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
    void apply(sea::Painting<Rows>& cloth,SelectAction action,bool jib=false) {
        if (action==SelectAction::None) return;
        // A shortcut can arrive while the pointer is down. The old lasso
        // path and drag anchor no longer describe a pasted or turned patch.
        tracking=false;
        triangular=jib;
        if (action==SelectAction::Invert || (action==SelectAction::All && jib)) {
            std::vector<uint8_t> inverted(cloth.size());
            for (int j=0;j<cloth.height();++j) for (int i=0;i<cloth.width();++i)
                inverted[j*cloth.width()+i]=(!jib || i<=j) &&
                    (action==SelectAction::All || !contains(i,j));
            selectMask(inverted,cloth.width(),cloth.height());
            return;
        }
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
            lay(cloth,true);
            return;
        }
        if (!active()) return;
        lift(cloth);
        if (action==SelectAction::Copy || action==SelectAction::Cut) {
            ++clipboardRevision;
            clipboardScale=cloth.scale();
            clipboard={w,h,{},bits};
            clipboard.pixels.reserve(w*h);
            for (int j=0; j<h; ++j) for (int i=0; i<w; ++i)
                clipboard.pixels.push_back(contains(x+i,y+j) ? sample(i,j) : sea::clearDye);
        }
        if (action==SelectAction::Copy) return;
        if (action==SelectAction::Cut || action==SelectAction::Delete) {
            cloth.edit()=std::move(background);
            dismiss();
            return;
        }
        const bool turn=action==SelectAction::Rotate;
        const int sw=floating.w,sh=floating.h;
        Patch dst{turn?sh:sw,turn?sw:sh,{},{}};
        dst.pixels.resize(sw*sh);
        if (!floating.mask.empty()) dst.mask.resize(sw*sh);
        for (int j=0; j<sh; ++j) for (int i=0; i<sw; ++i) {
            int dx=turn ? sh-1-j : action==SelectAction::FlipH ? sw-1-i : i;
            int dy=turn ? i : action==SelectAction::FlipV ? sh-1-j : j;
            dst.pixels[dy*dst.w+dx]=floating.pixels[j*sw+i];
            if (!dst.mask.empty()) dst.mask[dy*dst.w+dx]=floating.mask[j*sw+i];
        }
        const int midX=x+w/2,midY=y+h/2;
        floating=std::move(dst);
        if (turn) fit(cloth.width(),cloth.height(),h,w);
        x=std::clamp(midX-w/2,0,cloth.width()-w);
        y=std::clamp(midY-h/2,0,cloth.height()-h);
        lay(cloth);
    }

private:
    friend struct SelectionDrag;
    struct Point {int x,y;};
    std::vector<Point> path;
    std::vector<uint8_t> bits;
    bool tracking=false,moving=false,triangular=false;
    int anchorX=0,anchorY=0;
    uint64_t clipboardRevision=0;
    Patch floating;
    std::vector<uint32_t> background;

    bool validState(int columns,int rows,bool jib) const;

    void changed() {
        ++revision;
        if (bits.empty()) return;
        if (std::find(bits.begin(),bits.end(),uint8_t(0))==bits.end()) bits.clear();
        else if (std::find(bits.begin(),bits.end(),uint8_t(1))==bits.end()) dismiss();
    }

    // A disconnected color selection or the complement of a selection
    // can have any bounds. Crop to the selected area before copying it.
    void selectMask(const std::vector<uint8_t>& mask,int columns,int rows) {
        dismiss();
        int right=-1,bottom=-1;
        x=columns;
        y=rows;
        for (int j=0;j<rows;++j) for (int i=0;i<columns;++i) if (mask[j*columns+i]) {
            x=std::min(x,i);
            y=std::min(y,j);
            right=std::max(right,i);
            bottom=std::max(bottom,j);
        }
        if (right<0) return;
        w=right-x+1;
        h=bottom-y+1;
        bits.resize(w*h);
        for (int j=0;j<h;++j)
            std::copy_n(mask.begin()+(y+j)*columns+x,w,bits.begin()+j*w);
        changed();
    }

    // Even-odd scan conversion closes the loop to the first point as
    // the pointer moves. Include the outline itself for thin pixel work.
    void trace(int cx,int cy) {
        if (path.empty() || (path.back().x==cx && path.back().y==cy)) return;
        path.push_back({cx,cy});
        const int right=std::max(x+w-1,cx),bottom=std::max(y+h-1,cy);
        x=std::min(x,cx);
        y=std::min(y,cy);
        w=right-x+1;
        h=bottom-y+1;
        bits.assign(w*h,0);
        std::vector<std::vector<double>> crossings(h);
        auto a=path.back();
        for (const auto b:path) {
            auto start=a,end=b;
            a=b;
            if (start.y>end.y) std::swap(start,end);
            const int dx=end.x-start.x,dy=end.y-start.y;
            for (int j=0;j<dy;++j)
                crossings[start.y-y+j].push_back(start.x-x+double(j*dx)/dy);
            const int steps=std::max(std::abs(dx),dy);
            for (int k=0;k<=steps;++k) {
                const double t=steps ? double(k)/steps : 0.;
                const int col=start.x+int(std::round(t*dx)),row=start.y+int(std::round(t*dy));
                bits[(row-y)*w+col-x]=1;
            }
        }
        for (int j=0;j<h;++j) {
            auto& cuts=crossings[j];
            std::sort(cuts.begin(),cuts.end());
            for (size_t k=1;k<cuts.size();k+=2)
                for (int i=int(std::ceil(cuts[k-1]));i<=cuts[k];++i) bits[j*w+i]=1;
            if (triangular)
                for (int i=std::max(0,y+j-x+1);i<w;++i) bits[j*w+i]=0;
        }
        changed();
    }

    template<int Rows>
    static auto read(const sea::Painting<Rows>& cloth) {
        return picture(cloth).pixels();
    }
    template<int Rows>
    void lift(const sea::Painting<Rows>& cloth) {
        if (!floating.empty()) return;
        background=read(cloth);
        floating={w,h,{},bits};
        floating.pixels.reserve(w*h);
        for (int j=0; j<h; ++j) for (int i=0; i<w; ++i) {
            if (!contains(x+i,y+j)) {
                floating.pixels.push_back(sea::clearDye);
                continue;
            }
            auto& pixel=background[(y+j)*cloth.width()+x+i];
            floating.pixels.push_back(pixel);
            pixel=sea::clearDye;
        }
    }
    // Keep the lifted pixels at their original resolution. Repeated size
    // changes sample the source directly, even after a flip or turn.
    uint32_t sample(int i,int j,bool skipBare=false,bool* inside=nullptr) const {
        const int sx=(2*i+1)*floating.w/(2*w);
        const int sy=(2*j+1)*floating.h/(2*h);
        auto readPixel=[&](int col,int row) {
            const int index=row*floating.w+col;
            if (!floating.mask.empty() && !floating.mask[index]) return sea::clearDye;
            if (inside) *inside=true;
            const auto color=floating.pixels[index];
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

    // Fit a floating selection to the jib using its actual right edge.
    // A full triangular cut still fits at 100%, while a square patch
    // may need to shrink. Never strand a lifted patch beyond the hem.
    void fitJib(int columns,int rows,bool center) {
        int reach;
        for (;;) {
            reach=w-1;
            if (!floating.mask.empty()) {
                reach=0;
                for (int j=0;j<floating.h;++j) {
                    for (int i=floating.w-1;i>=0;--i) if (floating.mask[j*floating.w+i]) {
                        // The rightmost and uppermost cells covered after resampling.
                        reach=std::max(reach,((i+1)*w-1)/floating.w-j*h/floating.h);
                        break;
                    }
                }
            }
            const int extent=reach+h;
            if (extent<=rows) break;
            w=std::max(1,w*rows/extent);
            h=std::max(1,h*rows/extent);
        }
        x=std::clamp(center ? columns/3-w/2 : x,0,std::min(columns-w,rows-h-reach));
        y=std::clamp(center ? 2*rows/3-h/2 : y,x+reach,rows-h);
    }

    template<int Rows>
    void lay(sea::Painting<Rows>& cloth,bool center=false) {
        if (triangular) fitJib(cloth.width(),cloth.height(),center);
        auto& cells=cloth.edit();
        cells=background;
        bits.clear();
        if (!floating.mask.empty()) bits.resize(w*h);
        for (int j=0; j<h; ++j) for (int i=0; i<w; ++i) {
            if (triangular && x+i>y+j) continue;
            auto& pixel=cells[(y+j)*cloth.width()+x+i];
            bool selected=false;
            pixel=overDye(pixel,sample(i,j,transparent,&selected),1);
            if (!bits.empty()) bits[j*w+i]=selected;
        }
        changed();
    }

    // Preserve aspect ratio when pasting a tall sail design onto a short
    // flag, or when a quarter-turn exceeds the available height.
    void fit(int columns,int rows,int width,int height) {
        const float factor=std::min({1.f,float(columns)/width,float(rows)/height});
        w=std::clamp(int(std::round(width*factor)),1,columns);
        h=std::clamp(int(std::round(height*factor)),1,rows);
    }
};

// While adding or subtracting, recalculate from the pre-drag outline on
// each move. A shrinking ellipse must restore what a larger preview covered.
struct SelectionDrag {
    void end() {
        if (!initial.empty()) {
            initial.clear();
            part.dismiss();
        }
    }

    template<int Rows>
    void press(Selection& area,const sea::Painting<Rows>& cloth,int x,int y,bool jib,bool shift,bool ctrl) {
        end();
        if (!area.active() || (!shift && !ctrl)) {
            area.press(cloth,x,y,jib);
            return;
        }
        initial=area.clothMask(cloth.width(),cloth.height());
        subtract=ctrl;
        part.shape=area.shape;
        part.tolerance=area.tolerance;
        part.contiguous=area.contiguous;
        part.press(cloth,x,y,jib);
        merge(area,cloth.width(),cloth.height());
    }

    template<int Rows>
    void drag(Selection& area,sea::Painting<Rows>& cloth,int x,int y) {
        if (initial.empty()) {
            area.drag(cloth,x,y);
            return;
        }
        const auto revision=part.revision;
        part.drag(cloth,x,y);
        if (part.revision!=revision) merge(area,cloth.width(),cloth.height());
    }

private:
    Selection part;
    std::vector<uint8_t> initial;
    bool subtract=false;

    void merge(Selection& area,int columns,int rows) const {
        auto result=initial;
        for (int j=part.y;j<part.y+part.h;++j) for (int i=part.x;i<part.x+part.w;++i)
            if (part.contains(i,j)) result[j*columns+i]=!subtract;
        area.triangular=part.triangular;
        area.selectMask(result,columns,rows);
    }
};
} // namespace shipyard
