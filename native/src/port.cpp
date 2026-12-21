#include "port.hpp"

#include "island_terrain.hpp"
#include "town.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace port {
namespace {

// A quarter-metre between samples resolves the shortest steps on the quay.
// The same navigation surface drives movement, NPC placement and directions.
constexpr float extent = island_terrain::extent;
constexpr float cell = 0.25f;
constexpr int side = int(2 * extent / cell) + 1;
constexpr float step = 0.48f;
constexpr float radius = 0.34f;

int index(float x) { return std::clamp(int(std::round((x + extent) / cell)), 0, side - 1); }
int tile(float x, float z) { return index(z) * side + index(x); }
float coord(int i) { return i * cell - extent; }

struct Streets {
    std::vector<float> ground;
    std::vector<town::Aabb> solids;
    std::array<Station, 4> people {{
        {Stop::Dock, "Dock", -0.75f, 0, -59, -1.57f},
        {Stop::Market, "Market", -10.5f, 0, -7, 1.57f},
        {Stop::Shipwright, "Shipwright", 20, 0, -37.75f, -1.57f},
        {Stop::Tavern, "Salt Kraken", 32, 0, -36.5f, -2.3f}
    }};

    Streets() : ground(side * side) {
        // Interpolate the triangles of the terrain mesh. Sampling the noise
        // directly would disagree at the steep banks cut around the piers.
        constexpr int n = 140; // same resolution as island_gpu::init
        constexpr float spacing = 2 * extent / n;
        std::vector<float> vertices((n + 1) * (n + 1));
        for (int row = 0; row <= n; ++row)
            for (int col = 0; col <= n; ++col)
                vertices[row * (n + 1) + col] = island_terrain::heightAt(col * spacing - extent, row * spacing - extent);
        for (int i = 0; i < side * side; ++i) {
            const float px = (i % side) * cell / spacing, pz = (i / side) * cell / spacing;
            const int x = std::min(int(px), n - 1), z = std::min(int(pz), n - 1);
            const float u = px - x, v = pz - z;
            const float* h = &vertices[z * (n + 1) + x];
            ground[i] = u + v < 1 ? (1 - u - v) * h[0] + u * h[1] + v * h[n + 1]
                                  : (u + v - 1) * h[n + 2] + (1 - u) * h[n + 1] + (1 - v) * h[1];
        }

        std::vector<town::Aabb> floors;
        const auto boxes = town::build({}, &floors);
        auto cover = [&](const town::Aabb& b, float margin, auto visit) {
            for (int z = index(b.lo[2] - margin); z <= index(b.hi[2] + margin); ++z)
                for (int x = index(b.lo[0] - margin); x <= index(b.hi[0] + margin); ++x)
                    if (coord(x) >= b.lo[0] - margin && coord(x) <= b.hi[0] + margin &&
                        coord(z) >= b.lo[2] - margin && coord(z) <= b.hi[2] + margin)
                        visit(ground[z * side + x]);
        };
        for (const auto& b : floors)
            cover(b, 0.001f, [&](float& y) { y = std::max(y, b.hi[1]); });
        solids.reserve(boxes.size());
        for (const auto& box : boxes) {
            const auto b = town::bounds(box);
            solids.push_back(b);
            cover(b, radius, [&](float& y) {
                if (b.lo[1] < y + 1.95f && b.hi[1] > y + step) y = -100;
            });
        }
        for (auto& person : people) {
            person.y = ground[tile(person.x, person.z)];
            for (int i = -3; i <= 3; ++i)
                for (int j = -3; j <= 3; ++j)
                    if (i * i + j * j < 9) ground[tile(person.x, person.z) + i + j * side] = -100;
        }
    }

    bool clear(int from, int to) const {
        return ground[to] > 0.65f && std::abs(ground[to] - ground[from]) <= step;
    }

