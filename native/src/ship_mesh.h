// Sea Trial — lit ship meshes (Milestone 0+1). Public domain (Unlicense).
//
// Fitted plank surfaces and instanced timber, rigging and crew are drawn
// under one ship transform shared by the camera and both lighting passes.
#pragma once

#include <cstdint>
#include <span>

namespace shipyard { struct LayerRaster; struct PaintHit; struct PaintProjection; }
namespace town { struct Box; }

namespace sea { enum class Stencil; enum class PaintStyle; struct Ship; struct FloatPose; struct Paint; }

namespace ship_mesh {

enum class Colors { Player, Patrol };

// The painter frames the same cloth that flies above the yard at sea.
inline constexpr float flagWidth=2.4f, flagHeight=1.35f;
inline constexpr float flagHoist=flagHeight+0.12f, staffRadius=0.06f;

void init();
void shutdown();

// Record the visible silk and sailcloth for the next mouse input sample.
void beginPaint(float focusZ,bool laidFlat,bool flag,int sail);
void endPaint(const float* vp,int width,int height);
void clearPaint();
void paintGrid(bool show);
void paintSelection(int x,int y,int w,int h,std::span<const uint8_t> mask);
void paintPreview(sea::Paint image);
uint16_t clothThumbnail(const sea::Paint& art,bool flag,int sail);
uint16_t designThumbnail(const sea::Paint& art,bool flag,int sail);
uint16_t layerThumbnail(const sea::Paint& art,bool flag,int sail,int layer);
// UVs 0..1 span the full source crop, including ink beyond the cloth.
uint16_t layerPreviewTexture(const shipyard::LayerRaster& source,bool pixel,int index);
uint16_t motifThumbnail(sea::Stencil pattern,sea::PaintStyle style);
shipyard::PaintHit paintHit(float mouseX,float mouseY,bool flag,int density,int sail);
const shipyard::PaintProjection& paintProjection();

// Local-space attachment points shared between the jib and its paint camera.
struct JibCut {
    float headY=0, headZ=0, tackY=0, tackZ=0, clewY=0, clewZ=0;
};
JibCut jibCut(const sea::Ship& ship,bool flat);

// Static town geometry is uploaded once and reused in both GPU passes.
void invalidateTown();
void renderTown(uint16_t viewId, std::span<const town::Box> boxes, float x, float z);

// Transform a point in deck coordinates into scene space using the same
// pitch, heel, heading and heave as the rendered ship.
void shipTransform(float* matrix, const sea::Ship& ship, const sea::FloatPose& pose,
                   float heading, float windDir, float sailFullness, float timeSec,
                   float posX, float posZ, float heelScale);

// Draw the ship on `viewId` (camera already set), riding at `pose`, yawed to
// `heading` (radians). The sail trims to the wind (`windDir`), luffs in irons
// (animated by `timeSec`), and reefs with `sailFullness` (0 = furled .. 1 = full
// canvas); the hull heels to leeward under sail. `posX`/`posZ` place the hull in
// the scene (0,0 = our ship at the scrolling-ocean origin).
void render(uint16_t viewId, const sea::Ship& ship, const sea::FloatPose& pose,
            float heading, float windDir, float sailFullness, float timeSec,
            float posX = 0.0f, float posZ = 0.0f, float heelScale = 1.0f,
            Colors colors = Colors::Player, bool helmsman = false, float rudder = 0.0f);

// Draw a single lit unit-cube marker (e.g. a cannonball tracer) at world (x,y,z).
void renderBox(uint16_t viewId, float x, float y, float z, float size,
               float r, float g, float b);

// Draw a soft translucent contact shadow (flattened dark quad) at (x,y,z) to
// ground a hull on the water/dock; sx/sz are the footprint extents.
void renderShadow(uint16_t viewId, float x, float y, float z, float sx, float sz, float alpha = 0.34f);

// Draw a lit box with independent x/y/z dimensions at world (x,y,z) — the
// building block for scenery (land, docks, warehouses, shipyard). `mat` picks the
// procedural surface: 0 = flat, 1 = timber planks (default), 2 = stone courses.
void renderBoxSized(uint16_t viewId, float x, float y, float z,
                    float sx, float sy, float sz, float r, float g, float b,
                    float mat = 1.0f);

// Draw the same unit cube using a precomputed model matrix (16 floats).
void renderBoxTransform(uint16_t viewId, const float* model,
                        float r, float g, float b, float mat = 1.0f);

// Feet at (x,y,z) in scene or parent space, facing local +Z at heading zero.
// Style 0 is the captain, 1..3 are town outfits. Phase zero is a standing pose.
void renderCharacter(uint16_t viewId, float x, float y, float z,
                     float heading, float walkPhase, int style = 0, const float* parent = nullptr);

// Submit the same geometry and animation to the shadow view with the depth
// program. Contact decals are skipped while this is on.
void setDepthPass(bool on);
bool depthPass();

} // namespace ship_mesh
