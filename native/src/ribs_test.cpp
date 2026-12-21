// Exercise the same frame joints used by the lofting table, hull and ocean.
#include "voyage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
bool near(double a, double b) { return std::abs(a-b) < 1e-8; }
bool same(sea::Vec3 a, sea::Vec3 b) { return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z); }
}

int main() {
    using namespace sea;
    int failed = 0;
    auto check = [&](bool condition, const char* label) {
        if (!condition) ++failed;
        std::printf("%s: %s\n", condition ? "PASS" : "FAIL", label);
    };
    ShipConfig cfg;
    cfg.length = 24;
    cfg.beamStations = stationMin;
    cfg.ribs = ribLayout(cfg);
    check(validRibs(cfg), "The longest fine starter hull expands into editable frames");
    cfg = {};
    cfg.ribs = {{0,0,0.67}, {0.08,0.40,0.48}, {0.22,0.80,0.58}, {0.40,0.87,0.80},
                {0.57,1,0.60}, {0.72,0.84,0.71}, {0.84,0.63,0.52}, {0.94,0.24,0.41}, {1,0,0.67}};
    const auto ship = makeShipFromConfig(cfg);
    check(validRibs(cfg) && validateShip(ship).valid && configFromShip(ship).ribs == cfg.ribs,
          "Uneven frames survive generation and refit");
    bool joints = true, bounded = true, deck = false;
    size_t frame = 0, planks = 0;
    for (const auto& piece : ship.pieces) {
        if (piece.type == "deck") deck = near(piece.bounds.x, cfg.width*0.94);
        if (piece.type == "rib") {
            const auto& r = cfg.ribs.at(frame++);
            const double half = 0.10 + (cfg.width*0.47-0.10)*r.breadth;
            joints &= near(piece.position.z,(r.u-0.5)*cfg.length) && near(piece.bounds.x,2*half-0.12) &&
                      near(halfBeamAt(cfg,r.u),half) && near(bilgeAt(cfg,r.u),r.bilge) &&
                      near(strakeEdge(ship,r.u,1,1).x,0.06+(half-0.06)*r.bilge);
        }
        if (piece.type != "plank") continue;
        ++planks;
        const int side = piece.position.x > 0 ? 1 : -1;
        const double a = cfg.ribs.at(piece.bay).u, b = cfg.ribs.at(piece.bay+1).u;
        for (int j = 0; j < plankSections; ++j) {
            const auto q = plankCorners(ship,piece,j);
            const double u = std::lerp(a,b,double(j)/plankSections);
            const double v = std::lerp(a,b,double(j+1)/plankSections);
            joints &= same(q[0],strakeEdge(ship,u,piece.strake,side)) &&
                      same(q[1],strakeEdge(ship,v,piece.strake,side)) &&
                      same(q[2],strakeEdge(ship,v,piece.strake+1,side)) &&
                      same(q[3],strakeEdge(ship,u,piece.strake+1,side));
        }
    }
    check(joints && frame == cfg.ribs.size() && planks == 2*strakeCount*(frame-1),
          "Every plank and frame meets the drawn seams on both sides");
    check(deck, "The deck follows the new widest frame");
    for (size_t i=1; i<cfg.ribs.size(); ++i) {
        const auto& a = cfg.ribs[i-1];
        const auto& b = cfg.ribs[i];
        for (int j=1; j<100; ++j) {
            const double u = std::lerp(a.u,b.u,j/100.0);
            const double f = (halfBeamAt(cfg,u)-0.10)/(cfg.width*0.47-0.10);
            const double g = bilgeAt(cfg,u);
            bounded &= f >= std::min(a.breadth,b.breadth) && f <= std::max(a.breadth,b.breadth) &&
                       g >= std::min(a.bilge,b.bilge) && g <= std::max(a.bilge,b.bilge);
        }
    }
    check(bounded, "Fairing stays between the neighbouring widths and bilge shapes");
    auto sharp = cfg;
    sharp.ribs[3].bilge = 0.35;
    const auto fine = makeShipFromConfig(sharp);
    check(near(halfBeamAt(sharp,0.40),halfBeamAt(cfg,0.40)) &&
          same(strakeEdge(ship,0.57,1,1),strakeEdge(fine,0.57,1,1)) &&
          getShipStats(fine).hullMass < getShipStats(ship).hullMass &&
          bakeHullProfile(fine).draft > bakeHullProfile(ship).draft,
          "One sharper bilge changes weight and immersion while its neighbours stay put");

    cfg.ribs.insert(cfg.ribs.begin()+4,{0.48,0.94,0.71});
    const auto extra = makeShipFromConfig(cfg);
    check(validateShip(extra).valid && extra.pieces.size() == ship.pieces.size()+1+2*strakeCount,
          "Inserting a rib splits each course into two joined boards");
    auto invalid = [&](ShipConfig bad) {
        return !validRibs(bad) && !validateShip(makeShipFromConfig(bad)).valid;
    };
    auto bad = cfg;
    bad.ribs[1].u = 0.35/cfg.length;
    check(validRibs(bad), "Exactly 35 cm of spacing is allowed");
    bad.ribs[1].u = 0.34/cfg.length;
    check(invalid(bad), "Overlapping frame locations fail validation");
    bad = cfg;
    bad.ribs[0].breadth = 0.2;
    check(invalid(bad), "Planking must close onto both posts");
    bad = cfg;
    bad.ribs[3].u = std::numeric_limits<double>::quiet_NaN();
    check(invalid(bad), "Malformed stations cannot become a launchable hull");

    cfg = {};
    cfg.length = 8;
    cfg.width = 3;
    cfg.ribs = {{0,0,0.67}, {0.18,0.12,0.6}, {0.25,0.46,0.65}, {0.32,0.12,0.6},
                {0.40,0.62,0.65}, {0.62,0.64,0.7}, {0.78,0.34,0.62}, {1,0,0.67}};
    cfg.masts = {{0.36,5,2}, {0.62,6,2}, {0.76,4.5,1.8}};
    const auto crowded = makeShipFromConfig(cfg);
    DeckWalker captain;
    captain.board(crowded);
    check(validMasts(cfg) && validRibs(cfg) && captain.clear(crowded,captain.x,captain.z),
          "Leaving the wheel finds safe footing on a short pinched deck");
    const auto& floor = *shipyard::deck(crowded);
    const shipyard::Gangplank ramp(crowded,floor);
    check(!near(ramp.z,0.12*cfg.length) &&
          shipyard::Gangplank::room(crowded,floor,0,ramp.z,0.28f) >= ramp.width/2 &&
          captain.clear(crowded,0,ramp.z),
          "A mast on the normal boarding station shifts the entire gangplank clear");
    shipyard::Walker walker;
    walker.cross();
    for (int i=0; i<80 && walker.crossing(); ++i) walker.update(crowded,0.05f,0,0);
    check(walker.onDeck() && near(walker.z,ramp.z) && near(walker.y,ramp.deckY) &&
          captain.clear(crowded,walker.x,walker.z), "Boarding lands on the free part of the deck");
    walker.cross();
    for (int i=0; i<80 && walker.crossing(); ++i) walker.update(crowded,0.05f,0,0);
    check(!walker.onDeck() && !walker.crossing() && near(walker.x,ramp.footX) &&
          near(walker.y,shipyard::slipTop),"The relocated gangplank leads back to the dock");
    return failed ? 1 : 0;
}