    // Each reachable cell stores the next cell toward the destination. The
    // player can start anywhere on the connected paths, including mid-stair.
    std::vector<int> route(const Station& destination) const {
        std::vector<int> next(side * side, -1), open;
        const int center = tile(destination.x, destination.z);
        for (int i = -6; i <= 6; ++i) {
            for (int j = -6; j <= 6; ++j) {
                const int t = center + i + j * side;
                if (i * i + j * j <= 36 && std::abs(ground[t] - destination.y) <= step) {
                    next[t] = t;
                    open.push_back(t);
                }
            }
        }
        for (size_t i = 0; i < open.size(); ++i) {
            const int t = open[i];
            for (int delta : {-side, side, -1, 1}) {
                const int adjacent = t + delta;
                if (adjacent < 0 || adjacent >= side * side || next[adjacent] != -1 || !clear(t, adjacent)) continue;
                next[adjacent] = t;
                open.push_back(adjacent);
            }
        }
        return next;
    }
};

const Streets& streets() {
    static const Streets world;
    return world;
}
} // namespace

const std::array<Station, 4>& stations() { return streets().people; }

void Walker::update(float dt, float move, float turn, bool run) {
    if (dt <= 0) return;
    heading = std::remainder(heading + turn * 2.25f * dt, 2 * std::numbers::pi_v<float>);
    const auto& map = streets();
    // An invalid custom spawn (under water or in a stall) starts on the pier.
    if (map.ground[tile(x, z)] <= 0.65f) { *this = {}; return; }
    const float distance = move * dt * (run ? 6.1f : 3.4f);
    const int count = std::max(1, int(std::ceil(std::abs(distance) / (cell * 0.5f))));
    const float dx = std::sin(heading) * distance / count, dz = std::cos(heading) * distance / count;
    const float oldX = x, oldZ = z;
    for (int i = 0; i < count; ++i) {
        // Separate axes let the player slide along the fronts of buildings.
        if (map.clear(tile(x, z), tile(x + dx, z))) x += dx;
        if (map.clear(tile(x, z), tile(x, z + dz))) z += dz;
    }
    y = map.ground[tile(x, z)];
    cameraY = std::abs(y - cameraY) > 1 ? y : std::lerp(cameraY, y, -std::expm1(-12 * dt));
    const float moved = std::hypot(x - oldX, z - oldZ);
    phase = moved > 0 ? phase + moved * 2.65f : 0;
}

float Walker::bearing(Stop stop) const {
    const auto& goal = stations()[int(stop)];
    static std::array<std::vector<int>, 4> routes;
    auto& next = routes[int(stop)];
    if (next.empty()) next = streets().route(goal);
    int at = tile(x, z);
    const int start = at;
    for (int i = 0; i < 8 && next[at] != -1 && next[at] != at; ++i) at = next[at];
    if (at == start) return std::atan2(goal.x - x, goal.z - z);
    return std::atan2(coord(at % side) - x, coord(at / side) - z);
}

static float trace(const Walker& player, float dx, float dy, float dz, const Station* target) {
    const float origin[] = {player.x, player.cameraY + 1.55f, player.z};
    const float ray[] = {dx, dy, dz};
    float limit = 1;
    auto hit = [&](const town::Aabb& b) {
        float lo = 0, hi = limit;
        for (int i = 0; i < 3 && lo < hi; ++i) {
            const float a = b.lo[i] - origin[i] - 0.15f;
            const float c = b.hi[i] - origin[i] + 0.15f;
            if (std::abs(ray[i]) < 0.00001f) {
                if (a > 0 || c < 0) hi = -1;
            } else {
                lo = std::max(lo, std::min(a / ray[i], c / ray[i]));
                hi = std::min(hi, std::max(a / ray[i], c / ray[i]));
            }
        }
        if (lo < hi) limit = lo;
    };
    for (const auto& b : streets().solids) hit(b);
    for (const auto& p : stations()) {
        if (&p == target) continue;
        hit({{p.x - radius, p.y, p.z - radius}, {p.x + radius, p.y + 1.9f, p.z + radius}});
    }
    for (float t = 0.02f; t < limit; t += 0.02f)
        if (island_terrain::heightAt(origin[0] + t * dx, origin[2] + t * dz) > origin[1] + t * dy - 0.2f)
            return t - 0.02f;
    return limit;
}

float cameraTravel(const Walker& player, float dx, float dy, float dz) {
    return trace(player, dx, dy, dz, nullptr);
}

const Station* Walker::nearby() const {
    for (const auto& person : stations()) {
        const float dx = person.x - x, dz = person.z - z;
        if (std::hypot(dx, dz) < 2.8f && std::abs(person.y - y) < 1.25f &&
            trace(*this, dx, person.y - cameraY, dz, &person) >= 1)
            return &person;
    }
    return nullptr;
}

} // namespace port
