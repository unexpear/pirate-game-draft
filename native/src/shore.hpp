// Visiting a port suspends the sea encounter. Keep the captain's location and
// chosen route when returning from the shipwright.
#pragma once
#include "port.hpp"
#include "voyage.hpp"

namespace sea {

struct Shore {
    port::Walker walker;
    int destination = 1;
    float time = 0, notice = 0;
    std::string message;
    static constexpr float berthX = 7, berthZ = -86;
    static float range(float x, float z) { return std::hypot(x-berthX,z-berthZ); }
    static bool canDock(float x, float z, float speed, bool truce) {
        return truce && range(x,z) <= 22 && speed < 3.5f;
    }
    void visit(port::Stop stop, Ledger& ledger) {
        int before = ledger.crowns;
        if (stop == port::Stop::Market) {
            ledger.market();
            message = "Take provisions to the Salt Kraken";
            destination = int(port::Stop::Tavern);
        } else if (stop == port::Stop::Tavern) {
            ledger.tavern();
            message = "Bounty accepted. Defeat a patrol.";
            destination = int(port::Stop::Dock);
        } else return;
        if (ledger.crowns > before) message = "+" + std::to_string(ledger.crowns-before) + " crowns   " + message;
        notice = 4;
    }
};

} // namespace sea
