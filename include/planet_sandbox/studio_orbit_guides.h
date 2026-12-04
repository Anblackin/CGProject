#pragma once

#include "planet_sandbox/simulation.h"

namespace planet_sandbox {

// Instantaneous two-body osculating ellipses, anchored at each active parent.
// These guides do not integrate the scene or predict its future trajectory.
std::vector<BodyTrail> studio_osculating_orbits(const Project& project,
                                               const SceneSnapshot& snapshot);

} // namespace planet_sandbox
