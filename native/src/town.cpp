// Sea Trial — Cayo Perdido geometry and layout checks. Public domain (Unlicense).
#include "town.hpp"

#include "island_terrain.hpp"
#include "shipyard.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace town {

static const char* const kIsoName[] = {
    "Forge & gunsmith",        //  1
    "King's Bonded Warehouse", //  2
    "Trading post",            //  3
    "Custom house",            //  4
    "Chandlery",               //  5
    "Salt Kraken tavern",      //  6
    "Church of St. Elmo",      //  7
    "Counting house",          //  8
    "Covered market hall",     //  9
    "Drowned Man inn",         // 10
    "The Fence",               // 11
    "Apothecary",              // 12
    "Outfitter & sailmaker",   // 13
    "Bakehouse",               // 14
    "Cooper's shed",           // 15
    "Terrace house A",         // 16
    "Terrace house B",         // 17
    "Terrace house C",         // 18
    "Captain's villa",         // 19
    "Fort San Cristobal",      // 20
    "Governor's residence",    // 21
    "Powder magazine",         // 22
    "Sea battery",             // 23
    "Fisherman's cottage A",   // 24
    "Fisherman's cottage B",   // 25
    "Sail loft",               // 26
    "Ropewalk",                // 27
    "Great ship hall",         // 28
    "Lighthouse",              // 29
};
static const int kIsoCount = int(sizeof(kIsoName) / sizeof(kIsoName[0]));
// Town scenery that isn't a building, gated the same way so it can be measured
// against the buildings too (a palm through a roof is as wrong as two houses
// sharing a wall). Street paving is left out: it is meant to run under things.
enum { kGrpPort = 100, kGrpWalls, kGrpPalms, kGrpYard, kGrpPlaza, kGrpEnd };
static const char* const kGrpName[] = {
    "Port, quay & quay battery", "Retaining walls & stair", "Palms",
    "Shipyard slips & cranes", "Plaza furniture & lamps",
};

int buildingCount() { return kIsoCount; }
const char* buildingName(int id) { return (id >= 1 && id <= kIsoCount) ? kIsoName[id - 1] : "?"; }

const std::vector<Box>& scenery() {
    static const auto boxes = build();
    return boxes;
}

// Match the scale-rotation-translation convention of bx::mtxSRT. Both passes
// and the audit use these same transforms, computed once in island space.
static std::array<float, 16> transform(float x, float y, float z, float w, float h, float d,
                                       float rx, float ry, float rz) {
    const float sx = std::sin(rx), cx = std::cos(rx);
    const float sy = std::sin(ry), cy = std::cos(ry);
    const float sz = std::sin(rz), cz = std::cos(rz);
    return {
        w * cy * cz, w * (cz*sx*sy - cx*sz), w * (cx*cz*sy + sx*sz), 0,
        h * cy * sz, h * (cx*cz + sx*sy*sz), h * (cx*sy*sz - cz*sx), 0,
        -d * sy,     d * cy * sx,            d * cx * cy,            0,
        x, y, z, 1
    };
}

