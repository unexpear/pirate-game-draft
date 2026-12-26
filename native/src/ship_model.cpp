// Sea Trial — native ship model (Milestone 0). Public domain (The Unlicense).
#include "ship_model.hpp"
#include "plank.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string_view>

namespace sea {

namespace {

constexpr double PI = 3.14159265358979323846;

double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }
double lerp(double a, double b, double t) { return a + (b - a) * t; }

// FNV-1a-ish hash matching the spike's seededHash (Math.imul + >>> 0 semantics
// map to uint32_t wraparound).
uint32_t seededHash(const std::string& seed) {
    uint32_t h = 2166136261u;
    for (char c : seed) {
        h ^= static_cast<uint32_t>(static_cast<unsigned char>(c));
        h = h * 16777619u;
    }
    return h;
}

// Canonical double formatting with full round-trip precision, so
// deserialize(serialize(x)) is bit-exact and re-serialization is idempotent.
std::string d2s(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

std::string pad3(int n) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%03d", n);
    return buf;
}

bool hasCode(const std::vector<Issue>& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}

} // namespace

double materialDensity(const std::string& key) {
    if (key == "pine") return 430.0;
    if (key == "teak") return 650.0;
    return 700.0; // oak / default
}

namespace {
constexpr double stemRake = 0.42;
constexpr double sternRake = 0.20;
constexpr double keelLevel = -0.55; // fraction of moulded depth
constexpr double keelHalf = 0.09;
constexpr double deckLevel = 0.03;
constexpr double deckThickness = 0.08;
constexpr double defaultBilge = 0.67;

int frameCount(double length) {
    return std::max(5, static_cast<int>(std::round(length / 1.4)));
}

BeamStations limitedStations(BeamStations values) {
    for (size_t i = 0; i < values.size(); ++i) {
        values[i] = std::isfinite(values[i]) ? clampd(values[i], stationMin[i], stationMax[i])
                                             : defaultStations[i];
    }
    return values;
}

// Map the original half-breadth curve through one shoulder and the widest
// frame on each end. Two cubic Hermite segments share a harmonic-mean slope
// at the shoulder. Both ends meet with zero slope at the widest frame.
double fullness(const BeamStations& stations, double u) {
    if (u <= 0 || u >= 1) return 0;
    const double x = std::sin(PI * std::pow(u, 0.82));
    const int i = u < stationU[1] ? 0 : 2;
    const double knot = defaultStations[i];
    const double rising = stations[i] / knot;
    const double falling = (stations[1] - stations[i]) / (1 - knot);
    const double slope = 2 * rising * falling / (rising + falling);
    if (x <= knot) {
        const double t = x / knot;
        return rising * x + (slope - rising) * x * t * (t - 1);
    }
    const double t = (1 - x) / (1 - knot);
    return stations[1] - falling * (1 - x) + (slope - falling) * (x - knot) * t * t;
}

double halfBreadth(double width, const BeamStations& stations, double u) {
    return lerp(0.10, width * 0.47, fullness(stations, u));
}

bool frameGrid(const std::vector<Rib>& ribs, double length) {
    if (ribs.size() < 5 || ribs.size() > 20 || !(length > 0) ||
        ribs.front().u != 0 || ribs.back().u != 1 ||
        ribs.front().breadth != 0 || ribs.back().breadth != 0) return false;
    for (size_t i = 0; i < ribs.size(); ++i) {
        const auto& frame = ribs[i];
        if (!(frame.bilge >= 0.35 && frame.bilge <= 0.80)) return false;
        if (i && !((frame.u - ribs[i-1].u) * length >= 0.35 - 1e-9)) return false;
        if (i && i+1 < ribs.size() && !(frame.breadth >= 0.12 && frame.breadth <= 1)) return false;
    }
    return true;
}

// Fair a curve between actual frame locations. Shared slopes give a smooth
// joint even at unequal spacing. At a local peak or hollow the tangent is
// flat so neither width nor bilge can overshoot the adjoining frames.
double fair(const std::vector<Rib>& ribs, double u, double Rib::*value) {
    if (u <= 0) return ribs.front().*value;
    if (u >= 1) return ribs.back().*value;
    size_t i = 0;
    while (ribs[i+1].u < u) ++i;
    auto span = [&](size_t k) { return ribs[k+1].u - ribs[k].u; };
    auto slope = [&](size_t k) { return (ribs[k+1].*value - ribs[k].*value) / span(k); };
    auto tangent = [&](size_t k) {
        if (k == 0 || k+1 == ribs.size()) return slope(i);
        const double a = slope(k-1), b = slope(k);
        if (a*b <= 0) return 0.0;
        const double w = 2*span(k) + span(k-1), v = span(k) + 2*span(k-1);
        return (w + v) / (w/a + v/b);
    };
    const double t = (u - ribs[i].u) / span(i);
    return lerp(ribs[i].*value, ribs[i+1].*value, t*t*(3 - 2*t))
         + t*(1 - t)*span(i)*((1 - t)*tangent(i) - t*tangent(i+1));
}

double breadthAt(const Ship& ship, double u) {
    if (frameGrid(ship.ribs, ship.bounds.length))
        return lerp(0.10, ship.bounds.width * 0.47, fair(ship.ribs, u, &Rib::breadth));
    return halfBreadth(ship.bounds.width, ship.beamStations, u);
}

double localBilge(const Ship& ship, double u) {
    return frameGrid(ship.ribs, ship.bounds.length) ? fair(ship.ribs, u, &Rib::bilge) : ship.bilge;
}

// Sample spacing and length cancel in the ratio to the stock deck area.
double deckAreaScale(const Ship& ship) {
    double area = 0, stock = 0;
    constexpr int samples = 64;
    for (int i = 0; i < samples; ++i) {
        const double u = lerp(0.15, 0.81, (i + 0.5) / samples);
        area += breadthAt(ship, u);
        stock += halfBreadth(ship.bounds.width, defaultStations, u);
    }
    return area / stock;
}
} // namespace

bool validRibs(const ShipConfig& cfg) {
    return cfg.ribs.empty() || frameGrid(cfg.ribs, cfg.length);
}

std::vector<Rib> ribLayout(const ShipConfig& cfg) {
    if (frameGrid(cfg.ribs, cfg.length)) return cfg.ribs;
    const int count = frameCount(cfg.length);
    std::vector<Rib> frames;
    frames.reserve(count);
    const auto stations = limitedStations(cfg.beamStations);
    for (int i = 0; i < count; ++i) {
        const double u = double(i) / (count - 1);
        const double b = i == 0 || i == count-1 ? 0 : std::max(0.12, fullness(stations, u));
        frames.push_back({u, b, cfg.bilge});
    }
    return frames;
}

double bilgeAt(const ShipConfig& cfg, double u) {
    return frameGrid(cfg.ribs, cfg.length) ? fair(cfg.ribs, u, &Rib::bilge) : cfg.bilge;
}

double halfBeamAt(const ShipConfig& cfg, double u) {
    if (frameGrid(cfg.ribs, cfg.length))
        return lerp(0.10, cfg.width * 0.47, fair(cfg.ribs, u, &Rib::breadth));
    return halfBreadth(cfg.width, limitedStations(cfg.beamStations), u);
}

namespace {
Vec3 seamPoint(const Ship& ship, double u, int edge, int side, double bilge) {
    // The garboard starts in the keel rabbet, the next two courses turn
    // the bilge, and the upper one rises vertically from deck to rail.
    const double reach[] = {0.0, bilge, 0.89 + 0.50 * (bilge - defaultBilge), 1.0, 1.0};
    constexpr double level[] = {keelLevel, -0.45, -0.25, -0.025, 0.225};
    constexpr double sheer[] = {0.0, 0.35, 0.70, 1.0, 1.0};
    u = clampd(u, 0, 1);
    edge = std::clamp(edge, 0, strakeCount);
    const double depth = ship.bounds.depth;
    const double half = breadthAt(ship, u);
    const double x = lerp(0.06, half, reach[edge]);
    const double y = depth * (level[edge] + 0.16 * (1 - std::sin(PI * u)) * sheer[edge]);
    // Blend the post rake into the outer quarters of the hull. At each
    // end all five seams terminate on the corresponding post centreline.
    const double aft = std::max(0.0, 1 - 4 * u), fore = std::max(0.0, 4 * u - 3);
    const double rake = fore * fore * std::tan(stemRake) - aft * aft * std::tan(sternRake);
    const double z = (u - 0.5) * ship.bounds.length + rake * (y - keelLevel * depth);
    return {side * x, y, z};
}

// The timber run around a frame changes with the bilge even if its width
// at the rail stays fixed. Use the same four slopes as the visible shell.
double girthScale(const Ship& ship, double u) {
    const double fullness = localBilge(ship, u);
    if (fullness == defaultBilge) return 1;
    auto girth = [&](double bilge) {
        Vec3 prev = seamPoint(ship, u, 0, 1, bilge);
        double arc = 0;
        for (int i = 1; i <= strakeCount; ++i) {
            const auto next = seamPoint(ship, u, i, 1, bilge);
            arc += std::hypot(next.x - prev.x, next.y - prev.y, next.z - prev.z);
            prev = next;
        }
        return arc;
    };
    return girth(fullness) / girth(defaultBilge);
}
} // namespace

Vec3 strakeEdge(const Ship& ship, double u, int edge, int side) {
    return seamPoint(ship, u, edge, side, localBilge(ship, u));
}

namespace {
constexpr int maxBays=19; // twenty stations including the posts

struct Span {
    double start=0, end=0;
    double at(double t) const { return std::lerp(start,end,t); }
};

int bayCount(double length, const std::vector<Rib>& ribs) {
    // The patrol flagship is 27.4 m, beyond the buildable keel limit.
    if (!(length>0 && length<=28)) return 0;
    return (frameGrid(ribs,length) ? int(ribs.size()) : frameCount(length))-1;
}

bool validBend(const PlankBend& b, int bays) {
    return b.bay>=0 && b.bay<bays && b.strake>=0 && b.strake<strakeCount &&
        (b.side==-1 || b.side==1) && std::abs(b.bow)<=maxBow && std::abs(b.twist)<=maxTwist;
}

Span boardSpan(const Ship& ship, int bay) {
    const int count=bayCount(ship.bounds.length,ship.ribs);
    if (bay<0 || bay>=count) return {};
    if (frameGrid(ship.ribs,ship.bounds.length)) return {ship.ribs[bay].u,ship.ribs[bay+1].u};
    return {double(bay)/count,double(bay+1)/count};
}

bool sameBoard(const PlankBend& a, const PlankBend& b) {
    return a.bay==b.bay && a.strake==b.strake && a.side==b.side;
}

PlankBend board(const std::vector<PlankBend>& bends,int bay,int row,int side) {
    const PlankBend key{bay,row,side};
    for (const auto& b : bends) if (sameBoard(b,key)) return b;
    return key;
}

// Both displacement and its first derivative vanish at each frame. Twist
// rotates the board across its width by easing one seam and pulling the
// other one in. Keep the inside edge on its own side, even near a post.
double offset(PlankBend bend, bool upper, double t) {
    const double arch=4*t*(1-t);
    return (bend.bow + (upper ? bend.twist : -bend.twist))*arch*arch;
}

Vec3 deflect(Vec3 p, PlankBend bend, bool upper, double t) {
    if (bend.bow || bend.twist)
        p.x=bend.side*std::max(0.055,std::abs(p.x)+offset(bend,upper,t));
    return p;
}

double distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);
}

Vec3 centre(Vec3 a,Vec3 b) {
    return {(a.x+b.x)/2,(a.y+b.y)/2,(a.z+b.z)/2};
}

double seamStep(const Ship& ship, PlankBend bend, bool upper, Vec3 point, double t) {
    if (upper && bend.strake==strakeCount-1) return 0; // free rail
    const auto adjacent=board(ship.bends,bend.bay,bend.strake+(upper?1:-1),bend.side);
    return std::abs(deflect(point,bend,upper,t).x-deflect(point,adjacent,!upper,t).x);
}

// Evaluate the shaped and fair centreline together, so an edited strip
// accounts for exactly the extra timber required by the new run.
PlankFit fitBoard(const Ship& ship, PlankBend bend, double* lengthRatio=nullptr) {
    PlankFit fit;
    const auto span=boardSpan(ship,bend.bay);
    if (span.end<=span.start || !validBend(bend,maxBays)) return fit;
    Vec3 last{}, lastFair{}, stern{};
    double fairLength=0, sag=0, deviation=0;
    for (int i=0;i<=plankSections;++i) {
        const double t=double(i)/plankSections;
        const auto lo=strakeEdge(ship,span.at(t),bend.strake,bend.side);
        const auto hi=strakeEdge(ship,span.at(t),bend.strake+1,bend.side);
        const auto fair=centre(lo,hi);
        const auto a=deflect(lo,bend,false,t), b=deflect(hi,bend,true,t);
        const auto pt=centre(a,b);
        if (i==0) stern=fair;
        else {
            fit.length+=distance(last,pt);
            fairLength+=distance(lastFair,fair);
        }
        if (i==plankSections/2) {
            sag=fair.x;
            fit.gap=std::max(seamStep(ship,bend,false,lo,t),seamStep(ship,bend,true,hi,t));
            deviation=std::max(std::abs(a.x-lo.x),std::abs(b.x-hi.x));
        }
        last=pt;
        lastFair=fair;
    }
    fit.nominal=bend.side*(sag-(stern.x+lastFair.x)/2);
    if (lengthRatio && fairLength>0) *lengthRatio=fit.length/fairLength;
    // Estimate additional outer-fibre strain from half the plank thickness
    // times midspan curvature (16 * offset / chord²). Stock boards are
    // assumed steamed to their fair shape. Wood allowances tune gameplay.
    const double chord=distance(stern,lastFair);
    const auto keel=std::find_if(ship.pieces.begin(),ship.pieces.end(),[](const Piece& p){return p.type=="keel";});
    const std::string_view wood=keel==ship.pieces.end() ? "oak" : keel->material.c_str();
    const double allowance=wood=="oak" ? 0.032 : wood=="pine" ? 0.028 : 0.024;
    const double strain=0.05*16*deviation/std::max(0.01,chord*chord);
    fit.strain=clampd(std::max((strain-allowance)/0.06,(fit.gap-0.04)/0.12),0,1);
    return fit;
}
} // namespace

PlankBend plankBend(const ShipConfig& plan, int bay, int strake, int side) {
    return board(plan.bends,bay,strake,side);
}

bool validBends(const ShipConfig& plan) {
    if (plan.bends.size()>2*maxBays*strakeCount) return false;
    std::array<bool,2*maxBays*strakeCount> seen{};
    const int bays=bayCount(plan.length,plan.ribs);
    for (const auto& b:plan.bends) {
        if (!validBend(b,bays)) return false;
        const auto slot=2*(b.bay*strakeCount+b.strake)+(b.side>0);
        if (seen[slot]) return false;
        seen[slot]=true;
    }
    return true;
}

