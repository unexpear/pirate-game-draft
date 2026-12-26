// Sea Trial — sky backdrop. Public domain (Unlicense).
#pragma once

#include <cstdint>

namespace sky_gpu {

void init();
void shutdown();

inline constexpr float horizon[] = { 0.90f, 0.85f, 0.74f };

// Both passes use the same daylight gradient and drifting cloud lattice.
void bind(float timeSec);
void render(uint16_t viewId, float timeSec);

} // namespace sky_gpu