std::vector<Box> build(const Options& options, std::vector<Aabb>* floors) {
    std::vector<Box> boxes;
    auto walkable = [&] { if (floors) floors->push_back(bounds(boxes.back())); };
    const bool town = options.id <= 0;
    auto want = [&](int id) { return town || options.id == id; };
    auto groundH = [&](float x, float z) {
        return options.flatGround ? 0.0f : island_terrain::heightAt(x, z);
    };
    auto box = [&](float x, float y, float z, float w, float h, float d,
                   float r, float g, float b, float mat) {
        boxes.push_back({{w,0,0,0, 0,h,0,0, 0,0,d,0, x,y,z,1}, r,g,b,mat});
    };

    // Composed from lit boxes (matching the ship art). Island local frame: player
    // approaches from -z (the south), so the port + shipyard face that way.
    // Structures sit ON the terrain: lift each by the ground height at its
    // footprint (0 offshore, so piers/slipways stay at the waterline).
    auto B = [&](float cx, float cy, float cz, float sx, float sy, float sz,
                 float r, float g, float b, float mat = 1.0f) {
        const float gh = groundH(cx, cz);
        const float lift = gh > 0.0f ? gh : 0.0f;
        box(cx, cy + lift, cz, sx, sy, sz, r, g, b, mat);
    };
    // Shared-shelf placement: a whole building/structure computes ONE ground lift
    // (curLift, set to the terrain height at its footprint centre) and places every
    // part rigidly on that flat shelf via BL / BLr — so windows, quoins, roofs and
    // walls never drift apart on the slope. The stone plinth hides the shelf's
    // downhill edge. This is how the town terraces the hill instead of floating.
    float curLift = 0.0f;
    auto BL = [&](float cx, float cy, float cz, float sx, float sy, float sz, const float* c, float mat) {
        box(cx, cy + curLift, cz, sx, sy, sz, c[0], c[1], c[2], mat);
    };
    auto BLr = [&](float cx, float cy, float cz, float sx, float sy, float sz,
                   float rx, float ry, float rz, const float* c, float mat) {
        boxes.push_back({transform(cx, cy + curLift, cz, sx, sy, sz, rx, ry, rz), c[0], c[1], c[2], mat});
    };
    // Seat a structure on the HIGHEST terrain in its neighbourhood, so the rising
    // hill never cuts up through the walls (a deep plinth hides the downhill gap).
    auto setShelf = [&](float cx, float cz) {
        float gh = groundH(cx, cz);
        for (int sx = -1; sx <= 1; ++sx) for (int sz = -1; sz <= 1; ++sz)
            gh = std::max(gh, groundH(cx + sx * 7.0f, cz + sz * 7.0f));
        curLift = std::max(0.0f, gh);
    };
    // Seat a structure on the HIGHEST ground under its own footprint (a 5x5 grid
    // over w x d) — exact, where setShelf's fixed 7 m neighbourhood can miss the
    // ends of a long building or overshoot a small one.
    auto seat = [&](float cx, float cz, float w, float d) {
        float gh = 0.0f;
        for (int i = 0; i <= 4; ++i) for (int j = 0; j <= 4; ++j)
            gh = std::max(gh, groundH(cx + w * (i / 4.0f - 0.5f), cz + d * (j / 4.0f - 0.5f)));
        curLift = gh;
    };
    const float MAT_STONE = 2.0f, MAT_FLAT = 0.0f;
    // Palette (the landmass itself is now the coloured terrain heightfield)
    const float wood[3]  = { 0.42f, 0.28f, 0.15f };
    const float timber[3]= { 0.52f, 0.40f, 0.27f };
    const float roof[3]  = { 0.35f, 0.20f, 0.14f };
    const float stone[3] = { 0.58f, 0.55f, 0.50f };
    const float white[3] = { 0.90f, 0.90f, 0.85f };
    const float red[3]   = { 0.70f, 0.16f, 0.13f };
    const float crate[3] = { 0.55f, 0.42f, 0.24f };
    const float metal[3] = { 0.25f, 0.22f, 0.20f };
    const float pileC[3] = { 0.30f, 0.22f, 0.14f };

    // Heights here are relative to mean sea level. Keep the pier decks level
    // and vary only the foot of each pile to match the dredged seabed.
    constexpr float quayTop = 4.2f, quayFace = -45.0f, pierTop = 1.5f;
    auto pier = [&](float x, float end) {
        constexpr float thickness = 0.8f, underside = pierTop - thickness;
        const float length = quayFace - end;
        BL(x, pierTop - thickness / 2, end + length / 2, 4.5f, thickness, length, wood, 1);
        walkable();
        const int spans = int(std::ceil(length / 5.0f));
        for (int i = 0; i <= spans; ++i) {
            const float z = end + 0.6f + (length - 1.2f) * i / spans;
            for (float px : {x - 1.7f, x + 1.7f}) {
                const float bottom = std::min(-1.0f, groundH(px, z) - 0.6f);
                BL(px, (underside + bottom) / 2, z, 0.5f, underside - bottom, 0.5f, pileC, MAT_FLAT);
            }
        }
        // A flight of timber steps down from the quay apron.
        constexpr int steps = 14;
        for (int i = 0; i < steps; ++i) {
            const float h = (quayTop - pierTop) * (steps - i) / steps;
            BL(x, pierTop + h / 2, quayFace - (i + 0.5f) * 0.35f, 3.6f, h, 0.35f, timber, 1);
            walkable();
        }
    };
    auto mooredBoat = [&](float cx, float cz, float len) {
        BL(cx, 0.10f, cz, 2.6f, 1.3f, len, wood, 1);
        BL(cx, 0.10f, cz + len * 0.5f, 1.4f, 1.1f, 1.2f, wood, 1);
        for (int side : {-1, 1})
            BL(cx + side * 1.2f, 0.9f, cz, 0.2f, 0.3f, len, timber, 1);
        BL(cx, 3.25f, cz, 0.2f, 5.0f, 0.2f, pileC, MAT_FLAT);
    };
    // A big MOORED SAILING SHIP alongside the quay — the pirate-port anchor. A
    // weathered plank hull with a raised stern, three masts with furled off-white
    // sails on yards, and a bowsprit; the masts rise above the town rooflines.
    auto mooredShip = [&](float cx, float cz, float len) {
        const float hull[3] = { 0.34f, 0.24f, 0.15f };
        const float deck[3] = { 0.46f, 0.33f, 0.20f };
        const float spar[3] = { 0.38f, 0.28f, 0.17f };
        const float canv[3] = { 0.86f, 0.82f, 0.70f };
        B(cx, 1.4f, cz, 6.0f, 3.6f, len, hull[0], hull[1], hull[2], 1.0f);           // hull
        B(cx, 3.4f, cz, 5.2f, 1.2f, len * 0.94f, deck[0], deck[1], deck[2], 1.0f);   // gunwale/deck
        B(cx, 5.0f, cz + len * 0.42f, 5.6f, 3.4f, len * 0.18f, hull[0], hull[1], hull[2], 1.0f); // raised stern castle
        B(cx, 2.6f, cz - len * 0.5f - 3.0f, 0.5f, 0.5f, 6.0f, spar[0], spar[1], spar[2], MAT_FLAT); // bowsprit
        for (int m = -1; m <= 1; ++m) {
            const float mz = cz + m * len * 0.26f;
            const float mh = 20.0f - float(m + 1) * 1.5f;
            B(cx, mh * 0.5f + 3.0f, mz, 0.55f, mh, 0.55f, spar[0], spar[1], spar[2], MAT_FLAT); // mast
            const float yy = 3.0f + mh * 0.62f;
            B(cx, yy + 0.6f, mz, 7.0f, 0.4f, 0.4f, spar[0], spar[1], spar[2], MAT_FLAT);        // yard
            B(cx, yy, mz + 0.3f, 6.4f, 3.0f, 0.3f, canv[0], canv[1], canv[2], MAT_FLAT);        // furled/set sail
        }
    };

    // --- Port (south shore) ---
    if (want(kGrpPort)) {
        constexpr float footing = -7.0f;
        BL(-6, (quayTop + footing) / 2, -40, 82, quayTop - footing, 10, stone, MAT_STONE);
        walkable();
        pier(-26, -69);
        pier(-2, -73);
        pier(22, -65);
        mooredBoat(-31, -54, 7);
        mooredBoat(-7, -56, 8);
        mooredBoat(-21, -64, 8);
        mooredShip(31, -56.5f, 22);
    } // town (port)
    if (want(29)) {                                                 // [29] LIGHTHOUSE
    const float rockC[3] = { 0.44f, 0.41f, 0.37f };                 // the reef rock it stands on (not a bare post in the sea)
    B(40, -3.5f, -62, 11, 8, 10, rockC[0], rockC[1], rockC[2], MAT_STONE);
    B(40.5f, -1.6f, -61.5f, 7.5f, 5.6f, 7, rockC[0], rockC[1], rockC[2], MAT_STONE);
    B(37.5f, -2.6f, -64.5f, 5, 5, 4, rockC[0], rockC[1], rockC[2], MAT_STONE);
    B(40, 9, -62, 5, 18, 5, white[0], white[1], white[2], MAT_STONE);       // tower
    B(40, 18.25f, -62, 6.4f, 0.5f, 6.4f, 0.26f, 0.20f, 0.15f, MAT_FLAT);     // gallery
    B(40, 19.6f, -62, 3.4f, 2.2f, 3.4f, 1.00f, 0.82f, 0.40f, MAT_FLAT);      // the lantern room, lit
    B(40, 21.2f, -62, 4.8f, 1.0f, 4.8f, red[0], red[1], red[2]);             // cap
    B(40, 22.2f, -62, 0.4f, 1.0f, 0.4f, 0.26f, 0.20f, 0.15f, MAT_FLAT);      // finial
    }

    // --- Pirate town: a row of shops along the waterfront street, a little
    // square behind, fences, market stalls, lamps and signs. Each shop is a
    // distinct form/colour with a hanging sign so it reads as its own trade. ---
    // Each trade gets its OWN wall colour, roof colour and a big projecting
    // signboard, so no two shops read alike from the water.
    // Black Flag / Caribbean colonial port: whitewashed & pastel daub walls,
    // warm terracotta tile roofs, distinguished by signs, awnings and form.
    const float smithyW[3] = { 0.40f, 0.39f, 0.41f };  // grey stone smithy
    const float tailorW[3] = { 0.90f, 0.87f, 0.78f };  // whitewash
    const float tavW[3]    = { 0.80f, 0.42f, 0.34f };  // warm terracotta-red tavern
    const float fenceWall[3]= { 0.30f, 0.26f, 0.22f }; // black-market dark timber
    const float cream[3]   = { 0.88f, 0.83f, 0.70f };  // cream daub
    const float darkW[3]   = { 0.26f, 0.20f, 0.15f };  // doors / trim / brackets
    const float redRoof[3] = { 0.66f, 0.30f, 0.18f };  // terracotta tile (warm)
    const float darkRoof[3]= { 0.34f, 0.22f, 0.15f };  // weathered shingle
    const float slate[3]   = { 0.42f, 0.43f, 0.47f };  // slate (smithy)
    const float plank[3]   = { 0.50f, 0.37f, 0.22f };  // boardwalk planks
    const float shutter[3] = { 0.30f, 0.45f, 0.60f };  // blue colonial shutters
    const float amberC[3]  = { 0.99f, 0.76f, 0.30f };  // lantern amber
    const float glow[3]    = { 1.00f, 0.52f, 0.16f };  // forge glow
    const float smoke[3]   = { 0.82f, 0.82f, 0.84f };  // chimney smoke (pale, so it reads as smoke not stone)
    const float cloth[3]   = { 0.56f, 0.30f, 0.64f };  // dyer's purple
    const float green[3]   = { 0.28f, 0.56f, 0.30f };  // grocer green
    const float barrel[3]  = { 0.46f, 0.32f, 0.18f };  // barrel wood

    auto stall = [&](float cx, float cz, const float* awn) {
        for (int ax = -1; ax <= 1; ax += 2) for (int az = -1; az <= 1; az += 2)
            B(cx + ax * 1.7f, 1.2f, cz + az * 1.3f, 0.18f, 2.4f, 0.18f, darkW[0], darkW[1], darkW[2], MAT_FLAT);
        B(cx, 2.7f, cz, 4.4f, 0.28f, 3.4f, awn[0], awn[1], awn[2], MAT_FLAT);
        B(cx, 1.05f, cz + 1.2f, 3.8f, 0.9f, 0.55f, wood[0], wood[1], wood[2]);
    };
    auto lamp = [&](float cx, float cz) {
        B(cx, 1.9f, cz, 0.18f, 3.8f, 0.18f, darkW[0], darkW[1], darkW[2], MAT_FLAT);
        B(cx, 4.0f, cz, 0.55f, 0.55f, 0.55f, amberC[0], amberC[1], amberC[2], MAT_FLAT);
    };
    auto barrelAt = [&](float cx, float cz) { B(cx, 0.7f, cz, 1.3f, 1.8f, 1.3f, barrel[0], barrel[1], barrel[2]); };

    // ===================== Detailed architecture kit =====================
    // Turns a plain box into believable colonial architecture: stone plinths,
    // corner quoins, framed windows with sills/lintels/shutters, exposed timber
    // framing, belt courses, chimneys and dormers — composed by house().
    const float beam[3]   = { 0.30f, 0.21f, 0.14f };  // dark oak framing timber
    const float glassC[3] = { 0.66f, 0.76f, 0.82f };  // sky-reflecting glass (lifted: the panes sit
                                                      // in a shaded reveal, so they need to read bright)
    const float sillC[3]  = { 0.82f, 0.74f, 0.57f };  // warm sandstone (sills, lintels, steps, plinths)
    const float quoinC[3] = { 0.83f, 0.75f, 0.59f };  // warm corner stone
    // Shutter-colour variety: windowOn uses curShutter when a building sets one,
    // else the default blue — so the town isn't one repeated blue-shutter motif.
    const float shutGreen[3] = { 0.28f, 0.48f, 0.33f };
    const float shutRed[3]   = { 0.60f, 0.27f, 0.23f };
    const float shutDark[3]  = { 0.26f, 0.23f, 0.20f };
    const float shutTeal[3]  = { 0.24f, 0.46f, 0.48f };
    const float* curShutter = nullptr;

    // A 7-SEGMENT DIGIT painted on a wall face with outward normal (nx,0,nz) —
    // used by wall-debug mode to number each wall so an audit can name exactly
    // which wall it is looking at.
    auto digitOn = [&](int v, float cx, float cy, float cz, float nx, float nz, float s, const float* c) {
        const bool face = (nz != 0.0f);
        auto seg = [&](float ax, float ay, float lw, float lh) {
            const float x = face ? cx + ax * s : cx + nx * 0.12f;
            const float z = face ? cz + nz * 0.12f : cz + ax * s;
            BL(x, cy + ay * s, z, face ? lw * s : 0.14f, lh * s, face ? 0.14f : lw * s, c, MAT_FLAT);
        };
        const bool A = (v != 1 && v != 4);
        const bool B = (v != 5 && v != 6);
        const bool C = (v != 2);
        const bool D = (v != 1 && v != 4 && v != 7);
        const bool E = (v == 0 || v == 2 || v == 6 || v == 8);
        const bool F = (v != 1 && v != 2 && v != 3 && v != 7);
        const bool G = (v != 0 && v != 1 && v != 7);
        const float hw = 0.52f, t = 0.18f;
        if (A) seg(0.0f,  1.0f, 1.0f, t);      // top
        if (G) seg(0.0f,  0.0f, 1.0f, t);      // middle
        if (D) seg(0.0f, -1.0f, 1.0f, t);      // bottom
        if (F) seg(-hw,   0.5f, t, 1.0f);      // upper-left
        if (B) seg( hw,   0.5f, t, 1.0f);      // upper-right
        if (E) seg(-hw,  -0.5f, t, 1.0f);      // lower-left
        if (C) seg( hw,  -0.5f, t, 1.0f);      // lower-right
    };

    // All kit helpers place via BL/BLr (the current shelf) so a building is rigid.
    // A framed WINDOW on a wall face with outward normal (nx,0,nz) (one is +/-1).
    auto windowOn = [&](float cx, float cy, float cz, float nx, float nz, float w, float h, bool shut) {
        const bool front = (nz != 0.0f);
        auto place = [&](float along, float up, float out, float ew, float eh, float ed, const float* c) {
            const float x = front ? cx + along : cx + nx * out;
            const float z = front ? cz + nz * out : cz + along;
            BL(x, cy + up, z, front ? ew : ed, eh, front ? ed : ew, c, MAT_FLAT);
        };
        // Depth order matters: the walls are solid boxes, so a pane can't truly be
        // recessed — instead the SURROUND projects furthest and the pane sits back
        // inside it, which reads as a window cut INTO the wall. (Getting this
        // backwards makes every window look stuck on the outside like a sticker.)
        place(0, 0, 0.09f, w + 0.44f, h + 0.44f, 0.26f, beam);       // stone/timber surround (outermost)
        place(0, 0, 0.00f, w, h, 0.12f, glassC);                     // glazing, set back in the reveal
        place(0, 0, 0.04f, 0.10f, h, 0.08f, beam);                   // vertical muntin (just proud of the glass)
        place(0, 0, 0.04f, w, 0.10f, 0.08f, beam);                   // horizontal muntin
        place(0, -h * 0.5f - 0.30f, 0.13f, w + 0.66f, 0.20f, 0.34f, sillC); // sill (modest shelf under the opening)
        place(0,  h * 0.5f + 0.30f, 0.10f, w + 0.60f, 0.18f, 0.26f, sillC); // lintel
        if (shut) {
            const float* sc = curShutter ? curShutter : shutter;      // shutters hinge on the face, flanking the surround
            place(-w * 0.5f - 0.42f, 0, 0.12f, 0.40f, h + 0.1f, 0.13f, sc);
            place( w * 0.5f + 0.42f, 0, 0.12f, 0.40f, h + 0.1f, 0.13f, sc);
        }
    };
    // A framed DOOR on the front face (normal -z), dressed-stone step, optional lantern.
    auto doorOn = [&](float cx, float cz, float w, float h, bool lantern) {
        const float f = cz;
        BL(cx, h * 0.5f, f - 0.02f, w + 0.5f, h + 0.4f, 0.18f, beam, MAT_FLAT); // frame
        BL(cx, h * 0.5f, f - 0.10f, w, h, 0.12f, darkW, MAT_FLAT);              // door
        BL(cx, 0.2f, f - 0.6f, w + 1.1f, 0.4f, 1.3f, sillC, MAT_STONE);         // step
        if (lantern) BL(cx + w * 0.5f + 0.5f, h - 0.3f, f - 0.3f, 0.5f, 0.5f, 0.5f, amberC, MAT_FLAT);
    };
    // A masonry CHIMNEY from baseY to topY, cap, pots, optional smoke plume.
    auto chimneyAt = [&](float cx, float cz, float baseY, float topY, bool smoking) {
        const float h = topY - baseY;
        BL(cx, baseY + h * 0.5f, cz, 1.8f, h, 1.8f, stone, MAT_STONE);   // stack
        BL(cx, topY + 0.2f, cz, 2.3f, 0.5f, 2.3f, darkW, MAT_FLAT);      // cap
        BL(cx - 0.5f, topY + 0.6f, cz - 0.5f, 0.5f, 0.7f, 0.5f, darkW, MAT_FLAT); // pots
        BL(cx + 0.5f, topY + 0.6f, cz + 0.5f, 0.5f, 0.7f, 0.5f, darkW, MAT_FLAT);
        // Smoke: overlapping and pale, rising straight from the pot. (Spaced grey
        // blocks read as detached lumps of chimney floating over the roof.)
        if (smoking) for (int s = 0; s < 3; ++s) {   // puffs that spread as they rise and drift downwind
            const float ps = 1.1f + s * 0.5f;
            BL(cx + s * 0.55f, topY + 1.1f + s * 1.25f, cz + s * 0.3f, ps, 1.1f + s * 0.25f, ps, smoke, MAT_FLAT);
        }
    };
    // Alternating CORNER QUOINS up all four corners.
    auto quoins = [&](float cx, float cz, float w, float d, float topY) {
        for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) {
            const int n = std::max(2, int(topY / 1.3f));
            for (int i = 0; i < n; ++i) {
                // Inset so each stone only steps ~0.1 proud of the two wall faces it
                // wraps — a dressed corner, not blocks hanging off the building.
                const float s = (i % 2 == 0) ? 1.5f : 1.0f;
                const float qx = cx + sx * (w * 0.5f - s * 0.5f + 0.10f);
                const float qz = cz + sz * (d * 0.5f - s * 0.5f + 0.10f);
                BL(qx, 0.7f + i * 1.3f, qz, s, 1.1f, s, quoinC, MAT_STONE);
            }
        }
    };
    // Exposed TIMBER FRAMING on the front face (studs, rails, posts, braces).
    auto timberFrame = [&](float cx, float cz, float d, float w, float sillY, float topY) {
        const float f = cz - d * 0.5f - 0.07f;
        const float h = topY - sillY, midY = (sillY + topY) * 0.5f;
        BL(cx, sillY, f, w, 0.36f, 0.12f, beam, MAT_FLAT);  // sill rail
        BL(cx, midY,  f, w, 0.36f, 0.12f, beam, MAT_FLAT);  // mid rail
        BL(cx, topY,  f, w, 0.40f, 0.12f, beam, MAT_FLAT);  // top plate
        const int ns = std::max(2, int(w / 2.6f));
        for (int i = 0; i <= ns; ++i)
            BL(cx - w * 0.5f + w * i / float(ns), midY, f, 0.30f, h, 0.12f, beam, MAT_FLAT); // studs
        BL(cx - w * 0.5f, midY, f, 0.44f, h, 0.14f, beam, MAT_FLAT); // corner posts
        BL(cx + w * 0.5f, midY, f, 0.44f, h, 0.14f, beam, MAT_FLAT);
        const float bl = std::sqrt(w * w * 0.06f + h * h * 0.16f);
        BLr(cx - w * 0.32f, sillY + h * 0.25f, f, bl, 0.28f, 0.12f, 0, 0,  0.7f, beam, MAT_FLAT); // braces
        BLr(cx + w * 0.32f, sillY + h * 0.25f, f, bl, 0.28f, 0.12f, 0, 0, -0.7f, beam, MAT_FLAT);
    };
    // A roof DORMER poking from the front slope: a little gabled box + window.
    auto dormer = [&](float cx, float cz, float baseY, float w, const float* wall) {
        BL(cx, baseY + 1.1f, cz, w, 2.2f, 1.6f, wall, 1.0f);
        const float hw = w * 0.5f + 0.3f, ris = 1.2f;
        const float sl = std::sqrt(hw * hw + ris * ris), ang = std::atan2(ris, hw);
        BLr(cx - hw * 0.5f, baseY + 2.2f + ris * 0.5f, cz, sl, 0.34f, 1.9f, 0, 0, -ang, darkRoof, MAT_FLAT);
        BLr(cx + hw * 0.5f, baseY + 2.2f + ris * 0.5f, cz, sl, 0.34f, 1.9f, 0, 0,  ang, darkRoof, MAT_FLAT);
        windowOn(cx, baseY + 1.2f, cz - 0.85f, 0, -1, 1.0f, 1.1f, false);
    };

    // A pitched GABLE roof on the current shelf, with a
    // ridge cap + tapered gable-end fill; used by house() so the roof rides the
    // same shelf as the walls (no per-box terrain drift).
    auto gable = [&](float cx, float cz, float w, float d, float wallTopY, float rise, const float* rc, const float* wc, float wmat) {
        const float halfW = w * 0.5f + 0.05f, depth = d + 0.1f;   // roof stays WITHIN the footprint (no splay into neighbours)
        const float slope = std::sqrt(halfW * halfW + rise * rise), ang = std::atan2(rise, halfW);
        const float py = wallTopY + rise * 0.5f, pl = slope * 1.02f;
        BLr(cx - halfW * 0.5f, py, cz, pl, 0.42f, depth, 0, 0, -ang, rc, MAT_FLAT); // /\ peak (was inverted)
        BLr(cx + halfW * 0.5f, py, cz, pl, 0.42f, depth, 0, 0,  ang, rc, MAT_FLAT);
        const float ridge[3] = { rc[0] * 0.68f, rc[1] * 0.68f, rc[2] * 0.68f };
        BLr(cx, wallTopY + rise + 0.06f, cz, 0.9f, 0.42f, depth, 0, 0, 0, ridge, MAT_FLAT);
        BL(cx, wallTopY + 0.2f, cz, w + 0.15f, 0.5f, d + 0.15f, ridge, MAT_FLAT); // eave fascia (thickness, tight)
        // GABLE-END WALL: fill the triangle under each roof slope. The step widths
        // follow the actual roof line (half-width shrinks to nothing at the ridge)
        // and use enough steps that no sky shows through — getting this wrong left
        // open gaps you could see straight through the building.
        for (int e = -1; e <= 1; e += 2) {
            const float ez = cz + e * (d * 0.5f - 0.2f);
            const int N = 16;
            for (int s = 0; s < N; ++s) {
                const float tTop = float(s + 1) / float(N);         // width at the step's TOP edge,
                const float fw = 2.0f * halfW * (1.0f - tTop);      // so it never pokes out past the roof
                if (fw < 0.25f) continue;
                const float yb = wallTopY + rise * (float(s) / float(N));
                BLr(cx, yb + rise / (2.0f * N), ez, fw, rise / N * 1.35f, 0.45f, 0, 0, 0, wc, wmat);
            }
            // Bargeboards: trim laid along each gable slope, capping the stepped
            // edge so no sliver of sky shows between the fill and the roof.
            const float bez = cz + e * (d * 0.5f + 0.02f);
            BLr(cx - halfW * 0.5f, wallTopY + rise * 0.5f, bez, slope * 1.04f, 0.62f, 0.42f, 0, 0, -ang, ridge, MAT_FLAT);
            BLr(cx + halfW * 0.5f, wallTopY + rise * 0.5f, bez, slope * 1.04f, 0.62f, 0.42f, 0, 0,  ang, ridge, MAT_FLAT);
        }
    };

    // ===== house(): a composable, detailed colonial building on a flat shelf. =====
    // style 0 = whitewash daub + quoins, 1 = timber-framed upper storey, 2 = stone.
    auto house = [&](float cx, float cz, float w, float d, int stories, float storyH,
                     const float* wall, const float* rf, float wmat, int style,
                     int cols, const float* sign, bool chim, bool dorm, const float* shutC = nullptr) {
        // Seat the building on the HIGHEST terrain under its footprint, so the
        // rising hill can never cut up through a wall (which buried walls while
        // their windows and trim still poked out of the grass). The gap that
        // leaves on the downhill side is filled by a deep stone FOUNDATION that
        // reaches well below grade — reading as the terraced stone base a real
        // hillside town is built on, not a building perched on stilts.
        const float front = cz - d * 0.5f;
        float gh = 0.0f;
        for (int sx = -1; sx <= 1; ++sx)
            for (int sz = -1; sz <= 1; ++sz)
                gh = std::max(gh, groundH(cx + sx * w * 0.5f, cz + sz * d * 0.5f));
        curLift = std::max(0.0f, gh);
        curShutter = shutC;
        const float topY = stories * storyH;
        BL(cx, -6.5f, cz, w + 1.0f, 14.0f, d + 1.0f, sillC, MAT_STONE); // deep stone foundation to grade
        // FOUR SEPARATE WALL PANELS (1 front / 2 right / 3 back / 4 left) rather
        // than one solid block, so each wall can be inspected — and tinted and
        // numbered in wall-debug mode. Front/back span the full width and the
        // sides span the full depth, so the panels overlap at every corner and
        // cannot leave a seam. Sunk deep so the rear grips the rising slope.
        {
            const float H = topY + 8.0f, wy = (topY - 8.0f) * 0.5f, tw = 0.9f;
            const float* w1 = wall; const float* w2 = wall;
            const float* w3 = wall; const float* w4 = wall;
            float m1 = wmat, m2 = wmat, m3 = wmat, m4 = wmat;
            const float dbg1[3] = { 0.85f, 0.20f, 0.18f }; // 1 front  red
            const float dbg2[3] = { 0.20f, 0.52f, 0.88f }; // 2 right  blue
            const float dbg3[3] = { 0.95f, 0.78f, 0.15f }; // 3 back   yellow
            const float dbg4[3] = { 0.24f, 0.70f, 0.32f }; // 4 left   green
            if (options.wallDebug) { w1 = dbg1; w2 = dbg2; w3 = dbg3; w4 = dbg4;
                               m1 = m2 = m3 = m4 = MAT_FLAT; }
            BL(cx, wy, cz - d * 0.5f + tw * 0.5f, w,  H, tw, w1, m1); // 1 front  (-z)
            BL(cx + w * 0.5f - tw * 0.5f, wy, cz, tw, H, d,  w2, m2); // 2 right  (+x)
            BL(cx, wy, cz + d * 0.5f - tw * 0.5f, w,  H, tw, w3, m3); // 3 back   (+z)
            BL(cx - w * 0.5f + tw * 0.5f, wy, cz, tw, H, d,  w4, m4); // 4 left   (-x)
            BL(cx, 0.25f, cz, w - 1.4f, 0.6f, d - 1.4f, sillC, MAT_STONE); // floor to stand on inside
            if (options.wallDebug) {   // wall numbers, floated clear of the wall so they stay legible
                const float lbl[3] = { 0.99f, 0.99f, 0.99f };
                const float ly = storyH * 1.15f, g = 1.9f, o = 3.0f;
                digitOn(1, cx, ly, cz - d * 0.5f - o,  0, -1, g, lbl);
                digitOn(2, cx + w * 0.5f + o, ly, cz,  1,  0, g, lbl);
                digitOn(3, cx, ly, cz + d * 0.5f + o,  0,  1, g, lbl);
                digitOn(4, cx - w * 0.5f - o, ly, cz, -1,  0, g, lbl);
            }
        }
        for (int s = 1; s < stories; ++s)                               // belt courses
            BL(cx, s * storyH, cz, w + 0.3f, 0.5f, d + 0.3f, sillC, MAT_STONE);
        if (style == 0) quoins(cx, cz, w, d, topY);
        if (style == 1 && stories >= 2) timberFrame(cx, cz, d, w * 0.98f, storyH + 0.4f, topY - 0.3f);
        for (int s = 0; s < stories; ++s) {
            const float wy = s * storyH + storyH * 0.56f;
            for (int c = 0; c < cols; ++c) {
                const float wx = cx + (cols > 1 ? (-w * 0.5f + w * (c + 0.5f) / cols) : 0.0f);
                if (s == 0 && cols % 2 == 1 && c == cols / 2) continue; // leave centre-ground for the door
                windowOn(wx, wy, front - 0.02f, 0, -1, 1.5f, 1.7f, true);
            }
            windowOn(cx + w * 0.5f + 0.02f, wy, cz, 1, 0, 1.3f, 1.6f, false); // east side
            windowOn(cx - w * 0.5f - 0.02f, wy, cz,-1, 0, 1.3f, 1.6f, false); // west side
        }
        doorOn(cx, front - 0.02f, 1.8f, 3.0f, sign != nullptr);
        const float rise = std::min(3.6f, std::max(2.3f, w * 0.22f));
        gable(cx, cz, w, d, topY, rise, rf, wall, wmat);
        if (dorm) { dormer(cx - w * 0.24f, front + 0.5f, topY, 2.2f, wall); dormer(cx + w * 0.24f, front + 0.5f, topY, 2.2f, wall); }
        if (chim) chimneyAt(cx + w * 0.32f, cz + d * 0.18f, topY - 1.0f, topY + 4.0f, false);
        if (sign) {
            const float bx2 = cx - w * 0.34f, sy = storyH * 0.85f;
            BL(bx2, sy + 0.9f, front - 0.6f, 0.22f, 0.22f, 1.3f, beam, MAT_FLAT);   // iron bracket
            BL(bx2, sy, front - 1.15f, 3.0f, 2.0f, 0.24f, sign, MAT_FLAT);          // big painted signboard over the door
            const float glyphC[3] = { 0.96f, 0.92f, 0.83f };
            BL(bx2, sy, front - 1.28f, 1.5f, 1.4f, 0.1f, glyphC, MAT_FLAT);         // trade glyph
        }
    };

    // ---- extra palette + kit for the upscaled port ----
    const float ochre[3]  = { 0.86f, 0.72f, 0.48f };   // pale ochre daub
    const float brickW[3] = { 0.76f, 0.46f, 0.37f };   // brick-red daub
    const float tealW[3]  = { 0.55f, 0.71f, 0.71f };   // colonial teal
    const float lemonW[3] = { 0.88f, 0.81f, 0.54f };   // pale lemon
    const float seagrn[3] = { 0.70f, 0.80f, 0.73f };   // pale sea-green daub
    const float thatch[3] = { 0.60f, 0.50f, 0.33f };   // palm thatch
    const float tarred[3] = { 0.31f, 0.28f, 0.25f };   // tarred industry timber
    const float ironC[3]  = { 0.20f, 0.20f, 0.22f };   // black iron (cannon)
    const float flagC[3]  = { 0.12f, 0.12f, 0.14f };   // the black colours
    const float cobble[3] = { 0.60f, 0.54f, 0.44f };   // warm cobbled/dirt street (less grey)
    const float wallStone[3] = { 0.56f, 0.54f, 0.50f };// fort/curtain stone

    // Capstoned retaining wall, TILED along its length so each segment sits on its
    // own patch of ground. (As one long box it hung in mid-air wherever the slope
    // fell away — a stone slab cantilevered into open sky.)
    // A terrace RETAINING WALL along z, tiled every ~6 m. Each tile's top is the
    // level of the terrace it holds up (the highest ground in the 5 m behind it)
    // and its face runs 8 m down past the street in front — so it reads as the
    // edge of a real terrace, never a free-standing slab across a facade.
    auto retWall = [&](float x0, float x1, float z) {
        const int n = std::max(1, int((x1 - x0) / 6.0f));
        const float tw = (x1 - x0) / float(n);
        for (int i = 0; i < n; ++i) {
            const float tx = x0 + tw * (float(i) + 0.5f);
            float top = 0.0f;
            for (int a = -1; a <= 1; ++a) for (int b = 0; b <= 5; ++b)
                top = std::max(top, groundH(tx + a * tw * 0.5f, z + float(b)));
            const float h = top + 8.0f - std::max(0.0f, groundH(tx, z - 1.5f));
            box(tx, top - h * 0.5f, z,
                tw + 0.3f, h, 1.7f, wallStone[0], wallStone[1], wallStone[2], MAT_STONE);
            box(tx, top + 0.25f, z,
                tw + 0.5f, 0.5f, 2.2f, sillC[0], sillC[1], sillC[2], MAT_STONE);
        }
    };
    // Even risers between landings keep the route continuous across the
    // varying levels of the street tiles and retaining walls.
    auto stairUp = [&](float z0, float y0, float z1, float y1) {
        const int n = std::max(1, int(std::ceil((y1 - y0) / 0.22f)));
        const float sd = (z1 - z0) / n;
        for (int i = 0; i < n; ++i) {
            const float z = z0 + sd * (i + 0.5f);
            const float top = std::lerp(y0, y1, float(i + 1) / n);
            const float bottom = z1 <= -35 ? quayTop : top - 5.0f;
            box(-3.9f, (top + bottom) / 2, z, 3.3f, top - bottom, sd + 0.01f,
                cobble[0], cobble[1], cobble[2], MAT_STONE);
            walkable();
        }
    };
    auto cannon = [&](float cx, float cz, float dir) {                       // cannon on a carriage (uses curLift)
        BL(cx, 1.2f, cz, 1.4f, 1.1f, 1.6f, ironC, MAT_FLAT);
        BL(cx - 0.75f, 0.65f, cz, 0.26f, 1.3f, 1.3f, wood, MAT_FLAT);
        BL(cx + 0.75f, 0.65f, cz, 0.26f, 1.3f, 1.3f, wood, MAT_FLAT);
        BL(cx, 1.9f, cz + dir * 1.2f, 0.66f, 0.66f, 3.2f, ironC, MAT_FLAT);   // barrel over the water
    };
    auto shotPile = [&](float cx, float cz) {                                // pyramid of shot (uses curLift)
        BL(cx, 0.35f, cz, 1.6f, 0.5f, 1.6f, ironC, MAT_FLAT);
        BL(cx, 0.85f, cz, 1.0f, 0.5f, 1.0f, ironC, MAT_FLAT);
        BL(cx, 1.3f, cz, 0.5f, 0.5f, 0.5f, ironC, MAT_FLAT);
    };
    auto flagstaff = [&](float cx, float cz, float h, const float* fc, bool onQuay = false) {
        if (!onQuay) setShelf(cx, cz);
        BL(cx, h * 0.5f, cz, 0.28f, h, 0.28f, darkW, MAT_FLAT);
        BL(cx + 1.4f, h - 1.7f, cz, 2.6f, 1.7f, 0.1f, fc, MAT_FLAT);
    };
    auto verandah = [&](float cx, float front, float w, float storyH, int tiers) { // colonial gallery
        for (int t = 0; t < tiers; ++t) { const float y = storyH * (t + 1);
            BL(cx, y - 0.25f, front - 1.4f, w, 0.35f, 2.8f, plank, 1.0f);
            BL(cx, y + 0.9f, front - 2.7f, w, 1.2f, 0.16f, darkW, MAT_FLAT);
            const int np = std::max(3, int(w / 3.2f));
            for (int i = 0; i <= np; ++i) BL(cx - w * 0.5f + w * i / np, y + 1.1f, front - 2.7f, 0.28f, 2.3f, 0.28f, plank, MAT_FLAT); }
        // Gallery POSTS from the ground up to the eave: the decks stand on them
        // (without posts the galleries hung off the facade in mid-air). They run
        // well below the shelf so they meet the street even where it falls away.
        const int np = std::max(3, int(w / 3.2f)), top = int(tiers);
        for (int i = 0; i <= np; ++i)
            BL(cx - w * 0.5f + w * i / np, (storyH * top + 1.1f - 6.0f) * 0.5f, front - 2.7f, 0.36f, storyH * top + 1.1f + 6.0f, 0.36f, beam, MAT_FLAT);
        BL(cx, storyH * tiers + 1.1f, front - 1.2f, w + 0.4f, 0.3f, 2.2f, darkRoof, MAT_FLAT); // shade eave (tight)
    };
    auto arcade = [&](float cx, float front, float w, float y, int n) {     // ground colonnade (loggia)
        for (int i = 0; i <= n; ++i) BL(cx - w * 0.5f + w * i / n, y * 0.5f, front, 0.9f, y, 1.0f, stone, MAT_STONE);
        BL(cx, y, front, w + 0.6f, 0.8f, 1.3f, sillC, MAT_STONE);
    };
    auto wellAt = [&](float cx, float cz) {
        setShelf(cx, cz);
        BL(cx, 1.1f, cz, 3.0f, 2.4f, 3.0f, stone, MAT_STONE);
        BL(cx - 1.2f, 3.7f, cz, 0.3f, 3.2f, 0.3f, wood, MAT_FLAT);
        BL(cx + 1.2f, 3.7f, cz, 0.3f, 3.2f, 0.3f, wood, MAT_FLAT);
        BL(cx, 5.1f, cz, 4.0f, 0.4f, 2.0f, redRoof, MAT_FLAT);
    };
    auto marketCross = [&](float cx, float cz) {
        setShelf(cx, cz);
        BL(cx, 0.6f, cz, 3.4f, 1.2f, 3.4f, sillC, MAT_STONE);
        BL(cx, 1.7f, cz, 2.2f, 1.0f, 2.2f, sillC, MAT_STONE);
        BL(cx, 4.2f, cz, 0.5f, 5.0f, 0.5f, stone, MAT_STONE);
        BL(cx, 6.8f, cz, 1.8f, 0.5f, 0.5f, stone, MAT_STONE);
    };
    // Ground props (small, sit on the terrain via per-box lift B).
    // (Each sits ~0.2 m INTO the ground so a slope can't lift an edge off it.)
    auto crateAt = [&](float cx, float cz, float s) { B(cx, s * 0.5f - 0.2f, cz, s, s, s, crate[0], crate[1], crate[2], 1.0f); };
    auto ropeCoil = [&](float cx, float cz) { B(cx, 0.2f, cz, 1.6f, 0.8f, 1.6f, wood[0], wood[1], wood[2], MAT_FLAT); B(cx, 0.8f, cz, 1.1f, 0.5f, 1.1f, wood[0], wood[1], wood[2], MAT_FLAT); };
    auto tarBarrel = [&](float cx, float cz) { B(cx, 0.7f, cz, 1.3f, 1.8f, 1.3f, tarred[0], tarred[1], tarred[2], 1.0f); };
    auto dryRack = [&](float cx, float cz, float w) {
        B(cx - w * 0.5f, 1.4f, cz, 0.2f, 2.8f, 0.2f, wood[0], wood[1], wood[2], MAT_FLAT);
        B(cx + w * 0.5f, 1.4f, cz, 0.2f, 2.8f, 0.2f, wood[0], wood[1], wood[2], MAT_FLAT);
        B(cx, 2.6f, cz, w, 0.15f, 0.15f, wood[0], wood[1], wood[2], MAT_FLAT);
        for (int i = -1; i <= 1; ++i) B(cx + i * w * 0.3f, 1.9f, cz, 0.5f, 1.0f, 0.1f, 0.72f, 0.72f, 0.66f, MAT_FLAT);
    };
    // FORT San Cristóbal: keep + angled bastions + crenellated curtain + guns + flag.
    auto fort = [&](float cx, float cz) {
        const float R = 14.0f, wt = 9.0f;
        seat(cx, cz, 2 * R + 8, 2 * R + 8);     // the WHOLE fort, bastions included: the summit must not poke through the courtyard
        BL(cx, -8.0f, cz, 2 * R + 4, 18.0f, 2 * R + 4, wallStone, MAT_STONE); // platform, deep enough to reach grade all round
        auto curtain = [&](float mx, float mz, float lx, float lz) {
            BL(mx, wt * 0.5f, mz, lx, wt, lz, wallStone, MAT_STONE);
            const bool ax = lx > lz; const int n = int((ax ? lx : lz) / 2.6f);
            for (int i = 0; i <= n; i += 2) { const float t = -0.5f + i / float(n);
                BL(mx + (ax ? t * lx : 0.0f), wt + 0.9f, mz + (ax ? 0.0f : t * lz), ax ? 1.4f : lx + 0.2f, 1.5f, ax ? lz + 0.2f : 1.4f, wallStone, MAT_STONE); } // merlon: across the wall, whichever way it runs
        };
        curtain(cx, cz - R, 2 * R, 2.2f); curtain(cx, cz + R, 2 * R, 2.2f);
        curtain(cx - R, cz, 2.2f, 2 * R); curtain(cx + R, cz, 2.2f, 2 * R);
        for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2)
            BLr(cx + sx * R, -5.0f, cz + sz * R, 6.0f, wt + 21.0f, 6.0f, 0, 0.785f, 0, wallStone, MAT_STONE); // diamond bastions, footed far below grade (the summit falls away north)
        BL(cx, 9.0f, cz + 2, 13, 20, 12, wallStone, MAT_STONE);            // keep
        BL(cx, 19.6f, cz + 2, 14, 1.6f, 13, darkRoof, MAT_FLAT);
        for (int i = -2; i <= 2; ++i) cannon(cx + i * 4.5f, cz - R + 1.6f, -1); // seaward guns
        BL(cx, 4.0f, cz + R, 3.2f, 8.0f, 2.6f, darkW, MAT_FLAT);           // landward gate
        BL(cx, 23.4f, cz + 2, 0.28f, 6.0f, 0.28f, darkW, MAT_FLAT);        // flagpole on the keep roof
        BL(cx + 1.4f, 25.5f, cz + 2, 2.6f, 1.7f, 0.1f, flagC, MAT_FLAT);   // the colours
    };
    // SEA BASTION water battery on the west headland.
    auto battery = [&](float cx, float cz) {
        setShelf(cx, cz);
        BL(cx, -4.0f, cz, 20, 14.0f, 14, wallStone, MAT_STONE);           // gun platform, carried down to grade
        for (int i = -4; i <= 4; i += 2) BL(cx + i * 2.2f, 4.2f, cz - 6.5f, 2.0f, 2.4f, 1.6f, wallStone, MAT_STONE); // merlons
        for (int i = -2; i <= 2; ++i) { cannon(cx + i * 4.4f, cz - 5.0f, -1); shotPile(cx + i * 4.4f, cz - 2.0f); }
        flagstaff(cx - 8, cz + 3, 16, redRoof);
    };

    // ===================== CAYO PERDIDO — the port town =====================
    // A tiered Caribbean free-port climbing the south hill: working quay -> Harbour
    // Street -> Grand Stair spine -> plaza -> church -> hilltop fort, defended from
    // the west point. Every building fronts a street; the skyline stacks three
    // landmarks (customs tower LOW, church MID, fort HIGH) on the central sightline.
    auto spire = [&](float cx, float cz, float w, float baseY, float rise, const float* rc) {
        const float half = w * 0.5f + 0.3f, sl = std::sqrt(half * half + rise * rise), ang = std::atan2(rise, half);
        const float py = baseY + rise * 0.5f - 0.45f; // overlap the tower top (a gap left the roof hovering)
        BLr(cx - half * 0.5f, py, cz, sl, 0.4f, w + 0.6f, 0, 0, -ang, rc, MAT_FLAT); // 4 panels to an apex (was inverted funnel)
        BLr(cx + half * 0.5f, py, cz, sl, 0.4f, w + 0.6f, 0, 0,  ang, rc, MAT_FLAT);
        BLr(cx, py, cz - half * 0.5f, w + 0.6f, 0.4f, sl,  ang, 0, 0, rc, MAT_FLAT);
        BLr(cx, py, cz + half * 0.5f, w + 0.6f, 0.4f, sl, -ang, 0, 0, rc, MAT_FLAT);
    };

    // AUDIT MODE: render one isolated building on open ground (nothing else in the
    // way), so every wall can be inspected head-on along its whole length.
    if (options.auditOnly) {
        house(0, 0, 14, 12, 2, 4.0f, cream, redRoof, 1.0f, 0, 3, nullptr, false, false);
        return boxes;
    }

    // ---- GROUND: paved terraces so the town steps up the hill on stone, not bare
    // grass. Cobble bands run wide along the contours (narrow in z) so each rides
    // its shelf flat; retaining walls hold the terrace edges; the Grand Stair spine
    // and Harbour Street tie it together. ----
    // Cobble stays well INLAND (narrower than the buildings' span) so no flat slab
    // overhangs the coast — the sloped dirt-toned terrain shows between/around the
    // buildings, so the town sits on the island's landform, not a floating tray.
    // Paving is TILED and each tile rides its own patch of ground. As single long
    // boxes these streets were lifted by the terrain height at one point, so where
    // the land rose they drove a horizontal slab of pavement straight THROUGH the
    // buildings' facades. Tiled, the paving hugs the hill instead.
    auto pavedStrip = [&](float x0, float x1, float z0, float z1) {
        const int nx = std::max(1, int((x1 - x0) / 6.0f));
        const int nz = std::max(1, int((z1 - z0) / 6.0f));
        const float tw = (x1 - x0) / float(nx), td = (z1 - z0) / float(nz);
        for (int i = 0; i < nx; ++i) for (int j = 0; j < nz; ++j) {
            const float tx = x0 + tw * (float(i) + 0.5f), tz = z0 + td * (float(j) + 0.5f);
            const float g = std::max(0.0f, groundH(tx, tz));
            box(tx, g - 0.85f, tz,
                tw + 0.3f, 2.0f, td + 0.3f, cobble[0], cobble[1], cobble[2], MAT_STONE);
            walkable();
        }
    };
    // TOWN PLAN (measured with --list-buildings, which prints the hill and every
    // footprint on a 4 m grid and fails on any overlap or floating part):
    //   A  harbourfront row  z -33..-18  forge .. tavern, fronts on Harbour Street
    //   B  plaza terrace     z -15..-1   counting house | open square | market hall
    //                                    | Grand Stair | church | Rum Row
    //   C  trades terrace    z   1..11   west-point fishermen .. bakehouse
    //   D  residential       z  13..26   terrace row + captain's villa
    //   E  summit            z  27..64   governor's residence, magazine, the fort
    //   east shore: great ship hall over the slipways, sail loft beside it.
    // The Grand Stair (x -6..2) climbs straight up the middle; every retaining wall
    // stops either side of it, in front of the row it holds up.
    if (town) {                            // street paving (runs under things; not clash-measured)
    pavedStrip(-42, 34, -33.5f, -26.5f);   // Harbour Street
    pavedStrip(-40, 32, -28.5f, -17.5f);   // waterfront apron
    pavedStrip(-6, -2, -29, -16);          // Grand Stair base run (lane between trading post and custom house)
    pavedStrip(-44, 20, -15.5f, -1.5f);    // plaza deck
    pavedStrip(-34, 20, 1.5f, 11);         // trades terrace
    pavedStrip(-34, 24, 13, 20);           // residential terrace
    }
    if (want(kGrpWalls)) {
    // The narrow lane between the trading post and customs joins the quay,
    // market and upper terrace. The market landing spans the gap to its floor.
    stairUp(-41, quayTop, -35, 7.05f);
    stairUp(-35, 7.05f, -33.6f, 7.7f);
    stairUp(-33.6f, 7.7f, -28.7f, 10.1f);
    stairUp(-28.7f, 10.1f, -15.6f, 14.25f);
    stairUp(-15.6f, 14.25f, -8.2f, 18.1f);
    box(-4.625f, 15.6f, -7, 4.75f, 5, 2.4f, cobble[0], cobble[1], cobble[2], MAT_STONE);
    walkable();
    stairUp(-5.8f, 18.1f, 1.4f, 23.0f);
    stairUp(1.4f, 23.0f, 8.5f, 24.5f);
    retWall(-44, -6.5f, -16.5f); retWall(-0.5f, 20, -16.5f);  // plaza retaining wall
    retWall(-34, -6.5f, -0.1f);  retWall(-0.5f, 20, -0.1f);   // terrace wall 1 (trades)
    retWall(-34, -6.5f, 11.3f);  retWall(-0.5f, 24, 11.3f);   // terrace wall 2 (residential)
    }
    if (want(kGrpPlaza)) { lamp(-34, -34.5f); lamp(-17, -34.5f); lamp(-7, -34.5f); lamp(22, -34.5f); lamp(-18.5f, -9); }

    if (want(kGrpPort)) {

        // All of the waterfront battery and cargo share the same apron.
        // Leave clear lanes to each of the three flights of steps.
        curLift = quayTop;
        for (float x : {-40, -33, -19, -11, 5, 13, 29}) {
            cannon(x, -42.5f, -1);
            BL(x + 2.5f, 1.2f, -44, 2.6f, 2.4f, 1.5f, wallStone, MAT_STONE);
            BL(x + 2.5f, 0.25f, -41, 1.6f, 0.5f, 1.6f, ironC, MAT_FLAT);
            BL(x + 2.5f, 0.75f, -41, 1, 0.5f, 1, ironC, MAT_FLAT);
        }
        flagstaff(-30, -39, 14, flagC, true);
        for (float x : {-22, 26}) {
            BL(x, 1.1f, -38, 1.8f, 2.2f, 1.8f, darkW, MAT_FLAT);
            BL(x, 2.45f, -38, 2.4f, 0.5f, 2.4f, darkW, MAT_FLAT);
        }
        for (float x : {-14, -11, -8, 6, 14, 17})
            BL(x, 1, -38, 2.4f, 2, 2.4f, crate, 1);

        // Lanterns and signal flags mark the main pier from sea and from town.
        for (float x : {-4.9f, 0.9f}) {
            BL(x, 2.1f, -44.7f, 0.22f, 4.2f, 0.22f, beam, 1);
            BL(x, 0.38f, -44.7f, 0.44f, 0.76f, 0.44f, stone, MAT_STONE);
            BL(x, 4.39f, -44.7f, 0.40f, 0.58f, 0.40f, amberC, MAT_FLAT);
            for (float y : {4.10f, 4.70f})
                BL(x, y, -44.7f, 0.56f, 0.11f, 0.56f, ironC, MAT_FLAT);
        }
        BL(-2, 3.95f, -44.7f, 5.8f, 0.065f, 0.065f, darkW, MAT_FLAT);
        for (int i = -3; i <= 3; ++i) {
            const auto color = i == 0 ? amberC : i % 2 ? shutTeal : redRoof;
            for (int row = 0; row < 4; ++row)
                BL(-2 + i * 0.76f, 3.85f - row * 0.2f, -44.7f,
                   0.62f - row * 0.15f, 0.20f, 0.05f, color, MAT_FLAT);
        }

        // Quayside workbench with a model sloop beside the shipwright.
        for (float x : {19.0f, 21.0f}) BL(x, 0.46f, -36, 0.2f, 0.92f, 0.75f, beam, 1);
        BL(20, 0.97f, -36, 2.7f, 0.12f, 0.88f, timber, 1);
        BL(20, 1.17f, -36, 1.55f, 0.28f, 0.5f, darkW, 1);
        BL(20, 1.35f, -36, 1.85f, 0.11f, 0.58f, wood, 1);
        BL(20, 2.1f, -36, 0.06f, 1.45f, 0.06f, darkW, MAT_FLAT);
        BL(20, 2.2f, -36.06f, 1.15f, 0.85f, 0.05f, cream, MAT_FLAT);
        BL(20, 1.9f, -36.1f, 1.15f, 0.10f, 0.05f, shutTeal, MAT_FLAT);
        // A striped canvas canopy and iron-bound casks outside the tavern.
        for (float x : {30.3f, 33.7f}) {
            for (float z : {-35.4f, -37.6f}) BL(x, 1.55f, z, 0.12f, 3.1f, 0.12f, wood, 1);
            BL(x, 0.63f, -36.45f, 0.82f, 1.26f, 0.82f, barrel, 1);
            for (float y : {0.16f, 1.1f}) BL(x, y, -36.45f, 0.85f, 0.10f, 0.85f, ironC, MAT_FLAT);
        }
        for (int i = -4; i <= 4; ++i) {
            const float* clothColor = i % 2 ? cream : redRoof;
            BLr(32 + i * 0.45f, 3.1f, -36.5f, 0.45f, 0.12f, 3.1f, 0.11f, 0, 0, clothColor, MAT_FLAT);
            BL(32 + i * 0.45f, 2.81f, -38.02f, 0.45f, 0.31f, 0.11f, clothColor, MAT_FLAT);
        }
        curLift = 0;
    }

    // ---- BAND A: HARBOURFRONT (west -> east) — six distinct blocks with clear
    // ~3-4m street gaps, each its own colour, tall fronts on Harbour Street. ----
    // Each building is gated by its isolation number: want(N).
    if (want(1)) {                                                // [1] FORGE / gunsmith — grey stone, slate
    house(-42, -25, 12, 9, 2, 4.0f, smithyW, slate, MAT_STONE, 2, 3, red, false, false, shutDark);
    chimneyAt(-46, -22, 6.0f, 13.0f, true);
    BL(-46, 13.6f, -22, 1.1f, 1.3f, 1.1f, glow, MAT_FLAT);
    BL(-38, 1.4f, -30.5f, 2.2f, 1.7f, 1.5f, ironC, MAT_FLAT);     // anvil
    cannon(-35, -30, -1); shotPile(-32, -31);
    }
    if (want(2)) {                                                // [2] KING'S BONDED WAREHOUSE
    house(-26, -24, 13, 11, 3, 4.0f, tarred, darkRoof, 1.0f, 2, 3, nullptr, false, false, shutDark);
    // Tall loading doors: timber surround + two leaves with a centre stile and iron
    // straps, so it reads as cargo doors rather than a flat black hole in the wall.
    BL(-26, 8.5f, -30.15f, 5.6f, 6.6f, 0.30f, beam, MAT_FLAT);   // surround
    BL(-26, 8.5f, -30.32f, 5.0f, 6.0f, 0.22f, wood, 1.0f);       // door leaves (planked)
    BL(-26, 8.5f, -30.46f, 0.22f, 6.0f, 0.10f, beam, MAT_FLAT);  // centre stile
    BL(-26, 10.6f, -30.46f, 4.6f, 0.18f, 0.10f, ironC, MAT_FLAT); // iron straps
    BL(-26, 6.4f, -30.46f, 4.6f, 0.18f, 0.10f, ironC, MAT_FLAT);
    crateAt(-20, -31, 2.4f); crateAt(-31, -31, 2.4f); tarBarrel(-33, -31.5f);
    }
    if (want(3)) {                                                // [3] TRADING POST — ochre, terracotta
    house(-12, -25, 11, 9, 2, 4.0f, ochre, redRoof, 1.0f, 0, 3, green, false, false, shutGreen);
    crateAt(-8.5f, -31.5f, 1.8f); barrelAt(-16, -31);
    }
    if (want(4)) {                                                // [4] CUSTOM HOUSE — arcade + LOOKOUT TOWER
    house(5, -25, 13, 10, 3, 4.0f, cream, slate, MAT_STONE, 0, 3, nullptr, false, false);
    arcade(5, -30.0f, 11, 3.6f, 4);
    BL(5, 15.5f, -23, 6, 7, 6, cream, MAT_STONE);                // lookout tower (on the house's own shelf)
    spire(5, -23, 6.5f, 19.0f, 4.0f, slate);
    BL(5, 24.6f, -23, 0.22f, 4.0f, 0.22f, darkW, MAT_FLAT);      // flagpole ON the tower's spire
    BL(6.4f, 25.6f, -23, 2.6f, 1.7f, 0.1f, flagC, MAT_FLAT);     // the colours
    }
    if (want(5)) {                                                // [5] THE CHANDLERY — teal timber
    house(20, -25, 10, 9, 2, 4.0f, tealW, redRoof, 1.0f, 0, 2, wood, false, false, shutDark);
    ropeCoil(24, -31); tarBarrel(16, -31); crateAt(22.5f, -31, 1.6f);
    }
    if (want(6)) {                                                // [6] SALT KRAKEN TAVERN — two-tier gallery
    house(36, -24, 15, 12, 3, 4.0f, tavW, darkRoof, 1.0f, 1, 3, amberC, false, true, shutDark);
    verandah(36, -30.0f, 14, 4.0f, 2);
    chimneyAt(31, -20, 12.0f, 16.5f, true); chimneyAt(41, -20, 12.0f, 16.5f, true);
    barrelAt(27, -31.5f); crateAt(26.5f, -33.5f, 1.6f);           // (clear of the gallery posts, on dry land)
    }

    // ---- BAND B: PLAZA DE ARMAS (one terrace up) — church + counting house frame an
    // open square with the market hall, well and cross; wide gaps between blocks. ----
    if (want(7)) {                                                // [7] CHURCH OF ST. ELMO — gable front to the harbour, campanile beside it
    const float chx = 10.6f, tx = chx + 7.0f;                    // nave centre / campanile standing beside the facade (not in front of it)
    seat(chx + 1.95f, -7.9f, 15.9f, 13.8f);
    BL(chx + 1.95f, -6.0f, -7.9f, 15.9f, 12.0f, 13.8f, sillC, MAT_STONE); // stone plinth under nave + tower, down to grade
    BL(chx, 5.0f, -6, 10, 12, 9, cream, MAT_STONE);              // nave: walls run right up to the eaves the roof sits on
    gable(chx, -6, 10, 9, 11, 4.4f, redRoof, cream, MAT_STONE);  // ridge runs front-to-back, so the gable IS the facade
    for (int i = -1; i <= 1; i += 2) BL(chx + i * 5.2f, 3.2f, -6, 1.4f, 8, 7.0f, cream, MAT_STONE); // buttressed flanks
    for (int i = -1; i <= 1; i += 2) {                           // side windows: on the aisle (buttress) faces, and a clerestory above them
        windowOn(chx + i * 5.9f, 3.9f, -6, float(i), 0, 1.4f, 2.6f, false);
        windowOn(chx + i * 5.0f, 9.2f, -6, float(i), 0, 1.4f, 1.5f, false);
    }
    doorOn(chx, -10.5f, 2.4f, 4.0f, false);                      // the great door, centred in the facade
    windowOn(chx, 8.2f, -10.5f, 0, -1, 1.8f, 1.8f, false);       // window over the door
    BL(tx, 13, -11.8f, 5.6f, 26, 5.6f, cream, MAT_STONE);        // slender campanile — the dominant landmark
    BL(tx, 26.5f, -11.8f, 6.6f, 3.6f, 6.6f, tailorW, MAT_STONE); // belfry
    windowOn(tx, 26.5f, -15.15f, 0, -1, 1.8f, 2.6f, false);      // belfry arch
    BL(tx, 26.5f, -12.3f, 1.3f, 1.7f, 0.4f, darkW, MAT_FLAT);    // the bell
    spire(tx, -11.8f, 6.2f, 28.3f, 7.5f, slate);                 // slate spire (contrasts the terracotta roofs)
    BL(tx, 36.5f, -11.8f, 0.3f, 2.6f, 0.3f, darkW, MAT_FLAT); BL(tx, 37.3f, -11.8f, 1.7f, 0.3f, 0.3f, darkW, MAT_FLAT); // cross finial
    }
    if (want(8)) {                                                // [8] COUNTING HOUSE — brick-red, colonnade
    house(-36, -7, 12, 9, 2, 4.0f, brickW, slate, MAT_STONE, 0, 3, cloth, false, false, shutDark);
    arcade(-36, -11.7f, 10, 3.6f, 4);
    }
    if (want(9)) {                                                // [9] COVERED MARKET HALL (open, on piers)
    seat(-12.5f, -9, 11, 9);
    BL(-12.5f, -4.0f, -9, 11.0f, 8.0f, 9.0f, sillC, MAT_STONE);   // raised stone floor, down to grade
    walkable();
    for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j)   // piers under the WHOLE roof (front half too)
        BL(-12.5f + i * 4.0f, 3.0f, -9 + j * 3.4f, 0.8f, 6, 0.8f, wood, MAT_FLAT);
    gable(-12.5f, -9, 10, 8, 6.0f, 2.6f, thatch, wood, 1.0f);
    // Bright produce and hanging cloth make the market readable from the stair.
    for (float z : {-10.7f, -7.3f}) {
        BL(-11.75f, 0.46f, z, 0.88f, 0.92f, 2.45f, wood, 1);
        BL(-11.75f, 0.95f, z, 0.99f, 0.13f, 2.50f, timber, 1);
        for (int row = -1; row <= 1; ++row) {
            const float* fruit = row == -1 ? redRoof : row == 0 ? amberC : green;
            for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j)
                BL(-11.75f + i * 0.27f, 1.14f, z + row * 0.79f + j * 0.24f,
                   0.23f, 0.26f, 0.21f, fruit, MAT_FLAT);
        }
        for (int i = -2; i <= 2; ++i)
            BL(-8.5f, 4.62f, z + i * 0.54f, 0.12f, 2.8f, 0.54f, i % 2 ? cream : shutTeal, MAT_FLAT);
    }
    }
    if (want(kGrpPlaza)) {                                        // the open square (not a building)
    wellAt(-25.5f, -7); marketCross(-21, -5);
    stall(-27, -12.5f, cloth); stall(-21.5f, -12.5f, green);
    B(2, 1.4f, -12, 0.3f, 3.0f, 0.3f, wood[0], wood[1], wood[2], MAT_FLAT); B(2, 3.2f, -12, 2.2f, 1.6f, 0.2f, cream[0], cream[1], cream[2], MAT_FLAT); // notice board by the stair head
    }

    // ---- RUM ROW (east warren, behind the tavern) ----
    if (want(10))                                                 // [10] THE DROWNED MAN inn — timber-frame
    house(26, -12, 9, 8, 3, 4.0f, tailorW, darkRoof, 1.0f, 1, 3, amberC, true, false);
    if (want(11)) {                                               // [11] THE FENCE — dark, barred, red lantern
    house(37, -11, 8, 7, 2, 3.6f, fenceWall, darkRoof, 1.0f, 2, 2, nullptr, false, false);
    BL(37, 3.0f, -14.6f, 1.5f, 1.5f, 0.2f, darkW, MAT_FLAT);
    for (int b = -1; b <= 1; ++b) BL(37 + b * 0.5f, 3.0f, -14.75f, 0.14f, 1.5f, 0.14f, metal, MAT_FLAT); // bars
    BL(40.4f, 2.6f, -14.8f, 0.6f, 0.6f, 0.6f, red, MAT_FLAT);   // red lantern at the door
    }

    // ---- BAND C: TRADES TERRACE (behind retaining wall 1) — signed craft shops ----
    if (want(12)) house(-28, 6, 8, 7, 2, 4.2f, seagrn, redRoof,  1.0f, 0, 2, cloth, true, false);  // [12] APOTHECARY
    if (want(13)) house(-12, 6, 10, 7, 2, 4.0f, lemonW, darkRoof, 1.0f, 0, 3, amberC, false, false, shutGreen); // [13] OUTFITTER
    if (want(14)) {                                               // [14] BAKEHOUSE + oven chimney
    house(12, 6, 9, 7, 2, 3.8f, ochre, redRoof, 1.0f, 0, 2, amberC, false, false, shutRed);
    chimneyAt(16, 8, 8.0f, 13.0f, true);
    BL(16, 3.4f, 2.6f, 3.0f, 3.0f, 2.0f, stone, MAT_STONE); BL(16, 3.4f, 1.5f, 1.4f, 1.4f, 0.4f, glow, MAT_FLAT); // oven
    }
    if (want(15)) {                                               // [15] COOPER open work-shed + casks (on the west beach)
    seat(-50, -13.5f, 9, 6);
    for (int i = -1; i <= 1; ++i) {
        BL(-50 + i * 4.0f, -0.5f, -11.0f, 0.5f, 11.0f, 0.5f, wood, MAT_FLAT);   // back posts, up to 5.0 (footed below grade)
        BL(-50 + i * 4.0f, -1.3f, -16.0f, 0.5f, 9.4f, 0.5f, wood, MAT_FLAT);    // front posts, up to 3.4
    }
    const float ra = std::atan2(1.6f, 5.0f);                     // roof falls 1.6 m from back to front
    BLr(-50, 4.3f, -13.5f, 9.8f, 0.3f, 6.6f / std::cos(ra), ra, 0, 0, darkRoof, MAT_FLAT);
    for (int i = 0; i < 3; ++i) barrelAt(-52.0f + i * 2.0f, -13.2f);   // casks under cover
    }

    // ---- BAND D: RESIDENTIAL TERRACE (behind retaining wall 2) — pastel row ----
    if (want(16)) house(-28, 17.5f, 9, 7, 2, 3.8f, brickW, redRoof,  1.0f, 0, 3, nullptr, true, false, shutGreen); // [16]
    if (want(17)) house(-16, 17.5f, 9, 7, 2, 4.0f, tealW,  darkRoof, 1.0f, 1, 3, nullptr, true, false, shutRed);   // [17]
    if (want(18)) house(-4,  17.5f, 9, 7, 2, 3.8f, ochre,  redRoof,  1.0f, 0, 3, nullptr, true, false, shutTeal);  // [18]
    if (want(19)) {                                               // [19] CAPTAIN'S VILLA + verandah
    house(14, 20.5f, 12, 10, 2, 4.2f, tailorW, redRoof, MAT_STONE, 0, 3, nullptr, true, false, shutTeal);
    verandah(14, 15.5f, 11, 4.2f, 1);
    flagstaff(21, 21.5f, 12, flagC);
    }

    // ---- BAND E: GOVERNOR'S HILL / THE CITADEL (summit) ----
    if (want(20)) fort(16, 46);                                   // [20] FORT SAN CRISTOBAL — on the summit, guns over the town
    if (want(21)) {                                               // [21] GOVERNOR'S RESIDENCE + cupola
    house(-14, 31, 14, 11, 2, 4.4f, tailorW, redRoof, MAT_STONE, 0, 3, nullptr, true, false);
    verandah(-14, 25.5f, 13, 4.4f, 2);
    BL(-14, 11.0f, 31, 3.5f, 2.5f, 3.5f, tailorW, MAT_STONE); spire(-14, 31, 3.8f, 13.0f, 2.2f, slate); // cupola (house's shelf)
    flagstaff(-5, 32, 16, flagC);
    }
    if (want(22)) {                                               // [22] POWDER MAGAZINE
    seat(-9, 44, 12.4f, 9);
    BL(-9, -5.0f, 44, 12.4f, 10.0f, 9.0f, stone, MAT_STONE);     // footing down to grade
    BL(-9, 3.0f, 44, 9, 7, 8, wallStone, MAT_STONE);
    BL(-9, 6.8f, 44, 10, 1.4f, 9, stone, MAT_STONE);             // cornice
    gable(-9, 44, 10, 9, 7.5f, 2.2f, slate, wallStone, MAT_STONE); // low stone-slab roof
    for (int i = -1; i <= 1; i += 2) BLr(-9 + i * 5.0f, 3.0f, 44, 2.0f, 6.5f, 8.0f, 0, 0, -i * 0.18f, wallStone, MAT_STONE); // raking buttresses, wide at the foot
    doorOn(-9, 40, 1.6f, 2.8f, false);                           // the iron-bound magazine door
    }

    // ---- WEST POINT: sea battery + fishermen's cottages ----
    if (want(23)) battery(-60, -31);                              // [23] SEA BATTERY
    if (want(24)) {                                               // [24] FISHERMAN'S COTTAGE A + rack + skiff
    house(-48, 5, 7, 6, 1, 4.0f, fenceWall, thatch, 1.0f, 2, 2, nullptr, false, false);
    dryRack(-51.5f, -0.5f, 3); B(-54, 0.0f, -3, 1.4f, 1.2f, 3.0f, wood[0], wood[1], wood[2], 1.0f); // rack beside the door; skiff drawn up at the water's edge
    }
    if (want(25)) {                                               // [25] FISHERMAN'S COTTAGE B + rack
    house(-40, 4, 6, 6, 1, 4.0f, tarred,   thatch, 1.0f, 2, 2, nullptr, false, false);
    dryRack(-35.5f, -1, 3);                                       // beside the door, not across it
    }

    // ---- SHIPYARD edge: a long low SAIL LOFT & ROPEWALK (east, by the hall) ----
    if (want(26)) house(38, -2, 9, 8, 2, 4.0f, tarred, darkRoof, 1.0f, 2, 2, wood, false, false); // [26] SAIL LOFT
    if (want(27)) {                                               // [27] ROPEWALK — long shed running along the west coast
    seat(-50, 21, 6, 20);
    BL(-50, -3.0f, 21, 6.6f, 6.0f, 20.6f, stone, MAT_STONE);     // footing down to grade
    BL(-50, 3.0f, 21, 6, 6, 20, tarred, 1.0f);                   // the shed (the rope is laid along its length)
    gable(-50, 21, 6, 20, 6.0f, 1.8f, darkRoof, tarred, 1.0f);
    doorOn(-50, 11, 2.2f, 3.2f, false);                          // door at the south end
    for (float z = 14.0f; z <= 28.1f; z += 3.5f) {               // the long row of small windows down each side
        windowOn(-53, 3.6f, z, -1, 0, 0.9f, 0.9f, false);
        windowOn(-47, 3.6f, z,  1, 0, 0.9f, 0.9f, false);
    }
    }

    // --- Palm trees: the Caribbean signature — a leaning trunk and a drooping
    // green crown, clustered on the sandy shore and dotting the green slopes. ---
    auto palm = [&](float cx, float cz, float ht) {
        const float tr[3] = { 0.56f, 0.43f, 0.27f };
        const float fr[3] = { 0.18f, 0.48f, 0.20f };
        B(cx, ht * 0.35f, cz, 0.55f, ht * 0.72f, 0.55f, tr[0], tr[1], tr[2], 1.0f);      // lower trunk
        B(cx + 0.5f, ht * 0.82f, cz + 0.25f, 0.5f, ht * 0.5f, 0.5f, tr[0], tr[1], tr[2], 1.0f); // leaning upper trunk
        const float tx = cx + 0.8f, ty = ht + 0.2f, tz = cz + 0.4f;
        B(tx, ty, tz, 1.5f, 0.8f, 1.5f, fr[0], fr[1], fr[2], MAT_FLAT);                   // crown core
        const float fo = 2.7f, fy = ty - 0.6f;
        B(tx + fo, fy, tz, 3.6f, 0.28f, 1.2f, fr[0], fr[1], fr[2], MAT_FLAT);             // 4 long fronds
        B(tx - fo, fy, tz, 3.6f, 0.28f, 1.2f, fr[0], fr[1], fr[2], MAT_FLAT);
        B(tx, fy, tz + fo, 1.2f, 0.28f, 3.6f, fr[0], fr[1], fr[2], MAT_FLAT);
        B(tx, fy, tz - fo, 1.2f, 0.28f, 3.6f, fr[0], fr[1], fr[2], MAT_FLAT);
        const float fd = 1.7f, fyd = fy - 0.4f;
        B(tx + fd, fyd, tz + fd, 2.4f, 0.26f, 2.4f, fr[0], fr[1], fr[2], MAT_FLAT);       // 4 diagonal fronds (drooping)
        B(tx - fd, fyd, tz - fd, 2.4f, 0.26f, 2.4f, fr[0], fr[1], fr[2], MAT_FLAT);
        B(tx + fd, fyd, tz - fd, 2.4f, 0.26f, 2.4f, fr[0], fr[1], fr[2], MAT_FLAT);
        B(tx - fd, fyd, tz + fd, 2.4f, 0.26f, 2.4f, fr[0], fr[1], fr[2], MAT_FLAT);
    };
    // Shore-line palms flanking the town, and a grove dotting the green slopes.
    if (want(kGrpPalms)) {
    palm(-48.5f, -40, 9); palm(-55, -4, 10);  palm(-40, 12, 11); palm(-40, 30, 10);
    palm(-30, 40, 10);    palm(36, 8, 10);    palm(28, 16, 10);  palm(40, 24, 9);
    palm(46, 34, 9);      palm(52, 20, 10);
    }

    // --- Shipyard (large, on the east shore, kept inside the shore line) ---
    if (want(28)) {                                               // [28] GREAT SHIP HALL — on the east shore at the head of the slips
    // The ship hall sits on the level pad cut into the hillside by island_terrain.
    seat(58, -2, 20, 26);
    BL(58, -4.0f, -2, 20.6f, 12.0f, 26.6f, stone, MAT_STONE);    // footing down to grade
    BL(58, 9.0f, -2, 20, 18, 26, timber, 1.0f);                  // the hall
    gable(58, -2, 20, 26, 18.0f, 8.0f, roof, timber, 1.0f);      // big pitched roof, ridge running out to the slips
    BL(58, 7.0f, -15.1f, 12.0f, 14.0f, 0.3f, darkW, MAT_FLAT);   // the great doors facing the slipways
    }

    if (!want(kGrpYard)) return boxes;

    // Fixed-height slipways. Support each on piles sunk into the seabed.
    using shipyard::slipA;
    using shipyard::slipB;
    constexpr float underside = shipyard::slipTop - shipyard::slipThickness;
    for (const auto& slip : {slipA, slipB}) {
        box(slip.x, shipyard::slipTop - 0.5f * shipyard::slipThickness, slip.z,
            slip.width, shipyard::slipThickness, slip.length, wood[0], wood[1], wood[2], 1.0f);
        walkable();
        const int spans = std::max(1, int(std::ceil((slip.length - 2.0f) / 6.0f)));
        for (int i = 0; i <= spans; ++i) {
            const float z = slip.z + (slip.length - 2.0f) * (float(i) / spans - 0.5f);
            for (int side : {-1, 1}) {
                const float x = slip.x + side * (slip.width * 0.5f - 0.6f);
                const float bottom = std::min(-1.0f, groundH(x, z) - 0.5f);
                box(x, (underside + bottom) * 0.5f, z, 0.6f, underside - bottom, 0.6f,
                    pileC[0], pileC[1], pileC[2], MAT_FLAT);
            }
        }
    }

    // The unfinished hull's keel rests on these three blocks on slip A.
    constexpr float blockHeight = shipyard::keelBlockTop - shipyard::slipTop;
    for (int i : {-1, 0, 1})
        box(slipA.x, shipyard::slipTop + 0.5f * blockHeight, slipA.z + 4.0f * i,
            1.6f, blockHeight, 1.0f, timber[0], timber[1], timber[2], 1.0f);

    // A double gantry straddling both slips, with scaffolding on slip A.
    const float gap = slipB.x - slipA.x;
    for (int k = 0; k < 3; ++k)
        box(slipA.x + (k - 0.5f) * gap, 8.0f, slipB.z, 1.6f, 20.0f, 1.6f, metal[0], metal[1], metal[2], MAT_FLAT);
    for (float x : {slipA.x, slipB.x})
        box(x, 17.5f, slipB.z, gap + 1.6f, 1.6f, 1.6f, metal[0], metal[1], metal[2], MAT_FLAT);
    for (float z : {slipA.z + 10.0f, slipA.z - 8.0f}) {
        for (int side : {-1, 1})
            box(slipA.x + side * (slipA.width + 1.0f) * 0.5f, 4, z, 1, 8, 1, wood[0], wood[1], wood[2], 1.0f);
        box(slipA.x, 8, z, slipA.width + 2.0f, 0.7f, 0.7f, wood[0], wood[1], wood[2], 1.0f);
    }
    return boxes;
}

