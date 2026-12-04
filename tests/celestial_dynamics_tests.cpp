#include "planet_sandbox/celestial_dynamics.h"
#include "planet_sandbox/session.h"
#include "planet_sandbox/solar_system.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

using namespace planet_sandbox;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void near(double actual, double expected, double tolerance, const char* message) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        std::ostringstream problem;
        problem << message << " (expected " << expected << ", got " << actual << ")";
        throw std::runtime_error(problem.str());
    }
}

template<class Action>
void rejects(Action action, const char* message) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

Project parse(const std::string& json) {
    std::istringstream input(json);
    return read_project(input);
}

Project round_trip(const Project& project) {
    std::stringstream document;
    write_project(document, project);
    return read_project(document);
}

void legacy_json_defaults_to_teaching_xy() {
    const auto project = parse(R"({"bodies":[
        {"id":"probe","mass":1,"radius":0.01,"position":[1,2],"velocity":[3,4]}
    ]})");
    require(project.units == SimulationUnits::Teaching && !project.flexible_catalog,
            "Legacy JSON lost its teaching defaults");
    const auto state = Simulation(project).snapshot().bodies.front();
    near(state.position.z, 0, 0, "Legacy position must lie in the XY plane");
    near(state.velocity.z, 0, 0, "Legacy velocity must lie in the XY plane");
    auto fixed = make_solar_system_project();
    fixed.bodies.pop_back();
    rejects([&] { validate_project(fixed); }, "Legacy solar catalog accepted a missing planet");
}

void v2_json_round_trip_preserves_world_state_and_units() {
    const auto project = parse(R"({"schema_version":2,"units":"astronomical","epoch_jd":2460000.5,
        "flexible_catalog":true,"bodies":[
        {"id":"probe","mass":1,"radius":0.01,"physical_radius":0.02,"display_radius":0.03,
         "rotation_period":-4,"axial_tilt_degrees":20,"spin_phase_degrees":135,
         "position":[1,2,3],"velocity":[0,0,1]}
    ]})");
    const auto saved = round_trip(project);
    require(saved.units == SimulationUnits::Astronomical && saved.flexible_catalog,
            "Astronomical project modes were lost while saving");
    near(saved.epoch_jd, 2460000.5, 0, "Epoch did not round-trip");
    const auto& body = saved.bodies.front();
    near(body.position.z, 3, 0, "Position did not round-trip");
    near(body.velocity.z, 1, 0, "Velocity did not round-trip");
    near(body.radius, .01, 0, "Collision radius did not round-trip");
    near(body.physical_radius, .02, 0, "Physical radius did not round-trip");
    near(body.display_radius, .03, 0, "Display radius did not round-trip");
    near(body.rotation_period, -4, 0, "Rotation period did not round-trip");
    near(body.axial_tilt_degrees, 20, 0, "Axial tilt did not round-trip");
    near(body.spin_phase_degrees, 135, 0, "Spin phase did not round-trip");
    near(distance_in_km(saved, 1), 149597870.7, 1e-6, "AU conversion");
    near(velocity_in_km_s(saved, 1), 1731.456836805556, 1e-9, "AU/day conversion");
    near(time_in_days(saved, 2), 2, 0, "Astronomical time in days");
    const std::string body_json = R"("bodies":[{"id":"probe","mass":1,"radius":0.01,"position":[1,2],"velocity":[0,0]}]})";
    rejects([&] { parse(R"({"schema_version":3,)" + body_json); }, "Unknown schema was accepted");
    rejects([&] { parse(R"({"schema_version":2.5,)" + body_json); }, "Fractional schema was accepted");
    rejects([&] { parse(R"({"schema_version":2,"units":"imperial",)" + body_json); },
            "Unknown units were accepted");
    near(parse(R"({"schema_version":2,)" + body_json).bodies.front().position.z, 0, 0,
         "Extended schema did not accept a legacy XY array");
    auto invalid = saved;
    invalid.bodies.front().velocity.z = std::numeric_limits<double>::infinity();
    rejects([&] { validate_project(invalid); }, "Nonfinite z velocity was accepted");
}

