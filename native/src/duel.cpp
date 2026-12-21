#include "duel.hpp"
#include "voyage.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sea {
namespace {

constexpr float pi = std::numbers::pi_v<float>;

struct Axis { float x, z; };
Axis bow(float heading) { return {std::sin(heading), std::cos(heading)}; }
Axis starboard(float heading) { return {std::cos(heading), -std::sin(heading)}; }
float dot(Axis a, Axis b) { return a.x * b.x + a.z * b.z; }

float radius(const Bounds& hull, float heading, Axis axis) {
    return 0.5f * (float(hull.length) * std::abs(dot(bow(heading), axis))
                 + float(hull.width) * std::abs(dot(starboard(heading), axis)));
}

// Separate overlapping hulls along the shortest axis. Move the patrol, so
// contact can never push the player onto land. At the truce line choose a
// different escape axis if resolving contact would put the patrol inside.
void separate(const Helm& player, const Bounds& hull, Helm& patrol, const Bounds& target, const ZoneMap& zones) {
    const Axis delta{patrol.x - player.x, patrol.z - player.z};
    const Axis port{patrol.x - float(zones.harborX), patrol.z - float(zones.harborZ)};
    float minimum = 1e6f;
    Axis shift{};
    for (Axis axis : {bow(player.heading), starboard(player.heading), bow(patrol.heading), starboard(patrol.heading)}) {
        const float limit = radius(hull, player.heading, axis) + radius(target, patrol.heading, axis) + 0.25f;
        const float offset = dot(delta, axis);
        if (std::abs(offset) >= limit) return;
        for (float sign : {-1.0f, 1.0f}) {
            const float distance = limit - offset * sign;
            const Axis step{axis.x * sign * distance, axis.z * sign * distance};
            if (distance < minimum && std::hypot(port.x + step.x, port.z + step.z) >= zones.safeRadius - 0.001) {
                minimum = distance;
                shift = step;
            }
        }
    }
    patrol.x += shift.x;
    patrol.z += shift.z;
}

void outsidePort(Helm& patrol, const ZoneMap& zones) {
    double x = patrol.x, z = patrol.z;
    keepOutsideCircle(x, z, zones.harborX, zones.harborZ, zones.safeRadius);
    patrol.x = float(x);
    patrol.z = float(z);
}

} // namespace

Weapon weaponAt(float yaw) {
    const float angle = std::remainder(yaw, 2 * pi);
    if (std::abs(angle) < pi / 4) return Weapon::Bow;
    if (std::abs(angle) > 3 * pi / 4) return Weapon::Stern;
    return angle < 0 ? Weapon::Port : Weapon::Starboard;
}

const char* weaponName(Weapon weapon) {
    switch (weapon) {
    case Weapon::Bow: return "Chain shot";
    case Weapon::Port: return "Port guns";
    case Weapon::Starboard: return "Starboard guns";
    case Weapon::Stern: return "Powder keg";
    default: return "Broadside";
    }
}

Broadside aim(const Helm& player, const Helm& patrol, const Bounds& target) {
    Axis delta{patrol.x - player.x, patrol.z - player.z};
    const float range = std::hypot(delta.x, delta.z);
    const float lead = patrol.speed * std::min(range / 34.0f, 1.2f);
    delta.x += std::sin(patrol.heading) * lead;
    delta.z += std::cos(patrol.heading) * lead;
    const Axis front = bow(player.heading);
    const float ahead = dot(front, delta);
    const float across = dot(starboard(player.heading), delta);
    const int side = across >= 0 ? 1 : -1;
    return {side, std::atan2(-side * ahead, std::abs(across)) * (180 / pi), range,
            std::abs(ahead) <= radius(target, patrol.heading, front)};
}