Aabb bounds(const Box& box) {
    const auto& m = box.transform;
    Aabb b;
    for (int i = 0; i < 3; ++i) {
        const float h = 0.5f * (std::fabs(m[i]) + std::fabs(m[4+i]) + std::fabs(m[8+i]));
        b.lo[i] = m[12+i] - h;
        b.hi[i] = m[12+i] + h;
    }
    return b;
}

// Use the same coarse bounds for collisions and the broad phase of the audit.
struct Obb : Aabb { float c[3], a[3][3], e[3]; };
static Obb makeObb(const Box& box) {
    const auto& m = box.transform;
    Obb o{bounds(box), {}, {}, {}};
    for (int k = 0; k < 3; ++k) {
        const float* r = m.data() + 4 * k;
        const float len = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        o.c[k] = m[12 + k];
        o.e[k] = 0.5f * len;
        for (int i = 0; i < 3; ++i) o.a[k][i] = len > 1e-6f ? r[i] / len : (i == k ? 1.0f : 0.0f);
    }
    return o;
}
// How deep two oriented boxes interpenetrate (separating-axis test over all 15
// axes): 0 when they are apart, else the smallest overlap along any axis.
static float obbPenetration(const Obb& A, const Obb& B) {
    const float d[3] = { B.c[0] - A.c[0], B.c[1] - A.c[1], B.c[2] - A.c[2] };
    float best = 1e9f;
    auto overlapOn = [&](float x, float y, float z) {
        const float len = std::sqrt(x * x + y * y + z * z);
        if (len < 1e-4f) return true;                      // parallel edges: no axis
        x /= len; y /= len; z /= len;
        float ra = 0.0f, rb = 0.0f;
        for (int k = 0; k < 3; ++k) {
            ra += A.e[k] * std::fabs(A.a[k][0] * x + A.a[k][1] * y + A.a[k][2] * z);
            rb += B.e[k] * std::fabs(B.a[k][0] * x + B.a[k][1] * y + B.a[k][2] * z);
        }
        const float over = ra + rb - std::fabs(d[0] * x + d[1] * y + d[2] * z);
        if (over <= 0.0f) return false;
        best = std::min(best, over);
        return true;
    };
    for (int k = 0; k < 3; ++k) if (!overlapOn(A.a[k][0], A.a[k][1], A.a[k][2])) return 0.0f;
    for (int k = 0; k < 3; ++k) if (!overlapOn(B.a[k][0], B.a[k][1], B.a[k][2])) return 0.0f;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) {
        const float* p = A.a[i]; const float* q = B.a[j];
        if (!overlapOn(p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]))
            return 0.0f;
    }
    return best;
}
static std::vector<Obb> toObbs(const std::vector<Box>& boxes) {
    std::vector<Obb> out;
    out.reserve(boxes.size());
    for (const auto& box : boxes) out.push_back(makeObb(box));
    return out;
}

