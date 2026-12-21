// Input state shared between SDL events and the simulation.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sea {

struct Orbit {
    float yaw = 0, elevation = 0, zoom = 1;
    bool manual = false;

    void drag(float dx, float dy) {
        manual = true;
        yaw = std::remainder(yaw + dx * 0.006f, 2 * std::numbers::pi_v<float>);
        elevation = std::clamp(elevation + dy * 0.005f, -0.27f, 1.15f);
    }
    void scroll(float amount) {
        zoom = std::clamp(zoom * std::exp(-0.12f * amount), 0.55f, 2.4f);
    }
};

struct Sails {
    int tier = 1;
    float held = 0, repeat = 0;

    // Process edges separately. A quick tap can begin and end in one frame,
    // and a second deliberate tap should not be lost to the hold timer.
    void step(int direction) {
        if (direction > 0 && tier < 2) ++tier;
        if (direction < 0 && tier > 0) --tier;
        repeat = 0.28f;
        held = 0;
    }
    void update(float dt, bool raise, bool lower) {
        if (dt <= 0) return;
        repeat = std::max(0.0f, repeat - dt);
        if (raise == lower) {
            held = 0;
            return;
        }
        if (repeat <= 0 && ((raise && tier < 2) || (lower && tier > 0))) step(raise ? 1 : -1);
        held = raise && tier == 2 ? held + dt : 0;
        if (held >= 0.45f) tier = 3;
    }
};

} // namespace sea
