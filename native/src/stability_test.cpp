// Controlled sea trials. Use the same hydrostatics, wind and waves as
// the game so changes in the lofted geometry affect the safety checks.
#include "lofting.hpp"
#include "stability.hpp"

#include <cstdio>

namespace {
using namespace sea;
struct Trial {
    Ship boat;
    HullProfile hull;
    Stats stats;
    explicit Trial(const ShipConfig& cfg={}) :
        boat(makeShipFromConfig(cfg)), hull(bakeHullProfile(boat)), stats(getShipStats(boat)) {}

    Stability sail(double canvas, int seconds, double crosswind=1, double rudder=0,
                   bool swell=false, int fps=30) const {
        Stability s;
        const auto waves=makeWaveField("sea-trial-native");
        for (int i=0; i<seconds*fps; ++i) {
            const double t=double(i)/fps;
            auto pose=swell ? computeFloatPose(boat,waves,t,0,4*t,0,&hull) : FloatPose{};
            s.update(1.0/fps,hull,stats,pose,canvas,0.95,crosswind,4,rudder);
        }
        return s;
    }
};
} // namespace

int main() {
    int failed=0;
    auto check=[&](bool ok,const char* name) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",name);
        if (!ok) ++failed;
    };
    const Trial sloop;
    const auto dry=stabilityReport(sloop.hull);
    check(!dry.capsizeRisk && dry.reefSafe && dry.deckAngle>0 && dry.deckAngle<1,
          "The starting sloop has positive stability and deck clearance at full sail");
    ShipConfig cfg;
    shipyard::threeMaster(cfg);
    const Trial sample(cfg);
    check(!sloop.sail(1,60,1,0,true).lost && !sample.sail(1,60,1,0,true).lost &&
          !stabilityReport(sample.hull).capsizeRisk,"The reference designs survive a full-sail minute in the game's swell");

    const auto starboard=sloop.sail(1,10);
    const auto port=sloop.sail(1,10,-1);
    const auto reef=sloop.sail(0.55,10);
    check(starboard.roll>reef.roll && reef.roll>0 && std::abs(starboard.roll+port.roll)<1e-7 &&
          sloop.sail(0,10).roll==0,"Heeling moment changes side across tacks and diminishes under reefed sails");
    check(sloop.sail(0,10,0,1).roll<0 && sloop.sail(0,10,0,-1).roll>0,"A turn at speed rolls the ship outwards");
    check(std::abs(sloop.sail(1,10,1,0,false,10).roll-starboard.roll)<1e-5,
          "Low frame rates preserve the roll trajectory");
    auto listed=sloop;
    listed.hull.listArm=0.08;
    const auto toStarboard=listed.sail(0,10);
    listed.hull.listArm=-0.08;
    const auto toPort=listed.sail(0,10);
    check(toStarboard.roll>0 && std::abs(toStarboard.roll+toPort.roll)<1e-7 &&
          stabilityReport(listed.hull).capsizeRisk,
          "Asymmetric flotation causes a list even without wind and reduces the safe sail area");

    cfg={};
    cfg.width=5;
    cfg.masts={{0.34,12,7},{0.56,12,7}};
    const Trial tall(cfg);
    const auto forecast=stabilityReport(tall.hull);
    const auto knockdown=tall.sail(1,30,1,0,true);
    check(tall.hull.gm>0 && forecast.capsizeRisk && forecast.reefSafe && knockdown.capsized &&
          !tall.sail(0.55,30,1,0,true).lost,"An over-canvassed ship can be saved by reefing despite positive upright GM");
    check(knockdown.lost && knockdown.sinking && knockdown.sinkDepth==12 &&
          knockdown.roll>3 && knockdown.drive()==0,"The overturned hull rolls through 90 degrees and submerges");
    cfg.width=6;
    const Trial wider(cfg);
    check(!stabilityReport(wider.hull).capsizeRisk && !wider.sail(1,30,1,0,true).lost,
          "More beam supports the same tall rig");
    cfg={};
    cfg.width=3;
    const Trial narrow(cfg);
    auto lost=narrow.sail(0,8,0,0,true);
    check(narrow.hull.gm<0 && lost.capsized,"A top-heavy design can turn turtle under bare poles");
    const auto side=lost.roll;
    FloatPose pose;
    lost.update(0.5,sloop.hull,sloop.stats,pose,0,0,0,0,0);
    check(lost.capsized && lost.lost && side*pose.heel>0 && std::abs(pose.heel)>=std::abs(side),
          "Changing load cannot right a ship that has already rolled past 90 degrees");

    Stability wet;
    wet.roll=dry.deckAngle+0.02;
    pose={};
    wet.update(0.05,sloop.hull,sloop.stats,pose,0,0,0,0,0);
    check(wet.awash && wet.flow>0 && wet.waterKg>0 && wet.immersion>0 && wet.drive()<1 &&
          pose.heel==wet.roll && pose.heaveY<0,"A submerged rail admits water, deepens draft and reduces drive");
    for (int i=0; i<300; ++i) {
        pose={};
        wet.update(0.05,sloop.hull,sloop.stats,pose,0,0,0,0,0);
    }
    check(!wet.lost && !wet.awash && wet.waterKg==0 && wet.immersion==0,
          "An upright hull clears a small amount of shipped water");

    Stability breach;
    cfg={};
    cfg.bends={{3,0,1,0.20,0},{3,0,-1,0.20,0}};
    const Trial gap(cfg);
    pose={};
    breach.update(0.1,gap.hull,gap.stats,pose,0,0,0,0,0);
    const auto first=breach.waterKg;
    check(breach.leaking && first>0 && !breach.awash && breach.flooded>0 && !breach.lost,
          "A submerged gap starts progressive flooding below the deck");
    pose={};
    breach.update(0,gap.hull,gap.stats,pose,1,1,1,4,1);
    check(first==breach.waterKg && breach.roll==0 && pose.heaveY<0,"Pausing preserves the flooded waterline");
    for (int i=0; i<1200 && !breach.lost; ++i) {
        pose={};
        breach.update(0.1,gap.hull,gap.stats,pose,0,0,0,0,0);
    }
    check(breach.lost && breach.sinking && !breach.capsized && breach.flooded==1,
          "A persistent leak can exhaust all reserve and sink a level ship");

    cfg={};
    cfg.cargoMass=sloop.stats.floatMargin+200;
    const Trial loaded(cfg);
    Stability heavy;
    pose={};
    heavy.update(0.5,loaded.hull,loaded.stats,pose,0,0,0,0,0);
    check(heavy.sinking && !heavy.lost && heavy.sinkDepth>0,"Negative buoyancy starts a descent while recovery is possible");
    pose={};
    heavy.update(2,sloop.hull,sloop.stats,pose,0,0,0,0,0);
    check(!heavy.sinking && !heavy.lost && heavy.sinkDepth==0,"Shedding weight early recovers buoyancy");
    return failed ? 1 : 0;
}
