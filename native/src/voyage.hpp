// Handling, footing and rewards are simulated without a display.
#pragma once

#include "shipyard.hpp"
#include <numbers>

namespace sea {

// The reference waterline is 12.26 m. Base full sail on a Froude number
// near 0.40, then apply the profile's length, load and drag corrections.
// Travel is a deliberate speed assist on top of the normal sail polar.
inline float fullSailSpeed(const HullProfile& hull) {
    return 0.40f * std::sqrt(float(GRAVITY)*12.26f) * float(hull.topSpeedFactor);
}

// Side force spills air from an overpressed sail. An unbalanced rig also
// spends some of the thrust turning or fighting the correcting rudder.
inline float sailEfficiency(float heelLoss, float helmPull) {
    return (1 - 0.37f * heelLoss) * (1 - 0.18f * std::abs(helmPull));
}

// Same assumptions as the yard estimate: full sail, sound rig and 110
// degrees off the bow (maximum drive on the game's wind polar).
inline float reachSpeed(const HullProfile& hull) {
    const float cross = std::sin(110.0f * std::numbers::pi_v<float> / 180.0f);
    return fullSailSpeed(hull) * sailEfficiency(float(hull.overload) * cross * cross,
                                                float(hull.helmBias) * cross);
}

struct Handling {
    float rudder = 0, cameraLag = 0, canvas = 0.55f, speedView = 0;
    float helmPull = 0, stress = 0, strainTime = 0, strainDamage = 0;

    // A wheel takes time to put over. Centre it more quickly on release so
    // short corrections remain useful when lining up a battery.
    void update(float dt, const HullProfile& hull, int tier, float input,
                float drive, float rig, float& speed, float& heading, float crosswind = 0) {
        strainDamage = 0;
        if (dt <= 0) return;
        auto approach = [dt](float from, float to, float rate) {
            return std::lerp(from, to, -std::expm1(-dt * rate));
        };
        const float full = fullSailSpeed(hull);
        const float hoist = tier == 0 ? 0.0f : tier == 1 ? 0.55f : 1.0f;
        const float pressure = hoist * drive * rig;
        // Forward pressure drives the bow downwind. With the centre of
        // effort abaft the underwater centre the ship rounds up instead.
        helmPull = float(hull.helmBias) * pressure * crosswind;
        const float sideForce = pressure * crosswind;
        const float heelLoss = float(hull.overload) * sideForce * sideForce;
        const float target = full * (tier == 1 ? 0.65f : 0.5f * tier) * drive * rig *
                             sailEfficiency(heelLoss,helmPull);

        // Hard bends and long unsupported bays work loose under sustained
        // load. Reefing relieves the frames before the next seam opens.
        const float working = float(hull.frameStrain) * pressure;
        stress = std::max(working,heelLoss);
        if (tier >= 2 && working > 0.10f) {
            strainTime += dt * working;
            if (strainTime >= 12) {
                strainDamage = 0.20f;
                strainTime -= 2;
            }
        } else strainTime = std::max(0.0f, strainTime - 2 * dt);
        const float oldSpeed = speed;
        speed = approach(speed, target, (tier == 0 ? 0.78f : 0.48f) * float(hull.accelFactor));
        if (speed < 0.015f && target == 0) speed = 0;
        const float way = std::clamp((speed + oldSpeed) / std::max(0.01f, 3 * full), 0.0f, 1.0f);
        const float turnRate = 0.58f * (1 - 0.66f * way) * float(hull.turnFactor);
        const float before = rudder;
        rudder = approach(rudder, input, input == 0 ? 7.5f : 4.8f);
        const float turn = ((before + rudder) * 0.5f + helmPull) * turnRate * dt;
        heading = std::remainder(heading + turn, 2 * std::numbers::pi_v<float>);
        cameraLag = std::clamp(approach(cameraLag - turn, 0, 4.2f), -0.33f, 0.33f);
        canvas = approach(canvas, hoist, 4.5f);
        speedView = approach(speedView, way * way, 2.4f);
    }

