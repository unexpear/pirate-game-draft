// Construction, sea trials and returning ashore without a graphics device.
#include "construction.hpp"
#include "shore.hpp"
#include "harbor.hpp"
#include <cstdio>

int main() {
    int failed = 0;
    auto check = [&](bool ok, const char* label) {
        std::printf("%s: %s\n",ok ? "PASS" : "FAIL",label);
        if (!ok) ++failed;
    };
    using namespace sea;
    using namespace shipyard;
    const Ship hull = makeShipFromConfig({});
    const auto stock = bakeHullProfile(hull);
    const auto english = BuildTradition::English;
    Construction work;
    work.start(hull,english);
    check(work.choices(hull) == 1 && !work.fit(hull,1) && !work.fit(hull,-1) &&
          work.fit(hull,0) && work.piece(hull,0).type=="keel","The backbone starts with the keel");
    work.finishStep(hull);
    check(work.placed==3 && work.choices(hull)>3 && work.piece(hull,3).type=="rib",
          "Complete the two posts without skipping ahead");
    const auto last = work.placed+work.choices(hull)-1;
    const auto rib = work.piece(hull,last).id;
    check(work.fit(hull,last) && work.assembled(hull).pieces.back().id==rib &&
          !work.fit(hull,last+1),"Frames can be raised in reverse while planking waits");
    work.undo();
    check(work.placed==3 && work.fit(hull,3) && work.assembled(hull).pieces.back().id==rib,
          "Undo returns the selected frame to the top of the work list");
    work.finishStep(hull);
    const int before = work.placed;
    const int bay = work.placed+work.choices(hull)-1;
    check(!work.fit(hull,bay+1) && work.fit(hull,bay,true) && work.placed==before+2 &&
          work.piece(hull,before).position.x == -work.piece(hull,before+1).position.x &&
          work.piece(hull,before).bay == work.piece(hull,before+1).bay,
          "Mirror takes a pair from a chosen bay on this course only");
    work.undo();
    check(work.placed==before && work.fit(hull,before) && work.placed==before+1,
          "Undo a pair and fit a single plank by hand");
    work.finish();
    check(work.complete() && work.choices(hull)==0 && !work.fit(hull,work.total()) &&
          serialize(work.assembled(hull))==serialize(hull),"Finish all yields the exact plan");
    work.undo();
    check(work.placed==before+1 && !hasDeck(work.assembled(hull)),"Undo restores a partial hull after assistance");
    work.start(hull,BuildTradition::Viking);
    work.finishStep(hull);
    check(work.piece(hull,work.placed).type=="plank" && work.choices(hull)>2,
          "Shell-first construction opens the garboards before the ribs");
    auto leak = hull;
    auto it = std::find_if(leak.pieces.begin(),leak.pieces.end(),[](const Piece& p){return p.type=="plank";});
    it[1] = *it;
    check(!validateShip(leak).valid,"Duplicating a plank cannot seal a gap in the opposite side");

    ShipConfig plan;
    setHalfBeam(plan,0,-1.23,0.25);
    check(std::abs(halfBeamAt(plan,stationU[0])-1.25)<1e-8,"Snap to the same metre grid on either side");
    setHalfBeam(plan,0,1.23,0);
    check(std::abs(halfBeamAt(plan,stationU[0])-1.23)<1e-8,"Free drawing preserves a custom width");
    setBilge(plan,0.2,0.1);
    check(plan.bilge==0.35 && bakeHullProfile(makeShipFromConfig(plan)).gm<0,"A sharp floor can have negative stability");
    const auto stations = plan.beamStations;
    check(widenForStability(plan,0,0.25) && plan.beamStations==stations && plan.bilge==0.35 &&
          std::fmod(plan.width,0.25)==0 && bakeHullProfile(makeShipFromConfig(plan)).gm>=0.1,
          "Stability help respects the grid and preserves the chosen curves");
    plan.cannonCount = 6;
    plan.material = "pine";
    const auto data = blueprint(plan,BuildTradition::Roman);
    ShipConfig current;
    current.name = "Compass";
    current.cargoMass = 150;
    auto method = english;
    check(readBlueprint(data,current,method) && blueprint(current,method)==data &&
          current.name=="Compass" && current.cargoMass==150,"Plan round trip keeps current identity and load");
    check(!readBlueprint(data+" trailing",current,method) &&
          !readBlueprint("ST2 9 4 3 pine 4 0 0.7 0.95 0.7 1.1",current,method) &&
          !readBlueprint("ST1 90 4 3 oak 2 0 0.7 0.95 0.7",current,method) &&
          blueprint(current,method)==data,"Invalid plans leave the current build untouched");
    ShipConfig cfg;
    auto active = hull;
    auto profile = stock;
    Refit refit;
    refit.begin(cfg,hull);
    refit.shape.bilge = 0.79;
    int placed = 0;
    refit.reshape(cfg,hull,placed);
    check(refit.launch(cfg,active,profile) && active.bilge==cfg.bilge && profile.gm>stock.gm &&
          profile.draft<stock.draft && profile.turnFactor!=stock.turnFactor,
          "Underwater edits alone change the launched ship and handling");
    refit.begin(cfg,active);
    refit.setLoad(getShipStats(active).floatMargin+200);
    check(!refit.launch(cfg,active,profile) && active.systems.cargo_mass==0,
          "Rejecting an overloaded plan leaves the sailing ship untouched");
    refit.setLoad(800);
    check(refit.launch(cfg,active,profile) && active.systems.cargo_mass==800 &&
          profile.draft>stock.draft-0.05 && cfg.cargoMass==0,
          "Launch commits test cargo without changing the reset load");
    auto loaded = hull;
    loaded.systems.cargo_mass = 500;
    const auto laden = bakeHullProfile(loaded);
    check(!getShipStats(loaded).sinking && laden.freeboard>0 && laden.freeboard<stock.freeboard,
          "Loaded waterline agrees with the launch check");
    damageRig(loaded,0.5);
    check(bakeHullProfile(loaded).draft==laden.draft,"Rig damage cannot flood the hold");

    for (auto ship : {hull,makeShipFromConfig({.length=8,.width=3,.beamStations=stationMin}),
                     makeShipFromConfig({.length=24,.width=9,.beamStations=stationMax})}) {
        DeckWalker deck;
        deck.board(ship);
        const float here = deck.z;
        bool clear = deck.clear(ship,deck.x,deck.z);
        for (int i=0; i<150; ++i) {
            deck.update(ship,0.05f,i>=8,0,i<8);
            clear &= deck.clear(ship,deck.x,deck.z);
        }
        check(clear && deck.z>here+0.3f && deck.z<ship.bounds.length/2,"Captain can leave the wheel and stays on deck");
    }
    float speed = 0, heading = 0;
    Handling wheel;
    wheel.update(0.1f,stock,2,1,1,1,speed,heading);
    check(wheel.rudder>0 && wheel.rudder<1 && heading>0 && wheel.cameraLag<0 && speed>0,
          "Rudder and chase camera ease into the turn");
    const float moving = speed;
    wheel.update(0,stock,0,0,0,0,speed,heading);
    check(speed==moving,"Paused helm does not change speed");
    for (int i=0; i<200; ++i) wheel.update(0.1f,stock,2,0,1,1,speed,heading);
    check(wheel.rudder<0.001f && std::abs(speed-fullSailSpeed(stock))<0.001f,
          "Full sail converges on the preview speed in ideal wind");
    for (int i=0; i<200; ++i) wheel.update(0.1f,stock,0,0,0,0,speed,heading);
    check(speed==0 && wheel.canvas<0.001f,"Furling coasts to a stop without reversing");

    // Sail the starting approach at half sail without turning.
    wheel = {};
    heading = 0;
    float x = 0, z = -120;
    bool reached = false;
    for (int i=0; i<300; ++i) {
        const float wind = 1.65f + 0.001f*i;
        wheel.update(0.1f,stock,1,0,float(sailPower(180-wind*180/std::numbers::pi_v<float>)),1,speed,heading);
        if (harbor::sail(x,z,heading,speed*0.1f,stock)) break;
        if (Shore::canDock(x,z,speed,std::hypot(x,z)<=95)) { reached=true; break; }
    }
    check(reached && !Shore::canDock(x,z,8,true) && !Shore::canDock(x,z,0,false),
          "Half sail reaches the quay and mooring respects speed and truce");
    Ledger ledger;
    Shore shore;
    ledger.victory(true,2);
    shore.visit(port::Stop::Market,ledger);
    shore.visit(port::Stop::Market,ledger);
    check(ledger.delivery && ledger.plunder==0 && ledger.crowns==90,"Sell a prize once and take provisions");
    shore.visit(port::Stop::Tavern,ledger);
    ledger.victory(false,1);
    shore.visit(port::Stop::Tavern,ledger);
    shore.visit(port::Stop::Tavern,ledger);
    check(ledger.crowns==170 && ledger.reward==0 && ledger.bounty && ledger.plunder==1,
          "Courier and bounty rewards pay once each");
    return failed ? 1 : 0;
}
