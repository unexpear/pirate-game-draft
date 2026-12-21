// Edit a lofting plan in metres. The renderer and the builder consume
// the same normalized layout. Failed placements leave it untouched.
#pragma once

#include "construction.hpp"
#include <optional>

namespace shipyard {

// A starting point for trying a larger rig. Preserve the player's timber,
// armament and load. All three mast steps land on frames.
inline void threeMaster(sea::ShipConfig& plan) {
    plan.bends.clear();
    plan.length=16;
    plan.width=5.5;
    plan.depth=3;
    plan.ribs={{0,0,.67},{1.5/16,.37,.51},{3./16,.66,.58},{4./16,.80,.64},
               {5./16,.92,.68},{6.25/16,.98,.73},{7.5/16,1,.76},{9./16,.96,.72},
               {10.5/16,.85,.68},{12./16,.67,.61},{13.5/16,.47,.56},{14.75/16,.25,.52},{1,0,.50}};
    plan.masts={{5./16,7,3.5},{7.5/16,9.75,5},{10.5/16,7,3.75}};
}

inline double ribFraction(const sea::ShipConfig& plan, double half) {
    return std::clamp((half - 0.10)/(plan.width*0.47 - 0.10),0.12,1.0);
}

// End frames are fixed to the posts. Preserve hand-shaped stations when
// length changes, limiting the slider before fittings would overlap.
inline double shortestKeel(const sea::ShipConfig& plan) {
    double needed = 8;
    for (size_t i=1; i<plan.ribs.size(); ++i)
        needed = std::max(needed,0.35/(plan.ribs[i].u-plan.ribs[i-1].u));
    for (size_t i=0; i<plan.masts.size(); ++i) {
        needed = std::max(needed,0.85/std::abs(plan.masts[i].u-0.25));
        if (i) needed = std::max(needed,1.10/(plan.masts[i].u-plan.masts[i-1].u));
    }
    return std::min(needed,24.0);
}

inline int insertRib(sea::ShipConfig& plan, double metres, double pitch) {
    auto ribs = sea::ribLayout(plan);
    const double u = snap(metres,pitch)/plan.length;
    if (ribs.size()>=20 || !(u>0 && u<1)) return -1;
    auto at = std::lower_bound(ribs.begin(),ribs.end(),u,[](auto r, double x){return r.u<x;});
    if (std::min(at->u-u,u-(at-1)->u)*plan.length<0.35-1e-9) return -1;
    const int index = int(at-ribs.begin());
    ribs.insert(at,{u,ribFraction(plan,sea::halfBeamAt(plan,u)),sea::bilgeAt(plan,u)});
    plan.ribs = std::move(ribs);
    return index;
}

inline void moveRib(sea::ShipConfig& plan, int index, double metres, double pitch) {
    auto ribs = sea::ribLayout(plan);
    if (index < 1 || index >= int(ribs.size())-1) return;
    const double lo = ribs[index-1].u*plan.length + 0.35;
    const double hi = ribs[index+1].u*plan.length - 0.35;
    const double loc = std::clamp(snap(metres,pitch),lo,std::max(lo,hi));
    ribs[index].u = loc/plan.length;
    plan.ribs = std::move(ribs);
}

inline void shapeRib(sea::ShipConfig& plan, int index, double half, double pitch) {
    auto ribs = sea::ribLayout(plan);
    if (index < 1 || index >= int(ribs.size())-1) return;
    ribs[index].breadth = ribFraction(plan,snap(std::abs(half),pitch));
    plan.ribs = std::move(ribs);
}

inline void shapeBilge(sea::ShipConfig& plan, int index, double x, double pitch) {
    auto ribs = sea::ribLayout(plan);
    if (index < 1 || index >= int(ribs.size())-1) return;
    const double span = sea::halfBeamAt(plan,ribs[index].u) - 0.06;
    ribs[index].bilge = std::clamp((snap(std::abs(x),pitch)-0.06)/span,0.35,0.80);
    plan.ribs = std::move(ribs);
}

// Temporarily take the frame out of the fairing curve. Interpolate it
// afresh between its neighbours without changing any other fitted station.
inline void fairRib(sea::ShipConfig& plan, int index) {
    auto ribs = sea::ribLayout(plan);
    if (index < 1 || index >= int(ribs.size())-1) return;
    const double u = ribs[index].u;
    if (ribs.size()>5) {
        ribs.erase(ribs.begin()+index);
        plan.ribs = std::move(ribs);
        insertRib(plan,u*plan.length,0);
    } else {
        const auto& a = ribs[index-1];
        const auto& b = ribs[index+1];
        const double t = (u-a.u)/(b.u-a.u);
        ribs[index].breadth = std::max(0.12,std::lerp(a.breadth,b.breadth,t));
        ribs[index].bilge = std::lerp(a.bilge,b.bilge,t);
        plan.ribs = std::move(ribs);
    }
}

inline void spaceRibs(sea::ShipConfig& plan) {
    auto ribs = sea::ribLayout(plan);
    for (size_t i=1;i+1<ribs.size();++i) ribs[i].u = double(i)/(ribs.size()-1);
    plan.ribs = std::move(ribs);
}

// Ease the bend at the aft end of a bay, or split an unsupported span.
// Keep the rest of the drawing intact. A full set of frames can instead
// be respaced by hand or with Space evenly.
inline int reinforce(sea::ShipConfig& plan, const sea::HullProfile& profile, double pitch) {
    const auto ribs = sea::ribLayout(plan);
    const int i = profile.weakBay;
    if (profile.frameStrain<=0.10 || i<0 || i+1>=int(ribs.size())) return -1;
    if (profile.sharpBend) {
        fairRib(plan,i);
        return i;
    }
    return insertRib(plan,(ribs[i].u+ribs[i+1].u)*0.5*plan.length,pitch);
}

inline bool clearStep(const sea::ShipConfig& plan, const std::vector<sea::Mast>& rig, int skip, double u) {
    if (!(u>=0.20 && u<=0.78 && std::abs(u-0.25)*plan.length>=0.85-1e-8)) return false;
    for (int i=0; i<int(rig.size()); ++i)
        if (i!=skip && std::abs(rig[i].u-u)*plan.length<1.10-1e-8) return false;
    return true;
}

// Prefer a nearby frame when enabled. A mast step may also sit on the
// keelson between ribs. Never jump a mast to a distant empty slot.
inline std::optional<double> mastSpot(const sea::ShipConfig& plan, int skip, double metres,
                                     double pitch, bool magnetic) {
    const auto rig = sea::mastLayout(plan);
    if (skip < 0 && rig.size()>=4) return {};
    if (magnetic) {
        double best = std::max(0.16,pitch*0.65);
        std::optional<double> found;
        for (const auto& rib : sea::ribLayout(plan)) {
            const double gap = std::abs(rib.u*plan.length-metres);
            if (gap<best && clearStep(plan,rig,skip,rib.u)) { found = rib.u; best = gap; }
        }
        if (found) return found;
    }
    const double u = snap(metres,pitch)/plan.length;
    if (!clearStep(plan,rig,skip,u)) return {};
    return u;
}

// A negative index adds a mast. Moving an existing one carries its own
// spar and canvas sizes along even if it crosses another mast.
inline int placeMast(sea::ShipConfig& plan, int index, double metres, double pitch, bool magnetic) {
    const auto u = mastSpot(plan,index,metres,pitch,magnetic);
    auto rig = sea::mastLayout(plan);
    if (!u || index>=int(rig.size())) return -1;
    sea::Mast mast{*u, std::clamp((plan.depth*0.9+6)*0.80,4.0,14.0),std::clamp(plan.width,1.5,10.0)};
    if (index>=0) {
        mast = rig[index];
        mast.u = *u;
        rig.erase(rig.begin()+index);
    }
    auto it = std::lower_bound(rig.begin(),rig.end(),*u,[](auto m,double x){return m.u<x;});
    const int selected = int(it-rig.begin());
    if (index<0) plan.paint.insertSail(selected,int(rig.size()));
    else plan.paint.moveSail(index,selected);
    rig.insert(it,mast);
    plan.masts = std::move(rig);
    return selected;
}

// Shift the rig as a unit. Compare the same loaded hull each time, leaving
// custom yard sizes and fore-and-aft separation intact.
inline bool balanceRig(sea::ShipConfig& plan, double pitch) {
    const auto original = sea::mastLayout(plan);
    double best = std::abs(sea::bakeHullProfile(sea::makeShipFromConfig(plan)).helmBias);
    auto test = plan;
    bool improved = false;
    double leastMove = plan.length;
    const double step = pitch>0 ? pitch : 0.05;
    for (double x=0; x<plan.length*0.78+1e-9; x+=step) {
        const double move = x/plan.length-original.front().u;
        test.masts = original;
        for (auto& mast : test.masts) mast.u += move;
        if (!sea::validMasts(test)) continue;
        const auto candidate = sea::makeShipFromConfig(test);
        if (!sea::validateShip(candidate).valid) continue;
        const double cost = std::abs(sea::bakeHullProfile(candidate).helmBias);
        if (cost < best-1e-6 || (improved && std::abs(cost-best)<1e-6 && std::abs(move)<leastMove)) {
            best = cost;
            leastMove = std::abs(move);
            plan.masts = test.masts;
            improved = true;
        }
    }
    return improved;
}

} // namespace shipyard
