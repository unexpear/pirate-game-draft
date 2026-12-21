// Exercise complete encounter transitions without a renderer or SDL events.
#include "controls.hpp"
#include "duel.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char* message) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
        if (!ok) ++failures;
    };
    using Stage = sea::Duel::Stage;
    sea::ZoneMap zones{0, 120};
    const auto waves = sea::makeWaveField("sea-trial-native");
    sea::Helm player{};
    sea::Ship ship = sea::makeShipFromConfig({});
    sea::Duel duel;
    float time = 0;
    auto tick = [&](sea::Orders orders = {}, float dt = 0.05f) {
        time += dt;
        player.pose = sea::computeFloatPose(ship, waves, time, player.x, player.z, player.heading);
        duel.update(dt, time, waves, zones, ship, player, orders);
    };
    auto advance = [&](int n) { while (n-- > 0) tick(); };
    auto shoot = [&]() {
        duel.incoming = {{0, 0, 0, 0, 0, 0, 1}};
        duel.enemyReload = 2;
        tick();
    };
    constexpr float pi = std::numbers::pi_v<float>;
    auto aim = [&] { return sea::aim(player, duel.patrol, duel.enemy.bounds); };
    duel.patrol = {26, 0, 0, 0, {}};
    check(aim().side == 1 && aim().aligned && aim().turnDegrees == 0, "Starboard broadside on the beam");
    player.heading = pi / 2;
    duel.patrol = {16, 26, 0, 0, {}};
    check(aim().side == -1 && !aim().aligned && aim().turnDegrees > 0, "Turn right to bring a bow target onto the port beam");
    player = {};
    duel.patrol = {26, 0, 0, 11, {}};
    check(aim().turnDegrees < 0 && !aim().aligned, "Gunnery advice leads a moving target");
    duel.patrol = {26, 0, 0, 0, {}};
    tick({true});
    check(duel.shots.size() == 2 && duel.reload > 0, "Space fires the whole battery");
    if (duel.shots.empty()) return 1;
    const float reload = duel.reload;
    const double shotX = duel.shots[0].x;
    tick({true, true, true}, 0);
    check(duel.reload == reload && duel.shots[0].x == shotX && duel.braceTime == 0, "Paused combat ignores input and freezes projectiles");
    tick({true});
    check(duel.shots.size() == 2, "Reload prevents double fire");
    tick({false, true});
    shoot();
    check(duel.blockTime > 0 && sea::getShipStats(ship).damageRatio == 0 && duel.incoming.empty(), "Brace absorbs incoming fire");
    advance(15);
    tick({false, true});
    shoot();
    check(duel.braceTime == 0 && duel.hurtTime > 0 && sea::getShipStats(ship).damageRatio > 0, "Cannot brace again during cooldown");
    check(duel.hitTime > 0 && sea::getShipStats(duel.enemy).damageRatio > 0, "Aimed broadside damages a moving patrol");
    advance(45);
    tick({true, true});
    check(duel.braceTime > 0 && duel.shots.empty(), "Bracing takes priority over firing once recharged");

    player.z = 25;
    duel.shots = duel.incoming = {{0, 0, 20, 0, 0, 0, 1}};
    tick({true, true});
    check(duel.shots.empty() && duel.incoming.empty(), "Truce begins exactly at the buoy line and clears both volleys");
    duel.patrol = {0, 25, 0, 0, {}};
    tick();
    check(std::hypot(duel.patrol.x, duel.patrol.z - 120) >= 94.999f &&
          (std::abs(duel.patrol.x) >= 4.85f || std::abs(duel.patrol.z - player.z) > 13),
          "Overlapping patrol at a buoy clears both hull and truce");
    player = {};
    duel = {};
    duel.patrol = {8, 0, 0, 0, {}};
    for (auto& piece : duel.enemy.pieces) piece.damage = 1;
    tick();
    check(duel.stage == Stage::Struck && duel.sink == 0 && duel.incoming.empty(), "Flooded patrol surrenders within the hit frame");
    auto surrendered = duel;
    player.speed = 5;
    tick({false, false, true});
    check(duel.stage == Stage::Struck, "Cannot board at speed");
    player.speed = 0;
    tick({false, false, true});
    check(duel.stage == Stage::Boarding, "Slow approach starts boarding");
    player.x = -16;
    tick();
    check(duel.stage == Stage::Struck, "Moving out of range interrupts boarding");
    player.x = 0;
    tick({false, false, true});
    advance(35);
    check(duel.stage == Stage::Captured && duel.prizes == 1 && duel.sunk == 0 && duel.sink == 0, "Taking a prize stops flooding and credits once");
    player.z = 32;
    advance(100);
    check(duel.stage == Stage::Captured && duel.prizes == 1, "Safe waters delay the next encounter");
    player.z = 0;
    tick();
    check(duel.stage == Stage::Fighting && duel.prizes == 1 && aim().range > 118 && duel.level >= 1 &&
          sea::zoneLevel(zones, duel.patrol.x, duel.patrol.z) > 0, "New patrol arrives offshore at a safe distance");
    duel = surrendered;
    advance(365);
    check(duel.stage == Stage::Foundering && duel.sink > 0, "Missed boarding window starts foundering");
    advance(85);
    check(duel.stage == Stage::Sunk && duel.sunk == 1 && duel.prizes == 0, "Sunken patrol counts exactly once");

    using sea::Weapon;
    check(sea::weaponAt(2 * pi) == Weapon::Bow && sea::weaponAt(-pi) == Weapon::Stern &&
          sea::weaponAt(-pi / 2) == Weapon::Port && sea::weaponAt(pi / 2) == Weapon::Starboard,
          "The four camera sectors select the corresponding weapons across a full turn");
    check(sea::weaponAt(pi / 4) == Weapon::Starboard && sea::weaponAt(-3 * pi / 4) == Weapon::Port &&
          sea::weaponAt(pi / 4 - 0.01f) == Weapon::Bow && sea::weaponAt(3 * pi / 4 + 0.01f) == Weapon::Stern,
          "Guns own the sector boundaries at 45 and 135 degrees");
    player = {};
    ship = sea::makeShipFromConfig({});
    duel = {};
    duel.holdFire = true;
    duel.patrol = {24, 0, 0, 0, {}};
    advance(40);
    check(duel.holdFire && duel.incoming.empty() && duel.patrol.speed == 0, "Patrol holds position and fire on approach");
    tick({.fire = true, .weapon = Weapon::Port});
    check(!duel.holdFire && !duel.incoming.empty() && !duel.shots.empty() && duel.shots.front().vx < 0,
          "A shot to port breaks the ceasefire even with a target to starboard");
    duel = {};
    duel.holdFire = true;
    player.z = -18;
    tick();
    check(!duel.holdFire && duel.patrol.speed > 0, "Sailing beyond the approach resumes pursuit");
    player = {};
    player.heading = pi / 2;
    duel = {};
    tick({.fire = true, .weapon = Weapon::Starboard});
    check(!duel.shots.empty() && duel.shots.front().vz < 0, "Starboard guns turn with the ship");
    duel = {};
    tick({.fire = true, .weapon = Weapon::Bow, .aimYaw = pi});
    check(duel.shots.size() == 1 && duel.shots[0].chain && duel.shots[0].vx > 0 &&
          std::abs(duel.shots[0].vx + duel.shots[0].vz) < 0.001,
          "Bow chain shot is limited to a 45 degree traverse");
    duel = {};
    duel.patrol = {15, 0, 0, 0, {}};
    tick({.fire = true, .weapon = Weapon::Bow});
    advance(8);
    bool hullIntact = true;
    for (const auto& p : duel.enemy.pieces)
        if (p.type != "mast" && p.damage > 0) hullIntact = false;
    check(duel.shots.empty() && duel.hitTime > 0 && sea::rigIntegrity(duel.enemy) == 0.5 && hullIntact,
          "A chain hit halves rig integrity and leaves the hull intact");

    duel = {};
    duel.patrol = {-9.5f, 0, 0, 0, {}};
    tick({.fire = true, .weapon = Weapon::Stern});
    const float aft = -float(ship.bounds.length / 2 + 1);
    check(duel.kegs.size() == 1 && std::abs(duel.kegs[0].x - aft) < 0.001f &&
          std::abs(duel.kegs[0].z) < 0.001f && duel.shots.empty(), "Stern weapon drops a keg behind a turned hull");
    tick({.fire = true, .weapon = Weapon::Stern});
    advance(6);
    check(duel.kegs.size() == 1 && duel.flash == 0 && sea::getShipStats(duel.enemy).damageRatio == 0,
          "Keg has a short arming delay and cannot be dropped twice during reload");
    advance(5);
    const double afterBlast = sea::getShipStats(duel.enemy).damageRatio;
    check(duel.kegs.empty() && duel.flash > 0 && std::abs(duel.blastX - aft) < 0.001f &&
          afterBlast > 0 && sea::rigIntegrity(duel.enemy) == 1, "Armed keg blasts a nearby hull at the drop point");
    advance(12);
    check(duel.flash == 0 && sea::getShipStats(duel.enemy).damageRatio == afterBlast,
          "Blast fades and cannot deal damage twice");
    duel = {};
    duel.patrol = {300, 0, 0, 0, {}};
    tick({.fire = true, .weapon = Weapon::Stern});
    advance(165);
    check(duel.kegs.empty() && duel.flash == 0 && sea::getShipStats(duel.enemy).damageRatio == 0,
          "Untouched kegs expire safely");
    tick({.fire = true, .weapon = Weapon::Stern});
    player.z = 26;
    tick();
    check(duel.kegs.empty(), "Entering harbour removes deployed kegs");

    sea::Sails sails;
    sails.step(1); sails.step(-1); sails.step(-1);
    check(sails.tier == 0, "Rapid taps each step one tier");
    for (int i = 0; i < 20; ++i) sails.update(0.05f, true, false);
    sails.update(0.1f, false, false);
    check(sails.tier == 3, "Holding W latches travel speed");
    sails.step(-1);
    check(sails.tier == 2, "S drops travel speed by one tier");
    sea::Orbit orbit;
    orbit.drag(600, 240);
    orbit.scroll(1000);
    check(orbit.manual && std::abs(orbit.yaw) <= pi && orbit.elevation <= 1.15f && orbit.zoom >= 0.55f,
          "Orbit angles and close zoom are bounded");
    orbit.drag(-400, -400); orbit.scroll(-1000);
    check(orbit.elevation >= -0.27f && orbit.zoom <= 2.4f, "Zoom out and low camera stop at the limits");
    return failures ? 1 : 0;
}
