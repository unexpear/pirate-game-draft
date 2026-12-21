// The lofting table, the hull mesh and the sea trial refer to the same
// board by its bay, course (strake), and side of the keel.
#pragma once

#include "ship_model.hpp"

namespace sea {

inline constexpr double maxBow = 0.20;
inline constexpr double maxTwist = 0.10;

struct PlankFit {
    double length = 0;  // run along the bent centreline, metres
    double nominal = 0; // signed outward bow of the fair curve, metres
    double strain = 0;  // fitting load relative to the wood's allowance, 0..1
    double gap = 0;     // greatest edge mismatch with adjacent boards, metres
};

PlankBend plankBend(const ShipConfig& plan, int bay, int strake, int side);
bool validBends(const ShipConfig& plan);
// A zero bend restores the default curve and removes its entry.
bool setPlankBend(ShipConfig& plan, PlankBend bend, bool mirror = false);
// Leave the surviving boards alone when a frame splits or joins bays.
void remapBends(ShipConfig& edited, const ShipConfig& old);
PlankFit plankFit(const Ship& ship, PlankBend bend);

} // namespace sea