    static bool leakingBay(const Ship& ship, const HullProfile& hull) {
        return hull.frameStrain > 0.10 && std::any_of(ship.pieces.begin(),ship.pieces.end(),
            [&](const Piece& plank) {
                return plank.type=="plank" && plank.bay==hull.weakBay && plank.damage>0;
            });
    }

    // The lower seams at the weakest bay give first. Work upwards and
    // eventually outwards if all the planks at this bay are gone.
    void applyStrain(Ship& ship, const HullProfile& hull) {
        if (strainDamage <= 0) return;
        Piece* opening = nullptr;
        for (auto& plank : ship.pieces) {
            if (plank.type != "plank" || plank.bay != hull.weakBay || plank.damage >= 1) continue;
            if (plank.strake==hull.weakStrake && (plank.position.x<0 ? -1 : 1)==hull.weakSide) {
                opening=&plank;
                break;
            }
            if (!opening || plank.strake < opening->strake ||
                (plank.strake == opening->strake && plank.damage < opening->damage)) opening = &plank;
        }
        if (opening) opening->damage = std::min(1.0, opening->damage + strainDamage);
        else damageHull(ship,strainDamage);
        strainDamage = 0;
    }
};

// Ship-local coordinates let the captain keep their footing while the whole
// ship rolls, pitches and sails. The same root matrix drives the camera.
struct DeckWalker {
    float x = 0, y = 0, z = 0, heading = 0, phase = 0;
    void board(const Ship& ship) {
        *this = {};
        const auto* floor = shipyard::deck(ship);
        if (!floor) return;
        y = float(floor->position.y + floor->bounds.y / 2);
        for (const auto& p : ship.pieces)
            if (p.type == "helm") {
                z = float(p.position.z) - 0.43f;
                if (shipyard::Gangplank::edge(ship,*floor,z) >= p.bounds.x/2 + 0.51 &&
                    clear(ship,0,z)) return;
                // A pinched stern can block the passage around the wheel.
                // Prefer the forward side unless a mast occupies that spot.
                const float ahead = float(p.position.z) + 0.43f;
                if (clear(ship,0,ahead)) { z = ahead; return; }
                if (clear(ship,0,z)) return;
                break;
            }
        z = shipyard::Gangplank(ship,*floor).z;
    }

    bool clear(const Ship& ship, float px, float pz) const {
        const auto* floor = shipyard::deck(ship);
        const float rail = ship.ribs.empty() ? 0.28f : 0.25f;
        return floor && std::abs(px) + rail <= shipyard::Gangplank::edge(ship,*floor,pz) &&
               shipyard::Gangplank::room(ship,*floor,px,pz,0.20f) >= 0.21f;
    }

    void update(const Ship& ship, float dt, float forward, float turn, float strafe = 0) {
        heading = std::remainder(heading + turn * dt * 2.6f, 2 * std::numbers::pi_v<float>);
        const float step = dt * 2.5f / std::max(1.0f, std::hypot(forward, strafe));
        const float dx = step * (std::sin(heading) * forward + std::cos(heading) * strafe);
        const float dz = step * (std::cos(heading) * forward - std::sin(heading) * strafe);
        const float oldX = x, oldZ = z;
        if (clear(ship, x + dx, z)) x += dx;
        if (clear(ship, x, z + dz)) z += dz;
        const float moved = std::hypot(x-oldX,z-oldZ);
        if (dt > 0) phase = moved > 0 ? phase + 3*moved : 0;
    }
};

struct Ledger {
    int crowns = 0, plunder = 0;
    bool delivery = false, bounty = false;
    int reward = 0;

    void victory(bool captured, int level) {
        plunder += (captured ? 3 : 1) * level;
        if (bounty) { bounty = false; reward = 60; }
    }
    void market() {
        crowns += 15 * plunder;
        plunder = 0;
        delivery = true;
    }
    void tavern() {
        crowns += (delivery ? 20 : 0) + reward;
        reward = 0;
        delivery = false;
        bounty = true;
    }
};

} // namespace sea
