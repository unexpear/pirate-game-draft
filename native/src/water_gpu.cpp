// Sea Trial — GPU water (Milestone 0+1). Public domain (Unlicense).
#include "water_gpu.h"

#include "island_terrain.hpp"
#include "ship_model.hpp" // sea::Wave
#include "shadow_gpu.h"
#include "sky_gpu.h"

#include <bgfx/bgfx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>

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
bgfx::UniformHandle u_wind = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_ship = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_shipDyn = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_wake = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_wakeBounds = BGFX_INVALID_HANDLE;
bgfx::TextureHandle s_detail = BGFX_INVALID_HANDLE;
bgfx::UniformHandle s_detailSampler = BGFX_INVALID_HANDLE;
bgfx::TextureHandle s_seabed = BGFX_INVALID_HANDLE;
bgfx::UniformHandle s_seabedSampler = BGFX_INVALID_HANDLE;

// Two reads from one seamless tile give the water moving short waves, foam
// breakup and fine caustic lines. Integer frequencies wrap on both axes.
bgfx::TextureHandle makeDetail() {
    constexpr int size = 256;
    float sine[size];
    for (int i = 0; i < size; ++i) sine[i] = std::sin(2 * std::numbers::pi_v<float> * i / size);
    std::mt19937 rng(31917);
    struct Train { int x, z, phase; float nx, nz; };
    Train trains[32];
    for (auto& w : trains) {
        const int x = 6 + int(rng() % 27), z = int(rng() % 33) - 16;
        const float k = std::sqrt(float(x * x + z * z));
        w = {x, z, int(rng() % size), x / k, z / k};
    }
    bgfx::TextureInfo info;
    bgfx::calcTextureSize(info, size, size, 1, false, true, 1, bgfx::TextureFormat::RGBA8);
    const bgfx::Memory* data = bgfx::alloc(info.storageSize);
    uint8_t* level = data->data;
    auto pack = [](float x) { return uint8_t(std::clamp(127.5f + 14.0f * x, 0.0f, 255.0f) + 0.5f); };
    for (int z = 0; z < size; ++z) {
        for (int x = 0; x < size; ++x) {
            float dx = 0, dz = 0, height = 0, focus = 0;
            for (const auto& w : trains) {
                const int i = (w.x * x + w.z * z + w.phase) & (size - 1);
                const float slope = sine[(i + size / 4) & (size - 1)];
                dx += w.nx * slope;
                dz += w.nz * slope;
                height += sine[i];
                if (w.x < 16) focus += sine[i];
            }
            uint8_t* pixel = level + 4 * (z * size + x);
            pixel[0] = pack(dx);
            pixel[1] = pack(dz);
            pixel[2] = pack(height);
            pixel[3] = uint8_t(255.0f / (1.0f + 5.0f * focus * focus));
        }
    }
    // A box-filtered mip chain keeps specular glints stable at grazing angles.
    for (int n = size; n > 1; n /= 2) {
        uint8_t* next = level + 4 * n * n;
        for (int y = 0; y < n / 2; ++y) {
            for (int x = 0; x < n / 2; ++x) {
                for (int c = 0; c < 4; ++c) {
                    const uint8_t* p = level + 8 * (y * n + x) + c;
                    const int sum = p[0] + p[4] + p[4 * n] + p[4 * n + 4];
                    next[4 * (y * (n / 2) + x) + c] = uint8_t((sum + 2) / 4);
                }
            }
        }
        level = next;
    }
    return bgfx::createTexture2D(size, size, true, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_NONE, data);
}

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

// Match the two hulls and 12 samples per hull in fs_water.sc.
constexpr int kWakeCount = 2;
constexpr int kPointCount = int(sea::WakeTrail::Points{}.size());
static_assert(kPointCount == 12);

