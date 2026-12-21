#pragma once
#include "lofting.hpp"
#include "paint_ui.hpp"
#include "paint_file.hpp"

namespace shipyard {

enum class Action { Stay, Cancel, Launch, ApplyPaint };
enum class Tool { Hull, Ribs, Planks, Masts, Paint };

struct Board {
    int bay=3, row=1, side=1;
    bool matches(const sea::Piece& p) const {
        return p.type=="plank" && p.bay==bay && p.strake==row && (p.position.x<0?-1:1)==side;
    }
};

struct Workbench {
    Refit refit;
    Construction build;
    bool planning = true, grid = true, mirror = true, walk = false;
    bool skeleton = false, canvas = true, magnetic = true;
    Board board;
    int bendPitch=0, historyRequest=0;
    bool isolate=false;
    PaintTools brushes;
    PaintFiles files;
    bool sailDown=false, flagDown=false, closeView=true;
    bool painting() const { return planning && tool==Tool::Paint; }
    bool flat() const { return brushes.flag ? flagDown : sailDown; }
    Tool tool = Tool::Ribs;
    int grip = -1, pitch = 1, rib = 1, mast = 0;
    bool placing = false, dragEdge = false;
    const char* message = "";
    Walker walker;

    struct Edit {
        sea::ShipConfig plan;
        sea::BuildTradition method;
        int rib, mast;
        Board board;
        int sail;
        bool flag;
        LayerTransform transform;
    };
    std::vector<Edit> undo, redo;
    bool draggingEdit = false;

    void begin(const sea::ShipConfig& cfg, const sea::Ship& ship);
    Action panel(const sea::ShipConfig& cfg, const sea::Ship& ship, bool& visible, int width, int height);
    void fit(int slot);
    int nextSlot() const;
    void plankPanel();
    void bendingForm();
    void guides(const float* viewProjection, int width, int height, bool visible);
    sea::Ship display() const;
    bool sideDrawing(int width,int height) const { return planning && width>=1060 && height>=500; }
    float panelOffset(int width,int height) const {
        if (!sideDrawing(width,height)) return 452;
        return 452-303+(tool==Tool::Planks || painting() ? 0 : 80);
    }
    float previewSails() const { return painting() ? 1 : planning && tool==Tool::Masts && canvas ? 0.82f : 0; }
};

} // namespace shipyard
