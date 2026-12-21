// Original scalable maritime illustrations for the sail and flag.
#pragma once
#include "paint.hpp"

namespace shipyard {
enum class Motif { Compass, Kraken, Sunset, Skull, Wave, Rose, Cross };
void drawMotif(std::vector<uint32_t>& rgb,int width,int height,Motif motif,sea::PaintStyle style);
}
