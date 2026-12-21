// Minimal self-contained Dear ImGui (v1.92) renderer for bgfx. Public domain.
//
// No coupling to bgfx's example framework (entry / bgfx_utils / ImGuizmo). Owns
// the ImGui context, uses bgfx's precompiled ImGui shaders (embedded), and
// takes input fed directly from the app (SDL3). Call ImGui::* between
// beginFrame() and endFrame().
#pragma once

#include <cstdint>

namespace imgui_bgfx {

uint64_t imageId(uint16_t handle);
void init();
void shutdown();

// Input events are queued on ImGuiIO by the SDL event loop.
void beginFrame(int width, int height, float dt);

// Render the accumulated ImGui draw data on the given bgfx view.
void endFrame(uint16_t viewId);

} // namespace imgui_bgfx