bool setPlankBend(ShipConfig& plan, PlankBend bend, bool mirror) {
    if (!validBend(bend,bayCount(plan.length,plan.ribs))) return false;
    auto apply=[&](const PlankBend& b) {
        auto it=std::find_if(plan.bends.begin(),plan.bends.end(),[&](const auto& candidate) {
            return sameBoard(b,candidate);
        });
        if (b.bow==0 && b.twist==0) {
            if (it!=plan.bends.end()) plan.bends.erase(it);
        } else if (it==plan.bends.end()) plan.bends.push_back(b);
        else *it=b;
    };
    apply(bend);
    if (mirror) { bend.side=-bend.side; apply(bend); }
    return true;
}

void remapBends(ShipConfig& edited, const ShipConfig& old) {
    if (old.bends.empty()) return;
    const auto before=ribLayout(old), after=ribLayout(edited);
    if (before.size()==after.size()) return; // frames moved together with the boards
    edited.bends.clear();
    for (auto b:old.bends) {
        if (!validBend(b,int(before.size())-1)) continue;
        for (int i=0;i+1<int(after.size());++i) {
            if (std::abs(before[b.bay].u-after[i].u)>1e-9 ||
                std::abs(before[b.bay+1].u-after[i+1].u)>1e-9) continue;
            b.bay=i;
            edited.bends.push_back(b);
            break;
        }
    }
}

PlankFit plankFit(const Ship& ship, PlankBend bend) {
    return fitBoard(ship,bend);
}

std::array<Vec3, 4> plankCorners(const Ship& ship, const Piece& piece, int section) {
    const int side=piece.position.x<0 ? -1 : 1;
    const auto span=boardSpan(ship,piece.bay);
    if (piece.strake<0 || piece.strake>=strakeCount || span.end<=span.start ||
        section<0 || section>=plankSections) return {};
    const auto bend=board(ship.bends,piece.bay,piece.strake,side);
    auto point=[&](int step,bool upper) {
        const double t=double(step)/plankSections;
        return deflect(strakeEdge(ship,span.at(t),piece.strake+upper,side),bend,upper,t);
    };
    return {point(section,false),point(section+1,false),point(section+1,true),point(section,true)};
}

std::vector<Mast> mastLayout(const ShipConfig& cfg) {
    if (!cfg.hasSail) return {};
    if (!cfg.masts.empty()) return cfg.masts;
    return {{0.45, cfg.depth*0.9+6, starterSailWidth(cfg.width)}};
}

std::vector<Mast> mastLayout(const Ship& ship) {
    if (ship.systems.mast_count == 0) return {};
    if (!ship.masts.empty()) return ship.masts;
    return {{0.45, ship.bounds.depth*0.9+6, starterSailWidth(ship.bounds.width)}};
}

bool validMasts(const ShipConfig& cfg) {
    if (cfg.masts.size() > 4 || (!cfg.hasSail && !cfg.masts.empty())) return false;
    double prior = -1;
    for (const auto& m : cfg.masts) {
        if (!(m.u >= 0.20 && m.u <= 0.78 && m.height >= 4 && m.height <= 14 &&
              m.width >= 1.5 && m.width <= 10 && (m.u-prior)*cfg.length >= 1.10-1e-8 &&
              std::abs(m.u-0.25)*cfg.length >= 0.85-1e-8)) return false;
        prior = m.u;
    }
    return true;
}

ShipConfig configFromShip(const Ship& ship) {
    ShipConfig cfg;
    cfg.name = ship.display_name;
    cfg.length = ship.bounds.length;
    cfg.width = ship.bounds.width;
    cfg.depth = ship.bounds.depth;
    cfg.hasHelm = ship.systems.helm_count > 0;
    cfg.hasSail = ship.systems.sail_count > 0;
    cfg.cannonCount = ship.systems.cannon_count;
    cfg.cargoMass = ship.systems.cargo_mass;
    cfg.masts = ship.masts;
    cfg.paint = ship.paint;
    cfg.beamStations = ship.beamStations;
    cfg.bilge = ship.bilge;
    cfg.ribs = ship.ribs;
    cfg.bends = ship.bends;
    for (const auto& p : ship.pieces) {
        if (p.type == "keel") { cfg.material = p.material; break; }
    }
    return cfg;
}

Ship makeShipFromConfig(const ShipConfig& cfg) {
    const double density = materialDensity(cfg.material);
    const double length = cfg.length;
    const double width = cfg.width;
    const double depth = cfg.depth;
    const bool custom = frameGrid(cfg.ribs, length);
    const int ribCount = custom ? int(cfg.ribs.size()) : frameCount(length);
    const int bays = ribCount - 1;
    auto station = [&](int i) { return custom ? cfg.ribs[i].u : double(i) / bays; };

    Ship ship;
    ship.schema_version = 1;
    ship.ship_id = "test_sloop_001";
    ship.display_name = cfg.name.empty() ? "Test Sloop" : cfg.name;
    ship.created_by = "local";
    ship.build_version = "native-m0";
    ship.bounds = { length, width, depth, depth + 5.4 };
    ship.masts = cfg.masts;
    ship.paint = cfg.paint;
    ship.beamStations = limitedStations(cfg.beamStations);
    ship.bilge = std::isfinite(cfg.bilge) ? clampd(cfg.bilge, 0.35, 0.80) : defaultBilge;
    ship.ribs = cfg.ribs;
    ship.bends = cfg.bends;
    ship.systems.helm_count = cfg.hasHelm ? 1 : 0;
    ship.systems.sail_count = cfg.hasSail ? 1 : 0;
    ship.systems.mast_count = cfg.hasSail ? 1 : 0;
    ship.systems.cannon_count = cfg.cannonCount;
    ship.systems.cargo_mass = cfg.cargoMass;

    // Backbone: keel (the spine), then the stem (bow post) and sternpost (stern
    // post) rising from its ends. Everything else is framed/planked onto these.
    {
        Piece p;
        p.id = "keel_001";
        p.type = "keel";
        p.material = cfg.material;
        p.volume = length * 0.14 * 0.18;
        p.mass = p.volume * density;
        p.position = { 0, depth * keelLevel, 0 };
        p.bounds = { 2 * keelHalf, 2 * keelHalf, length };
        ship.pieces.push_back(p);
    }
    {
        // Stem: rises from the fore end of the keel and rakes forward.
        Piece p;
        p.id = "stem_001";
        p.type = "stem";
        p.material = cfg.material;
        p.volume = 0.22 * 0.30 * (depth * 1.4);
        p.mass = p.volume * density;
        const double rise = depth * 1.04;
        p.position = { 0, depth * keelLevel + rise / 2, length * 0.5 + rise / 2 * std::tan(stemRake) };
        p.rotation = { -stemRake, 0, 0 };
        p.bounds = { 0.22, rise / std::cos(stemRake), 0.30 };
        ship.pieces.push_back(p);
    }
    {
        // Sternpost: rises near-vertically from the aft end of the keel.
        Piece p;
        p.id = "sternpost_001";
        p.type = "sternpost";
        p.material = cfg.material;
        p.volume = 0.24 * 0.32 * (depth * 1.3);
        p.mass = p.volume * density;
        const double rise = depth * 1.04;
        p.position = { 0, depth * keelLevel + rise / 2, -length * 0.5 - rise / 2 * std::tan(sternRake) };
        p.rotation = { sternRake, 0, 0 };
        p.bounds = { 0.24, rise / std::cos(sternRake), 0.32 };
        ship.pieces.push_back(p);
    }

    // Stations run from stern to bow. The planking converges onto the posts.
    auto breadth = [&](double u) { return breadthAt(ship, u); };
    auto sheerAt = [&](double u) { return depth * 0.16 * (1.0 - std::sin(PI * u)); };
    const double deckY = depth * deckLevel;
    const double deckUnderside = deckY - deckThickness * 0.5;

    // Ribs
    for (int i = 0; i < ribCount; ++i) {
        const double u = station(i);
        const double z = lerp(-length / 2, length / 2, u);
        const double fraction = custom ? cfg.ribs[i].breadth : fullness(ship.beamStations, u);
        const double ribWidth = width * (0.10 + 0.82 * fraction);
        Piece p;
        p.id = "rib_" + pad3(i + 1);
        p.type = "rib";
        p.material = cfg.material;
        p.volume = ribWidth * depth * 0.014 * girthScale(ship, u);
        p.mass = p.volume * density;
        // The solid rib proxy supports the deck from below. Keep the lower
        // edge on the hull curve and the timber mass independent of the box.
        const double baseY = -depth * (0.16 + 0.375) + sheerAt(u);
        p.position = { 0, (baseY + deckUnderside) * 0.5, z };
        p.bounds = { 2.0 * breadth(u) - 0.12, deckUnderside - baseY, 0.07 };
        ship.pieces.push_back(p);
    }

    // Lay one continuous strake at a time, taking matching boards from
    // port and starboard at each frame. Preserve the stock timber budget
    // while accounting for the longer run around a fuller set of frames.
    for (int row = 0; row < strakeCount; ++row) {
        for (int bay = 0; bay < bays; ++bay) {
            const double u = station(bay), v = station(bay + 1);
            const double run = length * (v-u);
            const double stockDx = halfBreadth(width, defaultStations, v) - halfBreadth(width, defaultStations, u);
            const double stretch = std::hypot(run, breadth(v) - breadth(u)) / std::hypot(run, stockDx);
            const double girth = girthScale(ship, (u + v) / 2);
            for (int side : {-1, 1}) {
                Piece p;
                p.id = std::string("plank_") + (side > 0 ? "starboard_" : "port_") +
                       std::to_string(row + 1) + "_" + pad3(bay + 1);
                p.type = "plank";
                p.strake = row;
                p.bay = bay;
                p.material = cfg.material;
                p.volume = run * depth * 0.04 * stretch * girth / strakeCount;
                const auto bend=board(ship.bends,bay,row,side);
                if (bend.bow || bend.twist) {
                    double ratio=1;
                    fitBoard(ship,bend,&ratio);
                    p.volume*=ratio;
                }
                p.mass = p.volume * density;
                // A local box describes the plank for selection. The actual
                // surface curves through the exact shared seams in plankCorners.
                const auto a = centre(strakeEdge(ship, u, row, side), strakeEdge(ship, u, row + 1, side));
                const auto b = centre(strakeEdge(ship, v, row, side), strakeEdge(ship, v, row + 1, side));
                const auto lo = deflect(strakeEdge(ship, (u + v) / 2, row, side),bend,false,0.5);
                const auto hi = deflect(strakeEdge(ship, (u + v) / 2, row + 1, side),bend,true,0.5);
                const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
                p.position = centre(lo, hi);
                p.rotation = {std::atan2(dy, dz), std::atan2(-dx, std::hypot(dy, dz)),
                              std::atan2(hi.x - lo.x, hi.y - lo.y)};
                p.bounds = {0.10, std::hypot(hi.x - lo.x, hi.y - lo.y, hi.z - lo.z), std::hypot(dx, dy, dz)};
                ship.pieces.push_back(p);
            }
        }
    }

    // Deck
    {
        const double deckScale = deckAreaScale(ship);
        const double deckVolume = length * width * 0.026 * deckScale;
        Piece p;
        p.id = "deck_001";
        p.type = "deck";
        p.material = cfg.material;
        p.volume = deckVolume;
        p.mass = deckVolume * density;
        p.position = { 0, deckY, -length * 0.02 };
        // One walkable deck envelope. Rendered boards and footsteps taper
        // with the actual planks inside this maximum beam.
        double widest = breadth(stationU[1]);
        if (custom) {
            widest = std::max(breadth(0.15),breadth(0.81));
            for (const auto& frame : ship.ribs)
                if (frame.u > 0.15 && frame.u < 0.81)
                    widest = std::max(widest,breadth(frame.u));
        }
        p.bounds = { 2 * widest, deckThickness, length * 0.66 };
        ship.pieces.push_back(p);
    }

    // Each mast is stepped at its own station. Only the forward mast
    // carries a jib, and the stays between masts brace the intervening bays.
    const auto rig = mastLayout(cfg);
    ship.systems.mast_count = ship.systems.sail_count = int(rig.size());
    const double gunY = deckY + 0.4;
    auto fit = [&](const std::string& id, const std::string& type, const std::string& mat,
                   Vec3 pos, Vec3 rot, Vec3 bnd, double vol) {
        Piece p; p.id = id; p.type = type; p.material = mat;
        p.volume = vol; p.mass = vol * materialDensity(mat);
        p.position = pos; p.rotation = rot; p.bounds = bnd;
        ship.pieces.push_back(p);
    };
    auto mastZ = [&](const Mast& mast) { return length * (mast.u - 0.5); };
    if (!rig.empty()) {
        for (size_t i = 0; i < rig.size(); ++i) {
            const auto& mast = rig[i];
            fit("mast_" + pad3(int(i)+1), "mast", "pine",
                {0,deckY + mast.height/2,mastZ(mast)}, {}, {0.32,mast.height,0.32}, 0.06*mast.height/8.52);
        }
        const double lb = length * 0.42, rake = 0.33;
        const double rise = lb * std::sin(rake), reach = lb * std::cos(rake);
        const double heelZ = length * 0.45;
        fit("bowsprit_001", "bowsprit", "pine",
            {0,gunY+rise/2,heelZ+reach/2}, {rake,0,0}, {0.26,0.26,lb}, 0.04);

        auto stay = [&](const std::string& id,double y0,double z0,double y1,double z1) {
            const double size = std::hypot(y1-y0,z1-z0);
            fit(id, "line", "hemp", {0,(y0+y1)/2,(z0+z1)/2},
                {std::atan2(z0-z1,y1-y0),0,0}, {0.06,size,0.06}, 0.01);
        };
        stay("forestay",gunY+rise,heelZ+reach,deckY+rig.back().height,mastZ(rig.back()));
        stay("backstay",gunY,-length/2,deckY+rig.front().height,mastZ(rig.front()));
        for (size_t i = 0; i < rig.size(); ++i) {
            const auto& mast = rig[i];
            const double top = deckY + mast.height, z = mastZ(mast);
            const std::string suffix = i == 0 ? "" : "_" + pad3(int(i)+1);
            if (i > 0) {
                const auto& aft = rig[i-1];
                stay("stay"+suffix,deckY+0.62*aft.height,mastZ(aft),top,z);
            }
            const double arm = std::max(0.16, breadth(mast.u)-0.04);
            // Land the sheets on deck between this mast and its aft neighbour.
            const double run = std::min(length*0.24, i==0 ? length*(mast.u-0.165) :
                                        0.70*(z-mastZ(rig[i-1])));
            const double sheetX = std::max(0.08,breadth(mast.u-run/length)-0.15);
            const double high = deckY+std::min(2.4,mast.height*0.5), low = deckY+0.16;
            for (int side : {-1,1}) {
                const std::string port = (side<0 ? "p" : "s") + suffix;
                fit("shroud_"+port, "line", "hemp", {side*arm/2,(gunY+top)/2,z},
                    {0,0,-side*std::atan2(arm,top-gunY)}, {0.055,std::hypot(arm,top-gunY),0.055}, 0.01);
                fit("sheet_"+port, "line", "hemp", {side*sheetX,(high+low)/2,z-run/2},
                    {-std::atan2(run,high-low),0,0}, {0.05,std::hypot(run,high-low),0.05}, 0.01);
                fit("block_s"+port, "block", "oak", {side*sheetX,low,z-run}, {}, {0.26,0.32,0.26}, 0.005);
            }
            const double offset = std::min(0.35, arm-0.14);
            fit("halyard"+suffix, "line", "hemp", {offset,(deckY+0.3+top)/2,z}, {},
                {0.05,mast.height-0.3,0.05}, 0.01);
            fit("block_foot"+suffix, "block", "oak", {offset,gunY,z}, {}, {0.28,0.34,0.28}, 0.005);
            fit("block_head"+suffix, "block", "oak", {0,top-0.2,z}, {}, {0.30,0.36,0.30}, 0.005);
        }
    }
    if (cfg.hasHelm) {
        fit("helm_001", "helm", cfg.material, { 0, deckY + 0.7, -length * 0.25 }, {}, { 0.94, 1.3, 0.22 }, 0.03);
        // Find the nearest free winch station. A tightly packed deck can
        // use a smaller drum between the timbers instead of clipping them.
        const double fullSize = std::min(0.9,length*0.09);
        double drum = fullSize, capZ = -length*0.12;
        if (!cfg.masts.empty() || !cfg.ribs.empty()) {
            double bestCost = 1e6;
            for (int i = 0; i <= 100; ++i) {
                const double u = 0.30 + 0.005*i;
                const double z = (u-0.5)*length;
                double radius = std::min({fullSize/2,breadth(u)-0.08,(0.81-u)*length,
                                          (u-0.25)*length-0.48});
                for (const auto& mast : rig)
                    radius = std::min(radius,std::abs(z-mastZ(mast))-0.20);
                if (radius < 0.14) continue;
                const double cost = std::abs(u-0.38)*length + (fullSize-2*radius)*5
                                  + (std::abs(u-0.62)*length < radius+0.3 ? length : 0);
                if (cost < bestCost) { bestCost=cost; drum=radius*2; capZ=z; }
            }
        }
        fit("capstan_001", "capstan", cfg.material, {0,deckY+0.5,capZ}, {}, {drum,1.0,drum}, 0.04);
    }

    return ship;
}