void pre_v2_remote_world_vectors_round_trip_without_enabling_v2_metadata() {
    const std::string legacy = R"("units":"astronomical","flexible_catalog":true,"epoch_jd":1000,
      "bodies":[{"id":"probe","mass":1,"radius":0.01,"position":[1,2,3],"velocity":[4,5,6],
      "parent_id":"missing","rotation_period":7}]})";
    for (const char* prefix : {"{", "{\"schema_version\":1,"}) {
        const auto imported = parse(prefix + legacy);
        require(imported.units == SimulationUnits::Teaching && !imported.flexible_catalog &&
                imported.epoch_jd == 2451545.0 && imported.bodies.front().parent_id.empty() &&
                imported.bodies.front().rotation_period == 0,
                "Legacy world-vector import enabled schema-v2 metadata");
        const auto restored = round_trip(imported);
        const auto& body = restored.bodies.front();
        near(body.position.x, 1, 0, "Remote legacy position x did not round-trip");
        near(body.position.y, 2, 0, "Remote legacy position y did not round-trip");
        near(body.position.z, 3, 0, "Remote legacy position z did not round-trip");
        near(body.velocity.x, 4, 0, "Remote legacy velocity x did not round-trip");
        near(body.velocity.y, 5, 0, "Remote legacy velocity y did not round-trip");
        near(body.velocity.z, 6, 0, "Remote legacy velocity z did not round-trip");
        near(Simulation(restored).gravitational_constant(), 1, 0, "Remote legacy import changed teaching gravity");
    }
}

void z_impulse_replays_and_appears_in_prediction() {
    Project project;
    project.bodies = {{"probe", "Probe", 1, .01, {0,0,5}, {1,0,.5}}};
    SandboxSession session(project);
    session.begin_simulation();
    session.seek(1);
    const auto pending = session.predict(2, 4, VelocityImpulse{1, "probe", {0,0,2}});
    near(pending.trails.front().points.back().z, 10.5, 1e-12, "Pending dvz missing from predicted trail");
    near(session.snapshot().bodies.front().velocity.z, .5, 0, "Prediction mutated the live velocity");
    session.apply_impulse("probe", {0,0,2});
    session.seek(3);
    near(session.snapshot().bodies.front().position.z, 10.5, 1e-12, "Live dvz did not affect exact drift");
    near(session.reference_snapshot().value().bodies.front().position.z, 6.5, 1e-12,
         "Reference branch picked up the intervention");
    SandboxSession replay(round_trip(session.project_for_save()));
    near(replay.snapshot().bodies.front().position.z, 10.5, 1e-12, "Saved dvz did not replay");
    replay.seek(.5);
    near(replay.snapshot().bodies.front().position.z, 5.25, 1e-12, "Rewind kept the future dvz");
    const auto forecast = replay.predict(2.5, 5);
    near(forecast.snapshot.bodies.front().position.z, 10.5, 1e-12, "Future dvz did not predict");

    // A z-only intervention needs schema v2 even if all design states remain planar.
    project.bodies.front().position.z = 0;
    project.bodies.front().velocity.z = 0;
    const auto impulse = VelocityImpulse{1, "probe", {0,0,2}};
    project.experiment = ExperimentRun{1, 3, {impulse}};
    SandboxSession planar_replay(round_trip(project));
    near(planar_replay.snapshot().bodies.front().position.z, 4, 1e-12, "Planar document dropped a saved dvz");
}

void gravity_and_pair_distances_use_z() {
    Project project;
    project.bodies = {{"lower", "Lower", 1, .01, {}, {}},
                      {"upper", "Upper", 2, .01, {0,0,2}, {}}};
    Simulation simulation(project);
    require(simulation.snapshot().bodies.size() == 2, "XY overlap merged bodies at different heights");
    simulation.advance_to(.01);
    const auto state = simulation.snapshot();
    near(state.bodies.front().velocity.z, .005, 1e-6, "Vertical gravity on lower body");
    near(state.bodies.back().velocity.z, -.0025, 1e-6, "Vertical gravity on upper body");
    const auto forecast = predict_orbit(simulation, .01, 2);
    require(forecast.events.size() == 1 && forecast.events[0].kind == OrbitEventKind::ClosestApproach,
            "Missing closest approach for a vertical pair");
    near(forecast.events[0].distance, 1.99985, 1e-7, "Closest approach ignored height");
}

