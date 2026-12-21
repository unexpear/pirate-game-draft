// Cayo Perdido's static scenery, shared by the renderer and the CPU tests.
#pragma once

#include <array>
#include <vector>

namespace town {

// Transform a unit cube into island-local metres. The first three rows are
// its scaled basis vectors, and the fourth row is the centre.
struct Box {
    std::array<float, 16> transform;
    float r, g, b, mat;
};

struct Aabb {
    std::array<float, 3> lo, hi;
};
Aabb bounds(const Box& box);

struct Options {
    int id = -1;              // a single building or group, -1 for the full town
    bool flatGround = false;  // isolate a building on a test plane
    bool wallDebug = false;
    bool auditOnly = false;
};

struct Envelope {
    float cx, cz, width, depth, height;
};

int buildingCount();
const char* buildingName(int id);
// Collect optional walkable surfaces separately from the packed GPU instances.
std::vector<Box> build(const Options& options = {}, std::vector<Aabb>* floors = nullptr);
const std::vector<Box>& scenery(); // cached normal layout, on the real terrain
Envelope envelope(const std::vector<Box>& boxes);
int printBuildings(); // returns the number of defects

} // namespace town