void Duel::spawn(float time, const ZoneMap& zones, const Helm& player) {
    auto roll = [&](double salt) {
        const double v = std::sin((time * 1.37 + salt) * 12.9898 + player.x * 0.0719 + player.z * 0.1237) * 43758.5453;
        return v - std::floor(v);
    };
    float angle = float(roll(1) * 2 * pi);
    const float distance = 120.0f + float(roll(2) * 70);
    // Reflect a spawn inside the truce to the opposite side of the player.
    // Projecting onto the nearest buoy can spawn a fresh enemy on top of us.
    auto place = [&]() {
        patrol = {player.x + std::sin(angle) * distance, player.z + std::cos(angle) * distance, angle + pi, 0, {}};
    };
    place();
    if (zoneLevel(zones, patrol.x, patrol.z) == 0) {
        angle += pi;
        place();
    }
    level = spawnLevel(zones, patrol.x, patrol.z, roll(3));
    enemy = makeShipFromConfig(enemyConfigForLevel(level));
    profile = bakeHullProfile(enemy);
    stage = Stage::Fighting;
    enemyReload = 1;
    window = boardTime = respawn = sink = 0;
    shots.clear();
    incoming.clear();
    kegs.clear();
}

bool Duel::alongside(const Helm& player) const {
    return std::hypot(player.x - patrol.x, player.z - patrol.z) < 12 && player.speed < 4.5f;
}

