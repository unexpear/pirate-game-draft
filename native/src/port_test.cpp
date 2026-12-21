// Walk the rendered town with the same inputs and guidance as the player.
#include "port.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>

namespace {
using port::Walker;
using port::Stop;
bool near(float a, float b) { return std::abs(a - b) < 0.01f; }

bool tour(bool run, float dt) {
    Walker player;
    for (Stop goal : {Stop::Market, Stop::Shipwright, Stop::Tavern, Stop::Dock}) {
        float remaining = 32;
        while (!player.nearby() || player.nearby()->stop != goal) {
            if ((remaining -= dt) < 0) return false;
            player.heading = player.bearing(goal);
            player.update(dt, 1, 0, run);
            if (!std::isfinite(player.heading) || player.y < 1) return false;
        }
    }
    return true;
}
}

int main() {
    int failed = 0;
    auto check = [&](bool pass, const char* label) {
        std::printf("%s: %s\n", pass ? "PASS" : "FAIL", label);
        if (!pass) ++failed;
    };
    Walker player;
    check(player.nearby() && player.nearby()->stop == Stop::Dock, "Start on the main pier beside the dockhand");
    const auto travel = port::cameraTravel(player, 3, 0, 0);
    check(travel > 0.5f && travel < 0.7f, "Orbit camera stops short of the dockhand");
    player.update(6, -1, 0);
    check(player.z >= -73.15f && player.z < -72.8f && near(player.y, 1.5f), "Stop at pier end on a large step");
    player = {};
    player.heading = std::numbers::pi_v<float> / 2;
    player.update(2, 1, 0);
    check(player.x < -1.25f && player.x > -2, "Dockhand occupies real space");
    player = {};
    player.update(5, 1, 0);
    check(near(player.z, -42) && near(player.y, 4.2f), "Pier stairs reach the quay apron");
    player.update(10.3f, 1, 0);
    check(near(player.y, 18.1f) && player.z > -8 && player.z < -6, "Grand Stair reaches the market landing");
    player = {};
    player.update(9.5f, 1, 0);
    const auto camera = port::cameraTravel(player, 5, 1, 0);
    check(camera > 0 && camera < 0.4f && near(port::cameraTravel(player, 0, 1, -5), 1),
          "Camera retracts against customs and clears the lane");
    player.heading = std::numbers::pi_v<float> / 2;
    player.update(2, 1, 0, true);
    check(player.x < -2.1f, "Sprinting into a wall cannot tunnel through");
    check(tour(false, 1.0f/60), "Walk the market, shipwright and tavern route and return to the dock");
    check(tour(true, 0.1f), "Run the same route at 10 fps");
    return failed ? 1 : 0;
}
