cmake_minimum_required(VERSION 3.20)
project(sea_trial_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20) # bgfx/bx headers use C++20 features (designated initializers)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# All test runners work from a checkout without the graphics submodules.
option(SEA_TRIAL_BUILD_APP "Build the windowed app (SDL3 + bgfx + Dear ImGui). OFF = tests only." ON)

# Ship physics, terrain and scenery are shared by the game and its headless tests.
add_library(sea_trial_world STATIC
    src/port.cpp
    src/duel.cpp
    src/harbor.cpp
    src/island_terrain.cpp
    src/ship_model.cpp
    src/paint.cpp
    src/retouch.cpp
    src/paint_layers.cpp
    src/layer_raster.cpp
    src/cloth_art.cpp
    src/cloth_design.cpp
    src/editor_draft.cpp
    src/paint_session.cpp
    src/cloth_switch.cpp
    src/layer_memory.cpp
    src/selection_state.cpp
    src/history_paint.cpp
    src/history_transform.cpp
    src/design_io.cpp
    src/design_store.cpp
    src/save_slots.cpp
    src/town.cpp
)
target_include_directories(sea_trial_world PUBLIC src)
set(trial_targets sea_trial_world)
foreach(name town harbor duel port voyage wave wake ribs rigging handling lofting plank paint stability lettering ink
             layers raster clipboard transform retained overhang alignment group_copy group_save group_edit group_order
             cloth_design editor_draft design_store save_slots
             draft_history history_paint history_transform paint_view retouch selection_mask extra_shapes paint_effects
             selection_state paint_session cloth_switch sail_undo layer_memory layer_switch)
    add_executable(sea_trial_${name}_test src/${name}_test.cpp)
    target_link_libraries(sea_trial_${name}_test PRIVATE sea_trial_world)
    list(APPEND trial_targets sea_trial_${name}_test)
endforeach()
add_executable(sea_trial_selftest src/self_test.cpp)
target_link_libraries(sea_trial_selftest PRIVATE sea_trial_world)
foreach(target ${trial_targets} sea_trial_selftest)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endforeach()

enable_testing()
add_test(NAME brush_media COMMAND sea_trial_ink_test)
add_test(NAME cloth_lettering COMMAND sea_trial_lettering_test)
add_test(NAME hand_bent_planks COMMAND sea_trial_plank_test)
add_test(NAME sail_and_flag_paint COMMAND sea_trial_paint_test)
add_test(NAME cloth_layers COMMAND sea_trial_layers_test)
add_test(NAME layer_raster COMMAND sea_trial_raster_test)
add_test(NAME layer_clipboard COMMAND sea_trial_clipboard_test)
add_test(NAME layer_transforms COMMAND sea_trial_transform_test)
add_test(NAME retained_artwork COMMAND sea_trial_retained_test)
add_test(NAME layer_edge_preview COMMAND sea_trial_overhang_test)
add_test(NAME layer_alignment COMMAND sea_trial_alignment_test)
add_test(NAME group_clipboard COMMAND sea_trial_group_copy_test)
add_test(NAME group_persistence COMMAND sea_trial_group_save_test)
add_test(NAME group_transforms COMMAND sea_trial_group_edit_test)
add_test(NAME group_order COMMAND sea_trial_group_order_test)
add_test(NAME reusable_designs COMMAND sea_trial_cloth_design_test)
add_test(NAME design_library COMMAND sea_trial_design_store_test)
add_test(NAME editor_drafts COMMAND sea_trial_editor_draft_test)
add_test(NAME draft_recovery COMMAND sea_trial_save_slots_test)
add_test(NAME draft_history COMMAND sea_trial_draft_history_test)
add_test(NAME history_paint COMMAND sea_trial_history_paint_test)
add_test(NAME history_transform COMMAND sea_trial_history_transform_test)
add_test(NAME paint_view COMMAND sea_trial_paint_view_test)
add_test(NAME retouch COMMAND sea_trial_retouch_test)
add_test(NAME selection_mask COMMAND sea_trial_selection_mask_test)
add_test(NAME selection_state COMMAND sea_trial_selection_state_test)
add_test(NAME paint_session COMMAND sea_trial_paint_session_test)
add_test(NAME cloth_switch COMMAND sea_trial_cloth_switch_test)
add_test(NAME sail_undo COMMAND sea_trial_sail_undo_test)
add_test(NAME layer_memory COMMAND sea_trial_layer_memory_test)
add_test(NAME layer_switch COMMAND sea_trial_layer_switch_test)
add_test(NAME extra_shapes COMMAND sea_trial_extra_shapes_test)
add_test(NAME paint_effects COMMAND sea_trial_paint_effects_test)
add_test(NAME capsize_and_flooding COMMAND sea_trial_stability_test)
add_test(NAME design_tools COMMAND sea_trial_lofting_test)
add_test(NAME frame_shapes COMMAND sea_trial_ribs_test)
add_test(NAME custom_rig COMMAND sea_trial_rigging_test)
add_test(NAME rig_and_hull_handling COMMAND sea_trial_handling_test)
add_test(NAME construction_and_voyage COMMAND sea_trial_voyage_test)
add_test(NAME port_walk COMMAND sea_trial_port_test)
add_test(NAME patrol_encounter COMMAND sea_trial_duel_test)
add_test(NAME model_spine COMMAND sea_trial_selftest)
add_test(NAME town_layout COMMAND sea_trial_town_test)
add_test(NAME harbor_navigation COMMAND sea_trial_harbor_test)
add_test(NAME wave_profile COMMAND sea_trial_wave_test)
add_test(NAME wake_history COMMAND sea_trial_wake_test)