void astronomical_gravity_completes_one_au_orbit() {
    Project project;
    project.units = SimulationUnits::Astronomical;
    // At 1 AU around one solar mass, a circular orbit takes about 365.2569 days.
    project.bodies = {{"star", "Star", 1, .005, {}, {}},
                      {"planet", "Planet", 1e-12, .0001, {1,0,0}, {0,0,.01720209895}}};
    Simulation simulation(project);
    simulation.advance_to(91.3142245);
    auto state = simulation.snapshot();
    near(state.bodies.back().position.x, 0, 1e-6, "Incorrect quarter-period x at 1 AU");
    near(state.bodies.back().position.z, 1, 1e-6, "Incorrect quarter-period z at 1 AU");
    simulation.advance_to(365.256898);
    state = simulation.snapshot();
    near(state.bodies.back().position.x, 1, 1e-6, "Incorrect one-AU orbital period");
    near(state.bodies.back().position.z, 0, 1e-6, "Incorrect one-AU orbital phase");
}

void escape_prediction_uses_physical_gravity_and_the_declared_parent() {
    Project project;
    project.units = SimulationUnits::Astronomical;
    project.flexible_catalog = true;
    project.bodies = {{"anchor", "Anchor", 1, .005, {-50,0,0}, {}},
                      {"host", "Host", .001, .0001, {}, {}},
                      {"probe", "Probe", 1e-12, .00001, {0,0,1}, {0,0,.04}}};
    project.bodies.back().parent_id = "host";
    Simulation simulation(project);
    const auto result = predict_orbit(simulation, .1, 2);
    const auto is_probe_escape = [](const OrbitEvent& event) {
        return event.kind == OrbitEventKind::Escape && event.body == "probe";
    };
    const auto escape = std::find_if(result.events.begin(), result.events.end(), is_probe_escape);
    require(escape != result.events.end() && escape->other == "host", "Escape used the wrong primary or force scale");
    require(std::count_if(result.events.begin(), result.events.end(), is_probe_escape) == 1,
            "Probe escape was classified against an unrelated primary");
}

void orbital_elements_rotate_a_tilted_ellipse() {
    // a=2, e=1/2, and M=0 give periapsis r=1 and speed sqrt(3/2) for mu=1.
    // i=60, node=90, argument=90 give the periapsis direction (-1/2,0,sqrt(3)/2).
    const auto state = orbital_state({2, .5, 60, 90, 90, 0}, 1);
    near(state.position.x, -.5, 1e-12, "Incorrect rotated periapsis x");
    near(state.position.y, 0, 1e-12, "Incorrect rotated periapsis y");
    near(state.position.z, .8660254037844386, 1e-12, "Incorrect rotated periapsis z");
    near(state.velocity.x, 0, 1e-12, "Incorrect rotated velocity x");
    near(state.velocity.y, -1.224744871391589, 1e-12, "Incorrect rotated velocity y");
    near(state.velocity.z, 0, 1e-12, "Incorrect rotated velocity z");
    near(orbital_period(2, 1), 17.771531752633464, 1e-12, "Incorrect Keplerian period");
    const auto apoapsis = orbital_state({2, .5, 0, 0, 0, 180}, 1);
    near(apoapsis.position.x, -3, 1e-12, "Mean anomaly of 180 degrees must reach apoapsis");
    near(apoapsis.velocity.y, -.408248290463863, 1e-12, "Incorrect apoapsis speed");
    // At E=90 degrees, M=pi/2-e and the eccentric ellipse is one unit left of its focus.
    const auto quadrature = orbital_state({2, .5, 0, 0, 0, 61.35211024345884}, 1);
    near(quadrature.position.x, -1, 1e-12, "Kepler equation did not convert mean anomaly");
    near(quadrature.position.y, 1.732050807568877, 1e-12, "Incorrect ellipse width at quadrature");
}

