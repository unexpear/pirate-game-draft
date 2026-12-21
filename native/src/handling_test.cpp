// Compare hulls and rigs in identical wind, independent of the renderer.
#include "voyage.hpp"

#include <cstdio>

int main() {
    using namespace sea;
    int failed = 0;
    auto check = [&](bool ok, const char* name) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL",name);
        if (!ok) ++failed;
    };
    const auto stock = bakeHullProfile(makeShipFromConfig({}));
    check(std::abs(stock.helmBias) < 0.001 && std::abs(stock.trim) < 0.001 &&
          stock.frameStrain == 0 && stock.overload == 0 && stock.driveEfficiency == 1,
          "The reference sloop trims level and sails straight");

    ShipConfig plan;
    auto build = [&] { return makeShipFromConfig(plan); };
    auto profile = [&] { return bakeHullProfile(build()); };
    plan.masts = {{0.33,8.52,5.8}};
    auto aft = profile();
    plan.masts.front().u = 0.72;
    auto fore = profile();
    check(aft.helmBias < -0.12 && fore.helmBias > 0.12 &&
          aft.sailCentre < aft.lateralCentre && fore.sailCentre > fore.lateralCentre,
          "Moving a mast from aft to forward changes weather helm into lee helm");
    check(aft.trim > 0 && fore.trim < 0 && computeFloatPose(build(),{},0).pitch == fore.trim,
          "Redistributing rig weight changes resting pitch");
    auto drift = [](const HullProfile& hull, float wind, int tier=2, float integrity=1.0f) {
        Handling helm;
        float speed = 0, heading = 0;
        for (int i=0; i<60; ++i)
            helm.update(1.0f/60,hull,tier,0,0.90f,integrity,speed,heading,wind);
        return heading;
    };
    check(drift(aft,1)<0 && drift(fore,1)>0 && drift(fore,-1)<0 && drift(fore,0)==0 &&
          drift(fore,1,0)==0 && drift(fore,1,2,0)==0,
          "Turning moment reverses across tacks and vanishes with no side force or canvas");
    check(drift(fore,1,1)<drift(fore,1) && reachSpeed(fore)<reachSpeed(stock),
          "Reefing eases the helm and an unbalanced rig loses drive");

    plan.masts = {{0.33,7,5},{0.57,7,5}};
    const auto spread = profile();
    plan.masts = {{0.40,7,5},{0.50,7,5}};
    const auto crowded = profile();
    check(spread.sailArea == crowded.sailArea && spread.sailArea > stock.sailArea &&
          spread.driveEfficiency > crowded.driveEfficiency &&
          spread.accelFactor > crowded.accelFactor && spread.topSpeedFactor > crowded.topSpeedFactor,
          "Crowding the same canvas reduces effective drive and acceleration");
    plan.masts = {{0.33,6.0,3.0},{0.57,8.0,6.0}};
    auto damaged = build();
    const auto fresh = bakeHullProfile(damaged);
    damageRig(damaged,1);
    const auto stripped = bakeHullProfile(damaged);
    check(std::abs(rigIntegrity(damaged) - 48.0/66) < 1e-8 &&
          std::abs(stripped.sailCentre - 0.57*plan.length)<1e-8 &&
          stripped.helmBias>fresh.helmBias && stripped.displacementMass==fresh.displacementMass,
          "Losing the smaller aft sail shifts pressure forward and preserves rig weight");
    plan.masts = {{0.34,12,7},{0.56,12,7}};
    const auto tall = profile();
    check(tall.draft>spread.draft && tall.gm<spread.gm && tall.overload>0.5 &&
          tall.effortHeight>spread.effortHeight && reachSpeed(tall)<fullSailSpeed(tall),
          "A tall rig on a light hull raises the centre of pressure and spills drive");
    plan.width = 7;
    const auto wide = profile();
    check(wide.gm>tall.gm && wide.overload<tall.overload && wide.heelFactor<tall.heelFactor,
          "Extra beam can support a larger sail plan");
    float speed=0, heading=0;
    Handling helm;
    const float cross=std::sin(110.0f*std::numbers::pi_v<float>/180.0f);
    for (int i=0; i<500; ++i) helm.update(0.05f,tall,2,0,1,1,speed,heading,cross);
    check(std::abs(speed-reachSpeed(tall))<0.001f,"The loaded reach estimate matches steady speed");

    // On this long hull both 36 cm bays lie between the old uniform
    // sampling stations. Changing the centre frame must still move water.
    plan = {};
    plan.length = 24;
    plan.ribs = {{0,0,.67},{.25,.8,.67},{.485,.9,.67},{.5,.9,.67},
                 {.515,.9,.67},{.75,.6,.67},{1,0,.67}};
    const double rounded = getShipStats(build()).maxVolume;
    plan.ribs[3].bilge = .35;
    check(validRibs(plan) && getShipStats(build()).maxVolume<rounded,
          "Even a close pair of frames changes displacement capacity");

    plan = {};
    plan.ribs = ribLayout(plan);
    plan.ribs[4].breadth = 0.15;
    const auto kink = profile();
    check(kink.frameStrain>0.4 && kink.maxSpan==stock.maxSpan && kink.dragFactor>stock.dragFactor,
          "An unfair run of planks increases strain even at regular spacing");
    plan.ribs.clear();
    plan.ribs = ribLayout(plan);
    plan.ribs.erase(plan.ribs.begin()+4, plan.ribs.begin()+6);
    const auto weak = profile();
    check(weak.maxSpan==4.5 && weak.weakBay==3 && weak.frameStrain>0.9,
          "The three-bay unsupported span identifies the correct weak seam");

    auto trial = build();
    helm = {};
    speed=heading=0;
    auto sail = [&](int ticks,int tier) {
        for (int i=0; i<ticks; ++i) {
            helm.update(0.05f,weak,tier,0,1,1,speed,heading,1);
            helm.applyStrain(trial,weak);
        }
    };
    sail(210,3);
    const auto peak = helm.strainTime;
    check(peak>10 && getShipStats(trial).damageRatio==0,"Travel gives a warning before seams start opening");
    sail(160,1);
    check(helm.strainTime==0 && getShipStats(trial).damageRatio==0,
          "Half sail unloads the frames and clears accumulated strain");
    sail(260,2);
    int openings = 0;
    for (const auto& p : trial.pieces)
        if (p.damage>0) openings += p.bay==weak.weakBay && p.strake==0 ? 1 : 100;
    check(openings==1 && helm.leakingBay(trial,weak) && bakeHullProfile(trial).draft>weak.draft,
          "Sustained overloading opens the weakest garboard and admits water");
    sail(500,1);
    for (auto& p : trial.pieces) p.damage = 0;
    sail(500,1);
    check(!helm.leakingBay(trial,weak) && getShipStats(trial).damageRatio==0 && bakeHullProfile(trial).draft==weak.draft,
          "Repairing and staying reefed keeps the hull dry");
    return failed ? 1 : 0;
}
