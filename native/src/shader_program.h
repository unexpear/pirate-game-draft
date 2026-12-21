// Sea Trial — shaderc headers contain static byte arrays. Public domain (Unlicense).
#pragma once

#include <bgfx/bgfx.h>
#include <cstdint>
#include <span>

namespace sea {

inline bgfx::ProgramHandle createProgram(std::span<const uint8_t> vertex,
                                         std::span<const uint8_t> fragment) {
    return bgfx::createProgram(
        bgfx::createShader(bgfx::copy(vertex.data(), uint32_t(vertex.size()))),
        bgfx::createShader(bgfx::copy(fragment.data(), uint32_t(fragment.size()))),
        true);
}

} // namespace sea

// bgfx_compile_shaders names each array after its file and target profile.
#if defined(SEA_TRIAL_VULKAN)
#define SEA_SHADER_PAIR(vs, fs) sea::createProgram(vs_##vs##_spv, fs_##fs##_spv)
#else
#define SEA_SHADER_PAIR(vs, fs) sea::createProgram(vs_##vs##_dxbc, fs_##fs##_dxbc)
#endif
#define SEA_PROGRAM(name) SEA_SHADER_PAIR(name, name)