namespace {
// Supplement the timber and rope pieces with yards, sails, hardware and
// fittings. Damage takes canvas out of service without removing its mass.
double canvasArea(const Mast& m) { return 0.76 * m.height * m.width; }

struct RigLoad {
    double mass = 0;
    double aboveDeck = 0; // first mass moment above deck
    double foreAft = 0;   // first mass moment about midships
};

RigLoad rigLoad(const Ship& ship) {
    const double wheel = ship.systems.helm_count * 45.0;
    RigLoad result{wheel, wheel * 0.65, -wheel * 0.25 * ship.bounds.length};
    for (const auto& m : mastLayout(ship)) {
        const double spars = 220.0 * m.height / 8.52;
        const double sail = ship.systems.sail_count ? 160.0 * canvasArea(m) / (8.52 * 5.8 * 0.76) : 0;
        result.mass += spars + sail;
        result.aboveDeck += (spars * 0.38 + sail * 0.52) * m.height;
        result.foreAft += (spars + sail) * (m.u - 0.5) * ship.bounds.length;
    }
    return result;
}

Stats weigh(const Ship& ship, double capacity) {
    Stats s;
    double structure = 0, lost = 0, total = 0, damaged = 0;
    for (const auto& p : ship.pieces) {
        const double vol = std::max(0.0, p.volume);
        total += vol;
        damaged += vol * clampd(p.damage,0.0,1.0);
        if (p.type == "plank" || p.type == "keel" || p.type == "rib" || p.type == "stem" || p.type == "sternpost") {
            structure += vol;
            lost += vol * clampd(p.damage, 0.0, 1.0);
        }
        s.hullMass += std::max(0.0, p.mass);
        if (p.damage < 1.0) s.healthyPieces++;
    }
    s.pieceCount = static_cast<int>(ship.pieces.size());
    s.cargoMass = ship.systems.cargo_mass;
    s.cannonMass = ship.systems.cannon_count * 2 * 180.0; // two matching light guns per station
    s.rigMass = rigLoad(ship).mass;
    s.crewMass = 240.0;
    s.mass = s.hullMass + s.cargoMass + s.cannonMass + s.rigMass + s.crewMass;
    // The shell encloses air up to deck level. A breach admits much more
    // water than the volume of the board itself. The 10% breach threshold
    // approximates progressive flooding in a short encounter.
    s.damageRatio = total > 0 ? damaged / total : 1.0;
    const double breach = structure > 0 ? lost / structure : 1.0;
    s.maxVolume = capacity;
    s.activeVolume = capacity * std::max(0.0, 1.0 - breach / 0.10);
    s.buoyancyScore = s.activeVolume * WATER_DENSITY;
    s.floatMargin = s.buoyancyScore - s.mass;
    s.submergedRatio = s.buoyancyScore > 0 ? clampd(s.mass / s.buoyancyScore, 0.0, 1.5) : 1.5;
    s.sinking = s.floatMargin <= 0;
    return s;
}
} // namespace

ValidationResult validateShip(const Ship& ship) {
    ValidationResult r;
    r.stats = getShipStats(ship);
    const Stats& stats = r.stats;
    const Bounds& b = ship.bounds;

    auto err = [&](const char* c, const char* m) { r.errors.push_back({ c, m }); };
    auto warn = [&](const char* c, const char* m) { r.warnings.push_back({ c, m }); };

    if (ship.schema_version != 1) err("BAD_SCHEMA", "schema_version must be 1.");
    if (ship.beamStations != limitedStations(ship.beamStations))
        err("BAD_STATIONS", "Rib widths must be within the frame limits.");
    if (!(ship.bilge >= 0.35 && ship.bilge <= 0.80))
        err("BAD_BILGE", "Bilge fullness must be between 35% and 80%.");
    if (ship.pieces.empty()) err("NO_PIECES", "Ship must contain pieces.");
    if (ship.systems.helm_count < 1) err("MISSING_HELM", "Ship needs a helm.");
    if (ship.systems.sail_count < 1) err("MISSING_SAIL", "Ship needs a sail.");
    if (stats.mass <= 0) err("BAD_MASS", "Ship mass must be positive.");
    if (stats.maxVolume <= 0) err("BAD_VOLUME", "Ship volume must be positive.");
    if (stats.floatMargin <= 0) err("DOES_NOT_FLOAT", "Ship must float when loaded.");
    if (stats.pieceCount > 240) err("PIECE_CAP", "The yard supports up to 240 parts.");
    const auto plan=configFromShip(ship);
    if (!validBends(plan)) err("BAD_BEND","Check board positions, duplicate bends and bend limits.");
    if (!validMasts(plan))
        err("MAST_LAYOUT", "Keep masts 1.10 m apart and 0.85 m clear of the wheel.");
    const int spars = int(std::count_if(ship.pieces.begin(),ship.pieces.end(),
        [](const Piece& p) { return p.type == "mast"; }));
    if (spars != ship.systems.mast_count || spars != ship.systems.sail_count ||
        (!ship.masts.empty() && spars != int(ship.masts.size()))) err("MAST_COUNT", "Step every mast before launching.");
    if (!ship.ribs.empty() && ship.systems.helm_count && strakeEdge(ship,0.25,strakeCount,1).x < 0.54)
        err("HELM_WIDTH", "Widen the stern at the wheel to at least 1.08 m.");
    for (const auto& m : mastLayout(ship)) {
        if (m.u >= 0.20 && m.u <= 0.78 && strakeEdge(ship,m.u,strakeCount,1).x < 0.32) {
            err("MAST_WIDTH", "Widen the frame under the mast or move the mast along the keel.");
            break;
        }
    }
    if (!(b.length > 0 && b.length <= 26 && b.width > 0 && b.width <= 9 && b.depth > 0 && b.height <= 10)) err("BOUNDS_CAP", "Prototype ship is too large.");

    const bool custom = frameGrid(ship.ribs, b.length);
    if (!ship.ribs.empty() && !custom)
        err("BAD_RIBS", "Use 5 to 20 frames, spaced at least 35 cm apart between the posts.");
    const int bays = custom ? int(ship.ribs.size())-1 :
                     b.length > 0 && b.length <= 26 ? frameCount(b.length)-1 : 0;
    std::vector<bool> sealed(bays*strakeCount*2);
    bool modern = false, hasPlank = false;
    for (const auto& p : ship.pieces) {
        if (p.type == "plank") hasPlank = true;
        if (p.id.empty()) err("BAD_ID", "Every piece needs an id.");
        if (p.strake != -1 || p.bay != -1) {
            if (p.type != "plank" || p.strake < 0 || p.strake >= strakeCount || p.bay < 0 ||
                p.bay >= bays) err("BAD_PLANK", "Plank lies outside the frame grid.");
            else {
                modern = true;
                const int slot = (p.strake*bays + p.bay)*2 + int(p.position.x > 0);
                if (sealed[slot]) err("DUPLICATE_PLANK", "Two planks occupy the same bay.");
                sealed[slot] = true;
            }
        }
        if (!std::isfinite(p.volume) || p.volume <= 0) err("BAD_VOLUME", "Piece has invalid volume.");
        if (!std::isfinite(p.mass) || p.mass <= 0) err("BAD_MASS", "Piece has invalid mass.");
    }

    if (!hasPlank || (modern && std::find(sealed.begin(),sealed.end(),false) != sealed.end()))
        err("OPEN_SHELL", "A strake has a gap. Fit the missing plank before launching.");
    if (stats.floatMargin > 0 && stats.floatMargin < stats.mass * 0.18)
        warn("LOW_FLOAT_MARGIN", "Ship floats, but spare buoyancy is low.");
    if (b.width / std::max(1.0, b.length) < 0.24)
        warn("NARROW_HULL", "Narrow hull may be unstable.");
    if (stats.damageRatio > 0.05)
        warn("HIGH_DAMAGE", "Damage has removed major buoyancy.");

    r.valid = r.errors.empty();
    return r;
}

std::vector<Wave> makeWaveField(const std::string& seed) {
    const uint32_t base = seededHash(seed);
    auto rnd = [&](int n) {
        double x = std::sin(static_cast<double>(base) + n * 999.331) * 10000.0;
        return x - std::floor(x);
    };
    // Six trains with NON-HARMONIC wavelengths and directions SPREAD around a
    // dominant swell — so crests don't line up on a lattice (the "tiled grid"
    // read). A long dominant swell plus shorter cross-chop. { dir, amplitude,
    // wavelength, speed, phase }. Total amplitude ~1.07 (a modest sea).
    return {
        { 0.35 + rnd(1) * 0.15,  0.40, 22.7, 1.05, rnd(2)  * PI * 2 }, // long dominant swell
        { 0.05 + rnd(3) * 0.20,  0.26, 15.3, 1.35, rnd(4)  * PI * 2 },
        { 0.85 + rnd(5) * 0.20,  0.17, 10.1, 1.70, rnd(6)  * PI * 2 }, // cross chop
        { 0.20 + rnd(7) * 0.25,  0.11,  6.7, 2.10, rnd(8)  * PI * 2 },
        { 1.15 + rnd(9) * 0.30,  0.075, 4.3, 2.50, rnd(10) * PI * 2 },
        { 0.55 + rnd(11) * 0.30, 0.05,  2.9, 3.00, rnd(12) * PI * 2 },
    };
}

WaterSample sampleWater(const std::vector<Wave>& waves, double x, double z, double t) {
    double height = 0, dx = 0, dz = 0, verticalRate = 0;
    for (const auto& w : waves) {
        const double dirX = std::cos(w.direction);
        const double dirZ = std::sin(w.direction);
        const double k = (PI * 2) / w.wavelength;
        const double f = k * (dirX * x + dirZ * z) + w.phase + t * w.speed;
        const double s = std::sin(f);
        const double c = std::cos(f);
        // Second-order Stokes profile, mirrored in vs_water.sc. The harmonic
        // sin(f)^2 - 1/2 sharpens crests without changing mean sea level or
        // peak-to-trough height. Limit steepness to prevent secondary crests.
        const double ak = w.amplitude * k;
        const double steepness = clampd(ak, -0.4, 0.4);
        height += w.amplitude * (s + steepness * (s * s - 0.5));
        const double derivative = w.amplitude * c * (1.0 + 2.0 * steepness * s);
        dx += dirX * k * derivative;
        dz += dirZ * k * derivative;
        verticalRate += w.speed * derivative;
    }
    return { height, dx, dz, verticalRate };
}

FloatPose computeFloatPose(const Ship& ship, const std::vector<Wave>& waves, double t,
                           double worldX, double worldZ, double heading, const HullProfile* profile) {
    // Tier-2 3x3 sample grid over the ship's footprint, placed at the ship's
    // world position and rotated by heading so it stays consistent with the
    // scrolling ocean as the ship sails.
    const auto hull = profile ? *profile : bakeHullProfile(ship);
    const double halfW = hull.waterlineBeam * 0.38;
    const double halfL = hull.waterlineLength * 0.42;
    const double xs[3] = { -halfW, 0.0, halfW };
    const double zs[3] = { -halfL, 0.0, halfL };
    const double ch = std::cos(heading);
    const double sh = std::sin(heading);

    double sum = 0, front = 0, rear = 0, left = 0, right = 0;
    int fc = 0, rc = 0, lc = 0, rr = 0;
    for (double lx : xs) {
        for (double lz : zs) {
            const double wx = worldX + (lx * ch + lz * sh);
            const double wz = worldZ + (-lx * sh + lz * ch);
            const double h = sampleWater(waves, wx, wz, t).height;
            sum += h;
            if (lz > 0) { front += h; ++fc; }
            if (lz < 0) { rear += h; ++rc; }
            if (lx < 0) { left += h; ++lc; }
            if (lx > 0) { right += h; ++rr; }
        }
    }
    const double avg = sum / 9.0;

    FloatPose p;
    p.heaveY = avg - keelLevel * ship.bounds.depth + keelHalf - hull.draft;
    // Clamp trim so a steep swell rocks the hull without spearing the bow under
    // (a boat rides the wave; it doesn't dive into it).
    p.pitch = hull.trim + clampd(std::atan2(front / std::max(1, fc) - rear / std::max(1, rc), std::max(1.0, 2 * halfL)), -0.14, 0.14);
    // Positive heel leans the mast to starboard, lowering the starboard rail.
    p.heel = clampd(std::atan2(left / std::max(1, lc) - right / std::max(1, rr), std::max(1.0, 2 * halfW)), -0.22, 0.22);
    return p;
}

