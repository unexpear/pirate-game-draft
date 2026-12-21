// Sea Trial — GPU water (Milestone 0+1). Public domain (Unlicense).
#include "water_gpu.h"

#include "island_terrain.hpp"
#include "ship_model.hpp" // sea::Wave
#include "shadow_gpu.h"

#include <bgfx/bgfx.h>

#include <algorithm>
#include <cmath>

#include "shader_program.h"
#include "vs_water.sc.bin.h"
#include "fs_water.sc.bin.h"

namespace {

struct PosVertex { float x, y, z; };

constexpr int kCells = 200;
static_assert((kCells + 1) * (kCells + 1) <= 65536); // 16-bit indices
// Tight spacing resolves short chop near the hull. Stretch the outer cells
// into the haze instead of spending the same number of vertices at the horizon.
float gridPosition(int i) {
    const float u = 2.0f * i / kCells - 1.0f;
    return u * (50.0f + 195.0f * u * u);
}

bgfx::VertexLayout s_layout;
bgfx::VertexBufferHandle s_vbh = BGFX_INVALID_HANDLE;
bgfx::IndexBufferHandle s_ibh = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle s_program = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_waveA = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_waveB = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_waveTime = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_waveOffset = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_lightDir = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_camPos = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_landCut = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_fog = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_ship = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_shipDyn = BGFX_INVALID_HANDLE;
bgfx::TextureHandle s_seabed = BGFX_INVALID_HANDLE;
bgfx::UniformHandle s_seabedSampler = BGFX_INVALID_HANDLE;

// Sample the same 140 cells as island_gpu so surf follows the beach, even at
// the inlets. R8 covers -12 to +3 metres with about 6 cm of precision.
constexpr int kBedCells = 140;
bgfx::TextureHandle makeSeabed() {
    constexpr int size = kBedCells + 1;
    constexpr float extent = island_terrain::extent;
    constexpr float step = 2.0f * extent / kBedCells;
    std::vector<uint8_t> bed(size * size);
    for (int z = 0; z < size; ++z) {
        for (int x = 0; x < size; ++x) {
            const float h = island_terrain::heightAt(x * step - extent, z * step - extent);
            bed[z * size + x] = uint8_t(std::clamp(h + 12.0f, 0.0f, 15.0f) * 17.0f + 0.5f);
        }
    }
    return bgfx::createTexture2D(size, size, false, 1, bgfx::TextureFormat::R8,
        BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, bgfx::copy(bed.data(), uint32_t(bed.size())));
}

void destroyIfValid(bgfx::UniformHandle& h) { if (bgfx::isValid(h)) { bgfx::destroy(h); h = BGFX_INVALID_HANDLE; } }

} // namespace

namespace water_gpu {

void init() {
    s_layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();

    const int vn = kCells + 1;
    std::vector<PosVertex> verts(size_t(vn) * vn);
    for (int r = 0; r < vn; ++r) {
        for (int c = 0; c < vn; ++c) {
            const float x = gridPosition(c);
            const float z = gridPosition(r);
            verts[size_t(r) * vn + c] = { x, 0.0f, z };
        }
    }
    std::vector<uint16_t> idx;
    idx.reserve(size_t(kCells) * kCells * 6);
    for (int r = 0; r < kCells; ++r) {
        for (int c = 0; c < kCells; ++c) {
            const uint16_t a = uint16_t(r * vn + c);
            const uint16_t b = uint16_t(a + 1);
            const uint16_t d = uint16_t(a + vn);
            const uint16_t e = uint16_t(d + 1);
            idx.push_back(a); idx.push_back(d); idx.push_back(b);
            idx.push_back(b); idx.push_back(d); idx.push_back(e);
        }
    }

    s_vbh = bgfx::createVertexBuffer(bgfx::copy(verts.data(), uint32_t(verts.size() * sizeof(PosVertex))), s_layout);
    s_ibh = bgfx::createIndexBuffer(bgfx::copy(idx.data(), uint32_t(idx.size() * sizeof(uint16_t))));

    s_program = SEA_PROGRAM(water);

    u_waveA = bgfx::createUniform("u_waveA", bgfx::UniformType::Vec4, 6);
    u_waveB = bgfx::createUniform("u_waveB", bgfx::UniformType::Vec4, 6);
    u_waveTime = bgfx::createUniform("u_waveTime", bgfx::UniformType::Vec4);
    u_waveOffset = bgfx::createUniform("u_waveOffset", bgfx::UniformType::Vec4);
    u_lightDir = bgfx::createUniform("u_lightDir", bgfx::UniformType::Vec4);
    u_camPos = bgfx::createUniform("u_camPos", bgfx::UniformType::Vec4);
    u_landCut = bgfx::createUniform("u_landCut", bgfx::UniformType::Vec4);
    u_fog = bgfx::createUniform("u_fog", bgfx::UniformType::Vec4);
    u_ship = bgfx::createUniform("u_ship", bgfx::UniformType::Vec4);
    u_shipDyn = bgfx::createUniform("u_shipDyn", bgfx::UniformType::Vec4);
    s_seabedSampler = bgfx::createUniform("s_seabed", bgfx::UniformType::Sampler);
    s_seabed = makeSeabed();
}

void shutdown() {
    destroyIfValid(u_waveA);
    destroyIfValid(u_waveB);
    destroyIfValid(u_waveTime);
    destroyIfValid(u_waveOffset);
    destroyIfValid(u_lightDir);
    destroyIfValid(u_camPos);
    destroyIfValid(u_landCut);
    destroyIfValid(u_fog);
    destroyIfValid(u_ship);
    destroyIfValid(u_shipDyn);
    destroyIfValid(s_seabedSampler);
    if (bgfx::isValid(s_seabed)) { bgfx::destroy(s_seabed); s_seabed = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_program)) { bgfx::destroy(s_program); s_program = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_ibh)) { bgfx::destroy(s_ibh); s_ibh = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_vbh)) { bgfx::destroy(s_vbh); s_vbh = BGFX_INVALID_HANDLE; }
}

