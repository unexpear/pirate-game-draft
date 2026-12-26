// Sea Trial — cameras and GPU rendering for Sail and Build. Public domain (Unlicense).
#pragma once

#include "controls.hpp"
#include "wake.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace sea { struct DeckWalker; struct Ship; struct Wave; struct FloatPose; struct Piece; }
namespace port { struct Walker; }

namespace ship_view {

void init();
void shutdown();

// Override the sail-scene camera with a fixed free camera (scene space) — used
// for framed screenshots of the town/island. Pass enabled=false to restore the
// chase camera.
void setFreeCamera(bool enabled, float ex, float ey, float ez, float ax, float ay, float az);

// Chase camera behind `heading`, scrolling ocean at the ship's virtual world
// position (worldX/worldZ), and the ship riding the surface at `pose`, yawed to
// `heading`. The sail trims toward `windDir` and is reefed to `sailFullness`
// (0 = furled .. 1 = full canvas). `timeSec` drives the wave animation.
// `cut*` (world XZ centre + radius) carves the sea out under the island so land
// reads as land, not a box floating on the water; pass radius <= 0 for none.
void render(uint16_t viewId, const sea::Ship& ship, const std::vector<sea::Wave>& waves,
            const sea::FloatPose& pose, float timeSec, float heading,
            float worldX, float worldZ, float windDir, float sailFullness,
            int width, int height, float heelScale = 1.0f,
            float cutWorldX = 0.0f, float cutWorldZ = 0.0f, float cutR = 0.0f,
            std::span<const sea::WakeTrail> wakes = {}, sea::Orbit camera = {},
            const sea::DeckWalker* captain = nullptr, float rudder = 0);

// Draw a cannonball tracer at scene position (x,y,z) (defaults to our orange).
void renderTracer(uint16_t viewId, float x, float y, float z, float size,
                  float r = 1.0f, float g = 0.62f, float b = 0.16f);

// Draw a contact shadow on the water at scene (relX,relZ) with the given footprint.
void renderShadow(uint16_t viewId, float relX, float relZ, float halfWid, float halfLen);

// Wall-audit debug. setWallDebug tints each building's four wall panels a
// distinct colour (1 front red, 2 right blue, 3 back yellow, 4 left green) and
// paints its number on it. setDebugCharacter drops a box-figure person into the
// town at island-local (x,z) so you can walk around and inside a building.
void setWallDebug(bool on);
// Render ONE isolated building on open ground (no town around it) so each wall
// can be inspected head-on along its whole length.
void setAuditOnly(bool on);

// ISOLATION TEST: render ONLY building `id` (1..isolateCount()), alone on flat
// ground with nothing else in the scene (no neighbours, sea, ships or props),
// and frame the camera on it from orbit view `view` (0 front-left, 1 front-right,
// 2 back-left, 3 back-right, 4 high, 5 front). id < 0 turns isolation off.
void setIsolate(int id, int view);
bool isolating();
int isolateCount();
const char* isolateName(int id);
// --list-buildings measures the town using the shared layout in town.hpp.
// Print the envelopes, a 4 m plan map and any clashes, hovering or buried
// buildings. Return the defect count without starting the renderer.
int printBuildings();

// Where the sun's shadow map should look this frame (scene space): around the
// ship, and — when the island is near or in view — over the town too.
// `withIsland` says whether the island's scenery belongs in the shadow pass.
void shadowFrame(float relX, float relZ, float& cx, float& cz, float& radius, bool& withIsland);
void setDebugCharacter(bool on, float x, float z, float heading, float yOffset = 0.0f);

// Draw the island (land + port + large shipyard) with its centre at scene
// offset (relX,relZ) relative to our ship at the origin.
void renderIsland(uint16_t viewId, float relX, float relZ);

// Town-local metres in both passes. The caller sets the sun's shadow view.
void renderTownScene(uint16_t viewId, const port::Walker& walker,
                     const std::vector<sea::Wave>& waves, float timeSec,
                     int width, int height, sea::Orbit camera = {});

// The boarding ramp and rails are present once the visible hull has a deck.
void renderGangplank(uint16_t viewId, const sea::Ship& ship);

// Build-mode scene: the hull up on a building STAND (keel blocks + shoring) at
// the island's shipyard. Orbit camera (`orbitAngle`) to look the ship over, or
// (`walk`) a third-person follow camera on a character walking the yard at
// (cx,cy,cz) facing `cheading`, stride animated by `walkPhase`.
struct ClothView {
    float z=0, top=0, height=0, width=0;
    // PaintView offsets as fractions of the visible canvas, right and down.
    float panX=0, panY=0;
    bool flag=false, flat=false, jib=false;
};
void renderBuildScene(uint16_t viewId, const sea::Ship& ship,
                      const std::vector<sea::Wave>& waves, float timeSec,
                      float orbitAngle, int width, int height,
                      bool walk, float cx, float cy, float cz, float cheading, float walkPhase,
                      float zoom = 1.0f, float elevation = 0.0f, float* vp = nullptr,
                      bool grid = false, float panelWidth = 0, float previewSails = 0,
                      const ClothView* cloth = nullptr, int plankSide=0, const sea::Piece* detail=nullptr);

} // namespace ship_view
