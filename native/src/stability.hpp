// Transverse stability of the player vessel. Roll, angular velocity and
// water shipped over the rail or through bad seams persist between frames.
// The hull profile already accounts for damage to the fitted timber.
#pragma once

#include "ship_model.hpp"

#include <cmath>
#include <numbers>

namespace sea {
namespace righting {

// Use the loaded waterline for the roll axis. Allow for the wider deck
// above it and trim at the shoulders, where the deck is still broad.
inline double rail(const HullProfile& p) {
    return std::max(0.1,std::min(0.47*p.beam,0.5*p.waterlineBeam+0.5*p.freeboard));
}
inline double clearance(const HullProfile& p) {
    return p.freeboard - 0.28*p.length*std::abs(std::tan(p.trim));
}

// Divide overturning moment by weight to compare it directly with GZ
// (the horizontal righting lever, in metres). Use the game's 12 m/s
// wind. The side force coefficient is tuned for trimmed square canvas.
inline double windArm(const HullProfile& p) {
    constexpr double pressure = 0.5*1.225*12*12*0.30;
    const double lever = p.effortHeight + p.freeboard + 0.4*p.draft;
    return pressure*p.sailArea*p.driveEfficiency*lever /
           (GRAVITY*std::max(1.0,p.displacementMass));
}

// Initial slope is GM. Rising buoyancy on the immersed side adds a
// bounded correction based on the transverse waterplane inertia. Once
// the rail goes under, progressively lose that useful righting moment.
inline double arm(const HullProfile& p, double gm, double angle, double deckAngle) {
    const double sine=std::sin(angle);
    const double inertia=p.waterplaneArea*p.waterlineBeam*p.waterlineBeam/16;
    const double flare=std::min(0.35*rail(p),0.5*inertia/std::max(0.1,p.displacementVol));
    const double lever=gm+flare*sine*sine;
    const double over=std::max(0.0,std::abs(angle)-deckAngle);
    const double loss=over/std::max(0.22,0.55*deckAngle);
    return sine*(lever-std::max(0.0,lever)*std::min(1.0,loss)
                 -0.25*rail(p)*std::max(0.0,loss-1));
}

} // namespace righting

struct StabilityReport {
    double deckAngle; // heel in radians at first deck immersion
    bool capsizeRisk, reefSafe;
};

// Beam-wind comparison for the yard. Reserve eight degrees of roll
// for the game's swell and the momentum of a turning hull.
inline StabilityReport stabilityReport(const HullProfile& p) {
    const double edge=std::atan2(std::max(0.0,righting::clearance(p)),righting::rail(p));
    const double trial=std::max(0.0,edge-0.14);
    const double cosine=std::cos(trial);
    // On the worse tack, the list from asymmetric planking adds to wind heel.
    const double gz=righting::arm(p,p.gm,trial,edge)-std::abs(p.listArm)*cosine;
    const double wind=righting::windArm(p)*cosine*cosine;
    const bool upright=p.gm>0 && edge>0;
    return {edge,!upright || gz<=wind,upright && gz>0.55*wind};
}

struct Stability {
    double roll=0, rollRate=0;              // radians, radians/s, positive to starboard
    double waterKg=0, flow=0, flooded=0;    // extra water, kg/s, fraction of spare buoyancy
    double immersion=0, sinkDepth=0;        // metres below the dry equilibrium
    bool awash=false, leaking=false, sinking=false, capsized=false, lost=false;

    double drive() const {
        if (lost) return 0;
        return std::clamp(1-0.65*flooded-std::max(0.0,std::abs(roll)-0.6),0.0,1.0);
    }