std::vector<Projectile> fireBroadside(const Ship& ship, int side,
                                      double sx, double sy, double sz,
                                      double heading, double muzzleSpeed) {
    const int n = ship.systems.cannon_count;
    if (n <= 0 || !(ship.bounds.length > 0)) return {};
    const double ch = std::cos(heading), sh = std::sin(heading);
    // Ship axes (in x,z): forward = (sin,cos), starboard = (cos,-sin).
    const double rx = ch, rz = -sh;   // starboard unit
    const double fx = sh, fz = ch;    // forward unit
    const double halfL = ship.bounds.length * 0.5;
    const int s = side >= 0 ? 1 : -1;
    std::vector<Projectile> shots;
    shots.reserve(n);
    for (int i = 0; i < n; ++i) {
        // Space the guns along the hull; vary elevation a touch for scatter.
        const double along = (n == 1) ? 0.0 : lerp(-halfL * 0.55, halfL * 0.55, i / double(n - 1));
        const double elev = 0.14 + 0.02 * std::sin(double(i) * 1.7); // ~8 deg
        const double ce = std::cos(elev), se = std::sin(elev);
        Projectile p;
        const double u = 0.5 + along / ship.bounds.length;
        const double muzzle = strakeEdge(ship,u,strakeCount,1).x + 0.61;
        p.x = sx + rx * s * muzzle + fx * along;
        p.y = sy + ship.bounds.depth*0.15 + 0.61*std::sin(elev);
        p.z = sz + rz * s * muzzle + fz * along;
        p.vx = rx * s * muzzleSpeed * ce;
        p.vz = rz * s * muzzleSpeed * ce;
        p.vy = muzzleSpeed * se;
        p.life = 4.0;
        p.alive = true;
        shots.push_back(p);
    }
    return shots;
}

void stepProjectiles(std::vector<Projectile>& shots, double dt) {
    constexpr double spentDepth = -2.5;
    for (auto& p : shots) {
        p.stepSeconds = 0;
        if (!p.alive) continue;
        if (p.life <= 0 || p.y <= spentDepth) { p.alive = false; continue; }
        if (dt <= 0) continue;
        // Keep the last part of a dying shot's flight available to resolveHits.
        double t = std::min(dt, p.life);
        if (p.y + (p.vy - 0.5 * GRAVITY * t) * t <= spentDepth) {
            t = (p.vy + std::sqrt(p.vy * p.vy + 2 * GRAVITY * (p.y - spentDepth))) / GRAVITY;
            p.alive = false;
        }
        p.stepSeconds = t;
        p.x += p.vx * t;
        p.y += (p.vy - 0.5 * GRAVITY * t) * t;
        p.z += p.vz * t;
        p.vy -= GRAVITY * t;
        p.life -= t;
        if (p.life <= 0.0) p.alive = false;
    }
}

namespace {

// Return the height of first contact with the yawed box. Times are relative
// to the current position, so the previous position is at -stepSeconds.
std::optional<double> impactHeight(const Bounds& hull, double tx, double ty, double tz,
                                   double heading, const Projectile& p) {
    double enter = -p.stepSeconds, leave = 0;
    auto clip = [&](double offset, double velocity, double halfSize) {
        if (std::fabs(velocity) < 1e-12) return std::fabs(offset) <= halfSize;
        double a = (-halfSize - offset) / velocity;
        double b = ( halfSize - offset) / velocity;
        if (a > b) std::swap(a, b);
        enter = std::max(enter, a);
        leave = std::min(leave, b);
        return enter <= leave;
    };
    const double dx = p.x - tx, dz = p.z - tz;
    const double ch = std::cos(heading), sh = std::sin(heading);
    if (!clip(dx * ch - dz * sh, p.vx * ch - p.vz * sh, hull.width * 0.5) ||
        !clip(dx * sh + dz * ch, p.vx * sh + p.vz * ch, hull.length * 0.5))
        return std::nullopt;

    // Inside the horizontal footprint the arc is concave down. A shot above
    // the box can only enter on its descent, one below it on its ascent.
    auto height = [&](double t) { return p.y + (p.vy - 0.5 * GRAVITY * t) * t; };
    const double vert = std::max(2.0, hull.depth);
    const double first = height(enter);
    if (first > ty + vert) {
        if (height(leave) <= ty + vert) return ty + vert;
    } else if (first < ty - vert) {
        if (height(clampd(p.vy / GRAVITY, enter, leave)) >= ty - vert) return ty - vert;
    } else return first;
    return std::nullopt;
}

} // namespace

bool pointInHull(const Ship& target, double tx, double ty, double tz, double heading,
                 double px, double py, double pz) {
    return impactHeight(target.bounds, tx, ty, tz, heading, Projectile{px, py, pz}).has_value();
}

void damageHull(Ship& ship, double amount) {
    // Flood the least-damaged intact plank (fallback: rib), so sustained fire
    // progressively drops buoyancy and founders the hull.
    Piece* best = nullptr;
    for (auto& p : ship.pieces) {
        if (p.damage >= 1.0) continue;
        if (p.type != "plank" && p.type != "rib") continue;
        if (!best || p.damage < best->damage) best = &p;
    }
    if (best) {
        // A conventional hit floods the same amount of timber after
        // subdividing two old panels into narrower strakes. The number of
        // visual segments within a board has no effect on impact damage.
        const double scale = best->strake >= 0 ? double(strakeCount) / 2 : 1;
        best->damage = clampd(best->damage + amount * scale, 0.0, 1.0);
    }
}

void damageRig(Ship& ship, double amount) {
    // Damage the mast (the rigging). A shot-up rig loses drive (see rigIntegrity).
    for (auto& p : ship.pieces)
        if (p.type == "mast" && p.damage < 1.0) { p.damage = clampd(p.damage + amount, 0.0, 1.0); return; }
}

double rigIntegrity(const Ship& ship) {
    double intact = 0, total = 0;
    size_t i = 0;
    for (const auto& part : ship.pieces) {
        if (part.type != "mast") continue;
        const double area = i < ship.masts.size() ? canvasArea(ship.masts[i]) : 1.0;
        ++i;
        intact += area * (1.0 - clampd(part.damage, 0.0, 1.0));
        total += area;
    }
    return total > 0 ? clampd(intact / total, 0.0, 1.0) : 1.0;
}

double tackleAdvantage(int parts) {
    return parts < 1 ? 1.0 : double(parts);
}

int resolveHits(std::vector<Projectile>& shots, Ship& target,
                double tx, double ty, double tz, double heading, bool braced) {
    int hits = 0;
    for (auto& p : shots) {
        if (!p.alive && p.stepSeconds == 0) continue;
        const auto y = impactHeight(target.bounds, tx, ty, tz, heading, p);
        if (!y) continue;
        p.alive = false;
        p.stepSeconds = 0;
        ++hits;
        if (braced) continue;
        if (p.chain) {
            damageRig(target, 0.5);
            continue;
        }
        // The rig absorbs high shots until the mast is down. Never let a
        // destroyed mast shield the hull from a whole broadside indefinitely.
        if (*y > ty + target.bounds.depth * 0.55 && target.systems.mast_count > 0 && rigIntegrity(target) > 0)
            damageRig(target, 0.5);
        else damageHull(target, 0.34);
    }
    return hits;
}

AiOrders aiCaptain(double ex, double ez, double eHeading,
                   double ox, double oz, double engageRange, bool reloadReady) {
    AiOrders o;
    const double dx = ox - ex, dz = oz - ez;
    const double range = std::sqrt(dx * dx + dz * dz);
    // Bearing to the foe relative to our heading (forward = (sin,cos)).
    const double ch = std::cos(eHeading), sh = std::sin(eHeading);
    const double fwd = dx * sh + dz * ch;   // ahead(+) / astern(-)
    const double stb = dx * ch - dz * sh;   // starboard(+) / port(-)
    const double bearing = std::atan2(stb, fwd); // 0 = dead ahead
    const double absB = std::fabs(bearing);
    const double beam = PI * 0.5;

    // Sail: crowd on to close, ease to half sail once in the fight.
    o.sailTier = range > engageRange * 1.6 ? 2 : 1;

    if (range > engageRange) {
        // Pursue: point the bow at the foe.
        o.steer = bearing > 0.05 ? 1 : (bearing < -0.05 ? -1 : 0);
    } else {
        // In range: swing the foe onto the beam to present a broadside.
        if (absB < beam - 0.15) o.steer = bearing > 0 ? -1 : 1;
        else if (absB > beam + 0.15) o.steer = bearing > 0 ? 1 : -1;
        else o.steer = 0;
        // Fire the bearing side when roughly abeam, in range, and reloaded.
        if (reloadReady && std::fabs(absB - beam) < 0.5)
            o.fireSide = bearing > 0 ? 1 : -1;
    }
    return o;
}

double sailPower(double windAngleOffBowDeg) {
    double a = clampd(std::fabs(windAngleOffBowDeg), 0.0, 180.0);
    // Polar of boat-speed fraction vs wind angle off the bow. No-go zone near the
    // wind, peak on a reach (~110 deg), tapering to a slower dead run.
    struct Pt { double a, p; };
    static const Pt tbl[] = {
        { 0, 0.00 }, { 30, 0.00 }, { 43, 0.06 }, { 50, 0.42 }, { 60, 0.66 },
        { 75, 0.85 }, { 90, 0.95 }, { 110, 1.00 }, { 130, 0.94 },
        { 150, 0.80 }, { 170, 0.66 }, { 180, 0.62 },
    };
    const int n = int(sizeof(tbl) / sizeof(tbl[0]));
    if (a <= tbl[0].a) return tbl[0].p;
    for (int i = 1; i < n; ++i) {
        if (a <= tbl[i].a) {
            const double f = (a - tbl[i - 1].a) / (tbl[i].a - tbl[i - 1].a);
            return lerp(tbl[i - 1].p, tbl[i].p, f);
        }
    }
    return tbl[n - 1].p;
}

const char* traditionName(BuildTradition t) {
    switch (t) {
        case BuildTradition::Roman:  return "Roman (shell-first, carvel M&T)";
        case BuildTradition::Viking: return "Viking (shell-first, clinker rivets)";
        case BuildTradition::English: return "English Age-of-Sail (frame-first carvel)";
    }
    return "?";
}

bool isFrameFirst(BuildTradition t) { return t == BuildTradition::English; }

namespace {
// One guided step can cover many pieces. Fastening is part of laying each
// plank because this model has no separate nail or rivet pieces.
int pieceStep(const std::string& type, BuildTradition t) {
    if (type == "keel" || type == "stem" || type == "sternpost") return 0;
    if (type == "rib") return isFrameFirst(t) ? 1 : 2;
    if (type == "deck") return 3;
    if (type == "mast" || type == "bowsprit") return 4;
    if (type == "helm" || type == "capstan") return 5;
    if (type == "line" || type == "block") return 6;
    return isFrameFirst(t) ? 2 : 1; // planking
}
} // namespace

std::vector<int> buildOrder(const Ship& ship, BuildTradition t) {
    auto priority = [&](int i) {
        const auto& type = ship.pieces[i].type;
        return type == "keel" ? -1 : pieceStep(type, t);
    };
    std::vector<int> idx(ship.pieces.size());
    for (int i = 0; i < static_cast<int>(ship.pieces.size()); ++i) idx[i] = i;
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
        const int first = priority(a), second = priority(b);
        if (first != second) return first < second;
        const auto& p = ship.pieces[a];
        const auto& q = ship.pieces[b];
        if (p.strake != q.strake) return p.strake < q.strake;
        if (p.bay != q.bay) return p.bay < q.bay;
        return p.strake >= 0 && p.position.x < q.position.x;
    });
    return idx;
}

int buildStep(const Ship& ship, BuildTradition t, int placed) {
    if (placed < 0 || placed >= static_cast<int>(ship.pieces.size())) return -1;
    std::array<int, 7> counts{};
    for (const auto& p : ship.pieces) ++counts[pieceStep(p.type, t)];
    for (int i = 0; i < static_cast<int>(counts.size()); ++i) {
        if (placed < counts[i]) return i;
        placed -= counts[i];
    }
    return -1;
}

std::vector<std::string> buildSequence(BuildTradition t) {
    switch (t) {
        case BuildTradition::Roman: return {
            "Lay the keel, then the stem & sternpost",
            "Lay flush strakes with pegged mortise-and-tenon joints",
            "Shell now rigid - drop in the frames",
            "Fit the deck beams and lay the deck",
            "Step the mast and rig the bowsprit",
            "Fit out (helm, capstan)",
            "Reeve the rigging - stays, shrouds, halyards & sheets through the blocks",
        };
        case BuildTradition::Viking: return {
            "Lay the T-keel, scarf on stem & sternpost",
            "Overlap each strake and clench the rivets over iron roves",
            "Lash the ribs to cleats on the finished shell",
            "Add the crossbeams and lay the deck",
            "Step the mast in the kerling and rig the bowsprit",
            "Fit out (helm, capstan)",
            "Reeve the rigging - stays, shrouds, halyards & sheets through the blocks",
        };
        case BuildTradition::English: return {
            "Scarph the keel and step the stem & sternpost",
            "Raise the floors, futtocks & top timbers (frames)",
            "Fasten flush planks to the frames with treenails and iron",
            "Fit the keelson, deck beams and knees, then lay the deck",
            "Step the mast and rig the bowsprit",
            "Fit out (helm, capstan)",
            "Reeve the rigging - stays, shrouds, halyards & sheets through the blocks",
        };
    }
    return {};
}

bool keepOutsideCircle(double& px, double& pz, double cx, double cz, double radius) {
    const double dx = px - cx, dz = pz - cz;
    const double d = std::sqrt(dx * dx + dz * dz);
    if (d >= radius) return false;      // already clear
    if (d < 1e-9) { pz = cz + radius; return true; } // at the centre: push along +z
    const double s = radius / d;
    px = cx + dx * s;
    pz = cz + dz * s;
    return true;
}

// --- Difficulty zones -------------------------------------------------------
int zoneLevel(const ZoneMap& m, double x, double z) {
    const double dx = x - m.harborX, dz = z - m.harborZ;
    const double d = std::sqrt(dx * dx + dz * dz);
    if (d <= m.safeRadius) return 0;
    const int lvl = 1 + int((d - m.safeRadius) / m.bandWidth);
    return lvl < m.maxLevel ? lvl : m.maxLevel;
}

int spawnLevel(const ZoneMap& m, double x, double z, double roll) {
    const int base = zoneLevel(m, x, z);
    if (base == 0) return 0;             // harbour truce: nothing spawns
    if (base >= m.maxLevel) return base; // already at the cap, no higher tier to spill in
    const double dx = x - m.harborX, dz = z - m.harborZ;
    const double d = std::sqrt(dx * dx + dz * dz);
    // Distance from this band's OUTER frontier (0 at the border, bandWidth deep in).
    const double into = (d - m.safeRadius) - double(base - 1) * m.bandWidth;
    const double toBorder = m.bandWidth - into;
    if (m.overlap > 1e-9 && toBorder < m.overlap) {
        // Nearer the frontier, likelier a heavy from the next band has strayed in.
        const double t = (m.overlap - toBorder) / m.overlap; // 0 at strip edge .. 1 at border
        if (roll < 0.65 * t) return base + 1;
    }
    return base;
}

const char* zoneShipName(int level) {
    switch (level) {
        case 0: return "Fishing Smack";
        case 1: return "Sloop";
        case 2: return "Brig";
        case 3: return "Frigate";
        case 4: return "Man-o'-War";
        case 5: return "Ship of the Line";
        default: return "Flagship";
    }
}

