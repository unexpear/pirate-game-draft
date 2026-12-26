// Sea Trial — native ship model (Milestone 0)
//
// Pure-logic port of the Three.js spike's model spine: ship generation,
// weight-vs-buoyancy stats, validation, deterministic Gerstner sampling,
// serialize/deserialize, and model self-tests. No graphics, no external
// libraries — this compiles with just a C++20 compiler.
//
// Public domain (The Unlicense). See ../../LICENSE.
#pragma once

#include "paint.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace sea {

constexpr double WATER_DENSITY = 1000.0;

// Wood densities (kg/m^3). Default is oak.
double materialDensity(const std::string& key);

struct Vec3 { double x = 0, y = 0, z = 0; };

struct Piece {
    std::string id;
    std::string type;      // keel | rib | plank | deck
    std::string material;  // pine | oak | teak
    double volume = 0;
    double mass = 0;
    double damage = 0;     // 0..1
    Vec3 position;
    Vec3 rotation;
    Vec3 bounds;
    int strake = -1; // plank row counted up from the keel
    int bay = -1;    // interval between adjacent frames, stern to bow
};

struct Bounds { double length = 0, width = 0, depth = 0, height = 0; };

struct Systems {
    int helm_count = 0;
    int sail_count = 0;
    int mast_count = 0;
    int cannon_count = 0; // gun stations per side
    double cargo_mass = 0;
};

// Three paired frame controls along the keel. U runs from stern (0) to bow
// (1). The centre control is always the widest, keeping both ends fair.
using BeamStations = std::array<double, 3>;
inline constexpr BeamStations stationU{0.20, 0.4294278920805294, 0.75};
inline constexpr BeamStations stationMin{0.50, 0.88, 0.40};
inline constexpr BeamStations stationMax{0.87, 1.00, 0.85};
// Sampled from sin(pi * u^0.82) at stationU, including its peak.
inline constexpr BeamStations defaultStations{0.7442754325122939, 1.0, 0.6132540032661327};

// Longitudinal positions are fractions of keel length measured from the
// stern. A rig keeps its physical spar and yard dimensions through a resize.
struct Rib {
    double u, breadth, bilge;
    bool operator==(const Rib&) const = default;
};
struct Mast {
    double u, height, width;
    bool operator==(const Mast&) const = default;
};
// An offset from the fair curve, in metres at mid-span. The two ends
// always land on their frames. Twist biases the upper and lower seams.
struct PlankBend {
    int bay=0, strake=0, side=1;
    double bow=0, twist=0;
    bool operator==(const PlankBend&) const = default;
};

struct Ship {
    int schema_version = 1;
    std::string ship_id;
    std::string display_name;
    std::string created_by;
    std::string build_version;
    Bounds bounds;
    Systems systems;
    std::vector<Piece> pieces;
    BeamStations beamStations = defaultStations;
    double bilge = 0.67;
    std::vector<Rib> ribs{};   // empty uses the three-curve starter hull
    std::vector<Mast> masts{}; // empty uses the starter rig
    std::vector<PlankBend> bends{};
    Paint paint{};
};

struct ShipConfig {
    bool operator==(const ShipConfig&) const = default;
    std::string name = "Test Sloop";
    double length = 12;
    double width = 4;
    double depth = 2.8;
    std::string material = "oak";
    bool hasHelm = true;
    bool hasSail = true;
    int cannonCount = 2;
    double cargoMass = 0;
    BeamStations beamStations = defaultStations;
    double bilge = 0.67;
    std::vector<Rib> ribs{};   // empty uses the three-curve starter hull
    std::vector<Mast> masts{}; // empty uses the starter rig
    std::vector<PlankBend> bends{};
    Paint paint{};
};

struct Stats {
    int pieceCount = 0;
    int healthyPieces = 0;
    double activeVolume = 0; // enclosed capacity after flooding (m^3)
    double maxVolume = 0;    // intact volume from keel to deck (m^3)
    double hullMass = 0;
    double cargoMass = 0;
    double cannonMass = 0;
    double rigMass = 0;
    double crewMass = 0;
    double mass = 0;
    double buoyancyScore = 0;
    double floatMargin = 0;
    double damageRatio = 0;
    double submergedRatio = 0;
    bool sinking = false;
};