void spin_supports_phase_retrograde_period_and_tilt() {
    BodySpec body;
    body.rotation_period = -4;
    body.axial_tilt_degrees = 90;
    body.spin_phase_degrees = 180;
    const auto direction = rotate_body_direction(body, 1, {1,0,0});
    near(direction.x, 0, 1e-12, "Retrograde quarter-turn x");
    near(direction.y, 0, 1e-12, "Tilted direction y");
    near(direction.z, 1, 1e-12, "Tilted direction z");
    const auto local = inverse_rotate_body_direction(body, 1, direction);
    near(local.x, 1, 1e-12, "Inverse spin and tilt must recover the local x direction");
    near(local.y, 0, 1e-12, "Inverse spin and tilt must recover the local y direction");
    near(local.z, 0, 1e-12, "Inverse spin and tilt must recover the local z direction");
    near(spin_angle(BodySpec{}, 2), .9, 1e-12, "Legacy spin rate changed");
}

void physical_catalog_keeps_parents_and_rejects_cycles() {
    const auto project = round_trip(make_physical_solar_system_project());
    require(project.solar_system && project.flexible_catalog && project.bodies.size() == 14,
            "Physical catalog must contain the Sun, eight planets and five moons");
    require(make_physical_solar_system_project(false).bodies.size() == 9, "Satellite toggle ignored");
    const auto& earth = project.bodies[3];
    const auto& moon = project.bodies[9];
    require(moon.kind == BodyKind::Custom && moon.id == "moon" && moon.parent_id == earth.id,
            "Moon did not retain its parent and custom identity");
    for (std::size_t index = 10; index < 14; ++index) {
        require(project.bodies[index].parent_id == "jupiter", "Galilean moon has the wrong parent");
    }
    require(moon.radius == moon.physical_radius, "Moon collision radius is not physical");
    near(distance_in_km(project, moon.radius), 1737.4, 1e-6, "Incorrect mean lunar radius");
    const double lunar_distance = distance_in_km(project, std::hypot(moon.position.x - earth.position.x,
        moon.position.y - earth.position.y, moon.position.z - earth.position.z));
    require(lunar_distance > 360000 && lunar_distance < 407000, "Moon initial state is out of its geocentric orbit");
    const double lunar_speed = velocity_in_km_s(project, std::hypot(moon.velocity.x - earth.velocity.x,
        moon.velocity.y - earth.velocity.y, moon.velocity.z - earth.velocity.z));
    require(lunar_speed > .9 && lunar_speed < 1.15, "Moon initial velocity lost its parent-relative motion");
    const auto initial = Simulation(project).snapshot();
    require(initial.bodies.size() == 14, "Physical catalog begins with a collision");
    auto cycle = project;
    cycle.bodies[3].parent_id = "moon";
    rejects([&] { validate_project(cycle); }, "Parent cycle was accepted");
    cycle.bodies[3].parent_id = "unregistered";
    rejects([&] { validate_project(cycle); }, "Unregistered parent was accepted");
    auto invalid_id = project;
    invalid_id.bodies[9].id = std::string("moon\0suffix", 11);
    rejects([&] { validate_project(invalid_id); }, "A body ID truncated by REBOUND was accepted");
}

void clones_resolve_vertical_collisions_independent_of_display_size() {
    Project project;
    project.bodies = {{"low", "Low", .001, .1, {0,0,0}, {0,0,1}},
                      {"high", "High", .002, .1, {0,0,.4}, {0,0,-1}}};
    Simulation original(project);
    auto clone = original.clone();
    original.advance_to(.15);
    clone->advance_to(.15);
    project.bodies[0].display_radius = 400;
    project.bodies[0].physical_radius = 300;
    Simulation large_display(project);
    require(large_display.snapshot().bodies.size() == 2, "Display/physical size caused an early collision");
    large_display.advance_to(.15);
    const auto expected = original.snapshot();
    for (const auto& state : {expected, clone->snapshot(), large_display.snapshot()}) {
        require(state.events.size() == 1 && state.events[0].survivor == "high" &&
                state.events[0].absorbed == "low" && state.bodies.size() == 1 && state.bodies[0].id == "high",
                "Collision did not retain the heavier body's registered identity");
        near(state.bodies[0].position.z, expected.bodies[0].position.z, 1e-12, "Collision changed with clone/scale");
        near(state.bodies[0].velocity.z, -1.0 / 3.0, 1e-12, "Collision did not conserve Z momentum");
    }
    auto merged = clone->clone();
    merged->apply_impulse("high", {0,0,1});
    near(merged->snapshot().bodies.front().velocity.z, 2.0 / 3.0, 1e-12,
         "Survivor is not addressable after another clone");
}