void render(uint16_t viewId, const std::vector<sea::Wave>& waves, float t,
            float eyeX, float eyeY, float eyeZ, float offsetX, float offsetZ,
            float cutX, float cutZ, float cutR,
            float shipSin, float shipCos, float shipHalfLen, float shipHalfBeam, float shipSpeed) {
    float waveA[6][4] = {};
    float waveB[6][4] = {};
    const int n = int(waves.size() < 6 ? waves.size() : 6);
    for (int i = 0; i < n; ++i) {
        const sea::Wave& w = waves[size_t(i)];
        waveA[i][0] = std::cos(float(w.direction));
        waveA[i][1] = std::sin(float(w.direction));
        waveA[i][2] = float(w.amplitude);
        waveA[i][3] = float(w.wavelength);
        waveB[i][0] = float(w.speed);
        waveB[i][1] = float(w.phase);
    }
    // Any unused slots (n < 6) stay zero-amplitude; give them wavelength 1 so the
    // shader's k = 2*pi/wavelength stays finite (amp 0 contributes nothing).
    for (int i = n; i < 6; ++i) waveA[i][3] = 1.0f;
    bgfx::setUniform(u_waveA, waveA, 6);
    bgfx::setUniform(u_waveB, waveB, 6);
    const float timeV[4] = { t, 0.0f, 0.0f, 0.0f };
    bgfx::setUniform(u_waveTime, timeV);
    const float offV[4] = { offsetX, offsetZ, 0.0f, 0.0f };
    bgfx::setUniform(u_waveOffset, offV);
    const float lightV[4] = { 0.42f, 0.68f, -0.55f, 0.0f };
    bgfx::setUniform(u_lightDir, lightV);
    const float camV[4] = { eyeX, eyeY, eyeZ, 0.0f };
    bgfx::setUniform(u_camPos, camV);
    // No terrain in the separate Build scene. Align the outer terrain
    // vertices with the first and last texel centres in Sail.
    constexpr float bedUvScale = kBedCells / ((kBedCells + 1) * 2.0f * island_terrain::extent);
    const float cutV[4] = { cutX, cutZ, cutR, shipHalfLen > 0 && cutR > 0 ? bedUvScale : 0.0f };
    bgfx::setUniform(u_landCut, cutV);
    bgfx::setTexture(3, s_seabedSampler, s_seabed);
    // Horizon fog: colour matches the sky horizon (sky_gpu), far ~ grid reach.
    const float fogV[4] = { 0.90f, 0.85f, 0.74f, 230.0f };
    bgfx::setUniform(u_fog, fogV);
    const float shipV[4] = { shipSin, shipCos, shipHalfLen, shipHalfBeam };
    bgfx::setUniform(u_ship, shipV);
    const float shipDynV[4] = { shipSpeed, t, 0.0f, 0.0f };
    bgfx::setUniform(u_shipDyn, shipDynV);

    shadow::bindRead(4);
    bgfx::setVertexBuffer(0, s_vbh);
    bgfx::setIndexBuffer(s_ibh);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                   | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
    bgfx::submit(viewId, s_program);
}

} // namespace water_gpu
