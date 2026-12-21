// Cayo Perdido. All coordinates are in metres relative to the island centre.
#pragma once

namespace island_terrain {

inline constexpr float extent = 92.0f; // half-width of the height field

// Height above mean sea level. Negative values give the submerged shelf.
float heightAt(float x, float z);

// The terrain and its colour pass share the same deterministic noise.
float fbm(float x, float z);

} // namespace island_terrain