// Envelope of a flat-ground capture: everything above the plane (foundations
// sunk below y = 0 don't count).
Envelope envelope(const std::vector<Box>& boxes) {
    float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f, y1 = 0.0f;
    for (const auto& box : boxes) {
        const Aabb b = bounds(box);
        if (b.hi[1] <= 0.05f) continue;
        x0 = std::min(x0, b.lo[0]); x1 = std::max(x1, b.hi[0]);
        z0 = std::min(z0, b.lo[2]); z1 = std::max(z1, b.hi[2]);
        y1 = std::max(y1, b.hi[1]);
    }
    if (x1 < x0) return {};
    return {0.5f * (x0 + x1), 0.5f * (z0 + z1), x1 - x0, z1 - z0, y1};
}

// --list-buildings: print each building's MEASURED envelope, then intersect the
// real geometry of every building and scenery group with every other, seated on
// the real terrain. A hit counts only where the overlap rises above the local
// ground (foundations meeting underground are fine) and is deeper than a few cm.
// Returns the number of defects so a script can assert zero.
int printBuildings() {
    std::vector<int> ids;
    for (int i = 1; i <= kIsoCount; ++i) ids.push_back(i);
    for (int g = kGrpPort; g < kGrpEnd; ++g) ids.push_back(g);
    auto nameOf = [](int id) { return id < kGrpPort ? kIsoName[id - 1] : kGrpName[id - kGrpPort]; };

    std::printf("Cayo Perdido buildings (isolate with --isolate N --iview 0..5), measured envelopes:\n");
    for (int i = 1; i <= kIsoCount; ++i) {
        const auto [cx, cz, w, d, h] = envelope(build({i, true}));
        if (!(w > 0 && d > 0 && h > 0)) {
            std::printf("  EMPTY %d %s\n", i, kIsoName[i - 1]);
            return 1;
        }
        std::printf("  %2d  %-24s x[%6.1f..%6.1f] z[%6.1f..%6.1f]  h %4.1f\n",
                    i, kIsoName[i - 1], cx - w * 0.5f, cx + w * 0.5f, cz - d * 0.5f, cz + d * 0.5f, h);
    }
    std::vector<std::vector<Obb>> geo;
    for (int id : ids) geo.push_back(toObbs(build({id})));

    // Plan map (4 m cells, north up): the terrain height in metres ("~" = sea),
    // overwritten by the number of the building standing there — so a layout
    // change is planned against the real hill and coast, not guessed.
    std::printf("\nPlan (x -72..72 across, z +64 top .. -68 bottom; cell = 4 m):\n");
    for (int zr = 64; zr >= -68; zr -= 4) {
        std::printf("%4d ", zr);
        for (int xc = -72; xc <= 72; xc += 4) {
            const float gx = float(xc), gz = float(zr), gh = island_terrain::heightAt(gx, gz);
            int who = 0;
            for (size_t k = 0; k < ids.size() && !who; ++k) {
                if (ids[k] >= kGrpPort) break;                            // buildings only
                for (const Obb& b : geo[k])
                    if (gx >= b.lo[0] && gx <= b.hi[0] && gz >= b.lo[2] && gz <= b.hi[2] && b.hi[1] > gh + 0.5f) { who = ids[k]; break; }
            }
            if (who) std::printf("#%02d", who);
            else if (gh < 0.0f) std::printf("  ~");
            else std::printf("%3d", int(gh + 0.5f));
        }
        std::printf("\n");
    }
    std::printf("\n");

    int clashes = 0;
    for (size_t i = 0; i < ids.size(); ++i)
        for (size_t j = i + 1; j < ids.size(); ++j) {
            int hits = 0; float worst = 0.0f, wx = 0.0f, wy = 0.0f, wz = 0.0f;
            for (const Obb& a : geo[i]) for (const Obb& b : geo[j]) {
                if (a.lo[0] > b.hi[0] || b.lo[0] > a.hi[0] || a.lo[1] > b.hi[1] || b.lo[1] > a.hi[1]
                    || a.lo[2] > b.hi[2] || b.lo[2] > a.hi[2]) continue;
                const float ix = 0.5f * (std::max(a.lo[0], b.lo[0]) + std::min(a.hi[0], b.hi[0]));
                const float iz = 0.5f * (std::max(a.lo[2], b.lo[2]) + std::min(a.hi[2], b.hi[2]));
                const float top = std::min(a.hi[1], b.hi[1]);
                if (top < island_terrain::heightAt(ix, iz) + 0.25f) continue;     // underground only
                const float pen = obbPenetration(a, b);
                if (pen < 0.12f) continue;
                ++hits;
                if (pen > worst) { worst = pen; wx = ix; wy = top; wz = iz; }
            }
            if (hits == 0) continue;
            std::printf("  CLASH %3d %-24s x %3d %-24s %4d boxes, worst %.2f m deep near (%.0f, %.0f, %.0f)\n",
                        ids[i], nameOf(ids[i]), ids[j], nameOf(ids[j]), hits, worst, wx, wy, wz);
            ++clashes;
        }
    std::printf("%d clashing pair(s)\n", clashes);

    // HOVER check (buildings, on the real terrain): sample each footprint every
    // metre; where the LOWEST part of the building above that spot sits 0.3-2.5 m
    // over the ground, the building is floating off the slope there (an arcade,
    // shed or wall end left in the air). Parts meant to be up high — decks,
    // balconies, eaves — are more than 2.5 m up and don't count.
    int hovering = 0;
    for (size_t k = 0; k < ids.size(); ++k) {
        if (ids[k] >= kGrpPort) break;
        const std::vector<Obb>& bs = geo[k];
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (const Obb& b : bs) { x0 = std::min(x0, b.lo[0]); x1 = std::max(x1, b.hi[0]); z0 = std::min(z0, b.lo[2]); z1 = std::max(z1, b.hi[2]); }
        int n = 0, nb = 0; float worst = 0.0f, wx = 0.0f, wz = 0.0f, worstB = 0.0f, bx = 0.0f, bz = 0.0f;
        for (float x = std::floor(x0) + 0.5f; x < x1; x += 1.0f)
            for (float z = std::floor(z0) + 0.5f; z < z1; z += 1.0f) {
                const Obb* low = nullptr;
                for (const Obb& b : bs) {
                    const bool upright = std::fabs(b.a[1][1]) > 0.999f;    // skip sloped roof panels
                    // Rods (posts, rails, bars: two sizes under 0.3 m) are held at their
                    // ends, and slivers under 0.1 m^2 of plan (hanging fish) are meant to hang.
                    float dims[3] = { 2 * b.e[0], 2 * b.e[1], 2 * b.e[2] };
                    std::sort(dims, dims + 3);
                    const bool sliver = dims[1] < 0.3f || (b.hi[0] - b.lo[0]) * (b.hi[2] - b.lo[2]) < 0.1f;
                    if (upright && !sliver && x >= b.lo[0] && x <= b.hi[0] && z >= b.lo[2] && z <= b.hi[2]
                        && (!low || b.lo[1] < low->lo[1])) low = &b;
                }
                if (!low) continue;
                const float gh = island_terrain::heightAt(x, z);
                const float gap = low->lo[1] - gh;
                if (gh > -0.5f && gap > 0.3f && gap < 2.5f) { ++n; if (gap > worst) { worst = gap; wx = x; wz = z; } } // (under the sea nothing shows)
                // BURIED: the land rises above the top of the building's lowest part
                // (its foundation / floor / platform) — the hill cutting up through it.
                const float cut = gh - low->hi[1];
                if (gh > 0.0f && cut > 0.3f) { ++nb; if (cut > worstB) { worstB = cut; bx = x; bz = z; } }
            }
        if (n) {
            std::printf("  HOVER  %3d %-24s %4d m^2 in the air, worst %.2f m up near (%.0f, %.0f)\n",
                        ids[k], nameOf(ids[k]), n, worst, wx, wz);
            ++hovering;
        }
        if (nb) {
            std::printf("  BURIED %3d %-24s %4d m^2 of hill through it, worst %.2f m above its floor near (%.0f, %.0f)\n",
                        ids[k], nameOf(ids[k]), nb, worstB, bx, bz);
            ++hovering;
        }
    }
    std::printf("%d hovering / buried building(s)\n", hovering);
    return clashes + hovering;
}

} // namespace town
