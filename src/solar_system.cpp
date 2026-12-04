#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/celestial_dynamics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <ctime>

namespace planet_sandbox {
namespace {

#include "observed_year_data.inc"

struct CatalogEntry {
    BodyKind kind;
    const char* id;
    const char* name;
    double mass;
    double orbit;
    double phase;
    double physical_radius;
    double display_radius;
};

constexpr std::array<CatalogEntry, 9> catalog{{
    {BodyKind::Sun, "sun", "Sun", 1.0, 0.0, 0.0, 0.10, 0.75},
    {BodyKind::Mercury, "mercury", "Mercury", 1.66e-7, 2.0, 0.2, 0.012, 0.20},
    {BodyKind::Venus, "venus", "Venus", 2.45e-6, 3.0, 1.0, 0.020, 0.28},
    {BodyKind::Earth, "earth", "Earth", 3.00e-6, 4.0, 2.2, 0.021, 0.31},
    {BodyKind::Mars, "mars", "Mars", 3.23e-7, 5.2, 3.3, 0.016, 0.26},
    {BodyKind::Jupiter, "jupiter", "Jupiter", 9.54e-4, 8.0, 4.6, 0.050, 0.68},
    {BodyKind::Saturn, "saturn", "Saturn", 2.86e-4, 11.0, 5.4, 0.044, 0.60},
    {BodyKind::Uranus, "uranus", "Uranus", 4.37e-5, 14.0, 0.65, 0.030, 0.40},
    {BodyKind::Neptune, "neptune", "Neptune", 5.15e-5, 17.0, 2.75, 0.030, 0.39}
}};

struct PhysicalPlanet {
    double mass_in_solar_masses;
    double mean_radius_km;
    double spin_days;
    double north_pole_tilt;
    OrbitalElements orbit;
};

// Approximate elements and sidereal spins for an interactive model at the J2000
// epoch. The geometric pole is chosen above the ecliptic, with signed spin
// periods describing retrograde rotation. The satellite phases are illustrative.
constexpr std::array<PhysicalPlanet, 9> physical_planets{{
    {1.0,       695700.0,  25.38,       7.25,  {}},
    {1.6601e-7,   2439.7,  58.646,      0.034, { 0.38710, .20564, 7.005,  48.331,  29.127, 174.793}},
    {2.4478e-6,   6051.8,-243.025,      2.64,  { 0.72333, .00678, 3.395,  76.680,  54.923,  50.377}},
    {3.0035e-6,   6371.0,   0.99727,   23.44,  { 1.00000, .01671, 0.001, -11.261, 114.208, 357.517}},
    {3.2272e-7,   3389.5,   1.02596,   25.19,  { 1.52366, .09339, 1.850,  49.560, 286.497,  19.390}},
    {9.5459e-4,  69911.0,   0.41354,    3.13,  { 5.20336, .04839, 1.304, 100.474, 274.255,  19.668}},
    {2.8589e-4,  58232.0,   0.44401,   26.73,  { 9.53707, .05415, 2.485, 113.662, 338.937, 317.355}},
    {4.3662e-5,  25362.0,  -0.71833,   82.23,  {19.19126, .04717, 0.770,  74.017,  96.937, 142.284}},
    {5.1514e-5,  24622.0,   0.67125,   28.32,  {30.06896, .00859, 1.770, 131.784, 273.187, 259.915}}
}};

struct Satellite {
    const char* id;
    const char* name;
    const char* parent_id;
    const char* surface_color;
    double display_radius;
    PhysicalPlanet model;
};

constexpr std::array<Satellite, 5> physical_satellites{{
    {"moon", "Moon", "earth", "#aeaba4", .10,
        {3.694e-8, 1737.4, 27.3217, 6.68, { 384400.0 / astronomical_unit_km, .0549, 5.145, 125.1, 318.2, 115.0}}},
    {"io", "Io", "jupiter", "#d9b962", .12,
        {4.491e-8, 1821.6,  1.7691, 3.13, { 421700.0 / astronomical_unit_km, .0041, 3.17,   22.0,  84.0,  10.0}}},
    {"europa", "Europa", "jupiter", "#cfc0a4", .11,
        {2.414e-8, 1560.8,  3.5512, 3.13, { 671100.0 / astronomical_unit_km, .0094, 3.60,   25.0,  45.0, 160.0}}},
    {"ganymede", "Ganymede", "jupiter", "#a89e8a", .15,
        {7.451e-8, 2634.1,  7.1546, 3.13, {1070400.0 / astronomical_unit_km, .0013, 3.31,   20.0, 104.0,  82.0}}},
    {"callisto", "Callisto", "jupiter", "#8b8077", .14,
        {5.416e-8, 2410.3, 16.6890, 3.13, {1882700.0 / astronomical_unit_km, .0074, 3.41,   23.0,  58.0, 262.0}}}
}};

void place_physical_body(BodySpec& body, const PhysicalPlanet& model, double gravity, const BodySpec* parent) {
    body.mass = model.mass_in_solar_masses;
    body.physical_radius = model.mean_radius_km / astronomical_unit_km;
    body.radius = body.physical_radius;
    body.rotation_period = model.spin_days;
    body.axial_tilt_degrees = model.north_pole_tilt;
    if (!parent) return;
    body.parent_id = parent->id;
    const auto relative = orbital_state(model.orbit, gravity * (parent->mass + body.mass));
    body.position = {parent->position.x + relative.position.x,
                     parent->position.y + relative.position.y, parent->position.z + relative.position.z};
    body.velocity = {parent->velocity.x + relative.velocity.x,
                     parent->velocity.y + relative.velocity.y, parent->velocity.z + relative.velocity.z};
}

} // namespace

Project make_solar_system_project() {
    Project project;
    project.solar_system = true;
    project.view_extent = 19.0;
    project.display_scale = 1.0;
    for (const auto& entry : catalog) {
        BodySpec body;
        body.id = entry.id;
        body.name = entry.name;
        body.mass = entry.mass;
        body.radius = entry.physical_radius;
        body.display_radius = entry.display_radius;
        body.kind = entry.kind;
        body.design = baseline_design(entry.kind);
        body.position = {entry.orbit * std::cos(entry.phase),
                         entry.orbit * std::sin(entry.phase)};
        const double speed = entry.orbit > 0.0 ? std::sqrt(1.0 / entry.orbit) : 0.0;
        body.velocity = {-speed * std::sin(entry.phase), speed * std::cos(entry.phase)};
        project.bodies.push_back(body);
    }
    return project;
}

Project make_physical_solar_system_project(bool satellites) {
    auto project = make_solar_system_project();
    project.units = SimulationUnits::Astronomical;
    project.flexible_catalog = true;
    project.view_extent = 34.0;
    const double gravity = gravitational_constant(project);
    for (std::size_t index = 0; index < physical_planets.size(); ++index) {
        auto& body = project.bodies[index];
        place_physical_body(body, physical_planets[index], gravity, index == 0 ? nullptr : &project.bodies.front());
    }
    if (satellites) {
        for (const auto& satellite : physical_satellites) {
            const auto parent = std::find_if(project.bodies.begin(), project.bodies.end(), [&](const BodySpec& body) {
                return body.id == satellite.parent_id;
            });
            BodySpec body;
            body.id = satellite.id;
            body.name = satellite.name;
            body.display_radius = satellite.display_radius;
            body.appearance.seed = static_cast<std::uint32_t>(project.bodies.size() * 41);
            body.appearance.primary = satellite.surface_color;
            body.appearance.secondary = "#514a42";
            body.appearance.clouds = 0;
            body.design.cloud_opacity = 0;
            body.design.atmosphere_density = 0;
            place_physical_body(body, satellite.model, gravity, &*parent);
            project.bodies.push_back(std::move(body));
        }
    }
    return project;
}

Project make_observed_year_project() {
    Project project = make_solar_system_project();
    project.units = SimulationUnits::Astronomical;
    project.epoch_jd = observed_epoch_jd;
    project.duration_days = 365.0;
    constexpr double au_km = 149597870.7;
    project.gravitational_constant = 132712440041.279419 * 86400.0 * 86400.0 / (au_km * au_km * au_km);
    project.view_extent = 34.0;
    const double display_radii[] = {.12, .055, .065, .07, .06, .18, .16, .11, .105};
    for (std::size_t i = 0; i < project.bodies.size(); ++i) {
        auto& body = project.bodies[i];
        const auto& values = observed_states[i];
        body.mass = values[0]; body.radius = values[1];
        body.position = {values[2], values[3], values[4]};
        body.velocity = {values[5], values[6], values[7]};
        body.display_radius = display_radii[i];
        if(i>0)body.parent_id="sun";
    }
    return project;
}

double simulation_time_limit(const Project& project) {
    return project.duration_days > 0 ? project.duration_days : 100000.0;
}

std::string simulation_calendar_date(const Project& project, double time) {
    if (project.duration_days <= 0) return {};
    // Calendar formatting of a numerical TDB day count; no time-scale conversion.
    const auto seconds = static_cast<std::time_t>(std::floor(project.epoch_jd + time - 2440587.5) * 86400.0);
    const auto* calendar = std::gmtime(&seconds);
    if (!calendar) return "Date unavailable";
    char text[32]{};
    std::strftime(text, sizeof(text), "%Y-%m-%d", calendar);
    return text;
}

BodyKind solar_body_kind(std::size_t index) {
    if (index >= catalog.size()) throw std::out_of_range("Solar body index is out of range");
    return catalog[index].kind;
}

const char* solar_body_name(std::size_t index) {
    if (index >= catalog.size()) throw std::out_of_range("Solar body index is out of range");
    return catalog[index].name;
}

const char* body_kind_id(BodyKind kind) {
    for (const auto& entry : catalog) if (entry.kind == kind) return entry.id;
    return "custom";
}

BodyKind parse_body_kind(const std::string& id) {
    for (const auto& entry : catalog) if (id == entry.id) return entry.kind;
    if (id == "custom") return BodyKind::Custom;
    throw std::invalid_argument("Unknown body kind: " + id);
}

DesignOverrides baseline_design(BodyKind kind) {
    DesignOverrides design;
    if (kind == BodyKind::Venus) design.cloud_opacity = 1.0;
    if (kind == BodyKind::Jupiter || kind == BodyKind::Neptune) design.storm_influence = .1;
    if (kind == BodyKind::Neptune) {
        design.storm_longitude = 0.19;
        design.storm_latitude = 0.16;
    }
    return design;
}

} // namespace planet_sandbox
