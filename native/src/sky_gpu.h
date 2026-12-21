// Sea Trial — sky backdrop. Public domain (Unlicense).
#pragma once

#include <cstdint>

namespace sky_gpu {

void init();
void shutdown();

// Draw the sky and drifting clouds on `viewId` (drawn behind everything via far depth).
void render(uint16_t viewId, const float top[3], const float horizon[3], float timeSec);

} // namespace sky_gpu
