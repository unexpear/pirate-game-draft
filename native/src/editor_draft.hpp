#pragma once
#include "construction.hpp"
#include "layer_transform.hpp"
#include "paint_view.hpp"
#include "paint_session.hpp"
#include <optional>

namespace shipyard {

struct Board {
    int bay=3, row=1, side=1;
    bool operator==(const Board&) const=default;
    bool matches(const sea::Piece& p) const {
        return p.type=="plank" && p.bay==bay && p.strake==row && (p.position.x<0?-1:1)==side;
    }
};

struct EditorEdit {
    sea::ShipConfig plan;
    sea::BuildTradition method=sea::BuildTradition::English;
    int rib=1, mast=0;
    Board board;
    int sail=0;
    bool flag=false;
    LayerTransform transform;
    SailChange sails{};
};

struct EditorDraft {
    static constexpr size_t historyLimit=64;
    sea::ShipConfig plan;
    Construction build;
    bool planning=true, flag=false, sailDown=false, flagDown=false, closeView=true;
    int tool=1, sail=0, mast=0, rib=1;

    Board board;
    LayerTransform transform;
    PaintView paintView;
    std::vector<EditorEdit> undo,redo;
    std::optional<PaintSession> painter;

    std::string encode() const;
    std::string encodeRecovery(bool& shortened) const;
    bool decode(std::string_view bytes);

private:
    std::string encodeState() const;
    bool decodeState(std::string_view bytes,bool historical=false);
};

} // namespace shipyard