struct Issue { std::string code; std::string message; };

struct ValidationResult {
    bool valid = false;
    std::vector<Issue> errors;
    std::vector<Issue> warnings;
    Stats stats;
};

struct Wave { double direction, amplitude, wavelength, speed, phase; };
// verticalRate is the change in surface height at fixed world XZ, in m/s.
struct WaterSample { double height, slopeX, slopeZ, verticalRate; };

// How the ship rides the water: vertical offset (heave) plus pitch (nose
// up/down, about X) and heel (roll, about Z), derived from the wave surface at
// the Tier-2 sample points and the loaded hull's equilibrium draft.
struct FloatPose { double heaveY = 0, pitch = 0, heel = 0; };

// A cannonball in flight (world space, metres / seconds).
struct Projectile {
    double x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, life = 0;
    bool alive = true;
    double stepSeconds = 0; // time flown this tick, including the last tick before expiry
    bool chain = false;     // chain shot damages the rig alone
};

constexpr double GRAVITY = 9.8;

// What an AI captain wants to do this tick.
struct AiOrders {
    int steer = 0;     // -1 port, 0 hold, +1 starboard
    int sailTier = 1;  // desired sail state 0..3
    int fireSide = 0;  // 0 hold, +1 fire starboard, -1 fire port
};

struct TestResult { std::string name; bool pass; std::string details; };

std::vector<Rib> ribLayout(const ShipConfig& cfg);
bool validRibs(const ShipConfig& cfg);
double bilgeAt(const ShipConfig& cfg, double u);
// Switching from the starter sail to hand-placed spars must leave a valid rig.
constexpr double starterSailWidth(double beam) { return std::min(10.0, beam*1.45); }
std::vector<Mast> mastLayout(const ShipConfig& cfg);
std::vector<Mast> mastLayout(const Ship& ship);
bool validMasts(const ShipConfig& cfg);

// Distance in metres from the centreline to either plank centre at u.
double halfBeamAt(const ShipConfig& cfg, double u);
inline constexpr int strakeCount = 4;
inline constexpr int plankSections = 6;
inline int strakeIndex(const Piece& p) { return p.strake; }
// U-shaped hull section at station u. Edge 0 meets the keel, edge 4
// reaches the rail. Port is -1, starboard +1.
Vec3 strakeEdge(const Ship& ship, double u, int edge, int side);
// Shared seam coordinates for a plank section, ordered lower stern, lower
// bow, upper bow, upper stern. Each plank spans a full bay between frames.
std::array<Vec3, 4> plankCorners(const Ship& ship, const Piece& piece, int section);
Ship makeShipFromConfig(const ShipConfig& cfg);
// Recover editable design parameters from a generated or saved ship.
ShipConfig configFromShip(const Ship& ship);
Stats getShipStats(const Ship& ship);
ValidationResult validateShip(const Ship& ship);
std::vector<Wave> makeWaveField(const std::string& seed);
WaterSample sampleWater(const std::vector<Wave>& waves, double x, double z, double t);
struct HullProfile;
FloatPose computeFloatPose(const Ship& ship, const std::vector<Wave>& waves, double t,
                           double worldX = 0.0, double worldZ = 0.0, double heading = 0.0,
                           const HullProfile* profile = nullptr);
std::string serialize(const Ship& ship);
Ship deserialize(const std::string& text);

// --- Gunnery ---------------------------------------------------------------
// Fire a broadside from `ship` (centred at world sx,sy,sz, yawed `heading`) out
// the given `side` (+1 = starboard, -1 = port): one cannonball per cannon,
// spread along the hull and lobbed slightly up. Returns the new projectiles.
std::vector<Projectile> fireBroadside(const Ship& ship, int side,
                                      double sx, double sy, double sz,
                                      double heading, double muzzleSpeed = 34.0);
