#pragma once
#include "planet_sandbox/project.h"
#include <cstddef>
#include <vector>

namespace planet_sandbox {
struct NumericalDiagnostics {
    double energy = 0, energy_scale = 0, energy_drift = 0, relative_energy_drift = 0;
    double impulse_energy = 0, collision_energy = 0, angular_drift = 0, com_drift = 0;
    WorldVec3 angular_momentum, center_of_mass, linear_momentum;
    std::size_t impulses = 0, collisions = 0;
};

struct NumericalBody {
    WorldVec3 position, velocity;
    double mass = 0;
};
// Massive-system mechanical invariants; probes carry no mass, energy or momentum.
NumericalDiagnostics measure_numerical_state(const std::vector<NumericalBody>& bodies, double gravity);
// WHFast is restricted to dominant-primary, low-eccentricity, separated bound orbits.
void validate_whfast_configuration(const Project& project);
} // namespace planet_sandbox