void bindWakes(std::span<const sea::WakeTrail> wakes, float x, float z, float windDir) {
    using Vec4 = std::array<float, 4>;
    std::array<Vec4, kWakeCount> hulls{}, positions{}, bounds{};
    std::array<sea::WakeTrail::Points, kWakeCount> trails{};
    int n = 0;
    for (const auto& wake : wakes) {
        if (n == kWakeCount) break;
        const auto points = wake.points(x, z);
        if (points[0][2] < 0) continue;
        const float beam = wake.halfBeam(), length = wake.halfLength();
        hulls[n] = {std::sin(wake.heading()), std::cos(wake.heading()), length, beam};
        positions[n] = {wake.x() - x, wake.z() - z, wake.strength(), 0};
        trails[n] = points;
        // Skip all segment work beyond the spreading stern wash.
        auto& box = bounds[n];
        box = {points[0][0], points[0][1], points[0][0], points[0][1]};
        for (const auto& p : points) {
            if (p[2] < 0) break;
            const float margin = 1.6f * beam + 2.1f * p[2] + 1.0f;
            for (int i = 0; i < 2; ++i) {
                box[i] = std::min(box[i], p[i] - margin);
                box[i + 2] = std::max(box[i + 2], p[i] + margin);
            }
        }
        ++n;
    }
    const float wind[4] = {std::sin(windDir), std::cos(windDir), float(n), 0};
    bgfx::setUniform(u_wind, wind);
    if (!n) return;
    bgfx::setUniform(u_ship, hulls.data(), kWakeCount);
    bgfx::setUniform(u_shipDyn, positions.data(), kWakeCount);
    bgfx::setUniform(u_wake, trails.data(), kWakeCount * kPointCount);
    bgfx::setUniform(u_wakeBounds, bounds.data(), kWakeCount);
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
    u_wind = bgfx::createUniform("u_wind", bgfx::UniformType::Vec4);
    u_ship = bgfx::createUniform("u_ship", bgfx::UniformType::Vec4, kWakeCount);
    u_shipDyn = bgfx::createUniform("u_shipDyn", bgfx::UniformType::Vec4, kWakeCount);
    u_wake = bgfx::createUniform("u_wake", bgfx::UniformType::Vec4, kWakeCount * kPointCount);
    u_wakeBounds = bgfx::createUniform("u_wakeBounds", bgfx::UniformType::Vec4, kWakeCount);
    s_detailSampler = bgfx::createUniform("s_waterDetail", bgfx::UniformType::Sampler);
    s_detail = makeDetail();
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
    destroyIfValid(u_wind);
    destroyIfValid(u_ship);
    destroyIfValid(u_shipDyn);
    destroyIfValid(u_wake);
    destroyIfValid(u_wakeBounds);
    destroyIfValid(s_detailSampler);
    if (bgfx::isValid(s_detail)) { bgfx::destroy(s_detail); s_detail = BGFX_INVALID_HANDLE; }
    destroyIfValid(s_seabedSampler);
    if (bgfx::isValid(s_seabed)) { bgfx::destroy(s_seabed); s_seabed = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_program)) { bgfx::destroy(s_program); s_program = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_ibh)) { bgfx::destroy(s_ibh); s_ibh = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_vbh)) { bgfx::destroy(s_vbh); s_vbh = BGFX_INVALID_HANDLE; }
}

void render(uint16_t viewId, const std::vector<sea::Wave>& waves, float t,
            float eyeX, float eyeY, float eyeZ, float offsetX, float offsetZ,
            float cutX, float cutZ, float cutR,
            float windDir, std::span<const sea::WakeTrail> wakes) {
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
    // Align the outer terrain vertices with the first and last texel centres.
    constexpr float bedUvScale = kBedCells / ((kBedCells + 1) * 2.0f * island_terrain::extent);
    const float cutV[4] = { cutX, cutZ, cutR, cutR > 0 ? bedUvScale : 0.0f };
    bgfx::setUniform(u_landCut, cutV);
    sky_gpu::bind(t);
    bgfx::setTexture(1, s_detailSampler, s_detail);
    bgfx::setTexture(3, s_seabedSampler, s_seabed);
    // Horizon fog: colour matches the sky horizon (sky_gpu), far ~ grid reach.
    const float fogV[4] = { sky_gpu::horizon[0], sky_gpu::horizon[1], sky_gpu::horizon[2], 230.0f };
    bgfx::setUniform(u_fog, fogV);
    bindWakes(wakes, offsetX, offsetZ, windDir);

    shadow::bindRead(4);
    bgfx::setVertexBuffer(0, s_vbh);
    bgfx::setIndexBuffer(s_ibh);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z
                   | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA);
    bgfx::submit(viewId, s_program);
}

} // namespace water_gpu
