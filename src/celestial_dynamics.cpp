#include "planet_sandbox/celestial_dynamics.h"

#include <cmath>
#include <stdexcept>

namespace planet_sandbox {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double radians_per_degree = pi / 180.0;

WorldVec3 rotate_x(WorldVec3 direction, double angle) {
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    return {direction.x, cosine * direction.y - sine * direction.z,
            sine * direction.y + cosine * direction.z};
}

WorldVec3 rotate_z(WorldVec3 direction, double angle) {
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    return {cosine * direction.x - sine * direction.y,
            sine * direction.x + cosine * direction.y, direction.z};
}

void validate_orbit_scale(double semimajor_axis, double parameter) {
    if (!std::isfinite(semimajor_axis) || semimajor_axis <= 0 ||
        !std::isfinite(parameter) || parameter <= 0) {
        throw std::invalid_argument("Semimajor axis and gravitational parameter must be positive and finite");
    }
}

double eccentric_anomaly(double mean_anomaly, double eccentricity) {
    // E - e sin(E) is strictly increasing for a bound ellipse.
    double lower = -pi;
    double upper = pi;
    double estimate = mean_anomaly;
    for (int step = 0; step < 60; ++step) {
        const double residual = estimate - eccentricity * std::sin(estimate) - mean_anomaly;
        if (residual == 0.0) break;
        if (residual < 0.0) lower = estimate;
        else upper = estimate;
        const double midpoint = lower + (upper - lower) * 0.5;
        if (estimate == midpoint) break;
        estimate = midpoint;
    }
    return estimate;
}

} // namespace

double gravitational_constant(const Project& project) {
    if (project.duration_days > 0 || project.gravitational_constant != 1.0) return project.gravitational_constant;
    return project.units == SimulationUnits::Astronomical ? 0.0002959122082855911 : 1.0;
}

double distance_in_km(const Project& project, double distance) {
    return project.units == SimulationUnits::Astronomical ? distance * astronomical_unit_km : distance;
}

double velocity_in_km_s(const Project& project, double velocity) {
    return project.units == SimulationUnits::Astronomical ? velocity * (astronomical_unit_km / seconds_per_day) : velocity;
}

double time_in_days(const Project&, double time) {
    return time;
}

double spin_angle(const BodySpec& body, double time) {
    const double phase = std::remainder(body.spin_phase_degrees, 360.0) * radians_per_degree;
    const double rotation = body.rotation_period == 0.0 ? 0.45 * time :
        2.0 * pi * (std::remainder(time, body.rotation_period) / body.rotation_period);
    return phase + rotation;
}

WorldVec3 rotate_body_direction(const BodySpec& body, double time, WorldVec3 local) {
    return rotate_x(rotate_z(local, spin_angle(body, time)), body.axial_tilt_degrees * radians_per_degree);
}

WorldVec3 inverse_rotate_body_direction(const BodySpec& body, double time, WorldVec3 world) {
    return rotate_z(rotate_x(world, -body.axial_tilt_degrees * radians_per_degree), -spin_angle(body, time));
}

OrbitalState orbital_state(const OrbitalElements& elements, double gravitational_parameter) {
    const double axis = elements.semimajor_axis;
    const double eccentricity = elements.eccentricity;
    validate_orbit_scale(axis, gravitational_parameter);
    if (!std::isfinite(eccentricity) || eccentricity < 0 || eccentricity >= 1 ||
        !std::isfinite(elements.inclination_degrees) || elements.inclination_degrees < 0 ||
        elements.inclination_degrees > 180 || !std::isfinite(elements.ascending_node_degrees) ||
        !std::isfinite(elements.argument_of_periapsis_degrees) || !std::isfinite(elements.mean_anomaly_degrees)) {
        throw std::invalid_argument("Orbital elements require finite angles, inclination [0, 180] and eccentricity [0, 1)");
    }
    const double mean_anomaly = std::remainder(elements.mean_anomaly_degrees, 360.0) * radians_per_degree;
    const double anomaly = eccentric_anomaly(mean_anomaly, eccentricity);
    const double cosine = std::cos(anomaly);
    const double sine = std::sin(anomaly);
    const double axis_ratio = std::sqrt((1.0 - eccentricity) * (1.0 + eccentricity));
    const double speed = std::sqrt(gravitational_parameter / axis) / (1.0 - eccentricity * cosine);
    const double periapsis = std::remainder(elements.argument_of_periapsis_degrees, 360.0) * radians_per_degree;
    const double inclination = elements.inclination_degrees * radians_per_degree;
    const double node = std::remainder(elements.ascending_node_degrees, 360.0) * radians_per_degree;
    const auto to_world = [periapsis, inclination, node](WorldVec3 direction) {
        return rotate_z(rotate_x(rotate_z(direction, periapsis), inclination), node);
    };
    return {to_world({axis * (cosine - eccentricity), axis * axis_ratio * sine, 0.0}),
            to_world({-speed * sine, speed * axis_ratio * cosine, 0.0})};
}

double orbital_period(double semimajor_axis, double gravitational_parameter) {
    validate_orbit_scale(semimajor_axis, gravitational_parameter);
    return 2.0 * pi * semimajor_axis * std::sqrt(semimajor_axis / gravitational_parameter);
}

} // namespace planet_sandbox
