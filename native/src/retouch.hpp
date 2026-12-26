// Retouch one cloth layer, in its own texels. Keep the clone anchor between
// presses on that layer, but never carry a sampled image across strokes.
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace shipyard {
enum class RetouchKind { Clone, Blur, Smudge, Sharpen };

struct RetouchStroke {
    void setSource(int x,int y);
    // The anchor stays fixed while the on-cloth marker follows the stroke.
    std::pair<int,int> anchor() const {return {anchorX,anchorY};}
    bool hasSource() const { return anchorX>=0 && anchorY>=0; }
    int sourceX() const { return anchorX+lastX-firstX; }
    int sourceY() const { return anchorY+lastY-firstY; }
    void end();
    void reset();

    // Return whether this event changed the pixels. A smudge starts by
    // picking up the colour at the press point, without making a mark.
    bool begin(std::vector<uint32_t>& pixels,int width,int height,RetouchKind tool,
               int x,int y,int diameter,int opacity,bool pixel,bool mirror,bool jib=false);
    bool drag(std::vector<uint32_t>& pixels,int x,int y,bool restart=false);

private:
    int anchorX=-1,anchorY=-1;
    int firstX=0,firstY=0,lastX=0,lastY=0;
    int w=0,h=0,spacing=1;
    RetouchKind kind=RetouchKind::Clone;
    bool mirrored=false,triangular=false;
    struct Tap { int dx,dy,weight; };
    struct Change { int at; uint32_t color; };
    std::vector<Tap> tip;
    std::vector<Change> pending;
    std::vector<uint32_t> base,filtered;
    std::vector<uint16_t> coverage;

    bool inside(int x,int y) const {
        return x>=0 && y>=0 && x<w && y<h && (!triangular || x<=y);
    }
    uint32_t filter(int x,int y) const;
    bool dab(std::vector<uint32_t>& pixels,int x,int y,bool preview=false);
};
} // namespace shipyard