# --- Milestone 0, part 2: the app window ---
if(NOT SEA_TRIAL_BUILD_APP)
    return()
endif()

# SDL3 is vendored as a pinned submodule (extern/SDL). Build it static and
# minimal — no SDL tests/examples. No package manager involved.
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
add_subdirectory(extern/SDL EXCLUDE_FROM_ALL)
add_executable(sea_trial_png_test src/paint_file_test.cpp)
target_link_libraries(sea_trial_png_test PRIVATE sea_trial_world SDL3::SDL3-static)
add_test(NAME png_roundtrip COMMAND sea_trial_png_test)
add_executable(sea_trial_design_files_test src/design_files_test.cpp src/design_files.cpp)
target_link_libraries(sea_trial_design_files_test PRIVATE sea_trial_world SDL3::SDL3-static)
add_test(NAME design_exchange COMMAND sea_trial_design_files_test)

# bgfx (with bx + bimg) is vendored via the bgfx.cmake wrapper submodule.
# Tools ON: we need shaderc to compile the water shaders (bgfx_compile_shaders).
# Upstream bgfx builds with GENie/premake; the wrapper gives it CMake.
set(BGFX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS ON CACHE BOOL "" FORCE)
set(BGFX_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/bgfx.cmake EXCLUDE_FROM_ALL)

# The app: SDL3 + bgfx + Dear ImGui (self-contained bgfx renderer). Water and
# ship both render through the bgfx shader pipeline (shaders/ below).
set(BGFX_SRC ${CMAKE_CURRENT_SOURCE_DIR}/extern/bgfx.cmake/bgfx)
set(BGFX_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/extern/bgfx.cmake)
add_executable(sea_trial
    src/main.cpp
    src/yard_ui.cpp
    src/plank_ui.cpp
    src/paint_ui.cpp
    src/paint_settings.cpp
    src/layer_panel.cpp
    src/transform_ui.cpp
    src/dye.cpp
    src/paint_file.cpp
    src/design_files.cpp
    src/design_library.cpp
    src/draft_panel.cpp
    src/lettering.cpp
    src/ship_view.cpp
    src/water_gpu.cpp
    src/island_gpu.cpp
    src/sky_gpu.cpp
    src/shadow_gpu.cpp
    src/ship_mesh.cpp
    src/screenshot.cpp
    src/imgui/imgui_bgfx.cpp
    extern/imgui/imgui.cpp
    extern/imgui/imgui_draw.cpp
    extern/imgui/imgui_tables.cpp
    extern/imgui/imgui_widgets.cpp
)
target_include_directories(sea_trial PRIVATE
    src
    src/imgui
    extern/imgui
    extern/bgfx.cmake/bimg/include
)
find_package(Threads REQUIRED)
target_link_libraries(sea_trial PRIVATE sea_trial_world SDL3::SDL3-static bgfx bx bimg Threads::Threads)