void legacy_json_ignores_v2_only_fields() {
    const std::string legacy = R"("units":"astronomical","flexible_catalog":true,"epoch_jd":1000,
      "bodies":[{"id":"old","mass":1,"radius":0.01,"position":[0,0],"velocity":[0,0],
      "display_radius":0.5,"physical_radius":0.001,"rotation_period":4,"axial_tilt_degrees":12,
      "spin_phase_degrees":21,"parent_id":"anchor"},
      {"id":"anchor","mass":1,"radius":0.01,"position":[1,2],"velocity":[0,0]}]})";
    for (const char* version : {"{", "{\"schema_version\":1,"}) {
        const auto project = parse(version + legacy);
        const auto& body = project.bodies.front();
        near(Simulation(project).gravitational_constant(), 1, 0, "Legacy extension changed the force scale");
        require(!project.flexible_catalog && project.epoch_jd == 2451545.0, "Legacy extension changed project mode");
        require(body.parent_id.empty() && body.display_radius == 0 && body.physical_radius == 0 && body.rotation_period == 0 &&
                body.axial_tilt_degrees == 0 && body.spin_phase_degrees == 0, "Legacy extension changed the body model");
    }
    const auto fixed = round_trip(make_solar_system_project());
    near(fixed.bodies[3].display_radius, .31, 0, "Fixed solar catalog lost its legacy display radius");
}

std::string live_parent(const SceneSnapshot& frame, const std::string& id) {
    const auto body = std::find_if(frame.bodies.begin(), frame.bodies.end(), [&](const BodyState& state) {
        return state.id == id;
    });
    require(body != frame.bodies.end(), "Expected body is missing after a collision");
    return body->parent_id;
}

void normal_merge_reparents_children_in_live_and_predicted_states() {
    Project project;
    project.flexible_catalog = true;
    project.bodies = {{"host", "Host", .001, .1, {}, {0,0,1}},
                      {"winner", "Winner", .002, .1, {0,0,.4}, {0,0,-1}},
                      {"moon", "Moon", .00001, .01, {0,0,2}, {0,0,4}}};
    project.bodies[2].parent_id = "host";
    Simulation simulation(project);
    auto branch = simulation.clone();
    auto forecast_branch = simulation.clone();
    simulation.advance_to(.15);
    branch->advance_to(.15);
    require(live_parent(simulation.snapshot(), "moon") == "winner", "Live moon kept its absorbed parent");
    require(live_parent(branch->snapshot(), "moon") == "winner", "Cloned moon kept its absorbed parent");

    auto checkpoint = simulation.clone();
    for (const auto& forecast : {predict_orbit(*checkpoint, .01, 2), predict_orbit(*forecast_branch, .15, 12)}) {
        const auto escape = std::find_if(forecast.events.begin(), forecast.events.end(), [](const OrbitEvent& event) {
            return event.kind == OrbitEventKind::Escape && event.body == "moon" && event.other == "winner";
        });
        require(escape != forecast.events.end(), "Orbital diagnostics missed the merged parent");
    }
}

void descendant_survivor_is_promoted_to_absorbed_ancestors_parent() {
    Project project;
    project.flexible_catalog = true;
    project.bodies = {{"root", "Root", 1, .1, {10,0,0}, {}},
                      {"host", "Host", .001, .1, {}, {}},
                      {"middle", "Middle", .001, .01, {1,0,0}, {}},
                      {"winner", "Winner", .002, .1, {0,0,.1}, {}},
                      {"moon", "Moon", .00001, .01, {0,0,2}, {}}};
    project.bodies[1].parent_id = "root";
    project.bodies[2].parent_id = "host";
    project.bodies[3].parent_id = "middle";
    project.bodies[4].parent_id = "winner";
    Simulation simulation(project);
    auto checkpoint = simulation.clone();
    const auto frame = checkpoint->snapshot();
    require(live_parent(frame, "winner") == "root", "Descendant survivor was not promoted out of the collision branch");
    require(live_parent(frame, "middle") == "winner", "Former ancestor did not follow the promoted survivor");
    require(live_parent(frame, "moon") == "winner", "Merger disturbed the survivor's existing children");
    project.bodies[3].parent_id = "host";
    require(live_parent(Simulation(project).snapshot(), "winner") == "root",
            "Direct child survivor acquired a self parent or lost its grandparent");
}

