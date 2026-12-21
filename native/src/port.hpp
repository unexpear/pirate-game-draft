// On-foot exploration of Cayo Perdido, in island-local metres.
#pragma once

#include <array>

namespace port {

enum class Stop { Dock, Market, Shipwright, Tavern };

struct Station {
    Stop stop;
    const char* name;
    float x, y, z, heading;
};

const std::array<Station, 4>& stations();

struct Walker {
    float x = -3, y = 1.5f, z = -59, heading = 0, phase = 0;
    float cameraY = 1.5f; // filtered ground level for the follow camera

    void update(float dt, float move, float turn, bool run = false);
    const Station* nearby() const;
    float bearing(Stop stop) const; // world heading to the next part of the route
};

// Maximum fraction of the requested camera boom clear of scenery and terrain.
float cameraTravel(const Walker& player, float dx, float dy, float dz);

} // namespace port
