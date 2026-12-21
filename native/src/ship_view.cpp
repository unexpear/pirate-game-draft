// Sea Trial — 3D scene view (Milestone 0+1). Public domain (Unlicense).
//
// Orchestrates the 3D scene: camera, GPU water surface, and the lit ship
// meshes. Everything now goes through the bgfx shader pipeline (debugdraw is
// gone).
#include "ship_view.h"
#include "voyage.hpp"

#include "ship_model.hpp"
#include "shipyard.hpp"
#include "town.hpp"
#include "port.hpp"
#include "island_terrain.hpp"
#include "water_gpu.h"
#include "island_gpu.h"
#include "sky_gpu.h"
#include "ship_mesh.h"

#include <bgfx/bgfx.h>
#include <bx/math.h>

#include <algorithm>
#include <cmath>

namespace ship_view {

// Shared sky/atmosphere palette (sky gradient + water horizon fog match).
static const float kSkyTop[3]     = { 0.17f, 0.43f, 0.68f }; // clear day-blue zenith
static const float kSkyHorizon[3] = { 0.90f, 0.85f, 0.74f }; // warm pale daylight haze

void init() {
    sky_gpu::init();
    water_gpu::init();
    island_gpu::init();
    ship_mesh::init();
}

void shutdown() {
    ship_mesh::shutdown();
    island_gpu::shutdown();
    water_gpu::shutdown();
    sky_gpu::shutdown();
}

// The normal town is shared with collision and the CPU audit. Debug layouts
// only change on selection, never between shadow and colour passes.
static town::Options s_town;
static std::vector<town::Box> s_debugBoxes;
static town::Envelope s_isoEnvelope{};
static int s_isoView = 0;

static const std::vector<town::Box>& scenery() {
    if (s_town.id < 0 && !s_town.wallDebug && !s_town.auditOnly) return town::scenery();
    if (s_debugBoxes.empty()) s_debugBoxes = town::build(s_town);
    return s_debugBoxes;
}

static void invalidateScenery() {
    s_debugBoxes.clear();
    ship_mesh::invalidateTown();
}

void setWallDebug(bool on) { s_town.wallDebug = on; invalidateScenery(); }
void setAuditOnly(bool on) { s_town.auditOnly = on; invalidateScenery(); }
int isolateCount() { return town::buildingCount(); }
const char* isolateName(int id) { return town::buildingName(id); }
int printBuildings() { return town::printBuildings(); }
bool isolating() { return s_town.id > 0; }

void setIsolate(int id, int view) {
    s_town.id = (id >= 1 && id <= isolateCount()) ? id : -1;
    s_town.flatGround = isolating();
    s_isoView = view;
    invalidateScenery();
    if (isolating()) s_isoEnvelope = town::envelope(scenery());
}

static bool s_charOn = false;
static float s_charX = 0.0f, s_charZ = 0.0f, s_charH = 0.0f, s_charY = 0.0f;
void setDebugCharacter(bool on, float x, float z, float heading, float yOffset) {
    s_charOn = on; s_charX = x; s_charZ = z; s_charH = heading; s_charY = yOffset;
}

// Optional fixed screenshot camera (scene space).
static bool s_freeCam = false;
static bx::Vec3 s_freeEye = { 0, 0, 0 }, s_freeAt = { 0, 0, 0 };
void setFreeCamera(bool enabled, float ex, float ey, float ez, float ax, float ay, float az) {
    s_freeCam = enabled; s_freeEye = { ex, ey, ez }; s_freeAt = { ax, ay, az };
}

// The isolated building's bounding radius and the camera for orbit view `v`.
static void isoCamera(int v, bx::Vec3& eye, bx::Vec3& at) {
    struct { float w, d, h; } b = { s_isoEnvelope.width, s_isoEnvelope.depth, s_isoEnvelope.height };
    const float r = 0.5f * std::sqrt(b.w * b.w + b.d * b.d);
    const float R = std::sqrt(r * r + 0.25f * b.h * b.h);
    const float dist = std::max(14.0f, R * 2.15f);
    at = { 0.0f, b.h * 0.40f, 0.0f };
    switch (v) {
        case 0: eye = { -dist * 0.70f, b.h * 0.45f + dist * 0.22f, -dist * 0.70f }; break; // front-left
        case 1: eye = {  dist * 0.70f, b.h * 0.45f + dist * 0.22f, -dist * 0.70f }; break; // front-right
        case 2: eye = { -dist * 0.70f, b.h * 0.45f + dist * 0.22f,  dist * 0.70f }; break; // back-left
        case 3: eye = {  dist * 0.70f, b.h * 0.45f + dist * 0.22f,  dist * 0.70f }; break; // back-right
        case 4: eye = {  dist * 0.25f, b.h + dist * 0.85f, -dist * 0.55f }; break;          // overhead
        default: eye = { 0.0f, b.h * 0.40f + 1.0f, -dist }; break;                          // straight-on front
    }
}

void shadowFrame(float relX, float relZ, float& cx, float& cz, float& radius, bool& withIsland) {
    if (isolating()) {                      // the isolated building, plus room for its shadow
        cx = 0.0f; cz = 0.0f;
        radius = 0.5f * std::max(s_isoEnvelope.width, s_isoEnvelope.depth) + s_isoEnvelope.height + 6.0f;
        withIsland = true;
        return;
    }
    const float dist = std::sqrt(relX * relX + relZ * relZ);
    if (dist > 230.0f) {                    // open sea: tight map on the ship alone
        cx = 0.0f; cz = 0.0f; radius = 30.0f; withIsland = false;
        return;
    }
    withIsland = true;                      // near land: cover the town (and the ship)
    if (dist <= 60.0f) { cx = relX; cz = relZ; radius = 82.0f; }
    else { cx = relX * 0.5f; cz = relZ * 0.5f; radius = dist * 0.5f + 72.0f; }
}

void render(uint16_t viewId, const sea::Ship& ship, const std::vector<sea::Wave>& waves,
            const sea::FloatPose& pose, float timeSec, float heading,
            float worldX, float worldZ, float windDir, float sailFullness,
            int width, int height, float heelScale,
            float cutWorldX, float cutWorldZ, float cutR, float speed, sea::Orbit camera,
            const sea::DeckWalker* captain, float rudder) {
    // Chase camera behind the ship's heading (ship stays at the origin; the
    // ocean scrolls past via worldX/worldZ).
    const float radius = std::max(24.0f, float(ship.bounds.length) * 1.65f);
    const float dist = radius * camera.zoom;
    const float eyeY = std::max(2.2f, 4.5f + (1.7f + radius * (0.16f + camera.elevation)) * camera.zoom);
    const float fwdX = bx::sin(heading + camera.yaw);
    const float fwdZ = bx::cos(heading + camera.yaw);
    bx::Vec3 eye = s_freeCam ? s_freeEye : bx::Vec3{ -fwdX * dist, eyeY, -fwdZ * dist };
    bx::Vec3 at  = s_freeCam ? s_freeAt  : bx::Vec3{ fwdX * 5.0f, 4.5f, fwdZ * 5.0f };
    float parent[16];
    if (captain) {
        ship_mesh::shipTransform(parent, ship, pose, heading, windDir, sailFullness, timeSec, 0, 0, heelScale);
        const auto& c = *captain;
        auto feet = [&](int i) { return c.x*parent[i] + c.y*parent[i+4] + c.z*parent[i+8] + parent[i+12]; };
        // Follow the deck up the swell, keeping the horizon level.
        const float yaw = heading + c.heading + camera.yaw;
        const float x = std::sin(yaw), z = std::cos(yaw), boom = camera.zoom * 3.65f;
        eye = {feet(0) - x*boom + z*0.74f, feet(1) + 1.62f + boom*(0.34f + camera.elevation),
               feet(2) - z*boom - x*0.74f};
        at = {feet(0) + x*1.4f, feet(1) + 1.4f, feet(2) + z*1.4f};
    }
    if (isolating() && !s_freeCam) isoCamera(s_isoView, eye, at); // orbit the isolated building
    const bx::Vec3 up = { 0.0f, 1.0f, 0.0f };

    float view[16];
    float proj[16];
    bx::mtxLookAt(view, eye, at, up);
    const bgfx::Caps* caps = bgfx::getCaps();
    const float aspect = float(width) / float(height > 0 ? height : 1);
    bx::mtxProj(proj, 60.0f, aspect, 0.1f, 500.0f, caps->homogeneousDepth);
    bgfx::setViewTransform(viewId, view, proj);
    bgfx::setViewRect(viewId, 0, 0, uint16_t(width), uint16_t(height));

    sky_gpu::render(viewId, kSkyTop, kSkyHorizon, timeSec);
    // The hull sits at the scene origin; feed the water shader the heading, hull
    // footprint and speed so it draws a waterline foam ring, bow wave and wake.
    const float shipSpd = speed > 0.0f ? (speed / 7.0f < 1.0f ? speed / 7.0f : 1.0f) : 0.0f;
    // In isolation the sea is cut out everywhere (a huge land-cut radius) — the
    // call still sets the shared fog/camera uniforms the building shaders read.
    const bool iso = isolating();
    water_gpu::render(viewId, waves, timeSec, eye.x, eye.y, eye.z, worldX, worldZ,
                      iso ? 0.0f : cutWorldX, iso ? 0.0f : cutWorldZ, iso ? 1.0e7f : cutR,
                      bx::sin(heading), bx::cos(heading),
                      float(ship.bounds.length) * 0.5f, float(ship.bounds.width) * 0.6f, shipSpd);
    if (!iso) {
        ship_mesh::render(viewId, ship, pose, heading, windDir, sailFullness, timeSec, 0, 0, heelScale,
                          ship_mesh::Colors::Player, !captain, rudder);
        if (captain) ship_mesh::renderCharacter(viewId, captain->x, captain->y, captain->z,
                                               captain->heading, captain->phase, 0, parent);
    }
}

void renderShadow(uint16_t viewId, float relX, float relZ, float halfWid, float halfLen) {
    ship_mesh::renderShadow(viewId, relX, 0.32f, relZ, halfWid, halfLen);
}

void renderTracer(uint16_t viewId, float x, float y, float z, float size,
                  float r, float g, float b) {
    ship_mesh::renderBox(viewId, x, y, z, size, r, g, b);
}

void renderIsland(uint16_t viewId, float relX, float relZ) {
    if (isolating()) {
        relX = -s_isoEnvelope.cx;
        relZ = -s_isoEnvelope.cz;
        if (!ship_mesh::depthPass())
            ship_mesh::renderBoxSized(viewId, 0.0f, -0.5f, 0.0f, 500.0f, 1.0f, 500.0f, 0.62f, 0.60f, 0.54f, 2.0f);
    } else if (!ship_mesh::depthPass()) {
        island_gpu::render(viewId, relX, relZ);
    }

    ship_mesh::renderTown(viewId, scenery(), relX, relZ);
    if (s_charOn) {
        const float floor = isolating() ? 0.0f : std::max(0.0f, island_terrain::heightAt(s_charX, s_charZ));
        ship_mesh::renderCharacter(viewId, relX + s_charX, floor + s_charY, relZ + s_charZ, s_charH, 0.0f);
    }
}

void renderTownScene(uint16_t viewId, const port::Walker& walker,
                     const std::vector<sea::Wave>& waves, float timeSec,
                     int width, int height, sea::Orbit camera) {
    bool drawPlayer = true;
    if (!ship_mesh::depthPass()) {
        const float forwardX = std::sin(walker.heading + camera.yaw);
        const float forwardZ = std::cos(walker.heading + camera.yaw);
        const float distance = 4.6f * camera.zoom;
        // Offset the view over the captain's right shoulder to keep the
        // person they're speaking to visible. Centre it in a tight alley.
        float shoulder = 0.35f * distance;
        float dx = -forwardX * distance + forwardZ * shoulder;
        float dz = -forwardZ * distance - forwardX * shoulder;
        const float dy = (0.27f + camera.elevation) * distance;
        float f = port::cameraTravel(walker, dx, dy, dz);
        if (f < 1) {
            shoulder *= f * f;
            dx = -forwardX * distance + forwardZ * shoulder;
            dz = -forwardZ * distance - forwardX * shoulder;
            f = port::cameraTravel(walker, dx, dy, dz);
        }
        // At a wall there may be no room for the camera behind the captain.
        // Let the player see ahead from eye level until there's room again.
        drawPlayer = f * distance > 0.85f;
        const float eyeY = walker.cameraY + 1.55f;
        const bx::Vec3 eye{walker.x + f * dx, eyeY + f * dy, walker.z + f * dz};
        const bx::Vec3 at{walker.x + 2 * forwardX + forwardZ * shoulder * 0.3f,
                          eyeY + 0.22f, walker.z + 2 * forwardZ - forwardX * shoulder * 0.3f};
        float view[16], proj[16];
        bx::mtxLookAt(view, eye, at, {0, 1, 0});
        bx::mtxProj(proj, 61.0f, float(width) / std::max(1, height), 0.08f, 500.0f,
                    bgfx::getCaps()->homogeneousDepth);
        bgfx::setViewTransform(viewId, view, proj);
        bgfx::setViewRect(viewId, 0, 0, uint16_t(width), uint16_t(height));
        sky_gpu::render(viewId, kSkyTop, kSkyHorizon, timeSec);
        water_gpu::render(viewId, waves, timeSec, eye.x, eye.y, eye.z, 0, 120, 0, 120, 40);
    }
    renderIsland(viewId, 0, 0);
    if (drawPlayer)
        ship_mesh::renderCharacter(viewId, walker.x, walker.y, walker.z, walker.heading, walker.phase);
    for (const auto& person : port::stations()) {
        const float dx = walker.x - person.x, dz = walker.z - person.z;
        const int style = 1 + int(person.stop) % 3;
        const float idle = person.heading + 0.12f * std::sin(timeSec * 1.4f + person.x);
        const float greet = std::clamp((5.0f - std::hypot(dx, dz)) / 2, 0.0f, 1.0f);
        const float heading = idle + greet * std::remainder(std::atan2(dx, dz) - idle, 6.2831853f);
        ship_mesh::renderCharacter(viewId, person.x, person.y, person.z, heading, 0, style);
    }
}

void renderGangplank(uint16_t viewId, const sea::Ship& ship) {
    const auto* floor = shipyard::deck(ship);
    if (!floor) return;
    const shipyard::Gangplank ramp(ship, *floor);
    const float edge = ramp.width * 0.5f - 0.06f;
    // Three continuous walks, with the upper surface on the feet trajectory.
    auto span = [&](float a, float b) {
        const float rise = ramp.height(b) - ramp.height(a);
        const float angle = -std::atan2(rise, b - a);
        const float length = std::hypot(rise, b - a);
        const float x = (a + b) / 2, y = ramp.height(x);
        float m[16];
        bx::mtxSRT(m, length, 0.14f, ramp.width, 0, 0, angle,
                   x - 0.07f * std::sin(angle), y - 0.07f * std::cos(angle), ramp.z);
        ship_mesh::renderBoxTransform(viewId, m, 0.62f, 0.46f, 0.29f);
        for (float offset : {-edge, edge}) {
            bx::mtxSRT(m, length, 0.09f, 0.09f, 0, 0, angle, x, y + 0.86f, ramp.z + offset);
            ship_mesh::renderBoxTransform(viewId, m, 0.29f, 0.17f, 0.1f);
        }
    };
    span(0, ramp.innerX);
    span(ramp.innerX, ramp.outerX);
    span(ramp.outerX, ramp.footX);
    for (float offset : {-edge, edge}) {
        for (float x : {0.0f, ramp.innerX, ramp.outerX, (ramp.outerX + ramp.footX) / 2, ramp.footX}) {
            const float top = ramp.height(x) + 0.9f;
            const float bottom = x >= ramp.outerX ? shipyard::slipTop : ramp.height(x) - 0.1f;
            ship_mesh::renderBoxSized(viewId, x, (top + bottom) / 2, ramp.z + offset,
                                      0.12f, top - bottom, 0.12f, 0.38f, 0.26f, 0.15f);
        }
    }
}

void renderBuildScene(uint16_t viewId, const sea::Ship& ship,
                      const std::vector<sea::Wave>& waves, float timeSec,
                      float orbitAngle, int width, int height,
                      bool walk, float cx, float cy, float cz, float cheading, float walkPhase,
                      float zoom, float elevation, float* vp, bool grid, float panelWidth, float previewSails,
                      const ClothView* cloth, int plankSide, const sea::Piece* detail) {
    // Camera: orbit the stocks to look the hull over, OR (walk mode) a third-person
    // camera following the character on foot in the yard.
    const bx::Vec3 up = { 0.0f, 1.0f, 0.0f };
    bx::Vec3 eye = { 0.0f, 0.0f, 0.0f }, at = { 0.0f, 0.0f, 0.0f };
    if (cloth) {
        auto target=*cloth;
        if (target.jib) {
            const auto cut=ship_mesh::jibCut(ship,target.flat);
            const auto pose=shipyard::onBlocks(ship,shipyard::buildBlockTop);
            target.z=(cut.headZ+cut.tackZ)*.5f;
            target.top=cut.headY+float(pose.heaveY);
            target.height=std::max(.5f,cut.headY-std::min(cut.tackY,cut.clewY));
            target.width=std::max(.5f,cut.tackZ-cut.headZ);
        }
        const float wind=-0.90f;
        const float normal=target.jib ? 1.57079633f : target.flag ? wind+1.57079633f : wind*0.5f;
        const float yaw=normal+(target.flat ? 0 : orbitAngle);
        const bool split=width>=1060 && height>=500;
        const float left=panelWidth>0 ? 452 : 0;
        const float right=split && panelWidth>0 ? 303 : 0;
        const float freeWidth=std::max(160.f,width-left-right);
        panelWidth=left-right;
        // Keep the visible canvas centred between the toolbox and previews.
        const float span=std::max(target.height,target.width*height/freeWidth);
        const float dist=1.13f*span*zoom+(target.flat || target.jib ? 0 : target.flag ? 0.2f : 0.15f*target.width);
        const float extension=target.flag ? ship_mesh::flagWidth/2+ship_mesh::staffRadius : 0;
        at={extension*std::sin(wind),target.top-target.height/2,target.z+extension*std::cos(wind)};
        eye={at.x+std::sin(yaw)*dist,at.y+(target.flat?0:elevation)*dist,at.z+std::cos(yaw)*dist};
    } else if (plankSide) {
        const auto lift=shipyard::onBlocks(ship,shipyard::buildBlockTop).heaveY;
        const float bearing=orbitAngle-2.15f+plankSide*1.4f;
        const float span=detail ? std::max(3.9f,1.9f*float(detail->bounds.z)) : float(ship.bounds.length)*1.47f;
        const float dist=span*zoom;
        at={0,float(lift)-0.37f,0};
        if (detail) at={float(detail->position.x),float(detail->position.y+lift),float(detail->position.z)};
        eye={at.x+std::sin(bearing)*dist,at.y+(elevation+(detail ? .04f : .14f))*dist,at.z+std::cos(bearing)*dist};
    } else if (walk) {
        const float fx = bx::sin(cheading), fz = bx::cos(cheading);
        eye = { cx - fx * 7.0f, cy + 4.2f, cz - fz * 7.0f };
        at  = { cx + fx * 3.0f, cy + 1.4f, cz + fz * 3.0f };
    } else {
        float tallest=0;
        for (const auto& piece : ship.pieces)
            if (piece.type=="mast") tallest=std::max(tallest,float(piece.bounds.y));
        const float orbitRadius = std::max({16.5f, float(ship.bounds.length)*1.26f, 8.5f+tallest*1.12f});
        const float dist = orbitRadius * zoom;
        const float camH = std::max(3.8f, 3.2f + (8.8f + orbitRadius * elevation) * zoom);
        eye = { bx::sin(orbitAngle) * dist, camH, bx::cos(orbitAngle) * dist };
        at = { 0, 4.4f + tallest*0.39f, 0 };
    }
    float view[16], proj[16];
    bx::mtxLookAt(view, eye, at, up);
    const bgfx::Caps* caps = bgfx::getCaps();
    const float aspect = float(width) / float(height > 0 ? height : 1);
    bx::mtxProj(proj, 55.0f, aspect, 0.1f, 600.0f, caps->homogeneousDepth);
    proj[8] += std::min(0.58f, panelWidth / width);
    if (cloth && cloth->flat) {
        proj[8]+=2*cloth->panX/width;
        proj[9]-=2*cloth->panY/height;
    }
    if (vp) bx::mtxMul(vp, view, proj);
    bgfx::setViewTransform(viewId, view, proj);
    bgfx::setViewRect(viewId, 0, 0, uint16_t(width), uint16_t(height));

    if (cloth && cloth->flat) {
        // Draw the real cloth against an empty bench so neither rope nor
        // mast can obstruct the paint surface.
        const auto bp=shipyard::onBlocks(ship,shipyard::buildBlockTop);
        ship_mesh::render(viewId,ship,bp,0,-0.90f,previewSails,timeSec,0,0,0);
        return;
    }
    auto box = [&](float x, float y, float z, float sx, float sy, float sz,
                   float r, float g, float b, float mat = 1.0f) {
        ship_mesh::renderBoxSized(viewId, x, y, z, sx, sy, sz, r, g, b, mat);
    };
    const float FLAT = 0.0f;
    const float dark[3]  = { 0.34f, 0.24f, 0.16f };
    const float wood[3]  = { 0.44f, 0.30f, 0.18f };
    const float timber[3]= { 0.52f, 0.40f, 0.27f };
    const float metal[3] = { 0.40f, 0.37f, 0.33f };

    // Join the build dock to the seaward end of slip A. Moving the berth
    // east keeps it clear of the lighthouse reef and moored ships.
    sky_gpu::render(viewId, kSkyTop, kSkyHorizon, timeSec);
    constexpr auto dock = shipyard::dock;
    using shipyard::shoreX;
    using shipyard::shoreZ;
    // The water cutout fits inside the dock's 23 m half-length.
    water_gpu::render(viewId, waves, timeSec, eye.x, eye.y, eye.z, -shoreX, -shoreZ,
                      dock.x - shoreX, dock.z - shoreZ, 20.0f);
    renderIsland(viewId, shoreX, shoreZ);
    box(dock.x, shipyard::slipTop - 2.4f, dock.z, dock.width, 4.8f, dock.length, 0.56f, 0.43f, 0.28f);
    for (float x : {-23.0f, 23.0f}) {
        // Omit a crane when the orbit or follow camera would look through it.
        const float t = std::abs(eye.x - at.x) > 0.001f
            ? std::clamp((x - at.x) / (eye.x - at.x), 0.0f, 1.0f) : 1.0f;
        const float y = std::lerp(at.y, eye.y, t), z = std::lerp(at.z, eye.z, t);
        if (std::abs(std::lerp(at.x, eye.x, t) - x) < 1.4f && y < 20.5f &&
            (std::abs(z + 2) < 2.0f || (y > 17.5f && std::abs(z - 4) < 12))) continue;
        box(x, 10.0f, -2.0f, 1.8f, 20.0f, 1.8f, metal[0], metal[1], metal[2], FLAT);
        box(x, 19.0f, 4.0f, 1.8f, 1.8f, 22.0f, metal[0], metal[1], metal[2], FLAT);
        if (x < 0) {
            // A spar hoisted on the port crane.
            box(x, 12.5f, 6.0f, 0.12f, 12.0f, 0.12f, dark[0], dark[1], dark[2], FLAT);
            box(x, 6.2f, 6.0f, 0.5f, 0.7f, 0.5f, dark[0], dark[1], dark[2], FLAT);
            box(x, 5.6f, 6.0f, 0.12f, 0.6f, 0.12f, dark[0], dark[1], dark[2], FLAT);
            box(x, 5.2f, 6.0f, 0.45f, 0.45f, 7.0f, wood[0], wood[1], wood[2]);
        }
    }
    box(28.0f, 2.0f, 8.0f, 4.0f, 3.0f, 16.0f, wood[0], wood[1], wood[2]);          // timber stacks
    box(-28.0f, 2.0f, 8.0f, 4.0f, 3.0f, 16.0f, timber[0], timber[1], timber[2]);

    // The building stand: two ground ways, keel blocks along the spine, and a row
    // of shoring posts each side.
    const float len = float(ship.bounds.length);
    const float wid = float(ship.bounds.width);
    if (grid && !walk) {
        const int across = int(std::ceil(wid/2)) + 3, along = int(std::ceil(len/2)) + 3;
        for (int x = -across; x <= across; ++x)
            box(float(x), shipyard::slipTop + 0.013f, 0, x ? 0.022f : 0.07f, 0.012f, 2.0f*along,
                x ? 0.68f : 0.98f, 0.82f, x ? 0.76f : 0.38f, FLAT);
        for (int z = -along; z <= along; ++z)
            box(0, shipyard::slipTop + 0.012f, float(z), 2.0f*across, 0.012f, z%5 ? 0.022f : 0.044f,
                0.68f, 0.82f, 0.76f, FLAT);
    }
    for (float x : {-0.9f, 0.9f})
        box(x, shipyard::slipTop + 0.2f, 0, 0.8f, 0.4f, len * 0.95f, wood[0], wood[1], wood[2]);
    const int nb = 6;
    for (int i = 0; i < nb; ++i) {
        const float z = -len * 0.42f + (len * 0.84f) * i / float(nb - 1);
        box(0.0f, shipyard::buildBlockTop - 1.0f, z, 1.7f, 2.0f, 1.1f, timber[0], timber[1], timber[2]);
    }
    // Shoring cradle: a row of posts each side, tied together by a fore-and-aft
    // scaffold rail and topped by angled shores bearing against the hull, so the
    // berth reads as a ship under construction on the stocks.
    const int np = plankSide ? 0 : 5;
    for (int i = 0; i < np; ++i) {
        const float z = -len * 0.34f + (len * 0.68f) * i / float(np - 1);
        box(-wid * 0.66f, 2.7f, z, 0.45f, 4.6f, 0.45f, wood[0], wood[1], wood[2]);
        box( wid * 0.66f, 2.7f, z, 0.45f, 4.6f, 0.45f, wood[0], wood[1], wood[2]);
        const float beam = shipyard::halfBeam(ship, z);
        if (beam == 0) continue;
        const float run = wid * 0.66f - beam, rise = 1.0f;
        for (float side : {-1.0f, 1.0f}) {
            float m[16];
            bx::mtxSRT(m, std::hypot(run, rise), 0.24f, 0.24f, 0, 0, side * std::atan2(rise, run),
                       side * (beam + run / 2), 3.4f, z);
            ship_mesh::renderBoxTransform(viewId, m, timber[0], timber[1], timber[2]);
        }
    }
    // Fore-and-aft scaffold rails tying the shore posts together.
    if (!plankSide) {
        box(-wid * 0.66f, 4.9f, 0.0f, 0.28f, 0.28f, len * 0.7f, timber[0], timber[1], timber[2]);
        box( wid * 0.66f, 4.9f, 0.0f, 0.28f, 0.28f, len * 0.7f, timber[0], timber[1], timber[2]);
    }

    if (!cloth) renderGangplank(viewId, ship);

    // The hull, keel resting on the blocks (with a contact shadow on the dock).
    const auto bp = shipyard::onBlocks(ship, shipyard::buildBlockTop);
    ship_mesh::render(viewId, ship, bp, 0.0f, -0.90f, previewSails, timeSec, 0, 0, 0);

    if (walk) ship_mesh::renderCharacter(viewId, cx, cy, cz, cheading, walkPhase);
}

} // namespace ship_view
