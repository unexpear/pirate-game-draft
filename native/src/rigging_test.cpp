// Geometry tests for the actual steps, ropes and fittings produced in the yard.
#include "ship_model.hpp"
#include "shipyard.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace {
using namespace sea;
bool near(double a, double b) { return std::abs(a - b) < 1e-7; }

const Piece* find(const Ship& ship, const char* id) {
    for (const auto& p : ship.pieces) if (p.id == id) return &p;
    return nullptr;
}

bool fitted(const Ship& ship) {
    const auto rig = mastLayout(ship);
    const auto* floor = shipyard::deck(ship);
    const auto* winch = find(ship, "capstan_001");
    const auto* helm = find(ship, "helm_001");
    if (!floor || !winch || !helm) return false;
    if (std::abs(helm->position.z-winch->position.z) <= (helm->bounds.z+winch->bounds.z)/2) return false;
    std::set<std::string> ids;
    int mast = 0, shrouds = 0, sheets = 0, stays = 0, blocks = 0;
    for (const auto& piece : ship.pieces) {
        if (!ids.insert(piece.id).second) return false;
        if (piece.type == "mast") {
            if (mast >= int(rig.size())) return false;
            const auto& slot = rig[mast++];
            if (!near(piece.bounds.y,slot.height) ||
                !near(piece.position.y-piece.bounds.y/2,floor->position.y) ||
                !near(piece.position.z,(slot.u-0.5)*ship.bounds.length)) return false;
            for (const auto* fitting : {winch,helm})
                if (std::abs(piece.position.z-fitting->position.z) <= (piece.bounds.z+fitting->bounds.z)/2)
                    return false;
        }
        shrouds += piece.id.starts_with("shroud_");
        sheets += piece.id.starts_with("sheet_");
        stays += piece.id.starts_with("stay_");
        blocks += piece.type == "block";
    }
    if (mast == 0 || mast != int(rig.size()) || mast != ship.systems.mast_count || mast != ship.systems.sail_count ||
        shrouds != 2*mast || sheets != 2*mast || blocks != 4*mast || stays != mast-1) return false;
    // Reconstruct the high end of each stay from its actual model transform.
    auto lands = [&](const char* id, const Mast& spar) {
        const auto* line = find(ship,id);
        return line && near(line->position.y+std::cos(line->rotation.x)*line->bounds.y/2,
                            floor->position.y+spar.height) &&
                       near(line->position.z-std::sin(line->rotation.x)*line->bounds.y/2,
                            (spar.u-0.5)*ship.bounds.length);
    };
    return lands("forestay",rig.back()) && lands("backstay",rig.front());
}
} // namespace

int main() {
    int failures = 0;
    auto check = [&](bool ok,const char* label) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
        if (!ok) ++failures;
    };
    ShipConfig cfg;
    const auto starter = makeShipFromConfig(cfg);
    const auto* mainMast = find(starter, "mast_001");
    const auto* winch = find(starter, "capstan_001");
    check(fitted(starter) && mainMast && winch && near(mainMast->position.z, -0.60) &&
          near(winch->position.z, -1.44), "Starter rig keeps the old locations");
    cfg.length = 18;
    cfg.masts = {{0.38,8.1,4.3},{0.54,11.2,6.1},{0.75,7.3,3.2}};
    const auto custom = makeShipFromConfig(cfg);
    check(validMasts(cfg) && fitted(custom), "Three independent masts have matching rigging and no capstan overlap");
    const auto rebuilt = makeShipFromConfig(configFromShip(deserialize(serialize(custom))));
    check(rebuilt.masts == cfg.masts && fitted(rebuilt), "Saved custom rig rebuilds with the same spar and sail dimensions");
    cfg.length = 8;
    cfg.width = 3;
    cfg.masts = {{0.36,4.5,1.5},{0.50,6,2.25},{0.64,5.75,1.5},{0.78,4.5,1.5}};
    check(validMasts(cfg) && fitted(makeShipFromConfig(cfg)), "Four close-set masts clear the winch on an 8 m hull");
    cfg.masts[1].u = cfg.masts[0].u;
    check(!validMasts(cfg) && !validateShip(makeShipFromConfig(cfg)).valid, "Two masts cannot share one step");
    cfg.masts = {{0.25,7,4}};
    check(!validMasts(cfg), "The helm stays clear of the stepped masts");
    cfg.masts.clear();
    cfg.hasSail = false;
    const auto bare = makeShipFromConfig(cfg);
    check(bare.systems.mast_count == 0 && !find(bare,"mast_001") && !find(bare,"forestay"),
          "An unrigged hull has no phantom sails or stays");
    return failures ? 1 : 0;
}