ShipConfig enemyConfigForLevel(int level) {
    const int L = level < 1 ? 1 : (level > 6 ? 6 : level);
    ShipConfig c;
    c.name = zoneShipName(L);
    c.length = 13.0 + 2.4 * L;   // L1 ~15.4 m .. L6 ~27.4 m
    c.width  = 5.0 + 0.7 * L;
    c.depth  = 2.7 + 0.28 * L;
    c.cannonCount = 2 * (1 + L); // L1: 4 per side .. L6: 14 per side
    c.hasHelm = true;
    c.hasSail = true;
    return c;
}

namespace {
// Use the same five seam points as the carpenter's frame. Heights in the
// integrator are measured up from the keel centreline.
struct Slice {
    std::array<Vec3, strakeCount + 1> edges;
    std::array<double, strakeCount + 1> centreX{}; // signed midpoints of the strips
    double rakeGradient, fraction;
};
using Sections = std::vector<Slice>;

struct Submerged {
    double volume = 0, verticalMoment = 0;
    double area = 0, inertia = 0, beam = 0, wetted = 0;
    double foreAft = 0, planeMoment = 0, planeInertia = 0;
    double transverse = 0, planeX = 0;
};

Submerged immerse(const Sections& sections, double length, double height) {
    Submerged s;
    // Include the half of the keel below the garboards.
    s.volume = length * 2 * keelHalf * keelHalf;
    s.verticalMoment = -s.volume * keelHalf / 2;
    s.wetted = length * 4 * keelHalf;
    for (const auto& slice : sections) {
        // Each horizontal strip gets longer toward the raked ends.
        auto run = [&](double y) { return (length + y * slice.rakeGradient) * slice.fraction; };
        for (int row = 0; row < strakeCount; ++row) {
            const auto& lo = slice.edges[row];
            const auto& hi = slice.edges[row + 1];
            const double top = std::min(height, hi.y), dy = top - lo.y;
            const double x = lerp(lo.x, hi.x, dy / (hi.y - lo.y));
            const double mid = (top + lo.y) / 2;
            // Width and run are linear inside one plank. Simpson's rule
            // integrates both their product and its first moment exactly.
            const double a = lo.x * run(lo.y), b = (lo.x + x) * 0.5 * run(mid), c = x * run(top);
            const double z = lerp(lo.z, hi.z, dy / (hi.y - lo.y));
            const double x0 = slice.centreX[row];
            const double x1 = lerp(x0,slice.centreX[row+1],dy/(hi.y-lo.y));
            s.volume += dy * (a + 4 * b + c) / 3;
            s.verticalMoment += dy * (lo.y * a + 4 * mid * b + top * c) / 3;
            s.foreAft += dy * (lo.z * a + 2 * (lo.z + z) * b + z * c) / 3;
            s.transverse += dy * (x0 * a + 2 * (x0 + x1) * b + x1 * c) / 3;
            s.wetted += 2 * std::hypot(x - lo.x, dy) * run(mid);
            if (height <= hi.y) {
                s.area += 2 * c;
                s.inertia += 2 * c * (x * x / 3 + x1 * x1);
                s.planeX += 2 * c * x1;
                s.planeMoment += 2 * c * z;
                s.planeInertia += 2 * c * z * z;
                s.beam = std::max(s.beam, 2 * x);
                break;
            }
        }
    }
    // Measure the rolling inertia about the actual centre of flotation.
    if (s.area>0) s.inertia-=s.planeX*s.planeX/s.area;
    return s;
}

Sections hullSections(const Ship& ship) {
    const double bottom = ship.bounds.depth * keelLevel;
    // Even two minimum-spacing frames on a long keel must contribute.
    // Keep the 32-point starter rule and subdivide each custom bay by
    // itself. Weight by its length so close stations add no false volume.
    const bool custom = frameGrid(ship.ribs,ship.bounds.length);
    const size_t bays = custom ? ship.ribs.size()-1 : 1;
    Sections sections;
    sections.reserve(custom ? 4*bays : 32);
    for (size_t bay = 0; bay < bays; ++bay) {
        const double start = custom ? ship.ribs[bay].u : 0;
        const double end = custom ? ship.ribs[bay+1].u : 1;
        const int count = std::max(4,int(std::ceil(32*(end-start))));
        const double step = (end-start)/count;
        for (int i = 0; i < count; ++i) {
            auto& slice = sections.emplace_back();
            slice.fraction = step;
            const double u = start + (i+0.5)*step;
            for (int j = 0; j <= strakeCount; ++j) {
                slice.edges[j] = strakeEdge(ship, u, j, 1);
                slice.edges[j].y -= bottom;
            }
            if (!ship.bends.empty()) {
                // Each face supplies half the width. At an interior seam
                // use the mean of its two edges for displaced volume and
                // evaluate any open seam separately for flooding.
                const int n=custom ? int(bays) : frameCount(ship.bounds.length)-1;
                const int index=custom ? int(bay) : int(u*n);
                const double t=custom ? (u-start)/(end-start) : u*n-index;
                std::array<double,strakeCount+1> delta{};
                for (const auto& bend:ship.bends) {
                    if (bend.bay!=index || !validBend(bend,n)) continue;
                    for (bool upper:{false,true}) {
                        const int edge=bend.strake+upper;
                        const auto p=slice.edges[edge];
                        const double x=std::abs(deflect(p,bend,upper,t).x);
                        const double moved=(x-p.x)*(edge==0 || edge==strakeCount ? 0.5 : 0.25);
                        delta[edge]+=moved;
                        slice.centreX[edge]+=bend.side*moved;
                    }
                }
                for (int j=0;j<=strakeCount;++j) slice.edges[j].x+=delta[j];
            }
            slice.rakeGradient = 8 * (std::max(0.0, 1 - 4 * u) * std::tan(sternRake) +
                                      std::max(0.0, 4 * u - 3) * std::tan(stemRake));
        }
    }
    return sections;
}

// Square canvas blankets a neighbouring sail when their yards are crowded.
// This is a broad-reach estimate. Compare separation with average yard width
// and attenuate only the common height. A lost sail no longer casts a shadow.
void sailPlan(const Ship& ship, HullProfile& p) {
    const auto masts = mastLayout(ship);
    std::array<double,4> cloth{};
    const size_t n = std::min(cloth.size(),masts.size());
    size_t i = 0;
    for (const auto& part : ship.pieces)
        if (part.type == "mast" && i < n) cloth[i++] = 1 - clampd(part.damage,0,1);
    double flying = 0, drawing = 0;
    for (i = 0; i < n; ++i) {
        const auto& m = masts[i];
        const double area = canvasArea(m);
        p.sailArea += area;
        flying += area * cloth[i];
        double exposure = 1;
        for (size_t j = 0; j < n; ++j) {
            if (i == j) continue;
            const auto& other = masts[j];
            const double gap = std::abs(m.u - other.u) * p.length;
            const double clearance = 0.32 * (m.width + other.width);
            const double overlap = clampd(1 - gap / clearance, 0, 1);
            exposure *= 1 - 0.65 * overlap * std::min(1.0,other.height/m.height) * cloth[j];
        }
        const double force = area * exposure * cloth[i];
        drawing += force;
        p.sailCentre += force * m.u * p.length;
        p.effortHeight += force * m.height * 0.52;
    }
    if (drawing > 0) {
        p.driveEfficiency = drawing / flying;
        p.sailCentre /= drawing;
        p.effortHeight /= drawing;
    } else p.sailCentre = p.lateralCentre;
}

void frameLoads(const Ship& ship, HullProfile& p) {
    // Unsupported bending moment grows as span squared. The other weak
    // point is a sudden reversal where planks bend around an unfair frame.
    // Sample both the lower seam and the sheer to catch bilge-only edits.
    const bool custom = frameGrid(ship.ribs,p.length);
    const int bays = (custom ? int(ship.ribs.size()) : frameCount(p.length)) - 1;
    auto widths = [&](double u) {
        return std::array{strakeEdge(ship,u,strakeCount,1).x, strakeEdge(ship,u,1,1).x};
    };
    std::array<double,2> previous{};
    double aft = 0;
    auto a = widths(aft);
    for (int i = 1; i <= bays; ++i) {
        const double fore = custom ? ship.ribs[i].u : double(i)/bays;
        const double span = (fore - aft) * p.length;
        p.maxSpan = std::max(p.maxSpan,span);
        const double unsupported = (span*span - 4.0) / 8.0;
        double strain = unsupported;
        const auto b = widths(fore);
        for (size_t k = 0; k < a.size(); ++k) {
            const double tangent = std::atan2(b[k]-a[k],span);
            if (i > 1) strain = std::max(strain,(std::abs(tangent - previous[k])-0.65)/0.9);
            previous[k] = tangent;
        }
        if (strain > p.frameStrain) {
            p.frameStrain = strain;
            p.weakBay = i-1;
            p.sharpBend = strain > unsupported;
        }
        a = b;
        aft = fore;
    }
    p.frameStrain = std::min(1.0,p.frameStrain);
}

void plankLoads(const Ship& ship,HullProfile& p) {
    if (ship.bends.empty()) return;
    const int bays=bayCount(p.length,ship.ribs);
    // Count each joint once, even if both boards have custom curvature.
    // A 10 cm board has some overlap to spare before the caulking fails.
    constexpr double seal=0.06;
    for (const auto& bend:ship.bends) {
        if (!validBend(bend,bays) || (!bend.bow && !bend.twist)) continue;
        const auto fit=plankFit(ship,bend);
        p.plankStrain=std::max(p.plankStrain,fit.strain);
        p.seamGap=std::max(p.seamGap,fit.gap);
        if (fit.strain>p.frameStrain) {
            p.frameStrain=fit.strain;
            p.weakBay=bend.bay;
            p.weakStrake=bend.strake;
            p.weakSide=bend.side;
            p.sharpBend=false;
        }
        if (fit.gap<=seal+1e-9) continue;
        const auto span=boardSpan(ship,bend.bay);
        const double run=(span.end-span.start)*p.length;
        for (bool upper:{false,true}) {
            const int edge=bend.strake+upper;
            if (edge==strakeCount) continue;
            const auto next=board(ship.bends,bend.bay,edge,bend.side);
            if (upper && (next.bow || next.twist)) continue;
            // An odd number samples the widest opening at mid-span.
            constexpr int slices=9;
            for (int k=0;k<slices;++k) {
                const double t=(k+0.5)/slices;
                const auto point=strakeEdge(ship,span.at(t),edge,bend.side);
                const double depth=p.draft-keelHalf+ship.bounds.depth*keelLevel-point.y-point.z*p.trim;
                if (depth<=0) continue;
                const double gap=seamStep(ship,bend,upper,point,t);
                p.leakArea+=std::max(0.0,gap-seal)*run/slices;
            }
        }
    }
}

HullProfile equilibrium(const Ship& ship) {
    HullProfile p;
    const double depth = ship.bounds.depth;
    p.length = ship.bounds.length;
    p.beam = ship.bounds.width;
    const double bottom = depth * keelLevel;
    const double deck = depth * deckLevel + deckThickness / 2;
    const auto sections = hullSections(ship);
    double height = deck - bottom;
    auto s = immerse(sections, p.length, height);
    const auto stats = weigh(ship,s.volume);
    // The lost reserve represents water in the hold. At zero reserve
    // the waterline reaches the deck and the foundering sequence takes over.
    const double ingress = (stats.maxVolume - stats.activeVolume) * WATER_DENSITY;
    const double load = stats.mass + ingress;
    const double target = load / WATER_DENSITY;
    // Newton iteration from deck level. dV/dh is the waterplane area. If
    // the load exceeds the whole hull, the separate sinking loop takes over.
    for (int i = 0; i < 10 && s.volume - target > 1e-8; ++i) {
        height = std::max(0.0, height - (s.volume - target) / s.area);
        s = immerse(sections, p.length, height);
    }
    p.draft = height + keelHalf;
    p.freeboard = deck - bottom - height;
    p.waterlineLength = p.length + height * (std::tan(sternRake) + std::tan(stemRake));
    p.waterlineBeam = s.beam;
    p.lengthBeamRatio = p.waterlineLength / p.waterlineBeam;
    p.blockCoeff = s.volume / (p.waterlineLength * p.waterlineBeam * p.draft);
    p.displacementVol = s.volume;
    p.displacementMass = s.volume * WATER_DENSITY;
    p.waterplaneArea = s.area;
    p.wettedArea = s.wetted;

    // Initial transverse GM = KB + I / volume - KG. Fittings contribute
    // their actual vertical moments. Cargo is stowed low in the hold.
    const auto rig = rigLoad(ship);
    double moment = 0, foreAft = rig.foreAft, transverse = 0;
    for (const auto& part : ship.pieces) {
        moment += part.mass * (part.position.y - bottom);
        foreAft += part.mass * part.position.z;
        // Other weights are assumed balanced across the keel.
        if (part.type=="plank") transverse+=part.mass*part.position.x;
    }
    moment += stats.cargoMass * depth * 0.23 + ingress * height / 2;
    moment += stats.cannonMass * (depth * 0.15 - bottom);
    moment += stats.crewMass * (deck + 0.9 - bottom);
    moment += rig.mass * (deck - bottom) + rig.aboveDeck;
    p.gm = (s.verticalMoment + s.inertia) / s.volume - moment / std::max(1.0, load);
    p.listArm = transverse/std::max(1.0,load) - s.transverse/s.volume;
    // Linear trim about the centre of flotation. The difference between
    // the longitudinal centres of buoyancy and gravity supplies the arm.
    const double cb = s.foreAft / s.volume;
    const double cf = s.planeMoment / s.area;
    const double longInertia = s.planeInertia - cf * s.planeMoment;
    const double longGM = p.gm + (longInertia - s.inertia) / s.volume;
    p.trim = std::atan2(cb - foreAft / load, std::max(1.0,longGM));
    // Approximate lateral resistance with the centroid of the immersed
    // hull, with the waterplane representing the shoulders at the surface.
    p.lateralCentre = p.length/2 + 0.5 * (cb + cf);
    sailPlan(ship,p);
    frameLoads(ship,p);
    return p;
}
} // namespace

Stats getShipStats(const Ship& ship) {
    const auto& b = ship.bounds;
    if (!(b.length > 0 && b.width > 0 && b.depth > 0)) return weigh(ship,0);
    const double h = (deckLevel - keelLevel)*b.depth + deckThickness/2;
    return weigh(ship, immerse(hullSections(ship),b.length,h).volume);
}

