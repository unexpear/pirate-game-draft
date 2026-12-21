// Physical dimensions shared by the shipyard scenery and its hulls.
#pragma once

#include "ship_model.hpp"
#include "island_terrain.hpp"

#include <algorithm>
#include <cmath>

namespace shipyard {

struct Slipway { float x, z, width, length; };
inline constexpr Slipway slipA{52, -32, 9, 32};
inline constexpr Slipway slipB{63, -30, 9, 28};
inline constexpr float slipTop = 1.8f;
inline constexpr float slipThickness = 0.8f;
inline constexpr float keelBlockTop = slipTop + 0.8f;
inline constexpr float buildBlockTop = 2.9f;

// A refit is a preview until it passes the same launch checks as a saved
// hull. Keep the sea-going ship (including cargo and damage) intact meanwhile.
struct Refit {
    sea::ShipConfig shape;
    sea::Ship hull;
    sea::HullProfile profile;

    void begin(const sea::ShipConfig& current, const sea::Ship& ship) {
        shape = current;
        shape.cargoMass = ship.systems.cargo_mass;
        hull = ship;
        profile = sea::bakeHullProfile(hull);
    }

    bool changed(const sea::ShipConfig& current) const {
        return current.length != shape.length || current.width != shape.width || current.depth != shape.depth ||
               current.material != shape.material || current.cannonCount != shape.cannonCount ||
               current.beamStations != shape.beamStations || current.bilge != shape.bilge ||
               current.ribs != shape.ribs || current.masts != shape.masts || current.bends != shape.bends;
    }

    void reshape(const sea::ShipConfig& current, const sea::Ship& ship, int& placed) {
        const bool complete = placed >= int(hull.pieces.size());
        hull = changed(current) ? sea::makeShipFromConfig(shape) : ship;
        hull.paint = shape.paint;
        hull.systems.cargo_mass = shape.cargoMass;
        profile = sea::bakeHullProfile(hull);
        const int total = int(hull.pieces.size());
        placed = complete ? total : std::clamp(placed, 0, total);
    }

    void setLoad(double kilograms) {
        shape.cargoMass = hull.systems.cargo_mass = std::max(0.0,kilograms);
        profile = sea::bakeHullProfile(hull);
    }

    bool launch(sea::ShipConfig& current, sea::Ship& ship, sea::HullProfile& handling) const {
        if (!sea::validateShip(hull).valid) return false;
        // Reset starts this design without the temporary test cargo.
        current = shape;
        current.cargoMass = 0;
        ship = hull;
        handling = profile;
        return true;
    }
};

// Derive the order from the current hull. A resize can change the number of
// pieces in the same frame that the player asks for a construction preview.
inline sea::Ship preview(const sea::Ship& ship, sea::BuildTradition tradition, int placed) {
    if (placed >= int(ship.pieces.size())) return ship;
    const auto order = sea::buildOrder(ship, tradition);
    auto partial = ship;
    partial.pieces.clear();
    for (int i = 0; i < placed; ++i) partial.pieces.push_back(ship.pieces[order[i]]);
    partial.systems.mast_count = 0;
    partial.systems.sail_count = 0;
    return partial;
}

inline sea::Ship yardHull() {
    const auto sloop = sea::makeShipFromConfig({});
    const int frames = int(std::count_if(sloop.pieces.begin(), sloop.pieces.end(),
        [](const auto& p) { return p.type == "rib" || p.type == "keel" || p.type == "stem" || p.type == "sternpost"; }));
    return preview(sloop, sea::BuildTradition::English, frames);
}

// Rest the underside of the keel on the blocks, including its thickness.
// Use the complete ship when Build mode is only displaying a subset of pieces.
inline sea::FloatPose onBlocks(const sea::Ship& ship, float top) {
    for (const auto& p : ship.pieces)
        if (p.type == "keel") return {top - p.position.y + p.bounds.y * 0.5};
    return {top};
}

inline const sea::Piece* deck(const sea::Ship& ship) {
    for (const auto& p : ship.pieces)
        if (p.type == "deck") return &p;
    return nullptr;
}

inline bool hasDeck(const sea::Ship& ship) { return deck(ship) != nullptr; }

// The deck follows the sheer strake, well outboard of the garboards.
inline float halfBeam(const sea::Ship& ship, float z) {
    if (ship.bounds.length <= 0) return 0;
    const double u = std::clamp(z / ship.bounds.length + 0.5, 0.0, 1.0);
    return float(sea::strakeEdge(ship, u, sea::strakeCount, 1).x);
}

// Build scene coordinates. Both the walk controller and the meshes use these
// dimensions, including the short inside ramp down over the starboard rail.
inline constexpr Slipway dock{0, 6, 56, 46};
// West edge of the dry dock meets the seaward end of slip A.
inline constexpr float shoreX = (slipA.width - dock.width) * 0.5f - slipA.x;
inline constexpr float shoreZ = dock.z + (dock.length + slipA.length) * 0.5f - slipA.z;

inline bool onSlip(float x, float z) {
    const float dx = std::abs(x - shoreX - slipA.x);
    const float dz = std::abs(z - shoreZ - slipA.z);
    if (dx > slipA.width / 2 - 0.4f || dz > slipA.length / 2 + 0.4f) return false;
    // Leave room for the keel blocks and stop where the bank rises above the slip.
    if (dx < 1.2f && dz < 4.9f) return false;
    return island_terrain::heightAt(x - shoreX, z - shoreZ) <= slipTop;
}

struct Gangplank {
    float width = 1.4f;
    float z, deckY, railY, innerX, outerX, footX;

