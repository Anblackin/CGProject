#include "planet_sandbox/studio_orbit_guides.h"
#include "planet_sandbox/celestial_dynamics.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace planet_sandbox {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr int segment_count = 192;

WorldVec3 subtract(WorldVec3 a, WorldVec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

WorldVec3 scale(WorldVec3 a, double factor) {
    return {a.x * factor, a.y * factor, a.z * factor};
}

double dot(WorldVec3 a, WorldVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

WorldVec3 cross(WorldVec3 a, WorldVec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

bool finite(WorldVec3 a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

} // namespace

std::vector<BodyTrail> studio_osculating_orbits(const Project& project,
                                               const SceneSnapshot& snapshot) {
    std::vector<BodyTrail> guides;
    const double gravity = gravitational_constant(project);
    if (!std::isfinite(gravity) || gravity <= 0) return guides;
    for (const auto& body : snapshot.bodies) {
        const auto spec = std::find_if(project.bodies.begin(), project.bodies.end(),
            [&](const BodySpec& candidate) { return candidate.id == body.id; });
        if (spec == project.bodies.end() || spec->kind == BodyKind::Sun ||
            spec->test_particle || !std::isfinite(body.mass) || body.mass <= 0) continue;

        std::string parent_id = body.parent_id.empty() ? spec->parent_id : body.parent_id;
        if (parent_id.empty() && project.solar_system) {
            const auto sun = std::find_if(project.bodies.begin(), project.bodies.end(),
                [](const BodySpec& candidate) { return candidate.kind == BodyKind::Sun; });
            if (sun != project.bodies.end()) parent_id = sun->id;
        }
        if (parent_id.empty() || parent_id == body.id) continue;
        const auto parent = std::find_if(snapshot.bodies.begin(), snapshot.bodies.end(),
            [&](const BodyState& candidate) { return candidate.id == parent_id; });
        if (parent == snapshot.bodies.end() || !std::isfinite(parent->mass) || parent->mass <= 0 ||
            !finite(parent->position) || !finite(parent->velocity) ||
            !finite(body.position) || !finite(body.velocity)) continue;

        const auto position = subtract(body.position, parent->position);
        const auto velocity = subtract(body.velocity, parent->velocity);
        const double radius_squared = dot(position, position);
        const double speed_squared = dot(velocity, velocity);
        const double mu = gravity * (parent->mass + body.mass);
        if (!std::isfinite(radius_squared) || radius_squared <= 0 ||
            !std::isfinite(speed_squared) || speed_squared <= 0 ||
            !std::isfinite(mu) || mu <= 0) continue;
        const double radius = std::sqrt(radius_squared);
        const double energy = speed_squared * .5 - mu / radius;
        if (!std::isfinite(energy) || energy >= 0) continue;

        const auto momentum = cross(position, velocity);
        const double momentum_squared = dot(momentum, momentum);
        // A radial collision orbit has no stable orbital plane or drawable ellipse.
        if (!std::isfinite(momentum_squared) ||
            momentum_squared <= 1e-24 * radius_squared * speed_squared) continue;
        const auto eccentricity = subtract(scale(cross(velocity, momentum), 1.0 / mu),
                                            scale(position, 1.0 / radius));
        const double eccentricity_squared = dot(eccentricity, eccentricity);
        if (!std::isfinite(eccentricity_squared) || eccentricity_squared >= 1) continue;

        // Starting the in-plane basis at the body's radius avoids an undefined
        // periapsis direction for a circular orbit and includes the current point.
        const auto radial = scale(position, 1.0 / radius);
        const auto transverse = cross(scale(momentum, 1.0 / std::sqrt(momentum_squared)), radial);
        const double semilatus_rectum = momentum_squared / mu;
        BodyTrail guide;
        guide.id = body.id;
        guide.points.reserve(segment_count + 1);
        guide.points.push_back(body.position);
        bool valid = true;
        for (int index = 1; index < segment_count; ++index) {
            const double angle = 2 * pi * index / segment_count;
            const double cosine = std::cos(angle);
            const double sine = std::sin(angle);
            const WorldVec3 direction{radial.x * cosine + transverse.x * sine,
                                      radial.y * cosine + transverse.y * sine,
                                      radial.z * cosine + transverse.z * sine};
            const double distance = semilatus_rectum / (1 + dot(eccentricity, direction));
            const WorldVec3 point{parent->position.x + distance * direction.x,
                                  parent->position.y + distance * direction.y,
                                  parent->position.z + distance * direction.z};
            if (!std::isfinite(distance) || distance <= 0 || !finite(point)) {
                valid = false;
                break;
            }
            guide.points.push_back(point);
        }
        if (valid) {
            guide.points.push_back(guide.points.front());
            guides.push_back(std::move(guide));
        }
    }
    return guides;
}

} // namespace planet_sandbox