HullProfile bakeHullProfile(const Ship& ship) {
    if (!(ship.bounds.length > 0 && ship.bounds.width > 0 && ship.bounds.depth > 0)) return {};
    auto p = equilibrium(ship);
    static const auto ref = equilibrium(makeShipFromConfig({}));
    // Use the starting sloop as the reference. Length sets the wave-speed
    // scale, while canvas area, wet skin and displacement set the tradeoff
    // between sail thrust and resistance. These are relative handling factors.
    const double length = p.waterlineLength / ref.waterlineLength;
    const double load = p.displacementMass / ref.displacementMass;
    const double rigHeight = p.effortHeight / ref.effortHeight;
    const double sail = p.sailArea * p.driveEfficiency / ref.sailArea;
    // The stock hull is trimmed level, with the rudder cancelling the
    // residual lateral moment of its jib and keel. Use it as the datum.
    p.trim = clampd(p.trim - ref.trim,-0.12,0.12);
    plankLoads(ship,p);
    p.lateralCentre += p.length * (ref.sailCentre - ref.lateralCentre) / ref.length;
    const double lead = (p.sailCentre - p.lateralCentre) / p.length;
    p.helmBias = rigHeight > 0 ? clampd(3.0 * lead * std::sqrt(sail/load),-0.8,0.8) : 0.0;
    p.dragFactor = 0.60 * (p.wettedArea / ref.wettedArea) + 0.40 * std::pow(load, 2.0 / 3.0);
    const double trimRatio = p.length * std::tan(p.trim) / p.draft;
    p.dragFactor *= 1 + 0.65 * p.frameStrain + std::min(0.8,0.12 * trimRatio * trimRatio);
    p.topSpeedFactor = std::sqrt(length) * std::pow(p.lengthBeamRatio / ref.lengthBeamRatio, 0.20)
                     * std::pow(sail / p.dragFactor, 0.25);
    p.accelFactor = std::pow(sail / load, 0.75);
    p.turnFactor = std::sqrt(p.waterlineBeam / ref.waterlineBeam / std::sqrt(load)) / length;
    // Righting moment scales with displacement times GM. Saturate visual
    // heel on tender or unstable builds, which can still be trialled.
    const double demand = 0.24 * sail * rigHeight / (load * std::max(0.05, p.gm));
    p.heelFactor = clampd(demand,0.4,1.9);
    p.overload = clampd((demand - 1.5) / 2,0,1);
    return p;
}

ApparentWind apparentWind(double windDir, double trueWindSpeed,
                          double heading, double boatSpeed) {
    // Air velocity relative to the boat = true-wind velocity - boat velocity.
    const double ax = trueWindSpeed * std::sin(windDir) - boatSpeed * std::sin(heading);
    const double az = trueWindSpeed * std::cos(windDir) - boatSpeed * std::cos(heading);
    ApparentWind a;
    a.dir = std::atan2(ax, az);
    a.speed = std::sqrt(ax * ax + az * az);
    return a;
}

const char* pointOfSail(double windAngleOffBowDeg) {
    const double a = std::fabs(windAngleOffBowDeg);
    if (a < 43.0) return "in irons";
    if (a < 60.0) return "close-hauled";
    if (a < 80.0) return "close reach";
    if (a < 100.0) return "beam reach";
    if (a < 150.0) return "broad reach";
    return "running";
}

std::string serialize(const Ship& s) {
    std::string o;
    o += "schema_version " + std::to_string(s.schema_version) + "\n";
    o += "ship_id " + s.ship_id + "\n";
    o += "display_name " + s.display_name + "\n";
    o += "created_by " + s.created_by + "\n";
    o += "build_version " + s.build_version + "\n";
    o += "bounds " + d2s(s.bounds.length) + " " + d2s(s.bounds.width) + " " + d2s(s.bounds.depth) + " " + d2s(s.bounds.height) + "\n";
    if (s.beamStations != defaultStations) {
        o += "beam_stations";
        for (double value : s.beamStations) o += " " + d2s(value);
        o += "\n";
    }
    if (s.bilge != defaultBilge) o += "bilge " + d2s(s.bilge) + "\n";
    for (const auto& r : s.ribs)
        o += "frame " + d2s(r.u) + " " + d2s(r.breadth) + " " + d2s(r.bilge) + "\n";
    for (const auto& m : s.masts)
        o += "spar " + d2s(m.u) + " " + d2s(m.height) + " " + d2s(m.width) + "\n";
    for (const auto& plank : s.bends)
        o += "bend " + std::to_string(plank.bay) + " " + std::to_string(plank.strake) + " " +
             std::to_string(plank.side) + " " + d2s(plank.bow) + " " + d2s(plank.twist) + "\n";
    if (s.paint != Paint{}) o += "paint " + encodePaint(s.paint) + "\n";
    o += "systems " + std::to_string(s.systems.helm_count) + " " + std::to_string(s.systems.sail_count) + " " +
         std::to_string(s.systems.mast_count) + " " + std::to_string(s.systems.cannon_count) + " " + d2s(s.systems.cargo_mass) + "\n";
    o += "pieces " + std::to_string(s.pieces.size()) + "\n";
    for (const auto& p : s.pieces) {
        o += "piece " + p.id + " " + p.type + " " + p.material + " " +
             d2s(p.volume) + " " + d2s(p.mass) + " " + d2s(p.damage) + " " +
             d2s(p.position.x) + " " + d2s(p.position.y) + " " + d2s(p.position.z) + " " +
             d2s(p.rotation.x) + " " + d2s(p.rotation.y) + " " + d2s(p.rotation.z) + " " +
             d2s(p.bounds.x) + " " + d2s(p.bounds.y) + " " + d2s(p.bounds.z);
        if (p.strake >= 0) o += " " + std::to_string(p.strake) + " " + std::to_string(p.bay);
        o += "\n";
    }
    return o;
}

Ship deserialize(const std::string& text) {
    Ship s;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream ls(line);
        std::string key;
        ls >> key;
        if (key == "schema_version") ls >> s.schema_version;
        else if (key == "ship_id") ls >> s.ship_id;
        else if (key == "display_name") std::getline(ls >> std::ws, s.display_name);
        else if (key == "created_by") ls >> s.created_by;
        else if (key == "build_version") ls >> s.build_version;
        else if (key == "bounds") ls >> s.bounds.length >> s.bounds.width >> s.bounds.depth >> s.bounds.height;
        else if (key == "beam_stations") {
            for (auto& value : s.beamStations)
                if (!(ls >> value)) value = 0; // rejected by validateShip
        }
        else if (key == "bilge") {
            if (!(ls >> s.bilge)) s.bilge = 0;
        }
        else if (key == "frame") {
            Rib r{};
            if (!(ls >> r.u >> r.breadth >> r.bilge)) r.bilge = 0;
            s.ribs.push_back(r);
        } else if (key == "spar") {
            Mast m{};
            if (!(ls >> m.u >> m.height >> m.width)) m.height = 0;
            s.masts.push_back(m);
        } else if (key == "bend") {
            PlankBend b;
            if (!(ls >> b.bay >> b.strake >> b.side >> b.bow >> b.twist)) b.side=0;
            s.bends.push_back(b);
        } else if (key == "paint") {
            std::string token;
            if (ls >> token) decodePaint(token,s.paint);
        }
        else if (key == "systems") ls >> s.systems.helm_count >> s.systems.sail_count >> s.systems.mast_count >> s.systems.cannon_count >> s.systems.cargo_mass;
        else if (key == "pieces") { /* count is implied by the piece lines */ }
        else if (key == "piece") {
            Piece p;
            ls >> p.id >> p.type >> p.material >> p.volume >> p.mass >> p.damage >>
                p.position.x >> p.position.y >> p.position.z >>
                p.rotation.x >> p.rotation.y >> p.rotation.z >>
                p.bounds.x >> p.bounds.y >> p.bounds.z;
            if (p.type == "plank") ls >> p.strake >> p.bay; // optional on legacy panels
            s.pieces.push_back(p);
        }
    }
    return s;
}