    // Input pose carries the wave slope. Output pose includes ALL heel
    // and heave, so the renderer must not add its separate wind heel.
    void update(double dt, const HullProfile& p, const Stats& stats, FloatPose& pose,
                double canvas, double power, double crosswind, double speed, double rudder) {
        constexpr double pi=std::numbers::pi;
        const double rail=righting::rail(p);
        const double dry=righting::clearance(p);
        const double sail=righting::windArm(p)*canvas*power*crosswind;
        // Turning acceleration heels the vessel outwards. Estimate the
        // turning radius at full wheel as 4.5 hull lengths.
        const double turn=0.5*(p.draft+p.freeboard)*rudder*speed*speed /
                          (GRAVITY*std::max(1.0,4.5*p.length));
        const double radius=std::max(0.5,0.68*rail+0.15*p.draft);
        const double angularScale=GRAVITY/(radius*radius);
        const double reserve=std::max(0.0,stats.floatMargin);
        // Fixed maximum integration step keeps fast, stiff hulls stable.
        const int steps=std::max(0,int(std::ceil(dt*120)));
        for (int i=0; i<steps; ++i) {
            const double h=dt/steps;
            const double freeboard=dry-immersion;
            const double fraction=waterKg/std::max(1.0,p.displacementMass+waterKg);
            const double edge=std::atan2(std::max(0.0,freeboard),rail);
            if (capsized) {
                // Water drag damps the remaining half-turn after knockdown.
                roll=std::lerp(roll,std::copysign(pi,roll),-std::expm1(-1.5*h));
                rollRate=0;
            } else if (!lost) {
                // Partially filled bilges let water move to the low side.
                const double gm=p.gm-0.65*rail*fraction;
                const double relative=roll-pose.heel;
                const double gz=righting::arm(p,gm,relative,edge);
                const double cosRoll=std::cos(roll);
                const double applied=((sail*cosRoll+p.listArm)*(1-fraction)-turn)*cosRoll;
                const double damping=0.45+std::sqrt(angularScale*std::max(0.0,gm));
                rollRate+=h*(angularScale*(applied-gz)-damping*rollRate);
                roll+=h*rollRate;
                if (std::abs(roll)>=pi/2) capsized=lost=true;
            }

            const double heel=std::min(pi/2,std::abs(roll-pose.heel));
            const double head=std::max(0.0,rail*std::sin(heel)-freeboard*std::cos(heel));
            awash=head>0;
            leaking=p.leakArea>0;
            // Orifice flow, Q = Cd A sqrt(2gh). Submerged seam openings
            // use the draft for pressure head. Effective area for open
            // hatches and ports increases as the low rail goes deeper.
            const double deckArea=0.12*p.length*std::min(0.5,head);
            const double seams=p.leakArea*std::sqrt(0.5*(p.draft+immersion));
            flow=0.62*WATER_DENSITY*std::sqrt(2*GRAVITY)*(seams+deckArea*std::sqrt(head));
            if (!awash && !leaking && waterKg>0) flow=-std::min(18.0,waterKg/h);
            waterKg=std::clamp(waterKg+h*flow,0.0,stats.maxVolume*WATER_DENSITY);
            flooded=std::min(1.0,waterKg/std::max(1.0,reserve));
            // Interpolate from the current waterplane to deck level.
            // Volume rises quadratically as the section flares out.
            const double a=std::clamp(WATER_DENSITY*p.waterplaneArea*p.freeboard /
                                      std::max(1.0,reserve),0.0,1.0);
            immersion=flooded>0 ? p.freeboard*2*flooded/(a+std::sqrt(a*a+4*(1-a)*flooded)) : 0;
            const double deficit=waterKg-stats.floatMargin;
            sinking=lost || deficit>=0;
            if (sinking) {
                const double excess=std::max(0.0,deficit)/(WATER_DENSITY*std::max(1.0,p.waterplaneArea));
                const double descent=capsized ? 0.3+flooded : std::clamp(std::sqrt(GRAVITY*excess),0.3,3.0);
                sinkDepth=std::min(12.0,sinkDepth+h*descent);
                if (sinkDepth>=std::max(3.0,2*(p.draft+p.freeboard))) lost=true;
            } else sinkDepth=std::max(0.0,sinkDepth-h*1.5);
        }
        pose.heel=roll;
        // Rotate about the loaded waterline rather than the top of the deck.
        pose.heaveY-=immersion+sinkDepth+(p.freeboard-immersion)*(1-std::cos(roll));
    }
};

} // namespace sea
