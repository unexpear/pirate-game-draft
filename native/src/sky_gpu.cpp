// Sea Trial — sky backdrop. Public domain (Unlicense).
#include "sky_gpu.h"

#include <bgfx/bgfx.h>

#include <cmath>

#include "shader_program.h"
#include "vs_sky.sc.bin.h"
#include "fs_sky.sc.bin.h"

namespace {

struct SkyVertex { float x, y, z; };
// A single fullscreen triangle in clip space (covers [-1,1] with margin).
const SkyVertex kTri[3] = { { -1.0f, -1.0f, 0.0f }, { 3.0f, -1.0f, 0.0f }, { -1.0f, 3.0f, 0.0f } };

bgfx::VertexLayout s_layout;
bgfx::VertexBufferHandle s_vbh = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle s_prog = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_skyTop = BGFX_INVALID_HANDLE;
bgfx::UniformHandle u_skyHorizon = BGFX_INVALID_HANDLE;
bgfx::UniformHandle s_cloudSampler = BGFX_INVALID_HANDLE;
bgfx::TextureHandle s_cloudNoise = BGFX_INVALID_HANDLE;

// Bake the cloud lattice once. A filtered texture fetch replaces four hashes
// and their interpolation for each noise octave of every sky pixel.
bgfx::TextureHandle makeCloudNoise() {
    constexpr int size = 128;
    const bgfx::Memory* noise = bgfx::alloc(size * size);
    auto fract = [](float x) { return x - std::floor(x); };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float a = fract((x - size / 2) * 0.1031f);
            const float b = fract((y - size / 2) * 0.1031f);
            const float h = a * (b + 33.33f) + b * (a + 33.33f) + a * (a + 33.33f);
            const float value = fract(((a + h) + (b + h)) * (a + h));
            noise->data[y * size + x] = uint8_t(value * 255.0f + 0.5f);
        }
    }
    return bgfx::createTexture2D(size, size, false, 1, bgfx::TextureFormat::R8, BGFX_TEXTURE_NONE, noise);
}

} // namespace

namespace sky_gpu {

void init() {
    s_layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    s_vbh = bgfx::createVertexBuffer(bgfx::copy(kTri, sizeof(kTri)), s_layout);
    s_prog = SEA_PROGRAM(sky);
    u_skyTop = bgfx::createUniform("u_skyTop", bgfx::UniformType::Vec4);
    u_skyHorizon = bgfx::createUniform("u_skyHorizon", bgfx::UniformType::Vec4);
    s_cloudSampler = bgfx::createUniform("s_cloudNoise", bgfx::UniformType::Sampler);
    s_cloudNoise = makeCloudNoise();
}

void shutdown() {
    if (bgfx::isValid(s_cloudNoise)) { bgfx::destroy(s_cloudNoise); s_cloudNoise = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_cloudSampler)) { bgfx::destroy(s_cloudSampler); s_cloudSampler = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(u_skyHorizon)) { bgfx::destroy(u_skyHorizon); u_skyHorizon = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(u_skyTop)) { bgfx::destroy(u_skyTop); u_skyTop = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_prog)) { bgfx::destroy(s_prog); s_prog = BGFX_INVALID_HANDLE; }
    if (bgfx::isValid(s_vbh)) { bgfx::destroy(s_vbh); s_vbh = BGFX_INVALID_HANDLE; }
}

void bind(float timeSec) {
    const float t[4] = { 0.17f, 0.43f, 0.68f, timeSec };
    const float h[4] = { horizon[0], horizon[1], horizon[2], 1.0f };
    bgfx::setUniform(u_skyTop, t);
    bgfx::setUniform(u_skyHorizon, h);
    bgfx::setTexture(0, s_cloudSampler, s_cloudNoise);
}

void render(uint16_t viewId, float timeSec) {
    bind(timeSec);
    bgfx::setVertexBuffer(0, s_vbh);
    // Far-plane depth + LESS test: draws behind everything, order-independent.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
    bgfx::submit(viewId, s_prog);
}

} // namespace sky_gpu
