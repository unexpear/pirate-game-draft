// Check stern tracks and shader inputs without a graphics device.
#include "wake.hpp"

#include <cstdio>
#include <numbers>

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failures;
    };
    auto near = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
    sea::WakeTrail trail;
    for (int i = 0; i <= 10; ++i) trail.update(i * 0.1f, 0, 0, i * 0.1f, 0, 6, 2);
    check(trail.points(0, 0)[0][2] < 0 && trail.strength() == 0 &&
          trail.halfLength() == 6 && trail.halfBeam() == 2,
          "Swinging at anchor leaves no wash");

    auto straight = [](int hz) {
        sea::WakeTrail wake;
        for (int i = 0; i < 17 * hz; ++i) {
            const float t = float(i) / hz;
            wake.update(t, 12, 4 * t, 0, 4, 6, 2);
        }
        wake.update(17.2f, 12, 68.8f, 0, 4, 6, 2);
        return wake.points(12, 68.8f);
    };
    const auto fast = straight(60), slow = straight(7);
    bool even = true;
    for (std::size_t i = 0; i < fast.size(); ++i) {
        const float age = i ? 0.4f + 0.8f * (i - 1) : 0;
        even &= near(fast[i][2], age) && near(fast[i][1], -6 - 4 * age) && fast[i][0] == 0;
        for (int j = 0; j < 4; ++j) even &= near(fast[i][j], slow[i][j]);
    }
    check(even, "Long runs keep the newest 12 points at the same positions across frame rates");

    trail.update(1, 0, 0, 0, 4, 6, 2);
    trail.update(1.8f, 0, 3.2f, 0, 4, 6, 2);
    trail.update(2.6f, 3.2f, 3.2f, std::numbers::pi_v<float> / 2, 7, 6.1f, 2.1f);
    const auto turn = trail.points(3.2f, 3.2f);
    check(near(turn[0][0], -6.1f) && near(turn[0][1], 0) &&
          near(turn[1][0], -3.2f) && near(turn[1][1], -6) && near(turn[2][1], -9.2f) &&
          turn[1][3] > 0 && turn[1][3] < turn[0][3] && turn[0][3] == 1 && turn[3][2] < 0,
          "A turn and changing waterline preserve the earlier course and speed");
    const auto offset = trail.points(12, -4);
    check(near(trail.x(), 3.2f) && near(trail.z(), 3.2f) &&
          near(offset[0][0], trail.x() - 12 - trail.halfLength() * std::sin(trail.heading())) &&
          near(offset[1][0], -12) && near(offset[1][1], 1.2f) && offset[1][2] == turn[1][2],
          "A patrol wake remains in world space as the player moves");
    trail.update(2.6f, 3.2f, 3.2f, 0, 0, 6, 2);
    check(trail.points(3.2f, 3.2f) == turn, "Pausing freezes the trail");
    for (int i = 1; i <= 9; ++i) {
        trail.update(2.6f + i, 3.2f, 3.2f, std::numbers::pi_v<float> / 2, 0, 6.1f, 2.1f);
        if (i == 2) {
            const auto stopped = trail.points(0, 0);
            check(trail.strength() == 0 && near(stopped[4][2], 2.8f) && near(stopped[4][3], turn[1][3]),
                  "Stopping preserves the old wash while it ages");
        }
    }
    check(trail.points(0, 0)[0][2] < 0, "The final wake disappears after stopping");

    auto restart = [&](float time, float x) {
        trail.update(time, x, 0, 0, 4, 6, 2);
        const auto points = trail.points(x, 0);
        return points[0][2] == 0 && points[1][2] < 0;
    };
    trail.update(12, 0, 0, 0, 4, 6, 2);
    check(restart(12.1f, 80) && restart(20, 80) && restart(1, 80),
          "Teleports, clock gaps and rewinds cannot draw connecting lines");
    trail.clear();
    check(trail.halfLength() == 0 && trail.halfBeam() == 0 && trail.strength() == 0 &&
          trail.points(0, 0)[0][2] < 0, "Clearing resets the trail and hull inputs");
    return failures ? 1 : 0;
}
