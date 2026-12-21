// Run geometry, resistance and flooding checks on actual hand-fitted boards.
#include "lofting.hpp"
#include "plank.hpp"
#include "stability.hpp"
#include "voyage.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace sea;
bool near(double a,double b) { return std::abs(a-b)<1e-9; }
bool same(Vec3 a,Vec3 b) { return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z); }

const Piece& strip(const Ship& ship,int bay,int row,int side) {
    for (const auto& p:ship.pieces)
        if (p.type=="plank" && p.bay==bay && p.strake==row && (p.position.x<0?-1:1)==side) return p;
    std::abort();
}
} // namespace

int main() {
    int failed=0;
    auto check=[&](bool ok,const char* name) {
        std::printf("%s: %s\n",ok?"PASS":"FAIL",name);
        if (!ok) ++failed;
    };
    ShipConfig plan;
    const auto stock=makeShipFromConfig(plan);
    auto hull=[&]{return makeShipFromConfig(plan);};
    auto profile=[&]{return bakeHullProfile(hull());};
    const auto standard=profile();
    const PlankBend edit{3,1,-1,.07,.03};
    check(setPlankBend(plan,edit) && plan.bends.size()==1 && plankBend(plan,3,1,-1)==edit &&
          plankBend(plan,3,1,1).bow==0,"Port and starboard can be fitted independently");
    const auto curved=hull();
    const auto& a=strip(stock,3,1,-1);
    const auto& b=strip(curved,3,1,-1);
    const auto first=plankCorners(curved,b,0), last=plankCorners(curved,b,plankSections-1);
    const auto firstFair=plankCorners(stock,a,0), lastFair=plankCorners(stock,a,plankSections-1);
    check(same(first[0],firstFair[0]) && same(first[3],firstFair[3]) &&
          same(last[1],lastFair[1]) && same(last[2],lastFair[2]),"Both ends stay fastened to the ribs");
    const auto mid=plankCorners(curved,b,plankSections/2);
    const auto midFair=plankCorners(stock,a,plankSections/2);
    check(near(midFair[0].x-mid[0].x,.04) && near(midFair[3].x-mid[3].x,.10) &&
          near(a.position.x-b.position.x,.07),"Twist eases one edge and pulls in the other");
    bool closed=true;
    for (int i=1;i<plankSections;++i) {
        const auto q=plankCorners(curved,b,i), prev=plankCorners(curved,b,i-1);
        closed &= same(prev[1],q[0]) && same(prev[2],q[3]);
    }
    const auto fit=plankFit(curved,edit);
    const auto neighbour=plankFit(curved,{3,2,-1});
    check(closed && near(fit.gap,.10) && near(neighbour.gap,.10) && fit.strain>0 &&
          fit.length>plankFit(stock,{3,1,-1}).length && b.mass>a.mass,"The mesh, timber budget and joint estimate follow the same bend");
    check(profile().plankStrain>0 && profile().dragFactor>standard.dragFactor &&
          getShipStats(curved).maxVolume>getShipStats(stock).maxVolume,
          "A bent underwater course changes displacement, drag and load");
    setPlankBend(plan,edit,true);
    const auto mirrored=hull();
    const auto opposite=plankCorners(mirrored,strip(mirrored,3,1,1),plankSections/2);
    check(plan.bends.size()==2 && near(mid[0].x,-opposite[0].x) && near(mid[3].x,-opposite[3].x),
          "Mirroring gives equal outward offsets on both sides");
    auto saved=configFromShip(deserialize(serialize(mirrored)));
    check(saved.bends==plan.bends && validateShip(mirrored).valid,"A saved ship retains both fitted boards");
    setPlankBend(plan,{3,1,-1},true);
    check(plan.bends.empty() && near(profile().displacementVol,standard.displacementVol),
          "Fairing both boards restores the starter shape");

    setPlankBend(plan,{3,0,1,.08,.08});
    const auto open=profile();
    check(open.leakArea>.01 && open.weakStrake==0 && open.weakSide==1 && open.weakBay==3 &&
          near(open.frameStrain,open.plankStrain),"An unsupported underwater edge admits water in its actual bay");
    setPlankBend(plan,{3,1,1,.08,-.08});
    const auto matched=profile();
    check(near(matched.seamGap,0) && matched.leakArea==0 && matched.plankStrain>.10,
          "Matching both edges seals the hull but leaves excessive bending load");
    plan.bends.clear();
    setPlankBend(plan,{3,3,-1,.18,0});
    auto dry=hull();
    const auto high=profile();
    check(high.leakArea==0 && high.plankStrain>.10 && high.weakStrake==3 && high.weakSide==-1,
          "The same error at the rail stays dry above the waterline");
    Handling helm;
    helm.strainDamage=.25;
    helm.applyStrain(dry,high);
    check(near(strip(dry,3,3,-1).damage,.25) && strip(dry,3,0,-1).damage==0,
          "A working plank takes the damage ahead of the garboard");

    plan.bends={{3,0,1,.02,.02}};
    const auto starboard=profile();
    plan.bends.front().side=-1;
    const auto port=profile();
    setPlankBend(plan,{3,0,1,.02,.02});
    check(starboard.listArm<0 && near(port.listArm,-starboard.listArm) && near(profile().listArm,0) &&
          near(standard.listArm,0),"Extra immersed breadth lifts its own side and mirrored bends cancel list");
    auto motion=[&](double seconds) {
        Stability stability;
        const auto hydro=profile();
        const auto stats=getShipStats(hull());
        for (int i=0;i<int(seconds*30);++i) {
            FloatPose flat{};
            stability.update(1.0/30,hydro,stats,flat,0,0,0,0,0);
        }
        return stability;
    };
    plan.bends.erase(plan.bends.begin());
    const auto heeled=motion(30);
    check(!heeled.lost && !heeled.leaking && heeled.roll<0,
          "Asymmetric buoyancy produces a small list even in flat calm");
    plan.bends={{3,0,1,.08,.08},{3,1,1,.08,-.08}};
    plan.material="teak";
    check(profile().plankStrain>matched.plankStrain,"Timber choice changes strain for the same fitted bend");
    plan.material="oak";

    plan.bends.clear();
    setPlankBend(plan,{2,1,-1,.03,.02});
    setPlankBend(plan,{3,3,1,.04,.01});
    setPlankBend(plan,{4,0,1,.05,.02});
    const auto before=plan;
    shipyard::insertRib(plan,5.25,.25);
    remapBends(plan,before);
    check(validBends(plan) && plan.bends.size()==2 && near(plankBend(plan,2,1,-1).bow,.03) &&
          near(plankBend(plan,5,0,1).bow,.05),"Splitting a bay recuts only its own boards");
    const auto split=plan;
    plan.ribs.erase(plan.ribs.begin()+4);
    remapBends(plan,split);
    check(validBends(plan) && plan.bends.size()==2 && near(plankBend(plan,4,0,1).bow,.05),
          "Joining two bays restores later board indices");
    const auto untouched=plan;
    check(!setPlankBend(plan,{-1,0,-1,.01,0}) && !setPlankBend(plan,{3,4,-1,.01,0}) &&
          !setPlankBend(plan,{3,0,0,.01,0}) && !setPlankBend(plan,{3,0,1,.21,0}) &&
          !setPlankBend(plan,{3,0,1,0,std::numeric_limits<double>::quiet_NaN()}) && plan==untouched,
          "Invalid edits leave the hull untouched");
    plan.bends.push_back(plan.bends.front());
    check(!validBends(plan) && !validateShip(hull()).valid,"Duplicate board records fail validation");
    const auto flagship=makeShipFromConfig(enemyConfigForLevel(6));
    check(plankCorners(flagship,strip(flagship,0,1,1),0)[0].x>0,"The large patrol flagship still has a shell");
    return failed ? 1 : 0;
}
