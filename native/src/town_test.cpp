// Test the same static scenery and terrain used by the ship and renderer.
#include "town.hpp"
#include "island_terrain.hpp"
#include "shipyard.hpp"

#include <cmath>
#include <cstdio>

namespace {
bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

bool supportedSlip(const shipyard::Slipway& slip) {
    const float underside = shipyard::slipTop - shipyard::slipThickness;
    bool deck = false;
    bool supports[2][2] = {};
    for (const auto& box : town::scenery()) {
        const auto b = town::bounds(box);
        const float x = box.transform[12], z = box.transform[14];
        if (near(x, slip.x) && near(z, slip.z) && near(b.hi[1], shipyard::slipTop) &&
            near(b.lo[1], underside) && near(b.hi[0] - b.lo[0], slip.width) &&
            near(b.hi[2] - b.lo[2], slip.length)) deck = true;
        if (std::fabs(x - slip.x) < slip.width / 2 && std::fabs(z - slip.z) < slip.length / 2 &&
            near(b.hi[1], underside) && b.lo[1] <= island_terrain::heightAt(x, z))
            supports[x > slip.x][z > slip.z] = true;
    }
    return deck && supports[0][0] && supports[0][1] && supports[1][0] && supports[1][1];
}

bool hasKeelBlock(float z) {
    for (const auto& box : town::scenery()) {
        const auto b = town::bounds(box);
        if (near(box.transform[12], shipyard::slipA.x) && near(box.transform[14], z) &&
            near(b.lo[1], shipyard::slipTop) && near(b.hi[1], shipyard::keelBlockTop))
            return true;
    }
    return false;
}

bool checkWalk(const sea::Ship& ship) {
    const auto* floor = shipyard::deck(ship);
    if (!floor) return false;
    const shipyard::Gangplank ramp(ship, *floor);
    shipyard::Walker walker;
    const auto hull = shipyard::preview(ship, sea::BuildTradition::English, 3);
    if (shipyard::hasDeck(hull)) return false;
    walker.cross();
    walker.update(hull, 0.1f, 0, 0);
    if (walker.crossing() || walker.onDeck()) return false;

    // Try walking off the seaward end of the dock and through a crane.
    walker.heading = 0;
    for (int i = 0; i < 90; ++i) walker.update(ship, 0.1f, -1, 0);
    if (walker.z <= shipyard::dock.z - shipyard::dock.length / 2 || walker.z > -16) return false;
    walker.x = 23;
    for (int i = 0; i < 90; ++i) walker.update(ship, 0.1f, 1, 0);
    if (walker.z >= -2.9f || walker.z < -4) return false;

    // Cross the join between dock and slipway, stopping before the raised bank.
    walker.x = shipyard::shoreX + shipyard::slipA.x + 2;
    walker.z = shipyard::dock.z + shipyard::dock.length / 2 - 1;
    for (int i = 0; i < 120; ++i) walker.update(ship, 0.1f, 1, 0);
    if (walker.z < shipyard::shoreZ + shipyard::slipA.z ||
        !shipyard::onSlip(walker.x, walker.z)) return false;

    // Walk from the dock onto the ramp and follow the rendered surfaces up,
    // over the rail and down to the actual top face of the deck.
    walker.x = ramp.footX + 0.1f;
    walker.z = ramp.z;
    walker.heading = -1.5707963f;
    walker.update(ship, 0.1f, 1, 0);
    if (!walker.crossing()) return false;
    float top = 0;
    for (int i = 0; i < 60 && walker.crossing(); ++i) {
        walker.update(ship, 0.1f, 0, 0);
        top = std::max(top, walker.y);
        if (!near(walker.y, ramp.height(walker.x))) return false;
    }
    if (!walker.onDeck() || !near(top, ramp.railY) || !near(walker.y, ramp.deckY)) return false;
    // The deck ends well short of the ship's bow.
    walker.heading = 0;
    for (int i = 0; i < 60; ++i) walker.update(ship, 0.1f, 1, 0);
    const float end = float(floor->position.z + floor->bounds.z / 2);
    if (walker.z >= end || walker.z < end - 0.7f) return false;
    walker.cross();
    walker.update(ship, 0, 0, 0);
    if (!walker.crossing()) return false;
    for (int i = 0; i < 60; ++i) walker.update(ship, 0.1f, 0, 0);
    if (walker.onDeck() || walker.crossing() || !near(walker.y, shipyard::slipTop)) return false;
    // Striking the deck mid-crossing must return the player to safe footing.
    walker.cross();
    walker.update(ship, 0.1f, 0, 0);
    walker.update(hull, 0.1f, 0, 0);
    return !walker.crossing() && !walker.onDeck() && near(walker.y, shipyard::slipTop);
}
} // namespace

int main() {
    int defects = town::printBuildings();
    sea::ShipConfig current;
    auto ship = sea::makeShipFromConfig(current);
    auto handling = sea::bakeHullProfile(ship);
    // Use a real overload, beyond the tiny refit's enclosed volume.
    auto small = sea::makeShipFromConfig({.length = 8, .width = 3, .depth = 2});
    const double cargo = sea::getShipStats(small).floatMargin + 100;
    ship.systems.cargo_mass = cargo;
    sea::damageRig(ship, 0.5);
    shipyard::Refit refit;
    refit.begin(current, ship);
    int placed = int(ship.pieces.size());
    refit.shape.length = 8;
    refit.shape.width = 3;
    refit.shape.depth = 2;
    refit.reshape(current, ship, placed);
    if (refit.launch(current, ship, handling) || ship.bounds.length != 12 || handling.length != 12 ||
        sea::rigIntegrity(ship) != 0.5 || current.length != 12) {
        std::puts("A rejected refit modified the ship");
        ++defects;
    }
    refit.shape.length = 24;
    refit.reshape(current, ship, placed);
    if (!refit.launch(current, ship, handling) || handling.length != 24 || current.length != 24 ||
        placed != int(ship.pieces.size()) || ship.systems.cargo_mass != cargo) {
        std::puts("A valid refit lost the handling, cargo or reveal state");
        ++defects;
    }
    for (const auto& slip : {shipyard::slipA, shipyard::slipB}) {
        if (!supportedSlip(slip)) {
            std::printf("Missing slipway or support piles at (%.1f, %.1f)\n", slip.x, slip.z);
            ++defects;
        }
    }
    for (float offset : {-4.0f, 0.0f, 4.0f}) {
        if (!hasKeelBlock(shipyard::slipA.z + offset)) {
            std::printf("Missing or misaligned keel block at offset %.1f on slip A\n", offset);
            ++defects;
        }
    }
    for (const auto& cfg : {sea::ShipConfig{}, sea::ShipConfig{.length = 8, .width = 3, .depth = 2},
                            sea::ShipConfig{.length = 24, .width = 9, .depth = 3.6}}) {
        if (!checkWalk(sea::makeShipFromConfig(cfg))) {
            std::printf("Failed dock, gangplank or deck walk on %.1f m hull\n", cfg.length);
            ++defects;
        }
    }
    return defects == 0 ? 0 : 1;
}
