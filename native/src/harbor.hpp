// Hull navigation in island-local metres. Heading zero points along +Z.
#pragma once

namespace sea { struct HullProfile; }

namespace harbor {

// Move forward without crossing the shoreline or harbor structures. Returns
// true on contact, including if a turn or change of hull needs extra clearance.
bool sail(float& x, float& z, float heading, float distance, const sea::HullProfile& hull);

} // namespace harbor
