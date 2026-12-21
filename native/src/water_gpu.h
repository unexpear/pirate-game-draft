// Sea Trial — GPU water (Milestone 0+1). Public domain (Unlicense).
//
// A solid, lit ocean surface: a dense flat grid displaced in the vertex shader
// by the same multi-frequency wave sum the CPU model uses (sea::sampleWater),
// so the drawn surface still matches the buoyancy math. Compiled shaders live
// in the build dir (bgfx_compile_shaders, DXBC or SPIR-V).
#pragma once

#include <cstdint>
#include <vector>

namespace sea { struct Wave; }

namespace water_gpu {

void init();
void shutdown();

// Submit the water surface on `viewId` (which must already have its camera set).
// `eye*` feeds the fresnel/specular term; `offset*` is the ship's virtual world
// position so the ocean scrolls as it sails. `cut*` carves a circular hole in
// the sea (world XZ centre + radius) so land isn't drawn over water — pass a
// radius <= 0 for open ocean with no cutout.
void render(uint16_t viewId, const std::vector<sea::Wave>& waves, float timeSec,
            float eyeX, float eyeY, float eyeZ, float offsetX, float offsetZ,
            float cutX = 0.0f, float cutZ = 0.0f, float cutR = 0.0f,
            float shipSin = 0.0f, float shipCos = 0.0f, float shipHalfLen = 0.0f,
            float shipHalfBeam = 0.0f, float shipSpeed = 0.0f);

} // namespace water_gpu