void explicit_hierarchy_disables_mass_inferred_orbits() {
    Project project;
    project.flexible_catalog = true;
    project.bodies = {{"ancestor", "Ancestor", .001, .01, {}, {}},
                      {"parent", "Parent", .002, .01, {0,0,1}, {}},
                      {"grandchild", "Grandchild", 1, .01, {0,0,4}, {0,0,5}}};
    project.bodies[1].parent_id = "ancestor";
    project.bodies[2].parent_id = "parent";
    const auto inferred_ancestor_orbit = [](const OrbitPrediction& forecast) {
        return std::any_of(forecast.events.begin(), forecast.events.end(), [](const OrbitEvent& event) {
            return event.kind == OrbitEventKind::Escape && event.body == "ancestor" && event.other == "grandchild";
        });
    };
    Simulation hierarchy(project);
    require(!inferred_ancestor_orbit(predict_orbit(hierarchy, .01, 2)),
            "Mass heuristic invented an orbit about a grandchild");
    for (auto& body : project.bodies) body.parent_id.clear();
    Simulation flexible_flat(project);
    require(!inferred_ancestor_orbit(predict_orbit(flexible_flat, .01, 2)),
            "Flexible project inferred a parent for an unparented body");
    project.flexible_catalog = false;
    Simulation legacy(project);
    require(inferred_ancestor_orbit(predict_orbit(legacy, .01, 2)), "Flat legacy project lost the inferred primary");
}

void body_design_reset_selects_an_unambiguous_identity() {
    auto project = make_physical_solar_system_project(false);
    project.bodies[3].design.relief = 2;
    auto second_earth = project.bodies[3];
    second_earth.id = "earth-copy";
    second_earth.design.relief = 3;
    second_earth.position.x += 2;
    project.bodies.push_back(second_earth);
    SandboxSession session(project);
    rejects([&] { session.reset_body_design(BodyKind::Earth); }, "Ambiguous kind reset changed one of two Earths");
    near(session.project().bodies[3].design.relief, 2, 0, "Ambiguous reset changed the first Earth");
    near(session.project().bodies.back().design.relief, 3, 0, "Ambiguous reset changed the second Earth");
    session.reset_body_design("earth-copy");
    near(session.project().bodies[3].design.relief, 2, 0, "Resetting the second Earth changed the first Earth");
    near(session.project().bodies.back().design.relief, 1, 0, "Selected Earth did not reset to its design defaults");
    near(session.project().bodies.back().position.x, second_earth.position.x, 0, "Design reset changed the selected orbit");
    rejects([&] { session.reset_body_design("missing"); }, "Unknown reset ID was accepted");
}

} // namespace

int main() {
    try {
        legacy_json_defaults_to_teaching_xy();
        v2_json_round_trip_preserves_world_state_and_units();
        pre_v2_remote_world_vectors_round_trip_without_enabling_v2_metadata();
        z_impulse_replays_and_appears_in_prediction();
        gravity_and_pair_distances_use_z();
        astronomical_gravity_completes_one_au_orbit();
        escape_prediction_uses_physical_gravity_and_the_declared_parent();
        orbital_elements_rotate_a_tilted_ellipse();
        spin_supports_phase_retrograde_period_and_tilt();
        physical_catalog_keeps_parents_and_rejects_cycles();
        clones_resolve_vertical_collisions_independent_of_display_size();
        bool review_cases_passed = true;
        for (const auto run : {legacy_json_ignores_v2_only_fields,
                              normal_merge_reparents_children_in_live_and_predicted_states,
                              descendant_survivor_is_promoted_to_absorbed_ancestors_parent,
                              explicit_hierarchy_disables_mass_inferred_orbits,
                              body_design_reset_selects_an_unambiguous_identity}) {
            try {
                run();
            } catch (const std::exception& error) {
                std::cerr << error.what() << '\n';
                review_cases_passed = false;
            }
        }
        if (!review_cases_passed) return 1;
        std::cout << "Celestial dynamics tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
