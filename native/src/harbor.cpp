#include "harbor.hpp"

#include "island_terrain.hpp"
#include "ship_model.hpp"
#include "town.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace harbor {
namespace {

// Sample the same height field as the terrain mesh once. Keep the depths so
// different ships can draw different amounts of water in the same channel.
constexpr float cell = 0.5f;
constexpr float extent = island_terrain::extent;
constexpr int side = int(2 * extent / cell);
float center(int i) { return (i + 0.5f) * cell - extent; }
int index(float p) { return std::clamp(int((p + extent) / cell), 0, side - 1); }

std::vector<float> makeChart() {
    std::vector<float> bed(side * side);
    for (int row = 0; row < side; ++row)
        for (int col = 0; col < side; ++col)
            bed[row * side + col] = island_terrain::heightAt(center(col), center(row));

    // Include piers, pilings, moored hulls and the reef. Ignore overhead beams.
    for (const auto& box : town::scenery()) {
        const auto b = town::bounds(box);
        if (b.lo[1] > 2.0f || b.hi[1] < -2.0f) continue;
        for (int row = index(b.lo[2]); row <= index(b.hi[2]); ++row)
            for (int col = index(b.lo[0]); col <= index(b.hi[0]); ++col)
                bed[row * side + col] = 0;
    }
    return bed;
}

} // namespace

bool sail(float& x, float& z, float heading, float distance, const sea::HullProfile& hull) {
    const float sx = std::sin(heading), sz = std::cos(heading);
    const float len = float(hull.length) * 0.5f, beam = float(hull.beam) * 0.5f;
    const float rx = std::abs(sx) * len + std::abs(sz) * beam;
    const float rz = std::abs(sz) * len + std::abs(sx) * beam;
    const float margin = (std::abs(sx) + std::abs(sz)) * cell * 0.5f;
    static const auto bed = makeChart();

    // Intersect chart cells with the oriented hull rectangle. The world axes
    // limit the rows and columns, then check the two axes of the hull.
    auto clear = [&](float px, float pz) {
        if (std::abs(px) > extent + rx || std::abs(pz) > extent + rz) return true;
        for (int row = index(pz - rz); row <= index(pz + rz); ++row) {
            for (int col = index(px - rx); col <= index(px + rx); ++col) {
                if (bed[row * side + col] < -hull.draft) continue;
                const float dx = center(col) - px, dz = center(row) - pz;
                if (std::abs(dx * sx + dz * sz) <= len + margin &&
                    std::abs(dx * sz - dz * sx) <= beam + margin) return false;
            }
        }
        return true;
    };

    // Turning at a pier, launching a larger ship or starting a screenshot on
    // land can put the initial footprint in solid scenery. Find nearby water
    // without forcing the ship through the center of the island.
    if (!clear(x, z)) {
        constexpr float directions[][2] = {
            {1, 0}, {-1, 0}, {0, 1}, {0, -1},
            {0.7071f, 0.7071f}, {-0.7071f, 0.7071f}, {0.7071f, -0.7071f}, {-0.7071f, -0.7071f}
        };
        for (float r = 0.125f; r <= extent + rx + rz + cell; r += 0.125f) {
            for (const auto& dir : directions) {
                const float px = x + r * dir[0], pz = z + r * dir[1];
                if (clear(px, pz)) {
                    x = px;
                    z = pz;
                    return true;
                }
            }
        }
    }

    // Test along the path so a slow frame at travel speed cannot skip a pier.
    const int steps = std::max(1, int(std::ceil(std::abs(distance) / cell)));
    const float dx = sx * distance / steps, dz = sz * distance / steps;
    for (int i = 0; i < steps; ++i) {
        if (!clear(x + dx, z + dz)) return true;
        x += dx;
        z += dz;
    }
    return false;
}

} // namespace harbor
