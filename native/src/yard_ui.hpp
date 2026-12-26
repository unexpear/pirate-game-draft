#pragma once
#include "lofting.hpp"
#include "paint_ui.hpp"
#include "paint_file.hpp"
#include "design_library.hpp"
#include "draft_panel.hpp"

namespace shipyard {

enum class Action { Stay, Cancel, Launch, ApplyPaint, Quit };
enum class Tool { Hull, Ribs, Planks, Masts, Paint };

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
    DesignLibrary designs;
    DraftPanel drafts;
    bool sailDown=false, flagDown=false, closeView=true;
    bool painting() const { return planning && tool==Tool::Paint; }
    bool flat() const { return brushes.flag ? flagDown : sailDown; }
    Tool tool = Tool::Ribs;
    int grip = -1, pitch = 1, rib = 1, mast = 0;
    bool placing = false, dragEdge = false;
    const char* message = "";
    Walker walker;

    using Edit=EditorEdit;
    std::vector<Edit> undo, redo;
    bool draggingEdit = false, draftLoaded=false;
    uint64_t historyRevision=0;
    void remember(const Edit& before);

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