void Duel::update(float dt, float time, const std::vector<Wave>& waves,
                  const ZoneMap& zones, Ship& ship, const Helm& player, Orders orders) {
    if (dt <= 0) return;
    const bool truce = zoneLevel(zones, player.x, player.z) == 0;
    auto tick = [dt](float& t) { t = std::max(0.0f, t - dt); };
    tick(flash);
    if (orders.fire || truce || std::hypot(player.x - zones.harborX, player.z - zones.harborZ) > zones.safeRadius + 42)
        holdFire = false;
    tick(reload); tick(enemyReload); tick(braceTime); tick(braceCooldown);
    tick(hitTime); tick(hurtTime); tick(blockTime);

    if (resolved()) {
        tick(respawn);
        if (respawn <= 0 && !truce) spawn(time, zones, player);
    }
    if (truce) {
        // A volley cannot cross the boundary and hit after leaving harbour.
        shots.clear();
        incoming.clear();
        kegs.clear();
    } else if (orders.brace && braceCooldown <= 0 && stage == Stage::Fighting) {
        braceTime = 0.75f;
        braceCooldown = 3.0f;
    }

    outsidePort(patrol, zones);
    const bool fighting = stage == Stage::Fighting;
    const auto ai = fighting && !holdFire ? aiCaptain(patrol.x, patrol.z, patrol.heading, player.x, player.z, 28, enemyReload <= 0)
                             : AiOrders{0, 0, 0};
    profile = bakeHullProfile(enemy);
    const float full = fullSailSpeed(profile);
    const float desired = 0.5f * ai.sailTier * full * float(rigIntegrity(enemy));
    const float accel = fighting ? float(profile.accelFactor) : 0.8f;
    patrol.speed += (desired - patrol.speed) * std::min(dt * accel, 1.0f);
    const float turn = 1.2f * (1 - 0.55f * patrol.speed / (1.5f * full)) * float(profile.turnFactor);
    patrol.heading = std::remainder(patrol.heading + ai.steer * turn * dt, 2 * pi);
    patrol.x += std::sin(patrol.heading) * patrol.speed * dt;
    patrol.z += std::cos(patrol.heading) * patrol.speed * dt;
    outsidePort(patrol, zones);
    if (stage != Stage::Sunk && sink < 2) separate(player, ship.bounds, patrol, enemy.bounds, zones);
    patrol.pose = computeFloatPose(enemy, waves, time, patrol.x, patrol.z, patrol.heading, &profile);

    if (fighting && !truce) {
        if (ai.fireSide != 0) {
            incoming = fireBroadside(enemy, ai.fireSide, patrol.x, patrol.pose.heaveY, patrol.z, patrol.heading);
            enemyReload = 1.6f;
        }
        if (orders.fire && reload <= 0 && braceTime <= 0) {
            const float halfLength = float(ship.bounds.length * 0.5);
            if (orders.weapon == Weapon::Stern) {
                const Axis aft = bow(player.heading + pi);
                kegs.push_back({player.x + aft.x * (halfLength + 1), player.z + aft.z * (halfLength + 1), 8});
                reload = 3.5f;
            } else if (orders.weapon == Weapon::Bow) {
                const Axis barrel = bow(player.heading + std::clamp(orders.aimYaw, -pi / 4, pi / 4));
                const Axis front = bow(player.heading);
                Projectile chain{player.x + halfLength * front.x, player.pose.heaveY + 1.2,
                                 player.z + halfLength * front.z, barrel.x * 40, 4.1, barrel.z * 40, 3.0};
                chain.chain = true;
                shots.push_back(chain);
                reload = 1.7f;
            } else {
                const int side = orders.weapon == Weapon::Port ? -1 : orders.weapon == Weapon::Starboard ? 1
                               : aim(player, patrol, enemy.bounds).side;
                const auto salvo = fireBroadside(ship, side, player.x, player.pose.heaveY, player.z, player.heading);
                shots.insert(shots.end(), salvo.begin(), salvo.end());
                reload = 1.2f;
            }
        }
        for (auto& keg : kegs) {
            keg.fuse -= dt;
            const Axis rel{keg.x - patrol.x, keg.z - patrol.z};
            const bool near = std::abs(dot(rel, bow(patrol.heading))) < enemy.bounds.length * 0.5 + 2 &&
                              std::abs(dot(rel, starboard(patrol.heading))) < enemy.bounds.width * 0.5 + 2;
            if (near && keg.fuse < 7.5f) {
                keg.fuse = 0;
                for (int i = 0; i < 6; ++i) damageHull(enemy, 0.42);
                hitTime = 0.85f;
                flash = 0.45f;
                blastX = keg.x;
                blastZ = keg.z;
            }
        }
        std::erase_if(kegs, [](const Keg& keg) { return keg.fuse <= 0; });
        stepProjectiles(shots, dt);
        stepProjectiles(incoming, dt);
        if (resolveHits(shots, enemy, patrol.x, patrol.pose.heaveY, patrol.z, patrol.heading)) hitTime = 0.85f;
        if (resolveHits(incoming, ship, player.x, player.pose.heaveY, player.z, player.heading, braceTime > 0)) {
            if (braceTime > 0) blockTime = 0.9f;
            else hurtTime = 0.9f;
        }
        auto dead = [](const Projectile& p) { return !p.alive; };
        std::erase_if(shots, dead);
        std::erase_if(incoming, dead);
        if (getShipStats(enemy).sinking) {
            stage = Stage::Struck;
            window = 18;
            kegs.clear();
            shots.clear();
            incoming.clear();
        }
    }

    // Keep a surrendered prize afloat long enough to approach. Hauling away
    // or entering the truce breaks contact and cancels the boarding action.
    if (stage == Stage::Struck || stage == Stage::Boarding) {
        tick(window);
        const bool eligible = !truce && alongside(player);
        if (stage == Stage::Boarding && !eligible) stage = Stage::Struck;
        if (stage == Stage::Struck && eligible && orders.board) {
            stage = Stage::Boarding;
            boardTime = 1.5f;
        }
        if (stage == Stage::Boarding) {
            tick(boardTime);
            if (boardTime <= 0) {
                stage = Stage::Captured;
                ++prizes;
                respawn = 4;
            }
        } else if (window <= 0) stage = Stage::Foundering;
    }
    if (stage == Stage::Foundering) {
        sink += dt * 3;
        if (sink >= 12) {
            stage = Stage::Sunk;
            ++sunk;
            respawn = 4;
        }
    }
    patrol.pose.heaveY -= sink;
}

} // namespace sea