std::vector<TestResult> runSelfTest() {
    std::vector<TestResult> r;
    auto eq = [](double a, double b) { return std::fabs(a - b) < 1e-6; };
    auto push = [&](const std::string& name, bool pass, const std::string& details = "") {
        r.push_back({ name, pass, details });
    };
    auto num = [](double v) { char b[32]; std::snprintf(b, sizeof(b), "%.0f", v); return std::string(b); };

    ShipConfig baseCfg;
    baseCfg.name = "SelfTest";
    Ship base = makeShipFromConfig(baseCfg);
    ValidationResult baseReport = validateShip(base);
    push("Base ship validates", baseReport.valid,
         baseReport.valid ? "" : (baseReport.errors.empty() ? "" : baseReport.errors[0].code));
    const Stats baseStats = baseReport.stats;

    Ship cargoLoaded = base;
    cargoLoaded.systems.cargo_mass = 500;
    const Stats cargoStats = getShipStats(cargoLoaded);
    push("Cargo increases mass", cargoStats.mass > baseStats.mass, num(baseStats.mass) + " -> " + num(cargoStats.mass));

    Ship cargoRemoved = cargoLoaded;
    cargoRemoved.systems.cargo_mass = 0;
    const Stats restoredStats = getShipStats(cargoRemoved);
    push("Removing cargo restores mass", eq(restoredStats.mass, baseStats.mass), num(baseStats.mass) + " vs " + num(restoredStats.mass));

    Ship damaged = base;
    for (auto& p : damaged.pieces) {
        if (p.type == "plank") { p.damage = 0.5; break; }
    }
    const Stats damagedStats = getShipStats(damaged);
    push("Damage lowers buoyancy", damagedStats.buoyancyScore < baseStats.buoyancyScore,
         num(baseStats.buoyancyScore) + " -> " + num(damagedStats.buoyancyScore));

    Ship repaired = damaged;
    for (auto& p : repaired.pieces) p.damage = 0;
    const Stats repairedStats = getShipStats(repaired);
    push("Repair restores buoyancy", eq(repairedStats.buoyancyScore, baseStats.buoyancyScore),
         num(baseStats.buoyancyScore) + " vs " + num(repairedStats.buoyancyScore));

    push("Added cargo lowers float margin", cargoStats.floatMargin < baseStats.floatMargin,
         num(baseStats.floatMargin) + " -> " + num(cargoStats.floatMargin));
    push("Damage lowers float margin", damagedStats.floatMargin < baseStats.floatMargin,
         num(baseStats.floatMargin) + " -> " + num(damagedStats.floatMargin));

    ShipConfig noHelmCfg = baseCfg;
    noHelmCfg.hasHelm = false;
    ValidationResult noHelmReport = validateShip(makeShipFromConfig(noHelmCfg));
    const bool helmFlagged = !noHelmReport.valid && hasCode(noHelmReport.errors, "MISSING_HELM");
    push("No-helm ship fails validation", helmFlagged, helmFlagged ? "" : "MISSING_HELM not flagged");

    ShipConfig noSailCfg = baseCfg;
    noSailCfg.hasSail = false;
    const Ship noSail = makeShipFromConfig(noSailCfg);
    ValidationResult noSailReport = validateShip(noSail);
    const bool sailFlagged = !noSailReport.valid && hasCode(noSailReport.errors, "MISSING_SAIL");
    push("No-sail ship fails validation", sailFlagged, sailFlagged ? "" : "MISSING_SAIL not flagged");

    const auto waves = makeWaveField("self-test-deterministic");
    const WaterSample s1 = sampleWater(waves, 12.3, -4.5, 9.1);
    const WaterSample s2 = sampleWater(waves, 12.3, -4.5, 9.1);
    const bool det = eq(s1.height, s2.height) && eq(s1.slopeX, s2.slopeX) && eq(s1.slopeZ, s2.slopeZ)
                  && eq(s1.verticalRate, s2.verticalRate);
    push("Water sampling is deterministic for same seed/time/position", det, det ? "" : "non-deterministic");

    const std::string ser = serialize(base);
    const Ship restored = deserialize(ser);
    const std::string roundTripped = serialize(restored);
    push("Ship round-trips through serialize/deserialize without data loss",
         ser == roundTripped, ser == roundTripped ? "" : "serialization differs after round-trip");

    // The drawing, timber geometry and handling must use the same frame edits.
    {
        ShipConfig custom;
        custom.name = "Queen of the Cays";
        custom.material = "teak";
        custom.cannonCount = 4;
        custom.beamStations = stationMax;
        custom.bilge = 0.75;
        const auto vessel = makeShipFromConfig(custom);
        const auto saved = serialize(vessel);
        const auto reloaded = deserialize(saved);
        const auto plan = configFromShip(reloaded);
        push("A saved custom design rebuilds with its name, timber, guns and frames",
             plan.name == custom.name && plan.material == custom.material && plan.cannonCount == 4 &&
             plan.beamStations == stationMax && plan.bilge == custom.bilge &&
             serialize(makeShipFromConfig(plan)) == saved);
        push("Legacy ships without frame settings retain their original lines",
             ser.find("beam_stations") == std::string::npos && restored.beamStations == defaultStations);
        push("Invalid frame dimensions fail validation",
             hasCode(validateShip(deserialize(saved + "beam_stations 0.7 1.3 0.6\n")).errors, "BAD_STATIONS"));
        push("Bilge fullness defaults on old plans and rejects invalid saved values",
             restored.bilge == defaultBilge &&
             hasCode(validateShip(deserialize(saved + "bilge 0.9\n")).errors, "BAD_BILGE"));
        custom.bilge = defaultBilge;

        bool matches = true, fair = true;
        for (int mask = 0; mask < 8; ++mask) {
            for (int j = 0; j < 3; ++j)
                custom.beamStations[j] = (mask & (1 << j)) ? stationMax[j] : stationMin[j];
            for (int j = 0; j < 3; ++j)
                matches &= eq(halfBeamAt(custom, stationU[j]),
                              lerp(0.10, custom.width * 0.47, custom.beamStations[j]));
            double last = halfBeamAt(custom, 0);
            for (int i = 1; i <= 100; ++i) {
                const double u = i / 100.0, w = halfBeamAt(custom, u);
                fair &= w >= 0.10 && w <= custom.width * 0.47;
                if (u <= stationU[1]) fair &= w >= last;
                if (u - 0.01 >= stationU[1]) fair &= w <= last;
                last = w;
            }
        }
        push("The faired hull passes through every edited station", matches);
        push("All extreme rib combinations taper smoothly toward both posts", fair);

        custom.material = "oak";
        custom.cannonCount = 2;
        custom.beamStations = stationMin;
        const Ship narrow = makeShipFromConfig(custom);
        custom.beamStations = stationMax;
        const Ship wide = makeShipFromConfig(custom);
        const auto fine = bakeHullProfile(narrow), full = bakeHullProfile(wide);
        push("Fuller frames add timber mass, waterplane area and displacement",
             getShipStats(wide).hullMass > getShipStats(narrow).hullMass &&
             full.waterplaneArea > fine.waterplaneArea && full.displacementMass > fine.displacementMass);
        push("Frame edits trade speed and acceleration for stability and turning",
             full.topSpeedFactor < fine.topSpeedFactor && full.accelFactor < fine.accelFactor &&
             full.gm > fine.gm && full.turnFactor > fine.turnFactor);
        bool ribs = true, deck = false;
        double port = 0, starboard = 0;
        for (const auto& p : wide.pieces) {
            if (p.type == "rib") {
                const double u = p.position.z / custom.length + 0.5;
                ribs &= eq(p.bounds.x + 0.12, 2 * halfBeamAt(custom, u));
            }
            if (p.type == "deck") deck = eq(p.bounds.x, 2 * halfBeamAt(custom, stationU[1]));
            if (p.type == "plank") (p.position.x < 0 ? port : starboard) += p.position.x;
        }
        push("Ribs and deck meet the mirrored planking at the edited beam",
             ribs && deck && port < 0 && eq(port, -starboard));
        custom.beamStations = defaultStations;
        custom.cannonCount = 6;
        const auto gunship = validateShip(makeShipFromConfig(custom));
        push("An intact oak sloop displaces enough water for six guns per side",gunship.valid);
        custom.cargoMass = gunship.stats.floatMargin + 100;
        const auto heavy = validateShip(makeShipFromConfig(custom));
        custom.material = "pine";
        const auto light = validateShip(makeShipFromConfig(custom));
        push("Timber choice changes whether cargo overloads an armed sloop",
             hasCode(heavy.errors, "DOES_NOT_FLOAT") && light.valid);
    }

    // Buoyancy pose: a heavier ship rides lower on the same water.
    const auto poseWaves = makeWaveField("selftest-pose");
    const FloatPose basePose = computeFloatPose(base, poseWaves, 3.0);
    Ship overloaded = base;
    overloaded.systems.cargo_mass = baseStats.floatMargin + 4000;
    push("An intact sloop can carry 500 kg in the hold", !cargoStats.sinking && cargoStats.floatMargin > 0);
    push("The ship founders when loaded past deck level",
         getShipStats(overloaded).sinking && bakeHullProfile(overloaded).freeboard <= 0.001);
    const FloatPose loadedPose = computeFloatPose(overloaded, poseWaves, 3.0);
    {
        char d[64];
        std::snprintf(d, sizeof(d), "heave %.3f -> %.3f", basePose.heaveY, loadedPose.heaveY);
        push("Heavier ship rides lower (buoyancy pose)", loadedPose.heaveY < basePose.heaveY, d);
    }
    {
        // The slope at the origin rises in the wave direction. Wave angles
        // are measured from +X, while the ship's heading starts at +Z.
        const double heading = 1.2;
        const auto ahead = computeFloatPose(base, {{PI * 0.5 - heading, 0.4, 50, 0, 0}},
                                            0, 0, 0, heading);
        const auto abeam = computeFloatPose(base, {{-heading, 0.4, 50, 0, 0}},
                                            0, 0, 0, heading);
        push("A swell rising ahead lifts the bow at a rotated heading",
             ahead.pitch > 0.0 && eq(ahead.heel, 0.0));
        push("A swell rising to starboard lifts that rail without pitching",
             abeam.heel < 0.0 && eq(abeam.pitch, 0.0));
    }

    // --- Gunnery ---
    {
        auto stbd = fireBroadside(base, +1, 0, 0, 0, 0.0);
        bool spawned = !stbd.empty();
        for (const auto& p : stbd) spawned = spawned && p.alive;
        push("Broadside spawns live cannonballs", spawned, num(double(stbd.size())) + " shots");

        auto port = fireBroadside(base, -1, 0, 0, 0, 0.0);
        const bool sided = !stbd.empty() && !port.empty() && stbd[0].vx > 0.0 && port[0].vx < 0.0;
        push("Broadside fires to the correct side", sided,
             sided ? "" : "starboard/port velocities wrong");
        Ship unarmed = base;
        unarmed.systems.cannon_count = 0;
        push("A ship without cannons cannot fire", fireBroadside(unarmed, 1, 0, 0, 0, 0).empty());

        std::vector<Projectile> arc = { stbd[0] };
        const double vy0 = arc[0].vy;
        for (int i = 0; i < 120; ++i) stepProjectiles(arc, 1.0 / 60.0);
        push("Gravity arcs the cannonball down", arc[0].vy < vy0);

        Ship target = makeShipFromConfig(baseCfg);
        const double before = getShipStats(target).damageRatio;
        std::vector<Projectile> point = { Projectile{ 0, 0, 0, 0, 0, 0, 4.0, true } };
        const int hit = resolveHits(point, target, 0, 0, 0, 0.0);
        const bool hitWorks = hit == 1 && !point[0].alive && getShipStats(target).damageRatio > before;
        push("A shot inside the hull hits and damages it", hitWorks);

        std::vector<Projectile> miss = { Projectile{ 1000, 0, 1000, 0, 0, 0, 4.0, true } };
        const int missed = resolveHits(miss, target, 0, 0, 0, 0.0);
        push("A shot outside the hull misses", missed == 0 && miss[0].alive);

        // At 45 degrees, (3,3) is near the bow and (3,-3) is off the beam.
        push("Rotated hit box follows the bow and excludes open water abeam",
             pointInHull(base, 10, 0, -20, PI / 4, 13, 0, -17)
             && !pointInHull(base, 10, 0, -20, PI / 4, 13, 0, -23));

        Ship victim = makeShipFromConfig(baseCfg);
        for (int i = 0; i < 400 && !getShipStats(victim).sinking; ++i) {
            std::vector<Projectile> volley = { Projectile{ 0, 0, 0, 0, 0, 0, 4.0, true } };
            resolveHits(volley, victim, 0, 0, 0, 0.0);
        }
        push("Sustained fire founders the target", getShipStats(victim).sinking);

        // A HIGH shot rakes the rigging (slowing her); a low shot floods the hull.
        Ship rigTarget = makeShipFromConfig(baseCfg);
        const double rig0 = rigIntegrity(rigTarget);
        const double hi = rigTarget.bounds.depth * 0.85; // upper part of the hit box
        std::vector<Projectile> high = { Projectile{ 0, hi, 0, 0, 0, 0, 4.0, true } };
        resolveHits(high, rigTarget, 0, 0, 0, 0.0);
        push("A high shot rakes the rigging (rig loses integrity)", rigIntegrity(rigTarget) < rig0);
        push("An undamaged rig reads full integrity", rig0 > 0.99);

        // A low shot floods the hull and spares the rig.
        Ship hullTarget = makeShipFromConfig(baseCfg);
        std::vector<Projectile> low = { Projectile{ 0, 0, 0, 0, 0, 0, 4.0, true } };
        resolveHits(low, hullTarget, 0, 0, 0, 0.0);
        push("A low shot floods the hull, not the rig",
             getShipStats(hullTarget).damageRatio > 0.0 && rigIntegrity(hullTarget) > 0.99);
    }

    {
        // Fire due south across an eastbound hull. One coarse tick carries
        // both balls beyond the opposite rail, with neither endpoint inside.
        const double h = PI / 2;
        auto coarse = fireBroadside(base, 1, 10, 0.7, 20, h); // fired from a crest into the rig
        auto fine = coarse;
        stepProjectiles(coarse, 1.1);
        for (int i = 0; i < 66; ++i) stepProjectiles(fine, 1.0 / 60.0);
        push("Cannonball trajectory is independent of frame rate",
             eq(coarse[0].x, fine[0].x) && eq(coarse[0].y, fine[0].y) && eq(coarse[0].z, fine[0].z));
        Ship target = base;
        push("A broadside crossing a rotated hull hits exactly once per ball",
             resolveHits(coarse, target, 10, 0, 0, h) == 2 &&
             resolveHits(coarse, target, 10, 0, 0, h) == 0);
        push("Rig damage uses first contact height even if shots end below the rail",
             rigIntegrity(target) == 0);
        auto braced = fireBroadside(base, 1, 10, 0, 20, h);
        braced.push_back(Projectile{50, 4, 0, 0, 0, 0, 1});
        stepProjectiles(braced, 0.8);
        Ship protectedShip = base;
        push("Bracing consumes only hits and protects the entire ship",
             resolveHits(braced, protectedShip, 10, 0, 0, h, true) == 2 &&
             !braced[0].alive && !braced[1].alive && braced[2].alive &&
             eq(getShipStats(protectedShip).damageRatio, 0.0));
    }
    {
        Ship target = base;
        std::vector<Projectile> spent = {{-5, 0, 0, 100, 0, 0, 0.07},
                                         {-5, 0, 0, 100, 0, 0, 0.01}};
        stepProjectiles(spent, 0.1);
        push("An expiring shot can hit only before its lifetime runs out",
             !spent[0].alive && !spent[1].alive && eq(spent[0].x, 2) && eq(spent[1].x, -4) &&
             resolveHits(spent, target, 0, 0, 0, 0) == 1);
        auto splash = fireBroadside(base, 1, 0, 0.7, 0, 0);
        stepProjectiles(splash, 2);
        push("The last arc before splashdown still hits a ship in its path",
             !splash[0].alive && eq(splash[0].y, -2.5) &&
             resolveHits(splash, target, 20, 0, 0, 0) == 2);
        auto over = fireBroadside(base, 1, 0, 1.7, 0, 0);
        stepProjectiles(over, 1);
        push("A lob over the target clears it even when the straight chord would hit",
             resolveHits(over, target, 20, 0, 0, 0) == 0);
        const double damaged = getShipStats(target).damageRatio;
        auto followUp = fireBroadside(base, 1, 0, 0, 0, 0);
        stepProjectiles(followUp, 0.7);
        resolveHits(followUp, target, 20, 0, 0, 0);
        push("A broken mast cannot shield the hull from repeated fire",
             rigIntegrity(target) == 0 && getShipStats(target).damageRatio > damaged);
    }

    // --- Enemy AI captain ---
    {
        const double eng = 30.0;
        // Far foe ahead-and-starboard: crowd sail and turn toward it, hold fire.
        AiOrders far = aiCaptain(0, 0, 0, 40, 200, eng, true);
        push("AI crowds sail and closes when far", far.sailTier == 2 && far.steer == 1 && far.fireSide == 0);

        // Foe abeam to starboard, in range, reloaded: fire starboard.
        AiOrders stbd = aiCaptain(0, 0, 0, 25, 0, eng, true);
        push("AI fires the starboard broadside when abeam", stbd.fireSide == 1);
        // Foe abeam to port: fire port.
        AiOrders port = aiCaptain(0, 0, 0, -25, 0, eng, true);
        push("AI fires the port broadside when abeam", port.fireSide == -1);

        // Foe dead ahead in range: turn to bring it onto the beam (don't just ram).
        AiOrders ahead = aiCaptain(0, 0, 0, 0, 25, eng, true);
        push("AI turns to present a broadside", ahead.steer != 0);
        AiOrders astern = aiCaptain(0, 0, 0, 0, -25, eng, true);
        push("AI holds fire when the target is directly astern", astern.steer != 0 && astern.fireSide == 0);

        // Out of range: hold fire even if reloaded.
        AiOrders oor = aiCaptain(0, 0, 0, 0, 200, eng, true);
        push("AI holds fire out of range", oor.fireSide == 0);
        // Abeam and in range but reloading: hold fire.
        AiOrders busy = aiCaptain(0, 0, 0, 25, 0, eng, false);
        push("AI holds fire while reloading", busy.fireSide == 0);
    }

    // --- Points of sail ---
    {
        push("No drive in the no-go zone (can't sail into the wind)",
             sailPower(0) == 0.0 && sailPower(30) < 0.05,
             num(sailPower(30) * 100) + "% at 30 deg");
        push("A reach is faster than a dead run", sailPower(95) > sailPower(180),
             num(sailPower(95) * 100) + "% vs " + num(sailPower(180) * 100) + "%");
        push("A reach is faster than close-hauled", sailPower(95) > sailPower(50),
             num(sailPower(95) * 100) + "% vs " + num(sailPower(50) * 100) + "%");
        const bool labels = std::string(pointOfSail(20)) == "in irons"
                         && std::string(pointOfSail(90)) == "beam reach"
                         && std::string(pointOfSail(175)) == "running";
        push("Point-of-sail labels name the angle", labels);

        // Apparent wind shifts forward and strengthens when sailing across it.
        const double twd = PI * 0.5, tws = 12.0, hd = 0.0, bs = 8.0; // true wind abeam, making 8
        const ApparentWind aw = apparentWind(twd, tws, hd, bs);
        auto offBow = [&](double blowToward) {
            const double src = blowToward + PI - hd;             // source bearing off the bow
            return std::fabs(std::atan2(std::sin(src), std::cos(src)));
        };
        const bool fwd = offBow(aw.dir) < offBow(twd) && aw.speed > tws;
        push("Apparent wind shifts forward and strengthens", fwd,
             num(offBow(aw.dir) * 57.3) + " vs " + num(offBow(twd) * 57.3) + " deg off bow");
    }

    // --- Build order (shell-first vs frame-first) ---
    {
        // Rank of each piece within a tradition's build order.
        auto ranks = [&](BuildTradition t) {
            const std::vector<int> ord = buildOrder(base, t);
            std::vector<int> rank(base.pieces.size(), 0);
            for (int i = 0; i < static_cast<int>(ord.size()); ++i) rank[ord[i]] = i;
            return rank;
        };
        auto planksBeforeFrames = [&](BuildTradition t) {
            const std::vector<int> rank = ranks(t);
            int maxPlank = -1, minRib = 1 << 30;
            for (int i = 0; i < static_cast<int>(base.pieces.size()); ++i) {
                if (base.pieces[i].type == "plank") maxPlank = std::max(maxPlank, rank[i]);
                if (base.pieces[i].type == "rib") minRib = std::min(minRib, rank[i]);
            }
            return maxPlank < minRib;
        };
        push("Shell-first (Viking) lays planks before frames", planksBeforeFrames(BuildTradition::Viking));
        push("Shell-first (Roman) lays planks before frames", planksBeforeFrames(BuildTradition::Roman));
        push("Frame-first (English) raises frames before planks", !planksBeforeFrames(BuildTradition::English));

        const std::vector<int> ord = buildOrder(base, BuildTradition::English);
        int deckRank = -1, mastRank = -1;
        for (int i = 0; i < static_cast<int>(ord.size()); ++i) {
            const std::string& t = base.pieces[ord[i]].type;
            if (t == "deck") deckRank = i;
            if (t == "mast") mastRank = i;
        }
        push("Keel laid first; mast stepped after the deck",
             base.pieces[ord.front()].type == "keel" && deckRank >= 0 && mastRank > deckRank);

        bool stepsMatch = true;
        for (const auto t : {BuildTradition::English, BuildTradition::Roman, BuildTradition::Viking}) {
            const auto order = buildOrder(base, t);
            const auto steps = buildSequence(t);
            int previous = -1;
            for (int i = 0; i < int(order.size()); ++i) {
                const int step = buildStep(base, t, i);
                const auto& type = base.pieces[order[i]].type;
                stepsMatch = stepsMatch && (step == previous || step == previous + 1);
                if (type == "rib") stepsMatch = stepsMatch && step == (isFrameFirst(t) ? 1 : 2);
                if (type == "plank") stepsMatch = stepsMatch && step == (isFrameFirst(t) ? 2 : 1);
                if (type == "deck") stepsMatch = stepsMatch && step == 3;
                previous = step;
            }
            stepsMatch = stepsMatch && previous == int(steps.size()) - 1 &&
                         buildStep(base, t, int(order.size())) == -1;
        }
        push("Every guided step tracks its pieces in all three traditions", stepsMatch);
        push("Missing spars and rigging leave no empty steps",
             buildStep(noSail, BuildTradition::English, int(noSail.pieces.size()) - 1) == 5 &&
             buildStep(noSail, BuildTradition::English, int(noSail.pieces.size())) == -1);

        bool underDeck = deckRank >= 0;
        if (underDeck) {
            const auto& deck = base.pieces[ord[deckRank]];
            for (const auto& p : base.pieces) {
                if (p.type != "rib") continue;
                const double u = p.position.z / base.bounds.length + 0.5;
                const double floor = base.bounds.depth * (-0.375 - 0.16 * std::sin(PI * u));
                underDeck = underDeck && eq(p.position.y + p.bounds.y * 0.5, deck.position.y - deck.bounds.y * 0.5)
                                      && eq(p.position.y - p.bounds.y * 0.5, floor);
            }
        }
        push("Ribs run from the hull floor to the underside of the deck", underDeck);

        int masts = 0, bows = 0, helms = 0, lines = 0;
        for (const auto& p : base.pieces) {
            if (p.type == "mast") ++masts;
            if (p.type == "bowsprit") ++bows;
            if (p.type == "helm") ++helms;
            if (p.type == "line") ++lines;
        }
        push("Ship has a mast, bowsprit, helm and rigging lines",
             masts == 1 && bows == 1 && helms == 1 && lines >= 3,
             num(masts) + "/" + num(bows) + "/" + num(helms) + "/" + num(lines));

        // Reconstruct the bowsprit with the renderer's rotation convention.
        auto endPoint = [](const Piece& p, double direction) {
            const double d = direction * p.bounds.z * 0.5;
            return Vec3{p.position.x - d * std::sin(p.rotation.y),
                        p.position.y + d * std::cos(p.rotation.y) * std::sin(p.rotation.x),
                        p.position.z + d * std::cos(p.rotation.y) * std::cos(p.rotation.x)};
        };
        bool rises = false;
        for (const auto& p : base.pieces) {
            if (p.type == "bowsprit") {
                const auto tip = endPoint(p, 1);
                rises = tip.y > endPoint(p, -1).y && tip.z > base.bounds.length * 0.5;
            }
        }
        push("Bowsprit rises beyond the bow", rises);

        // Check both faces of each join on the same surface as the renderer.
        auto same = [&](Vec3 a, Vec3 b) { return eq(a.x,b.x) && eq(a.y,b.y) && eq(a.z,b.z); };
        bool ordered = true, joined = true, seated = true;
        Ship shuffled = base;
        std::reverse(shuffled.pieces.begin(), shuffled.pieces.end());
        const int bays = frameCount(base.bounds.length) - 1;
        for (const auto t : {BuildTradition::Roman, BuildTradition::Viking, BuildTradition::English}) {
            std::vector<const Piece*> boards;
            for (int i : buildOrder(shuffled, t)) {
                const auto& p = shuffled.pieces[i];
                if (p.type == "plank") boards.push_back(&p);
            }
            ordered &= int(boards.size()) == 2 * bays * strakeCount;
            for (int i = 0; i < int(boards.size()); ++i) {
                const auto& p = *boards[i];
                ordered &= p.strake == i / (2 * bays) && p.bay == (i / 2) % bays &&
                           (p.position.x < 0) == (i % 2 == 0);
                for (int section = 0; section < plankSections; ++section) {
                    const auto panel = plankCorners(base, p, section);
                    if (section > 0 || i % (2 * bays) >= 2) {
                        const auto prev = section > 0 ? plankCorners(base, p, section - 1)
                                                      : plankCorners(base, *boards[i - 2], plankSections - 1);
                        joined &= same(prev[1], panel[0]) && same(prev[2], panel[3]);
                    }
                    if (i >= 2 * bays) {
                        const auto lower = plankCorners(base, *boards[i - 2 * bays], section);
                        joined &= same(lower[3], panel[0]) && same(lower[2], panel[1]);
                    } else {
                        seated &= eq(panel[0].y, base.pieces.front().position.y) &&
                                  std::abs(panel[0].x) < base.pieces.front().bounds.x / 2;
                    }
                }
            }
        }
        push("Each strake runs stern to bow in mirrored pairs in every tradition", ordered);
        push("Adjacent planks share every seam on both sides of the hull", ordered && joined);
        push("Both garboards meet the keel along its length", ordered && seated);
        bool meetsPosts = true;
        for (const auto& post : base.pieces) {
            if (post.type != "stem" && post.type != "sternpost") continue;
            for (int row = 0; row <= strakeCount; ++row) {
                const auto end = strakeEdge(base, post.type == "stem" ? 1 : 0, row, 1);
                const double z = post.position.z - (end.y - post.position.y) * std::tan(post.rotation.x);
                meetsPosts &= eq(end.z, z) && end.x <= post.bounds.x / 2;
            }
        }
        push("Raked posts receive the ends of all four strakes", meetsPosts);

        int blocks = 0;
        for (const auto& p : base.pieces) if (p.type == "block") ++blocks;
        push("Ship is rigged with blocks (pulleys)", blocks >= 4, num(blocks) + " blocks");
        push("A block-and-tackle multiplies hauling force",
             tackleAdvantage(4) > tackleAdvantage(2) && tackleAdvantage(1) == 1.0 && tackleAdvantage(3) == 3.0);

        // Backbone: a stem and a sternpost exist, laid (with the keel) before planking.
        int stems = 0, sternposts = 0;
        for (const auto& p : base.pieces) {
            if (p.type == "stem") ++stems;
            if (p.type == "sternpost") ++sternposts;
        }
        push("Ship has a stem and a sternpost (the backbone)", stems == 1 && sternposts == 1,
             num(stems) + " stem, " + num(sternposts) + " sternpost");

        std::vector<int> rk(base.pieces.size(), 0);
        for (int i = 0; i < static_cast<int>(ord.size()); ++i) rk[ord[i]] = i;
        int maxBack = -1, minPlank = 1 << 30;
        for (int i = 0; i < static_cast<int>(base.pieces.size()); ++i) {
            const std::string& t = base.pieces[i].type;
            if (t == "keel" || t == "stem" || t == "sternpost") maxBack = std::max(maxBack, rk[i]);
            if (t == "plank") minPlank = std::min(minPlank, rk[i]);
        }
        push("The whole backbone is laid before the planking", maxBack < minPlank);
    }

    // --- Island collision ---
    {
        // A point inside the island circle is pushed out to the shore.
        double px = 5.0, pz = 122.0;
        const bool hit = keepOutsideCircle(px, pz, 0.0, 120.0, 56.0);
        const double d = std::sqrt(px * px + (pz - 120.0) * (pz - 120.0));
        push("Collision runs the hull aground at the shore", hit && std::fabs(d - 56.0) < 1e-6);

        // Open water passes untouched.
        double ox = 0.0, oz = 0.0;
        const bool clear = keepOutsideCircle(ox, oz, 0.0, 120.0, 56.0);
        push("Open water passes the collision check", !clear && ox == 0.0 && oz == 0.0);

        // Dead centre still resolves to the boundary (no divide-by-zero).
        double cx = 0.0, cz = 120.0;
        const bool cHit = keepOutsideCircle(cx, cz, 0.0, 120.0, 56.0);
        const double cd = std::sqrt(cx * cx + (cz - 120.0) * (cz - 120.0));
        push("Collision at the exact centre still resolves", cHit && std::fabs(cd - 56.0) < 1e-6);
    }

    // --- Hull profile bake (build -> sail) ---
    {
        ShipConfig fineCfg;  fineCfg.length = 18; fineCfg.width = 3; fineCfg.depth = 2.8;
        ShipConfig beamyCfg; beamyCfg.length = 10; beamyCfg.width = 6; beamyCfg.depth = 2.8;
        const HullProfile fine  = bakeHullProfile(makeShipFromConfig(fineCfg));
        const HullProfile beamy = bakeHullProfile(makeShipFromConfig(beamyCfg));

        push("A finer hull has a higher top speed", fine.topSpeedFactor > beamy.topSpeedFactor,
             num(fine.topSpeedFactor * 100) + "% vs " + num(beamy.topSpeedFactor * 100) + "%");
        push("A beamy hull is more stable (higher GM)", beamy.gm > fine.gm);
        push("A beamy hull turns tighter", beamy.turnFactor > fine.turnFactor);

        ShipConfig bigCfg;   bigCfg.length = 20; bigCfg.width = 7; bigCfg.depth = 3.2;
        ShipConfig smallCfg; smallCfg.length = 9; smallCfg.width = 3; smallCfg.depth = 2.4;
        const bool disp = bakeHullProfile(makeShipFromConfig(bigCfg)).displacementVol
                        > bakeHullProfile(makeShipFromConfig(smallCfg)).displacementVol;
        push("A bigger hull displaces more water", disp);

        // The reference sloop bakes to ~unit handling factors.
        const HullProfile ref = bakeHullProfile(makeShipFromConfig(ShipConfig{}));
        push("The reference sloop bakes to ~1.0 handling", std::fabs(ref.topSpeedFactor - 1.0) < 0.05
             && std::fabs(ref.turnFactor - 1.0) < 0.05);

        push("A tender hull heels more than a stiff one", fine.heelFactor > beamy.heelFactor,
             num(fine.heelFactor * 100) + "% vs " + num(beamy.heelFactor * 100) + "%");
        const bool accel = bakeHullProfile(makeShipFromConfig(bigCfg)).accelFactor
                         < bakeHullProfile(makeShipFromConfig(smallCfg)).accelFactor;
        push("A bigger hull gathers way more slowly", accel);

        Ship carrying = base;
        carrying.systems.cargo_mass = 200;
        const auto laden = bakeHullProfile(carrying);
        push("Equilibrium displacement balances hull, crew, equipment and cargo",
             std::fabs(ref.displacementMass - baseStats.mass) < 0.001 &&
             std::fabs(laden.displacementMass - baseStats.mass - 200) < 0.001);
        push("Load increases draft according to waterplane area and reduces freeboard",
             std::fabs((laden.draft - ref.draft) * WATER_DENSITY * ref.waterplaneArea - 200) < 2 &&
             eq(laden.freeboard - ref.freeboard, ref.draft - laden.draft));
        push("More displacement increases resistance and slows handling",
             laden.dragFactor > ref.dragFactor && laden.accelFactor < ref.accelFactor &&
             laden.topSpeedFactor < ref.topSpeedFactor && laden.turnFactor < ref.turnFactor);
        const auto still = computeFloatPose(carrying, {}, 0);
        const auto cached = computeFloatPose(carrying, {}, 0, 0, 0, 0, &laden);
        push("The rendered keel and deck meet the calculated draft and freeboard",
             eq(still.heaveY, cached.heaveY) &&
             eq(still.heaveY + carrying.pieces.front().position.y - keelHalf, -laden.draft) &&
             eq(still.heaveY + carrying.bounds.depth * deckLevel + deckThickness / 2, laden.freeboard));
        Ship moreGuns = base;
        moreGuns.systems.cannon_count += 2;
        carrying.systems.cargo_mass = 2 * 360;
        const auto guns = bakeHullProfile(moreGuns), hold = bakeHullProfile(carrying);
        push("The same weight below deck gives greater stability than deck guns",
             eq(guns.draft, hold.draft) && hold.gm > guns.gm && hold.heelFactor < guns.heelFactor);
        Ship breached = base;
        damageHull(breached, 0.5);
        const auto flooded = bakeHullProfile(breached);
        const auto lost = baseStats.buoyancyScore - getShipStats(breached).buoyancyScore;
        push("Flooding increases displacement by the volume of lost reserve",
             flooded.draft > ref.draft &&
             std::fabs(flooded.displacementMass - ref.displacementMass - lost) < 0.001);

        ShipConfig section;
        section.bilge = 0.35;
        const auto vBottom = makeShipFromConfig(section);
        section.bilge = 0.80;
        const auto roundBottom = makeShipFromConfig(section);
        const auto vHull = bakeHullProfile(vBottom), roundHull = bakeHullProfile(roundBottom);
        push("Bilge control reshapes lower frames without moving the keel or rail",
             eq(strakeEdge(vBottom, 0.5, 0, 1).x, strakeEdge(roundBottom, 0.5, 0, 1).x) &&
             strakeEdge(vBottom, 0.5, 1, 1).x < strakeEdge(roundBottom, 0.5, 1, 1).x &&
             strakeEdge(vBottom, 0.5, 2, 1).x < strakeEdge(roundBottom, 0.5, 2, 1).x &&
             eq(strakeEdge(vBottom, 0.5, 4, 1).x, strakeEdge(roundBottom, 0.5, 4, 1).x));
        push("A full bilge carries extra timber at a shallower draft",
             roundHull.displacementMass > vHull.displacementMass &&
             roundHull.draft < vHull.draft && roundHull.freeboard > vHull.freeboard);
        push("Wider bilges increase waterplane area and transverse stability",
             roundHull.waterplaneArea > vHull.waterplaneArea && roundHull.gm > vHull.gm &&
             roundHull.heelFactor < vHull.heelFactor);
    }

    // --- Difficulty zones -----------------------------------------------------
    {
        ZoneMap zm; // harbour at origin, safe 95, bands of 260, overlap 60
        push("The harbour is a level-0 safe zone", zoneLevel(zm, 0, 0) == 0);
        push("Just past the truce ring is level 1", zoneLevel(zm, zm.safeRadius + 5.0, 0) == 1);
        // Level rises monotonically with distance out to sea.
        const int lA = zoneLevel(zm, zm.safeRadius + 100.0, 0);
        const int lB = zoneLevel(zm, zm.safeRadius + 100.0 + zm.bandWidth, 0);
        const int lC = zoneLevel(zm, zm.safeRadius + 100.0 + 2 * zm.bandWidth, 0);
        push("Danger level rises band by band outward", lA < lB && lB < lC,
             num(lA) + " < " + num(lB) + " < " + num(lC));
        push("Danger level is capped at maxLevel", zoneLevel(zm, 100000.0, 0) == zm.maxLevel);
        push("Nothing spawns in the safe harbour", spawnLevel(zm, 0, 0, 0.0) == 0);

        // Deep inside a band (far from either frontier), spawns are the base level
        // regardless of the roll.
        const double midBand1 = zm.safeRadius + zm.bandWidth * 0.5;
        push("Mid-band spawns match the base level", spawnLevel(zm, midBand1, 0, 0.0) == 1
             && spawnLevel(zm, midBand1, 0, 0.99) == 1);

        // Right at a band's outer frontier, a lucky roll pulls a heavier ship in
        // from the next zone; an unlucky roll leaves the local level.
        const double atBorder = zm.safeRadius + zm.bandWidth - 1.0; // just inside band 1's frontier
        push("A heavy from the next zone spills over the border", spawnLevel(zm, atBorder, 0, 0.0) == 2,
             "got L" + num(spawnLevel(zm, atBorder, 0, 0.0)));
        push("Not every ship near a border is a heavy", spawnLevel(zm, atBorder, 0, 0.99) == 1);

        // Config scaling: tougher ships in deeper waters.
        const ShipConfig l1 = enemyConfigForLevel(1);
        const ShipConfig l5 = enemyConfigForLevel(5);
        push("Higher-level enemies carry more guns", l5.cannonCount > l1.cannonCount,
             num(l1.cannonCount) + " -> " + num(l5.cannonCount));
        push("Higher-level enemies are larger", l5.length > l1.length && l5.width > l1.width);
        push("Enemy batteries have even numbers per side", (l1.cannonCount % 2) == 0 && (l5.cannonCount % 2) == 0);
    }

    return r;
}

} // namespace sea
