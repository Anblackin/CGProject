#include "planet_sandbox/studio_orbit_guides.h"

#ifdef NDEBUG
#error Orbit guide tests require enabled assertions
#endif
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

using namespace planet_sandbox;

namespace {

constexpr double tolerance = 1e-10;

double distance(WorldVec3 a, WorldVec3 b) {
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

struct Fixture {
    Project project;
    SceneSnapshot snapshot;

    Fixture() {
        project.gravitational_constant = 2;
        BodySpec primary;
        primary.id = "primary";
        primary.mass = 4;
        BodySpec planet;
        planet.id = "planet";
        planet.mass = 1;
        planet.parent_id = "primary";
        project.bodies = {primary, planet};
        // Deliberately different from the editable project's initial state.
        snapshot.bodies = {{"primary", {10, -4, 8}, {1, 2, -.5}, 4, .1, ""},
                           {"planet", {10, -2, 8}, {1, 2, -.5 + std::sqrt(5.0)}, 1, .1, "primary"}};
    }
};

void circular_orbit_is_closed_in_its_actual_plane() {
    Fixture fixture;
    const auto guides = studio_osculating_orbits(fixture.project, fixture.snapshot);
    assert(guides.size() == 1);
    const auto& guide = guides.front();
    assert(guide.id == "planet" && guide.points.size() == 193);
    assert(distance(guide.points.front(), guide.points.back()) == 0);
    assert(distance(guide.points.front(), fixture.snapshot.bodies[1].position) < tolerance);
    for (const auto point : guide.points) {
        assert(std::abs(point.x - 10) < tolerance);
        assert(std::abs(distance(point, {10, -4, 8}) - 2) < tolerance);
    }
    assert(distance(guide.points[48], {10, -4, 10}) < tolerance);
    assert(distance(guide.points[96], {10, -6, 8}) < tolerance);
}

void eccentric_orbit_preserves_its_inclined_ellipse_and_current_position() {
    Fixture fixture;
    const double diagonal = std::sqrt(.5);
    const double minor_axis = std::sqrt(12.0);
    // a=4, e=.5 at eccentric anomaly pi/2; U=(1,0,1)/sqrt(2), V=(0,1,0).
    fixture.snapshot.bodies[1].position = {10 - 2 * diagonal, -4 + minor_axis, 8 - 2 * diagonal};
    const double speed = std::sqrt(2.5);
    fixture.snapshot.bodies[1].velocity = {1 - speed * diagonal, 2, -.5 - speed * diagonal};
    const auto guides = studio_osculating_orbits(fixture.project, fixture.snapshot);
    assert(guides.size() == 1);
    const auto& points = guides.front().points;
    assert(points.size() == 193 && distance(points.front(), points.back()) == 0);
    assert(distance(points.front(), fixture.snapshot.bodies[1].position) < tolerance);
    for (const auto point : points) {
        const double x = point.x - 10;
        const double y = point.y + 4;
        const double z = point.z - 8;
        const double along_major = (x + z) * diagonal;
        assert(std::abs(x - z) < tolerance);
        assert(std::abs((along_major + 2) * (along_major + 2) / 16 + y * y / 12 - 1) < tolerance);
    }
}

void live_snapshot_masses_and_parent_override_initial_conditions() {
    Fixture fixture;
    fixture.project.bodies[0].mass = 400;
    fixture.project.bodies[1].mass = 100;
    fixture.project.bodies[1].parent_id = "obsolete";
    const auto guides = studio_osculating_orbits(fixture.project, fixture.snapshot);
    assert(guides.size() == 1);
    for (const auto point : guides.front().points)
        assert(std::abs(distance(point, {10, -4, 8}) - 2) < tolerance);
}

void unbound_massless_and_test_particles_have_no_guides() {
    Fixture fixture;
    fixture.snapshot.bodies[1].velocity = {1, 2, 10};
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
    fixture = Fixture{};
    fixture.snapshot.bodies[1].mass = 0;
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
    fixture = Fixture{};
    fixture.project.bodies[1].test_particle = true;
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
}

void absent_parent_and_degenerate_states_have_no_guides() {
    Fixture fixture;
    fixture.snapshot.bodies.erase(fixture.snapshot.bodies.begin());
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
    fixture = Fixture{};
    fixture.snapshot.bodies[1].position = fixture.snapshot.bodies[0].position;
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
    fixture = Fixture{};
    fixture.snapshot.bodies[1].velocity = {1, 3, -.5}; // Purely radial motion.
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
    fixture = Fixture{};
    fixture.snapshot.bodies[1].velocity.z = std::numeric_limits<double>::quiet_NaN();
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
}

void legacy_solar_parent_is_used_without_mutating_the_project() {
    Fixture fixture;
    fixture.project.solar_system = true;
    fixture.project.bodies[0].id = "sun";
    fixture.project.bodies[0].kind = BodyKind::Sun;
    fixture.project.bodies[1].parent_id.clear();
    fixture.snapshot.bodies[0].id = "sun";
    fixture.snapshot.bodies[1].parent_id.clear();
    const auto guides = studio_osculating_orbits(fixture.project, fixture.snapshot);
    assert(guides.size() == 1 && guides.front().id == "planet");
    assert(fixture.project.bodies.size() == 2 && fixture.project.solar_system);
    assert(fixture.project.bodies[1].parent_id.empty());
    assert(fixture.project.bodies[1].position.x == 0);
    assert(fixture.project.bodies[1].velocity.z == 0);
    assert(fixture.project.bodies[0].mass == 4 && fixture.project.bodies[1].mass == 1);
    assert(fixture.snapshot.bodies[1].parent_id.empty());
    fixture.project.solar_system = false;
    assert(studio_osculating_orbits(fixture.project, fixture.snapshot).empty());
}

} // namespace

int main() {
    circular_orbit_is_closed_in_its_actual_plane();
    eccentric_orbit_preserves_its_inclined_ellipse_and_current_position();
    live_snapshot_masses_and_parent_override_initial_conditions();
    unbound_massless_and_test_particles_have_no_guides();
    absent_parent_and_degenerate_states_have_no_guides();
    legacy_solar_parent_is_used_without_mutating_the_project();
    std::cout << "Instantaneous osculating orbit guides passed\n";
}