# Compile just the shader profile used by the window's renderer.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(SHADER_PROFILE spirv)
    set(SHADER_DIR spirv)
    target_compile_definitions(sea_trial PRIVATE SEA_TRIAL_VULKAN)
else()
    set(SHADER_PROFILE s_5_0)
    set(SHADER_DIR dxbc)
endif()
include(${BGFX_ROOT}/cmake/bgfxToolUtils.cmake)
set(SHADER_OUT ${CMAKE_CURRENT_BINARY_DIR}/shaders)
set(SHADER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(VARYING ${SHADER_SRC}/varying.def.sc)

function(sea_trial_shader type file outvar)
    bgfx_compile_shaders(
        TYPE ${type}
        SHADERS ${SHADER_SRC}/${file}
        VARYING_DEF ${VARYING}
        OUTPUT_DIR ${SHADER_OUT}
        OUT_FILES_VAR ${outvar}
        INCLUDE_DIRS ${BGFX_SRC}/src ${SHADER_SRC}
        PROFILES ${SHADER_PROFILE}
        AS_HEADERS
    )
    set(${outvar} ${${outvar}} PARENT_SCOPE)
endfunction()

sea_trial_shader(VERTEX   vs_water.sc WATER_VS_OUT)
sea_trial_shader(FRAGMENT fs_water.sc WATER_FS_OUT)
sea_trial_shader(VERTEX   vs_town.sc TOWN_VS_OUT)
sea_trial_shader(VERTEX   vs_town_shadow.sc TOWN_SHADOW_VS_OUT)
sea_trial_shader(VERTEX   vs_mesh.sc  MESH_VS_OUT)
sea_trial_shader(FRAGMENT fs_mesh.sc  MESH_FS_OUT)
sea_trial_shader(VERTEX   vs_paint.sc PAINT_VS_OUT)
sea_trial_shader(FRAGMENT fs_paint.sc PAINT_FS_OUT)
sea_trial_shader(VERTEX   vs_terrain.sc TERRAIN_VS_OUT)
sea_trial_shader(FRAGMENT fs_terrain.sc TERRAIN_FS_OUT)
sea_trial_shader(VERTEX   vs_sky.sc SKY_VS_OUT)
sea_trial_shader(FRAGMENT fs_sky.sc SKY_FS_OUT)
sea_trial_shader(VERTEX   vs_shadow.sc SHADOW_VS_OUT)
sea_trial_shader(FRAGMENT fs_shadow.sc SHADOW_FS_OUT)
# shaderc's CMake wrapper tracks only the entry file and varying definitions.
foreach(shader IN ITEMS ${WATER_FS_OUT} ${MESH_FS_OUT} ${TERRAIN_FS_OUT})
    add_custom_command(OUTPUT ${shader} APPEND DEPENDS ${SHADER_SRC}/shadow_filter.sh)
endforeach()
foreach(shader IN ITEMS ${WATER_FS_OUT} ${SKY_FS_OUT})
    add_custom_command(OUTPUT ${shader} APPEND DEPENDS ${SHADER_SRC}/sky_light.sh)
endforeach()
target_sources(sea_trial PRIVATE ${TOWN_VS_OUT} ${TOWN_SHADOW_VS_OUT}
               ${PAINT_VS_OUT} ${PAINT_FS_OUT}
               ${WATER_VS_OUT} ${WATER_FS_OUT} ${MESH_VS_OUT} ${MESH_FS_OUT}
               ${TERRAIN_VS_OUT} ${TERRAIN_FS_OUT} ${SKY_VS_OUT} ${SKY_FS_OUT}
               ${SHADOW_VS_OUT} ${SHADOW_FS_OUT})
target_include_directories(sea_trial PRIVATE ${SHADER_OUT}/${SHADER_DIR})

# Graphical smoke tests are opt-in so CTest still runs on a headless checkout.
add_custom_target(check_shadows
    COMMAND ${CMAKE_COMMAND} "-DGAME=$<TARGET_FILE:sea_trial>" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/shadows.cmake"
    DEPENDS sea_trial
    VERBATIM
)