// Advance projectiles under gravity; kill spent/underwater ones.
void stepProjectiles(std::vector<Projectile>& shots, double dt);
// Is world point (px,py,pz) inside `target`'s hull box (centre tx,ty,tz, yaw)?
bool pointInHull(const Ship& target, double tx, double ty, double tz, double heading,
                 double px, double py, double pz);
// Sweep each shot's latest arc against the target and damage the rig or hull
// at first contact. Bracing consumes and counts impacts but prevents damage.
// Call after stepProjectiles and before removing spent shots.
int resolveHits(std::vector<Projectile>& shots, Ship& target,
                double tx, double ty, double tz, double heading, bool braced = false);
// Flood (damage) the least-damaged intact hull plank/rib by `amount`.
void damageHull(Ship& ship, double amount);
// Damage the mast/rigging by `amount` (a high shot rakes the rig).
void damageRig(Ship& ship, double amount);
// Fraction of the rig (mast) still intact, 0..1 — scales the ship's sail drive.
double rigIntegrity(const Ship& ship);

// Mechanical advantage of a block-and-tackle with `parts` rope parts supporting
// the load: hauling `load / parts` of effort raises the load (frictionless). The
// yard's pulleys hoist heavy spars & timbers this way.
double tackleAdvantage(int parts);

// Decide orders for an enemy captain at (ex,ez,eHeading) engaging a foe at
// (ox,oz): close to `engageRange`, then turn to present a broadside and fire the
// bearing side when roughly abeam, in range, and `reloadReady`.
AiOrders aiCaptain(double ex, double ez, double eHeading,
                   double ox, double oz, double engageRange, bool reloadReady);

// --- Real sailing: points of sail -----------------------------------------
// Boat-speed fraction (0..1) for `windAngleOffBowDeg`, the angle of the wind
// SOURCE off the bow (0 = dead into the wind, 180 = dead astern). Models real
// points of sail: a no-go zone (~<43 deg) where the sails luff and there is no
// drive (you must tack), fastest on a reach (~90-110 deg), and slower dead
// downwind than on a reach.
double sailPower(double windAngleOffBowDeg);
// Short point-of-sail name for the same angle ("in irons", "close-hauled",
// "close reach", "beam reach", "broad reach", "running").
const char* pointOfSail(double windAngleOffBowDeg);

// Apparent wind = what the sails actually feel: the true wind combined with the
// headwind from the boat's own motion. Given the true wind (blowing toward
// `windDir` at `trueWindSpeed`) and the boat (heading `heading`, speed
// `boatSpeed`), returns the direction the apparent wind blows TOWARD and its
// speed. Apparent wind shifts forward (toward the bow) and strengthens as you
// sail — which is why fast boats "sail to the apparent wind".
struct ApparentWind { double dir = 0.0, speed = 0.0; };
ApparentWind apparentWind(double windDir, double trueWindSpeed,
                          double heading, double boatSpeed);

// Keep patrols outside a truce circle centred at (cx,cz). The player uses
// harbor::sail for shore collisions. If the point is inside, push it out to the
// boundary along the radial and return true (a collision); otherwise leave it
// untouched and return false.
bool keepOutsideCircle(double& px, double& pz, double cx, double cz, double radius);

