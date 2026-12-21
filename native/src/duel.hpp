// The patrol encounter, independent of the renderer and input devices.
#pragma once

#include "ship_model.hpp"

namespace sea {

struct Helm {
    float x, z, heading, speed;
    FloatPose pose;
};

enum class Weapon { Auto, Bow, Port, Starboard, Stern };
Weapon weaponAt(float yaw);
const char* weaponName(Weapon weapon);

struct Keg { float x, z, fuse; };

struct Orders {
    bool fire = false, brace = false, board = false;
    Weapon weapon = Weapon::Auto;
    float aimYaw = 0;
};

// The guns point perpendicular to the keel. A positive course correction
// means turn to starboard. The estimate allows for the patrol's speed.
struct Broadside {
    int side;
    float turnDegrees;
    float range;
    bool aligned;
};
Broadside aim(const Helm& player, const Helm& patrol, const Bounds& target);

struct Duel {
    enum class Stage { Fighting, Struck, Boarding, Captured, Foundering, Sunk };
    Stage stage = Stage::Fighting;
    int level = 1;
    Ship enemy = makeShipFromConfig(enemyConfigForLevel(level));
    HullProfile profile = bakeHullProfile(enemy);
    Helm patrol{10, 60, 3, 0, {}};
    std::vector<Projectile> shots, incoming;
    std::vector<Keg> kegs;
    float flash = 0, blastX = 0, blastZ = 0;
    bool holdFire = false;
    float reload = 0, enemyReload = 0;
    float braceTime = 0, braceCooldown = 0;
    float window = 0, boardTime = 0, respawn = 0, sink = 0;
    float hitTime = 0, hurtTime = 0, blockTime = 0;
    int prizes = 0, sunk = 0;

    bool resolved() const { return stage == Stage::Captured || stage == Stage::Sunk; }
    bool alongside(const Helm& player) const;
    void update(float dt, float time, const std::vector<Wave>& waves,
                const ZoneMap& zones, Ship& ship, const Helm& player, Orders orders);

private:
    void spawn(float time, const ZoneMap& zones, const Helm& player);
};

} // namespace sea