    // The boards end at the narrower of the two sides of a deck course.
    // Checking only the curve underfoot can leave a boot in midair next
    // to a sharply pinched frame.
    static float edge(const sea::Ship& ship, const sea::Piece& floor, float pz) {
        const int boards = std::clamp(int(floor.bounds.z / 0.38), 20, 32);
        const float step = float(floor.bounds.z / boards);
        const float start = float(floor.position.z - floor.bounds.z / 2);
        const float a = start + std::floor((pz - start) / step) * step;
        return std::min({float(floor.bounds.x / 2), halfBeam(ship,pz),
                         halfBeam(ship,a), halfBeam(ship,a+step)});
    }

    // Fore-and-aft clearance to the nearest deck edge, spar or fitting at
    // this lateral position. The walking and boarding controls share it.
    static float room(const sea::Ship& ship, const sea::Piece& floor, float px, float pz, float pad) {
        double space = floor.bounds.z / 2 - std::abs(pz - floor.position.z);
        for (const auto& p : ship.pieces) {
            if (p.type != "mast" && p.type != "helm" && p.type != "capstan") continue;
            if (std::abs(px - p.position.x) < p.bounds.x / 2 + pad)
                space = std::min(space, std::abs(pz - p.position.z) - p.bounds.z / 2);
        }
        return float(space);
    }

    Gangplank() = default;
    Gangplank(const sea::Ship& ship, const sea::Piece& floor) {
        z = 0.12f * float(ship.bounds.length);
        if (!ship.masts.empty() || !ship.ribs.empty()) {
            // Prefer the usual landing on the forward deck. Search either
            // side of it for a clear gangway, narrowing between close spars.
            const float target = z;
            float best = -100.0f;
            const float limit = float(floor.bounds.z);
            for (int i = 0; i*0.05f < limit; ++i) {
                const float offset = i*0.05f;
                if (best >= 0.70f - offset*0.12f) break;
                for (float candidate : {target+offset,target-offset}) {
                    const float free = room(ship,floor,0,candidate,0.28f);
                    if (free < 0.31f) continue;
                    const float beam = edge(ship,floor,candidate);
                    if (beam < 0.25f) continue;
                    const float half = std::min(0.70f,free-0.03f);
                    const float score = half - offset*0.12f - std::max(0.0f,0.75f-beam);
                    if (score > best) {
                        best = score;
                        z = candidate;
                        width = half*2;
                    }
                }
            }
        }
        deckY = float(onBlocks(ship, buildBlockTop).heaveY + floor.position.y + floor.bounds.y / 2);
        railY = std::max(5.2f, deckY + 0.32f * float(ship.bounds.depth) + 0.15f);
        innerX = std::min(0.25f * float(ship.bounds.width), edge(ship,floor,z) - 0.05f);
        outerX = 0.66f * float(ship.bounds.width) + 0.4f;
        footX = outerX + 6.5f;
    }

