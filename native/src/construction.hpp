// Work on the stocks. The installation log also gives an exact reverse order
// for lifting out a timber. Only a complete hull can leave the yard.
#pragma once

#include "shipyard.hpp"
#include "plank.hpp"

#include <iomanip>
#include <sstream>

namespace shipyard {

struct Construction {
    sea::BuildTradition tradition = sea::BuildTradition::English;
    std::vector<int> order;
    int placed = 0;
    std::vector<int> history;

    void start(const sea::Ship& hull, sea::BuildTradition t) {
        tradition = t;
        order = sea::buildOrder(hull, t);
        placed = 0;
        history.clear();
    }
    int total() const { return int(order.size()); }
    bool complete() const { return placed == total(); }
    void undo() {
        if (history.empty()) return;
        placed = history.back();
        history.pop_back();
    }
    void finish() {
        if (!complete()) history.push_back(placed);
        placed = total();
    }
    const sea::Piece& piece(const sea::Ship& ship, int slot) const {
        return ship.pieces[order[slot]];
    }
    // Frames can be raised in any open station after the backbone is joined.
    // Each course of planks can run from either end, or start amidships.
    int choices(const sea::Ship& hull) const {
        if (complete()) return 0;
        int end = placed + 1;
        const auto& next = piece(hull, placed);
        if (next.type == "rib" || next.type == "plank" || next.type == "mast")
            while (end < total() && piece(hull, end).type == next.type &&
                   piece(hull, end).strake == next.strake) ++end;
        return end - placed;
    }
    bool fit(const sea::Ship& hull, int slot, bool mirror = false) {
        if (slot < placed || slot >= placed + choices(hull)) return false;
        history.push_back(placed);
        std::swap(order[placed], order[slot]);
        const auto& fitted = piece(hull, placed++);
        if (mirror && fitted.type == "plank") {
            for (int i = placed; i < total(); ++i) {
                const auto& candidate = piece(hull, i);
                if (candidate.strake == fitted.strake && candidate.bay == fitted.bay) {
                    std::swap(order[placed], order[i]);
                    ++placed;
                    break;
                }
            }
        }
        return true;
    }
    void finishStep(const sea::Ship& hull) {
        if (!complete()) history.push_back(placed);
        const int step = sea::buildStep(hull, tradition, placed);
        while (!complete() && sea::buildStep(hull, tradition, placed) == step) ++placed;
    }
    sea::Ship assembled(const sea::Ship& hull) const {
        if (complete()) return hull;
        auto result = hull;
        result.pieces.clear();
        for (int i = 0; i < placed; ++i) result.pieces.push_back(piece(hull, i));
        result.systems.mast_count = 0;
        result.systems.sail_count = 0;
        return result;
    }
};

inline double snap(double value, double pitch) {
    return pitch > 0 ? std::round(value / pitch) * pitch : value;
}

inline void setHalfBeam(sea::ShipConfig& cfg, int i, double metres, double pitch) {
    const double fraction = (snap(std::abs(metres), pitch) - 0.10) / (cfg.width * 0.47 - 0.10);
    cfg.beamStations[i] = std::clamp(fraction, sea::stationMin[i], sea::stationMax[i]);
}

inline void setBilge(sea::ShipConfig& cfg, double metres, double pitch) {
    const double span = sea::halfBeamAt(cfg,sea::stationU[1]) - 0.06;
    cfg.bilge = std::clamp((snap(std::abs(metres),pitch)-0.06)/span,0.35,0.80);
}

// Suggest the smallest increase in beam that brings the loaded hull upright.
// Equipment, timber and the hand-drawn proportions stay as the player set them.
inline bool widenForStability(sea::ShipConfig& cfg, double cargo, double pitch) {
    auto trial = cfg;
    trial.cargoMass = cargo;
    const double increment = pitch > 0 ? pitch : 0.05;
    for (double b = std::floor(cfg.width/increment)+1; b*increment <= 9.0001; ++b) {
        trial.width = std::min(9.0,b*increment);
        const auto candidate = sea::makeShipFromConfig(trial);
        if (sea::getShipStats(candidate).floatMargin > 0 && sea::bakeHullProfile(candidate).gm >= 0.1) {
            cfg.width = trial.width;
            return true;
        }
    }
    return false;
}

// Save the design only. Rebuild from dimensions when loading so cargo,
// damage, crew and placement history never transfer to a different voyage.
inline std::string blueprint(const sea::ShipConfig& cfg, sea::BuildTradition tradition) {
    auto artwork=sea::encodePaint(cfg.paint);
    if (artwork.empty()) return {};
    const auto version=std::string_view(artwork).substr(0,artwork.find(':'));
    std::ostringstream out;
    out << "ST" << version << ' ' << std::setprecision(17) << cfg.length << ' ' << cfg.width << ' ' << cfg.depth
        << ' ' << cfg.material << ' ' << cfg.cannonCount << ' ' << int(tradition);
    for (double station : cfg.beamStations) out << ' ' << station;
    out << ' ' << cfg.bilge << ' ' << cfg.ribs.size();
    for (const auto& r : cfg.ribs) out << ' ' << r.u << ' ' << r.breadth << ' ' << r.bilge;
    out << ' ' << cfg.masts.size();
    for (const auto& m : cfg.masts) out << ' ' << m.u << ' ' << m.height << ' ' << m.width;
    out << ' ' << cfg.bends.size();
    for (const auto& b : cfg.bends)
        out << ' ' << b.bay << ' ' << b.strake << ' ' << b.side << ' ' << b.bow << ' ' << b.twist;
    out << ' ';
    artwork.insert(0,out.str());
    if (artwork.size()>sea::maxPlanSize) return {};
    return artwork;
}

inline bool readBlueprint(std::string_view data, sea::ShipConfig& cfg, sea::BuildTradition& tradition) {
    if (data.empty() || data.size()>sea::maxPlanSize) return false;
    // Keep the final artwork token out of the stream so a dense multilayer
    // drawing needn't be copied several times just to parse the hull.
    constexpr std::string_view spaces=" \t\n\r\v\f";
    const auto start=data.find_first_not_of(spaces);
    if (start==data.npos) return false;
    data.remove_prefix(start);
    const auto end=data.find_first_of(spaces);
    if (!data.starts_with("ST") || end==data.npos) return false;
    const auto tag=data.substr(2,end-2);
    if (tag!="10" && (tag.size()!=1 || tag[0]<'1' || tag[0]>'9')) return false;
    const int version=tag=="10" ? 10 : tag[0]-'0';
    data.remove_prefix(end);
    std::string_view artwork;
    if (version>=4) {
        data=data.substr(0,data.find_last_not_of(spaces)+1);
        const auto last=data.find_last_of(spaces);
        if (last==data.npos) return false;
        artwork=data.substr(last+1);
        data=data.substr(0,last);
    }
    std::istringstream input{std::string(data)};
    sea::ShipConfig plan;
    int t;
    if (!(input >> plan.length >> plan.width >> plan.depth >> plan.material >> plan.cannonCount >> t)
        || t < 0 || t > 2 || !(plan.length >= 8 && plan.length <= 24)
        || !(plan.width >= 3 && plan.width <= 9) || !(plan.depth >= 2 && plan.depth <= 3.6)
        || (plan.material != "oak" && plan.material != "pine" && plan.material != "teak")
        || (plan.cannonCount != 2 && plan.cannonCount != 4 && plan.cannonCount != 6)) return false;
    for (int i = 0; i < 3; ++i) {
        double value;
        if (!(input >> value) || !(value >= sea::stationMin[i] && value <= sea::stationMax[i])) return false;
        plan.beamStations[i] = value;
    }
    if (version>=2 && (!(input >> plan.bilge) || !(plan.bilge >= 0.35 && plan.bilge <= 0.80))) return false;
    if (version>=3) {
        int count = 0;
        if (!(input >> count) || count < 0 || count > 20) return false;
        plan.ribs.resize(count);
        for (auto& r : plan.ribs)
            if (!(input >> r.u >> r.breadth >> r.bilge)) return false;
        if (!(input >> count) || count < 0 || count > 4) return false;
        plan.masts.resize(count);
        for (auto& m : plan.masts)
            if (!(input >> m.u >> m.height >> m.width)) return false;
        if (!sea::validRibs(plan) || !sea::validMasts(plan)) return false;
        if (version>=4) {
            const int limit = (int(sea::ribLayout(plan).size())-1)*2*sea::strakeCount;
            if (!(input >> count) || count < 0 || count > limit) return false;
            plan.bends.resize(count);
            for (auto& b : plan.bends)
                if (!(input >> b.bay >> b.strake >> b.side >> b.bow >> b.twist)) return false;
            // ST4 has no prefix. ST5 starts with a medium letter and a
            // stencil number. Later records carry the numeric plan version.
            const auto colon=artwork.find(':');
            const std::string_view format=colon==artwork.npos ? "4" :
                artwork.front()>='0' && artwork.front()<='9' ? artwork.substr(0,colon) : "5";
            if (format!=tag || !sea::validBends(plan) || !sea::decodePaint(artwork,plan.paint)) return false;
        }
    }
    input>>std::ws;
    if (!input.eof()) return false;
    plan.name = cfg.name;
    plan.cargoMass = cfg.cargoMass;
    cfg = plan;
    tradition = sea::BuildTradition(t);
    return true;
}

} // namespace shipyard
