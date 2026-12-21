// Regressions for the navigable shore and the hulls on the stocks.
#include "harbor.hpp"
#include "island_terrain.hpp"
#include "shipyard.hpp"
#include "town.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>

int main() {
    int failed = 0;
    auto check = [&](bool pass, const char* name) {
        std::printf("%s: %s\n", pass ? "PASS" : "FAIL", name);
        if (!pass) ++failed;
    };
    constexpr float pi = std::numbers::pi_v<float>;
    const auto ship = sea::makeShipFromConfig({});
    const auto hull = sea::bakeHullProfile(ship);

    float x = 100, z = -14;
    check(harbor::sail(x, z, -pi / 2, 55, hull) && x - hull.length / 2 >= 68 && x < 85,
          "East approach stops before the ship hall, outside the old 56 m circle");
    check(!harbor::sail(x, z, pi / 2, 10, hull) && x > 85, "Can turn away after grounding");
    x = 67; z = -14;
    check(harbor::sail(x, z, 0, 0, hull) && island_terrain::heightAt(x, z) < -hull.draft &&
          !harbor::sail(x, z, 0, 0, hull), "Spawn inside the hall resolves to navigable water");
    x = -2; z = -100;
    check(harbor::sail(x, z, 0, 200, hull) && z + hull.length / 2 <= -73 && z >= -81,
          "Bow stops at the long pier even on a large travel step");
    x = 10; z = -100;
    check(!harbor::sail(x, z, 0, 30, hull), "The channel between piers stays open");
    x = 40; z = -90;
    check(harbor::sail(x, z, 0, 25, hull) && z <= -73, "Lighthouse reef blocks the bow");
    x = 31; z = -90;
    check(harbor::sail(x, z, 0, 25, hull) && z <= -73, "Moored galleon blocks the bow");
    x = shipyard::slipB.x; z = -90;
    check(harbor::sail(x, z, 0, 65, hull) && z + hull.length / 2 <= shipyard::slipB.z - shipyard::slipB.length / 2,
          "Slipway B blocks an approach from seaward");
    x = 0; z = 110;
    check(harbor::sail(x, z, pi, 100, hull) && z > 56 && island_terrain::heightAt(x, z) < -hull.draft,
          "Unbuilt north shore follows the terrain");
    auto deep = hull;
    deep.draft += 1.5;
    float deepX = 0, deepZ = 110;
    check(harbor::sail(deepX, deepZ, pi, 100, deep) && deepZ > z,
          "Deeper draft grounds sooner on the same shore");

    // Measure the visible port against the same seabed used by navigation.
    int piers = 0, boats = 0;
    bool pilesMeet = true, boatsClear = true;
    for (const auto& box : town::scenery()) {
        const auto b = town::bounds(box);
        if (b.hi[2] > -44 || b.hi[0] > 35 || b.lo[0] < -35) continue;
        const float width = b.hi[0] - b.lo[0], length = b.hi[2] - b.lo[2];
        if (width > 4 && width < 5 && length > 15) {
            ++piers;
            bool supports[2][2] = {};
            for (const auto& post : town::scenery()) {
                const float px = post.transform[12], pz = post.transform[14];
                if (px <= b.lo[0] || px >= b.hi[0] || pz <= b.lo[2] || pz >= b.hi[2]) continue;
                const auto pile = town::bounds(post);
                if (pile.lo[1] >= b.lo[1]) continue;
                const float bed = island_terrain::heightAt(px, pz);
                pilesMeet &= std::abs(pile.hi[1] - b.lo[1]) < 0.001f && pile.lo[1] <= bed && bed < 0;
                supports[px > box.transform[12]][pz > box.transform[14]] = true;
            }
            pilesMeet &= supports[0][0] && supports[0][1] && supports[1][0] && supports[1][1];
        } else if (length >= 7 && width >= 2.5f && width <= 6 && b.lo[1] < 1) {
            ++boats;
            boatsClear &= b.lo[1] < 0 && b.hi[1] > 0;
            for (float px : {b.lo[0], b.hi[0]})
                for (float pz : {b.lo[2], b.hi[2]})
                    boatsClear &= island_terrain::heightAt(px, pz) < b.lo[1];
        }
    }
    check(piers == 3 && pilesMeet, "All three pier decks rest on piles reaching the seabed");
    check(boats == 4 && boatsClear, "Three fishing boats and the galleon float clear of the seabed");

    const auto yard = shipyard::yardHull();
    const auto pose = shipyard::onBlocks(yard, shipyard::keelBlockTop);
    const auto& keel = yard.pieces.front();
    check(keel.type == "keel" && std::abs(pose.heaveY + keel.position.y - keel.bounds.y / 2
          - shipyard::keelBlockTop) < 0.001, "Yard keel rests flush on the blocks");
    check(yard.bounds.width < shipyard::slipA.width && yard.bounds.length < shipyard::slipA.length &&
          yard.systems.sail_count == 0 && yard.pieces.size() < ship.pieces.size(),
          "Unrigged hull fits the working slipway");
    const auto small = sea::makeShipFromConfig({.length = 8});
    const auto rebuilt = shipyard::preview(small, sea::BuildTradition::Viking, int(ship.pieces.size()));
    check(rebuilt.pieces.size() == small.pieces.size(), "Reveal count clamps when resizing a hull");
    return failed ? 1 : 0;
}
