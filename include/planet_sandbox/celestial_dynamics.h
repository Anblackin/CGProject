#pragma once

#include "planet_sandbox/project.h"

namespace planet_sandbox {

constexpr double astronomical_unit_km = 149597870.7;
constexpr double seconds_per_day = 86400.0;

double gravitational_constant(const Project& project);
// Teaching values pass through because the teaching scale has no physical conversion.
double distance_in_km(const Project& project, double distance);
double velocity_in_km_s(const Project& project, double velocity);
double time_in_days(const Project& project, double time);

// Time is elapsed since the project epoch. The direction starts in a frame with north at +Z.
double spin_angle(const BodySpec& body, double time);
WorldVec3 rotate_body_direction(const BodySpec& body, double time, WorldVec3 local);
WorldVec3 inverse_rotate_body_direction(const BodySpec& body, double time, WorldVec3 world);

struct OrbitalElements {
    double semimajor_axis = 1.0;
    double eccentricity = 0.0;
    double inclination_degrees = 0.0;
    double ascending_node_degrees = 0.0;
    double argument_of_periapsis_degrees = 0.0;
    double mean_anomaly_degrees = 0.0;
};

struct OrbitalState {
    WorldVec3 position;
    WorldVec3 velocity;
};

// State relative to the parent for a bound two-body orbit. The gravitational
// parameter is G times the total mass of the parent and orbiting body.
OrbitalState orbital_state(const OrbitalElements& elements, double gravitational_parameter);
double orbital_period(double semimajor_axis, double gravitational_parameter);

} // namespace planet_sandbox