    float height(float x) const {
        if (x < innerX) return std::lerp(deckY, railY, std::max(0.0f, x / innerX));
        return std::lerp(railY, slipTop, std::clamp((x - outerX) / (footX - outerX), 0.0f, 1.0f));
    }
};

struct Walker {
    float x = 9, y = slipTop, z = -11, heading = -0.7f, phase = 0;

    bool onDeck() const { return aboard; }
    bool crossing() const { return travelled >= 0; }
    void cross() { if (!crossing()) travelled = 0; }

    void update(const sea::Ship& ship, float dt, float move, float turn) {
        const auto* floor = deck(ship);
        if (!floor && (crossing() || aboard)) { *this = {}; return; }
        Gangplank ramp{};
        if (floor) ramp = Gangplank(ship, *floor);
        if (crossing()) {
            // The boarding shortcut starts at the appropriate landing. Travel
            // along the same three surfaces that are drawn in the yard.
            const float distance = std::min(3.4f * dt, ramp.footX - travelled);
            travelled += distance;
            heading = aboard ? 1.5707963f : -1.5707963f;
            x = aboard ? travelled : ramp.footX - travelled;
            z = ramp.z;
            y = ramp.height(x);
            phase += distance * 2.65f;
            if (travelled >= ramp.footX) {
                aboard = !aboard;
                travelled = -1;
            }
            return;
        }

        // Keep feet on the actual deck piece or timber dock. Collide with
        // fittings and structures separately on X and Z so movement can slide.
        const auto free = [&](float px, float pz) {
            const float ax = std::abs(px);
            if (aboard) {
                const float rail = ship.ribs.empty() ? 0.35f : 0.25f;
                if (ax + rail > Gangplank::edge(ship,*floor,pz) ||
                    Gangplank::room(ship,*floor,px,pz,0.28f) < 0.30f) return false;
            } else {
                if (ax > dock.width / 2 - 0.4f || std::abs(pz - dock.z) > dock.length / 2 - 0.4f)
                    return onSlip(px, pz);
                if (ax < ship.bounds.width * 0.66 + 0.6 && std::abs(pz) < ship.bounds.length / 2 + 0.6) return false;
                if (std::abs(ax - 23) < 1.3f && std::abs(pz + 2) < 1.3f) return false;
                if (ax > 25.6f && std::abs(pz - 8) < 8.4f) return false;
            }
            if (floor) {
                if (px > 0 && px < ramp.footX && std::abs(pz - ramp.z) < ramp.width / 2 + 0.25f) return false;
            }
            return true;
        };
        // Resizing the hull or adding a mast can occupy the old position.
        if (!free(x, z)) {
            if (aboard) { x = 0; z = ramp.z; }
            else { *this = {}; return; }
        }
        y = aboard ? ramp.deckY : slipTop;
        heading += turn * 2.2f * dt;
        const float dx = std::sin(heading) * move * 3.4f * dt;
        const float dz = std::cos(heading) * move * 3.4f * dt;
        if (floor) {
            // Walk straight onto either end, or use the shortcut from anywhere.
            if (std::abs(z - ramp.z) < std::max(0.10f,ramp.width / 2 - 0.3f) &&
                (aboard ? x <= 0 && x + dx > 0 : x >= ramp.footX && x + dx < ramp.footX)) {
                cross();
                return;
            }
        }
        const float oldX = x, oldZ = z;
        if (free(x + dx, z)) x += dx;
        if (free(x, z + dz)) z += dz;
        phase += std::hypot(x - oldX, z - oldZ) * 2.65f;
    }

private:
    bool aboard = false;
    float travelled = -1.0f;
};

} // namespace shipyard