// --- Build -> Sail bridge: bake a ship's shape into a water-physics profile ---
// Hull hydrostatics + handling factors derived from the built shape. Different
// shapes produce different profiles, so no two boats sail the same. Handling
// factors are relative to the reference sloop (L=12, B=4), which bakes to ~1.0.
// See build-mode.md.
struct HullProfile {
    double length = 0, beam = 0, draft = 0;   // hull envelope (m)
    double waterlineLength = 0, waterlineBeam = 0;
    double freeboard = 0;                      // waterline to deck (m)
    double lengthBeamRatio = 0;
    double blockCoeff = 0;                     // Cb fullness (0..1)
    double displacementVol = 0;                // m^3 of water displaced at draft
    double displacementMass = 0;               // kg of water displaced
    double waterplaneArea = 0;                 // m^2
    double wettedArea = 0;                     // approximate submerged skin area (m^2)
    double gm = 0;                             // initial transverse metacentric height (m)
    double sailArea = 0;                       // square sails at full hoist (m^2)
    double driveEfficiency = 1;                // fraction of canvas clear of neighbouring sails
    double sailCentre = 0, lateralCentre = 0;  // pressure centres measured from the stern (m)
    double effortHeight = 0;                   // centre of sail pressure above deck (m)
    double helmBias = 0;                       // fraction of full helm, + lee, - weather
    double trim = 0;                           // longitudinal trim (rad), positive bow-up
    double listArm = 0;                        // transverse CG minus CB (m), positive starboard-down
    double maxSpan = 0;                        // longest unsupported plank span (m)
    double frameStrain = 0;                    // excessive span or unfair plank bends (0..1)
    int weakBay = -1;                          // most stressed bay, zero-based from stern
    bool sharpBend = false;                    // at the aft edge of weakBay
    double plankStrain = 0, seamGap = 0, leakArea = 0;
    int weakStrake = -1, weakSide = 0;          // a single warped board can give before the frame
    double overload = 0;                       // excess heeling moment on a full reach (0..1)
    double topSpeedFactor = 1;                 // relative max speed (long & fine => higher)
    double turnFactor = 1;                     // relative agility (short & beamy => higher)
    double dragFactor = 1;                     // relative resistance
    double heelFactor = 1;                     // how far it leans under sail (tender => higher)
    double accelFactor = 1;                    // how quickly it gathers way (heavy => lower)
};
HullProfile bakeHullProfile(const Ship& ship);

// --- Build mode: how a hull goes together, per historical tradition --------
// See references/shipbuilding-history.md. Roman & Viking build SHELL-FIRST
// (planking shell before internal frames); English Age-of-Sail builds
// FRAME-FIRST (raise the skeleton, then plank it).
enum class BuildTradition { Roman, Viking, English };
const char* traditionName(BuildTradition t);
bool isFrameFirst(BuildTradition t);
// The ship's piece indices in the order they'd be placed on the stocks for `t`:
// keel first, then the posts, frames and planks in traditional order, deck,
// spars, fittings and rigging. Reveal them in order to watch the hull assemble.
std::vector<int> buildOrder(const Ship& ship, BuildTradition t);
// Ordered, human-readable build steps for `t` (with per-tradition joinery flavor).
std::vector<std::string> buildSequence(BuildTradition t);
// Index into buildSequence for the next piece, or -1 after the final piece.
int buildStep(const Ship& ship, BuildTradition t, int placed);

// --- Difficulty zones: a shifting-level sea map -----------------------------
// The open sea is banded into difficulty LEVELS by distance from the home
// harbour: a combat-free truce ring (level 0), then successive danger bands of
// rising level outward. Bands OVERLAP slightly at their frontier, so a tougher
// ship from the next band out can prowl a little way into the calmer territory
// (you meet the odd heavy near a border). See decisions in next-steps.md.
struct ZoneMap {
    double harborX = 0.0, harborZ = 0.0; // home port centre (safe waters)
    double safeRadius = 95.0;            // level 0: no combat inside this ring
    double bandWidth  = 260.0;          // radial width of each danger band
    double overlap    = 60.0;           // how far a higher band's ships reach inward
    int    maxLevel   = 6;               // deepest danger band
};

// Base danger level at a world point (0 = safe harbour, rising outward).
int zoneLevel(const ZoneMap& m, double x, double z);

// The level of an enemy that spawns at (x,z): usually the base level, but inside
// the overlap strip just inward of a frontier a `roll` in [0,1) can bump it one
// level higher — a heavy from the next zone out, spilling into softer waters.
// Returns 0 in the safe ring (spawn nothing there).
int spawnLevel(const ZoneMap& m, double x, double z, double roll);

// A short flavour name for a danger level (Sloop .. Flagship).
const char* zoneShipName(int level);

// An enemy ShipConfig scaled to a danger level: bigger, more guns, tougher as
// the level rises. Level <= 1 is the light raider; the reference sloop is L0.
ShipConfig enemyConfigForLevel(int level);

std::vector<TestResult> runSelfTest();

} // namespace sea
