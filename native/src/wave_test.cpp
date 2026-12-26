// Sea Trial — water surface and buoyancy sampling. Public domain (Unlicense).
#include "ship_model.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>

int main() {
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
        if (!ok) ++failures;
    };
    constexpr double amplitude = 0.4, length = 12.0;
    const std::vector<sea::Wave> swell{{0, amplitude, length, 1.0, 0}};
    auto height = [&](double x) { return sea::sampleWater(swell, x, 0, 0).height; };
    const double crest = height(length / 4);
    const double trough = height(-length / 4);
    const double lift = std::numbers::pi * amplitude * amplitude / length;
    check(std::abs(crest - amplitude - lift) < 1e-12 &&
          std::abs(crest - trough - 2 * amplitude) < 1e-12,
          "Stokes crests rise while the crest-to-trough height stays fixed");

    double sum = 0;
    for (int i = 0; i < 128; ++i) sum += height(length * i / 128);
    check(std::abs(sum / 128) < 1e-12, "The harmonic leaves mean sea level unchanged");
    const auto moving = sea::sampleWater(swell, 0, 0, std::numbers::pi / 2);
    check(std::abs(moving.height - crest) < 1e-12 && std::abs(moving.slopeX) < 1e-12,
          "The harmonic travels with the swell and the normal is vertical at the crest");

    const auto waves = sea::makeWaveField("sea-trial-native");
    constexpr double d = 1e-4;
    bool matched = true, rateMatched = true;
    for (int i = 0; i < 64; ++i) {
        const double x = 0.7 * i - 15, z = 120 - 3.1 * i, t = 0.31 * i;
        auto at = [&](double dx, double dz) { return sea::sampleWater(waves, x + dx, z + dz, t); };
        const auto s = at(0, 0);
        const double dx = (at(d, 0).height - at(-d, 0).height) / (2 * d);
        const double dz = (at(0, d).height - at(0, -d).height) / (2 * d);
        matched &= std::abs(s.slopeX - dx) < 1e-8 && std::abs(s.slopeZ - dz) < 1e-8;
        const double rate = (sea::sampleWater(waves, x, z, t+d).height -
                             sea::sampleWater(waves, x, z, t-d).height) / (2 * d);
        rateMatched &= std::abs(s.verticalRate - rate) < 1e-7;
    }
    check(matched, "Both slopes match finite differences across the sailing wave field");
    check(rateMatched, "The vertical rate tracks rising and falling water at fixed positions");
    return failures ? 1 : 0;
}
